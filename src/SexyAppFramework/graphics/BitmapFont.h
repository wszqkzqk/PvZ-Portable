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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_BITMAPFONT_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_BITMAPFONT_H

#include "graphics/Font.h"
#include <memory>

namespace Sexy
{

class MemoryImage;

// Built-in fallback font for dialogs shown before game assets (and their fonts) are loaded.
class BitmapFont : public _Font
{
public:
	int								mScale;
	std::shared_ptr<MemoryImage>	mAtlas;

	explicit BitmapFont(int theScale = 1);

	int								StringWidth(std::string_view theString) override;
	int								CharWidth(char32_t theChar) override;
	int								CharWidthKern(char32_t theChar, char32_t) override { return CharWidth(theChar); }
	void							DrawString(Graphics* g, int theX, int theY, std::string_view theString, const Color& theColor, const Rect& theClipRect) override;
	_Font*							Duplicate() override { return new BitmapFont(*this); }
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_GRAPHICS_BITMAPFONT_H
