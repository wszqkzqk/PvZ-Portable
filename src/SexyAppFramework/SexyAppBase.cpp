/*
 * Portions of this file are based on the PopCap Games Framework
 * Copyright (C) 2005-2009 PopCap Games, Inc.
 *
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later AND LicenseRef-PopCap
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

//#define SEXY_TRACING_ENABLED
//#define SEXY_PERF_ENABLED
//#define SEXY_MEMTRACE

#include <string>
#include <string_view>
#include <fstream>
#include <time.h>
#include <math.h>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <memory>
#include <system_error>
#include <tuple>
#include <format>
#include "FileSystem.h"
#include "misc/FileDialog.h"

#include <SDL3/SDL.h>

#ifdef __SWITCH__
#include <switch.h>
#include <locale>
#include <codecvt>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

#include "SexyAppBase.h"
#include "widget/WidgetManager.h"
#include "widget/Widget.h"
#include "misc/Debug.h"
#include "misc/Log.h"
#include "misc/KeyCodes.h"
#include "graphics/GLInterface.h"
#include "graphics/GLImage.h"
#include "graphics/MemoryImage.h"
#include "widget/Dialog.h"
#include "imagelib/ImageLib.h"
#include "sound/SDLSoundManager.h"
#include "sound/SDLSoundInstance.h"
#include "misc/Rect.h"
#include "misc/PropertiesParser.h"
#include "misc/PerfTimer.h"
#include "misc/MTRand.h"
#include "misc/ResourceManager.h"
#include "sound/SDLMusicInterface.h"
#include <mutex>
#include "misc/Debug.h"
#include "paklib/PakInterface.h"
#include "sound/DummyMusicInterface.h"
#include "misc/RegEmu.h"
#include "graphics/Graphics.h"

using namespace Sexy;

constexpr int DEMO_FILE_ID = 0x42BEEF78;
constexpr int DEMO_VERSION = 8; // v8: drop unused VSync/video-data, sync/assert, marker, and registry-erase records
constexpr uint32_t DEMO_DRAW_INTERVAL_MS = 100; // 10 Hz wall-clock redraw cadence during demo playback

SexyAppBase* Sexy::gSexyAppBase = nullptr;

static bool gScreenSaverActive = false;

#ifndef SPI_GETSCREENSAVERRUNNING
#define SPI_GETSCREENSAVERRUNNING 114
#endif

static SDL_SystemCursor CursorNumToSystemCursor(int theCursorNum)
{
	switch (theCursorNum)
	{
		case CURSOR_HAND:
			return SDL_SYSTEM_CURSOR_POINTER;
		case CURSOR_TEXT:
			return SDL_SYSTEM_CURSOR_TEXT;
		case CURSOR_CIRCLE_SLASH:
			return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
		case CURSOR_SIZEALL:
			return SDL_SYSTEM_CURSOR_MOVE;
		case CURSOR_SIZENESW:
			return SDL_SYSTEM_CURSOR_NESW_RESIZE;
		case CURSOR_SIZENS:
			return SDL_SYSTEM_CURSOR_NS_RESIZE;
		case CURSOR_SIZENWSE:
			return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
		case CURSOR_SIZEWE:
			return SDL_SYSTEM_CURSOR_EW_RESIZE;
		case CURSOR_WAIT:
			return SDL_SYSTEM_CURSOR_WAIT;
		case CURSOR_DRAGGING:
		case CURSOR_POINTER:
		case CURSOR_NONE:
		default:
			return SDL_SYSTEM_CURSOR_DEFAULT;
	}
}

#ifdef __EMSCRIPTEN__
static void EmscriptenDeferredDoExit(void* arg)
{
	SexyAppBase* app = static_cast<SexyAppBase*>(arg);
	if (app != nullptr)
		app->Shutdown();
}
#endif

SexyAppBase::SexyAppBase()
{
	gSexyAppBase = this;

	mNotifyGameMessage = 0;

#ifdef PVZP_DEBUG
	mOnlyAllowOneCopyToRun = false;
#else
	mOnlyAllowOneCopyToRun = true;
#endif

	mFullScreenPageFlip = true; // should we page flip in fullscreen?
	mTimeLoaded = static_cast<uint32_t>(SDL_GetTicks());
	mSEHOccured = false;
	mProdName = "Product";
	mTitle = "SexyApp";
	mShutdown = false;
	mExitToTop = false;
	mWidth = 640;
	mHeight = 480;
	mFullscreenBits = 16;
#if defined(SDL_PLATFORM_IOS) || (defined(__ANDROID__) && !defined(__TERMUX__)) || defined(__SWITCH__)
	mIsWindowed = false;
#else
	mIsWindowed = true;
#endif
	mFullScreenWindow = false;
	mPreferredX = -1;
	mPreferredY = -1;
	mIsScreenSaver = false;
	mAllowMonitorPowersave = true;
	mFrameTime = 10;
	mNonDrawCount = 0;
	mDrawCount = 0;
	mSleepCount = 0;
	mUpdateCount = 0;
	mStartTick = 0;
	mUpdateAppState = 0;
	mUpdateAppDepth = 0;
	mUpdateFTimeAcc = 0.0;
	mHasPendingDraw = true;
	mIsDrawing = false;
	mLastTimeCheck = 0;
	mUpdateMultiplier = 1;
	mCursorNum = CURSOR_POINTER;
	mGameCursorPref = false;
	mGamepadCursorActive = false;
	mGameCursorX = 0.0f;
	mGameCursorY = 0.0f;
	mMouseIn = false;
	mRunning = false;
	mActive = true;
	mProcessInTimer = false;
	mMinimized = false;
	mPhysMinimized = false;
	mIsDisabled = false;
	mLoaded = false;
	mYieldMainThread = false;
	mLoadingFailed = false;
	mLoadingThreadStarted = false;
	mAutoStartLoadingThread = true;
	mLoadingThreadCompleted = false;
	mCursorThreadRunning = false;
	mNumLoadingThreadTasks = 0;
	mCompletedLoadingThreadTasks = 0;
	mLastDrawTick = static_cast<uint32_t>(SDL_GetTicks());
	mNextDrawTick = static_cast<uint32_t>(SDL_GetTicks());
#if defined(SDL_PLATFORM_IOS) || (defined(__ANDROID__) && !defined(__TERMUX__)) || defined(__SWITCH__)
	mForceFullscreen = true;
#else
	mForceFullscreen = false;
#endif
	mForceWindowed = false;
	mHasFocus = true;
	mIsOpeningURL = false;
	mInitialized = false;
	mLastShutdownWasGraceful = true;
	mReadFromRegistry = false;
	mCmdLineParsed = false;
	mSkipSignatureChecks = false;
	mCtrlDown = false;
	mAltDown = false;
	mAllowAltEnter = true;
	mCleanupSharedImages.store(false, std::memory_order_relaxed);
	mStandardWordWrap = true;
	mbAllowExtendedChars = true;
	mEnableMaximizeButton = false;
	mWriteToSexyCache = true;
	mSexyCacheBuffers = false;

	mMusicVolume = 0.85;
	mSfxVolume = 0.85;
	mDemoMusicVolume = mDemoSfxVolume = 0.0;
	mMuteCount = 0;
	mAutoMuteCount = 0;
	mMuteOnLostFocus = false;
	mDrawTime = 0;
	mScreenBltTime = 0;
	mAlphaDisabled = false;
	mDebugKeysEnabled = false;
	mNoSoundNeeded = false;
	mWantFMod = false;

	mUserChanged3DSetting = false;
	mAutoEnable3D = false;
	mArgc = 0;
	mArgv = nullptr;
	mTest3D = false;
	mMinVidMemory3D = 6;
	mRecommendedVidMemory3D = 14;
	mRelaxUpdateBacklogCount = 0;
	mWidescreenAware = false;
	mEnableWindowAspect = false;
	mWindowAspect.Set(4, 3);
	mIsWideWindow = false;

	int i;

	for (i = 0; i < NUM_CURSORS; i++)
		mSysCursors[i] = nullptr;

	for (i = 0; i < 256; i++)
		mAdd8BitMaxTable[i] = i;

	for (i = 256; i < 512; i++)
		mAdd8BitMaxTable[i] = 255;

	// Set default strings.  Init could read in overrides from partner.xml
	SetString("DIALOG_BUTTON_OK",		"OK");
	SetString("DIALOG_BUTTON_CANCEL","CANCEL");

	SetString("UPDATE_CHECK_TITLE",		"Update Check");
	SetString("UPDATE_CHECK_BODY",		"Checking if there are any updates available for this product ...");

	SetString("UP_TO_DATE_TITLE",		"Up to Date");
	SetString("UP_TO_DATE_BODY",		"There are no updates available for this product at this time.");
	SetString("NEW_VERSION_TITLE",		"New Version");
	SetString("NEW_VERSION_BODY",		"There is an update available for this product.  Would you like to visit the web site to download it?");

	mDemoPrefix = "sexyapp";
	mDemoFileName = mDemoPrefix + ".dmo";
	mHasCustomDemoFile = false;
	mDemoRecordFileLimit = 0;
	mDemoPlayIndex = 0;
	mDemoPlaySpeed = 1.0;
	mDemoPlayPaused = false;
	mDemoStepCountdown = 0;
	mDemoLastDrawTick = 0;
	mPlayingDemoBuffer = false;
	mManualShutdown = false;
	mRecordingDemoBuffer = false;
	mLastDemoMouseX = 0;
	mLastDemoMouseY = 0;
	mLastDemoUpdateCnt = 0;
	mDemoStartTime = 0;
	mDemoTimeZoneOffset = 0;
	mDemoNeedsCommand = true;
	mDemoLoadingComplete = false;
	mDemoCmdNum = 0;
	mDemoCmdBitPos = 0;
	mDemoCmdUpdateCnt = 0;
	mDemoQueuedSince = 0;
	mDemoCommandQueued = false;

	mWidgetManager = std::make_unique<WidgetManager>(this);
	mResourceManager = std::make_unique<ResourceManager>(this);

	mPrimaryThreadId = std::this_thread::get_id();

	mTabletPC = false;
}

SexyAppBase::~SexyAppBase()
{
	Shutdown();

	WaitForLoadingThread();

	DialogMap::iterator aDialogItr = mDialogMap.begin();
	while (aDialogItr != mDialogMap.end())
	{
		mWidgetManager->RemoveWidget(aDialogItr->second);
		delete aDialogItr->second;
		++aDialogItr;
	}
	mDialogMap.clear();
	mDialogList.clear();

	SharedImageMap::iterator aSharedImageItr = mSharedImageMap.begin();
	while (aSharedImageItr != mSharedImageMap.end())
	{
		SharedImage* aSharedImage = &aSharedImageItr->second;
		DBG_ASSERTE(aSharedImage->mRefCount == 0);
		delete aSharedImage->mImage;
		mSharedImageMap.erase(aSharedImageItr++);
	}

	for (int aCursorIdx = 0; aCursorIdx < NUM_CURSORS; aCursorIdx++)
	{
		if (mSysCursors[aCursorIdx] != nullptr)
		{
			SDL_DestroyCursor(mSysCursors[aCursorIdx]);
			mSysCursors[aCursorIdx] = nullptr;
		}
	}

	gSexyAppBase = nullptr;

	WriteDemoBuffer();
}

void SexyAppBase::ClearUpdateBacklog(bool relaxForASecond)
{
	mLastTimeCheck = static_cast<uint32_t>(SDL_GetTicks());
	mUpdateFTimeAcc = 0.0;

	if (relaxForASecond)
		mRelaxUpdateBacklogCount = 1000;
}

bool SexyAppBase::IsScreenSaver()
{
	return mIsScreenSaver;
}

bool SexyAppBase::AppCanRestore()
{
	return !mIsDisabled;
}

bool SexyAppBase::ReadDemoBuffer(std::string &theError)
{
	theError = "Invalid demo file.";

	size_t aSize = 0;
	std::unique_ptr<uint8_t, decltype(&SDL_free)> aData(static_cast<uint8_t*>(SDL_LoadFile(mDemoFileName.c_str(), &aSize)), &SDL_free);
	if (!aData)
	{
		theError = "Demo file not found: " + mDemoFileName;
		return false;
	}

	size_t aPos = 0;
	auto readBytes = [&](void* theDst, size_t theLen) {
		if (theLen > aSize - aPos)
			return false;
		std::memcpy(theDst, aData.get() + aPos, theLen);
		aPos += theLen;
		return true;
	};
	auto readU16 = [&](uint16_t& theVal) {
		if (!readBytes(&theVal, sizeof(theVal)))
			return false;
		theVal = FromLE16(theVal);
		return true;
	};
	auto readU32 = [&](uint32_t& theVal) {
		if (!readBytes(&theVal, sizeof(theVal)))
			return false;
		theVal = FromLE32(theVal);
		return true;
	};
	auto readU64 = [&](uint64_t& theVal) {
		if (!readBytes(&theVal, sizeof(theVal)))
			return false;
		theVal = FromLE64(theVal);
		return true;
	};

	uint32_t aFileID = 0;
	if (!readU32(aFileID))
		return false;
	DBG_ASSERTE(aFileID == DEMO_FILE_ID);
	if (aFileID != DEMO_FILE_ID)
		return false;

	uint32_t aVersion = 0;
	if (!readU32(aVersion))
		return false;
	if (aVersion != DEMO_VERSION)
	{
		theError = "Incompatible demo file version.";
		return false;
	}

	uint32_t aTimeZoneOffsetLE = 0;
	if (!readU32(mRandSeed) || !readU64(mDemoStartTime) || !readU32(aTimeZoneOffsetLE))
		return false;
	SRand(mRandSeed);
	mDemoTimeZoneOffset = static_cast<int32_t>(aTimeZoneOffsetLE);

	// Recorded program version (empty in older files); unknown or mismatched versions only warn.
	uint16_t aStrLen = 0;
	if (!readU16(aStrLen) || aStrLen > aSize - aPos)
		return false;
	const std::string aRecordedVersion(reinterpret_cast<const char*>(aData.get() + aPos), aStrLen);
	aPos += aStrLen;
	if (aRecordedVersion.empty())
		Sexy::LogInfoLn("Demo has no program version tag; replay may diverge.");
	else if (mProductVersion != aRecordedVersion)
		Sexy::LogInfoLn("Demo was recorded with a different program version (recorded: {}, current: {}); replay may diverge.", aRecordedVersion, mProductVersion);

	uint32_t aDemoLengthLE = 0; // unused by playback; consumed only to keep the stream aligned
	if (!readU32(aDemoLengthLE) || aPos >= aSize)
		return false;

	mDemoBuffer.WriteBytes(aData.get() + aPos, static_cast<int>(aSize - aPos));
	mDemoBuffer.SeekFront();
	return true;
}

// Seconds since 1970-01-01 00:00 for broken-down fields, timezone-agnostic
static inline int64_t DemoWallSeconds(const tm& theTM)
{
	auto aDays = std::chrono::sys_days{std::chrono::year{theTM.tm_year + 1900} / (theTM.tm_mon + 1) / theTM.tm_mday};
	return aDays.time_since_epoch().count() * 86400LL + theTM.tm_hour * 3600 + theTM.tm_min * 60 + theTM.tm_sec;
}

bool SexyAppBase::BeginDemoSession(bool theRecord, const std::string& theFileName, std::string& theError)
{
	mDemoBuffer.Clear();
	mDemoFileName = theFileName;
	mHasCustomDemoFile = true;
	mRecordingDemoBuffer = theRecord;
	mPlayingDemoBuffer = !theRecord;
	mDemoNeedsCommand = true;
	mLastDemoUpdateCnt = 0;
	mLastDemoMouseX = 0;
	mLastDemoMouseY = 0;
	mMouseIn = false;
	mUpdateCount = 0;
	mUpdateFTimeAcc = 0.0;
	mLastTimeCheck = static_cast<uint32_t>(SDL_GetTicks());

	if (mPlayingDemoBuffer && !ReadDemoBuffer(theError))
	{
		mPlayingDemoBuffer = false;
		return false;
	}

	// System pickers may leave the app backgrounded/unfocused; playback ignores real focus events.
	mHasFocus = false;
	mMinimized = false;
	mActive = true;
	RehupFocus();
	ClearKeysDown();
	// Match a fresh process so RehupMouse() cannot fire unrecorded hover RNG from Setup's cursor position.
	mWidgetManager->MouseExit(mWidgetManager->mLastMouseX, mWidgetManager->mLastMouseY);
	mWidgetManager->mLastMouseX = 0;
	mWidgetManager->mLastMouseY = 0;
	if (mPlayingDemoBuffer)
		SetGamepadCursorActive(false);

	ReadFromRegistry();

	if (mRecordingDemoBuffer)
	{
		mRandSeed = static_cast<uint32_t>(SDL_GetTicks());
		SRand(mRandSeed);
		time_t aNow = time(nullptr);
		mDemoStartTime = static_cast<uint64_t>(aNow);
		tm aLocalTM = *localtime(&aNow);
		mDemoTimeZoneOffset = static_cast<int32_t>(DemoWallSeconds(aLocalTM) - aNow);
	}

	if (mPlayingDemoBuffer)
	{
		if (mWindow)
			SetFullscreen(!mIsWindowed);
		UpdateDemoWindowTitle();
	}
	SetSfxVolume(mSfxVolume);
	SetMusicVolume(mMusicVolume);
	ApplyGameCursor();
	return true;
}

void SexyAppBase::UpdateDemoWindowTitle()
{
#ifndef __SWITCH__
	if (!mWindow)
		return;

	const std::string aState = mDemoPlayPaused ? "Paused" : (mDemoPlaySpeed > 0.0 ? std::format("{:g}x", mDemoPlaySpeed) : "Max");
	SDL_SetWindowTitle(mWindow.get(), std::format("{}: Replay [{}]", mTitle, aState).c_str());
#endif
}

void SexyAppBase::SetDemoPlaySpeed(double theSpeed)
{
	mDemoPlaySpeed = theSpeed;
	if (mPlayingDemoBuffer)
	{
		mUpdateMultiplier = theSpeed > 0.0 ? theSpeed : 1.0;
		mUpdateFTimeAcc = 0.0;
		mLastTimeCheck = static_cast<uint32_t>(SDL_GetTicks());
		UpdateDemoWindowTitle();
#ifdef __EMSCRIPTEN__
		EM_ASM({ if (Module.onDemoSpeedChange) Module.onDemoSpeedChange($0); }, theSpeed);
#endif
	}
}

void SexyAppBase::SetDemoPlayPaused(bool thePaused)
{
	if (!mPlayingDemoBuffer || mDemoPlayPaused == thePaused)
		return;

	mDemoPlayPaused = thePaused;
	mDemoStepCountdown = 0;
	mUpdateFTimeAcc = 0.0;
	mLastTimeCheck = static_cast<uint32_t>(SDL_GetTicks());
	mHasPendingDraw = true;
	if (MIX_Mixer* aMixer = mSoundManager ? static_cast<SDLSoundManager*>(mSoundManager.get())->GetMixer() : nullptr)
	{
		const auto aDevice = static_cast<SDL_AudioDeviceID>(
			SDL_GetNumberProperty(MIX_GetMixerProperties(aMixer), MIX_PROP_MIXER_DEVICE_NUMBER, 0));
		if (aDevice)
		{
			if (thePaused)
				SDL_PauseAudioDevice(aDevice);
			else
				SDL_ResumeAudioDevice(aDevice);
		}
	}
	UpdateDemoWindowTitle();
#ifdef __EMSCRIPTEN__
	EM_ASM({ if (Module.onDemoPauseChange) Module.onDemoPauseChange($0); }, thePaused ? 1 : 0);
#endif
}

// Matches the reserved automatic naming pattern: theDemoPrefix + "-YYYYMMDD-HHMMSS[-N].dmo"
static bool IsStampedDemoFileName(std::string_view theDemoPrefix, std::string_view theName)
{
	const size_t aStampLen = theDemoPrefix.size() + 16; // "-YYYYMMDD-HHMMSS"
	if (theName.size() < aStampLen + 4 || !theName.starts_with(theDemoPrefix) || !theName.ends_with(".dmo"))
		return false;

	auto aDigits = [](std::string_view theStr) {
		return !theStr.empty() && std::all_of(theStr.begin(), theStr.end(), [](char c) { return c >= '0' && c <= '9'; });
	};
	const std::string_view aStamp(theName.data() + theDemoPrefix.size(), 16);
	if (aStamp[0] != '-' || aStamp[9] != '-' || !aDigits(aStamp.substr(1, 8)) || !aDigits(aStamp.substr(10, 6)))
		return false;

	const std::string_view aSuffix(theName.data() + aStampLen, theName.size() - aStampLen - 4);
	return aSuffix.empty() || (aSuffix[0] == '-' && aDigits(aSuffix.substr(1)));
}

static std::vector<std::string> FindDemoFiles(std::string_view theDemoPrefix, bool theStampedOnly = false)
{
	std::vector<std::string> aFiles;

	const std::string aFilter = std::string(theDemoPrefix) + '-';
	std::error_code anError;
	for (const std::filesystem::directory_entry& anEntry : std::filesystem::directory_iterator(".", anError))
	{
		std::error_code aTypeError;
		std::string aName = PathToU8(anEntry.path().filename());
		if (anEntry.is_regular_file(aTypeError) && aName.starts_with(aFilter) && aName.ends_with(".dmo") &&
			(!theStampedOnly || IsStampedDemoFileName(theDemoPrefix, aName))) // automatic management is stamped-only; playback is permissive
			aFiles.push_back(aName);
	}

	const size_t aStampLen = theDemoPrefix.size() + 16; // "-YYYYMMDD-HHMMSS"
	auto aKeyOf = [aStampLen](const std::string& theName) {
		return std::make_tuple(std::string_view(theName).substr(0, aStampLen), theName.size(), std::string_view(theName));
	};
	std::sort(aFiles.begin(), aFiles.end(), [&aKeyOf](const std::string& theA, const std::string& theB) {
		return aKeyOf(theA) > aKeyOf(theB); // stamp, then longer (suffixed) name, then lexicographic
	});
	return aFiles;
}

void SexyAppBase::WriteDemoBuffer()
{
	if (!mRecordingDemoBuffer)
		return;

	SDL_IOStream* aIo = SDL_IOFromFile(mDemoFileName.c_str(), "wb");
	if (!aIo)
	{
		Sexy::LogErrorLn("Failed to write demo file {}: {}", mDemoFileName, SDL_GetError());
		return;
	}

	InvalidateFileCache();
	// Demo file format is little-endian; ToLE*/FromLE* are no-ops on little-endian machines
	const uint32_t aFileID = ToLE32(DEMO_FILE_ID);
	const uint32_t aVersion = ToLE32(DEMO_VERSION);
	const uint32_t aRandSeed = ToLE32(mRandSeed);
	const uint64_t aDemoStartTime = ToLE64(mDemoStartTime);
	const uint32_t aTimeZoneOffsetLE = ToLE32(static_cast<uint32_t>(mDemoTimeZoneOffset));
	const uint16_t aStrLen = ToLE16(static_cast<uint16_t>(mProductVersion.size()));
	const uint32_t aDemoLength = ToLE32(static_cast<uint32_t>(mUpdateCount));
	const size_t aPayloadSize = static_cast<size_t>(mDemoBuffer.GetDataLen());

	bool aOk = SDL_WriteIO(aIo, &aFileID, sizeof(aFileID)) == sizeof(aFileID)
		&& SDL_WriteIO(aIo, &aVersion, sizeof(aVersion)) == sizeof(aVersion)
		&& SDL_WriteIO(aIo, &aRandSeed, sizeof(aRandSeed)) == sizeof(aRandSeed)
		&& SDL_WriteIO(aIo, &aDemoStartTime, sizeof(aDemoStartTime)) == sizeof(aDemoStartTime)
		&& SDL_WriteIO(aIo, &aTimeZoneOffsetLE, sizeof(aTimeZoneOffsetLE)) == sizeof(aTimeZoneOffsetLE)
		&& SDL_WriteIO(aIo, &aStrLen, sizeof(aStrLen)) == sizeof(aStrLen)
		&& SDL_WriteIO(aIo, mProductVersion.data(), mProductVersion.size()) == mProductVersion.size()
		&& SDL_WriteIO(aIo, &aDemoLength, sizeof(aDemoLength)) == sizeof(aDemoLength)
		&& SDL_WriteIO(aIo, mDemoBuffer.GetDataPtr(), aPayloadSize) == aPayloadSize;
	aOk = SDL_CloseIO(aIo) && aOk;
	if (!aOk)
	{
		Sexy::LogErrorLn("Failed to write demo file {}: {}", mDemoFileName, SDL_GetError());
		return;
	}

	// Prune only files matching the automatic naming pattern; explicit targets never trigger retention
	if (mDemoRecordFileLimit != 0 && !mHasCustomDemoFile && IsStampedDemoFileName(mDemoPrefix, mDemoFileName))
	{
		auto aDemoFiles = FindDemoFiles(mDemoPrefix, true);
		for (size_t i = mDemoRecordFileLimit; i < aDemoFiles.size(); ++i)
			EraseDiskFile(PathFromU8(aDemoFiles[i]));
	}
}

