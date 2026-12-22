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
#include "Rtt_PlatformEventSound.h"

namespace Rtt
{
	class LinuxEventSound : public PlatformEventSound
	{
	public:
		typedef PlatformEventSound Super;

		LinuxEventSound(const ResourceHandle<lua_State>& handle, LinuxSoundMixer& mixer);
		virtual ~LinuxEventSound();

		virtual bool Load(const char* filePath) override;
		virtual void Play() override;
		virtual void Stop() override;
		virtual void Pause() override;
		virtual void Resume() override;
		virtual void SetVolume(Rtt_Real volume) override;
		virtual Rtt_Real GetVolume() const override;
		virtual void NotificationCallback() override;

		/// Deletes this object, but not before its listener has been called for the sound that plays now.
		virtual void ReleaseOnComplete() override;

	private:
		void ReleaseIfDone();

		LinuxSoundMixer& fMixer;
		LinuxSoundMixer::Sound* fSound;
		bool fIsInListener;
	};
}; // namespace Rtt
