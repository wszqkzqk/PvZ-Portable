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

#include <SDL3/SDL.h>

#include "graphics/GLInterface.h"
#include "graphics/GLImage.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include "graphics/TriVertex.h"
#include "graphics/VectorCursor.h"
#include "SexyAppBase.h"
#include "misc/SexyMatrix.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>
#include <memory>

using namespace Sexy;

constexpr int MAX_CLIP_VERTS = GLRenderer::MAX_CLIP_VERTS;
#ifdef PVZP_LOW_MEMORY
constexpr size_t MAX_CACHED_UPLOAD_PIXELS = 256 * 1024;
#else
constexpr size_t MAX_CACHED_UPLOAD_PIXELS = 1024 * 1024;
#endif

static inline uint32_t RgbaToArgb(uint32_t rgba) noexcept
{
	uint32_t abgr = FromLE32(rgba);
	return (abgr & 0xFF00FF00u)
		| ((abgr >> 16) & 0x000000FFu)
		| ((abgr << 16) & 0x00FF0000u);
}

template <typename T>
static T* GetUploadBuffer(std::vector<T>& cache, std::vector<T>& overflow, size_t count)
{
	if (count <= MAX_CACHED_UPLOAD_PIXELS)
	{
		if (cache.size() < count)
			cache.resize(count);
		return cache.data();
	}
	overflow.resize(count);
	return overflow.data();
}

struct Format8888
{
	using Pixel = uint32_t;
	static constexpr GLint kGLFormat = GL_RGBA;
	static constexpr GLenum kGLType = GL_UNSIGNED_BYTE;
	static Pixel Convert(uint32_t argb) noexcept { return ArgbToRgba(argb); }
};

struct Format4444
{
	using Pixel = uint16_t;
	static constexpr GLint kGLFormat = GL_RGBA;
	static constexpr GLenum kGLType = GL_UNSIGNED_SHORT_4_4_4_4;
	static Pixel Convert(uint32_t p) noexcept
	{
		return static_cast<uint16_t>(
			((p >> 8) & 0xF000) | ((p >> 4) & 0x0F00) | (p & 0x00F0) | ((p >> 28) & 0x000F));
	}
};

struct Format565
{
	using Pixel = uint16_t;
	static constexpr GLint kGLFormat = GL_RGB;
	static constexpr GLenum kGLType = GL_UNSIGNED_SHORT_5_6_5;
	static Pixel Convert(uint32_t p) noexcept
	{
		return static_cast<uint16_t>(
			((p >> 8) & 0xF800) | ((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F));
	}
};

template <typename Format>
static void UploadTexturePiece(MemoryImage* img, int offx, int offy, int w, int h, int pitch, int dstH, bool create,
							   std::vector<typename Format::Pixel>& cache)
{
	using Pixel = typename Format::Pixel;
	std::vector<Pixel> overflow;
	Pixel* dst = GetUploadBuffer(cache, overflow, static_cast<size_t>(pitch) * dstH);
	const int srcStride = img->GetWidth();

	// Right/bottom loops naturally run zero iterations when pitch == w / dstH == h (no padding needed).
	if (img->mColorTable != nullptr)
	{
		std::array<Pixel, 256> palette;
		const uint32_t* table = img->mColorTable.get();
		for (size_t i = 0; i < palette.size(); ++i)
			palette[i] = Format::Convert(table[i]);

		const uint8_t* srcRow = img->mColorIndices.get() + static_cast<size_t>(offy) * srcStride + offx;
		for (int y = 0; y < h; ++y, srcRow += srcStride)
		{
			Pixel* dstRow = dst + static_cast<size_t>(y) * pitch;
			for (int x = 0; x < w; ++x) dstRow[x] = palette[srcRow[x]];
			for (int x = w; x < pitch; ++x) dstRow[x] = dstRow[w - 1];
		}
	}
	else
	{
		const uint32_t* srcRow = img->GetBits() + static_cast<size_t>(offy) * srcStride + offx;
		for (int y = 0; y < h; ++y, srcRow += srcStride)
		{
			Pixel* dstRow = dst + static_cast<size_t>(y) * pitch;
			for (int x = 0; x < w; ++x) dstRow[x] = Format::Convert(srcRow[x]);
			for (int x = w; x < pitch; ++x) dstRow[x] = dstRow[w - 1];
		}
	}

	for (int y = h; y < dstH; ++y)
		memcpy(dst + static_cast<size_t>(y) * pitch, dst + static_cast<size_t>(h - 1) * pitch,
			sizeof(Pixel) * static_cast<size_t>(pitch));

	if (create)
		glTexImage2D(GL_TEXTURE_2D, 0, Format::kGLFormat, pitch, dstH, 0, Format::kGLFormat, Format::kGLType, dst);
	else
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pitch, dstH, Format::kGLFormat, Format::kGLType, dst);
}

