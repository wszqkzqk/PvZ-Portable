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

#include "misc/FileDialog.h"

#include <mutex>
#include <utility>
#include <vector>
#include <SDL3/SDL.h>

#include "FileSystem.h"
#include "SexyAppBase.h"

namespace Sexy
{

struct DialogState
{
	std::mutex mMutex;
	std::vector<std::function<void()>> mPending;
	bool mActive = false;
};

// Intentionally leaked: detached OS picker threads may finish after static destruction at exit.
static DialogState& GetDialogState()
{
	static auto* sState = new DialogState;
	return *sState;
}

static void EnqueueCallback(std::function<void()> theTask)
{
	auto& aState = GetDialogState();
	std::scoped_lock aLock(aState.mMutex);
	aState.mPending.push_back(std::move(theTask));
}

#if !defined(__SWITCH__) && !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_IOS)
static void FinishDialog(std::function<void(const std::string&, const std::string&)> theCallback, std::string thePath, std::string theError = "")
{
	EnqueueCallback([aCallback = std::move(theCallback), aPath = std::move(thePath), aError = std::move(theError)]() {
		GetDialogState().mActive = false;
		aCallback(aPath, aError);
	});
}

struct SdlDialogRequest
{
	std::function<void(const std::string&, const std::string&)> mCallback;
};

static void SDLCALL OnSdlDialogResult(void* theUserdata, const char* const* theFilelist, int)
{
	std::unique_ptr<SdlDialogRequest> aRequest(static_cast<SdlDialogRequest*>(theUserdata));
	if (theFilelist == nullptr)
	{
		FinishDialog(std::move(aRequest->mCallback), "", SDL_GetError());
		return;
	}
	const std::string aPath = theFilelist[0] != nullptr ? theFilelist[0] : "";
	FinishDialog(std::move(aRequest->mCallback), aPath);
}
#endif

bool IsFileDialogSupported([[maybe_unused]] FileDialogKind theKind)
{
	// SDL3 has no native file dialog backend on Switch, Web, or iOS.
#if defined(__SWITCH__) || defined(__EMSCRIPTEN__) || defined(SDL_PLATFORM_IOS)
	return false;
#elif defined(__ANDROID__) && !defined(__TERMUX__)
	return theKind != FileDialogKind::OpenFolder;
#else
	return true;
#endif
}

void ShowFileDialog(FileDialogKind theKind, [[maybe_unused]] std::string_view theDefaultName, std::function<void(const std::string&, const std::string&)> theCallback)
{
	auto& aState = GetDialogState();
	if (!IsFileDialogSupported(theKind) || aState.mActive)
	{
		// Do not touch mActive: an earlier picker may still be open.
		EnqueueCallback([aCallback = std::move(theCallback)]() { aCallback("", ""); });
		return;
	}
	aState.mActive = true;

#if !defined(__SWITCH__) && !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_IOS)
	// "*" lets Android SAF match ZIPs reported as x-zip-compressed or octet-stream.
	static constexpr SDL_DialogFileFilter kOpenZipFilter[] = { { "ZIP archives", "zip" }, { "All files", "*" } };
	static constexpr SDL_DialogFileFilter kSaveZipFilter[] = { { "ZIP archives", "zip" } };
	static constexpr SDL_DialogFileFilter kDemoFilter[] = { { "Demo recordings", "dmo" } };
	auto* aRequest = new SdlDialogRequest{ std::move(theCallback) };
	SDL_Window* aWindow = gSexyAppBase ? gSexyAppBase->mWindow.get() : nullptr;
	const std::string aDefaultPath = GetAppDataPath(theDefaultName);
	switch (theKind)
	{
		case FileDialogKind::OpenZip:
			SDL_ShowOpenFileDialog(OnSdlDialogResult, aRequest, aWindow, kOpenZipFilter, 2, nullptr, false);
			break;
		case FileDialogKind::SaveZip:
			SDL_ShowSaveFileDialog(OnSdlDialogResult, aRequest, aWindow, kSaveZipFilter, 1, aDefaultPath.c_str());
			break;
		case FileDialogKind::OpenFolder:
			SDL_ShowOpenFolderDialog(OnSdlDialogResult, aRequest, aWindow, nullptr, false);
			break;
		case FileDialogKind::OpenDemo:
			SDL_ShowOpenFileDialog(OnSdlDialogResult, aRequest, aWindow, kDemoFilter, 1, nullptr, false);
			break;
		case FileDialogKind::SaveDemo:
			SDL_ShowSaveFileDialog(OnSdlDialogResult, aRequest, aWindow, kDemoFilter, 1, aDefaultPath.c_str());
			break;
	}
#endif
}

void RunPendingFileDialogCallbacks()
{
	auto& aState = GetDialogState();
	std::vector<std::function<void()>> aTasks;
	{
		std::scoped_lock aLock(aState.mMutex);
		aTasks.swap(aState.mPending);
	}
	for (auto& aTask : aTasks)
		aTask();
}

}
