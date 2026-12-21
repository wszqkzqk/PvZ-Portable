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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLIMAGE_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLIMAGE_H
#include <cstdint>

#include "MemoryImage.h"

namespace Sexy
{

class GLInterface;

// Back-buffer render target created only by GLInterface; all other images are MemoryImage.
class GLImage : public MemoryImage
{
	friend class			GLInterface;

	explicit GLImage(GLInterface* theGLInterface);

public:
	GLInterface*			mGLInterface;

	~GLImage() override = default;

	void					FillRect(const Rect& theRect, const Color& theColor, int theDrawMode) override;
	void					DrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor, int theDrawMode) override;
	void					Blt(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None) override;
	void					BltF(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Rect &theClipRect, const Color& theColor, int theDrawMode, ImageFilter theFilter) override;
	void					BltRotated(Image* theImage, float theX, float theY, const Rect &theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, double theRot, float theRotCenterX, float theRotCenterY, ImageFilter theFilter) override;
	void					StretchBlt(Image* theImage, const Rect& theDestRect, const Rect& theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, bool fastStretch, ImageFilter theFilter) override;
	void					BltMatrix(Image* theImage, float x, float y, const SexyMatrix3 &theMatrix, const Rect* theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, bool blend, ImageFilter theFilter) override;
	void					BltTrianglesTex(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, const Rect& theClipRect, const Color &theColor, int theDrawMode, float tx, float ty, bool blend, ImageFilter theFilter) override;
	void					BltTrianglesTexMixed(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, const Rect& theClipRect, const Color &theColor, const uint8_t* theDrawModes, float tx, float ty, bool blend, ImageFilter theFilter) override;
	bool					CanMixBlendModes() override;
	bool					IsScreenTarget() const override { return true; }

	void					BltMirror(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None) override;
	void					StretchBltMirror(Image* theImage, const Rect& theDestRectOrig, const Rect& theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, bool fastStretch, ImageFilter theFilter) override;
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLIMAGE_H