static void CopyImageToTexture(GLInterface* theInterface, MemoryImage *img, int offx, int offy,
	int texW, int texH, PixelFormat fmt, bool create)
{
	GLint wrap = (img->mRenderFlags & RenderImageFlag_Repeat) ? GL_REPEAT : GL_CLAMP_TO_EDGE;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);

	const int w = std::min(texW, img->GetWidth()  - offx);
	const int h = std::min(texH, img->GetHeight() - offy);
	if (w <= 0 || h <= 0)
		return;

	switch (fmt)
	{
	case PixelFormat_A8R8G8B8:
	case PixelFormat_Palette8:
		UploadTexturePiece<Format8888>(img, offx, offy, w, h, texW, texH, create, theInterface->mUploadCache32);
		break;
	case PixelFormat_A4R4G4B4:
		UploadTexturePiece<Format4444>(img, offx, offy, w, h, texW, texH, create, theInterface->mUploadCache16);
		break;
	case PixelFormat_R5G6B5:
		UploadTexturePiece<Format565>(img, offx, offy, w, h, texW, texH, create, theInterface->mUploadCache16);
		break;
	case PixelFormat_Unknown:
		break;
	}
}

static int NextPowerOf2Clamped(int n, int theLimit)
{
	return static_cast<int>(std::min(std::bit_ceil(static_cast<unsigned>(n)),
		std::bit_floor(static_cast<unsigned>(theLimit))));
}

TextureData::TextureData(GLInterface* theInterface)
	: mGLInterface(theInterface), mWidth(0), mHeight(0), mTexVecWidth(0), mTexVecHeight(0),
	  mTexPieceWidth(64), mTexPieceHeight(64), mBitsChangedCount(0), mTexMemSize(0),
	  mPixelFormat(PixelFormat_Unknown), mImageFlags(0)
{
}

TextureData::~TextureData()
{
	ReleaseTextures();
}

void TextureData::ReleaseTextures()
{
	mGLInterface->mRenderer->Flush();
	mGLInterface->mRenderer->InvalidateTextures();
	for (auto &piece : mTextures)
		glDeleteTextures(1, &piece.mTexture);
	mTextures.clear();
	mTexMemSize = 0;
}

void TextureData::CreateTextureDimensions(MemoryImage *theImage)
{
	const int aWidth  = theImage->GetWidth();
	const int aHeight = theImage->GetHeight();
	const int aMaxTex = mGLInterface->mMaxTextureSize;

	if (aWidth <= 0 || aHeight <= 0 || aMaxTex <= 0)
	{
		mTexVecWidth = mTexVecHeight = 0;
		mTexPieceWidth = mTexPieceHeight = 1;
		mMaxTotalU = mMaxTotalV = 1.0f;
		mTextures.clear();
		return;
	}

	const bool aRepeat = (mImageFlags & RenderImageFlag_Repeat) != 0;
	// Single page whenever the image fits in GL_MAX_TEXTURE_SIZE; NPOT storage is valid with CLAMP_TO_EDGE.
	const int aMaxPiece = (mImageFlags & RenderImageFlag_Use64By64Subdivisions) ? std::min(64, aMaxTex) : aMaxTex;
	const int aPieceW = aRepeat ? NextPowerOf2Clamped(std::min(aWidth, aMaxPiece), aMaxTex)
								: std::min(aWidth, aMaxPiece);
	const int aPieceH = aRepeat ? NextPowerOf2Clamped(std::min(aHeight, aMaxPiece), aMaxTex)
								: std::min(aHeight, aMaxPiece);

	mTexPieceWidth  = aPieceW;
	mTexPieceHeight = aPieceH;
	mTexVecWidth  = (aWidth  + aPieceW - 1) / aPieceW;
	mTexVecHeight = (aHeight + aPieceH - 1) / aPieceH;
	mTextures.resize(static_cast<size_t>(mTexVecWidth) * mTexVecHeight);

	// WebGL 1 and GLES 2 without OES_texture_npot require POT storage for GL_REPEAT.
	int idx = 0;
	for (int y = 0; y < aHeight; y += aPieceH)
	{
		const int coverH = std::min(aPieceH, aHeight - y);
		const int storeH = aRepeat ? NextPowerOf2Clamped(coverH, aMaxTex) : coverH;
		for (int x = 0; x < aWidth; x += aPieceW, ++idx)
		{
			const int coverW = std::min(aPieceW, aWidth - x);
			mTextures[idx].mTexture = 0;
			mTextures[idx].mWidth   = aRepeat ? NextPowerOf2Clamped(coverW, aMaxTex) : coverW;
			mTextures[idx].mHeight  = storeH;
			mTextures[idx].mFilter  = 0;
		}
	}

	mMaxTotalU = aWidth  / static_cast<float>(aPieceW);
	mMaxTotalV = aHeight / static_cast<float>(aPieceH);
}

