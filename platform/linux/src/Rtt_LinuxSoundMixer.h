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
#include "alc.h"
#include <atomic>
#include <condition_variable>
#include <list>
#include <mutex>
#include <thread>

namespace Rtt
{
	class PlatformAudioPlayer;
	class Runtime;

	/// Plays the sounds of the media.* library.
	/// It has an OpenAL device and context of its own, because audio.* controls every source and the listener of ALmixer's context.
	class LinuxSoundMixer
	{
	public:
		struct Sound;

		LinuxSoundMixer(Runtime& runtime);
		~LinuxSoundMixer();

		LinuxSoundMixer(const LinuxSoundMixer&) = delete;
		LinuxSoundMixer& operator=(const LinuxSoundMixer&) = delete;

		/// Opens a sound file. Returns NULL when it cannot be played.
		/// Each time the sound has played to its end, Update() calls the owner's NotificationCallback().
		Sound* Load(const char* filePath, PlatformAudioPlayer* owner);

		/// Gives the sound back. A sound that is playing plays to its end, without another round and without a notification.
		void Release(Sound* sound);

		/// Starts a stopped sound from its beginning and resumes a paused one.
		void Play(Sound* sound, bool isLooping);
		void Pause(Sound* sound);
		void Stop(Sound* sound);

		/// True until the owner has been told that the sound ended.
		bool IsActive(Sound* sound);

		void SetVolume(float volume);
		float GetVolume() const { return fVolume; }

		/// Notifies the owners of finished sounds and frees the released ones.
		void Update();

	private:
		bool OpenDevice();
		void CloseDevice();
		void FreeDeadSounds();
		PlatformAudioPlayer* TakeFinishedOwner();
		void Run();
		bool ServiceSounds();
		void ServiceSound(Sound& sound);
		bool FillBuffer(Sound& sound, unsigned int buffer);
		void DestroySource(Sound& sound);

		ALCdevice* fDevice;
		ALCcontext* fContext;
		bool fIsUnavailable;

		std::thread fThread;
		std::mutex fMutex;
		std::condition_variable fWake;
		bool fHasWork;
		bool fIsQuitting;
		std::atomic<bool> fHasTooManySounds;
		std::atomic<float> fVolume;

		std::list<Sound*> fSounds;
		std::list<Sound*> fDeadSounds;
	};
}; // namespace Rtt
