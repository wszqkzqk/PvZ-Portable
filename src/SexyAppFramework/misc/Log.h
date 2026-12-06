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

#ifndef PVZP_SEXYAPPFRAMEWORK_MISC_LOG_H
#define PVZP_SEXYAPPFRAMEWORK_MISC_LOG_H

#include <format>
#include <string_view>

namespace Sexy
{

enum class SexyLogPriority { Info, Error };

void				DispatchLogLn(SexyLogPriority thePriority, std::string_view theText);
void				RegisterLogFileSink(std::string_view thePath);

template<typename... Args>
void				LogInfoLn(std::format_string<Args...> theFmt, Args&&... theArgs)
{
	DispatchLogLn(SexyLogPriority::Info, std::vformat(theFmt.get(), std::make_format_args(theArgs...)));
}

template<typename... Args>
void				LogErrorLn(std::format_string<Args...> theFmt, Args&&... theArgs)
{
	DispatchLogLn(SexyLogPriority::Error, std::vformat(theFmt.get(), std::make_format_args(theArgs...)));
}

}

#endif // PVZP_SEXYAPPFRAMEWORK_MISC_LOG_H