void TextureData::CreateTextures(MemoryImage *theImage)
{
	GLRenderer* aRenderer = mGLInterface->mRenderer.get();
	aRenderer->Flush();
	theImage->DeleteSWBuffers();

	const int aSupported = mGLInterface->mSupportedPixelFormats;
	PixelFormat aFormat = PixelFormat_A8R8G8B8;
	theImage->CommitBits();

	if (!theImage->mHasAlpha && !theImage->mHasTrans
		&& (aSupported & PixelFormat_R5G6B5)
		&& !(theImage->mRenderFlags & RenderImageFlag_UseA8R8G8B8))
		aFormat = PixelFormat_R5G6B5;

	if ((theImage->mRenderFlags & RenderImageFlag_UseA4R4G4B4)
		&& aFormat == PixelFormat_A8R8G8B8
		&& (aSupported & PixelFormat_A4R4G4B4))
		aFormat = PixelFormat_A4R4G4B4;

	if (aFormat == PixelFormat_A8R8G8B8 && !(aSupported & PixelFormat_A8R8G8B8))
		aFormat = PixelFormat_A4R4G4B4;

	bool createTextures = false;
	if (mWidth != theImage->mWidth || mHeight != theImage->mHeight
		|| aFormat != mPixelFormat
		|| (theImage->mRenderFlags & RenderImageFlag_TextureMask) != mImageFlags)
	{
		ReleaseTextures();
		mPixelFormat = aFormat;
		mImageFlags  = theImage->mRenderFlags & RenderImageFlag_TextureMask;
		CreateTextureDimensions(theImage);
		createTextures = true;
	}

	int aHeight = theImage->GetHeight();
	int aWidth  = theImage->GetWidth();
	int fmtSize = (aFormat == PixelFormat_R5G6B5 || aFormat == PixelFormat_A4R4G4B4) ? 2 : 4;

	int idx = 0;
	for (int y = 0; y < aHeight; y += mTexPieceHeight)
	{
		for (int x = 0; x < aWidth; x += mTexPieceWidth, idx++)
		{
			TextureDataPiece &piece = mTextures[idx];
			if (createTextures)
			{
				glGenTextures(1, &piece.mTexture);
				mTexMemSize += piece.mWidth * piece.mHeight * fmtSize;
			}
			glBindTexture(GL_TEXTURE_2D, piece.mTexture);
			CopyImageToTexture(mGLInterface, theImage, x, y, piece.mWidth, piece.mHeight, aFormat, createTextures);
		}
	}

	mWidth  = theImage->mWidth;
	mHeight = theImage->mHeight;
	mBitsChangedCount = theImage->mBitsChangedCount;
	mPixelFormat = aFormat;
	aRenderer->InvalidateTextures();
}

void TextureData::CheckCreateTextures(MemoryImage *theImage)
{
	if (mPixelFormat == PixelFormat_Unknown
		|| theImage->mWidth != mWidth || theImage->mHeight != mHeight
		|| theImage->mBitsChangedCount != mBitsChangedCount
		|| (theImage->mRenderFlags & RenderImageFlag_TextureMask) != mImageFlags)
	{
		CreateTextures(theImage);
		if (theImage->mPurgeBits)
			theImage->PurgeBits();
	}
	else if (theImage->mPurgeBits && theImage->mBits != nullptr)
		theImage->PurgeBits();
}

TextureDataPiece& TextureData::GetTexture(int x, int y, int &width, int &height,
										  float &u1, float &v1, float &u2, float &v2,
										  float *uvBounds)
{
	int tx = x / mTexPieceWidth, ty = y / mTexPieceHeight;
	TextureDataPiece &p = mTextures[ty * mTexVecWidth + tx];

	int left = x % mTexPieceWidth, top = y % mTexPieceHeight;
	int right  = std::min(left + width,  p.mWidth);
	int bottom = std::min(top  + height, p.mHeight);
	width  = right - left;
	height = bottom - top;

	u1 = (float)left  / p.mWidth;  v1 = (float)top    / p.mHeight;
	u2 = (float)right / p.mWidth;  v2 = (float)bottom / p.mHeight;

	// Half-texel inset for shader UV clamping; midpoint fallback guarantees min <= max.
	float halfU = 0.5f / p.mWidth, halfV = 0.5f / p.mHeight;
	float midU = (u1 + u2) * 0.5f, midV = (v1 + v2) * 0.5f;
	uvBounds[0] = std::min(u1 + halfU, midU);  uvBounds[1] = std::min(v1 + halfV, midV);
	uvBounds[2] = std::max(u2 - halfU, midU);  uvBounds[3] = std::max(v2 - halfV, midV);
	return p;
}

static inline bool ClampSrcRectToImage(const Rect& theSrcRect, int theImgWidth, int theImgHeight,
									   int& srcLeft, int& srcTop, int& srcRight, int& srcBottom,
									   float& theOffsetX, float& theOffsetY)
{
	srcLeft   = std::max(theSrcRect.mX, 0);
	srcTop    = std::max(theSrcRect.mY, 0);
	srcRight  = std::min(theSrcRect.mX + theSrcRect.mWidth, theImgWidth);
	srcBottom = std::min(theSrcRect.mY + theSrcRect.mHeight, theImgHeight);
	if (srcLeft >= srcRight || srcTop >= srcBottom)
		return false;
	theOffsetX = static_cast<float>(srcLeft - theSrcRect.mX);
	theOffsetY = static_cast<float>(srcTop - theSrcRect.mY);
	return true;
}

