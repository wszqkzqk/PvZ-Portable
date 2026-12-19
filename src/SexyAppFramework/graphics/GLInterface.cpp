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

#define GLAD_GLES2_IMPLEMENTATION
#include "graphics/GLPlatform.h"

#include <SDL3/SDL.h>

#include "graphics/GLInterface.h"
#include "graphics/GLImage.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include "SexyAppBase.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>
#include <memory>
#include "misc/Log.h"

// Sized to hold a heavy frame in one batch; uint16_t indices allow up to 65536 vertices.
constexpr int MAX_VERTICES = 32768;
constexpr int MAX_INDICES = MAX_VERTICES * 3; // fan/triangle emission never exceeds 3 indices per vertex
constexpr int MAX_CLIP_VERTS = 32;            // convex quad clipped to a rect yields at most 8 vertices
#ifdef PVZP_LOW_MEMORY
constexpr size_t MAX_CACHED_UPLOAD_PIXELS = 256 * 1024;
#else
constexpr size_t MAX_CACHED_UPLOAD_PIXELS = 1024 * 1024;
#endif

#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9 // Not in GLES 2.0 headers, but needed to disable sRGB on Windows.
#endif

using namespace Sexy;

bool gDesktopGLFallback = false;

static inline uint32_t ArgbToRgba(uint32_t argb) noexcept
{
	uint32_t abgr = (argb & 0xFF00FF00u)
					| ((argb >> 16) & 0x000000FFu)
					| ((argb << 16) & 0x00FF0000u);
	return ToLE32(abgr);
}

static inline uint32_t RgbaToArgb(uint32_t rgba) noexcept
{
	uint32_t abgr = FromLE32(rgba);
	return (abgr & 0xFF00FF00u)
		| ((abgr >> 16) & 0x000000FFu)
		| ((abgr << 16) & 0x00FF0000u);
}

static inline uint32_t VertexColor(uint32_t triVertexColor, uint32_t fallback) noexcept
{
	return triVertexColor ? ArgbToRgba(triVertexColor) : fallback;
}

static inline uint32_t GetColorFromTriVertex(const TriVertex& v, uint32_t c) noexcept { return VertexColor(v.color, c); }

static int gSupportedPixelFormats;
static int MAX_TEXTURE_SIZE;
static bool gLinearFilter = false;

static GLVertex gVertices[MAX_VERTICES];
static uint16_t gIndices[MAX_INDICES];
static int gNumVertices;
static int gNumIndices;
static int gBatchIndexStart;
static GLenum gVertexMode;
static GLuint gProgram;
static GLuint gVbo;
static GLuint gIbo;
static GLint gUfViewProjMtx, gUfTexture, gUfUseTexture, gUfClampUvEnabled, gUfMixedBlend;

// Default state is the canonical untextured normal-blend state; PreDraw() resets to it before every draw.
struct GfxDrawState
{
	TextureDataPiece* piece = nullptr;
	GLenum blendSrc = GL_SRC_ALPHA;
	GLenum blendDst = GL_ONE_MINUS_SRC_ALPHA;
	GLint filter = GL_NEAREST;
	GLint useTexture = 0;
	GLint clampUv = 0;
	GLint mixedBlend = 0;

	bool operator==(const GfxDrawState&) const = default;
};

struct GfxDrawCommand
{
	GLenum mode;
	int firstIndex;
	int indexCount;
	GfxDrawState state;
};

static GfxDrawState gDrawState, gAppliedState;
static bool gAppliedStateValid = false;
static bool gAppliedTextureValid = false;
static std::vector<GfxDrawCommand> gDrawCommands;
static std::vector<uint32_t> gUploadCache32;
static std::vector<uint16_t> gUploadCache16;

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

// Directed rounding keeps the decoded bounds inside the half-texel inset, so clamping never bleeds neighbors.
static inline uint16_t PackUvBoundLower(float v)
{
	return static_cast<uint16_t>(std::clamp(std::ceil(v * 65535.0f), 0.0f, 65535.0f));
}

static inline uint16_t PackUvBoundUpper(float v)
{
	return static_cast<uint16_t>(std::clamp(std::floor(v * 65535.0f), 0.0f, 65535.0f));
}

static void PackUvBounds(const float src[4], uint16_t dst[4])
{
	dst[0] = PackUvBoundLower(src[0]);
	dst[1] = PackUvBoundLower(src[1]);
	dst[2] = PackUvBoundUpper(src[2]);
	dst[3] = PackUvBoundUpper(src[3]);
	if (dst[0] > dst[2])
		dst[0] = dst[2] = static_cast<uint16_t>(std::clamp((src[0] + src[2]) * 0.5f * 65535.0f, 0.0f, 65535.0f));
	if (dst[1] > dst[3])
		dst[1] = dst[3] = static_cast<uint16_t>(std::clamp((src[1] + src[3]) * 0.5f * 65535.0f, 0.0f, 65535.0f));
}

