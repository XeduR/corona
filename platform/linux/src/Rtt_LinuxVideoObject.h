//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxDisplayObject.h"

namespace Rtt
{
	/// As on Windows, native.newVideo() returns an object that shows nothing and sends no event.
	class LinuxVideoObject : public LinuxDisplayObject
	{
	public:
		typedef LinuxDisplayObject Super;

		LinuxVideoObject(const Rect& bounds);

		virtual const LuaProxyVTable& ProxyVTable() const override;
		virtual int ValueForKey(lua_State* L, const char key[]) const override;
		virtual bool SetValueForKey(lua_State* L, const char key[], int valueIndex) override;

	private:
		static int DoNothing(lua_State* L);
	};
}; // namespace Rtt
