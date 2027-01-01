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
#include "graphics/GLRenderer.h"

#include "SexyAppBase.h"
#include "graphics/Graphics.h"
#include "graphics/TriVertex.h"
#include "misc/Debug.h"
#include "misc/Log.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9 // Not in GLES 2.0 headers, but needed to disable sRGB on Windows.
#endif

using namespace Sexy;

bool gDesktopGLFallback = false;

static inline void SetVertexMeta(GLVertex& v, uint8_t slot, bool textured, uint8_t imageFilter, uint8_t clampUv, uint8_t blendMode)
{
	v.texSlot = slot;
	v.texMode = textured ? static_cast<uint8_t>(1 + 2 * imageFilter) : 0;
	v.clampUv = clampUv;
	v.blendMode = blendMode;
}

// Unified GLSL body; VERT_IN / V2F / FRAG_OUT / TEX2D macros from GLPlatform.h.
// v_meta = (texSlot, texMode, clampUv, blendMode); constant per primitive.
// Separate samplers avoid GLSL ES 1.00's restriction on dynamically indexing sampler arrays.
static constexpr const char *SHADER_CODE = R"DELIMITER(
V2F vec4 v_color;
V2F vec2 v_uv;
V2F vec4 v_uvBounds;
V2F vec4 v_meta;

#ifdef VERTEX
	uniform mat4 u_viewProj;
	VERT_IN vec2 a_position;
	VERT_IN vec4 a_color;
	VERT_IN vec2 a_uv;
	VERT_IN vec4 a_uvBounds;
	VERT_IN vec4 a_meta;
	void main() {
		v_color = a_color;
		v_uv = a_uv;
		v_uvBounds = a_uvBounds;
		v_meta = a_meta;
		gl_Position = u_viewProj * vec4(a_position, 0.0, 1.0);
	}
#endif
#ifdef FRAGMENT
	uniform sampler2D u_tex0;
	uniform sampler2D u_tex1;
	uniform sampler2D u_tex2;
	uniform sampler2D u_tex3;
	void main() {
		vec4 fragColor = v_color;
		if (v_meta.y > 0.5) {
			vec2 uv = (v_meta.z > 0.5) ? clamp(v_uv, v_uvBounds.xy, v_uvBounds.zw) : v_uv;
			vec4 texel;
			if (v_meta.x < 0.5)
				texel = TEX2D(u_tex0, uv);
			else if (v_meta.x < 1.5)
				texel = TEX2D(u_tex1, uv);
			else if (v_meta.x < 2.5)
				texel = TEX2D(u_tex2, uv);
			else
				texel = TEX2D(u_tex3, uv);
			float fx = floor(v_meta.y * 0.5);
			if (fx > 2.5) {
				texel.rgb = vec3(1.0);
			} else if (fx > 0.5) {
				// HSL lum/sat scaling with unchanged hue: HSL->RGB stays linear in c along (c - min) / (max - min).
				vec3 c = texel.rgb;
				float mx = max(c.r, max(c.g, c.b));
				float mn = min(c.r, min(c.g, c.b));
				float d = mx - mn;
				float l = (mx + mn) * ((fx < 1.5) ? 0.9 : 0.6);
				float s = (d / max(1.0 - abs(mx + mn - 1.0), 1e-4)) * ((fx < 1.5) ? 0.2 : 0.3);
				float v = (l <= 0.5) ? l * (1.0 + s) : l + s - l * s;
				float y = 2.0 * l - v;
				texel.rgb = clamp(y + (v - y) * (c - mn) / max(d, 1e-4), 0.0, 1.0);
			}
			fragColor = texel * v_color;
		}
		if (v_meta.w > 0.5) {
			// Premultiplied normal uses the source alpha; additive clears it to keep the destination.
			fragColor.rgb *= fragColor.a;
			if (v_meta.w < 1.5)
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
		std::vector<char> log(static_cast<size_t>(std::max(logLen, 1)));
		glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), &logLen, log.data());
		Sexy::LogErrorLn("Shader error: {}\n{}{}{}", log.data(), strings[0], strings[1], strings[2]);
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

	const char *attribs[] = { "a_position", "a_color", "a_uv", "a_uvBounds", "a_meta" };
	for (int i = 0; i < 5; i++)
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