static constexpr uint16_t kFullUvBounds[4] = { 0, 0, 65535, 65535 };

static inline GLVertex MakeVertex(float x, float y, float z, uint32_t color, float u, float v, const uint16_t uvBounds[4])
{
	GLVertex out;
	out.sx = x;
	out.sy = y;
	out.sz = z;
	out.color = color;
	out.tu = u;
	out.tv = v;
	memcpy(out.uvBounds, uvBounds, sizeof(out.uvBounds));
	return out;
}

static void GfxBegin(GLenum vertexMode)
{
	if (gVertexMode != (GLenum)-1) return;
	gVertexMode = vertexMode;
	gBatchIndexStart = gNumIndices;
}

static void SetBlendFunc(GLenum theSrc, GLenum theDst)
{
	gDrawState.blendSrc = theSrc;
	gDrawState.blendDst = theDst;
}

static void GfxApplyState(const GfxDrawState& state)
{
	if (!gAppliedStateValid || gAppliedState.blendSrc != state.blendSrc || gAppliedState.blendDst != state.blendDst)
		glBlendFunc(state.blendSrc, state.blendDst);
	if (!gAppliedStateValid || gAppliedState.useTexture != state.useTexture)
		glUniform1i(gUfUseTexture, state.useTexture);
	if (!gAppliedStateValid || gAppliedState.mixedBlend != state.mixedBlend)
		glUniform1i(gUfMixedBlend, state.mixedBlend);

	if (state.useTexture)
	{
		if (!gAppliedTextureValid || gAppliedState.piece != state.piece)
			glBindTexture(GL_TEXTURE_2D, state.piece->mTexture);
		if (state.piece->mFilter != state.filter)
		{
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, state.filter);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, state.filter);
			state.piece->mFilter = state.filter;
		}
		if (!gAppliedTextureValid || gAppliedState.clampUv != state.clampUv)
			glUniform1i(gUfClampUvEnabled, state.clampUv);

		gAppliedState.piece = state.piece;
		gAppliedState.clampUv = state.clampUv;
		gAppliedTextureValid = true;
	}
	gAppliedState.blendSrc = state.blendSrc;
	gAppliedState.blendDst = state.blendDst;
	gAppliedState.useTexture = state.useTexture;
	gAppliedState.mixedBlend = state.mixedBlend;
	gAppliedStateValid = true;
}

static void GfxSubmit()
{
	if (!gDrawCommands.empty())
	{
		// glBufferData orphans prior storage so mid-frame flushes never stall on in-flight draws.
		glBindBuffer(GL_ARRAY_BUFFER, gVbo);
		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(gNumVertices) * sizeof(GLVertex), gVertices, GL_STREAM_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gIbo);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(gNumIndices) * sizeof(uint16_t), gIndices, GL_STREAM_DRAW);

		for (const auto& command : gDrawCommands)
		{
			GfxApplyState(command.state);
			glDrawElements(command.mode, command.indexCount, GL_UNSIGNED_SHORT,
				reinterpret_cast<const void*>(static_cast<uintptr_t>(command.firstIndex) * sizeof(uint16_t)));
		}
		gDrawCommands.clear();
	}
	gNumVertices = 0;
	gNumIndices = 0;
}

static void GfxEnd()
{
	if (gVertexMode == (GLenum)-1) return;
	if (gNumIndices > gBatchIndexStart)
	{
		const int aCount = gNumIndices - gBatchIndexStart;
		const bool aMergeable = (gVertexMode == GL_TRIANGLES || gVertexMode == GL_LINES);
		if (aMergeable && !gDrawCommands.empty())
		{
			GfxDrawCommand& aLast = gDrawCommands.back();
			if (aLast.mode == gVertexMode
				&& aLast.firstIndex + aLast.indexCount == gBatchIndexStart
				&& aLast.state == gDrawState)
			{
				aLast.indexCount += aCount;
				gVertexMode = (GLenum)-1;
				return;
			}
		}
		gDrawCommands.push_back({gVertexMode, gBatchIndexStart, aCount, gDrawState});
	}
	gVertexMode = (GLenum)-1;
}

static void GfxFlush()
{
	GfxEnd();
	GfxSubmit();
}

static void GfxEnsureSpace(int theAdditionalVertices)
{
	if (gVertexMode == (GLenum)-1 || gNumVertices + theAdditionalVertices <= MAX_VERTICES) return;
	const GLenum aMode = gVertexMode;
	GfxEnd();
	GfxSubmit();
	GfxBegin(aMode);
}