Dialog* SexyAppBase::NewDialog(int theDialogId, bool isModal, const std::string& theDialogHeader, const std::string& theDialogLines, const std::string& theDialogFooter, int theButtonMode)
{
	Dialog* aDialog = new Dialog(nullptr, nullptr, theDialogId, isModal, theDialogHeader,	theDialogLines, theDialogFooter, theButtonMode);
	return aDialog;
}

Dialog* SexyAppBase::DoDialog(int theDialogId, bool isModal, const std::string& theDialogHeader, const std::string& theDialogLines, const std::string& theDialogFooter, int theButtonMode)
{
	KillDialog(theDialogId);

	Dialog* aDialog = NewDialog(theDialogId, isModal, theDialogHeader, theDialogLines, theDialogFooter, theButtonMode);

	AddDialog(theDialogId, aDialog);

	return aDialog;
}


Dialog*	SexyAppBase::GetDialog(int theDialogId)
{
	DialogMap::iterator anItr = mDialogMap.find(theDialogId);

	if (anItr != mDialogMap.end())
		return anItr->second;

	return nullptr;
}

bool SexyAppBase::KillDialog(int theDialogId, bool removeWidget, bool deleteWidget)
{
	DialogMap::iterator anItr = mDialogMap.find(theDialogId);

	if (anItr != mDialogMap.end())
	{
		Dialog* aDialog = anItr->second;

		// set the result to something else so DoMainLoop knows that the dialog is gone
		// in case nobody else sets mResult
		if (aDialog->mResult == 0x7FFFFFFF)
			aDialog->mResult = 0;

		DialogList::iterator aListItr = std::find(mDialogList.begin(),mDialogList.end(),aDialog);
		if (aListItr != mDialogList.end())
			mDialogList.erase(aListItr);

		mDialogMap.erase(anItr);

		if (removeWidget || deleteWidget)
		{
			mWidgetManager->RemoveWidget(aDialog);
		}

		if (aDialog->IsModal())
		{
			ModalClose();
			mWidgetManager->RemoveBaseModal(aDialog);
		}

		if (deleteWidget)
		{
			SafeDeleteWidget(aDialog);
		}

		return true;
	}

	return false;
}

bool SexyAppBase::KillDialog(int theDialogId)
{
	return KillDialog(theDialogId,true,true);
}

bool SexyAppBase::KillDialog(Dialog* theDialog)
{
	return KillDialog(theDialog->mId);
}

int SexyAppBase::GetDialogCount()
{
	return static_cast<int>(mDialogMap.size());
}

void SexyAppBase::AddDialog(int theDialogId, Dialog* theDialog)
{
	KillDialog(theDialogId);

	if (theDialog->mWidth == 0)
	{
		// Set the dialog position ourselves
		int aWidth = mWidth/2;
		theDialog->Resize((mWidth - aWidth)/2, mHeight / 5, aWidth, theDialog->GetPreferredHeight(aWidth));
	}

	mDialogMap.insert(DialogMap::value_type(theDialogId, theDialog));
	mDialogList.push_back(theDialog);

	mWidgetManager->AddWidget(theDialog);
	if (theDialog->IsModal())
	{
		mWidgetManager->AddBaseModal(theDialog);
		ModalOpen();
	}
}

void SexyAppBase::AddDialog(Dialog* theDialog)
{
	AddDialog(theDialog->mId, theDialog);
}

void SexyAppBase::ModalOpen()
{
}

void SexyAppBase::ModalClose()
{
}

void SexyAppBase::DialogButtonPress(int theDialogId, int theButtonId)
{
	if (theButtonId == Dialog::ID_YES)
		ButtonPress(2000 + theDialogId);
	else if (theButtonId == Dialog::ID_NO)
		ButtonPress(3000 + theDialogId);
}

void SexyAppBase::DialogButtonDepress(int theDialogId, int theButtonId)
{
	if (theButtonId == Dialog::ID_YES)
		ButtonDepress(2000 + theDialogId);
	else if (theButtonId == Dialog::ID_NO)
		ButtonDepress(3000 + theDialogId);
}

void SexyAppBase::GotFocus()
{
}

void SexyAppBase::LostFocus()
{
}

void SexyAppBase::URLOpenFailed([[maybe_unused]] const std::string& theURL)
{
	mIsOpeningURL = false;
}

void SexyAppBase::URLOpenSucceeded([[maybe_unused]] const std::string& theURL)
{
	mIsOpeningURL = false;

	if (mShutdownOnURLOpen)
		Shutdown();
}

bool SexyAppBase::OpenURL(const std::string& theURL, bool shutdownOnOpen)
{
	if ((!mIsOpeningURL) || (theURL != mOpeningURL))
	{
		mShutdownOnURLOpen = shutdownOnOpen;
		mIsOpeningURL = true;
		mOpeningURL = theURL;
		mOpeningURLTime = static_cast<uint32_t>(SDL_GetTicks());
	}

	return true;
}

std::string SexyAppBase::GetProductVersion([[maybe_unused]] const std::string& thePath)
{
	return "0";
}

void SexyAppBase::WaitForLoadingThread()
{
	if (mLoadingThread.joinable())
		mLoadingThread.join();
}

double SexyAppBase::GetLoadingThreadProgress()
{
	if (mLoaded)
		return 1.0;
	if (!mLoadingThreadStarted)
		return 0.0;
	if (mNumLoadingThreadTasks == 0)
		return 0.0;
	return std::min(mCompletedLoadingThreadTasks / static_cast<double>(mNumLoadingThreadTasks), 1.0);
}

