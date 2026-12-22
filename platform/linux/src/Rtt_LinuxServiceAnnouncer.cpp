//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxServiceAnnouncer.h"
#include <SDL.h>
#include <dlfcn.h>
#include <stdint.h>

namespace Rtt
{
	// The values below are from the headers of Avahi, so that a build does not need them.
	static const char kLibraryName[] = "libavahi-client.so.3";

	static const int kClientNoFail = 2;
	static const int kInterfaceAny = -1;
	static const int kErrorCollision = -8;

	// The server listens on IPv4.
	static const int kProtocolIPv4 = 0;

	enum ClientState
	{
		kClientRunning = 2,
		kClientFailure = 100,
		kClientConnecting = 101
	};

	enum GroupState
	{
		kGroupEstablished = 2,
		kGroupCollision = 3,
		kGroupFailure = 4
	};

	// Milliseconds between two attempts to reach the system's message bus
	static const Uint32 kReconnectInterval = 5000;

	struct LinuxServiceAnnouncer::Library
	{
		typedef void (*Callback)(void* object, int state, void* userData);

		void* handle;

		void* (*PollNew)();
		const void* (*PollGet)(void* poll);
		int (*PollIterate)(void* poll, int milliseconds);
		void (*PollFree)(void* poll);

		void* (*ClientNew)(const void* pollApi, int flags, Callback callback, void* userData, int* error);
		void (*ClientFree)(void* client);
		int (*ClientErrno)(void* client);
		const char* (*ClientGetHostName)(void* client);

		void* (*GroupNew)(void* client, Callback callback, void* userData);
		int (*GroupReset)(void* group);
		int (*GroupAddService)(void* group, int interface, int protocol, int flags, const char* name, const char* type, const char* domain, const char* host, uint16_t port, void* texts);
		int (*GroupCommit)(void* group);

		char* (*AlternativeServiceName)(const char* name);
		const char* (*GetErrorText)(int error);
		void (*Free)(void* memory);

		Library()
			: handle(dlopen(kLibraryName, RTLD_NOW | RTLD_LOCAL))
		{
		}

		~Library()
		{
			if (handle)
			{
				dlclose(handle);
			}
		}

		template <typename Function>
		bool Find(Function& function, const char* name)
		{
			function = (Function)dlsym(handle, name);
			return function != NULL;
		}

		// The functions of libavahi-common are found through the client library, which depends on it.
		bool Load()
		{
			return handle
				&& Find(PollNew, "avahi_simple_poll_new")
				&& Find(PollGet, "avahi_simple_poll_get")
				&& Find(PollIterate, "avahi_simple_poll_iterate")
				&& Find(PollFree, "avahi_simple_poll_free")
				&& Find(ClientNew, "avahi_client_new")
				&& Find(ClientFree, "avahi_client_free")
				&& Find(ClientErrno, "avahi_client_errno")
				&& Find(ClientGetHostName, "avahi_client_get_host_name")
				&& Find(GroupNew, "avahi_entry_group_new")
				&& Find(GroupReset, "avahi_entry_group_reset")
				&& Find(GroupAddService, "avahi_entry_group_add_service_strlst")
				&& Find(GroupCommit, "avahi_entry_group_commit")
				&& Find(AlternativeServiceName, "avahi_alternative_service_name")
				&& Find(GetErrorText, "avahi_strerror")
				&& Find(Free, "avahi_free");
		}
	};

	LinuxServiceAnnouncer::LinuxServiceAnnouncer()
		: fPort(0)
		, fPoll(NULL)
		, fClient(NULL)
		, fGroup(NULL)
		, fIsAnnounced(false)
		, fHasChanged(false)
		, fIsConnectionLost(false)
		, fConnectTime(0)
	{
	}

	LinuxServiceAnnouncer::~LinuxServiceAnnouncer()
	{
		Disconnect();
	}

	void LinuxServiceAnnouncer::SetState(bool isAnnounced, const std::string& error)
	{
		fHasChanged = fHasChanged || fIsAnnounced != isAnnounced || fError != error;
		fIsAnnounced = isAnnounced;
		fError = error;
	}

	void LinuxServiceAnnouncer::SetError(int error)
	{
		SetState(false, std::string("Avahi: ") + fLibrary->GetErrorText(error));
	}

