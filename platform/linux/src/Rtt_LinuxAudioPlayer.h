//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxSoundMixer.h"
#include "Rtt_PlatformAudioPlayer.h"

namespace Rtt
{
	class LinuxAudioPlayer : public PlatformAudioPlayer
	{
	public:
		LinuxAudioPlayer(const ResourceHandle<lua_State>& handle, LinuxSoundMixer& mixer);
		virtual ~LinuxAudioPlayer();

		virtual bool Load(const char* filePath) override;
		virtual void Play() override;
		virtual void Stop() override;
		virtual void Pause() override;
		virtual void Resume() override;
		virtual void SetVolume(Rtt_Real volume) override;
		virtual Rtt_Real GetVolume() const override;
		virtual void NotificationCallback() override;

	private:
		LinuxSoundMixer& fMixer;
		LinuxSoundMixer::Sound* fSound;
	};
}; // namespace Rtt
