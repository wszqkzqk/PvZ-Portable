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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_MEMORYIMAGE_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_MEMORYIMAGE_H

#include <memory>
#include <cstdint>

#include "Image.h"

#define PVZP_OPTIMIZE_SOFTWARE_DRAWING
#ifdef PVZP_OPTIMIZE_SOFTWARE_DRAWING
extern bool gOptimizeSoftwareDrawing;
#endif

namespace Sexy
{

const uint32_t MEMORYCHECK_ID = 0x4BEEFADE;

class NativeDisplay;
class SexyAppBase;
struct TextureData;

enum RenderImageFlags
{
	RenderImageFlag_MinimizeNumSubdivisions	=			0x0001,		// legacy flag; images already use a single NPOT page up to GL_MAX_TEXTURE_SIZE
	RenderImageFlag_Use64By64Subdivisions	=			0x0002,		// good to use with image strips so the entire texture isn't pulled in when drawing just a piece
	RenderImageFlag_UseA4R4G4B4				=			0x0004,		// images with not too many color gradients work well in this format
	RenderImageFlag_UseA8R8G8B8				=			0x0008,		// non-alpha images will be stored as R5G6B5 by default so use this option if you want a 32-bit non-alpha image
	RenderImageFlag_Repeat					=			0x0010,		// use GL_REPEAT sampling for this texture
	RenderImageFlag_TextureMask				=			0x001F		// mask for flags that affect texture state/layout (excludes transient flags like sanding)
};

class MemoryImage : public Image
{
public:
	std::unique_ptr<uint32_t[]>		mBits;
	int						mBitsChangedCount;
	TextureData*			mRenderData;
	uint32_t				mRenderFlags;	// see RenderImageFlags

	std::unique_ptr<uint32_t[]>		mColorTable;
	std::unique_ptr<uint8_t[]>		mColorIndices;

	bool					mForcedMode;
	bool					mHasTrans;
	bool					mHasAlpha;
	bool					mIsVolatile;
	bool					mPurgeBits;
	bool					mWantPal;

	std::unique_ptr<uint32_t[]>		mNativeAlphaData;
	std::unique_ptr<uint8_t[]>		mRLAlphaData;
	std::unique_ptr<uint8_t[]>		mRLAdditiveData;

	bool					mBitsChanged;
	SexyAppBase*			mApp;
	uint32_t				mAlphaComposeColor;

private:
	void					Init();

public:
	virtual void*			GetNativeAlphaData(NativeDisplay *theNative);
	virtual uint8_t*			GetRLAlphaData();
	virtual uint8_t*			GetRLAdditiveData(NativeDisplay *theNative);
	virtual void			PurgeBits();
	void					DiscardReloadableBits();
	virtual void			DeleteSWBuffers();
	virtual void			Delete3DBuffers();
	virtual void			DeleteExtraBuffers();
	virtual void			ReInit();

	virtual void			BitsChanged();
	virtual void			CommitBits();

	virtual void			DeleteNativeData();

	void					NormalBlt(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor);
	void					AdditiveBlt(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor);

	void					NormalDrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor);
	void					AdditiveDrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor);

	void					SlowStretchBlt(Image* theImage, const Rect& theDestRect, const FRect& theSrcRect, const Color& theColor, int theDrawMode);
	void					FastStretchBlt(Image* theImage, const Rect& theDestRect, const FRect& theSrcRect, const Color& theColor, int theDrawMode);
	bool					BltRotatedClipHelper(float &theX, float &theY, const Rect &theSrcRect, const Rect &theClipRect, double theRot, FRect &theDestRect, float theRotCenterX, float theRotCenterY);
	bool					StretchBltClipHelper(const Rect &theSrcRect, const Rect &theClipRect, const Rect &theDestRect, FRect &theSrcRectOut, Rect &theDestRectOut);
	bool					StretchBltMirrorClipHelper(const Rect &theSrcRect, const Rect &theClipRect, const Rect &theDestRect, FRect &theSrcRectOut, Rect &theDestRectOut);
	void					BltMatrixHelper(Image* theImage, float x, float y, const SexyMatrix3 &theMatrix, const Rect& theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, void *theSurface, int theBytePitch, int thePixelFormat, bool blend);
	void					BltTrianglesTexHelper(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, const Rect &theClipRect, const Color &theColor, int theDrawMode, void *theSurface, int theBytePitch, int thePixelFormat, float tx, float ty, bool blend);

public:
	MemoryImage();
	MemoryImage(SexyAppBase* theApp);
	MemoryImage(const MemoryImage& theMemoryImage) = delete;
	MemoryImage& operator=(const MemoryImage& theMemoryImage) = delete;
	~MemoryImage() override;

	virtual void			Clear();
	virtual void			SetBits(uint32_t* theBits, int theWidth, int theHeight, bool commitBits = true);
	void					AdoptBits(std::unique_ptr<uint32_t[]>&& theBits, int theWidth, int theHeight, bool commitBits = true);
	virtual void			Create(int theWidth, int theHeight);
	virtual uint32_t*		GetBits();

	void					FillRect(const Rect& theRect, const Color& theColor, int theDrawMode) override;
	void					ClearRect(const Rect& theRect) override;
	void					DrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor, int theDrawMode) override;

	void					Blt(Image* theImage, int theX, int theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None) override;
	void					BltF(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Rect &theClipRect, const Color& theColor, int theDrawMode, ImageFilter theFilter) override;
	void					BltRotated(Image* theImage, float theX, float theY, const Rect &theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, double theRot, float theRotCenterX, float theRotCenterY, ImageFilter theFilter) override;
	void					StretchBlt(Image* theImage, const Rect& theDestRect, const Rect& theSrcRect, const Rect& theClipRect, const Color& theColor, int theDrawMode, bool fastStretch, ImageFilter theFilter) override;
	void					BltMatrix(Image* theImage, float x, float y, const SexyMatrix3 &theMatrix, const Rect* theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, bool blend, ImageFilter theFilter) override;
	void					BltTrianglesTex(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, const Rect& theClipRect, const Color &theColor, int theDrawMode, float tx, float ty, bool blend, ImageFilter theFilter) override;
	void					BltTrianglesTexMixed(Image *theTexture, const TriVertex theVertices[][3], int theNumTriangles, const Rect& theClipRect, const Color &theColor, const uint8_t* theDrawModes, float tx, float ty, bool blend, ImageFilter theFilter) override;

	virtual void			SetImageMode(bool hasTrans, bool hasAlpha);
	virtual void			SetVolatile(bool isVolatile);

	virtual bool			Palletize();
};

}

#endif //PVZP_SEXYAPPFRAMEWORK_GRAPHICS_MEMORYIMAGE_H