bool SexyAppBase::RegistryWrite(const std::string& theValueName, uint32_t theType, const uint8_t* theValue, uint32_t theLength)
{
	if (mCompanyName.empty() || mShortName.empty())
		return false;

	if ((mPlayingDemoBuffer) && IsOnPrimaryThread())
	{
		if (mManualShutdown)
			return true;

		PrepareDemoCommand(true);
		mDemoNeedsCommand = true;

		DBG_ASSERTE(!mDemoIsShortCmd);
		DBG_ASSERTE(mDemoCmdNum == DEMO_REGISTRY_WRITE);

		return mDemoBuffer.ReadNumBits(1, false) != 0;
	}

	if (!regemu::RegistryWrite("SOFTWARE\\" + mCompanyName + "\\" + mShortName, theValueName, theType, theValue, theLength))
	{
		if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
		{
			WriteDemoTimingBlock();
			mDemoBuffer.WriteNumBits(0, 1);
			mDemoBuffer.WriteNumBits(DEMO_REGISTRY_WRITE, 5);
			mDemoBuffer.WriteNumBits(0, 1); // failure
		}

		return false;
	}

	if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
	{
		WriteDemoTimingBlock();
		mDemoBuffer.WriteNumBits(0, 1);
		mDemoBuffer.WriteNumBits(DEMO_REGISTRY_WRITE, 5);
		mDemoBuffer.WriteNumBits(1, 1); // success
	}

	return true;
}

bool SexyAppBase::RegistryWriteString(const std::string& theValueName, const std::string& theString)
{
	return RegistryWrite(theValueName, regemu::REGEMU_SZ, reinterpret_cast<const uint8_t*>(theString.c_str()), static_cast<uint32_t>(theString.length()));
}

bool SexyAppBase::RegistryWriteInteger(const std::string& theValueName, int theValue)
{
	return RegistryWrite(theValueName, regemu::REGEMU_DWORD, reinterpret_cast<const uint8_t*>(&theValue), sizeof(int));
}

bool SexyAppBase::RegistryWriteBoolean(const std::string& theValueName, bool theValue)
{
	int aValue = theValue ? 1 : 0;
	return RegistryWrite(theValueName, regemu::REGEMU_DWORD, reinterpret_cast<const uint8_t*>(&aValue), sizeof(int));
}

void SexyAppBase::WriteToRegistry()
{
	RegistryWriteInteger("MusicVolume", static_cast<int>(mMusicVolume * 100));
	RegistryWriteInteger("SfxVolume", static_cast<int>(mSfxVolume * 100));
	RegistryWriteInteger("Muted", (mMuteCount - mAutoMuteCount > 0) ? 1 : 0);
	RegistryWriteInteger("ScreenMode", mIsWindowed ? 0 : 1);
	RegistryWriteInteger("PreferredX", mPreferredX);
	RegistryWriteInteger("PreferredY", mPreferredY);
	RegistryWriteInteger("CustomCursors", mGameCursorPref ? 1 : 0);
	RegistryWriteInteger("InProgress", 0);
}

bool SexyAppBase::RegistryRead(const std::string& theValueName, uint32_t* theType, uint8_t* theValue, uint32_t* theLength)
{
	if (mCompanyName.empty() || mShortName.empty())
		return false;

	if ((mPlayingDemoBuffer) && IsOnPrimaryThread())
	{
		if (mManualShutdown)
			return false;

		PrepareDemoCommand(true);
		mDemoNeedsCommand = true;

		DBG_ASSERTE(!mDemoIsShortCmd);
		DBG_ASSERTE(mDemoCmdNum == DEMO_REGISTRY_READ);

		bool success = mDemoBuffer.ReadNumBits(1, false) != 0;
		if (!success)
			return false;

		*theType = mDemoBuffer.ReadUInt32();

		const uint32_t aLen = mDemoBuffer.ReadUInt32();
		const uint32_t aCapacity = *theLength;
		*theLength = aLen;

		if (aCapacity >= aLen && (theValue != nullptr || aLen == 0))
		{
			if ((*theType == regemu::REGEMU_DWORD) && (aLen == sizeof(uint32_t)))
			{
				uint32_t aValue = mDemoBuffer.ReadUInt32();
				memcpy(theValue, &aValue, sizeof(aValue));
			}
			else if (aLen > 0)
				mDemoBuffer.ReadBytes(theValue, aLen);
			return true;
		}
		else
		{
			for (uint32_t i = 0; i < aLen; i++)
				mDemoBuffer.ReadByte();
			return false;
		}
	}
	else
	{
		if (regemu::RegistryRead("SOFTWARE\\" + mCompanyName + "\\" + mShortName, theValueName, theType, theValue, theLength))
		{
			if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
			{
				WriteDemoTimingBlock();
				mDemoBuffer.WriteNumBits(0, 1);
				mDemoBuffer.WriteNumBits(DEMO_REGISTRY_READ, 5);
				mDemoBuffer.WriteNumBits(1, 1); // success
				mDemoBuffer.WriteUInt32(*theType);
				mDemoBuffer.WriteUInt32(*theLength);
				if ((*theType == regemu::REGEMU_DWORD) && (*theLength == sizeof(uint32_t)))
				{
					uint32_t aValue;
					memcpy(&aValue, theValue, sizeof(aValue));
					mDemoBuffer.WriteUInt32(aValue);
				}
				else
					mDemoBuffer.WriteBytes(theValue, *theLength);
			}

			return true;
		}

		if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
		{
			WriteDemoTimingBlock();
			mDemoBuffer.WriteNumBits(0, 1);
			mDemoBuffer.WriteNumBits(DEMO_REGISTRY_READ, 5);
			mDemoBuffer.WriteNumBits(0, 1); // failure
		}

		return false;
	}
}

bool SexyAppBase::RegistryReadString(const std::string& theKey, std::string* theString)
{
	char aStr[1024];

	uint32_t aType = 0;
	uint32_t aLen = sizeof(aStr);
	if (!RegistryRead(theKey, &aType, reinterpret_cast<uint8_t*>(aStr), &aLen))
		return false;

	if (aType != regemu::REGEMU_SZ)
		return false;

	if (aLen > 0 && aStr[aLen - 1] == '\0')
		aLen--;
	theString->assign(aStr, aLen);
	return true;
}

bool SexyAppBase::RegistryReadInteger(const std::string& theKey, int* theValue)
{
	uint32_t aType = 0;
	uint32_t aValue = 0;
	uint32_t aLen = sizeof(aValue);
	if (!RegistryRead(theKey, &aType, reinterpret_cast<uint8_t*>(&aValue), &aLen))
		return false;

	if (aType != regemu::REGEMU_DWORD || aLen != sizeof(aValue))
		return false;

	*theValue = aValue;
	return true;
}

bool SexyAppBase::RegistryReadBoolean(const std::string& theKey, bool* theValue)
{
	int aValue;
	if (!RegistryReadInteger(theKey, &aValue))
		return false;

	*theValue = aValue != 0;
	return true;
}

void SexyAppBase::ReadFromRegistry()
{
	mReadFromRegistry = true;

	if (mCompanyName.empty() || mShortName.empty())
		return;

	regemu::SetRegFile(GetAppDataPath("registry.regemu"));

	int anInt;
	if (RegistryReadInteger("MusicVolume", &anInt))
		mMusicVolume = anInt / 100.0;

	if (RegistryReadInteger("SfxVolume", &anInt))
		mSfxVolume = anInt / 100.0;

	if (RegistryReadInteger("Muted", &anInt))
		mMuteCount = anInt;

	// The read must happen on every platform to keep the demo command stream in sync
	if (RegistryReadInteger("ScreenMode", &anInt))
	{
#if !defined(SDL_PLATFORM_IOS) && (!defined(__ANDROID__) || defined(__TERMUX__)) && !defined(__SWITCH__) && !defined(__EMSCRIPTEN__)
		mIsWindowed = anInt == 0;
#endif
	}

	RegistryReadInteger("PreferredX", &mPreferredX);
	RegistryReadInteger("PreferredY", &mPreferredY);

	if (RegistryReadInteger("CustomCursors", &anInt)) // keep reading so .dmo streams stay in sync
		mGameCursorPref = anInt != 0;

	if (RegistryReadInteger("InProgress", &anInt))
		mLastShutdownWasGraceful = anInt == 0;

	if (!IsScreenSaver())
		RegistryWriteInteger("InProgress", 1);
}

bool SexyAppBase::WriteBytesToFile(const std::string& theFileName, const void *theData, size_t theDataLen)
{
	if ((mPlayingDemoBuffer) && IsOnPrimaryThread())
	{
		if (mManualShutdown)
			return true;

		PrepareDemoCommand(true);
		mDemoNeedsCommand = true;

		DBG_ASSERTE(!mDemoIsShortCmd);
		DBG_ASSERTE(mDemoCmdNum == DEMO_FILE_WRITE);

		bool success = mDemoBuffer.ReadNumBits(1, false) != 0;
		if (!success)
			return false;

		return true;
	}

	if (!WriteDiskFile(PathFromU8(theFileName), theData, theDataLen))
	{
		if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
		{
			WriteDemoTimingBlock();
			mDemoBuffer.WriteNumBits(0, 1);
			mDemoBuffer.WriteNumBits(DEMO_FILE_WRITE, 5);
			mDemoBuffer.WriteNumBits(0, 1); // failure
		}

		return false;
	}

	if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
	{
		WriteDemoTimingBlock();
		mDemoBuffer.WriteNumBits(0, 1);
		mDemoBuffer.WriteNumBits(DEMO_FILE_WRITE, 5);
		mDemoBuffer.WriteNumBits(1, 1); // success
	}

	return true;
}

bool SexyAppBase::ReadBufferFromFile(const std::string& theFileName, Buffer* theBuffer)
{
	if ((mPlayingDemoBuffer) && IsOnPrimaryThread())
	{
		if (mManualShutdown)
			return false;

		PrepareDemoCommand(true);
		mDemoNeedsCommand = true;

		DBG_ASSERTE(!mDemoIsShortCmd);
		DBG_ASSERTE(mDemoCmdNum == DEMO_FILE_READ);

		if (mDemoBuffer.ReadNumBits(1, false) == 0)
			return false;

		const uint32_t aLen = mDemoBuffer.ReadUInt32();
		theBuffer->Clear();
		for (uint32_t i = 0; i < aLen; i++)
			theBuffer->WriteByte(mDemoBuffer.ReadByte());
		return true;
	}

	const bool aSuccess = ReadAssetFile(theFileName, theBuffer);
	if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
	{
		WriteDemoTimingBlock();
		mDemoBuffer.WriteNumBits(0, 1);
		mDemoBuffer.WriteNumBits(DEMO_FILE_READ, 5);
		mDemoBuffer.WriteNumBits(aSuccess ? 1 : 0, 1);
		if (aSuccess)
		{
			const int aSize = theBuffer->GetDataLen();
			mDemoBuffer.WriteUInt32(static_cast<uint32_t>(aSize));
			mDemoBuffer.WriteBytes(theBuffer->GetDataPtr(), aSize);
		}
	}
	return aSuccess;
}

bool SexyAppBase::FileExists(const std::string& theFileName)
{
	if ((mPlayingDemoBuffer) && IsOnPrimaryThread())
	{
		if (mManualShutdown)
			return true;

		PrepareDemoCommand(true);
		mDemoNeedsCommand = true;

		DBG_ASSERTE(!mDemoIsShortCmd);
		DBG_ASSERTE(mDemoCmdNum == DEMO_FILE_EXISTS);

		bool success = mDemoBuffer.ReadNumBits(1, false) != 0;
		return success;
	}
	else
	{
		auto aFP = OpenPakFile(theFileName.c_str(), "rb");

		if ((mRecordingDemoBuffer) && IsOnPrimaryThread())
		{
			WriteDemoTimingBlock();
			mDemoBuffer.WriteNumBits(0, 1);
			mDemoBuffer.WriteNumBits(DEMO_FILE_EXISTS, 5);
			mDemoBuffer.WriteNumBits((aFP != nullptr) ? 1 : 0, 1);
		}

		return aFP != nullptr;
	}
}

bool SexyAppBase::EraseFile(const std::string& theFileName)
{
	if (mPlayingDemoBuffer)
		return true;

	return EraseDiskFile(PathFromU8(theFileName));
}

void SexyAppBase::SEHOccured()
{
	SetMusicVolume(0);
	mSEHOccured = true;
	EnforceCursor();
}

void SexyAppBase::GetSEHWebParams(DefinesMap*){}

void SexyAppBase::ShutdownHook()
{
}

void SexyAppBase::Shutdown()
{
	if (std::this_thread::get_id() != mPrimaryThreadId)
	{
		mLoadingFailed = true;
	}
	else if (!mShutdown)
	{
		if (mRecordingDemoBuffer) // every quit path converges here; close the stream before any shutdown IO
		{
			WriteDemoTimingBlock();
			mDemoBuffer.WriteNumBits(0, 1);
			mDemoBuffer.WriteNumBits(DEMO_CLOSE, 5);
		}

		mExitToTop = true;
		mShutdown = true;
		CloseInput();
		ShutdownHook();

		if (mPlayingDemoBuffer)
		{
			//if the music/sfx volume is 0, then it means that in playback
			//someone pressed the "S" key to mute sounds (or that the
			//sound volume was set to 0 in the first place). Out of politeness,
			//return the system sound volume to what it last was in the game.
			SetMusicVolume(mDemoMusicVolume);
			SetSfxVolume(mDemoSfxVolume);
		}

		// Blah

		if (mMusicInterface != nullptr)
			mMusicInterface->StopAllMusic();

		if (mReadFromRegistry)
			WriteToRegistry();

#ifdef __EMSCRIPTEN__
		WriteDemoBuffer();
		// Exit browser fullscreen so the shell page returns to normal layout.
		emscripten_exit_fullscreen();
#endif
	}
}

#ifdef __EMSCRIPTEN__
void SexyAppBase::EmscriptenNotifyExit()
{
	mMusicInterface.reset();
	mSoundManager.reset();
	SDL_Quit();
	EM_ASM({ if (Module.onGameExit) Module.onGameExit(); });
}
#endif

void SexyAppBase::DoExit([[maybe_unused]] int theCode)
{
	if (mPlayingDemoBuffer)
		mManualShutdown = true;

#if defined(__EMSCRIPTEN__)
	if (mRunning)
	{
		emscripten_async_call(EmscriptenDeferredDoExit, this, 0);
	}
	else
	{
		Shutdown();
		EmscriptenNotifyExit();
	}
#elif (defined(__ANDROID__) && !defined(__TERMUX__)) || defined(SDL_PLATFORM_IOS)
	Shutdown();
#else
	exit(theCode);
#endif
}

void SexyAppBase::UpdateFrames()
{
	mUpdateCount++;

	if (!mMinimized)
		mWidgetManager->UpdateFrame();

	mMusicInterface->Update();
	CleanSharedImages();
}

bool SexyAppBase::DoUpdateFrames()
{
	SEXY_AUTO_PERF("SexyAppBase::DoUpdateFrames");

	if (gScreenSaverActive)
		return false;

	if (mPlayingDemoBuffer)
	{
		if ((mLoadingThreadCompleted) && (!mLoaded) && (mDemoLoadingComplete))
		{
			mLoaded = true;
			mYieldMainThread = false;
			LoadingThreadCompleted();
		}

		// a queued command waits on game logic; let the tick advance so it can be claimed or judged diverged
		if ((mLoaded == mDemoLoadingComplete) && ((mUpdateCount != mLastDemoUpdateCnt) || mDemoCommandQueued))
		{
			UpdateFrames();
			return true;
		}

		return false;
	}
	else
	{
		if ((mLoadingThreadCompleted) && (!mLoaded))
		{
			mLoaded = true;
			mYieldMainThread = false;
			LoadingThreadCompleted();

			if (mRecordingDemoBuffer)
			{
				WriteDemoTimingBlock();
				mDemoBuffer.WriteNumBits(0, 1);
				mDemoBuffer.WriteNumBits(DEMO_LOADING_COMPLETE, 5);
			}
		}

		UpdateFrames();
		return true;
	}
}

