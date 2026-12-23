//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Core/Rtt_Build.h"
#include "Rtt_LinuxSimulatorOptions.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <filesystem>

namespace Rtt
{
	static bool IsYesOrNo(const char* text)
	{
		return text && (strcasecmp(text, "yes") == 0 || strcasecmp(text, "no") == 0);
	}

	static bool IsProject(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::is_regular_file(path.filename() == "main.lua" ? path : path / "main.lua", error);
	}

	LinuxSimulatorOptions::LinuxSimulatorOptions(int argc, char* argv[])
		: isHelpRequested(false)
		, isConsoleEnabled(true)
		, isSingleInstance(false)
		, isDebuggerEnabled(false)
		, isLuaExitAllowed(false)
	{
		for (int i = 1; i < argc; ++i)
		{
			if (argv[i][0] != '-')
			{
				if (projectPath.empty())
				{
					projectPath = argv[i];
				}

				continue;
			}

			const std::string argument = argv[i] + (argv[i][1] == '-' ? 2 : 1);
			const size_t separator = argument.find_first_of(":=");
			const std::string name = argument.substr(0, separator);
			std::string value = separator == std::string::npos ? "" : argument.substr(separator + 1);

			if (strcasecmp(name.c_str(), "project") == 0)
			{
				projectPath = value.empty() && i + 1 < argc ? argv[++i] : value;
				continue;
			}

			const bool isSkin = strcasecmp(name.c_str(), "skin") == 0;

			if (isSkin || strcasecmp(name.c_str(), "run") == 0)
			{
				// What follows a forgotten value is still read as an option or as the project.
				if (value.empty() && i + 1 < argc && argv[i + 1][0] != '-' && !(isSkin && IsProject(argv[i + 1])))
				{
					value = argv[++i];
				}

				if (value.empty())
				{
					fprintf(stderr, "WARNING: -%s is ignored, because %s is missing.\n", name.c_str(), isSkin ? "the name of the device" : "the script");
				}

				(isSkin ? skinName : scriptPath) = value;
				continue;
			}

			if (separator == std::string::npos && i + 1 < argc && IsYesOrNo(argv[i + 1]))
			{
				value = argv[++i];
			}

			const bool isOn = strcasecmp(value.c_str(), "no") != 0;

			if (strcasecmp(name.c_str(), "no-console") == 0)
			{
				isConsoleEnabled = !isOn;
			}
			else if (strcasecmp(name.c_str(), "singleton") == 0)
			{
				isSingleInstance = isOn;
			}
			else if (strcasecmp(name.c_str(), "debug") == 0)
			{
				isDebuggerEnabled = isOn;
			}
			else if (strcasecmp(name.c_str(), "allowluaexit") == 0)
			{
				isLuaExitAllowed = isOn;
			}
			else if (strcasecmp(name.c_str(), "help") == 0 || strcasecmp(name.c_str(), "h") == 0)
			{
				isHelpRequested = isOn;
			}
			else
			{
				fprintf(stderr, "WARNING: Unknown option %s. --help lists the options.\n", argv[i]);
			}
		}
	}

	void LinuxSimulatorOptions::PrintHelp()
	{
		printf(
			"Usage: Solar2DSimulator [options] [project]\n"
			"\n"
			"The project is a folder with a main.lua, or the main.lua itself.\n"
			"\n"
			"  -allowluaexit   os.exit() ends the Simulator with its exit code. By default it closes the project.\n"
			"  -debug          Connects the project to the Lua debugger that listens on port 8171.\n"
			"  -help           Shows this help.\n"
			"  -no-console     Prints to the terminal and opens no console window.\n"
			"  -project PATH   Opens the project, like the path alone.\n"
			"  -run FILE       Runs a compiled Lua script without a window, and ends.\n"
			"  -singleton      Closes the Simulator that was started with -singleton earlier.\n"
			"  -skin NAME      Starts with this device: the name of a skin file, such as iPhoneX, or of the custom device.\n");
	}
}
