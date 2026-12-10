/*
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef PVZP_SEXYAPPFRAMEWORK_SOUND_SDLSOUNDMANAGER_H
#define PVZP_SEXYAPPFRAMEWORK_SOUND_SDLSOUNDMANAGER_H

#include "SoundManager.h"
#include <memory>
#include <atomic>
#include <mutex>
#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>
#include <cstdint>

namespace Sexy
{

class SDLSoundInstance;

class SDLSoundManager : public SoundManager
{
	friend class SDLSoundInstance;

protected:
	MIX_Mixer* mMixer;
	bool mInitializedMixer;
	std::atomic<MIX_Audio*> mSourceSounds[MAX_SOURCE_SOUNDS];
	std::atomic<int> mSourceDurationMs[MAX_SOURCE_SOUNDS];
	std::string mSourceFileNames[MAX_SOURCE_SOUNDS];
	double mBaseVolumes[MAX_SOURCE_SOUNDS];
	int mBasePans[MAX_SOURCE_SOUNDS];
	std::unique_ptr<SDLSoundInstance> mPlayingSounds[MAX_CHANNELS];
	double mMasterVolume;
	uint64_t mLastReleaseTick;
#ifdef PVZP_LOW_MEMORY
	std::mutex mAudioSourceMutex;
	size_t mSourceDecodedBytes[MAX_SOURCE_SOUNDS]{};
	uint64_t mSourceLastUsed[MAX_SOURCE_SOUNDS]{};
	uint64_t mAudioUseCounter = 0;
	size_t mTotalDecodedBytes = 0;
#endif

protected:
	int FindFreeChannel();
	bool DecodeSound(intptr_t theSfxID, const std::string& theFilename);
	bool AttachAudio(intptr_t theSfxID, MIX_Track* theTrack, int& theDurationMs);
#ifdef PVZP_LOW_MEMORY
	bool LoadSoundImpl(intptr_t theSfxID, const std::string& theFilename);
	void ReleaseDecodedAudio(intptr_t theSfxID);
	void EvictAudioCache(intptr_t theKeepSfxID);
#endif
	void ReleaseFreeChannels();

public:
	SDLSoundManager();
	~SDLSoundManager() override;

	MIX_Mixer* GetMixer() const { return mMixer; }
	bool Initialized() override;

	bool LoadSound(intptr_t theSfxID, const std::string& theFilename) override;
	intptr_t LoadSound(const std::string& theFilename) override;
	void ReleaseSound(intptr_t theSfxID) override;

	void SetVolume(double theVolume) override;
	bool SetBaseVolume(intptr_t theSfxID, double theBaseVolume) override;
	bool SetBasePan(intptr_t theSfxID, int theBasePan) override;

	SoundInstance* GetSoundInstance(intptr_t theSfxID) override;

	void ReleaseSounds() override;
	void ReleaseChannels() override;

	double GetMasterVolume() override;
	void SetMasterVolume(double theVolume) override;

	void Flush() override;
	void StopAllSounds() override;
	intptr_t GetFreeSoundId() override;
	int GetNumSounds() override;
};

}

#endif //PVZP_SEXYAPPFRAMEWORK_SOUND_SDLSOUNDMANAGER_H