// Strip [v0,v1,v2,v3] equals triangles (v0,v1,v2) and (v2,v1,v3); indices share the 4 vertices in the VBO.
static void GfxEmitQuad(const GLVertex v[4])
{
	GfxBegin(GL_TRIANGLES);
	GfxEnsureSpace(4);

	const int aBase = gNumVertices;
	memcpy(gVertices + aBase, v, 4 * sizeof(GLVertex));
	gNumVertices += 4;

	uint16_t* idx = gIndices + gNumIndices;
	idx[0] = static_cast<uint16_t>(aBase);
	idx[1] = static_cast<uint16_t>(aBase + 1);
	idx[2] = static_cast<uint16_t>(aBase + 2);
	idx[3] = static_cast<uint16_t>(aBase + 2);
	idx[4] = static_cast<uint16_t>(aBase + 1);
	idx[5] = static_cast<uint16_t>(aBase + 3);
	gNumIndices += 6;
	GfxEnd();
}

static void GfxEmitFan(const GLVertex* poly, int count)
{
	if (count < 3) return;
	GfxBegin(GL_TRIANGLES);
	GfxEnsureSpace(count);

	const int aBase = gNumVertices;
	memcpy(gVertices + aBase, poly, static_cast<size_t>(count) * sizeof(GLVertex));
	gNumVertices += count;

	uint16_t* idx = gIndices + gNumIndices;
	for (int i = 0; i < count - 2; ++i)
	{
		idx[0] = static_cast<uint16_t>(aBase);
		idx[1] = static_cast<uint16_t>(aBase + i + 1);
		idx[2] = static_cast<uint16_t>(aBase + i + 2);
		idx += 3;
	}
	gNumIndices += (count - 2) * 3;
	GfxEnd();
}

static void GfxEmitTriangles(const TriVertex (*arr)[3], int arrCount, uint32_t color,
							 float tx, float ty, float aMaxTotalU, float aMaxTotalV,
							 const uint8_t* drawModes, const uint16_t packedUvBounds[4])
{
	constexpr int kMaxChunkTris = MAX_VERTICES / 3;
	int done = 0;
	while (done < arrCount)
	{
		const int n = std::min(arrCount - done, kMaxChunkTris);
		GfxBegin(GL_TRIANGLES);
		GfxEnsureSpace(n * 3);

		GLVertex* dst = gVertices + gNumVertices;
		uint16_t* idx = gIndices + gNumIndices;
		uint16_t vIdx = static_cast<uint16_t>(gNumVertices);
		for (int t = 0; t < n; ++t)
		{
			const TriVertex* v = arr[done + t];
			const float additive = (drawModes != nullptr && drawModes[done + t] == Graphics::DRAWMODE_ADDITIVE) ? 1.0f : 0.0f;
			for (int i = 0; i < 3; ++i)
			{
				dst->sx = v[i].x + tx;
				dst->sy = v[i].y + ty;
				dst->sz = additive;
				dst->color = GetColorFromTriVertex(v[i], color);
				dst->tu = v[i].u * aMaxTotalU;
				dst->tv = v[i].v * aMaxTotalV;
				memcpy(dst->uvBounds, packedUvBounds, sizeof(dst->uvBounds));
				++dst;
				*idx++ = vIdx++;
			}
		}
		gNumVertices += n * 3;
		gNumIndices += n * 3;
		GfxEnd();
		done += n;
	}
}

static void GfxEmitLineStrip(const GLVertex* v, int count)
{
	if (count < 2) return;
	GfxBegin(GL_LINES);
	GfxEnsureSpace(count);

	const int aBase = gNumVertices;
	memcpy(gVertices + aBase, v, static_cast<size_t>(count) * sizeof(GLVertex));
	gNumVertices += count;

	uint16_t* idx = gIndices + gNumIndices;
	for (int i = 0; i < count - 1; ++i)
	{
		idx[0] = static_cast<uint16_t>(aBase + i);
		idx[1] = static_cast<uint16_t>(aBase + i + 1);
		idx += 2;
	}
	gNumIndices += (count - 1) * 2;
	GfxEnd();
}

// Unified GLSL body; VERT_IN / V2F / FRAG_OUT / TEX2D macros from GLPlatform.h.
static constexpr const char *SHADER_CODE = R"DELIMITER(
V2F vec4 v_color;
V2F vec2 v_uv;
V2F vec4 v_uvBounds;
V2F float v_additive;

#ifdef VERTEX
	uniform mat4 u_viewProj;
	VERT_IN vec3 a_position;
	VERT_IN vec4 a_color;
	VERT_IN vec2 a_uv;
	VERT_IN vec4 a_uvBounds;
	void main() {
		v_color = a_color;
		v_uv = a_uv;
		v_uvBounds = a_uvBounds;
		v_additive = a_position.z;
		gl_Position = u_viewProj * vec4(a_position.xy, 0.0, 1.0);
	}
#endif
#ifdef FRAGMENT
	uniform sampler2D u_texture;
	uniform int u_useTexture;
	uniform int u_clampUvEnabled;
	uniform int u_mixedBlend;
	void main() {
		vec4 fragColor = v_color;
		if (u_useTexture != 0) {
			vec2 uv = (u_clampUvEnabled != 0) ? clamp(v_uv, v_uvBounds.xy, v_uvBounds.zw) : v_uv;
			fragColor = TEX2D(u_texture, uv) * v_color;
		}
		if (u_mixedBlend != 0) {
			// Premultiplied normal uses the source alpha; additive clears it to keep the destination.
			fragColor.rgb *= fragColor.a;
			if (v_additive != 0.0)
				fragColor.a = 0.0;
		}
		FRAG_OUT = fragColor;
	}
