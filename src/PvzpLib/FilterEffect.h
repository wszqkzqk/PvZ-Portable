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

#ifndef PVZP_PVZPLIB_FILTEREFFECT_H
#define PVZP_PVZPLIB_FILTEREFFECT_H

#include "graphics/Image.h"
#include <cstdint>

// Values are serialized in save games (Reanimation::mFilterEffect); do not renumber.
enum FilterEffect : int32_t
{
	FILTER_EFFECT_NONE = -1,
	FILTER_EFFECT_WASHED_OUT,
	FILTER_EFFECT_LESS_WASHED_OUT,
	FILTER_EFFECT_WHITE,
	NUM_FILTER_EFFECTS
};

inline Sexy::ImageFilter ToImageFilter(FilterEffect theEffect)
{
	switch (theEffect)
	{
	case FILTER_EFFECT_WASHED_OUT:		return Sexy::ImageFilter::WashedOut;
	case FILTER_EFFECT_LESS_WASHED_OUT:	return Sexy::ImageFilter::LessWashedOut;
	case FILTER_EFFECT_WHITE:			return Sexy::ImageFilter::White;
	default:							return Sexy::ImageFilter::None;
	}
}

#endif //PVZP_PVZPLIB_FILTEREFFECT_H
