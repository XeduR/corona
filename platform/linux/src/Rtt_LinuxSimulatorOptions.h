//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include <string>

namespace Rtt
{
	/// What the command line of the Simulator asks for
	///
	/// An option can start with one or two hyphens and be written in any case. ":YES", "=YES" and a following YES are accepted,
	/// because scripts written for the Windows and macOS Simulators have them.
	struct LinuxSimulatorOptions
	{
		LinuxSimulatorOptions(int argc, char* argv[]);

		static void PrintHelp();

		bool isHelpRequested;
		bool isConsoleEnabled;
		bool isSingleInstance;
		bool isDebuggerEnabled;
		bool isLuaExitAllowed;

		/// A folder or a main.lua, or empty
		std::string projectPath;

		/// The device to start with, or empty
		std::string skinName;

		/// A compiled Lua script to run without a window, or empty
		std::string scriptPath;
	};
}
