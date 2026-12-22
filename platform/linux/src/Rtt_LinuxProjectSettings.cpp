//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxProjectSettings.h"
#include "Rtt_Lua.h"

namespace Rtt
{
	LinuxProjectSettings::LinuxProjectSettings()
		: fIsSingleInstanceEnabled(true)
	{
	}

	void LinuxProjectSettings::ResetBuildSettings()
	{
		ProjectSettings::ResetBuildSettings();
		fIsSingleInstanceEnabled = true;
	}

	void LinuxProjectSettings::OnLoadedFrom(lua_State* L)
	{
		ProjectSettings::OnLoadedFrom(L);

		int top = lua_gettop(L);
		lua_getglobal(L, "settings");

		if (lua_istable(L, -1))
		{
			lua_getfield(L, -1, "linux");

			if (lua_istable(L, -1))
			{
				lua_getfield(L, -1, "singleInstance");

				if (lua_isboolean(L, -1))
				{
					fIsSingleInstanceEnabled = lua_toboolean(L, -1);
				}
			}
		}

		lua_settop(L, top);
	}
}; // namespace Rtt