static void MakeOrthoMatrix(float l, float r, float b, float t, float n, float f, float* m)
{
	m[0]  = 2.0f / (r - l);  m[1]  = 0;                m[2]  = 0;                 m[3]  = 0;
	m[4]  = 0;                m[5]  = 2.0f / (t - b);   m[6]  = 0;                 m[7]  = 0;
	m[8]  = 0;                m[9]  = 0;                 m[10] = -2.0f / (f - n);   m[11] = 0;
	m[12] = -(r+l)/(r-l);    m[13] = -(t+b)/(t-b);     m[14] = -(f+n)/(f-n);      m[15] = 1;
}

GLRenderer::GLRenderer()
	: mVertices(MAX_VERTICES), mIndices(MAX_INDICES)
{
}

void GLRenderer::EmitOverlayTris(std::span<const GLVertex> theTris, float theOffsetX, float theOffsetY)
{
	DBG_ASSERTE(theTris.size() % 3 == 0);
	const int aCount = static_cast<int>(theTris.size());
	if (aCount == 0)
		return;

	BatchState aOverlay;
	aOverlay.unclipped = true;
	const BatchState aSaved = std::exchange(mBatchState, aOverlay);
	uint8_t aSlot;
	GLVertex* dst = BeginEmit(GL_TRIANGLES, aCount, aCount, nullptr, aSlot);
	mBatchState = aSaved;

	const int aBase = static_cast<int>(dst - mVertices.data());
	for (int i = 0; i < aCount; ++i)
	{
		dst[i] = theTris[i];
		dst[i].sx += theOffsetX;
		dst[i].sy += theOffsetY;
		SetVertexMeta(dst[i], 0, false, 0, 0, GLVertexBlend_Straight);
	}

	uint16_t* idx = mIndices.data() + mNumIndices - aCount;
	for (int i = 0; i < aCount; ++i)
		idx[i] = static_cast<uint16_t>(aBase + i);
}

void GLRenderer::SetLetterbox(const Rect& theWindow, const Rect& theView, const Rect& theLogical)
{
	Submit();
	glViewport(0, 0, theWindow.mWidth, theWindow.mHeight);
	glScissor(theView.mX, theView.mY, theView.mWidth, theView.mHeight);
	mScissorCacheValid = false;

	const float aLeft = -static_cast<float>(theView.mX) * theLogical.mWidth / theView.mWidth;
	const float aTop = -static_cast<float>(theWindow.mHeight - theView.mY - theView.mHeight) * theLogical.mHeight / theView.mHeight;
	float ortho[16];
	MakeOrthoMatrix(
		aLeft,
		aLeft + static_cast<float>(theWindow.mWidth) * theLogical.mWidth / theView.mWidth,
		aTop + static_cast<float>(theWindow.mHeight) * theLogical.mHeight / theView.mHeight,
		aTop,
		-10, 10, ortho);
	glUseProgram(mProgram.Get());
	glUniformMatrix4fv(mUfViewProjMtx, 1, GL_FALSE, ortho);
}

void GLRenderer::SetScissorEnabled(bool theEnabled)
{
	mScissorDisabled = !theEnabled;
	mScissorCacheValid = true;
	if (theEnabled)
		glEnable(GL_SCISSOR_TEST);
	else
		glDisable(GL_SCISSOR_TEST);
}

void GLRenderer::ClearBackBuffer()
{
	SetScissorEnabled(false);
	glClear(GL_COLOR_BUFFER_BIT);
}

