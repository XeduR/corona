//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxAudioPlayer.h"
#include "Rtt_Event.h"

namespace Rtt
{
	LinuxAudioPlayer::LinuxAudioPlayer(const ResourceHandle<lua_State>& handle, LinuxSoundMixer& mixer)
		: PlatformAudioPlayer(handle),
		fMixer(mixer),
		fSound(NULL)
	{
	}

	LinuxAudioPlayer::~LinuxAudioPlayer()
	{
		fMixer.Release(fSound);
	}

	bool LinuxAudioPlayer::Load(const char* filePath)
	{
		// As on Windows, a sound that is still playing goes on to its end beside the new one.
		fMixer.Release(fSound);
		fSound = fMixer.Load(filePath, this);

		return fSound != NULL;
	}

	void LinuxAudioPlayer::Play()
	{
		fMixer.Play(fSound, GetLooping());
	}

	void LinuxAudioPlayer::Stop()
	{
		fMixer.Stop(fSound);
	}

	void LinuxAudioPlayer::Pause()
	{
		fMixer.Pause(fSound);
	}

	void LinuxAudioPlayer::Resume()
	{
		Play();
	}

	void LinuxAudioPlayer::SetVolume(Rtt_Real volume)
	{
		fMixer.SetVolume(Rtt_RealToFloat(volume));
	}

	Rtt_Real LinuxAudioPlayer::GetVolume() const
	{
		return Rtt_FloatToReal(fMixer.GetVolume());
	}

	void LinuxAudioPlayer::NotificationCallback()
	{
		// The scheduler runs this, so the listener is called now. One frame later it could be the listener of the next sound.
		CompletionEvent event;
		CallListener(event.Name(), event);
	}
}; // namespace Rtt
