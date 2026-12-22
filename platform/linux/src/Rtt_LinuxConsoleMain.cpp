//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxConsoleWindow.h"
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <filesystem>

static const char kArgumentsOption[] = "-args";

// A pipe or a file has the output of a program, unlike the terminal or the null device of a desktop.
static bool HasInput()
{
	struct stat input = {};
	return fstat(STDIN_FILENO, &input) == 0 && (S_ISFIFO(input.st_mode) || S_ISSOCK(input.st_mode) || S_ISREG(input.st_mode));
}

// Shows its input, or runs the app that is given or chosen: Solar2DConsole [APP [-args ARGUMENT...]]
int main(int argc, char* argv[])
{
	std::string appPath;
	std::vector<std::string> arguments;

	if (argc > 1)
	{
		std::error_code error;
		appPath = std::filesystem::absolute(argv[1], error).string();
	}

	if (argc > 2 && strcasecmp(argv[2], kArgumentsOption) == 0)
	{
		arguments.assign(argv + 3, argv + argc);
	}

	Rtt::ConsoleWindow window(appPath.empty() && HasInput());

	if (!window.Open())
	{
		return 1;
	}

	window.Run(appPath, arguments);

	return 0;
}