#endif
)DELIMITER";

static GLuint shaderCompile(const char *src, size_t srcLen, GLenum type)
{
	// GLSL ES 1.00 for native ES contexts; GLSL 1.20 for desktop GL fallback.
	const char *versionLine = gDesktopGLFallback
		? "#version 120\n"
		: "#version 100\nprecision mediump float;\n";
	const char *macros = (type == GL_VERTEX_SHADER)
		? GLSL_VERT_MACROS "#define VERTEX\n"
		: GLSL_FRAG_MACROS "#define FRAGMENT\n";

	const GLchar *strings[3]  = { versionLine, macros, src };
	GLint         lengths[3]  = { static_cast<GLint>(strlen(versionLine)), static_cast<GLint>(strlen(macros)), static_cast<GLint>(srcLen) };

	GLuint shader = glCreateShader(type);
	glShaderSource(shader, 3, strings, lengths);
	glCompileShader(shader);

	GLint ok;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		GLint logLen;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLen);
		char *log = (char*)malloc(logLen);
		glGetShaderInfoLog(shader, logLen, &logLen, log);
		Sexy::LogInfoLn("Shader error: {}\n{}{}{}", log, strings[0], strings[1], strings[2]);
		free(log);
		glDeleteShader(shader);
		if (gSexyAppBase != nullptr)
			gSexyAppBase->Shutdown();
		else
			exit(1);
		return 0;
	}
	return shader;
}

static GLuint shaderLoad(const char *src)
{
	GLuint vert = shaderCompile(src, strlen(src), GL_VERTEX_SHADER);
	GLuint frag = shaderCompile(src, strlen(src), GL_FRAGMENT_SHADER);
	if (vert == 0 || frag == 0)
	{
		if (vert != 0)
			glDeleteShader(vert);
		if (frag != 0)
			glDeleteShader(frag);
		return 0;
	}

	GLuint prog = glCreateProgram();
	glAttachShader(prog, vert);
	glAttachShader(prog, frag);

	const char *attribs[] = { "a_position", "a_color", "a_uv", "a_uvBounds" };
	for (int i = 0; i < 4; i++)
		glBindAttribLocation(prog, i, attribs[i]);

	glLinkProgram(prog);
	glDeleteShader(vert);
	glDeleteShader(frag);

	GLint linked = 0;
	glGetProgramiv(prog, GL_LINK_STATUS, &linked);
	if (!linked)
	{
		GLint logLen = 0;
		glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &logLen);
		std::vector<char> log(static_cast<size_t>(std::max(logLen, 1)));
		glGetProgramInfoLog(prog, static_cast<GLsizei>(log.size()), &logLen, log.data());
		Sexy::LogErrorLn("Program link error: {}", log.data());
		glDeleteProgram(prog);
		return 0;
	}
	return prog;
}

