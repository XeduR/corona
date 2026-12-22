//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <sys/types.h>
#include <atomic>
#include <functional>
#include <thread>

struct lua_State;

namespace Rtt
{
	// Runs a build beside the main loop, and ends it early on request.
	class LinuxBuildThread
	{
	public:
		LinuxBuildThread();

		// Stops a build that still runs, and waits for its end.
		~LinuxBuildThread();

		LinuxBuildThread(const LinuxBuildThread&) = delete;
		LinuxBuildThread& operator=(const LinuxBuildThread&) = delete;

		void Start(const std::function<void()>& build);
		void RequestStop() { fIsStopRequested = true; }

		// What the build has written can be read once this returns false.
		bool IsRunning() const { return fIsRunning; }

		// The functions below are for the code that a build runs. Everywhere else, in Solar2DBuilder too, no stop is ever requested.

		static bool IsStopRequested();

		// Works like system(), and ends the command with all processes it has started when a stop is requested.
		static int RunCommand(const char* command);

		static void EndProcessTree(pid_t root);

		// Makes os.execute() of a packager stop too.
		static void RegisterCommands(lua_State* L);

	private:
		std::atomic<bool> fIsStopRequested;
		std::atomic<bool> fIsRunning;
		std::thread fThread;
	};
}