void TextureData::Blt(float theX, float theY, const Rect& theSrcRect, const Color& theColor)
{
	int srcLeft, srcTop, srcRight, srcBottom;
	float anOffsetX, anOffsetY;
	if (!ClampSrcRectToImage(theSrcRect, mWidth, mHeight, srcLeft, srcTop, srcRight, srcBottom, anOffsetX, anOffsetY))
		return;

	uint32_t aColor = theColor.ToGLColor();
	GLRenderer* aRenderer = mGLInterface->mRenderer.get();

	int srcX, srcY;
	float dstX, dstY;
	int w, h;
	float u1, v1, u2, v2;
	float uvb[4];
	uint16_t packedUvBounds[4];

	srcY = srcTop; dstY = theY + anOffsetY;
	while (srcY < srcBottom)
	{
		srcX = srcLeft; dstX = theX + anOffsetX;
		while (srcX < srcRight)
		{
			w = srcRight - srcX; h = srcBottom - srcY;
			TextureDataPiece& piece = GetTexture(srcX, srcY, w, h, u1, v1, u2, v2, uvb);
			PackUvBounds(uvb, packedUvBounds);
			const float x = dstX, y = dstY;

			const GLVertex v[4] = {
				MakeVertex(x,     y,     aColor, u1, v1, packedUvBounds),
				MakeVertex(x,     y + h, aColor, u1, v2, packedUvBounds),
				MakeVertex(x + w, y,     aColor, u2, v1, packedUvBounds),
				MakeVertex(x + w, y + h, aColor, u2, v2, packedUvBounds),
			};
			aRenderer->EmitQuad(v, &piece);

			srcX += w; dstX += w;
		}
		srcY += h; dstY += h;
	}
}

// coord: 0 = x, 1 = y, 2 = u, 3 = v. outside() returns true for coordinates clipped away.
static inline float GetCoord(const GLVertex& v, int coord)
{
	switch (coord)
	{
	case 0: return v.sx; case 1: return v.sy; case 2: return v.tu; default: return v.tv;
	}
}

static inline GLVertex Interpolate(const GLVertex &a, const GLVertex &b, float t)
{
	GLVertex r = a;
	r.sx = a.sx + t * (b.sx - a.sx);
	r.sy = a.sy + t * (b.sy - a.sy);
	r.tu = a.tu + t * (b.tu - a.tu);
	r.tv = a.tv + t * (b.tv - a.tv);
	if (a.color != b.color)
	{
		auto lerp = [&](int shift) {
			return (int)(((a.color >> shift) & 0xff) + t * (((b.color >> shift) & 0xff) - ((a.color >> shift) & 0xff)));
		};
		r.color = (lerp(0)) | (lerp(8) << 8) | (lerp(16) << 16) | (lerp(24) << 24);
	}
	return r;
}

template <typename OutsidePred>
static int ClipHalfPlane(const GLVertex* in, int inCount, GLVertex* out, int coord, float limit, OutsidePred outside)
{
	if (inCount < 2) return 0;

	int outCount = 0;
	auto emit = [&](const GLVertex& v) { if (outCount < MAX_CLIP_VERTS) out[outCount++] = v; };
	const GLVertex* prev = &in[inCount - 1];
	bool prevOut = outside(GetCoord(*prev, coord));
	for (int i = 0; i < inCount; ++i)
	{
		const GLVertex& cur = in[i];
		const bool curOut = outside(GetCoord(cur, coord));
		if (prevOut != curOut)
		{
			const float a = GetCoord(*prev, coord), b = GetCoord(cur, coord);
			emit(Interpolate(*prev, cur, (limit - a) / (b - a)));
		}
		if (!curOut)
			emit(cur);
		prev = &cur;
		prevOut = curOut;
	}
	return outCount;
}

// Convex Sutherland-Hodgman clip to [left, right) x [top, bottom); half-open bounds match legacy behavior.
static int ClipPolygonToRect(const GLVertex* poly, int polyCount, int xCoord, int yCoord,
							 float left, float top, float right, float bottom, GLVertex* out)
{
	std::array<GLVertex, MAX_CLIP_VERTS> bufA, bufB;
	int count = ClipHalfPlane(poly, polyCount, bufA.data(), xCoord, left, [&](float c) { return c < left; });
	GLVertex* in = bufA.data();
	GLVertex* dst = bufB.data();

	auto pass = [&](int coord, float limit, auto outside)
	{
		count = ClipHalfPlane(in, count, dst, coord, limit, outside);
		std::swap(in, dst);
	};
	pass(yCoord, top,    [&](float c) { return c < top; });
	pass(xCoord, right,  [&](float c) { return c >= right; });
	pass(yCoord, bottom, [&](float c) { return c >= bottom; });

	if (count > 0)
		memcpy(out, in, static_cast<size_t>(count) * sizeof(GLVertex));
	return count;
}