// Orthographic projection
static void MakeOrthoMatrix(float l, float r, float b, float t, float n, float f, float* m)
{
	m[0]  = 2.0f / (r - l);  m[1]  = 0;                m[2]  = 0;                 m[3]  = 0;
	m[4]  = 0;                m[5]  = 2.0f / (t - b);   m[6]  = 0;                 m[7]  = 0;
	m[8]  = 0;                m[9]  = 0;                 m[10] = -2.0f / (f - n);   m[11] = 0;
	m[12] = -(r+l)/(r-l);    m[13] = -(t+b)/(t-b);     m[14] = -(f+n)/(f-n);      m[15] = 1;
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

static void CopyImageToTexture(MemoryImage *img, int offx, int offy,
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
		UploadTexturePiece<Format8888>(img, offx, offy, w, h, texW, texH, create, gUploadCache32);
		break;
	case PixelFormat_A4R4G4B4:
		UploadTexturePiece<Format4444>(img, offx, offy, w, h, texW, texH, create, gUploadCache16);
		break;
	case PixelFormat_R5G6B5:
		UploadTexturePiece<Format565>(img, offx, offy, w, h, texW, texH, create, gUploadCache16);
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

TextureData::TextureData()
	: mWidth(0), mHeight(0), mTexVecWidth(0), mTexVecHeight(0),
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
	GfxFlush();
	gAppliedTextureValid = false;
	for (auto &piece : mTextures)
		glDeleteTextures(1, &piece.mTexture);
	mTextures.clear();
	mTexMemSize = 0;
}

void TextureData::CreateTextureDimensions(MemoryImage *theImage)
{
	const int aWidth  = theImage->GetWidth();
	const int aHeight = theImage->GetHeight();

	if (aWidth <= 0 || aHeight <= 0 || MAX_TEXTURE_SIZE <= 0)
	{
		mTexVecWidth = mTexVecHeight = 0;
		mTexPieceWidth = mTexPieceHeight = 1;
		mMaxTotalU = mMaxTotalV = 1.0f;
		mTextures.clear();
		return;
	}

	const bool aRepeat = (mImageFlags & RenderImageFlag_Repeat) != 0;
	// Single page whenever the image fits in MAX_TEXTURE_SIZE; NPOT storage is valid with CLAMP_TO_EDGE.
	const int aMaxPiece = (mImageFlags & RenderImageFlag_Use64By64Subdivisions) ? std::min(64, MAX_TEXTURE_SIZE) : MAX_TEXTURE_SIZE;
	const int aPieceW = aRepeat ? NextPowerOf2Clamped(std::min(aWidth, aMaxPiece), MAX_TEXTURE_SIZE)
								: std::min(aWidth, aMaxPiece);
	const int aPieceH = aRepeat ? NextPowerOf2Clamped(std::min(aHeight, aMaxPiece), MAX_TEXTURE_SIZE)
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
		const int storeH = aRepeat ? NextPowerOf2Clamped(coverH, MAX_TEXTURE_SIZE) : coverH;
		for (int x = 0; x < aWidth; x += aPieceW, ++idx)
		{
			const int coverW = std::min(aPieceW, aWidth - x);
			mTextures[idx].mTexture = 0;
			mTextures[idx].mWidth   = aRepeat ? NextPowerOf2Clamped(coverW, MAX_TEXTURE_SIZE) : coverW;
			mTextures[idx].mHeight  = storeH;
			mTextures[idx].mFilter  = 0;
		}
	}

	mMaxTotalU = aWidth  / static_cast<float>(aPieceW);
	mMaxTotalV = aHeight / static_cast<float>(aPieceH);
}

void TextureData::CreateTextures(MemoryImage *theImage)
{
	GfxFlush();
	theImage->DeleteSWBuffers();

	PixelFormat aFormat = PixelFormat_A8R8G8B8;
	theImage->CommitBits();

	if (!theImage->mHasAlpha && !theImage->mHasTrans
		&& (gSupportedPixelFormats & PixelFormat_R5G6B5)
		&& !(theImage->mRenderFlags & RenderImageFlag_UseA8R8G8B8))
		aFormat = PixelFormat_R5G6B5;

	if ((theImage->mRenderFlags & RenderImageFlag_UseA4R4G4B4)
		&& aFormat == PixelFormat_A8R8G8B8
		&& (gSupportedPixelFormats & PixelFormat_A4R4G4B4))
		aFormat = PixelFormat_A4R4G4B4;

	if (aFormat == PixelFormat_A8R8G8B8 && !(gSupportedPixelFormats & PixelFormat_A8R8G8B8))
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
			CopyImageToTexture(theImage, x, y, piece.mWidth, piece.mHeight, aFormat, createTextures);
		}
	}

	mWidth  = theImage->mWidth;
	mHeight = theImage->mHeight;
	mBitsChangedCount = theImage->mBitsChangedCount;
	mPixelFormat = aFormat;
	gAppliedTextureValid = false;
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

static void SetLinearFilter(bool linear)
{
	gLinearFilter = linear;
}

static void GfxBindTexture(TextureDataPiece& piece, bool clampUv = true)
{
	gDrawState.piece = &piece;
	gDrawState.filter = gLinearFilter ? GL_LINEAR : GL_NEAREST;
	gDrawState.clampUv = clampUv ? 1 : 0;
}

