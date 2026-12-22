//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxEventSound.h"
#include "Rtt_Event.h"

namespace Rtt
{
	LinuxEventSound::LinuxEventSound(const ResourceHandle<lua_State>& handle, LinuxSoundMixer& mixer)
		: Super(handle),
		fMixer(mixer),
		fSound(NULL),
		fIsInListener(false)
	{
	}

	LinuxEventSound::~LinuxEventSound()
	{
		fMixer.Release(fSound);
	}

	bool LinuxEventSound::Load(const char* filePath)
	{
		fMixer.Release(fSound);
		fSound = fMixer.Load(filePath, this);

		return fSound != NULL;
	}

	void LinuxEventSound::Play()
	{
		fMixer.Play(fSound, false);
	}

	void LinuxEventSound::Stop()
	{
		fMixer.Stop(fSound);
	}

	void LinuxEventSound::Pause()
	{
		fMixer.Pause(fSound);
	}

	void LinuxEventSound::Resume()
	{
		Play();
	}

	void LinuxEventSound::SetVolume(Rtt_Real volume)
	{
		fMixer.SetVolume(Rtt_RealToFloat(volume));
	}

	Rtt_Real LinuxEventSound::GetVolume() const
	{
		return Rtt_FloatToReal(fMixer.GetVolume());
	}

	void LinuxEventSound::NotificationCallback()
	{
		CompletionEvent event;

		fIsInListener = true;
		CallListener(event.Name(), event);
		fIsInListener = false;

		ReleaseIfDone();
	}

	void LinuxEventSound::ReleaseOnComplete()
	{
		SetWantsReleaseOnComplete(true);
		ReleaseIfDone();
	}

	void LinuxEventSound::ReleaseIfDone()
	{
		const bool isWaiting = fIsInListener || (HasListener() && fMixer.IsActive(fSound));

		if (WantsReleaseOnComplete() && !isWaiting)
		{
			Rtt_DELETE(this);
		}
	}
}; // namespace Rtt