void TextureData::BltTransformed(const SexyMatrix3 &theTrans, const Rect& theSrcRect,
	const Color& theColor, const Rect *theClipRect, float theX, float theY, bool center)
{
	int srcLeft, srcTop, srcRight, srcBottom;
	float anOffsetX, anOffsetY;
	if (!ClampSrcRectToImage(theSrcRect, mWidth, mHeight, srcLeft, srcTop, srcRight, srcBottom, anOffsetX, anOffsetY))
		return;

	const float startx = (center ? -theSrcRect.mWidth  / 2.0f : 0.0f) + anOffsetX;
	const float starty = (center ? -theSrcRect.mHeight / 2.0f : 0.0f) + anOffsetY;

	uint32_t aColor = theColor.ToGLColor();
	GLRenderer* aRenderer = mGLInterface->mRenderer.get();

	int srcX, srcY;
	float dstX, dstY;
	int w, h;
	float u1, v1, u2, v2;
	float uvb[4];
	uint16_t packedUvBounds[4];

	srcY = srcTop; dstY = starty;
	while (srcY < srcBottom)
	{
		srcX = srcLeft; dstX = startx;
		while (srcX < srcRight)
		{
			w = srcRight - srcX; h = srcBottom - srcY;
			TextureDataPiece& piece = GetTexture(srcX, srcY, w, h, u1, v1, u2, v2, uvb);
			PackUvBounds(uvb, packedUvBounds);

			float x = dstX, y = dstY;
			SexyVector2 p[4] = { {x, y}, {x, y+h}, {x+w, y}, {x+w, y+h} };
			SexyVector2 tp[4];
			for (int i = 0; i < 4; i++)
			{
				tp[i] = theTrans * p[i];
				tp[i].x += theX;
				tp[i].y += theY;
			}

			bool clipped = false;
			if (theClipRect)
			{
				int cl = theClipRect->mX, ct = theClipRect->mY;
				int cr = cl + theClipRect->mWidth, cb = ct + theClipRect->mHeight;
				for (int i = 0; i < 4; i++)
					if (tp[i].x < cl || tp[i].x >= cr || tp[i].y < ct || tp[i].y >= cb)
						{ clipped = true; break; }
			}

			const GLVertex vtx[4] = {
				MakeVertex(tp[0].x, tp[0].y, aColor, u1, v1, packedUvBounds),
				MakeVertex(tp[1].x, tp[1].y, aColor, u1, v2, packedUvBounds),
				MakeVertex(tp[2].x, tp[2].y, aColor, u2, v1, packedUvBounds),
				MakeVertex(tp[3].x, tp[3].y, aColor, u2, v2, packedUvBounds),
			};

			if (!clipped)
			{
				aRenderer->EmitQuad(vtx, &piece);
			}
			else
			{
				const GLVertex poly[4] = { vtx[0], vtx[1], vtx[3], vtx[2] };
				GLVertex aClipped[MAX_CLIP_VERTS];
				const int clipCount = ClipPolygonToRect(poly, 4, 0, 1,
					static_cast<float>(theClipRect->mX), static_cast<float>(theClipRect->mY),
					static_cast<float>(theClipRect->mX + theClipRect->mWidth),
					static_cast<float>(theClipRect->mY + theClipRect->mHeight), aClipped);
				aRenderer->EmitFan(aClipped, clipCount, piece, 1, GLVertexBlend_Straight);
			}

			srcX += w; dstX += w;
		}
		srcY += h; dstY += h;
	}
}

void TextureData::BltTriangles(const TriVertex theVertices[][3], int theNumTriangles,
							   unsigned int theColor, float tx, float ty, bool clampUv, const uint8_t* theDrawModes)
{
	GLRenderer* aRenderer = mGLInterface->mRenderer.get();
	const uint8_t aClampUv = clampUv ? 1 : 0;
	if (mMaxTotalU <= 1.0 && mMaxTotalV <= 1.0)
	{
		// Single-texture fast path
		TextureDataPiece& piece = mTextures[0];
		float halfU = 0.5f / piece.mWidth;
		float halfV = 0.5f / piece.mHeight;
		float midU = mMaxTotalU * 0.5f;
		float midV = mMaxTotalV * 0.5f;
		float uvb[4] = {
			std::min(halfU, midU),
			std::min(halfV, midV),
			std::max(mMaxTotalU - halfU, midU),
			std::max(mMaxTotalV - halfV, midV)
		};

		uint16_t packedUvBounds[4];
		PackUvBounds(uvb, packedUvBounds);
		aRenderer->EmitTriangles(theVertices, theNumTriangles, theColor, tx, ty, mMaxTotalU, mMaxTotalV,
			piece, aClampUv, theDrawModes, packedUvBounds);
		return;
	}

	// Multi-page path (only reachable when an image exceeds one texture page)
	for (int tri = 0; tri < theNumTriangles; tri++)
	{
		const TriVertex* tv = theVertices[tri];
		const GLVertex vtx[3] = {
			MakeVertex(tv[0].x + tx, tv[0].y + ty, GetColorFromTriVertex(tv[0], theColor), tv[0].u * mMaxTotalU, tv[0].v * mMaxTotalV, kFullUvBounds),
			MakeVertex(tv[1].x + tx, tv[1].y + ty, GetColorFromTriVertex(tv[1], theColor), tv[1].u * mMaxTotalU, tv[1].v * mMaxTotalV, kFullUvBounds),
			MakeVertex(tv[2].x + tx, tv[2].y + ty, GetColorFromTriVertex(tv[2], theColor), tv[2].u * mMaxTotalU, tv[2].v * mMaxTotalV, kFullUvBounds),
		};

		float minU = mMaxTotalU, minV = mMaxTotalV, maxU = 0, maxV = 0;
		for (int i = 0; i < 3; i++)
		{
			minU = std::min(minU, vtx[i].tu); maxU = std::max(maxU, vtx[i].tu);
			minV = std::min(minV, vtx[i].tv); maxV = std::max(maxV, vtx[i].tv);
		}

		const int aLeft   = std::max(0, static_cast<int>(floorf(minU)));
		const int aTop    = std::max(0, static_cast<int>(floorf(minV)));
		const int aRight  = std::min(mTexVecWidth,  static_cast<int>(ceilf(maxU)));
		const int aBottom = std::min(mTexVecHeight, static_cast<int>(ceilf(maxV)));

		TextureDataPiece &std0 = mTextures[0];
		const uint8_t aBlend = theDrawModes == nullptr ? GLVertexBlend_Straight
			: (theDrawModes[tri] == Graphics::DRAWMODE_ADDITIVE ? GLVertexBlend_PremulAdditive : GLVertexBlend_PremulNormal);
		for (int i = aTop; i < aBottom; i++)
		{
			for (int j = aLeft; j < aRight; j++)
			{
				TextureDataPiece &piece = mTextures[i * mTexVecWidth + j];
				const float halfU = 0.5f / piece.mWidth;
				const float halfV = 0.5f / piece.mHeight;
				const float uvb[4] = {
					std::min(halfU, 0.5f),
					std::min(halfV, 0.5f),
					std::max(1.0f - halfU, 0.5f),
					std::max(1.0f - halfV, 0.5f)
				};
				uint16_t packedUvBounds[4];
				PackUvBounds(uvb, packedUvBounds);

				GLVertex pieceVerts[3] = { vtx[0], vtx[1], vtx[2] };
				for (int k = 0; k < 3; k++)
				{
					pieceVerts[k].tu -= j;
					pieceVerts[k].tv -= i;
					if (i == mTexVecHeight - 1)
						pieceVerts[k].tv *= static_cast<float>(std0.mHeight) / piece.mHeight;
					if (j == mTexVecWidth - 1)
						pieceVerts[k].tu *= static_cast<float>(std0.mWidth) / piece.mWidth;
					memcpy(pieceVerts[k].uvBounds, packedUvBounds, sizeof(packedUvBounds));
				}

				GLVertex clipped[MAX_CLIP_VERTS];
				const int clipCount = ClipPolygonToRect(pieceVerts, 3, 2, 3, 0.0f, 0.0f, 1.0f, 1.0f, clipped);
				aRenderer->EmitFan(clipped, clipCount, piece, aClampUv, aBlend);
			}
		}
	}
}

