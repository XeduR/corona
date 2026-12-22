//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxSoundMixer.h"
#include "Rtt_PlatformAudioPlayer.h"
#include "Rtt_PlatformOpenALPlayer.h"
#include "Rtt_Runtime.h"
#include "Rtt_Scheduler.h"
#include "SoundDecoder.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Rtt
{
	// About a tenth of a second of 16-bit stereo at 44.1 kHz.
	static const size_t kBufferSize = 16 * 1024;
	static const int kNumBuffers = 4;

	static const std::chrono::milliseconds kServiceInterval(15);

	// The scheduler deletes this task before the runtime and Lua go away, so no notification can come after that.
	class LinuxSoundMixerTask : public Task
	{
	public:
		LinuxSoundMixerTask(LinuxSoundMixer& mixer)
			: Task(true), fMixer(mixer)
		{
		}

		virtual void operator()(Scheduler& sender) override
		{
			fMixer.Update();
		}

	private:
		LinuxSoundMixer& fMixer;
	};

	struct LinuxSoundMixer::Sound
	{
		enum State
		{
			kStopped,
			kPlaying,
			kPaused
		};

		SoundDecoder_Sample* sample = NULL;
		ALenum format = 0;
		PlatformAudioPlayer* owner = NULL;

		State state = kStopped;
		bool isLooping = false;
		bool isReleased = false;

		// Set to start from the beginning at the next service.
		bool needsRestart = false;

		// Set at the natural end, until the owner has been notified.
		bool hasFinished = false;

		// The rest belongs to the mixer's thread.
		ALuint source = 0;
		ALuint buffers[kNumBuffers] = {};
		std::vector<ALuint> freeBuffers;
		bool isAtEnd = false;
	};

	static ALenum GetALFormat(const SoundDecoder_AudioInfo& info)
	{
		const int bits = info.format & 0xFF;

		if (info.channels < 1 || info.channels > 2 || (bits != 8 && bits != 16))
		{
			return 0;
		}

		if (bits == 8)
		{
			return info.channels == 1 ? AL_FORMAT_MONO8 : AL_FORMAT_STEREO8;
		}

		return info.channels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;
	}

	// The mp3 decoder takes a WAV file that the WAV decoder refuses, such as one with 24 bits, and plays its samples as noise.
	static bool IsNoise(const char* filePath, const SoundDecoder_Sample* sample)
	{
		static const int kFormatTagOffset = 20;
		static const int kLayer2 = 0x50;
		static const int kLayer3 = 0x55;

		if (strcmp(sample->decoder->extensions[0], "WAV") == 0)
		{
			return false;
		}

		unsigned char header[kFormatTagOffset + 2] = {};
		FILE* file = fopen(filePath, "rb");

		if (file)
		{
			const size_t size = fread(header, 1, sizeof(header), file);
			fclose(file);

			if (size < sizeof(header))
			{
				return false;
			}
		}

		const int formatTag = header[kFormatTagOffset] | header[kFormatTagOffset + 1] << 8;

		return memcmp(header, "RIFF", 4) == 0 && memcmp(header + 8, "WAVEfmt ", 8) == 0 && formatTag != kLayer2 && formatTag != kLayer3;
	}

	LinuxSoundMixer::LinuxSoundMixer(Runtime& runtime)
		: fDevice(NULL),
		fContext(NULL),
		fIsUnavailable(false),
		fHasWork(false),
		fIsQuitting(false),
		fHasTooManySounds(false),
		fVolume(1.0f)
	{
		// ALmixer frees every open decoder when it quits, so it has to outlive the sounds.
		PlatformOpenALPlayer::RetainInstance();
		SoundDecoder_Init();

		runtime.GetScheduler().Append(new LinuxSoundMixerTask(*this));
	}

	LinuxSoundMixer::~LinuxSoundMixer()
	{
		// An event sound that Lua has let go of deletes itself when it ends. These did not get that far.
		std::vector<PlatformAudioPlayer*> owners;

		{
			std::lock_guard<std::mutex> lock(fMutex);

			for (Sound* sound : fSounds)
			{
				if (sound->owner)
				{
					owners.push_back(sound->owner);
				}
			}
		}

		for (PlatformAudioPlayer* owner : owners)
		{
			Rtt_DELETE(owner);
		}

		CloseDevice();

		fDeadSounds.splice(fDeadSounds.end(), fSounds);
		FreeDeadSounds();

		PlatformOpenALPlayer::ReleaseInstance();
	}

	bool LinuxSoundMixer::OpenDevice()
	{
		if (fContext)
		{
			return true;
		}

		if (fIsUnavailable)
		{
			return false;
		}

		fDevice = alcOpenDevice(NULL);

		if (fDevice && alcIsExtensionPresent(fDevice, "ALC_EXT_thread_local_context"))
		{
			fContext = alcCreateContext(fDevice, NULL);
		}

		if (!fContext)
		{
			Rtt_LogException("WARNING: The media library cannot play sounds, because there is no usable audio device.\n");
			fIsUnavailable = true;
			CloseDevice();
			return false;
		}

		fThread = std::thread(&LinuxSoundMixer::Run, this);
		return true;
	}

	void LinuxSoundMixer::CloseDevice()
	{
		if (fThread.joinable())
		{
			{
				std::lock_guard<std::mutex> lock(fMutex);
				fIsQuitting = true;
			}

			fWake.notify_one();
			fThread.join();
		}

		if (fContext)
		{
			alcDestroyContext(fContext);
			fContext = NULL;
		}

		if (fDevice)
		{
			alcCloseDevice(fDevice);
			fDevice = NULL;
		}
	}

	LinuxSoundMixer::Sound* LinuxSoundMixer::Load(const char* filePath, PlatformAudioPlayer* owner)
	{
		if (!OpenDevice())
		{
			return NULL;
		}

		SoundDecoder_Sample* sample = SoundDecoder_NewSampleFromFile(filePath, NULL, kBufferSize);

		if (!sample)
		{
			Rtt_LogException("WARNING: The media library cannot open the sound file '%s'.\n", filePath);
			return NULL;
		}

		const ALenum format = GetALFormat(sample->actual);

		if (!format || IsNoise(filePath, sample))
		{
			Rtt_LogException("WARNING: The media library cannot play '%s', because it is not a mono or stereo sound with 8 or 16 bits.\n", filePath);
			SoundDecoder_FreeSample(sample);
			return NULL;
		}

		Sound* sound = new Sound;
		sound->sample = sample;
		sound->format = format;
		sound->owner = owner;

		std::lock_guard<std::mutex> lock(fMutex);
		fSounds.push_back(sound);

		return sound;
	}

	void LinuxSoundMixer::Release(Sound* sound)
	{
		if (!sound)
		{
			return;
		}

		{
			std::lock_guard<std::mutex> lock(fMutex);
			sound->owner = NULL;
			sound->isReleased = true;
			sound->isLooping = false;
			sound->hasFinished = false;

			if (sound->state == Sound::kPaused)
			{
				sound->state = Sound::kStopped;
			}

			fHasWork = true;
		}

		fWake.notify_one();
	}

	void LinuxSoundMixer::Play(Sound* sound, bool isLooping)
	{
		if (!sound)
		{
			return;
		}

		{
			std::lock_guard<std::mutex> lock(fMutex);
			sound->isLooping = isLooping;

			if (sound->state == Sound::kStopped)
			{
				sound->needsRestart = true;

				// An end nobody was told about yet belongs to the last run, whose listener has been replaced.
				sound->hasFinished = false;
			}

			sound->state = Sound::kPlaying;
			fHasWork = true;
		}

		fWake.notify_one();
	}

	void LinuxSoundMixer::Pause(Sound* sound)
	{
		if (!sound)
		{
			return;
		}

		{
			std::lock_guard<std::mutex> lock(fMutex);

			if (sound->state == Sound::kPlaying)
			{
				sound->state = Sound::kPaused;
			}

			fHasWork = true;
		}

		fWake.notify_one();
	}

	void LinuxSoundMixer::Stop(Sound* sound)
	{
		if (!sound)
		{
			return;
		}

		{
			std::lock_guard<std::mutex> lock(fMutex);
			sound->state = Sound::kStopped;
			sound->hasFinished = false;
			fHasWork = true;
		}

		fWake.notify_one();
	}

	bool LinuxSoundMixer::IsActive(Sound* sound)
	{
		if (!sound)
		{
			return false;
		}

		std::lock_guard<std::mutex> lock(fMutex);
		return sound->state != Sound::kStopped || sound->hasFinished;
	}

	void LinuxSoundMixer::SetVolume(float volume)
	{
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fVolume = volume;
			fHasWork = true;
		}

		fWake.notify_one();
	}

	void LinuxSoundMixer::Update()
	{
		FreeDeadSounds();

		if (fHasTooManySounds.exchange(false))
		{
			Rtt_LogException("WARNING: The media library cannot play another sound, because too many are playing.\n");
		}

		size_t numSounds = 0;

		{
			std::lock_guard<std::mutex> lock(fMutex);
			numSounds = fSounds.size();
		}

		// A listener can release any sound, so each one is looked up anew.
		while (numSounds-- > 0)
		{
			PlatformAudioPlayer* owner = TakeFinishedOwner();

			if (!owner)
			{
				return;
			}

			owner->NotificationCallback();
		}
	}

	PlatformAudioPlayer* LinuxSoundMixer::TakeFinishedOwner()
	{
		std::lock_guard<std::mutex> lock(fMutex);

		for (Sound* sound : fSounds)
		{
			if (sound->hasFinished)
			{
				sound->hasFinished = false;
				return sound->owner;
			}
		}

		return NULL;
	}

	void LinuxSoundMixer::FreeDeadSounds()
	{
		std::list<Sound*> sounds;

		{
			std::lock_guard<std::mutex> lock(fMutex);
			sounds.swap(fDeadSounds);
		}

		// SoundDecoder keeps an unguarded list of the open samples, so they are only opened and freed on the main thread.
		for (Sound* sound : sounds)
		{
			SoundDecoder_FreeSample(sound->sample);
			delete sound;
		}
	}

	void LinuxSoundMixer::Run()
	{
		typedef ALCboolean (ALC_APIENTRY *SetThreadContext)(ALCcontext*);
		SetThreadContext setThreadContext = (SetThreadContext)alcGetProcAddress(fDevice, "alcSetThreadContext");
		setThreadContext(fContext);

		std::unique_lock<std::mutex> lock(fMutex);

		while (!fIsQuitting)
		{
			alListenerf(AL_GAIN, fVolume);
			fHasWork = false;

			auto isWoken = [this] { return fHasWork || fIsQuitting; };

			if (ServiceSounds())
			{
				fWake.wait_for(lock, kServiceInterval, isWoken);
			}
			else
			{
				fWake.wait(lock, isWoken);
			}
		}

		for (Sound* sound : fSounds)
		{
			DestroySource(*sound);
		}

		setThreadContext(NULL);
	}

	/// Returns true while a sound is playing.
	bool LinuxSoundMixer::ServiceSounds()
	{
		bool isPlaying = false;

		for (auto iterator = fSounds.begin(); iterator != fSounds.end();)
		{
			Sound* sound = *iterator;
			ServiceSound(*sound);

			if (sound->isReleased && sound->state == Sound::kStopped)
			{
				DestroySource(*sound);
				fDeadSounds.push_back(sound);
				iterator = fSounds.erase(iterator);
				continue;
			}

			isPlaying = isPlaying || sound->state == Sound::kPlaying;
			++iterator;
		}

		return isPlaying;
	}

	void LinuxSoundMixer::ServiceSound(Sound& sound)
	{
		if (sound.state == Sound::kStopped)
		{
			DestroySource(sound);
			return;
		}

		if (sound.state == Sound::kPaused)
		{
			if (sound.source && !sound.needsRestart)
			{
				alSourcePause(sound.source);
			}

			return;
		}

		if (sound.needsRestart)
		{
			sound.needsRestart = false;
			DestroySource(sound);

			alGetError();
			alGenSources(1, &sound.source);

			if (alGetError() != AL_NO_ERROR)
			{
				fHasTooManySounds = true;
				sound.source = 0;
				sound.state = Sound::kStopped;
				return;
			}

			alGenBuffers(kNumBuffers, sound.buffers);
			sound.freeBuffers.assign(sound.buffers, sound.buffers + kNumBuffers);
			sound.isAtEnd = !SoundDecoder_Rewind(sound.sample);
		}

		ALint numProcessed = 0;
		alGetSourcei(sound.source, AL_BUFFERS_PROCESSED, &numProcessed);

		while (numProcessed-- > 0)
		{
			ALuint buffer = 0;
			alSourceUnqueueBuffers(sound.source, 1, &buffer);
			sound.freeBuffers.push_back(buffer);
		}

		while (!sound.freeBuffers.empty() && FillBuffer(sound, sound.freeBuffers.back()))
		{
			alSourceQueueBuffers(sound.source, 1, &sound.freeBuffers.back());
			sound.freeBuffers.pop_back();
		}

		if (sound.freeBuffers.size() == kNumBuffers)
		{
			DestroySource(sound);
			sound.state = Sound::kStopped;
			sound.hasFinished = !sound.isReleased;
			return;
		}

		ALint sourceState = 0;
		alGetSourcei(sound.source, AL_SOURCE_STATE, &sourceState);

		if (sourceState != AL_PLAYING)
		{
			alSourcePlay(sound.source);
		}
	}

	/// Returns false when the sound has no more data.
	bool LinuxSoundMixer::FillBuffer(Sound& sound, unsigned int buffer)
	{
		SoundDecoder_Sample* sample = sound.sample;

		// The second attempt is the start of the next round.
		for (int attempt = 0; attempt < 2; ++attempt)
		{
			if (!sound.isAtEnd)
			{
				const size_t frameSize = sample->actual.channels * (sample->actual.format & 0xFF) / 8;
				size_t size = SoundDecoder_Decode(sample);

				// OpenAL refuses a buffer that ends inside a frame, which a truncated file has.
				size -= size % frameSize;
				sound.isAtEnd = (sample->flags & (SOUND_SAMPLEFLAG_EOF | SOUND_SAMPLEFLAG_ERROR)) != 0 || size == 0;

				if (size > 0)
				{
					alBufferData(buffer, sound.format, sample->buffer, (ALsizei)size, (ALsizei)sample->actual.rate);
					return true;
				}
			}

			if (!sound.isLooping || !SoundDecoder_Rewind(sample))
			{
				return false;
			}

			sound.isAtEnd = false;
		}

		return false;
	}

	void LinuxSoundMixer::DestroySource(Sound& sound)
	{
		if (!sound.source)
		{
			return;
		}

		alSourceStop(sound.source);
		alSourcei(sound.source, AL_BUFFER, 0);
		alDeleteSources(1, &sound.source);
		alDeleteBuffers(kNumBuffers, sound.buffers);

		sound.source = 0;
		sound.freeBuffers.clear();
	}
}; // namespace Rtt