bool GLRenderer::Init(int theWidth, int theHeight)
{
	Submit();

	mProgram.Reset(shaderLoad(SHADER_CODE));
	if (!mProgram)
		return false;
	mUfViewProjMtx = glGetUniformLocation(mProgram.Get(), "u_viewProj");

	GLuint aVbo = 0, aIbo = 0;
	glGenBuffers(1, &aVbo);
	mVbo.Reset(aVbo);
	glBindBuffer(GL_ARRAY_BUFFER, mVbo.Get());
	glGenBuffers(1, &aIbo);
	mIbo.Reset(aIbo);

	glVertexAttribPointer(0, 2, GL_FLOAT,         GL_FALSE, sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, sx)));
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE,  GL_TRUE,  sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, color)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(2, 2, GL_FLOAT,         GL_FALSE, sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, tu)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(3, 4, GL_UNSIGNED_SHORT, GL_TRUE,  sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, uvBounds)));
	glEnableVertexAttribArray(3);
	glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE,  GL_FALSE, sizeof(GLVertex), reinterpret_cast<const void*>(offsetof(GLVertex, texSlot)));
	glEnableVertexAttribArray(4);

	glClearColor(0, 0, 0, 1);
	ClearBackBuffer();

	glUseProgram(mProgram.Get());
	float ortho[16];
	MakeOrthoMatrix(0, static_cast<float>(theWidth), static_cast<float>(theHeight), 0, -10, 10, ortho);
	glUniformMatrix4fv(mUfViewProjMtx, 1, GL_FALSE, ortho);
	for (int i = 0; i < MAX_TEXTURE_SLOTS; ++i)
	{
		const char aName[] = { 'u', '_', 't', 'e', 'x', static_cast<char>('0' + i), '\0' };
		glUniform1i(glGetUniformLocation(mProgram.Get(), aName), i);
	}

	glEnable(GL_BLEND);
	glDisable(GL_DITHER);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_FRAMEBUFFER_SRGB); // Prevent double gamma correction (already sRGB passthrough)
	glGetError(); // clear GL_INVALID_ENUM on pure GLES implementations
	glActiveTexture(GL_TEXTURE0);

	mBatchState = {};
	mAppliedBlendValid = false;
	mScissorCacheValid = false;
	mActiveTexUnit = 0;
	InvalidateTextures();
	return true;
}

void GLRenderer::SelectUnit(int unit)
{
	if (mActiveTexUnit != unit)
	{
		glActiveTexture(GL_TEXTURE0 + unit);
		mActiveTexUnit = unit;
	}
}

void GLRenderer::ApplyCommand(const DrawCommand& cmd)
{
	if (!mScissorCacheValid || mScissorDisabled != cmd.unclipped)
		SetScissorEnabled(!cmd.unclipped);

	if (!mAppliedBlendValid || mAppliedBlendSrc != cmd.blendSrc || mAppliedBlendDst != cmd.blendDst)
	{
		glBlendFunc(cmd.blendSrc, cmd.blendDst);
		mAppliedBlendSrc = cmd.blendSrc;
		mAppliedBlendDst = cmd.blendDst;
		mAppliedBlendValid = true;
	}

	for (int i = 0; i < cmd.numPieces; ++i)
	{
		TextureDataPiece* piece = cmd.pieces[i];
		if (mBoundPieces[i] != piece)
		{
			SelectUnit(i);
			glBindTexture(GL_TEXTURE_2D, piece->mTexture);
			mBoundPieces[i] = piece;
		}
		if (piece->mFilter != cmd.filter)
		{
			SelectUnit(i);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, cmd.filter);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, cmd.filter);
			piece->mFilter = cmd.filter;
		}
	}
}

