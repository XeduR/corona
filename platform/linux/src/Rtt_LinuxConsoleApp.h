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
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Rtt
{
	// The app that the console runs, one at a time. An app that still runs when the object is destroyed goes on without it.
	class ConsoleApp
	{
	public:
		// Both are called on a thread of their own.
		typedef std::function<void(const char* data, size_t size)> OutputHandler;
		typedef std::function<void(const std::string& message)> ExitHandler;

		ConsoleApp(OutputHandler onOutput, ExitHandler onExit);
		~ConsoleApp();

		ConsoleApp(const ConsoleApp&) = delete;
		ConsoleApp& operator=(const ConsoleApp&) = delete;

		// Returns why the app cannot be started, or an empty string.
		std::string Start(const std::string& path, const std::vector<std::string>& arguments);

		// Asks the app to close. An app that is asked again is ended.
		void Stop();

		bool IsRunning() const { return fIsRunning; }

	private:
		void Watch();
		void EndThread();
		void ReadOutput();

		OutputHandler fOnOutput;
		ExitHandler fOnExit;

		// Held while the process is reaped, so that no signal goes to another process that got its number.
		std::mutex fProcessMutex;
		pid_t fProcessId;
		bool fIsStopRequested;

		std::atomic<bool> fIsRunning;
		std::atomic<bool> fIsQuitting;
		int fOutput;
		std::thread fThread;
	};
}