void TextureData::Blt(float theX, float theY, const Rect& theSrcRect, const Color& theColor)
{
	int srcLeft   = theSrcRect.mX;
	int srcTop    = theSrcRect.mY;
	int srcRight  = srcLeft + theSrcRect.mWidth;
	int srcBottom = srcTop  + theSrcRect.mHeight;
	if (srcLeft >= srcRight || srcTop >= srcBottom) return;

	uint32_t aColor = theColor.ToGLColor();
	gDrawState.useTexture = 1;

	int srcX, srcY;
	float dstX, dstY;
	int w, h;
	float u1, v1, u2, v2;
	float uvb[4];
	uint16_t packedUvBounds[4];

	srcY = srcTop; dstY = theY;
	while (srcY < srcBottom)
	{
		srcX = srcLeft; dstX = theX;
		while (srcX < srcRight)
		{
			w = srcRight - srcX; h = srcBottom - srcY;
			TextureDataPiece& piece = GetTexture(srcX, srcY, w, h, u1, v1, u2, v2, uvb);
			PackUvBounds(uvb, packedUvBounds);
			const float x = dstX, y = dstY;

			const GLVertex v[4] = {
				MakeVertex(x,     y,     0, aColor, u1, v1, packedUvBounds),
				MakeVertex(x,     y + h, 0, aColor, u1, v2, packedUvBounds),
				MakeVertex(x + w, y,     0, aColor, u2, v1, packedUvBounds),
				MakeVertex(x + w, y + h, 0, aColor, u2, v2, packedUvBounds),
			};
			GfxBindTexture(piece);
			GfxEmitQuad(v);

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
	int srcLeft   = theSrcRect.mX;
	int srcTop    = theSrcRect.mY;
	int srcRight  = srcLeft + theSrcRect.mWidth;
	int srcBottom = srcTop  + theSrcRect.mHeight;
	if (srcLeft >= srcRight || srcTop >= srcBottom) return;

	float startx = 0, starty = 0;
	if (center)
	{
		startx = -theSrcRect.mWidth  / 2.0f;
		starty = -theSrcRect.mHeight / 2.0f;
	}

	uint32_t aColor = theColor.ToGLColor();
	gDrawState.useTexture = 1;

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
				MakeVertex(tp[0].x, tp[0].y, 0, aColor, u1, v1, packedUvBounds),
				MakeVertex(tp[1].x, tp[1].y, 0, aColor, u1, v2, packedUvBounds),
				MakeVertex(tp[2].x, tp[2].y, 0, aColor, u2, v1, packedUvBounds),
				MakeVertex(tp[3].x, tp[3].y, 0, aColor, u2, v2, packedUvBounds),
			};
			GfxBindTexture(piece);

			if (!clipped)
			{
				GfxEmitQuad(vtx);
			}
			else
			{
				const GLVertex poly[4] = { vtx[0], vtx[1], vtx[3], vtx[2] };
				GLVertex aClipped[MAX_CLIP_VERTS];
				const int clipCount = ClipPolygonToRect(poly, 4, 0, 1,
					static_cast<float>(theClipRect->mX), static_cast<float>(theClipRect->mY),
					static_cast<float>(theClipRect->mX + theClipRect->mWidth),
					static_cast<float>(theClipRect->mY + theClipRect->mHeight), aClipped);
				GfxEmitFan(aClipped, clipCount);
			}

			srcX += w; dstX += w;
		}
		srcY += h; dstY += h;
	}
}

void TextureData::BltTriangles(const TriVertex theVertices[][3], int theNumTriangles,
							   unsigned int theColor, float tx, float ty, bool clampUv, const uint8_t* theDrawModes)
{
	gDrawState.useTexture = 1;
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
		GfxBindTexture(piece, clampUv);

		uint16_t packedUvBounds[4];
		PackUvBounds(uvb, packedUvBounds);
		GfxEmitTriangles(theVertices, theNumTriangles, theColor, tx, ty, mMaxTotalU, mMaxTotalV, theDrawModes, packedUvBounds);
		return;
	}

	// Multi-page path (only reachable when an image exceeds one texture page)
	for (int tri = 0; tri < theNumTriangles; tri++)
	{
		const TriVertex* tv = theVertices[tri];
		const GLVertex vtx[3] = {
			MakeVertex(tv[0].x + tx, tv[0].y + ty, 0, GetColorFromTriVertex(tv[0], theColor), tv[0].u * mMaxTotalU, tv[0].v * mMaxTotalV, kFullUvBounds),
			MakeVertex(tv[1].x + tx, tv[1].y + ty, 0, GetColorFromTriVertex(tv[1], theColor), tv[1].u * mMaxTotalU, tv[1].v * mMaxTotalV, kFullUvBounds),
			MakeVertex(tv[2].x + tx, tv[2].y + ty, 0, GetColorFromTriVertex(tv[2], theColor), tv[2].u * mMaxTotalU, tv[2].v * mMaxTotalV, kFullUvBounds),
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
		const float additive = (theDrawModes != nullptr && theDrawModes[tri] == Graphics::DRAWMODE_ADDITIVE) ? 1.0f : 0.0f;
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
					pieceVerts[k].sz = additive;
					memcpy(pieceVerts[k].uvBounds, packedUvBounds, sizeof(packedUvBounds));
				}

				GLVertex clipped[MAX_CLIP_VERTS];
				const int clipCount = ClipPolygonToRect(pieceVerts, 3, 2, 3, 0.0f, 0.0f, 1.0f, 1.0f, clipped);
				if (clipCount >= 3)
				{
					GfxBindTexture(piece, clampUv);
					GfxEmitFan(clipped, clipCount);
				}
			}
		}
	}
}

GLInterface::GLInterface(SexyAppBase* theApp)
{
	mApp = theApp;
	mWidth  = mApp->mWidth;
	mHeight = mApp->mHeight;
	mDisplayWidth  = mWidth;
	mDisplayHeight = mHeight;
	mPresentationRect = Rect(0, 0, mWidth, mHeight);
	mNextCursorX = mNextCursorY = 0;
	mCursorX = mCursorY = 0;

	gVertexMode  = (GLenum)-1;
	gNumVertices = 0;
	gNumIndices = 0;
	gBatchIndexStart = 0;
	gDrawCommands.clear();
	gAppliedStateValid = false;
	gAppliedTextureValid = false;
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
		SetBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	else
		SetBlendFunc(GL_SRC_ALPHA, GL_ONE);
}

