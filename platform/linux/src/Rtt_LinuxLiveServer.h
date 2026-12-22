//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxProjectWatcher.h"
#include "Rtt_LinuxServiceAnnouncer.h"
#include <list>
#include <memory>
#include <string>
#include <time.h>

class Rtt_LiveServer;
class Rtt_HTTPServer;

namespace Rtt
{
	/// Serves the projects of live builds to devices, and the folder of an HTML5 app to the browsers of this computer.
	/// The projects are remembered until they are removed.
	class LinuxLiveServer
	{
	public:
		struct Project
		{
			std::string path;

			/// Why the project is not served
			std::string error;

			int port = 0;
			time_t changeTime = 0;
			LinuxProjectWatcher watcher;
		};

		LinuxLiveServer();
		~LinuxLiveServer();

		static std::string GetSettingsPath();
		static bool IsConfigured(const std::string& folder);

		const std::list<Project>& GetProjects() const { return fProjects; }
		const LinuxServiceAnnouncer& GetAnnouncer() const { return fAnnouncer; }

		/// Adds a project by its folder or its main.lua. Returns why that fails, or an empty string.
		std::string Add(const std::string& path);

		/// Returns why the list could not be saved, or an empty string.
		std::string Remove(const std::string& path);

		/// Notices changes of the projects. Has to be called regularly. Returns true when there is something new to show.
		bool Update();

		/// Returns why the folder cannot be served, or an empty string.
		std::string SetHTML5Folder(const std::string& path);
		const std::string& GetHTML5Folder() const { return fHTML5Folder; }
		std::string GetHTML5Address() const;

	private:
		void Load();
		std::string Save() const;
		void Serve(Project& project);

		std::list<Project> fProjects;
		std::unique_ptr<Rtt_LiveServer> fServer;
		std::unique_ptr<Rtt_HTTPServer> fHTTPServer;
		std::string fHTML5Folder;
		LinuxServiceAnnouncer fAnnouncer;
		unsigned int fRetryTime;
	};
}
