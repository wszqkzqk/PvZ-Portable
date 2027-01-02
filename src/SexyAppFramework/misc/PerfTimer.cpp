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

#include "PerfTimer.h"
#include <SDL3/SDL.h>
#include <cstdint>

using namespace Sexy;

PerfTimer::PerfTimer()
{
	mDuration = 0;
	mStart = 0;
	mRunning = false;
}

void PerfTimer::CalcDuration()
{
	int64_t anEnd = SDL_GetPerformanceCounter();
	int64_t aFreq = SDL_GetPerformanceFrequency();
	mDuration = ((anEnd-mStart)*1000)/(double)aFreq;
}

void PerfTimer::Start()
{
	mRunning = true;
	mStart = SDL_GetPerformanceCounter();
}

void PerfTimer::SetStartTime(int theTimeMillisecondsAgo)
{
	mStart = SDL_GetPerformanceCounter() - static_cast<int64_t>(theTimeMillisecondsAgo) * SDL_GetPerformanceFrequency() / 1000;
	mRunning = true;
}

void PerfTimer::Stop()
{
	if(mRunning)
	{
		CalcDuration();
		mRunning = false;
	}
}

double PerfTimer::GetDuration()
{
	if(mRunning)
		CalcDuration();

	return mDuration;
}