bool gIsFailing = false;

void SexyAppBase::Redraw(Rect* theClipRect)
{
	SEXY_AUTO_PERF("SexyAppBase::Redraw");

	// Do mIsDrawing check because we could enter here at a bad time if any windows messages
	//  are processed during WidgetManager->Draw
	if ((mIsDrawing) || (mShutdown))
		return;

	if (gScreenSaverActive)
		return;

	if (IsGameCursorVisible())
		mGLInterface->DrawCursor(mCursorNum, mGameCursorX, mGameCursorY);

	mGLInterface->Redraw(theClipRect);
}

bool SexyAppBase::DrawDirtyStuff()
{
	SEXY_AUTO_PERF("SexyAppBase::DrawDirtyStuff");
	MTAutoDisallowRand aDisallowRand;

	if (gIsFailing) // just try to reinit
	{
		Redraw(nullptr);
		mHasPendingDraw = false;
		return false;
	}

	uint32_t aStartTime = static_cast<uint32_t>(SDL_GetTicks());

	if (gScreenSaverActive)
	{
		mHasPendingDraw = false;
		return false;
	}

	mIsDrawing = true;
	bool drewScreen = mWidgetManager->DrawScreen();
	mIsDrawing = false;

	if ((drewScreen || (aStartTime - mLastDrawTick >= 1000)) &&
		(static_cast<int>(aStartTime - mNextDrawTick) >= 0))
	{
		mDrawCount++;

		uint32_t aMidTime = static_cast<uint32_t>(SDL_GetTicks());

		mDrawTime += aMidTime - aStartTime;

		uint32_t aPreScreenBltTime = static_cast<uint32_t>(SDL_GetTicks());
		mLastDrawTick = aPreScreenBltTime;

		if (drewScreen)
			Redraw(nullptr);

		UpdateFTimeAcc();

		uint32_t aEndTime = static_cast<uint32_t>(SDL_GetTicks());

		mScreenBltTime = aEndTime - aPreScreenBltTime;

		if ((mLoadingThreadStarted) && (!mLoadingThreadCompleted))
		{
			int aTotalTime = aEndTime - aStartTime;

			mNextDrawTick += 35 + std::max(aTotalTime, 15);

			if (static_cast<int>(aEndTime - mNextDrawTick) >= 0)
				mNextDrawTick = aEndTime;
		}
		else
			mNextDrawTick = aEndTime;

		mHasPendingDraw = false;

		return true;
	}
	else
	{
		mHasPendingDraw = false;
		return false;
	}
}

void SexyAppBase::LogScreenSaverError([[maybe_unused]] const std::string &theError)
{
	// Screen saver error logging not implemented
}

void SexyAppBase::BeginPopup()
{
	// Begin popup not needed
}

void SexyAppBase::EndPopup()
{
	ClearUpdateBacklog();
	ClearKeysDown();

	if (mWidgetManager->mDownButtons)
	{
		mWidgetManager->DoMouseUps();
	}
}

int SexyAppBase::MsgBox(const std::string& theText, const std::string& theTitle, [[maybe_unused]] int theFlags)
{
	BeginPopup();
	Sexy::LogInfoLn("{}\n===\n{}", theTitle, theText);

#ifdef __SWITCH__
	ErrorApplicationConfig c;
	errorApplicationCreate(&c, theTitle.c_str(), theText.c_str());
	errorApplicationShow(&c);
#endif

	EndPopup();

	return 0;
}

void SexyAppBase::Popup(const std::string& theString)
{
	if (IsScreenSaver())
	{
		LogScreenSaverError(theString);
		return;
	}

	BeginPopup();
	if (!mShutdown)
	{
		Sexy::LogInfoLn("FATAL ERROR\n===\n{}", theString);
#if defined(__SWITCH__)
		ErrorApplicationConfig c;
		errorApplicationCreate(&c, "Fatal error", theString.c_str());
		errorApplicationShow(&c);
#elif defined(__EMSCRIPTEN__)
		EM_ASM({ if (Module.onGameError) Module.onGameError(UTF8ToString($0)); }, theString.c_str());
#else
		if (std::this_thread::get_id() == mPrimaryThreadId)
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FATAL ERROR", theString.c_str(), nullptr);
#endif
	}

	EndPopup();
}


void SexyAppBase::SafeDeleteWidget(Widget* theWidget)
{
	WidgetSafeDeleteInfo aWidgetSafeDeleteInfo;
	aWidgetSafeDeleteInfo.mUpdateAppDepth = mUpdateAppDepth;
	aWidgetSafeDeleteInfo.mWidget = theWidget;
	mSafeDeleteList.push_back(aWidgetSafeDeleteInfo);
}


void SexyAppBase::HandleNotifyGameMessage([[maybe_unused]] int theType)
{
	// Notify game message handling not implemented
}

void SexyAppBase::RehupFocus()
{
	bool wantHasFocus = mActive && !mMinimized;

	if (wantHasFocus != mHasFocus)
	{
		mHasFocus = wantHasFocus;

		if (mHasFocus)
		{
			if (mMuteOnLostFocus)
				Unmute(true);

			mWidgetManager->GotFocus();
			GotFocus();
		}
		else
		{
			if (mMuteOnLostFocus)
				Mute(true);

			mWidgetManager->LostFocus();
			LostFocus();

			mWidgetManager->DoMouseUps();
		}
	}
}

void SexyAppBase::ClearKeysDown()
{
	if (mWidgetManager != nullptr) // fix stuck alt-key problem
	{
		for (int aKeyNum = 0; aKeyNum < 0xFF; aKeyNum++)
			mWidgetManager->mKeyDown[aKeyNum] = false;
	}
	mCtrlDown = false;
	mAltDown = false;
}

void SexyAppBase::WriteDemoTimingBlock()
{
	// Demo writing functions can only be called from the main thread and after SexyAppBase::Init
	DBG_ASSERTE(IsOnPrimaryThread());

	while (mUpdateCount - mLastDemoUpdateCnt > 15)
	{
		mDemoBuffer.WriteNumBits(15, 4);
		mLastDemoUpdateCnt += 15;

		mDemoBuffer.WriteNumBits(0, 1);
		mDemoBuffer.WriteNumBits(DEMO_IDLE, 5);
	}

	mDemoBuffer.WriteNumBits(mUpdateCount - mLastDemoUpdateCnt, 4);
	mLastDemoUpdateCnt = mUpdateCount;
}

int aNumBigMoveMessages = 0;
int aNumSmallMoveMessages = 0;
int aNumTimerMessages = 0;

// Required unused in release mode
bool SexyAppBase::PrepareDemoCommand([[maybe_unused]] bool required)
{
	if (mDemoNeedsCommand)
	{
		mDemoCmdBitPos = mDemoBuffer.mReadBitPos;
		mDemoCmdUpdateCnt = mLastDemoUpdateCnt;
		if (required) // a game-logic call site claimed the queued command
			mDemoCommandQueued = false;

		mLastDemoUpdateCnt += mDemoBuffer.ReadNumBits(4, false);

		mDemoIsShortCmd = mDemoBuffer.ReadNumBits(1, false) == 1;

		if (mDemoIsShortCmd)
			mDemoCmdNum = mDemoBuffer.ReadNumBits(1, false);
		else
			mDemoCmdNum = mDemoBuffer.ReadNumBits(5, false);

		mDemoNeedsCommand = false;
	}

	DBG_ASSERTE((mUpdateCount >= mLastDemoUpdateCnt) || (!required));

	return mUpdateCount >= mLastDemoUpdateCnt;
}

void SexyAppBase::ProcessDemo()
{
	if (mPlayingDemoBuffer)
	{
		if (mDemoBuffer.AtEnd()) // a recording that didn't end with DEMO_CLOSE: treat stream end as end of demo
		{
			mManualShutdown = true;
			Shutdown();
			return;
		}

		while ((!mShutdown) && (mUpdateCount >= mLastDemoUpdateCnt) && (!mDemoBuffer.AtEnd()))
		{
			if (PrepareDemoCommand(false))
			{
				mDemoNeedsCommand = true;

				if (mDemoIsShortCmd)
				{
					switch (mDemoCmdNum)
					{
					case 0:
						{
							int aDeltaX = mDemoBuffer.ReadNumBits(6, true);
							int aDeltaY = mDemoBuffer.ReadNumBits(6, true);
							mLastDemoMouseX += aDeltaX;
							mLastDemoMouseY += aDeltaY;

							if (aDeltaX != 0 || aDeltaY != 0)
								MoveGameCursor(static_cast<float>(mLastDemoMouseX), static_cast<float>(mLastDemoMouseY));
							mWidgetManager->MouseMove(mLastDemoMouseX, mLastDemoMouseY);
						}
						break;
					case 1:
						{
							bool down = mDemoBuffer.ReadNumBits(1, false) != 0;
							int aBtnCount = mDemoBuffer.ReadNumBits(3, true);

							if (down)
								mWidgetManager->MouseDown(mLastDemoMouseX, mLastDemoMouseY, aBtnCount);
							else
								mWidgetManager->MouseUp(mLastDemoMouseX, mLastDemoMouseY, aBtnCount);
						}
						break;
					}
				}
				else
				{
					switch (mDemoCmdNum)
					{
					case DEMO_MOUSE_POSITION:
						{
							mLastDemoMouseX = mDemoBuffer.ReadNumBits(12, false);
							mLastDemoMouseY = mDemoBuffer.ReadNumBits(12, false);

							MoveGameCursor(static_cast<float>(mLastDemoMouseX), static_cast<float>(mLastDemoMouseY));
							mWidgetManager->MouseMove(mLastDemoMouseX, mLastDemoMouseY);
						}
						break;
					case DEMO_ACTIVATE_APP:
						{
							mActive = mDemoBuffer.ReadNumBits(1, false) != 0;

							RehupFocus();

							if ((mActive) && (!mIsWindowed))
								mWidgetManager->MarkAllDirty();

							if ((mIsOpeningURL) && (!mActive))
								URLOpenSucceeded(mOpeningURL);
						}
						break;
					case DEMO_SIZE:
						{
							bool isMinimized = mDemoBuffer.ReadBoolean();

							if ((!mShutdown) && (isMinimized != mMinimized))
							{
								mMinimized = isMinimized;

								// We don't want any sounds (or music) playing while its minimized
								if (mMinimized)
									Mute(true);
								else
								{
									Unmute(true);
									mWidgetManager->MarkAllDirty();
								}
							}

							RehupFocus();
						}
						break;
					case DEMO_MOUSE_WHEEL:
						{
							int aScroll = mDemoBuffer.ReadNumBits(8, true);
							mWidgetManager->MouseWheel(aScroll);
						}
						break;
					case DEMO_KEY_DOWN:
						{
							KeyCode aKeyCode = static_cast<KeyCode>(mDemoBuffer.ReadNumBits(8, false));
							mWidgetManager->KeyDown(aKeyCode);
						}
						break;
					case DEMO_KEY_UP:
						{
							KeyCode aKeyCode = static_cast<KeyCode>(mDemoBuffer.ReadNumBits(8, false));
							mWidgetManager->KeyUp(aKeyCode);
						}
						break;
					case DEMO_KEY_CHAR:
						{
							int sizeMult = static_cast<int>(mDemoBuffer.ReadNumBits(1, false)) + 1; // will be 1 for single, 2 for double
							char aChar = static_cast<char>(mDemoBuffer.ReadNumBits(8 * sizeMult, false));
							mWidgetManager->KeyChar(aChar);
						}
						break;
					case DEMO_KEY_TEXT:
						{
							std::string aText = mDemoBuffer.ReadString();
							if (!aText.empty())
								mWidgetManager->KeyText(aText);
						}
						break;
					case DEMO_CLOSE:
						Shutdown();
						break;
					case DEMO_MOUSE_ENTER:
						mMouseIn = true;
						if (IsGameCursorVisible())
							RequestCursorRedraw();
						break;
					case DEMO_MOUSE_EXIT:
						mWidgetManager->MouseExit(mLastDemoMouseX, mLastDemoMouseY);
						mMouseIn = false;
						if (UseGameDrawnCursor())
							RequestCursorRedraw();
						break;
					case DEMO_LOADING_COMPLETE:
						mDemoLoadingComplete = true;
						break;
					case DEMO_IDLE:
						break;
					case DEMO_REGISTRY_READ:
					case DEMO_REGISTRY_WRITE:
					case DEMO_FILE_EXISTS:
					case DEMO_FILE_READ:
					case DEMO_FILE_WRITE:
						if (mDemoCommandQueued && mUpdateCount != mDemoQueuedSince) // queued across a tick with no claim: the replay has diverged
						{
							mManualShutdown = true;
							Shutdown();
							return;
						}
						mDemoQueuedSince = mUpdateCount;
						mDemoCommandQueued = true;
						mDemoBuffer.mReadBitPos = mDemoCmdBitPos; // leave queued for the game-logic call site to consume
						mLastDemoUpdateCnt = mDemoCmdUpdateCnt;
						mDemoNeedsCommand = true;
						return;
					default:
						DBG_ASSERTE("Invalid Demo Command" == 0);
						break;
					}
				}
			}
		}
	}
}

void SexyAppBase::ShowMemoryUsage()
{
	// Memory usage display not implemented
}

bool SexyAppBase::DebugKeyDown([[maybe_unused]] int theKey)
{
	return false;
}

void SexyAppBase::CloseRequestAsync()
{
	if (mPlayingDemoBuffer)
		mManualShutdown = true;
}

void SexyAppBase::Done3dTesting()
{
}

// return file name that you want to upload
std::string	SexyAppBase::NotifyCrashHook()
{
	return "";
}

void SexyAppBase::DeleteNativeImageData()
{
	std::vector<MemoryImage*> imagesToProcess;
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		MemoryImageSet::iterator anItr = mMemoryImageSet.begin();
		while (anItr != mMemoryImageSet.end())
		{
			imagesToProcess.push_back(*anItr);
			++anItr;
		}
	}

	for (MemoryImage* img : imagesToProcess)
		img->DeleteNativeData();
}

void SexyAppBase::DeleteExtraImageData()
{
	std::vector<MemoryImage*> imagesToProcess;
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		MemoryImageSet::iterator anItr = mMemoryImageSet.begin();
		while (anItr != mMemoryImageSet.end())
		{
			imagesToProcess.push_back(*anItr);
			++anItr;
		}
	}

	for (MemoryImage* img : imagesToProcess)
		img->DeleteExtraBuffers();
}

void SexyAppBase::ReInitImages()
{
	std::vector<MemoryImage*> imagesToProcess;
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		MemoryImageSet::iterator anItr = mMemoryImageSet.begin();
		while (anItr != mMemoryImageSet.end())
		{
			imagesToProcess.push_back(*anItr);
			++anItr;
		}
	}

	for (MemoryImage* img : imagesToProcess)
		img->ReInit();
}


void SexyAppBase::LoadingThreadProc()
{
}

void SexyAppBase::LoadingThreadCompleted()
{
}

void SexyAppBase::LoadingThreadProcStub(SexyAppBase *theArg)
{
	SexyAppBase* aSexyApp = theArg;

	aSexyApp->LoadingThreadProc();

	Sexy::LogInfoLn("Resource Loading Time: {}", (SDL_GetTicks() - aSexyApp->mTimeLoaded));

	aSexyApp->mLoadingThreadCompleted = true;
}