void GLRenderer::Submit()
{
	if (!mCommands.empty())
	{
		// glBufferData orphans prior storage so mid-frame flushes never stall on in-flight draws.
		glBindBuffer(GL_ARRAY_BUFFER, mVbo.Get());
		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mNumVertices) * sizeof(GLVertex), mVertices.data(), GL_STREAM_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mIbo.Get());
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mNumIndices) * sizeof(uint16_t), mIndices.data(), GL_STREAM_DRAW);

		for (const auto& command : mCommands)
		{
			ApplyCommand(command);
			glDrawElements(command.mode, command.indexCount, GL_UNSIGNED_SHORT,
				reinterpret_cast<const void*>(static_cast<uintptr_t>(command.firstIndex) * sizeof(uint16_t)));
		}
		mCommands.clear();
	}
	mNumVertices = 0;
	mNumIndices = 0;
}

void GLRenderer::EnsureSpace(int additionalVertices)
{
	if (mNumVertices + additionalVertices > MAX_VERTICES)
		Submit();
}

// Extends the last command or starts a new one at mNumIndices, returning the texture slot for piece.
// Untextured primitives (piece == nullptr) ignore filter and occupy no slot.
uint8_t GLRenderer::AcquireSlot(GLenum mode, TextureDataPiece* piece)
{
	if (!mCommands.empty())
	{
		DrawCommand& last = mCommands.back();
		if (last.mode == mode && last.blendSrc == mBatchState.blendSrc && last.blendDst == mBatchState.blendDst &&
			last.unclipped == mBatchState.unclipped)
		{
			if (piece == nullptr)
				return 0;
			if (last.numPieces == 0)
				last.filter = mBatchState.filter;
			if (last.filter == mBatchState.filter)
			{
				for (int i = 0; i < last.numPieces; ++i)
					if (last.pieces[i] == piece)
						return static_cast<uint8_t>(i);
				if (last.numPieces < MAX_TEXTURE_SLOTS)
				{
					last.pieces[last.numPieces] = piece;
					return static_cast<uint8_t>(last.numPieces++);
				}
			}
		}
	}

	DrawCommand cmd{
		.mode = mode,
		.blendSrc = mBatchState.blendSrc,
		.blendDst = mBatchState.blendDst,
		.filter = mBatchState.filter,
		.firstIndex = mNumIndices,
		.indexCount = 0,
		.pieces = {},
		.numPieces = 0,
		.unclipped = mBatchState.unclipped,
	};
	if (piece != nullptr)
	{
		cmd.pieces[0] = piece;
		cmd.numPieces = 1;
	}
	mCommands.push_back(cmd);
	return 0;
}

GLVertex* GLRenderer::BeginEmit(GLenum mode, int vertexCount, int indexCount, TextureDataPiece* piece, uint8_t& slot)
{
	EnsureSpace(vertexCount);
	slot = AcquireSlot(mode, piece);
	GLVertex* dst = mVertices.data() + mNumVertices;
	mNumVertices += vertexCount;
	mNumIndices += indexCount;
	mCommands.back().indexCount += indexCount;
	return dst;
}

// Strip [v0,v1,v2,v3] equals triangles (v0,v1,v2) and (v2,v1,v3); indices share the 4 vertices in the VBO.
void GLRenderer::EmitQuad(const GLVertex v[4], TextureDataPiece* piece, uint8_t clampUv)
{
	uint8_t aSlot;
	GLVertex* dst = BeginEmit(GL_TRIANGLES, 4, 6, piece, aSlot);
	const int aBase = static_cast<int>(dst - mVertices.data());
	const bool aUseTex = piece != nullptr;
	for (int i = 0; i < 4; ++i)
	{
		dst[i] = v[i];
		SetVertexMeta(dst[i], aSlot, aUseTex, mBatchState.imageFilter, aUseTex ? clampUv : 0, GLVertexBlend_Straight);
	}

	uint16_t* idx = mIndices.data() + mNumIndices - 6;
	idx[0] = static_cast<uint16_t>(aBase);
	idx[1] = static_cast<uint16_t>(aBase + 1);
	idx[2] = static_cast<uint16_t>(aBase + 2);
	idx[3] = static_cast<uint16_t>(aBase + 2);
	idx[4] = static_cast<uint16_t>(aBase + 1);
	idx[5] = static_cast<uint16_t>(aBase + 3);
}