GLInterface::GLInterface(SexyAppBase* theApp)
	: mRenderer(std::make_unique<GLRenderer>())
{
	mApp = theApp;
	mWidth  = mApp->mWidth;
	mHeight = mApp->mHeight;
	mFixedWidth = mWidth;
	mFixedHeight = mHeight;
	mDisplayWidth  = mWidth;
	mDisplayHeight = mHeight;
	mPresentationRect = Rect(0, 0, mWidth, mHeight);
}

GLInterface::~GLInterface()
{
	mScreenImage.reset();
	Flush();
	for (auto *img : mImageSet)
	{
		delete img->mRenderData;
		img->mRenderData = nullptr;
	}
}

void GLInterface::SetDrawMode(int theDrawMode)
{
	if (theDrawMode == Graphics::DRAWMODE_NORMAL)
		mRenderer->SetBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	else
		mRenderer->SetBlendFunc(GL_SRC_ALPHA, GL_ONE);
}

void GLInterface::Remove3DData(MemoryImage* theImage)
{
	if (theImage->mRenderData)
	{
		delete theImage->mRenderData;
		theImage->mRenderData = nullptr;
		std::scoped_lock lk(mCritSect);
		mImageSet.erase(theImage);
	}
}

GLImage* GLInterface::GetScreenImage() { return mScreenImage.get(); }

void GLInterface::UpdateViewport()
{
	int vx = 0, vy = 0, vw, vh;

#ifdef __SWITCH__
	int width = 1280, height = 720;
#else
	int width, height;
	SDL_GetWindowSizeInPixels(mApp->mWindow.get(), &width, &height);
#endif
	if (width <= 0 || height <= 0)
		return;

	int windowWidth = width, windowHeight = height;
#ifndef __SWITCH__
	SDL_GetWindowSize(mApp->mWindow.get(), &windowWidth, &windowHeight);
#endif
	if (windowWidth <= 0 || windowHeight <= 0)
		return;

	const bool aAnyAspect = mApp->mAllowAnyAspect;
	if (width == mLastPixelWidth && height == mLastPixelHeight &&
		windowWidth == mLastWindowWidth && windowHeight == mLastWindowHeight &&
		aAnyAspect == mLastAnyAspect)
		return;

	int aLogicalW = mFixedWidth;
	int aLogicalH = mFixedHeight;
	vw = width; vh = height;

	if (aAnyAspect)
	{
		if (width >= height)
		{
			aLogicalH = 600;
			aLogicalW = width * 600 / height;
		}
		else
		{
			aLogicalW = 480;
			aLogicalH = height * 480 / width;
		}
	}
	else if (width * 3 > height * 4)
	{
		// Letterbox to 4:3
		vw = height * 4 / 3;
		vx = (width - vw) / 2;
	}
	else if (width * 3 < height * 4)
	{
		vh = width * 3 / 4;
		vy = (height - vh) / 2;
	}
	if (vw <= 0 || vh <= 0)
		return;

	if (aLogicalW != mApp->mWidth || aLogicalH != mApp->mHeight)
	{
		mApp->mWidth = mWidth = mDisplayWidth = aLogicalW;
		mApp->mHeight = mHeight = mDisplayHeight = aLogicalH;
		mScreenImage->mWidth = aLogicalW;
		mScreenImage->mHeight = aLogicalH;
		mApp->mScreenBounds = Rect(0, 0, aLogicalW, aLogicalH);
	}

	mLastPixelWidth = width;
	mLastPixelHeight = height;
	mLastWindowWidth = windowWidth;
	mLastWindowHeight = windowHeight;
	mLastAnyAspect = aAnyAspect;

	mRenderer->SetLetterbox(Rect(0, 0, width, height), Rect(vx, vy, vw, vh), Rect(0, 0, aLogicalW, aLogicalH));
	mPresentationRect = Rect(
		windowWidth * vx / width,
		windowHeight * (height - vy - vh) / height,
		windowWidth * vw / width,
		windowHeight * vh / height);
}

