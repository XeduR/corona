//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <thread>
#include <atomic>
#include <string>

namespace Rtt
{
	// Runs Solar2DConsole and copies what this process writes to stdout and stderr to it.
	class LinuxConsole
	{
	public:
		static void Start();

		// Brings the console's window to the front, and starts the console again after it was closed.
		static void Show();

		// Starts a console that runs the app and stays open like the app when the Simulator ends. Returns false when it cannot be started.
		static bool RunApp(const std::string& appPath);

		// Notices that the console has ended, and tells it about output it has missed. Called once per frame.
		static void Update();

		// Copies the output of child processes to the console too, for as long as the object exists.
		class ChildOutput
		{
		public:
			ChildOutput();
			~ChildOutput();

			ChildOutput(const ChildOutput&) = delete;
			ChildOutput& operator=(const ChildOutput&) = delete;

		private:
			void Run();

			bool fIsActive;
			std::atomic<bool> fIsQuitting;
			std::thread fThread;
		};
	};
}
