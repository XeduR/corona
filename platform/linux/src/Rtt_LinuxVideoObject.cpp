//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxVideoObject.h"
#include "Rtt_LuaProxyVTable.h"
#include <string.h>

namespace Rtt
{
	LinuxVideoObject::LinuxVideoObject(const Rect& bounds)
		: Super(bounds)
	{
		Rtt_LogException("WARNING: native.newVideo() is not supported on this platform.\n");
	}

	const LuaProxyVTable& LinuxVideoObject::ProxyVTable() const
	{
		return PlatformDisplayObject::GetVideoObjectProxyVTable();
	}

	int LinuxVideoObject::DoNothing(lua_State* L)
	{
		return 0;
	}

	int LinuxVideoObject::ValueForKey(lua_State* L, const char key[]) const
	{
		Rtt_ASSERT(key);

		if (strcmp("load", key) == 0 || strcmp("play", key) == 0 || strcmp("pause", key) == 0 || strcmp("seek", key) == 0)
		{
			lua_pushcfunction(L, DoNothing);
		}
		else if (strcmp("currentTime", key) == 0 || strcmp("totalTime", key) == 0)
		{
			lua_pushnumber(L, 0);
		}
		else if (strcmp("isMuted", key) == 0 || strcmp("isToggleEnabled", key) == 0)
		{
			lua_pushboolean(L, false);
		}
		else if (strcmp("fillMode", key) == 0)
		{
			lua_pushstring(L, "letterbox");
		}
		else
		{
			return Super::ValueForKey(L, key);
		}

		return 1;
	}

	bool LinuxVideoObject::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		Rtt_ASSERT(key);

		if (strcmp("isMuted", key) == 0 || strcmp("isToggleEnabled", key) == 0)
		{
			return true;
		}

		if (strcmp("fillMode", key) == 0)
		{
			Rtt_LogException("WARNING: video.fillMode is not supported on this platform.\n");
			return true;
		}

		return Super::SetValueForKey(L, key, valueIndex);
	}
}; // namespace Rtt