bool GLInterface::Init()
{
	PlatformGLInit();
	mLastPixelWidth = mLastPixelHeight = mLastWindowWidth = mLastWindowHeight = 0;
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	if (!mRenderer->Init(mWidth, mHeight))
		return false;

	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mMaxTextureSize);
	mSupportedPixelFormats = PixelFormat_A8R8G8B8 | PixelFormat_A4R4G4B4 | PixelFormat_R5G6B5 | PixelFormat_Palette8;

	mRGBBits   = 32;
	mRedBits   = 8; mGreenBits = 8; mBlueBits  = 8;
	mRedShift  = 0; mGreenShift = 8; mBlueShift = 16;
	mRedMask   = 0xFFu << mRedShift;
	mGreenMask = 0xFFu << mGreenShift;
	mBlueMask  = 0xFFu << mBlueShift;

	SetVideoOnlyDraw(false);
	return true;
}

bool GLInterface::Redraw(Rect*)
{
	Flush();
	return true;
}

void GLInterface::DrawCursor(int theCursorNum, float theX, float theY)
{
	DrawVectorCursor(*mRenderer, theCursorNum, theX, theY);
}

void GLInterface::SetVideoOnlyDraw(bool)
{
	mScreenImage = std::unique_ptr<GLImage>(new GLImage(this));
	mScreenImage->mWidth  = mWidth;
	mScreenImage->mHeight = mHeight;
	mScreenImage->SetImageMode(false, false);
}

bool GLInterface::PreDraw()
{
	mRenderer->BeginDraw();
	return true;
}

void GLInterface::Flush()
{
	mRenderer->Flush();
#ifdef __SWITCH__
	eglSwapBuffers(mApp->mWindow, mApp->mSurface);
#else
	SDL_GL_SwapWindow(mApp->mWindow.get());
#endif
#ifndef __EMSCRIPTEN__
	mRenderer->ClearBackBuffer(); // swap leaves back buffer contents undefined
#endif
}

bool GLInterface::CreateImageTexture(MemoryImage *theImage)
{
	if (theImage->GetWidth() <= 0 || theImage->GetHeight() <= 0) return false;

	if (theImage->mRenderData == nullptr)
	{
		theImage->mRenderData = new TextureData(this);
		std::scoped_lock lk(mCritSect);
		mImageSet.insert(theImage);
	}

	TextureData *data = theImage->mRenderData;
	data->CheckCreateTextures(theImage);

	return data->mPixelFormat != PixelFormat_Unknown;
}

bool GLInterface::RecoverBits(MemoryImage* theImage)
{
	mRenderer->Flush();
	mRenderer->SetScissorEnabled(false); // glReadPixels is also clipped by GL_SCISSOR_TEST
	mRenderer->InvalidateTextures();
	if (!theImage->mRenderData) return false;

	TextureData* data = theImage->mRenderData;
	if (data->mBitsChangedCount != theImage->mBitsChangedCount) return false;
	if (data->mPixelFormat != PixelFormat_A8R8G8B8 && !theImage->mFilePath.empty()) return false;

	for (int row = 0; row < data->mTexVecHeight; row++)
	{
		for (int col = 0; col < data->mTexVecWidth; col++)
		{
			TextureDataPiece &piece = data->mTextures[row * data->mTexVecWidth + col];
			int offx = col * data->mTexPieceWidth;
			int offy = row * data->mTexPieceHeight;
			int w = std::min(theImage->mWidth  - offx, piece.mWidth);
			int h = std::min(theImage->mHeight - offy, piece.mHeight);

			glBindTexture(GL_TEXTURE_2D, piece.mTexture);

			// FBO readback (ES 2.0 has no glGetTexImage)
			GLuint aFboId = 0;
			glGenFramebuffers(1, &aFboId);
			UniqueGLFramebuffer aFbo(aFboId);
			glBindFramebuffer(GL_FRAMEBUFFER, aFbo.Get());
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, piece.mTexture, 0);

			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				return false;
			}

			std::vector<uint32_t> buf(w * h);
			glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());

			glBindFramebuffer(GL_FRAMEBUFFER, 0);

			uint32_t* dst = theImage->GetBits() + offy * theImage->GetWidth() + offx;
			const uint32_t* src = buf.data();
			for (int r = 0; r < h; r++)
			{
				for (int c = 0; c < w; c++)
					dst[c] = RgbaToArgb(src[c]);
				src += w;
				dst += theImage->GetWidth();
			}
		}
	}
	return true;
}

void GLInterface::Blt(Image* theImage, float theX, float theY,
	const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter, ImageFilter theFilter)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theImage;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	mRenderer->SetLinearFilter(linearFilter);
	mRenderer->SetImageFilter(theFilter);
	mem->mRenderData->Blt(theX, theY, theSrcRect, theColor);
}

void GLInterface::BltClipF(Image* theImage, float theX, float theY,
	const Rect& theSrcRect, const Rect *theClipRect, const Color& theColor, int theDrawMode, bool linearFilter, ImageFilter theFilter)
{
	SexyTransform2D t;
	t.Translate(theX, theY);
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, linearFilter, 0, 0, false, theFilter);
}

