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

#ifndef PVZP_SEXYAPPFRAMEWORK_PLATFORM_OHOS_OHOSBRIDGE_H
#define PVZP_SEXYAPPFRAMEWORK_PLATFORM_OHOS_OHOSBRIDGE_H

// NAPI bridge for functionality not exposed by SDL3's HarmonyOS backend.

// Asks the ArkTS shell to terminateSelf() the ability and waits briefly for the process to go away.
// Returning from SDL_main makes SDL call exit(), which HarmonyOS reports as a crash.
void PvzpOhosTerminateApp();

#endif // PVZP_SEXYAPPFRAMEWORK_PLATFORM_OHOS_OHOSBRIDGE_H