void GLInterface::AddGLImage(GLImage* theGLImage)
{
	std::scoped_lock lk(mCritSect);
	mGLImageSet.insert(theGLImage);
}

void GLInterface::RemoveGLImage(GLImage* theGLImage)
{
	std::scoped_lock lk(mCritSect);
	mGLImageSet.erase(theGLImage);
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
	GfxFlush();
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

	vw = width; vh = height;

	// Letterbox to 4:3
	if (width * 3 > height * 4)
	{
		vw = height * 4 / 3;
		vx = (width - vw) / 2;
	}
	else if (width * 3 < height * 4)
	{
		vh = width * 3 / 4;
		vy = (height - vh) / 2;
	}

	glViewport(vx, vy, vw, vh);
	mPresentationRect = Rect(
		windowWidth * vx / width,
		windowHeight * vy / height,
		windowWidth * vw / width,
		windowHeight * vh / height);
}

bool GLInterface::Init()
{
	GfxFlush();
	PlatformGLInit();
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	gProgram = shaderLoad(SHADER_CODE);
	if (gProgram == 0)
		return false;
	gUfViewProjMtx = glGetUniformLocation(gProgram, "u_viewProj");
	gUfTexture     = glGetUniformLocation(gProgram, "u_texture");
	gUfUseTexture  = glGetUniformLocation(gProgram, "u_useTexture");
	gUfClampUvEnabled = glGetUniformLocation(gProgram, "u_clampUvEnabled");
	gUfMixedBlend  = glGetUniformLocation(gProgram, "u_mixedBlend");

	glGenBuffers(1, &gVbo);
	glBindBuffer(GL_ARRAY_BUFFER, gVbo);
	glGenBuffers(1, &gIbo);

	glVertexAttribPointer(0, 3, GL_FLOAT,         GL_FALSE, sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, sx)));
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE,  GL_TRUE,  sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, color)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(2, 2, GL_FLOAT,         GL_FALSE, sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, tu)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(3, 4, GL_UNSIGNED_SHORT, GL_TRUE,  sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, uvBounds)));
	glEnableVertexAttribArray(3);

	int aMaxSize;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &aMaxSize);
	MAX_TEXTURE_SIZE = aMaxSize;

	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);

	gSupportedPixelFormats = PixelFormat_A8R8G8B8 | PixelFormat_A4R4G4B4 | PixelFormat_R5G6B5 | PixelFormat_Palette8;
	gLinearFilter = false;

	glUseProgram(gProgram);
	float ortho[16];
	MakeOrthoMatrix(0, (float)mWidth, (float)mHeight, 0, -10, 10, ortho);
	glUniformMatrix4fv(gUfViewProjMtx, 1, GL_FALSE, ortho);
	glUniform1i(gUfTexture, 0);
	glUniform1i(gUfClampUvEnabled, 1);
	glUniform1i(gUfMixedBlend, 0);
	gDrawState = {};
	gAppliedStateValid = false;
	gAppliedTextureValid = false;

	glEnable(GL_BLEND);
	glDisable(GL_DITHER);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_FRAMEBUFFER_SRGB); // Prevent double gamma correction (already sRGB passthrough)
	glGetError(); // clear GL_INVALID_ENUM on pure GLES implementations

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

void GLInterface::SetVideoOnlyDraw(bool)
{
	mScreenImage = std::make_unique<GLImage>(this);
	mScreenImage->mWidth  = mWidth;
	mScreenImage->mHeight = mHeight;
	mScreenImage->SetImageMode(false, false);
}

void GLInterface::SetCursorPos(int x, int y)
{
	mNextCursorX = x;
	mNextCursorY = y;
}

bool GLInterface::PreDraw()
{
	gDrawState = {};
	return true;
}

void GLInterface::Flush()
{
	GfxFlush();
#ifdef __SWITCH__
	eglSwapBuffers(mApp->mWindow, mApp->mSurface);
#else
	SDL_GL_SwapWindow(mApp->mWindow.get());
#endif
#ifndef __EMSCRIPTEN__
	// Clear back buffer after swap (content undefined)
	glClear(GL_COLOR_BUFFER_BIT);
#endif // Emscripten: browser composites after rAF, no clear needed
}

bool GLInterface::CreateImageTexture(MemoryImage *theImage)
{
	if (theImage->GetWidth() <= 0 || theImage->GetHeight() <= 0) return false;

	if (theImage->mRenderData == nullptr)
	{
		theImage->mRenderData = new TextureData();
		std::scoped_lock lk(mCritSect);
		mImageSet.insert(theImage);
	}

	TextureData *data = theImage->mRenderData;
	data->CheckCreateTextures(theImage);

	return data->mPixelFormat != PixelFormat_Unknown;
}

