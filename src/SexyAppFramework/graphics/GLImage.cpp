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

#include "GLImage.h"
#include "misc/Debug.h"
#include "misc/Rect.h"
#include "graphics/GLInterface.h"
#include "Image.h"

using namespace Sexy;

GLImage::GLImage(GLInterface *theGLInterface)
	: MemoryImage(theGLInterface->mApp), mGLInterface(theGLInterface)
{
}

void GLImage::FillRect(const Rect& theRect, const Color& theColor, int theDrawMode)
{
	mGLInterface->FillRect(theRect,theColor,theDrawMode);
}

void GLImage::DrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor, int theDrawMode)
{
	mGLInterface->DrawLine(theStartX,theStartY,theEndX,theEndY,theColor,theDrawMode);
}

void GLImage::Blt(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	DBG_ASSERTE((theColor.mRed >= 0) && (theColor.mRed <= 255));
	DBG_ASSERTE((theColor.mGreen >= 0) && (theColor.mGreen <= 255));
	DBG_ASSERTE((theColor.mBlue >= 0) && (theColor.mBlue <= 255));
	DBG_ASSERTE((theColor.mAlpha >= 0) && (theColor.mAlpha <= 255));

	CommitBits();

	mGLInterface->Blt(theImage,theX,theY,theSrcRect,theColor,theDrawMode,linearFilter,theFilter);
}

void GLImage::BltF(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Rect &theClipRect, const Color& theColor, int theDrawMode, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	FRect aClipRect(theClipRect.mX,theClipRect.mY,theClipRect.mWidth,theClipRect.mHeight);
	FRect aDestRect(theX,theY,theSrcRect.mWidth,theSrcRect.mHeight);

	FRect anIntersect = aDestRect.Intersection(aClipRect);
	if (anIntersect.mWidth!=aDestRect.mWidth || anIntersect.mHeight!=aDestRect.mHeight)
	{
		if (anIntersect.mWidth!=0 && anIntersect.mHeight!=0)
			mGLInterface->BltClipF(theImage,theX,theY,theSrcRect,&theClipRect,theColor,theDrawMode,true,theFilter);
	}
	else
		mGLInterface->Blt(theImage,theX,theY,theSrcRect,theColor,theDrawMode,true,theFilter);
}

void GLImage::BltRotated(Image* theImage, float theX, float theY, const Rect &theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, double theRot, float theRotCenterX, float theRotCenterY, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	CommitBits();

	mGLInterface->BltRotated(theImage,theX,theY,&theClipRect,theColor,theDrawMode,theRot,theRotCenterX,theRotCenterY,theSrcRect,theFilter);
}

void GLImage::StretchBlt(Image* theImage, const Rect& theDestRect, const Rect& theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, bool fastStretch, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	CommitBits();

	mGLInterface->StretchBlt(theImage,theDestRect,theSrcRect,&theClipRect,theColor,theDrawMode,fastStretch,false,theFilter);
}

void GLImage::BltMatrix(Image* theImage, float x, float y, const SexyMatrix3 &theMatrix, const Rect* theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, bool blend, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	mGLInterface->BltTransformed(theImage,theClipRect,theColor,theDrawMode,theSrcRect,theMatrix,blend,x,y,true,theFilter);
}

void GLImage::BltTrianglesTex(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, [[maybe_unused]] const Rect& theClipRect, const Color &theColor, int theDrawMode, float tx, float ty, bool blend, ImageFilter theFilter)
{
	theTexture->mDrawn = true;

	mGLInterface->DrawTrianglesTex(theVertices,theNumTriangles,theColor,theDrawMode,theTexture,tx,ty,blend,theFilter);
}

void GLImage::BltTrianglesTexMixed(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, [[maybe_unused]] const Rect& theClipRect, const Color &theColor, const uint8_t* theDrawModes, float tx, float ty, bool blend, ImageFilter theFilter)
{
	theTexture->mDrawn = true;

	mGLInterface->DrawTrianglesTexMixed(theVertices,theNumTriangles,theColor,theTexture,theDrawModes,tx,ty,blend,theFilter);
}

bool GLImage::CanMixBlendModes()
{
	// Mixed blending preserves screen RGB but not destination alpha, so it is limited to the screen target.
	return this == mGLInterface->GetScreenImage();
}

void GLImage::BltMirror(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter, ImageFilter theFilter)
{
	DBG_ASSERTE((theColor.mRed >= 0) && (theColor.mRed <= 255));
	DBG_ASSERTE((theColor.mGreen >= 0) && (theColor.mGreen <= 255));
	DBG_ASSERTE((theColor.mBlue >= 0) && (theColor.mBlue <= 255));
	DBG_ASSERTE((theColor.mAlpha >= 0) && (theColor.mAlpha <= 255));

	CommitBits();

	mGLInterface->BltMirror(theImage,theX,theY,theSrcRect,theColor,theDrawMode,linearFilter,theFilter);
}

void GLImage::StretchBltMirror(Image* theImage, const Rect& theDestRectOrig, const Rect& theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, bool fastStretch, ImageFilter theFilter)
{
	theImage->mDrawn = true;

	CommitBits();

	mGLInterface->StretchBlt(theImage,theDestRectOrig,theSrcRect,&theClipRect,theColor,theDrawMode,fastStretch,true,theFilter);
}
