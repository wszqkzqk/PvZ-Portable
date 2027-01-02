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

#include "SexyApp.h"

#include <SDL3/SDL.h>
#include <time.h>
#include "misc/Log.h"

using namespace Sexy;

SexyApp* Sexy::gSexyApp = nullptr;

SexyApp::SexyApp()
{
	gSexyApp = this;

	mDemoPrefix = "pvzp";
	mDemoFileName = mDemoPrefix + ".dmo";

	mBuildNum = 0;
}

SexyApp::~SexyApp()
{
}

void SexyApp::ReadFromRegistry()
{
	SexyAppBase::ReadFromRegistry();
}

void SexyApp::WriteToRegistry()
{
	SexyAppBase::WriteToRegistry();
}

void SexyApp::PreDisplayHook()
{
}

void SexyApp::InitPropertiesHook()
{
	// Load properties if we need to
	LoadProperties("properties/partner.xml", false, true);

#if !defined(SDL_PLATFORM_IOS) && (!defined(__ANDROID__) || defined(__TERMUX__)) && !defined(__SWITCH__) && !defined(__EMSCRIPTEN__)
	mIsWindowed = GetBoolean("DefaultWindowed", mIsWindowed);
#endif
}

void SexyApp::Init()
{
	Sexy::LogInfoLn("Product: {}", mProdName);
	Sexy::LogInfoLn("BuildNum: {}", mBuildNum);
	Sexy::LogInfoLn("CommitDate: {}", mCommitDate);

	SexyAppBase::Init();
}

void SexyApp::PreTerminate()
{
}

void SexyApp::UpdateFrames()
{
	SexyAppBase::UpdateFrames();
}