void SexyAppBase::StartLoadingThread()
{
	if (!mLoadingThreadStarted)
	{
		mYieldMainThread = true;
		mLoadingThreadStarted = true;
#ifdef __EMSCRIPTEN__
		LoadingThreadProcStub(this);
#else
		mLoadingThread = std::thread(LoadingThreadProcStub, this); // keep joinable: detach() throws on devkitA64/libnx
#endif
	}
}
void SexyAppBase::CursorThreadProc()
{
	// Cursor thread not implemented
}

void SexyAppBase::CursorThreadProcStub([[maybe_unused]] void *theArg)
{
}

void SexyAppBase::StartCursorThread()
{
	// Cursor thread not implemented
}

void SexyAppBase::SwitchScreenMode(bool wantWindowed, bool is3d, bool force)
{
#if defined(SDL_PLATFORM_IOS) || (defined(__ANDROID__) && !defined(__TERMUX__)) || defined(__SWITCH__)
	// Mobile/console platforms are always fullscreen; skip mode switching entirely.
	Set3DAcclerated(is3d);
	return;
#endif

	if (mForceFullscreen)
		wantWindowed = false;

	const bool aIsWindowed = !IsFullscreen();
	if (aIsWindowed == wantWindowed && !force)
	{
		mIsWindowed = aIsWindowed;
		Set3DAcclerated(is3d);
		return;
	}

	// Set 3d acceleration preference
	Set3DAcclerated(is3d,false);

	// Always make the app windowed when playing demos, in order to
	//  make it easier to track down bugs.  We place this after the
	//  sanity check just so things get re-initialized and stuff
	//if (mPlayingDemoBuffer)
	//	wantWindowed = true;

	mIsWindowed = wantWindowed;

	MakeWindow();

	// We need to do this check to allow IE to get focus instead of
	//  stealing it away for ourselves
	if (!mIsOpeningURL)
	{
	}
	else
	{
	}

	if (mSoundManager!=nullptr)
	{
	}

	mLastTime = static_cast<uint32_t>(SDL_GetTicks());
}

void SexyAppBase::SetAllowAnyAspect(bool theAllow)
{
	if (mAllowAnyAspect == theAllow)
		return;
	mAllowAnyAspect = theAllow;
#if defined(__ANDROID__) && !defined(__TERMUX__)
	SDL_SetHint(SDL_HINT_ORIENTATIONS, theAllow ? "Portrait PortraitUpsideDown" : "LandscapeLeft LandscapeRight");
	// SDL re-evaluates SDL_HINT_ORIENTATIONS when the resizable state changes.
	if (mWindow)
	{
		SDL_SetWindowResizable(mWindow.get(), false);
		SDL_SetWindowResizable(mWindow.get(), true);
	}
#endif
#ifndef __SWITCH__
	if (mGLInterface && mWindow)
	{
		mGLInterface->UpdateViewport();
		mWidgetManager->Resize(mScreenBounds, mGLInterface->mPresentationRect);
		mWidgetManager->MarkAllDirty();
	}
#endif
}

void SexyAppBase::SwitchScreenMode(bool wantWindowed)
{
	SwitchScreenMode(wantWindowed, Is3DAccelerated());
}

void SexyAppBase::SwitchScreenMode()
{
	SwitchScreenMode(mIsWindowed, Is3DAccelerated(), true);
}

void SexyAppBase::SetAlphaDisabled(bool isDisabled)
{
	if (mAlphaDisabled != isDisabled)
	{
		mAlphaDisabled = isDisabled;
		mGLInterface->SetVideoOnlyDraw(mAlphaDisabled);
		mWidgetManager->mImage = mGLInterface->GetScreenImage();
		mWidgetManager->MarkAllDirty();
	}
}

void SexyAppBase::EnforceCursor()
{
	if (!mSEHOccured && UseGameDrawnCursor())
	{
		SDL_HideCursor();
		return;
	}

	int aCursorNum = mSEHOccured ? CURSOR_POINTER : mCursorNum;
	if (aCursorNum < 0 || aCursorNum >= NUM_CURSORS)
		aCursorNum = CURSOR_POINTER;

	if (aCursorNum == CURSOR_NONE)
	{
		SDL_HideCursor();
		return;
	}

	SDL_Cursor*& aCachedCursor = mSysCursors[aCursorNum];
	if (aCachedCursor == nullptr)
		aCachedCursor = SDL_CreateSystemCursor(CursorNumToSystemCursor(aCursorNum));

	SDL_Cursor* aCursor = aCachedCursor != nullptr ? aCachedCursor : SDL_GetDefaultCursor();
	if (aCursor != nullptr)
		SDL_SetCursor(aCursor);

	SDL_ShowCursor();
}

void SexyAppBase::ProcessSafeDeleteList()
{
	MTAutoDisallowRand aDisallowRand;

	std::erase_if(mSafeDeleteList, [&](const WidgetSafeDeleteInfo& theInfo) {
		if (mUpdateAppDepth <= theInfo.mUpdateAppDepth)
		{
			delete theInfo.mWidget;
			return true;
		}
		return false;
	});
}

void SexyAppBase::UpdateFTimeAcc()
{
	uint32_t aCurTime = static_cast<uint32_t>(SDL_GetTicks());

	if (mLastTimeCheck != 0)
	{
		int aDeltaTime = static_cast<int>(aCurTime - mLastTimeCheck);

		const double aMaxAcc = mPlayingDemoBuffer ? std::max(200.0, mFrameTime / mUpdateMultiplier) : 200.0;
		mUpdateFTimeAcc = std::min(mUpdateFTimeAcc + aDeltaTime, aMaxAcc);

		if (mRelaxUpdateBacklogCount > 0)
			mRelaxUpdateBacklogCount = std::max(mRelaxUpdateBacklogCount - aDeltaTime, 0);
	}

	mLastTimeCheck = aCurTime;
}

bool SexyAppBase::Process(bool allowSleep)
{
	if (mLoadingFailed)
		Shutdown();

	const bool aSteppingDemo = mPlayingDemoBuffer && mDemoPlayPaused && mDemoStepCountdown > 0;
	if (mPlayingDemoBuffer && mDemoPlayPaused && !aSteppingDemo && mUpdateAppState != UPDATESTATE_PROCESS_2)
	{
		mUpdateAppState = UPDATESTATE_PROCESS_DONE;
		mLastTimeCheck = static_cast<uint32_t>(SDL_GetTicks());
		mUpdateFTimeAcc = 0.0;
		if (mHasPendingDraw)
		{
			DrawDirtyStuff();
			mDemoLastDrawTick = mLastTimeCheck;
		}
#ifndef __EMSCRIPTEN__
		else
			SDL_DelayNS(static_cast<Uint64>(mFrameTime) * 1000000ULL);
#endif
		return true;
	}

	const double aFrameFTime = (mPlayingDemoBuffer && (mDemoPlaySpeed == 0.0 || aSteppingDemo)) ? 0.0 : mFrameTime / mUpdateMultiplier;

	if (mUpdateMultiplier > 0)
	{
		uint32_t aStartTime = static_cast<uint32_t>(SDL_GetTicks());

		int aCumSleepTime = 0;

		UpdateFTimeAcc();

		// mNonDrawCount is used to make sure we draw the screen at least
		// 10 times per second, even if it means we have to slow down
		// the updates to make it draw 10 times per second in "game time"

		bool didUpdate = false;

		if (mUpdateAppState == UPDATESTATE_PROCESS_1)
		{
			const bool aSkipDraw = mPlayingDemoBuffer
				? (aStartTime - mDemoLastDrawTick < DEMO_DRAW_INTERVAL_MS)
				: (++mNonDrawCount < 10.0 * mUpdateMultiplier || !mLoaded);
			if (aSkipDraw)
			{
				if (mUpdateFTimeAcc >= aFrameFTime)
				{
					bool hadRealUpdate = DoUpdateFrames();
					if (hadRealUpdate)
					{
						mUpdateAppState = UPDATESTATE_PROCESS_2;
					}
					else if (mPlayingDemoBuffer && !mShutdown)
					{
						// Waiting for the loading thread to catch up with the demo stream; don't busy-spin
						if (!allowSleep)
							return false;
#ifndef __EMSCRIPTEN__
						SDL_DelayNS(static_cast<Uint64>(mFrameTime) * 1000000ULL);
						aCumSleepTime += mFrameTime;
#endif
					}

					mHasPendingDraw = true;
					didUpdate = hadRealUpdate || !aSteppingDemo;
				}
			}
		}
		else if (mUpdateAppState == UPDATESTATE_PROCESS_2)
		{
			mUpdateAppState = UPDATESTATE_PROCESS_DONE;

			ProcessSafeDeleteList();
			if (aSteppingDemo)
				mDemoStepCountdown--;

			mUpdateFTimeAcc -= aFrameFTime;

			if (mRelaxUpdateBacklogCount > 0)
				mUpdateFTimeAcc = 0;

			didUpdate = true;
		}

		if (!didUpdate)
		{
			mUpdateAppState = UPDATESTATE_PROCESS_DONE;

			mNonDrawCount = 0;
			if (mPlayingDemoBuffer)
				mDemoLastDrawTick = aStartTime;

			if (mHasPendingDraw)
			{
				DrawDirtyStuff();
			}
			else
			{
				// Let us take into account the time it took to draw dirty stuff
				int aTimeToNextFrame = static_cast<int>(std::min(aFrameFTime - mUpdateFTimeAcc, static_cast<double>(mFrameTime)));
				if (aTimeToNextFrame > 0)
				{
					if (!allowSleep)
						return false;

					// Wait till next processing cycle
					++mSleepCount;

#ifndef __EMSCRIPTEN__
					SDL_DelayNS(static_cast<Uint64>(aTimeToNextFrame) * 1000000ULL);
#endif

					aCumSleepTime += aTimeToNextFrame;
				}
			}
		}

		if (mYieldMainThread)
		{
			// This is to make sure that the title screen doesn't take up any more than
			// 1/3 of the processor time

			uint32_t anEndTime = static_cast<uint32_t>(SDL_GetTicks());
			int anElapsedTime = (anEndTime - aStartTime) - aCumSleepTime;
			int aLoadingYieldSleepTime = std::min(250, (anElapsedTime * 2) - aCumSleepTime);

			if (aLoadingYieldSleepTime >= 0)
			{
				if (!allowSleep)
					return false;

#ifndef __EMSCRIPTEN__
				SDL_DelayNS(static_cast<Uint64>(aLoadingYieldSleepTime) * 1000000ULL);
#endif
			}
		}
	}

	ProcessSafeDeleteList();
	return true;
}

#ifdef __EMSCRIPTEN__
bool SexyAppBase::ShouldYieldWebFrame(uint32_t theStartTick) const
{
	// Bound per-rAF demo catch-up work so uncapped playback doesn't block the browser main thread
	return mPlayingDemoBuffer &&
		static_cast<uint32_t>(SDL_GetTicks()) - theStartTick >= static_cast<uint32_t>(mFrameTime);
}

void SexyAppBase::EmscriptenMainLoopCallback()
{
	SexyAppBase* app = Sexy::gSexyAppBase;
	if (app->mWindow != nullptr && app->mGLInterface != nullptr)
	{
		app->mGLInterface->UpdateViewport();
		app->mWidgetManager->Resize(app->mScreenBounds, app->mGLInterface->mPresentationRect);
	}
	if (app->mShutdown)
	{
		emscripten_cancel_main_loop();
		app->ProcessSafeDeleteList();
		app->mRunning = false;
		app->LogPerfStats();
		app->EmscriptenNotifyExit();
		return;
	}
	if (app->mExitToTop)
		app->mExitToTop = false;

	bool updated = false;
	if (!app->UpdateAppStep(&updated))
		return;

	// Prevent web FPS drop and input lag: complete all pending stages and process all events in one rAF.
	const uint32_t aStartTick = static_cast<uint32_t>(SDL_GetTicks());
	while (app->mUpdateAppState != UPDATESTATE_PROCESS_DONE || app->mHasPendingDraw)
	{
		if (!app->UpdateAppStep(&updated) || app->ShouldYieldWebFrame(aStartTick))
			break;
	}
}

extern "C" {

EMSCRIPTEN_KEEPALIVE void PvzpStopSession()
{
	SexyAppBase* app = Sexy::gSexyAppBase;
	if (app == nullptr)
		return;
	if (app->mPlayingDemoBuffer)
		app->mManualShutdown = true;
	app->Shutdown();
}

EMSCRIPTEN_KEEPALIVE void PvzpSetDemoPlaySpeed(double theSpeed)
{
	SexyAppBase* app = Sexy::gSexyAppBase;
	if (app != nullptr && app->mPlayingDemoBuffer && std::isfinite(theSpeed) && theSpeed >= 0.0)
		app->SetDemoPlaySpeed(theSpeed);
}

EMSCRIPTEN_KEEPALIVE void PvzpToggleDemoPause()
{
	SexyAppBase* app = Sexy::gSexyAppBase;
	if (app != nullptr)
		app->SetDemoPlayPaused(!app->mDemoPlayPaused);
}

}
#endif

void SexyAppBase::DoMainLoop()
{
#ifdef __EMSCRIPTEN__
	emscripten_set_main_loop(SexyAppBase::EmscriptenMainLoopCallback, 0, 1);
#else
	while (!mShutdown)
	{
		if (mExitToTop)
			mExitToTop = false;
		UpdateApp();
	}
#endif
}

bool SexyAppBase::UpdateAppStep(bool* updated)
{
	if (updated != nullptr)
		*updated = false;

	if (mExitToTop)
		return false;

	if (mUpdateAppState == UPDATESTATE_PROCESS_DONE)
		mUpdateAppState = UPDATESTATE_MESSAGES;

	mUpdateAppDepth++;

	// We update in two stages to avoid doing a Process if our loop termination
	//  condition has already been met by processing windows messages
	if (mUpdateAppState == UPDATESTATE_MESSAGES)
	{
		RunPendingFileDialogCallbacks();
		ProcessDemo();
		if (!ProcessDeferredMessages())
		{
			mUpdateAppState = UPDATESTATE_PROCESS_1;
		}
	}
	else
	{
		// Process changes state by itself
		uint32_t anOldUpdateCnt = mUpdateCount;
		Process();
		if (updated != nullptr)
			*updated = mUpdateCount != anOldUpdateCnt;
	}

	mUpdateAppDepth--;
	ProcessSafeDeleteList();

	return true;
}

bool SexyAppBase::UpdateApp()
{
	bool updated;
	for (;;)
	{
		if (!UpdateAppStep(&updated))
			return false;
		if (updated)
			return true;
	}
}

bool SexyAppBase::InitGLInterface()
{
	PreGLInterfaceInitHook();
	DeleteNativeImageData();
	const bool aResult = mGLInterface->Init();
	if (aResult)
	{
		mScreenBounds.mX = ( mWidth - mGLInterface->mWidth ) / 2;
		mScreenBounds.mY = ( mHeight - mGLInterface->mHeight ) / 2;
		mScreenBounds.mWidth = mGLInterface->mWidth;
		mScreenBounds.mHeight = mGLInterface->mHeight;
		mWidgetManager->Resize(mScreenBounds, mGLInterface->mPresentationRect);
		PostGLInterfaceInitHook();
	}
	return aResult;
}

void SexyAppBase::PreTerminate()
{
}