void GLRenderer::EmitFan(const GLVertex* poly, int count, TextureDataPiece& piece, uint8_t clampUv, uint8_t blendMode)
{
	if (count < 3) return;
	uint8_t aSlot;
	const int aIndexCount = (count - 2) * 3;
	GLVertex* dst = BeginEmit(GL_TRIANGLES, count, aIndexCount, &piece, aSlot);
	const int aBase = static_cast<int>(dst - mVertices.data());
	for (int i = 0; i < count; ++i)
	{
		dst[i] = poly[i];
		SetVertexMeta(dst[i], aSlot, true, mBatchState.imageFilter, clampUv, blendMode);
	}

	uint16_t* idx = mIndices.data() + mNumIndices - aIndexCount;
	for (int i = 0; i < count - 2; ++i)
	{
		idx[0] = static_cast<uint16_t>(aBase);
		idx[1] = static_cast<uint16_t>(aBase + i + 1);
		idx[2] = static_cast<uint16_t>(aBase + i + 2);
		idx += 3;
	}
}

void GLRenderer::EmitTriangles(const TriVertex (*arr)[3], int arrCount, uint32_t color,
							   float tx, float ty, float maxTotalU, float maxTotalV,
							   TextureDataPiece& piece, uint8_t clampUv, const uint8_t* drawModes,
							   const uint16_t packedUvBounds[4])
{
	constexpr int kMaxChunkTris = MAX_VERTICES / 3;
	int done = 0;
	while (done < arrCount)
	{
		const int n = std::min(arrCount - done, kMaxChunkTris);
		EnsureSpace(n * 3);
		const uint8_t aSlot = AcquireSlot(GL_TRIANGLES, &piece);

		GLVertex* dst = mVertices.data() + mNumVertices;
		uint16_t* idx = mIndices.data() + mNumIndices;
		uint16_t vIdx = static_cast<uint16_t>(mNumVertices);
		for (int t = 0; t < n; ++t)
		{
			const TriVertex* v = arr[done + t];
			const uint8_t aBlend = drawModes == nullptr ? GLVertexBlend_Straight
				: (drawModes[done + t] == Graphics::DRAWMODE_ADDITIVE ? GLVertexBlend_PremulAdditive : GLVertexBlend_PremulNormal);
			for (int i = 0; i < 3; ++i)
			{
				GLVertex out = MakeVertex(v[i].x + tx, v[i].y + ty, GetColorFromTriVertex(v[i], color),
					v[i].u * maxTotalU, v[i].v * maxTotalV, packedUvBounds);
				SetVertexMeta(out, aSlot, true, mBatchState.imageFilter, clampUv, aBlend);
				*dst++ = out;
				*idx++ = vIdx++;
			}
		}
		mNumVertices += n * 3;
		mNumIndices += n * 3;
		mCommands.back().indexCount += n * 3;
		done += n;
	}
}

void GLRenderer::EmitLineStrip(const GLVertex* v, int count)
{
	if (count < 2) return;
	uint8_t aSlot;
	const int aIndexCount = (count - 1) * 2;
	GLVertex* dst = BeginEmit(GL_LINES, count, aIndexCount, nullptr, aSlot);
	const int aBase = static_cast<int>(dst - mVertices.data());
	for (int i = 0; i < count; ++i)
	{
		dst[i] = v[i];
		SetVertexMeta(dst[i], aSlot, false, 0, 0, GLVertexBlend_Straight);
	}

	uint16_t* idx = mIndices.data() + mNumIndices - aIndexCount;
	for (int i = 0; i < count - 1; ++i)
	{
		idx[0] = static_cast<uint16_t>(aBase + i);
		idx[1] = static_cast<uint16_t>(aBase + i + 1);
		idx += 2;
	}
}
