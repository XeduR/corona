//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxRuntimeDelegate.h"
//#include "Rtt_Lua.h"
#include "Rtt_Runtime.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxInputDeviceManager.h"
#include "CoronaAdsLibrary.h"
#include "CoronaAnalyticsLibrary.h"
#include "CoronaGameNetworkLibrary.h"
#include "CoronaLicensingLibrary.h"
#include <string.h>

// Lua Loader for flattened directories
// This allows .so plugins to load.
extern "C" int loader_Cflat(lua_State * L);

CORONA_EXPORT int CoronaPluginLuaLoad_CoronaProvider_ads(lua_State* L);
CORONA_EXPORT int CoronaPluginLuaLoad_CoronaProvider_analytics(lua_State* L);
CORONA_EXPORT int CoronaPluginLuaLoad_CoronaProvider_gameNetwork(lua_State* L);
CORONA_EXPORT int CoronaPluginLuaLoad_CoronaProvider_licensing(lua_State* L);

// Finds the plugins that are built into the program.
static int LoadBuiltInPlugin(lua_State* L)
{
	static const luaL_Reg kPlugins[] =
	{
		{ "ads", luaopen_ads },
		{ "analytics", luaopen_analytics },
		{ "gameNetwork", luaopen_gameNetwork },
		{ "licensing", luaopen_licensing },
		{ "CoronaProvider.ads", Corona::Lua::Open<CoronaPluginLuaLoad_CoronaProvider_ads> },
		{ "CoronaProvider.analytics", Corona::Lua::Open<CoronaPluginLuaLoad_CoronaProvider_analytics> },
		{ "CoronaProvider.gameNetwork", Corona::Lua::Open<CoronaPluginLuaLoad_CoronaProvider_gameNetwork> },
		{ "CoronaProvider.licensing", Corona::Lua::Open<CoronaPluginLuaLoad_CoronaProvider_licensing> },
		{ NULL, NULL }
	};

	const char* name = luaL_checkstring(L, 1);

	for (const luaL_Reg* plugin = kPlugins; plugin->name; plugin++)
	{
		if (strcmp(name, plugin->name) == 0)
		{
			lua_pushcfunction(L, plugin->func);
			return 1;
		}
	}

	return 0;
}

#ifndef Rtt_SIMULATOR
static int ExitApp(lua_State* L)
{
	Rtt::SolarApp::Exit(luaL_optint(L, 1, EXIT_SUCCESS));
	return 0;
}
#endif

namespace Rtt
{
	/// Creates a new delegate used to receive events from the Corona runtime.
	LinuxRuntimeDelegate::LinuxRuntimeDelegate()
		: RuntimeDelegate()
		, fContentWidth(0)
		, fContentHeight(0)
		, fFPS(30)
		, fOrientation(DeviceOrientation::kUpright)
	{
	}

	/// Destructor. Cleans up allocated resources.
	LinuxRuntimeDelegate::~LinuxRuntimeDelegate()
	{
	}

#pragma endregion

#pragma region Public Member Functions
	void LinuxRuntimeDelegate::DidInitLuaLibraries(const Runtime& sender) const
	{
		lua_State* L = sender.VMContext().L();
		Lua::InsertPackageLoader(L, &loader_Cflat, -1);

		// The last loader, as on Windows, so that the files and plugins of a project come first.
		Lua::InsertPackageLoader(L, &LoadBuiltInPlugin, -1);

#ifndef Rtt_SIMULATOR
		// The runtime sets the os.exit() of the Simulator.
		lua_getglobal(L, "os");
		lua_pushcfunction(L, ExitApp);
		lua_setfield(L, -2, "exit");
		lua_pop(L, 1);
#endif
	}

	/// Called just before the "main.lua" file has been loaded.
	/// This is the application's opportunity to register custom APIs into Lua.
	void LinuxRuntimeDelegate::WillLoadMain(const Runtime& sender) const
	{
		lua_State* L = sender.VMContext().L();
		const std::vector<std::string>& arguments = app->GetLaunchArguments();

		if (!arguments.empty() && Rtt_VERIFY(const_cast<Runtime&>(sender).PushLaunchArgs(true) > 0))
		{
			lua_createtable(L, arguments.size(), 0);

			for (size_t i = 0; i < arguments.size(); i++)
			{
				lua_pushstring(L, arguments[i].c_str());
				lua_rawseti(L, -2, i + 1);
			}

			lua_setfield(L, -2, "args");
			std::string url = FindLaunchURL(arguments);

			if (!url.empty())
			{
				lua_pushstring(L, url.c_str());
				lua_setfield(L, -2, "url");
			}

			lua_pop(L, 1);
		}
	}

	void LinuxRuntimeDelegate::DidLoadMain(const Runtime& sender) const
	{
		static_cast<LinuxInputDeviceManager&>(sender.Platform().GetDevice().GetInputDeviceManager()).OnMainLoaded();
	}

	void LinuxRuntimeDelegate::WillLoadConfig(const Runtime& sender, lua_State* L) const
	{
		// Rtt_ASSERT( ! fDisplay );
		Rtt_ASSERT(1 == lua_gettop(L));
		Rtt_ASSERT(lua_istable(L, -1));

		lua_getfield(L, -1, "width");
		if (lua_tonumber(L, -1) > 0 && fContentWidth == 0) // use width from build.settings if it exist there
		{
			const_cast<LinuxRuntimeDelegate*>(this)->SetWidth(lua_tonumber(L, -1));
		}
		lua_pop(L, 1);

		lua_getfield(L, -1, "height");
		if (lua_tonumber(L, -1) > 0 && fContentHeight == 0) // use width from build.settings if it exist there
		{
			const_cast<LinuxRuntimeDelegate*>(this)->SetHeight(lua_tonumber(L, -1));
		}
		lua_pop(L, 1);

		lua_getfield(L, -1, "fps");
		int fps = (int)lua_tointeger(L, -1);

		if (60 == fps) // Besides default (30), only 60 fps is supported
		{
			fFPS = 60;
		}
		lua_pop(L, 1);

		lua_getfield(L, -1, "scale");
		if (lua_type(L, -1) == LUA_TSTRING)
		{
			fScaleMode = lua_tostring(L, -1);
		}
		lua_pop(L, 1);

		if (fScaleMode.empty())
		{
			fScaleMode = "none";
		}

		// default
		if (fContentWidth == 0)
		{
			const_cast<LinuxRuntimeDelegate*>(this)->SetWidth(320);
		}
		if (fContentHeight == 0)
		{
			const_cast<LinuxRuntimeDelegate*>(this)->SetHeight(480);
		}

		Rtt_ASSERT(1 == lua_gettop(L));
	}

	void LinuxRuntimeDelegate::DidLoadConfig(const Runtime& sender, lua_State* L) const
	{
	}

#pragma endregion
}; // namespace Rtt
