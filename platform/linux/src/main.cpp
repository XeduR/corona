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
#include "Rtt_LinuxConsolePlatform.h"
#include "Rtt_LuaContext.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>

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

#ifdef Rtt_SIMULATOR
static bool IsCompiledScript(const string& path)
{
	if (access(path.c_str(), R_OK) != 0)
	{
		fprintf(stderr, "WARNING: -run is ignored, because %s cannot be read: %s\n", path.c_str(), strerror(errno));
		return false;
	}

	if (!Rtt::LuaContext::IsBinaryLua(path.c_str()))
	{
		fprintf(stderr, "WARNING: -run is ignored, because %s is not a compiled Lua script.\n", path.c_str());
		return false;
	}

	return true;
}

// Like on macOS, the script has the Lua libraries but no runtime, and an error in it does not change the exit code.
static void RunScript(const string& path, bool isDebuggerEnabled)
{
	const string programDir = GetStartupPath(NULL);
	Rtt::LinuxConsolePlatform platform((programDir + "/Resources").c_str(), "", "/tmp", "", "", "", programDir.c_str());

	Rtt::LuaContext* context = Rtt::LuaContext::New(&platform.GetAllocator(), platform);
	context->Initialize(platform, NULL);

	// These two crash without a runtime, and without a loader require() reports an error.
	lua_State* L = context->L();
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "preload");

	for (const char* library : { "physics", "store" })
	{
		lua_pushnil(L);
		lua_setfield(L, -2, library);
	}

	lua_pop(L, 2);

	context->DoFile(path.c_str(), isDebuggerEnabled, 0);
	Rtt::LuaContext::Delete(context);
}
#endif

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

	if (!options.scriptPath.empty())
	{
		// A shell does not expand the "~" in -run=~/script.lu.
		const bool isInHome = options.scriptPath.compare(0, 2, "~/") == 0;
		const string scriptPath = isInHome ? GetHomePath() + options.scriptPath.substr(1) : options.scriptPath;

		if (IsCompiledScript(scriptPath))
		{
			RunScript(scriptPath, options.isDebuggerEnabled);
			return 0;
		}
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

