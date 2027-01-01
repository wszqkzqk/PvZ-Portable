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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLINTERFACE_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLINTERFACE_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <vector>
#include "Common.h"
#include "graphics/GLRenderer.h"
#include "graphics/NativeDisplay.h"
#include "misc/Rect.h"

namespace Sexy
{

class Color;
class Image;
class SexyAppBase;
class GLImage;
class GLInterface;
class MemoryImage;
class SexyMatrix3;
class TriVertex;

enum PixelFormat
{
	PixelFormat_Unknown				=			0x0000,
	PixelFormat_A8R8G8B8			=			0x0001,
	PixelFormat_A4R4G4B4			=			0x0002,
	PixelFormat_R5G6B5				=			0x0004,
	PixelFormat_Palette8			=			0x0008
};

struct TextureData
{
public:
	typedef std::vector<TextureDataPiece> TextureVector;

	GLInterface* mGLInterface;
	TextureVector mTextures;

	int mWidth,mHeight;
	int mTexVecWidth, mTexVecHeight;
	int mTexPieceWidth, mTexPieceHeight;
	int mBitsChangedCount;
	int mTexMemSize;
	float mMaxTotalU, mMaxTotalV;
	PixelFormat mPixelFormat;
	uint32_t mImageFlags;

	explicit TextureData(GLInterface* theInterface);
	~TextureData();

	void ReleaseTextures();

	void CreateTextureDimensions(MemoryImage *theImage);
	void CreateTextures(MemoryImage *theImage);
	void CheckCreateTextures(MemoryImage *theImage);
	TextureDataPiece& GetTexture(int x, int y, int &width, int &height, float &u1, float &v1, float &u2, float &v2, float *uvBounds);

	void Blt(float theX, float theY, const Rect& theSrcRect, const Color& theColor);
	void BltTransformed(const SexyMatrix3 &theTrans, const Rect& theSrcRect, const Color& theColor, const Rect *theClipRect = nullptr, float theX = 0, float theY = 0, bool center = false);
	void BltTriangles(const TriVertex theVertices[][3], int theNumTriangles, unsigned int theColor, float tx = 0, float ty = 0, bool clampUv = true, const uint8_t* theDrawModes = nullptr);
};

class GLInterface : public NativeDisplay
{
public:
	SexyAppBase*			mApp;

	std::mutex				mCritSect;
	int						mWidth;
	int						mHeight;
	int						mDisplayWidth;
	int						mDisplayHeight;

	Rect					mPresentationRect;

	std::unique_ptr<GLImage>	mScreenImage;

	int						mNextCursorX;
	int						mNextCursorY;
	int						mCursorX;
	int						mCursorY;

	typedef std::set<MemoryImage*> ImageSet;
	ImageSet mImageSet;

	std::unique_ptr<GLRenderer> mRenderer;
	int						mMaxTextureSize = 0;
	int						mSupportedPixelFormats = 0;
	std::vector<uint32_t>	mUploadCache32;
	std::vector<uint16_t>	mUploadCache16;

	void					SetDrawMode(int theDrawMode);

public:
	void					Remove3DData(MemoryImage* theImage);

public:
	GLInterface(SexyAppBase* theApp);
	~GLInterface() override;

	GLImage*				GetScreenImage();
	void					UpdateViewport();
	void					SetView(float theScaleX, float theScaleY, float theX, float theY); // scales, then moves everything drawn from now on; (1, 1, 0, 0) is normal
	bool					Init();
	bool					Redraw(Rect* theClipRect = nullptr);
	void					SetVideoOnlyDraw(bool videoOnly);

	void					SetCursorPos(int theCursorX, int theCursorY);

public:
	bool					PreDraw();
	void					Flush();
#ifdef PVZP_DEBUG
	std::string				mTestShotPath; // when set, the next Flush saves the back buffer here as BMP
#endif

	bool					CreateImageTexture(MemoryImage* theImage);
	bool					RecoverBits(MemoryImage* theImage);
	void					Blt(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None);
	void					BltClipF(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Rect *theClipRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None);
	void					BltMirror(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = true, ImageFilter theFilter = ImageFilter::None);
	void					StretchBlt(Image* theImage,  const Rect& theDestRect, const Rect& theSrcRect, const Rect* theClipRect, const Color &theColor, int theDrawMode, bool fastStretch, bool mirror = false, ImageFilter theFilter = ImageFilter::None);
	void					BltRotated(Image* theImage, float theX, float theY, const Rect* theClipRect, const Color& theColor, int theDrawMode, double theRot, float theRotCenterX, float theRotCenterY, const Rect& theSrcRect, ImageFilter theFilter = ImageFilter::None);
	void					BltTransformed(Image* theImage, const Rect* theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, const SexyMatrix3 &theTransform, bool linearFilter, float theX = 0, float theY = 0, bool center = false, ImageFilter theFilter = ImageFilter::None);
	void					DrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor, int theDrawMode);
	void					FillRect(const Rect& theRect, const Color& theColor, int theDrawMode);
	void					DrawTrianglesTex(const TriVertex theVertices[][3], int theNumTriangles, const Color &theColor, int theDrawMode, Image *theTexture, float tx = 0, float ty = 0, bool blend = true, ImageFilter theFilter = ImageFilter::None);
	void					DrawTrianglesTexMixed(const TriVertex theVertices[][3], int theNumTriangles, const Color &theColor, Image *theTexture, const uint8_t* theDrawModes, float tx = 0, float ty = 0, bool blend = true, ImageFilter theFilter = ImageFilter::None);
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLINTERFACE_H
