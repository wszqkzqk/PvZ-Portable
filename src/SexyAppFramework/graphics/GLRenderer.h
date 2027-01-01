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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLRENDERER_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLRENDERER_H

#include "Common.h"
#include "graphics/GLPlatform.h"
#include "graphics/Image.h"
#include "graphics/TriVertex.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace Sexy
{

struct TextureDataPiece
{
	GLuint mTexture;
	int mWidth, mHeight;
	GLint mFilter;	// last GL_TEXTURE_*_FILTER applied to mTexture; 0 = unset
};

struct GLVertex
{
	float sx;
	float sy;
	uint32_t color;
	float tu;
	float tv;
	uint16_t uvBounds[4];
	uint8_t texSlot;	// 0..GLRenderer::MAX_TEXTURE_SLOTS-1
	uint8_t texMode;	// 0 = untextured; textured = 1 + 2 * ImageFilter
	uint8_t clampUv;	// 0 or 1
	uint8_t blendMode;	// GLVertexBlend_*
};

static_assert(sizeof(GLVertex) == 32, "GLVertex must stay tightly packed with no padding bytes");

enum GLVertexBlend : uint8_t
{
	GLVertexBlend_Straight = 0,			// blended as-is by glBlendFunc
	GLVertexBlend_PremulAdditive = 1,	// premultiplied rgb, alpha cleared to keep destination
	GLVertexBlend_PremulNormal = 2,		// premultiplied rgb and alpha
};

constexpr uint16_t kFullUvBounds[4] = { 0, 0, 65535, 65535 };

// Directed rounding keeps the decoded bounds inside the half-texel inset, so clamping never bleeds neighbors.
inline void PackUvBounds(const float src[4], uint16_t dst[4])
{
	auto lower = [](float v) { return static_cast<uint16_t>(std::clamp(std::ceil(v * 65535.0f), 0.0f, 65535.0f)); };
	auto upper = [](float v) { return static_cast<uint16_t>(std::clamp(std::floor(v * 65535.0f), 0.0f, 65535.0f)); };
	dst[0] = lower(src[0]);
	dst[1] = lower(src[1]);
	dst[2] = upper(src[2]);
	dst[3] = upper(src[3]);
	if (dst[0] > dst[2])
		dst[0] = dst[2] = static_cast<uint16_t>(std::clamp((src[0] + src[2]) * 0.5f * 65535.0f, 0.0f, 65535.0f));
	if (dst[1] > dst[3])
		dst[1] = dst[3] = static_cast<uint16_t>(std::clamp((src[1] + src[3]) * 0.5f * 65535.0f, 0.0f, 65535.0f));
}

inline uint32_t ArgbToRgba(uint32_t argb) noexcept
{
	uint32_t abgr = (argb & 0xFF00FF00u)
					| ((argb >> 16) & 0x000000FFu)
					| ((argb << 16) & 0x00FF0000u);
	return ToLE32(abgr);
}

inline uint32_t GetColorFromTriVertex(const TriVertex& v, uint32_t fallback) noexcept
{
	return v.color ? ArgbToRgba(v.color) : fallback;
}

inline GLVertex MakeVertex(float x, float y, uint32_t color, float u, float v, const uint16_t uvBounds[4])
{
	GLVertex out{};
	out.sx = x;
	out.sy = y;
	out.color = color;
	out.tu = u;
	out.tv = v;
	memcpy(out.uvBounds, uvBounds, sizeof(out.uvBounds));
	return out;
}

namespace detail
{
	// glad entry points are global function pointers, so wrap them in functions usable as template arguments.
	inline void DeleteGLProgram(GLuint id) { glDeleteProgram(id); }
	inline void DeleteGLBuffer(GLuint id) { glDeleteBuffers(1, &id); }
	inline void DeleteGLFramebuffer(GLuint id) { glDeleteFramebuffers(1, &id); }
}

template <auto DeleteFn>
class UniqueGLObject
{
	GLuint mId = 0;

public:
	UniqueGLObject() = default;
	explicit UniqueGLObject(GLuint id) noexcept : mId(id) {}
	~UniqueGLObject() { Reset(); }

	UniqueGLObject(const UniqueGLObject&) = delete;
	UniqueGLObject& operator=(const UniqueGLObject&) = delete;
	UniqueGLObject(UniqueGLObject&& other) noexcept : mId(std::exchange(other.mId, 0)) {}
	UniqueGLObject& operator=(UniqueGLObject&& other) noexcept
	{
		if (this != &other)
			Reset(std::exchange(other.mId, 0));
		return *this;
	}

	[[nodiscard]] GLuint Get() const noexcept { return mId; }
	explicit operator bool() const noexcept { return mId != 0; }

	void Reset(GLuint id = 0) noexcept
	{
		if (mId != 0)
			DeleteFn(mId);
		mId = id;
	}
};

using UniqueGLProgram = UniqueGLObject<detail::DeleteGLProgram>;
using UniqueGLBuffer = UniqueGLObject<detail::DeleteGLBuffer>;
using UniqueGLFramebuffer = UniqueGLObject<detail::DeleteGLFramebuffer>;

// Releases its GL objects on destruction, so it must not outlive its GL context.
class GLRenderer
{
public:
	// Sized to hold a heavy frame in one batch; uint16_t indices allow up to 65536 vertices.
	static constexpr int MAX_VERTICES = 32768;
	static constexpr int MAX_INDICES = MAX_VERTICES * 3; // fan/triangle emission never exceeds 3 indices per vertex
	static constexpr int MAX_CLIP_VERTS = 32;            // convex quad clipped to a rect yields at most 8 vertices
	// Must match the 4 samplers (u_tex0..u_tex3) in SHADER_CODE; GLES 2.0 guarantees at least 8 units.
	static constexpr int MAX_TEXTURE_SLOTS = 4;

	struct BatchState
	{
		GLenum blendSrc = GL_SRC_ALPHA;
		GLenum blendDst = GL_ONE_MINUS_SRC_ALPHA;
		GLint filter = GL_NEAREST;
		uint8_t imageFilter = 0; // per-vertex, does not split batches
	};

	struct DrawCommand
	{
		GLenum mode;
		GLenum blendSrc;
		GLenum blendDst;
		GLint filter;
		int firstIndex;
		int indexCount;
		std::array<TextureDataPiece*, MAX_TEXTURE_SLOTS> pieces;
		int numPieces;
	};

	UniqueGLProgram mProgram;
	UniqueGLBuffer mVbo;
	UniqueGLBuffer mIbo;
	GLint mUfViewProjMtx = -1;

	std::vector<GLVertex> mVertices;
	std::vector<uint16_t> mIndices;
	int mNumVertices = 0;
	int mNumIndices = 0;
	std::vector<DrawCommand> mCommands;

	BatchState mBatchState;
	GLenum mAppliedBlendSrc = GL_SRC_ALPHA;
	GLenum mAppliedBlendDst = GL_ONE_MINUS_SRC_ALPHA;
	bool mAppliedBlendValid = false;
	std::array<TextureDataPiece*, MAX_TEXTURE_SLOTS> mBoundPieces = {};
	int mActiveTexUnit = 0;

	// Applied to every emitted vertex: screen = position * scale + offset
	float mViewScaleX = 1.0f;
	float mViewScaleY = 1.0f;
	float mViewX = 0.0f;
	float mViewY = 0.0f;

	GLRenderer();
	~GLRenderer() = default;

	GLRenderer(const GLRenderer&) = delete;
	GLRenderer& operator=(const GLRenderer&) = delete;

	bool Init(int theWidth, int theHeight);

	void BeginDraw() { mBatchState = {}; }
	void SetBlendFunc(GLenum src, GLenum dst) { mBatchState.blendSrc = src; mBatchState.blendDst = dst; }
	void SetLinearFilter(bool linear) { mBatchState.filter = linear || mViewScaleX != 1.0f || mViewScaleY != 1.0f ? GL_LINEAR : GL_NEAREST; }
	void SetView(float scaleX, float scaleY, float x, float y) { mViewScaleX = scaleX; mViewScaleY = scaleY; mViewX = x; mViewY = y; }
	void ApplyView(GLVertex& v) const { v.sx = v.sx * mViewScaleX + mViewX; v.sy = v.sy * mViewScaleY + mViewY; }
	void SetImageFilter(ImageFilter theFilter) { mBatchState.imageFilter = static_cast<uint8_t>(theFilter); }
	void InvalidateTextures() { mBoundPieces.fill(nullptr); }
	void Flush() { Submit(); }

	void SelectUnit(int unit);
	void ApplyCommand(const DrawCommand& cmd);
	void Submit();
	uint8_t AcquireSlot(GLenum mode, TextureDataPiece* piece);
	void EnsureSpace(int additionalVertices);
	GLVertex* BeginEmit(GLenum mode, int vertexCount, int indexCount, TextureDataPiece* piece, uint8_t& slot);

	void EmitQuad(const GLVertex v[4], TextureDataPiece* piece, uint8_t clampUv = 1);
	void EmitFan(const GLVertex* poly, int count, TextureDataPiece& piece, uint8_t clampUv, uint8_t blendMode);
	void EmitTriangles(const TriVertex (*arr)[3], int arrCount, uint32_t color, float tx, float ty,
					   float maxTotalU, float maxTotalV, TextureDataPiece& piece, uint8_t clampUv,
					   const uint8_t* drawModes, const uint16_t packedUvBounds[4]);
	void EmitLineStrip(const GLVertex* v, int count);
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_GRAPHICS_GLRENDERER_H
