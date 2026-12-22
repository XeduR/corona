//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <memory>
#include <string>

namespace Rtt
{
	/// Announces a service of this computer to the local network through the Avahi daemon
	class LinuxServiceAnnouncer
	{
	public:
		LinuxServiceAnnouncer();
		~LinuxServiceAnnouncer();

		LinuxServiceAnnouncer(const LinuxServiceAnnouncer&) = delete;
		LinuxServiceAnnouncer& operator=(const LinuxServiceAnnouncer&) = delete;

		/// Announces the service for as long as this object exists, under the name of the computer.
		void Start(const std::string& type, int port);
		bool IsStarted() const { return fPort > 0; }

		/// Talks with the daemon. Has to be called regularly after the start. Returns true when the state has changed.
		bool Update();

		bool IsAnnounced() const { return fIsAnnounced; }

		/// Why the service is not announced
		const std::string& GetError() const { return fError; }

	private:
		struct Library;

		static void OnClientChanged(void* client, int state, void* announcer);
		static void OnGroupChanged(void* group, int state, void* announcer);

		void Connect();
		void Disconnect();
		void Register();
		void SetState(bool isAnnounced, const std::string& error = "");
		void SetError(int error);

		std::unique_ptr<Library> fLibrary;
		std::string fType;
		std::string fName;
		int fPort;

		void* fPoll;
		void* fClient;
		void* fGroup;

		bool fIsAnnounced;
		std::string fError;
		bool fHasChanged;

		/// The client cannot be freed while it calls back.
		bool fIsConnectionLost;
		unsigned int fConnectTime;
	};
}
