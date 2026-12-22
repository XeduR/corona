//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef LiveServerCore_hpp
#define LiveServerCore_hpp

#undef HAVE_CLOCK_GETTIME

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <list>
#include <unordered_map>
#include <unordered_set>


struct event;
struct evhttp;
struct event_base;
struct evhttp_request;
struct evhttp_bound_socket;
struct evconnlistener;
struct evbuffer;
struct evbuffer_cb_info;
struct bufferevent;

class LiveFS {
public:
#ifdef _WIN32
	using Path = std::wstring;
#else
	using Path = std::string;
#endif
	static const Path sep;
	static Path UTF8ToPath(const std::string&);
	static std::string PathToUTF8(const Path&);

	/// Answers a request with a file. Nothing outside the folder and no hidden file is sent.
	static void SendFile(evhttp_request *req, const Path& folder, const std::string& utf8Path);
};

/// Keeps the clients of a server from using up its connections, its memory and its time. Has to outlive the server.
class Rtt_ConnectionLimits
{
public:
	Rtt_ConnectionLimits(event_base *base);
	~Rtt_ConnectionLimits();

	Rtt_ConnectionLimits(const Rtt_ConnectionLimits&) = delete;
	Rtt_ConnectionLimits& operator=(const Rtt_ConnectionLimits&) = delete;

	/// The function makes the buffer of each new connection.
	void Apply(evhttp *httpd, const std::function<bufferevent*(event_base*)>& createBuffer);
	void AddSocket(evhttp_bound_socket *socket);

	/// Lets a request live without a deadline until its answer begins.
	void KeepWaiting(evhttp_request *req);

private:
	struct Connection
	{
		bufferevent *buffer;
		std::chrono::steady_clock::time_point deadline;
		size_t sentSize;
		bool isWaiting;
	};

	bufferevent *Open();
	void Check();
	void SetListening();
	static void Release(Connection& connection);
	static void OnOutput(evbuffer *buffer, const evbuffer_cb_info *info, void *userdata);

	event_base *fBase;
	event *fTimer;
	std::function<bufferevent*(event_base*)> fCreateBuffer;
	std::list<evconnlistener*> fListeners;
	std::list<Connection> fConnections;
};

/// Keeps a client that closes its connection from ending the program. Called by the thread that writes to the clients.
void Rtt_IgnoreClosedConnections();

class Rtt_LiveServer
{
	static const LiveFS::Path CONFIG_FILENAME;
	static const unsigned MAX_LONG_POLL_QUEUE = 15;

	std::thread fServerThread;

	void OnRequest(evhttp_request *req);

	void OnComm(short flags);
	void ServerThread();

	static void SendUpdateRequest(evhttp_request * req, unsigned long long time);

	std::mutex fUpdaterMutex;

	std::mutex fProjectMutex;
	std::condition_variable fProjectNotifier;


	event* fEventTerminate;
	event_base* fBase;
	evhttp* fHttpd;
	Rtt_ConnectionLimits* fLimits;

	std::unordered_map<std::string, LiveFS::Path> fProjectForKey;
	std::unordered_map<LiveFS::Path, std::list<evhttp_request*>> fPendingForPath;
	std::unordered_map<LiveFS::Path, long long> fLastUpdateForPath;
	std::unordered_map< std::string, std::string > fHashesMap;

	std::unordered_set<int> fBoundPorts;
	int BindPort(int configPort);

	static unsigned long long SteadyClock();
	void RunInServerThread(const std::function<void()>& task);

	/// Runs in the thread of the server. The caller holds the lock of the updates.
	void AnswerWaiting(const LiveFS::Path& path, unsigned long long clock);

	/// The caller holds the lock of the projects.
	void ForgetKeys(const LiveFS::Path& path);

public:
	Rtt_LiveServer();

	int Add(const LiveFS::Path& path);
	void Remove(const LiveFS::Path& path);
	void Update(const LiveFS::Path& path);

	~Rtt_LiveServer();
};


#endif /* LiveServerCore_hpp */