	void LinuxServiceAnnouncer::Start(const std::string& type, int port)
	{
		fType = type;
		fPort = port;
		fLibrary.reset(new Library);

		if (!fLibrary->Load())
		{
			fLibrary.reset();
			SetState(false, "Avahi is not installed");
			return;
		}

		Connect();
	}

	void LinuxServiceAnnouncer::Connect()
	{
		fConnectTime = SDL_GetTicks();
		fIsConnectionLost = false;
		fPoll = fLibrary->PollNew();

		// The client calls back before this returns, also when the daemon does not run yet.
		int error = 0;
		fClient = fPoll ? fLibrary->ClientNew(fLibrary->PollGet(fPoll), kClientNoFail, OnClientChanged, this, &error) : NULL;

		if (!fClient)
		{
			SetError(error);
			fIsConnectionLost = true;
		}
	}

	void LinuxServiceAnnouncer::Disconnect()
	{
		if (fClient)
		{
			// This frees the group too.
			fLibrary->ClientFree(fClient);
			fClient = NULL;
		}

		fGroup = NULL;

		if (fPoll)
		{
			fLibrary->PollFree(fPoll);
			fPoll = NULL;
		}
	}

	bool LinuxServiceAnnouncer::Update()
	{
		if (fLibrary)
		{
			if (fPoll && !fIsConnectionLost && fLibrary->PollIterate(fPoll, 0) != 0)
			{
				SetState(false, "The connection to Avahi was lost");
				fIsConnectionLost = true;
			}

			if (fIsConnectionLost)
			{
				Disconnect();

				if (SDL_GetTicks() - fConnectTime >= kReconnectInterval)
				{
					Connect();
				}
			}
		}

		const bool hasChanged = fHasChanged;
		fHasChanged = false;
		return hasChanged;
	}

	void LinuxServiceAnnouncer::OnClientChanged(void* client, int state, void* userData)
	{
		LinuxServiceAnnouncer* announcer = (LinuxServiceAnnouncer*)userData;
		announcer->fClient = client;

		if (state == kClientRunning)
		{
			announcer->Register();
			return;
		}

		// The daemon starts again or changes the name of the computer, and forgets or renames the service with it.
		if (announcer->fGroup && state != kClientFailure)
		{
			announcer->fLibrary->GroupReset(announcer->fGroup);
		}

		announcer->fName.clear();

		if (state == kClientFailure)
		{
			announcer->SetError(announcer->fLibrary->ClientErrno(client));
			announcer->fIsConnectionLost = true;
		}
		else
		{
			announcer->SetState(false, state == kClientConnecting ? "Avahi is not running" : "");
		}
	}

	void LinuxServiceAnnouncer::Register()
	{
		if (!fGroup)
		{
			fGroup = fLibrary->GroupNew(fClient, OnGroupChanged, this);
		}

		if (fName.empty())
		{
			const char* hostName = fLibrary->ClientGetHostName(fClient);
			fName = hostName ? hostName : "Corona Live Server";
		}

		int error = fGroup ? 0 : fLibrary->ClientErrno(fClient);

		if (error == 0)
		{
			error = fLibrary->GroupAddService(fGroup, kInterfaceAny, kProtocolIPv4, 0, fName.c_str(), fType.c_str(), NULL, NULL, (uint16_t)fPort, NULL);
		}

		if (error == 0)
		{
			error = fLibrary->GroupCommit(fGroup);
		}

		if (error == kErrorCollision)
		{
			OnGroupChanged(fGroup, kGroupCollision, this);
		}
		else if (error != 0)
		{
			SetError(error);
		}
	}

	void LinuxServiceAnnouncer::OnGroupChanged(void* group, int state, void* userData)
	{
		LinuxServiceAnnouncer* announcer = (LinuxServiceAnnouncer*)userData;
		Library& library = *announcer->fLibrary;

		if (state == kGroupEstablished)
		{
			announcer->SetState(true);
		}
		else if (state == kGroupCollision)
		{
			// Another computer has the name.
			char* name = library.AlternativeServiceName(announcer->fName.c_str());
			announcer->fName = name ? name : "";
			library.Free(name);
			library.GroupReset(group);
			announcer->Register();
		}
		else if (state == kGroupFailure)
		{
			announcer->SetError(library.ClientErrno(announcer->fClient));
		}
	}
}