void SexyAppBase::LogPerfStats()
{
	Sexy::LogInfoLn("Seconds       = {:.6g}", (SDL_GetTicks() - mStartTick) / 1000.0);
	Sexy::LogInfoLn("Sleep Count   = {}", mSleepCount);
	Sexy::LogInfoLn("Update Count  = {}", mUpdateCount);
	Sexy::LogInfoLn("Draw Count    = {}", mDrawCount);
	Sexy::LogInfoLn("Draw Time     = {}", mDrawTime);
	Sexy::LogInfoLn("Screen Blt    = {}", mScreenBltTime);
	if (mDrawTime+mScreenBltTime > 0)
	{
		Sexy::LogInfoLn("Avg FPS       = {}", static_cast<uint64_t>(mDrawCount) * 1000 / (mDrawTime+mScreenBltTime));
	}
}

void SexyAppBase::Start()
{
	if (mShutdown)
		return;

	StartCursorThread();

	if (mAutoStartLoadingThread || mPlayingDemoBuffer)
		StartLoadingThread();

	uint32_t aStartTime = static_cast<uint32_t>(SDL_GetTicks());

	mRunning = true;
	mStartTick = aStartTime;
	mLastTime = aStartTime;
	mLastUserInputTick = aStartTime;
	mLastTimerTime = aStartTime;

	DoMainLoop();
#ifndef __EMSCRIPTEN__
	ProcessSafeDeleteList();

	mRunning = false;

	WaitForLoadingThread();

	LogPerfStats();

	PreTerminate();

	WriteToRegistry();
#endif
}

bool SexyAppBase::LoadProperties(const std::string& theFileName, bool required, bool checkSig)
{
	Buffer aBuffer;
	if (!ReadAssetFile(theFileName, &aBuffer))
	{
		if (!required)
			return true;
		else
		{
			Popup(GetString("UNABLE_OPEN_PROPERTIES", "Unable to open properties file ") + theFileName);
			return false;
		}
	}
	if (checkSig)
	{
	}

	PropertiesParser aPropertiesParser(this);

	// Load required language-file properties
	if (!aPropertiesParser.ParsePropertiesBuffer(aBuffer))
	{
		Popup(aPropertiesParser.GetErrorText());
		return false;
	}
	else
		return true;
}

bool SexyAppBase::LoadProperties()
{
	// Load required language-file properties
	return LoadProperties("properties/default.xml", true, false);
}

void SexyAppBase::LoadResourceManifest()
{
	if (!mResourceManager->ParseResourcesFile("properties/resources.xml"))
		ShowResourceError(true);
}

void SexyAppBase::ShowResourceError(bool doExit)
{
	const std::string& aError = mResourceManager->GetErrorText();
#if defined(SDL_PLATFORM_IOS)
	// Documents folder is only shown in the Files app / iTunes once it contains a file
	const std::filesystem::path aResourceDir(PathFromU8(GetResourceFolder()));
	const bool aHasGameResources = !aResourceDir.empty() &&
		std::filesystem::is_regular_file(aResourceDir / "main.pak") &&
		std::filesystem::is_directory(aResourceDir / "properties");
	if (!aHasGameResources)
	{
		const std::filesystem::path aReadmePath = aResourceDir / "README.txt";
		if (!aResourceDir.empty() && !std::filesystem::exists(aReadmePath))
		{
			std::ofstream(aReadmePath, std::ios::out | std::ios::trunc)
				<< "Place your `main.pak` and `properties/` folder here to play the game.\n";
			InvalidateFileCache();
		}
	}
	std::string aMessage =
		"Please place main.pak and the properties/ folder into the "
		"PvZ Portable folder using the Files app or Finder/iTunes file sharing.";
	if (!aError.empty())
		aMessage += "\n\n(" + aError + ")";
#else
	std::string aMessage;
	if (!aError.empty())
		aMessage = aError + "\n\n";
	aMessage += "Please place main.pak and the properties/ folder into:\n" + GetResourceFolder();
#endif
	Popup(aMessage);
	if (doExit)
		DoExit(1);
}

bool SexyAppBase::GetBoolean(std::string_view theId)
{
	StringBoolMap::iterator anItr = mBoolProperties.find(theId);
	DBG_ASSERTE(anItr != mBoolProperties.end());

	if (anItr != mBoolProperties.end())
		return anItr->second;
	else
		return false;
}

bool SexyAppBase::GetBoolean(std::string_view theId, bool theDefault)
{
	StringBoolMap::iterator anItr = mBoolProperties.find(theId);

	if (anItr != mBoolProperties.end())
		return anItr->second;
	else
		return theDefault;
}

int SexyAppBase::GetInteger(std::string_view theId)
{
	StringIntMap::iterator anItr = mIntProperties.find(theId);
	DBG_ASSERTE(anItr != mIntProperties.end());

	if (anItr != mIntProperties.end())
		return anItr->second;
	else
		return false;
}

int SexyAppBase::GetInteger(std::string_view theId, int theDefault)
{
	StringIntMap::iterator anItr = mIntProperties.find(theId);

	if (anItr != mIntProperties.end())
		return anItr->second;
	else
		return theDefault;
}

double SexyAppBase::GetDouble(std::string_view theId)
{
	StringDoubleMap::iterator anItr = mDoubleProperties.find(theId);
	DBG_ASSERTE(anItr != mDoubleProperties.end());

	if (anItr != mDoubleProperties.end())
		return anItr->second;
	else
		return false;
}

double SexyAppBase::GetDouble(std::string_view theId, double theDefault)
{
	StringDoubleMap::iterator anItr = mDoubleProperties.find(theId);

	if (anItr != mDoubleProperties.end())
		return anItr->second;
	else
		return theDefault;
}

std::string SexyAppBase::GetString(std::string_view theId)
{
	auto anItr = mStringProperties.find(theId);
	DBG_ASSERTE(anItr != mStringProperties.end());

	if (anItr != mStringProperties.end())
		return anItr->second;
	else
		return "";
}

std::string SexyAppBase::GetString(std::string_view theId, std::string_view theDefault)
{
	auto anItr = mStringProperties.find(theId);

	if (anItr != mStringProperties.end())
		return anItr->second;
	else
		return std::string(theDefault);
}

std::vector<std::string> SexyAppBase::GetStringVector(std::string_view theId)
{
	StringStringVectorMap::iterator anItr = mStringVectorProperties.find(theId);
	DBG_ASSERTE(anItr != mStringVectorProperties.end());

	if (anItr != mStringVectorProperties.end())
		return anItr->second;
	else
		return std::vector<std::string>();
}

void SexyAppBase::SetString(const std::string& theId, const std::string& theValue)
{
	auto aPair = mStringProperties.emplace(theId, theValue);
	if (!aPair.second) // Found it, change value
		aPair.first->second = theValue;
}


void SexyAppBase::SetBoolean(const std::string& theId, bool theValue)
{
	std::pair<StringBoolMap::iterator, bool> aPair = mBoolProperties.insert(StringBoolMap::value_type(theId, theValue));
	if (!aPair.second) // Found it, change value
		aPair.first->second = theValue;
}

void SexyAppBase::SetInteger(const std::string& theId, int theValue)
{
	std::pair<StringIntMap::iterator, bool> aPair = mIntProperties.insert(StringIntMap::value_type(theId, theValue));
	if (!aPair.second) // Found it, change value
		aPair.first->second = theValue;
}

void SexyAppBase::SetDouble(const std::string& theId, double theValue)
{
	std::pair<StringDoubleMap::iterator, bool> aPair = mDoubleProperties.insert(StringDoubleMap::value_type(theId, theValue));
	if (!aPair.second) // Found it, change value
		aPair.first->second = theValue;
}

static std::string GetTimestampedDemoFileName(std::string_view theDemoPrefix)
{
	time_t aNow = time(nullptr);
	tm aNowTM = *localtime(&aNow);

	std::string aBaseName = std::format("{}-{:04d}{:02d}{:02d}-{:02d}{:02d}{:02d}",
		theDemoPrefix, aNowTM.tm_year + 1900, aNowTM.tm_mon + 1, aNowTM.tm_mday, aNowTM.tm_hour, aNowTM.tm_min, aNowTM.tm_sec);
	std::string aName = aBaseName + ".dmo";
	const std::string aSuffixPrefix = aBaseName + '-';
	auto aDemoFiles = FindDemoFiles(theDemoPrefix, true);
	for (const std::string& aFileName : aDemoFiles)
	{
		if (aFileName == aName)
			return aBaseName + "-2.dmo";
		if (aFileName.starts_with(aSuffixPrefix))
			return std::format("{}-{}.dmo", aBaseName, atoi(aFileName.c_str() + aSuffixPrefix.length()) + 1);
	}

	return aName;
}

static bool ParamTakesValue(std::string_view theParamName)
{
	static constexpr std::string_view kValueParams[] = {
		"-gamecursor", "-play", "-playnum", "-playspeed", "-record", "-recnum", "-resdir", "-savedir",
	};
	return std::ranges::find(kValueParams, theParamName) != std::end(kValueParams);
}

void SexyAppBase::DoParseCmdLine()
{
	if (mArgv != nullptr)
	{
		for (int i = 1; i < mArgc; i++)
		{
			std::string_view aParam = mArgv[i];
			std::string_view aValue;

			size_t anEqualsPos = aParam.find('=');
			if (anEqualsPos != std::string_view::npos)
			{
				aValue = aParam.substr(anEqualsPos + 1);
				aParam = aParam.substr(0, anEqualsPos);
			}
			else if (i + 1 < mArgc && mArgv[i + 1][0] != '-' && ParamTakesValue(aParam))
			{
				aValue = mArgv[++i];
			}

			HandleCmdLineParam(aParam, aValue);
		}
	}

	// Resolve the demo file only after all params are parsed, so explicit files win regardless of order
	if (mPlayingDemoBuffer && !mHasCustomDemoFile)
	{
		auto aDemoFiles = FindDemoFiles(mDemoPrefix);
		if (aDemoFiles.empty())
		{
			Popup("No demo recordings found");
			DoExit(1);
			return;
		}
		mDemoFileName = aDemoFiles[std::min(mDemoPlayIndex, aDemoFiles.size() - 1)];
	}
	else if (mRecordingDemoBuffer && !mHasCustomDemoFile)
		mDemoFileName = GetTimestampedDemoFileName(mDemoPrefix);

	SetDemoPlaySpeed(mDemoPlaySpeed);

	mCmdLineParsed = true;
}

void SexyAppBase::SetArgs(int argc, char** argv)
{
	mArgc = argc;
	mArgv = argv;
}

void SexyAppBase::HandleCmdLineParam(std::string_view theParamName, std::string_view theParamValue)
{
	if (theParamName == "-play" || theParamName == "-playnum")
	{
		mHasCustomDemoFile = false; // each occurrence fully redefines the request: last one wins
		mDemoPlayIndex = 0;
		if (theParamName == "-play" && !theParamValue.empty())
		{
			mDemoFileName = std::string(theParamValue);
			mHasCustomDemoFile = true;
		}
		else if (theParamName == "-playnum")
		{
			int aNum = 0;
			std::from_chars(theParamValue.data(), theParamValue.data() + theParamValue.size(), aNum);
			mDemoPlayIndex = static_cast<size_t>(std::max(aNum, 1) - 1);
		}
		mPlayingDemoBuffer = true;
		mRecordingDemoBuffer = false;
	}
	else if (theParamName == "-playspeed")
	{
		const std::string aValue(theParamValue);
		char* aEnd = nullptr;
		const double aSpeed = std::strtod(aValue.c_str(), &aEnd);
		if (aValue.empty() || aEnd != aValue.c_str() + aValue.size() || !std::isfinite(aSpeed) || aSpeed < 0.0)
		{
			Popup(std::format("Invalid -playspeed value '{}': expected a non-negative number", aValue));
			DoExit(1);
			return;
		}
		mDemoPlaySpeed = aSpeed;
	}
	else if (theParamName == "-record" || theParamName == "-recnum")
	{
		if (theParamName == "-recnum") // keep only the first N recordings in timestamp/name order
		{
			int aNum = 0;
			std::from_chars(theParamValue.data(), theParamValue.data() + theParamValue.size(), aNum);
			if (aNum <= 0)
				aNum = 5;
			mDemoRecordFileLimit = static_cast<uint32_t>(aNum);
		}
		else
		{
			mHasCustomDemoFile = false;
			if (!theParamValue.empty())
			{
				mDemoFileName = std::string(theParamValue);
				mHasCustomDemoFile = true;
			}
		}
		mRecordingDemoBuffer = true;
		mPlayingDemoBuffer = false;
	}
	else if (theParamName == "-crash")
	{
		// Try to access nullptr
		char* a = 0;
		*a = '!';
	}
	else if (theParamName == "-screensaver")
	{
		mIsScreenSaver = true;
	}
	else if (theParamName == "-gamecursor")
	{
		mGameCursorOverride = theParamValue.empty() || theParamValue == "1" || theParamValue == "true" || theParamValue == "on";
	}
	else if (theParamName == "-resdir")
	{
		mResourceDir = std::string(theParamValue);
	}
	else if (theParamName == "-savedir")
	{
		mCustomSaveDir = std::string(theParamValue);
	}
	else
	{
		Popup(GetString("INVALID_COMMANDLINE_PARAM", "Invalid command line parameter: ").append(theParamName));
		DoExit(1);
	}
}

void SexyAppBase::PreDisplayHook()
{
}

void SexyAppBase::PreGLInterfaceInitHook()
{
}

void SexyAppBase::PostGLInterfaceInitHook()
{
}

bool SexyAppBase::ChangeDirHook([[maybe_unused]] const char *theIntendedPath)
{
	return false;
}

MusicInterface* SexyAppBase::CreateMusicInterface()
{
	if (mNoSoundNeeded)
		return new DummyMusicInterface();
	else
		return new SDLMusicInterface(static_cast<SDLSoundManager*>(mSoundManager.get()));
}

void SexyAppBase::InitPropertiesHook()
{
}

void SexyAppBase::InitHook()
{
}

std::string SexyAppBase::ResolveResourceDir(const std::string& theDefaultDir)
{
	return theDefaultDir;
}