bool GLInterface::RecoverBits(MemoryImage* theImage)
{
	GfxFlush();
	gAppliedTextureValid = false;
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
			GLuint fbo;
			glGenFramebuffers(1, &fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, piece.mTexture, 0);

			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			{
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				glDeleteFramebuffers(1, &fbo);
				return false;
			}

			std::vector<uint32_t> buf(w * h);
			glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());

			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glDeleteFramebuffers(1, &fbo);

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
	const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theImage;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	SetLinearFilter(linearFilter);
	mem->mRenderData->Blt(theX, theY, theSrcRect, theColor);
}

void GLInterface::BltClipF(Image* theImage, float theX, float theY,
	const Rect& theSrcRect, const Rect *theClipRect, const Color& theColor, int theDrawMode, bool linearFilter)
{
	SexyTransform2D t;
	t.Translate(theX, theY);
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, linearFilter);
}

void GLInterface::BltMirror(Image* theImage, float theX, float theY,
	const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter)
{
	SexyTransform2D t;
	t.Translate(-theSrcRect.mWidth, 0);
	t.Scale(-1, 1);
	t.Translate(theX, theY);
	BltTransformed(theImage, nullptr, theColor, theDrawMode, theSrcRect, t, linearFilter);
}

void GLInterface::StretchBlt(Image* theImage, const Rect& theDestRect,
	const Rect& theSrcRect, const Rect* theClipRect, const Color &theColor,
	int theDrawMode, bool fastStretch, bool mirror)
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
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, !fastStretch);
}

void GLInterface::BltRotated(Image* theImage, float theX, float theY,
	const Rect* theClipRect, const Color& theColor, int theDrawMode,
	double theRot, float theRotCenterX, float theRotCenterY, const Rect& theSrcRect)
{
	SexyTransform2D t;
	t.Translate(-theRotCenterX, -theRotCenterY);
	t.RotateRad(theRot);
	t.Translate(theX + theRotCenterX, theY + theRotCenterY);
	BltTransformed(theImage, theClipRect, theColor, theDrawMode, theSrcRect, t, true);
}

void GLInterface::BltTransformed(Image* theImage, const Rect* theClipRect,
	const Color& theColor, int theDrawMode, const Rect &theSrcRect,
	const SexyMatrix3 &theTransform, bool linearFilter, float theX, float theY, bool center)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theImage;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	SetLinearFilter(linearFilter);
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
		MakeVertex(fx1, fy1, 0, c, 0, 0, kFullUvBounds),
		MakeVertex(fx2, fy2, 0, c, 0, 0, kFullUvBounds),
		MakeVertex(fx2 + 0.5f, fy2 + 0.5f, 0, c, 0, 0, kFullUvBounds),
	};

	GfxEmitLineStrip(v, 3);
}

void GLInterface::FillRect(const Rect& theRect, const Color& theColor, int theDrawMode)
{
	if (!PreDraw()) return;
	SetDrawMode(theDrawMode);

	const float x = theRect.mX, y = theRect.mY;
	const float w = theRect.mWidth, h = theRect.mHeight;
	const uint32_t c = theColor.ToGLColor();

	const GLVertex v[4] = {
		MakeVertex(x,     y,     0, c, 0, 0, kFullUvBounds),
		MakeVertex(x,     y + h, 0, c, 0, 0, kFullUvBounds),
		MakeVertex(x + w, y,     0, c, 0, 0, kFullUvBounds),
		MakeVertex(x + w, y + h, 0, c, 0, 0, kFullUvBounds),
	};

	GfxEmitQuad(v);
}

void GLInterface::DrawTrianglesTex(const TriVertex theVertices[][3], int theNumTriangles,
	const Color &theColor, int theDrawMode, Image *theTexture, float tx, float ty, bool blend)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theTexture;
	if (!CreateImageTexture(mem)) return;

	SetDrawMode(theDrawMode);
	SetLinearFilter(blend);

	uint32_t c = theColor.ToGLColor();
	bool clampUv = (mem->mRenderFlags & RenderImageFlag_Repeat) == 0;
	mem->mRenderData->BltTriangles(theVertices, theNumTriangles, c, tx, ty, clampUv);
}

void GLInterface::DrawTrianglesTexMixed(const TriVertex theVertices[][3], int theNumTriangles,
	const Color &theColor, Image *theTexture, const uint8_t* theDrawModes, float tx, float ty, bool blend)
{
	if (!PreDraw()) return;

	MemoryImage* mem = (MemoryImage*)theTexture;
	if (!CreateImageTexture(mem)) return;

	gDrawState.mixedBlend = 1;
	SetBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	SetLinearFilter(blend);

	uint32_t c = theColor.ToGLColor();
	bool clampUv = (mem->mRenderFlags & RenderImageFlag_Repeat) == 0;
	mem->mRenderData->BltTriangles(theVertices, theNumTriangles, c, tx, ty, clampUv, theDrawModes);
}
