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

#ifndef PVZP_SEXYAPPFRAMEWORK_MISC_FILEDIALOG_H
#define PVZP_SEXYAPPFRAMEWORK_MISC_FILEDIALOG_H

#include <functional>
#include <string>
#include <string_view>

namespace Sexy
{

enum class FileDialogKind
{
	OpenZip,
	OpenFolder,
	SaveZip,
	OpenDemo,
	SaveDemo,
};

bool IsFileDialogSupported(FileDialogKind theKind);
// Calls back on the main thread with the picked path/URI (empty on cancel) and an error message on failure.
void ShowFileDialog(FileDialogKind theKind, std::string_view theDefaultName, std::function<void(const std::string&, const std::string&)> theCallback);
void RunPendingFileDialogCallbacks();

}

#endif // PVZP_SEXYAPPFRAMEWORK_MISC_FILEDIALOG_H