void SexyAppBase::Init()
{
	mPrimaryThreadId = std::this_thread::get_id();

	if (mShutdown)
		return;

	const bool aExplicitResDir = !mResourceDir.empty();
	if (mResourceDir.empty())
	{
#ifdef __SWITCH__
		mResourceDir = "sdmc:/switch/" + mShortName + "/";
#elif defined(__ANDROID__) && !defined(__TERMUX__)
		const char* aExtPath = SDL_GetAndroidExternalStoragePath();
		if (aExtPath)
			mResourceDir = std::string(aExtPath) + "/resources/";
#elif defined(SDL_PLATFORM_IOS)
		// iOS: use Documents directory (visible in Files app via UIFileSharingEnabled)
		const char* aDocuments = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
		mResourceDir = aDocuments != nullptr ? aDocuments : "";
#elif defined(__EMSCRIPTEN__)
		mResourceDir = "/";
#else
		const char* aBasePath = SDL_GetBasePath();
		mResourceDir = aBasePath != nullptr ? aBasePath : "";
#endif
	}

#if defined(__ANDROID__) && !defined(__TERMUX__)
	{
		const char* aExtPath = SDL_GetAndroidExternalStoragePath();
		if (aExtPath)
		{
			SetAppDataFolder(std::string(aExtPath) + "/");
		}
	}
#elif defined(SDL_PLATFORM_IOS)
	{
		const char* aDocuments = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
		if (aDocuments != nullptr)
			SetAppDataFolder(aDocuments);
	}
#elif defined(__EMSCRIPTEN__)
	{
		SetAppDataFolder("/saves/");
	}
#elif !defined(__SWITCH__)
	{
		char* aPrefPath = SDL_GetPrefPath(mCompanyName.c_str(), mShortName.c_str());
		if (aPrefPath)
		{
			SetAppDataFolder(aPrefPath);
			SDL_free(aPrefPath);
		}
	}
#endif

	if (!mCmdLineParsed)
		mCmdLineParsed = true;

	if (IsScreenSaver())
		mOnlyAllowOneCopyToRun = false;

	// Handle custom save directory from -savedir parameter
	if (!mCustomSaveDir.empty())
	{
		SetAppDataFolder(mCustomSaveDir);
	}
	else if (GetAppDataFolder().empty())
	{
		SetAppDataFolder(PathToU8(PathFromU8(mResourceDir) / "savedata"));
	}

	if (!aExplicitResDir)
		mResourceDir = ResolveResourceDir(mResourceDir);
	if (!ChangeDirHook(mResourceDir.c_str()))
		SetResourceFolder(mResourceDir);

	gPakInterface->AddPakFile(GetResourcePath("main.pak"));

	// Set up demo recording stuff
	if (mPlayingDemoBuffer) // must load before any demo-synced ops
	{
		std::string anError;
		if (!ReadDemoBuffer(anError))
		{
			mPlayingDemoBuffer = false;
			Popup(anError);
			DoExit(1);
			return;
		}
	}

	InitPropertiesHook();

	ReadFromRegistry();

	if (!mPlayingDemoBuffer) // demo playback restores mRandSeed from the demo file
	{
		mRandSeed = static_cast<uint32_t>(SDL_GetTicks());
		SRand(mRandSeed);

		if (mRecordingDemoBuffer)
		{
			time_t aNow = time(nullptr);
			mDemoStartTime = static_cast<uint64_t>(aNow); // synthetic clock base; mUpdateCount is still 0 here
			tm aLocalTM = *localtime(&aNow);
			mDemoTimeZoneOffset = static_cast<int32_t>(DemoWallSeconds(aLocalTM) - aNow); // local minus UTC; pure arithmetic, exact around DST
		}
	}

	srand(static_cast<unsigned int>(SDL_GetTicks()));

	mIsWideWindow = sizeof(char) > 1;

	// Let app do something before showing window, or switching to fullscreen mode
	// NOTE: Moved call to PreDisplayHook above mIsWindowed and GetSystemsMetrics
	// checks because the checks below use values that could change in PreDisplayHook.
	// PreDisplayHook must call mWidgetManager->Resize if it changes mWidth or mHeight.
	PreDisplayHook();

	mWidgetManager->Resize(Rect(0, 0, mWidth, mHeight), Rect(0, 0, mWidth, mHeight));

	MakeWindow();

	if (mGLInterface == nullptr)
	{
		Sexy::LogErrorLn("FATAL: Failed to create OpenGL interface.");
		mShutdown = true;
		return;
	}

	if (mPlayingDemoBuffer)
		UpdateDemoWindowTitle();

	if (mSoundManager == nullptr)
		mSoundManager = std::make_unique<SDLSoundManager>();

	SetSfxVolume(mSfxVolume);

	mMusicInterface.reset(CreateMusicInterface());

	SetMusicVolume(mMusicVolume);

	if (IsScreenSaver())
	{
		SetCursor(CURSOR_NONE);
	}

	InitHook();

	InitInput();

	mInitialized = true;
}

void SexyAppBase::HandleGameAlreadyRunning()
{
	if(mOnlyAllowOneCopyToRun)
	{
		DoExit(0);
	}
}

void SexyAppBase::CopyToClipboard(const std::string& theString)
{
	if (mPlayingDemoBuffer)
		return;

	SDL_SetClipboardText(theString.c_str());
}

std::string	SexyAppBase::GetClipboard()
{
	if (mPlayingDemoBuffer)
		return "";

	char* text = SDL_GetClipboardText();
	if (text == nullptr)
		return "";

	std::string result(text);
	SDL_free(text);
	return result;
}

void SexyAppBase::SetCursor(int theCursorNum)
{
	const bool aChanged = mCursorNum != theCursorNum;
	mCursorNum = theCursorNum;
	EnforceCursor();
	if (aChanged && UseGameDrawnCursor())
		RequestCursorRedraw();
}

int SexyAppBase::GetCursor()
{
	return mCursorNum;
}

void SexyAppBase::ApplyGameCursor()
{
	EnforceCursor();
	RequestCursorRedraw();
}

void SexyAppBase::RequestCursorRedraw()
{
	if (mWidgetManager != nullptr)
	{
		// DrawScreen checks only top-level widgets; DrawAll redraws all visible children
		for (Widget* aWidget : mWidgetManager->mWidgets)
			aWidget->mDirty = true;
		mHasPendingDraw = true;
	}
}

void SexyAppBase::MoveGameCursor(float theX, float theY)
{
	const bool aMoved =
		static_cast<int>(std::floor(mGameCursorX)) != static_cast<int>(std::floor(theX)) ||
		static_cast<int>(std::floor(mGameCursorY)) != static_cast<int>(std::floor(theY));
	mGameCursorX = theX;
	mGameCursorY = theY;
	if (aMoved && IsGameCursorVisible())
		RequestCursorRedraw();
}

void SexyAppBase::SyncGameCursorToMouse()
{
	if (!mMouseIn || mWidgetManager == nullptr)
		return;

	float aX, aY;
	SDL_GetMouseState(&aX, &aY);
	int aLogicalX = static_cast<int>(aX), aLogicalY = static_cast<int>(aY);
	mWidgetManager->RemapMouse(aLogicalX, aLogicalY);
	mGameCursorX = static_cast<float>(aLogicalX);
	mGameCursorY = static_cast<float>(aLogicalY);
}

void SexyAppBase::SetGamepadCursorActive(bool theActive)
{
	if (mGamepadCursorActive == theActive)
		return;

	mGamepadCursorActive = theActive;
	if (theActive)
	{
		SyncGameCursorToMouse();
		mGameCursorX = std::clamp(mGameCursorX, 0.0f, static_cast<float>(mWidth - 1));
		mGameCursorY = std::clamp(mGameCursorY, 0.0f, static_cast<float>(mHeight - 1));
	}
	ApplyGameCursor();
}

void SexyAppBase::ToggleGameDrawnCursor()
{
	if (mPlayingDemoBuffer)
	{
		mGameCursorOverride = !UseGameDrawnCursor();
	}
	else
	{
		mGameCursorPref = !mGameCursorOverride.value_or(mGameCursorPref);
		mGameCursorOverride.reset();
		if (UseGameDrawnCursor() && !mGamepadCursorActive)
			SyncGameCursorToMouse();
	}
	ApplyGameCursor();
}

Sexy::MemoryImage* SexyAppBase::GetImage(const std::string& theFileName, bool commitBits, uint32_t theAlphaComposeColor)
{
	std::unique_ptr<ImageLib::Image> aLoadedImage(ImageLib::GetImage(theFileName, true, theAlphaComposeColor));

	if (aLoadedImage == nullptr)
		return nullptr;

	MemoryImage* anImage = new MemoryImage(this);
	const int aWidth = aLoadedImage->GetWidth();
	const int aHeight = aLoadedImage->GetHeight();
	anImage->AdoptBits(std::move(aLoadedImage->mBits), aWidth, aHeight, commitBits);
	anImage->mFilePath = theFileName;
	anImage->mAlphaComposeColor = theAlphaComposeColor;
#ifdef PVZP_LOW_MEMORY
	anImage->mPurgeBits = true;
#endif

	return anImage;
}

Sexy::MemoryImage* SexyAppBase::CreateCrossfadeImage(Sexy::Image* theImage1, const Rect& theRect1, Sexy::Image* theImage2, const Rect& theRect2, double theFadeFactor)
{
	MemoryImage* aMemoryImage1 = dynamic_cast<MemoryImage*>(theImage1);
	MemoryImage* aMemoryImage2 = dynamic_cast<MemoryImage*>(theImage2);

	if ((aMemoryImage1 == nullptr) || (aMemoryImage2 == nullptr))
		return nullptr;

	if ((theRect1.mX < 0) || (theRect1.mY < 0) ||
		(theRect1.mX + theRect1.mWidth > theImage1->GetWidth()) ||
		(theRect1.mY + theRect1.mHeight > theImage1->GetHeight()))
	{
		DBG_ASSERTE("Crossfade Rect1 out of bounds");
		return nullptr;
	}

	if ((theRect2.mX < 0) || (theRect2.mY < 0) ||
		(theRect2.mX + theRect2.mWidth > theImage2->GetWidth()) ||
		(theRect2.mY + theRect2.mHeight > theImage2->GetHeight()))
	{
		DBG_ASSERTE("Crossfade Rect2 out of bounds");
		return nullptr;
	}

	int aWidth = theRect1.mWidth;
	int aHeight = theRect1.mHeight;

	MemoryImage* anImage = new MemoryImage(this);
	anImage->Create(aWidth, aHeight);

	uint32_t* aDestBits = anImage->GetBits();
	uint32_t* aSrcBits1 = aMemoryImage1->GetBits();
	uint32_t* aSrcBits2 = aMemoryImage2->GetBits();

	int aSrc1Width = aMemoryImage1->GetWidth();
	int aSrc2Width = aMemoryImage2->GetWidth();
	uint32_t aMult = static_cast<uint32_t>(theFadeFactor * 256);
	uint32_t aOMM = (256 - aMult);

	for (int y = 0; y < aHeight; y++)
	{
		uint32_t* s1 = &aSrcBits1[(y+theRect1.mY)*aSrc1Width+theRect1.mX];
		uint32_t* s2 = &aSrcBits2[(y+theRect2.mY)*aSrc2Width+theRect2.mX];
		uint32_t* d = &aDestBits[y*aWidth];

		for (int x = 0; x < aWidth; x++)
		{
			uint32_t p1 = *s1++;
			uint32_t p2 = *s2++;

			//p1 = 0;
			//p2 = 0xFFFFFFFF;

			*d++ =
				((((p1 & 0x000000FF)*aOMM + (p2 & 0x000000FF)*aMult)>>8) & 0x000000FF) |
				((((p1 & 0x0000FF00)*aOMM + (p2 & 0x0000FF00)*aMult)>>8) & 0x0000FF00) |
				((((p1 & 0x00FF0000)*aOMM + (p2 & 0x00FF0000)*aMult)>>8) & 0x00FF0000) |
				((((p1 >> 24)*aOMM + (p2 >> 24)*aMult)<<16) & 0xFF000000);
		}
	}

	anImage->BitsChanged();

	return anImage;
}

void SexyAppBase::ColorizeImage(Image* theImage, const Color& theColor)
{
	MemoryImage* aSrcMemoryImage = dynamic_cast<MemoryImage*>(theImage);

	if (aSrcMemoryImage == nullptr)
		return;

	uint32_t* aBits;
	int aNumColors;

	if (aSrcMemoryImage->mColorTable == nullptr)
	{
		aBits = aSrcMemoryImage->GetBits();
		aNumColors = theImage->GetWidth()*theImage->GetHeight();
	}
	else
	{
		aBits = aSrcMemoryImage->mColorTable.get();
		aNumColors = 256;
	}

	if ((theColor.mAlpha <= 255) && (theColor.mRed <= 255) &&
		(theColor.mGreen <= 255) && (theColor.mBlue <= 255))
	{
		for (int i = 0; i < aNumColors; i++)
		{
			uint32_t aColor = aBits[i];

			aBits[i] =
				((((aColor & 0xFF000000) >> 8) * theColor.mAlpha) & 0xFF000000) |
				((((aColor & 0x00FF0000) * theColor.mRed) >> 8) & 0x00FF0000) |
				((((aColor & 0x0000FF00) * theColor.mGreen) >> 8) & 0x0000FF00)|
				((((aColor & 0x000000FF) * theColor.mBlue) >> 8) & 0x000000FF);
		}
	}
	else
	{
		for (int i = 0; i < aNumColors; i++)
		{
			uint32_t aColor = aBits[i];

			int aAlpha = ((aColor >> 24) * theColor.mAlpha) / 255;
			int aRed = (((aColor >> 16) & 0xFF) * theColor.mRed) / 255;
			int aGreen = (((aColor >> 8) & 0xFF) * theColor.mGreen) / 255;
			int aBlue = ((aColor & 0xFF) * theColor.mBlue) / 255;

			aAlpha = std::min(aAlpha, 255);
			aRed = std::min(aRed, 255);
			aGreen = std::min(aGreen, 255);
			aBlue = std::min(aBlue, 255);

			aBits[i] = (aAlpha << 24) | (aRed << 16) | (aGreen << 8) | (aBlue);
		}
	}

	aSrcMemoryImage->BitsChanged();
}

MemoryImage* SexyAppBase::CreateColorizedImage(Image* theImage, const Color& theColor)
{
	MemoryImage* aSrcMemoryImage = dynamic_cast<MemoryImage*>(theImage);

	if (aSrcMemoryImage == nullptr)
		return nullptr;

	MemoryImage* anImage = new MemoryImage(this);

	anImage->Create(theImage->GetWidth(), theImage->GetHeight());

	uint32_t* aSrcBits;
	uint32_t* aDestBits;
	int aNumColors;

	if (aSrcMemoryImage->mColorTable == nullptr)
	{
		aSrcBits = aSrcMemoryImage->GetBits();
		aDestBits = anImage->GetBits();
		aNumColors = theImage->GetWidth()*theImage->GetHeight();
	}
	else
	{
		aSrcBits = aSrcMemoryImage->mColorTable.get();
		anImage->mColorTable = std::make_unique<uint32_t[]>(256);
		aDestBits = anImage->mColorTable.get();
		aNumColors = 256;

		anImage->mColorIndices = std::make_unique<uint8_t[]>(anImage->mWidth*theImage->mHeight);
		memcpy(anImage->mColorIndices.get(), aSrcMemoryImage->mColorIndices.get(), anImage->mWidth*theImage->mHeight);
	}

	if ((theColor.mAlpha <= 255) && (theColor.mRed <= 255) &&
		(theColor.mGreen <= 255) && (theColor.mBlue <= 255))
	{
		for (int i = 0; i < aNumColors; i++)
		{
			uint32_t aColor = aSrcBits[i];

			aDestBits[i] =
				((((aColor & 0xFF000000) >> 8) * theColor.mAlpha) & 0xFF000000) |
				((((aColor & 0x00FF0000) * theColor.mRed) >> 8) & 0x00FF0000) |
				((((aColor & 0x0000FF00) * theColor.mGreen) >> 8) & 0x0000FF00)|
				((((aColor & 0x000000FF) * theColor.mBlue) >> 8) & 0x000000FF);
		}
	}
	else
	{
		for (int i = 0; i < aNumColors; i++)
		{
			uint32_t aColor = aSrcBits[i];

			int aAlpha = ((aColor >> 24) * theColor.mAlpha) / 255;
			int aRed = (((aColor >> 16) & 0xFF) * theColor.mRed) / 255;
			int aGreen = (((aColor >> 8) & 0xFF) * theColor.mGreen) / 255;
			int aBlue = ((aColor & 0xFF) * theColor.mBlue) / 255;

			aAlpha = std::min(aAlpha, 255);
			aRed = std::min(aRed, 255);
			aGreen = std::min(aGreen, 255);
			aBlue = std::min(aBlue, 255);

			aDestBits[i] = (aAlpha << 24) | (aRed << 16) | (aGreen << 8) | (aBlue);
		}
	}

	anImage->BitsChanged();

	return anImage;
}

MemoryImage* SexyAppBase::CopyImage(Image* theImage, const Rect& theRect)
{
	MemoryImage* anImage = new MemoryImage(this);

	anImage->Create(theRect.mWidth, theRect.mHeight);

	Graphics g(anImage);
	g.DrawImage(theImage, -theRect.mX, -theRect.mY);

	anImage->CopyAttributes(theImage);

	return anImage;
}

