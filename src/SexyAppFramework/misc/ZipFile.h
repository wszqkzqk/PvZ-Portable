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

#ifndef PVZP_SEXYAPPFRAMEWORK_MISC_ZIPFILE_H
#define PVZP_SEXYAPPFRAMEWORK_MISC_ZIPFILE_H

#include <filesystem>
#include <string>
#include <string_view>

namespace Sexy
{

bool ExtractZip(std::string_view theZipFile, const std::filesystem::path& theDestDir, std::string* theError = nullptr);
bool WriteZip(std::string_view theZipFile, const std::filesystem::path& theSourceDir, std::string* theError = nullptr);

}

#endif // PVZP_SEXYAPPFRAMEWORK_MISC_ZIPFILE_H
