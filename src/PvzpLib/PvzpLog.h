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

#ifndef PVZP_PVZPLIB_PVZPLOG_H
#define PVZP_PVZPLIB_PVZPLOG_H

#include <cstdint>
#include <ctime>
#include <format>
#include <string_view>
#include "PvzpDebug.h"
#include "misc/Log.h"

template<typename... Args>
void				PvzpLogLn(std::format_string<Args...> theFmt, Args&&... theArgs)
{
	Sexy::DispatchLogLn(Sexy::SexyLogPriority::Info, std::vformat(theFmt.get(), std::make_format_args(theArgs...)));
}

template<typename... Args>
void				PvzpTraceWithoutSpamming(std::format_string<Args...> theFmt, Args&&... theArgs)
{
	static uint64_t gLastTraceTime = 0LL;
	uint64_t aTime = std::time(nullptr);
	if (aTime <= gLastTraceTime) // at most one trace per second
		return;

	gLastTraceTime = aTime;
	Sexy::DispatchLogLn(Sexy::SexyLogPriority::Info, std::vformat(theFmt.get(), std::make_format_args(theArgs...)));
}

template<typename... Args>
[[noreturn]] void	PvzpAssertFailed(const char* theCondition, const char* theFile, int theLine, std::format_string<Args...> theMsg, Args&&... theArgs)
{
	PvzpAssertReport(theCondition, theFile, theLine, std::vformat(theMsg.get(), std::make_format_args(theArgs...)));
}

#endif // PVZP_PVZPLIB_PVZPLOG_H
