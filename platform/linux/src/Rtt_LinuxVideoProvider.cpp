//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxVideoProvider.h"

namespace Rtt
{
	LinuxVideoProvider::LinuxVideoProvider(const ResourceHandle<lua_State>& handle)
		: PlatformVideoProvider(handle)
	{
	}

	bool LinuxVideoProvider::Supports(int source) const
	{
		return false;
	}

	bool LinuxVideoProvider::Show(int source, lua_State* L, int maxTime, int quality)
	{
		Rtt_LogException("Video selection and capture are not supported on this platform.\n");
		return false;
	}
}; // namespace Rtt
