//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "CoronaHTTPServer.h"

#include <event2/keyvalq_struct.h>
#include <event2/event.h>
#include <event2/http.h>
#include <event2/buffer.h>
#include <event2/bufferevent.h>
#include <event2/thread.h>
#include <stdlib.h>

#include <memory>

#ifndef _WIN32
	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
#endif


#define DEFAULT_HTTP_PORT 20605

static const char *GetContentType(const std::string &path)
{
	static const struct { const char *extension; const char *type; } kTypes[] =
	{
		{ ".html", "text/html; charset=utf-8" },
		{ ".js", "text/javascript; charset=utf-8" },
		{ ".css", "text/css; charset=utf-8" },
		{ ".json", "application/json" },
		{ ".wasm", "application/wasm" },		// browsers refuse to stream it as anything else
		{ ".png", "image/png" },
		{ ".jpg", "image/jpeg" },
		{ ".ico", "image/x-icon" },
		{ ".svg", "image/svg+xml" }
	};

	const size_t dot = path.rfind('.');
	const std::string extension = dot == std::string::npos ? "" : path.substr(dot);
	for (const auto &type : kTypes)
	{
		if (evutil_ascii_strcasecmp(extension.c_str(), type.extension) == 0)
			return type.type;
	}
	return "application/octet-stream";
}

Rtt_HTTPServer::Rtt_HTTPServer()
: fEventTerminate(nullptr)
, fHttpd(nullptr)
, fBase(nullptr)
, fServerAddress("")
, fPort(0)
{
#if EVTHREAD_USE_WINDOWS_THREADS_IMPLEMENTED
//	#ifdef _WIN32
//		WSADATA WSAData;
//		WSAStartup(0x101, &WSAData);
//	#endif
	evthread_use_windows_threads();
#elif EVTHREAD_USE_PTHREADS_IMPLEMENTED
	evthread_use_pthreads();
#else
	static_assert(0, "No threading library enabled!");
#endif

	std::unique_lock<std::mutex> lock(fProjectMutex);
	fServerThread = std::thread(&Rtt_HTTPServer::ServerThread, this);
	fProjectNotifier.wait(lock);
}

Rtt_HTTPServer::~Rtt_HTTPServer()
{
	if(fEventTerminate)
		event_active(fEventTerminate, 0, 0);

	fProjectNotifier.notify_all();
	fServerThread.join();
}


// A page of another site can lead its own host name to this computer, and would then be allowed to read the answers.
bool Rtt_HTTPServer::IsOwnHost(evhttp_request *req) const
{
	int count = 0;
	std::string host;
	const evkeyvalq *headers = evhttp_request_get_input_headers(req);
	for (const evkeyval *header = headers->tqh_first; header != nullptr; header = header->next.tqe_next)
	{
		if (evutil_ascii_strcasecmp(header->key, "Host") == 0)
		{
			host = header->value;
			count++;
		}
	}

	const std::string port = ":" + std::to_string(fPort);
	return count == 1 && (host == "127.0.0.1" + port || evutil_ascii_strcasecmp(host.c_str(), ("localhost" + port).c_str()) == 0);
}

void Rtt_HTTPServer::OnRequest(evhttp_request *req)
{
	if (!IsOwnHost(req))
	{
		evhttp_send_error(req, 403, "Forbidden");
		return;
	}

	const evhttp_uri * uri = evhttp_request_get_evhttp_uri(req);
	std::string urlPath;
	const char* c_urlPath = evhttp_uri_get_path(uri);
	if(c_urlPath)
		urlPath = c_urlPath;

	LiveFS::Path rootDir;
	{
		std::unique_lock<std::mutex> lock(fProjectMutex);
		rootDir = fHTTPRoot;
	}

	if(rootDir.empty())
	{
		evhttp_send_error(req, 401, "Project is not set");
		return;
	}

	const char *decodedFilePath = evhttp_decode_uri(urlPath.c_str());
	std::string utf8Path(decodedFilePath);
	free((void*)decodedFilePath);

	if(!utf8Path.empty() && utf8Path.back() == '/')
		utf8Path.append("index.html");

	if(utf8Path.length()<=1)
	{
		evhttp_send_error(req, HTTP_BADREQUEST, "Must specify path");
		return;
	}

	evkeyvalq *headers = evhttp_request_get_output_headers(req);
	evhttp_add_header(headers, "Content-Type", GetContentType(utf8Path));

	// The next build has the same address.
	evhttp_add_header(headers, "Cache-Control", "no-store");

	LiveFS::SendFile(req, rootDir, utf8Path);
}


void
Rtt_HTTPServer::ServerThread()
{
	Rtt_IgnoreClosedConnections();

	std::unique_lock<std::mutex> lock(fProjectMutex);

	auto notifierFunc = [](std::condition_variable* toNotify){toNotify->notify_all();};
	std::unique_ptr<std::condition_variable, decltype(notifierFunc)> notifyOnEarlyReturn(&fProjectNotifier, notifierFunc);

	std::unique_ptr<event_base, decltype(&event_base_free)> eventBase(event_base_new(), &event_base_free);

	std::unique_ptr< event, decltype(&event_free) > terminateEvent(event_new(eventBase.get(), -1, 0, [](evutil_socket_t, short, void *evbase){
		event_base_loopexit((event_base*)evbase, NULL);
	}, eventBase.get()), &event_free);

	Rtt_ConnectionLimits limits(eventBase.get());

	std::unique_ptr<evhttp, decltype(&evhttp_free)> httpd(evhttp_new(eventBase.get()), &evhttp_free);

	evhttp_set_allowed_methods(httpd.get(), EVHTTP_REQ_GET);
	limits.Apply(httpd.get(), [](event_base *base) { return bufferevent_socket_new(base, -1, BEV_OPT_CLOSE_ON_FREE); });

	evhttp_set_gencb(httpd.get(), [](evhttp_request *req, void *self){ ((Rtt_HTTPServer*)self)->OnRequest(req); }, this);

	fEventTerminate = terminateEvent.get();

	// bind

	evhttp_bound_socket *socket = evhttp_bind_socket_with_handle(httpd.get(), "127.0.0.1", DEFAULT_HTTP_PORT);
	if(socket == nullptr) {
		// another user or program can have the port
		socket = evhttp_bind_socket_with_handle(httpd.get(), "127.0.0.1", 0);
	}

	if(socket != nullptr) {
		limits.AddSocket(socket);
	}

	sockaddr_in address = {0};
	socklen_t length = sizeof(address);
	if(socket != nullptr && getsockname(evhttp_bound_socket_get_fd(socket), (sockaddr*)&address, &length) == 0) {
		fPort = ntohs(address.sin_port);
		fServerAddress = "http://127.0.0.1:" + std::to_string(fPort) + "/";
	}

	fBase = eventBase.get();
	fHttpd = httpd.get();
	lock.unlock();
	fProjectNotifier.notify_all();
	
	event_base_loop(eventBase.get(), EVLOOP_NO_EXIT_ON_EMPTY);

	fBase = nullptr;
	fHttpd = nullptr;
	fEventTerminate = nullptr;
	
}

void Rtt_HTTPServer::Set(const LiveFS::Path & path)
{
	std::unique_lock<std::mutex> lock(fProjectMutex);
	fHTTPRoot = path;
}

std::string Rtt_HTTPServer::GetServerAddress() const
{
	return fServerAddress;
}
