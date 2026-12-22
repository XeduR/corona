//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_FileSystem.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxSimulator.h"
#include "Rtt_LinuxSimulatorOptions.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxConsole.h"

using namespace std;

smart_ptr<Rtt::SolarApp> app;

// The bundled libdecor, which draws window frames on Wayland, only knows Debian's folder.
static void SetWindowFramePluginFolder()
{
	for (const char* folder : { "/usr/lib/x86_64-linux-gnu/libdecor/plugins-1", "/usr/lib64/libdecor/plugins-1", "/usr/lib/libdecor/plugins-1" })
	{
		if (Rtt_IsDirectory(folder))
		{
			setenv("LIBDECOR_PLUGIN_DIR", folder, false);
			return;
		}
	}
}

int main(int argc, char* argv[])
{
	SetWindowFramePluginFolder();

#ifdef Rtt_SIMULATOR
	// A crash loses nothing that was printed, also when stdout is a pipe or a file.
	setvbuf(stdout, NULL, _IONBF, 0);

	const Rtt::LinuxSimulatorOptions options(argc, argv);

	if (options.isHelpRequested)
	{
		Rtt::LinuxSimulatorOptions::PrintHelp();
		return 0;
	}

	if (options.isConsoleEnabled)
	{
		Rtt::LinuxConsole::Start();
	}
#else
	// The console that the Simulator opens for a built app shows each line at once.
	setvbuf(stdout, NULL, _IOLBF, 0);
#endif

	string resourcesDir = GetStartupPath(NULL);
	resourcesDir.append("/Resources");

#ifdef Rtt_SIMULATOR
	if (Rtt_FileExists((resourcesDir + "/homescreen/main.lua").c_str()))
	{
		app = new Rtt::SolarSimulator(resourcesDir, options);
	}
	else
#endif
	if (Rtt_IsDirectory(resourcesDir.c_str()))
	{
		app = new Rtt::SolarApp(resourcesDir);
	}
	else
	{
		return -1;
	}

	app->SetLaunchArguments(vector<string>(argv + 1, argv + argc));

	int exitCode = 0;

	if (app->Init())
	{
		app->Run();
	}
	else if (app->IsRunningOnSimulator())
	{
		exitCode = 1;
	}

	app = NULL;

	return exitCode;
}

