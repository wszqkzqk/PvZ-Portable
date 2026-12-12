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

#ifndef PVZP_SEXYAPPFRAMEWORK_MISC_RESOURCEGROUPTRACKER_H
#define PVZP_SEXYAPPFRAMEWORK_MISC_RESOURCEGROUPTRACKER_H

#include <string>
#include <vector>

namespace Sexy
{

class ResourceGroupTracker
{
	std::vector<std::string> mGroups;

public:
	ResourceGroupTracker() = default;
	~ResourceGroupTracker() { Release(); }
	ResourceGroupTracker(const ResourceGroupTracker&) = delete;
	ResourceGroupTracker& operator=(const ResourceGroupTracker&) = delete;

	bool					Acquire(const std::string& theGroup);
	void					Release();
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_MISC_RESOURCEGROUPTRACKER_H
