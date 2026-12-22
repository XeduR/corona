//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxVideoPlayer.h"

namespace Rtt
{
	LinuxVideoPlayer::LinuxVideoPlayer(const ResourceHandle<lua_State>& handle)
		: PlatformVideoPlayer(handle)
	{
	}

	bool LinuxVideoPlayer::Load(const char* path, bool isRemote)
	{
		Rtt_LogException("WARNING: media.playVideo() is not supported on this platform.\n");
		return false;
	}

	void LinuxVideoPlayer::Play()
	{
	}
}; // namespace Rtt