MemoryImage* SexyAppBase::CopyImage(Image* theImage)
{
	return CopyImage(theImage, Rect(0, 0, theImage->GetWidth(), theImage->GetHeight()));
}

void SexyAppBase::MirrorImage(Image* theImage)
{
	MemoryImage* aSrcMemoryImage = dynamic_cast<MemoryImage*>(theImage);

	uint32_t* aSrcBits = aSrcMemoryImage->GetBits();

	int aPhysSrcWidth = aSrcMemoryImage->mWidth;
	for (int y = 0; y < aSrcMemoryImage->mHeight; y++)
	{
		uint32_t* aLeftBits = aSrcBits + (y * aPhysSrcWidth);
		uint32_t* aRightBits = aLeftBits + (aPhysSrcWidth - 1);

		for (int x = 0; x < (aPhysSrcWidth >> 1); x++)
		{
			uint32_t aSwap = *aLeftBits;

			*(aLeftBits++) = *aRightBits;
			*(aRightBits--) = aSwap;
		}
	}

	aSrcMemoryImage->BitsChanged();
}

void SexyAppBase::FlipImage(Image* theImage)
{
	MemoryImage* aSrcMemoryImage = dynamic_cast<MemoryImage*>(theImage);

	uint32_t* aSrcBits = aSrcMemoryImage->GetBits();

	int aPhysSrcHeight = aSrcMemoryImage->mHeight;
	int aPhysSrcWidth = aSrcMemoryImage->mWidth;
	for (int x = 0; x < aPhysSrcWidth; x++)
	{
		uint32_t* aTopBits    = aSrcBits + x;
		uint32_t* aBottomBits = aTopBits + (aPhysSrcWidth * (aPhysSrcHeight - 1));

		for (int y = 0; y < (aPhysSrcHeight >> 1); y++)
		{
			uint32_t aSwap = *aTopBits;

			*aTopBits = *aBottomBits;
			aTopBits += aPhysSrcWidth;
			*aBottomBits = aSwap;
			aBottomBits -= aPhysSrcWidth;
		}
	}

	aSrcMemoryImage->BitsChanged();
}

void SexyAppBase::RotateImageHue(Sexy::MemoryImage *theImage, int theDelta)
{
	while (theDelta < 0)
		theDelta += 256;

	int aSize = theImage->mWidth * theImage->mHeight;
	uint32_t *aPtr = theImage->GetBits();
	for (int i=0; i<aSize; i++)
	{
		uint32_t aPixel = *aPtr;
		int alpha = aPixel&0xff000000;
		int r = (aPixel>>16)&0xff;
		int g = (aPixel>>8) &0xff;
		int b = aPixel&0xff;

		int maxval = std::max(r, std::max(g, b));
		int minval = std::min(r, std::min(g, b));
		int h = 0;
		int s = 0;
		int l = (minval+maxval)/2;
		int delta = maxval - minval;

		if (delta != 0)
		{
			s = (delta * 256) / ((l <= 128) ? (minval + maxval) : (512 - maxval - minval));

			if (r == maxval)
				h = (g == minval ? 1280 + (((maxval-b) * 256) / delta) :  256 - (((maxval - g) * 256) / delta));
			else if (g == maxval)
				h = (b == minval ?  256 + (((maxval-r) * 256) / delta) :  768 - (((maxval - b) * 256) / delta));
			else
				h = (r == minval ?  768 + (((maxval-g) * 256) / delta) : 1280 - (((maxval - r) * 256) / delta));

			h /= 6;
		}

		h += theDelta;
		if (h >= 256)
			h -= 256;

		double v= (l < 128) ? (l * (255+s))/255 :
				(l+s-l*s/255);

		int y = static_cast<int>(2 * l - v);

		int aColorDiv = (6 * h) / 256;
		int x = static_cast<int>(y + (v - y) * ((h - (aColorDiv * 256 / 6)) * 6) / 255);
		x = std::min(x, 255);

		int z = static_cast<int>(v - (v - y) * ((h - (aColorDiv * 256 / 6)) * 6) / 255);
		z = std::max(z, 0);

		switch (aColorDiv)
		{
			case 0: r = static_cast<int>(v); g = x; b = y; break;
			case 1: r = z; g = static_cast<int>(v); b = y; break;
			case 2: r = y; g = static_cast<int>(v); b = x; break;
			case 3: r = y; g = z; b = static_cast<int>(v); break;
			case 4: r = x; g = y; b = static_cast<int>(v); break;
			case 5: r = static_cast<int>(v); g = y; b = z; break;
			default: r = static_cast<int>(v); g = x; b = y; break;
		}

		*aPtr++ = alpha | (r<<16) | (g << 8) | (b);

	}

	theImage->BitsChanged();
}

uint32_t SexyAppBase::HSLToRGB(int h, int s, int l)
{
	int r;
	int g;
	int b;

	double v= (l < 128) ? (l * (255+s))/255 :
			(l+s-l*s/255);

	int y = static_cast<int>(2 * l - v);

	int aColorDiv = (6 * h) / 256;
	int x = static_cast<int>(y + (v - y) * ((h - (aColorDiv * 256 / 6)) * 6) / 255);
	x = std::min(x, 255);

	int z = static_cast<int>(v - (v - y) * ((h - (aColorDiv * 256 / 6)) * 6) / 255);
	z = std::max(z, 0);

	switch (aColorDiv)
	{
		case 0: r = static_cast<int>(v); g = x; b = y; break;
		case 1: r = z; g = static_cast<int>(v); b = y; break;
		case 2: r = y; g = static_cast<int>(v); b = x; break;
		case 3: r = y; g = z; b = static_cast<int>(v); break;
		case 4: r = x; g = y; b = static_cast<int>(v); break;
		case 5: r = static_cast<int>(v); g = y; b = z; break;
		default: r = static_cast<int>(v); g = x; b = y; break;
	}

	return 0xFF000000 | (r << 16) | (g << 8) | (b);
}

uint32_t SexyAppBase::RGBToHSL(int r, int g, int b)
{
	int maxval = std::max(r, std::max(g, b));
	int minval = std::min(r, std::min(g, b));
	int hue = 0;
	int saturation = 0;
	int luminosity = (minval+maxval)/2;
	int delta = maxval - minval;

	if (delta != 0)
	{
		saturation = (delta * 256) / ((luminosity <= 128) ? (minval + maxval) : (512 - maxval - minval));

		if (r == maxval)
			hue = (g == minval ? 1280 + (((maxval-b) * 256) / delta) :  256 - (((maxval - g) * 256) / delta));
		else if (g == maxval)
			hue = (b == minval ?  256 + (((maxval-r) * 256) / delta) :  768 - (((maxval - b) * 256) / delta));
		else
			hue = (r == minval ?  768 + (((maxval-g) * 256) / delta) : 1280 - (((maxval - r) * 256) / delta));

		hue /= 6;
	}

	return 0xFF000000 | (hue) | (saturation << 8) | (luminosity << 16);
}

void SexyAppBase::HSLToRGB(const uint32_t* theSource, uint32_t* theDest, int theSize)
{
	for (int i = 0; i < theSize; i++)
	{
		uint32_t src = theSource[i];
		theDest[i] = (src & 0xFF000000) | (HSLToRGB((src & 0xFF), (src >> 8) & 0xFF, (src >> 16) & 0xFF) & 0x00FFFFFF);
	}
}

void SexyAppBase::RGBToHSL(const uint32_t* theSource, uint32_t* theDest, int theSize)
{
	for (int i = 0; i < theSize; i++)
	{
		uint32_t src = theSource[i];
		theDest[i] = (src & 0xFF000000) | (RGBToHSL(((src >> 16) & 0xFF), (src >> 8) & 0xFF, (src & 0xFF)) & 0x00FFFFFF);
	}
}

void SexyAppBase::PrecacheAdditive(MemoryImage* theImage)
{
	theImage->GetRLAdditiveData(mGLInterface.get());
}

void SexyAppBase::PrecacheAlpha(MemoryImage* theImage)
{
	theImage->GetRLAlphaData();
}

void SexyAppBase::PrecacheNative(MemoryImage* theImage)
{
	theImage->GetNativeAlphaData(mGLInterface.get());
}


void SexyAppBase::PlaySample(intptr_t theSoundNum)
{
	if (!mSoundManager)
		return;

	SoundInstance* aSoundInstance = mSoundManager->GetSoundInstance(theSoundNum);
	if (aSoundInstance != nullptr)
	{
		aSoundInstance->Play(false, true);
	}
}


void SexyAppBase::PlaySample(intptr_t theSoundNum, int thePan)
{
	if (!mSoundManager)
		return;

	SoundInstance* aSoundInstance = mSoundManager->GetSoundInstance(theSoundNum);
	if (aSoundInstance != nullptr)
	{
		aSoundInstance->SetPan(thePan);
		aSoundInstance->Play(false, true);
	}
}

bool SexyAppBase::IsMuted()
{
	return mMuteCount > 0;
}

void SexyAppBase::Mute(bool autoMute)
{
	mMuteCount++;
	if (autoMute)
		mAutoMuteCount++;

	SetMusicVolume(mMusicVolume);
	SetSfxVolume(mSfxVolume);
}

void SexyAppBase::Unmute(bool autoMute)
{
	if (mMuteCount > 0)
	{
		mMuteCount--;
		if (autoMute)
			mAutoMuteCount--;
	}

	SetMusicVolume(mMusicVolume);
	SetSfxVolume(mSfxVolume);
}


double SexyAppBase::GetMusicVolume()
{
	return mMusicVolume;
}

void SexyAppBase::SetMusicVolume(double theVolume)
{
	mMusicVolume = theVolume;

	if (mMusicInterface != nullptr)
		mMusicInterface->SetVolume((mMuteCount > 0) ? 0.0 : mMusicVolume);
}

double SexyAppBase::GetSfxVolume()
{
	return mSfxVolume;
}

void SexyAppBase::SetSfxVolume(double theVolume)
{
	mSfxVolume = theVolume;

	if (mSoundManager != nullptr)
		mSoundManager->SetVolume((mMuteCount > 0) ? 0.0 : mSfxVolume);
}

double SexyAppBase::GetMasterVolume()
{
	return mSoundManager->GetMasterVolume();
}

void SexyAppBase::SetMasterVolume(double theMasterVolume)
{
	mSfxVolume = theMasterVolume;
	mSoundManager->SetMasterVolume(mSfxVolume);
}

void SexyAppBase::AddMemoryImage(MemoryImage* theMemoryImage)
{
	std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
	mMemoryImageSet.insert(theMemoryImage);
}

void SexyAppBase::RemoveMemoryImage(MemoryImage* theMemoryImage)
{
	if (mGLInterface)
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		MemoryImageSet::iterator anItr = mMemoryImageSet.find(theMemoryImage);
		if (anItr != mMemoryImageSet.end())
			mMemoryImageSet.erase(anItr);
	}

	Remove3DData(theMemoryImage);
}

void SexyAppBase::Remove3DData(MemoryImage* theMemoryImage)
{
	if (mGLInterface)
		mGLInterface->Remove3DData(theMemoryImage);
}


bool SexyAppBase::Is3DAccelerationSupported()
{
	return true;
}

bool SexyAppBase::Is3DAccelerationRecommended()
{
	return true;
}

void SexyAppBase::Set3DAcclerated([[maybe_unused]] bool is3D, [[maybe_unused]] bool reinit)
{
	// 3D acceleration toggle not implemented
}

SharedImageRef SexyAppBase::SetSharedImage(const std::string& theFileName, const std::string& theVariant, MemoryImage* theImage, bool* isNew)
{
	std::string anUpperFileName = StringToUpper(theFileName);
	std::string anUpperVariant = StringToUpper(theVariant);

	std::pair<SharedImageMap::iterator, bool> aResultPair;
	SharedImageRef aSharedImageRef;

	if (mGLInterface != nullptr) {
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		aResultPair = mSharedImageMap.try_emplace(SharedImageMap::key_type(anUpperFileName, anUpperVariant));
		aSharedImageRef = &aResultPair.first->second;
	} else {
		aResultPair = mSharedImageMap.try_emplace(SharedImageMap::key_type(anUpperFileName, anUpperVariant));
		aSharedImageRef = &aResultPair.first->second;
	}

	if (isNew != nullptr)
		*isNew = aResultPair.second;

	if (aResultPair.second)
	{
		aSharedImageRef.mSharedImage->mImage = theImage;
	}

	return aSharedImageRef;
}

SharedImageRef SexyAppBase::GetSharedImage(const std::string& theFileName, const std::string& theVariant, bool* isNew, uint32_t theAlphaComposeColor)
{
	std::string anUpperFileName = StringToUpper(theFileName);
	std::string anUpperVariant = StringToUpper(theVariant);

	std::pair<SharedImageMap::iterator, bool> aResultPair;
	SharedImageRef aSharedImageRef;

	if (mGLInterface != nullptr) {
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		aResultPair = mSharedImageMap.try_emplace(SharedImageMap::key_type(anUpperFileName, anUpperVariant));
		aSharedImageRef = &aResultPair.first->second;
	} else {
		aResultPair = mSharedImageMap.try_emplace(SharedImageMap::key_type(anUpperFileName, anUpperVariant));
		aSharedImageRef = &aResultPair.first->second;
	}

	if (isNew != nullptr)
		*isNew = aResultPair.second;

	if (aResultPair.second)
	{
		// Leading '!' means create a blank image rather than loading from file
		if ((theFileName.length() > 0) && (theFileName[0] == '!'))
			aSharedImageRef.mSharedImage->mImage = new MemoryImage(this);
		else
			aSharedImageRef.mSharedImage->mImage = GetImage(theFileName, false, theAlphaComposeColor);
	}

	return aSharedImageRef;
}

void SexyAppBase::CleanSharedImages()
{
	if (mGLInterface == nullptr) return;

	std::vector<MemoryImage*> imagesToDelete;
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);

		if (mCleanupSharedImages.load(std::memory_order_relaxed))
		{
			// Delete shared images with reference counts of 0
			// This doesn't occur in ~SharedImageRef because sometimes we can not only access the image
			//  through the SharedImageRef returned by GetSharedImage, but also by calling GetSharedImage
			//  again with the same params -- so we can have instances where we do the 'final' deref on
			//  an image but immediately re-request it via GetSharedImage
			SharedImageMap::iterator aSharedImageItr = mSharedImageMap.begin();
			while (aSharedImageItr != mSharedImageMap.end())
			{
				SharedImage* aSharedImage = &aSharedImageItr->second;
				if (aSharedImage->mRefCount == 0)
				{
					imagesToDelete.push_back(aSharedImage->mImage);
					mSharedImageMap.erase(aSharedImageItr++);
				}
				else
					++aSharedImageItr;
			}

			mCleanupSharedImages.store(false, std::memory_order_relaxed);
		}
	}

	for (MemoryImage* img : imagesToDelete)
		delete img;
}

void SexyAppBase::DiscardReloadableImageBits()
{
#ifdef PVZP_LOW_MEMORY
	if (mGLInterface == nullptr || !Is3DAccelerated())
		return;

	std::vector<MemoryImage*> anImages;
	{
		std::scoped_lock anAutoCrit(mGLInterface->mCritSect);
		anImages.assign(mMemoryImageSet.begin(), mMemoryImageSet.end());
	}
	for (MemoryImage* anImage : anImages)
		anImage->DiscardReloadableBits();
#endif
}