void GLInterface::BltMirror(Image* theImage, float theX, float theY,
	const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter, ImageFilter theFilter)
{
	SexyTransform2D t;
	t.Translate(-theSrcRect.mWidth, 0);
	t.Scale(-1, 1);
	t.Translate(theX, theY);
	BltTransformed(theImage, nullptr, theColor, theDrawMode, theSrcRect, t, linearFilter, 0, 0, false, theFilter);
}

void GLInterface::StretchBlt(Image* theImage, const Rect& theDestRect,
	const Rect& theSrcRect, const Rect* theClipRect, const Color &theColor,
	int theDrawMode, bool fastStretch, bool mirror, ImageFilter theFilter)
{
	float xs = (float)theDestRect.mWidth  / theSrcRect.mWidth;
	float ys = (float)theDestRect.mHeight / theSrcRect.mHeight;

	SexyTransform2D t;
	if (mirror)
	{
		t.Translate(-theSrcRect.mWidth, 0);
		t.Scale(-xs, ys);
	}
	else
		t.Scale(xs, ys);

	t.Translate(theDestRect.mX, theDestRect.mY);
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, !fastStretch, 0, 0, false, theFilter);
}

void GLInterface::BltRotated(Image* theImage, float theX, float theY,
	const Rect* theClipRect, const Color& theColor, int theDrawMode,
	double theRot, float theRotCenterX, float theRotCenterY, const Rect& theSrcRect, ImageFilter theFilter)
{
	SexyTransform2D t;
	t.Translate(-theRotCenterX, -theRotCenterY);
	t.RotateRad(theRot);
	t.Translate(theX + theRotCenterX, theY + theRotCenterY);
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, true, 0, 0, false, theFilter);
}

void GLInterface::BltTransformed(Image* theImage, const Rect* theClipRect,
	const Color& theColor, int theDrawMode, const Rect &theSrcRect,
	const SexyMatrix3 &theTransform, bool linearFilter, float theX, float theY, bool center, ImageFilter theFilter)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theImage;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	mRenderer->SetLinearFilter(linearFilter);
	mRenderer->SetImageFilter(theFilter);
	mem->mRenderData->BltTransformed(theTransform, theSrcRect, theColor, theClipRect, theX, theY, center);
}

void GLInterface::DrawLine(double x1, double y1, double x2, double y2,
	const Color& theColor, int theDrawMode)
{
	if (!PreDraw()) return;
	SetDrawMode(theDrawMode);

	const float fx1 = static_cast<float>(x1), fy1 = static_cast<float>(y1);
	const float fx2 = static_cast<float>(x2), fy2 = static_cast<float>(y2);
	const uint32_t c = theColor.ToGLColor();
	const GLVertex v[3] = {
		MakeVertex(fx1, fy1, c, 0, 0, kFullUvBounds),
		MakeVertex(fx2, fy2, c, 0, 0, kFullUvBounds),
		MakeVertex(fx2 + 0.5f, fy2 + 0.5f, c, 0, 0, kFullUvBounds),
	};

	mRenderer->EmitLineStrip(v, 3);
}

void GLInterface::FillRect(const Rect& theRect, const Color& theColor, int theDrawMode)
{
	if (!PreDraw()) return;
	SetDrawMode(theDrawMode);

	const float x = theRect.mX, y = theRect.mY;
	const float w = theRect.mWidth, h = theRect.mHeight;
	const uint32_t c = theColor.ToGLColor();

	const GLVertex v[4] = {
		MakeVertex(x,     y,     c, 0, 0, kFullUvBounds),
		MakeVertex(x,     y + h, c, 0, 0, kFullUvBounds),
		MakeVertex(x + w, y,     c, 0, 0, kFullUvBounds),
		MakeVertex(x + w, y + h, c, 0, 0, kFullUvBounds),
	};

	mRenderer->EmitQuad(v, nullptr);
}

void GLInterface::DrawTrianglesTex(const TriVertex theVertices[][3], int theNumTriangles,
	const Color &theColor, int theDrawMode, Image *theTexture, float tx, float ty, bool blend, ImageFilter theFilter)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theTexture;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	mRenderer->SetLinearFilter(blend);
	mRenderer->SetImageFilter(theFilter);

	uint32_t c = theColor.ToGLColor();
	bool clampUv = (mem->mRenderFlags & RenderImageFlag_Repeat) == 0;
	mem->mRenderData->BltTriangles(theVertices, theNumTriangles, c, tx, ty, clampUv);
}

void GLInterface::DrawTrianglesTexMixed(const TriVertex theVertices[][3], int theNumTriangles,
	const Color &theColor, Image *theTexture, const uint8_t* theDrawModes, float tx, float ty, bool blend, ImageFilter theFilter)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theTexture;
	if (!CreateImageTexture(mem)) return;

	mRenderer->SetBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	mRenderer->SetLinearFilter(blend);
	mRenderer->SetImageFilter(theFilter);

	uint32_t c = theColor.ToGLColor();
	bool clampUv = (mem->mRenderFlags & RenderImageFlag_Repeat) == 0;
	mem->mRenderData->BltTriangles(theVertices, theNumTriangles, c, tx, ty, clampUv, theDrawModes);
}
