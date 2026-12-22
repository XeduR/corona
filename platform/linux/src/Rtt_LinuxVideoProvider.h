//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_PlatformVideoProvider.h"

namespace Rtt
{
	/// As on Windows, videos can be neither selected nor captured, and the listener is not called.
	class LinuxVideoProvider : public PlatformVideoProvider
	{
	public:
		LinuxVideoProvider(const ResourceHandle<lua_State>& handle);

		virtual bool Supports(int source) const override;
		virtual bool Show(int source, lua_State* L, int maxTime, int quality) override;
	};
}; // namespace Rtt
