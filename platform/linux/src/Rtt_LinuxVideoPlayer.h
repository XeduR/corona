//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_PlatformVideoPlayer.h"

namespace Rtt
{
	/// As on Windows, media.playVideo() shows nothing and sends no event.
	class LinuxVideoPlayer : public PlatformVideoPlayer
	{
	public:
		LinuxVideoPlayer(const ResourceHandle<lua_State>& handle);

		virtual bool Load(const char* path, bool isRemote) override;
		virtual void Play() override;
	};
}; // namespace Rtt
