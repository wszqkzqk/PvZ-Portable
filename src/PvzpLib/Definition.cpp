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

#include "PvzpCommon.h"
#include "PvzpParticle.h"
#include "Trail.h"
#include <assert.h>
#include <climits>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <format>
#include "PvzpDebug.h"
#include "PvzpLog.h"
#include "Definition.h"
#include "zlib.h"
#include "FileSystem.h"
#include "paklib/PakInterface.h"
#include "misc/PerfTimer.h"
#include "misc/XMLParser.h"
#include "../Resources.h"
#include "Common.h"
#include "Reanimator.h"

constinit const DefSymbol gTrailFlagDefSymbols[] = {
	{ .mSymbolValue = 0, .mSymbolName = "Loops" },                 { .mSymbolValue = -1, .mSymbolName = nullptr }
};
constinit const DefField gTrailDefFields[] = {
	{ .mFieldName = "Image", .mFieldOffset = offsetof(TrailDefinition, mImage), .mFieldType = DefFieldType::DT_IMAGE, .mExtraData = nullptr },
	{ .mFieldName = "MaxPoints", .mFieldOffset = offsetof(TrailDefinition, mMaxPoints), .mFieldType = DefFieldType::DT_INT, .mExtraData = nullptr },
	{ .mFieldName = "MinPointDistance", .mFieldOffset = offsetof(TrailDefinition, mMinPointDistance), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "TrailFlags", .mFieldOffset = offsetof(TrailDefinition, mTrailFlags), .mFieldType = DefFieldType::DT_FLAGS, .mExtraData = gTrailFlagDefSymbols },
	{ .mFieldName = "WidthOverLength", .mFieldOffset = offsetof(TrailDefinition, mWidthOverLength), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "WidthOverTime", .mFieldOffset = offsetof(TrailDefinition, mWidthOverTime), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "AlphaOverLength", .mFieldOffset = offsetof(TrailDefinition, mAlphaOverLength), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "AlphaOverTime", .mFieldOffset = offsetof(TrailDefinition, mAlphaOverTime), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "TrailDuration", .mFieldOffset = offsetof(TrailDefinition, mTrailDuration), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr }
};
constinit const DefMap gTrailDefMap = { .mMapFields = gTrailDefFields, .mDefSize = sizeof(TrailDefinition), .mConstructorFunc = TrailDefinitionConstructor };

constinit const DefSymbol gParticleFlagSymbols[] = {
	{ .mSymbolValue = 0, .mSymbolName = "RandomLaunchSpin" },     { .mSymbolValue = 1, .mSymbolName = "AlignLaunchSpin" },  { .mSymbolValue = 2, .mSymbolName = "AlignToPixel" },     { .mSymbolValue = 4, .mSymbolName = "ParticleLoops" },    { .mSymbolValue = 3, .mSymbolName = "SystemLoops" },
	{ .mSymbolValue = 5, .mSymbolName = "ParticlesDontFollow" },  { .mSymbolValue = 6, .mSymbolName = "RandomStartTime" },  { .mSymbolValue = 7, .mSymbolName = "DieIfOverloaded" },  { .mSymbolValue = 8, .mSymbolName = "Additive" },         { .mSymbolValue = 9, .mSymbolName = "FullScreen" },
	{ .mSymbolValue = 10, .mSymbolName = "SoftwareOnly" },         { .mSymbolValue = 11, .mSymbolName = "HardwareOnly" },     { .mSymbolValue = -1, .mSymbolName = nullptr }
};
constinit const DefSymbol gEmitterTypeSymbols[] = {
	{ .mSymbolValue = 0, .mSymbolName = "Circle" },               { .mSymbolValue = 1, .mSymbolName = "Box" },              { .mSymbolValue = 2, .mSymbolName = "BoxPath" },          { .mSymbolValue = 3, .mSymbolName = "CirclePath" },       { .mSymbolValue = 4, .mSymbolName = "CircleEvenSpacing" },
	{ .mSymbolValue = -1, .mSymbolName = nullptr }
};
constinit const DefSymbol gParticleTypeSymbols[] = {
	{ .mSymbolValue = 1, .mSymbolName = "Friction" },             { .mSymbolValue = 2, .mSymbolName = "Acceleration" },     { .mSymbolValue = 3, .mSymbolName = "Attractor" },        { .mSymbolValue = 4, .mSymbolName = "MaxVelocity" },      { .mSymbolValue = 5, .mSymbolName = "Velocity" },
	{ .mSymbolValue = 6, .mSymbolName = "Position" },             { .mSymbolValue = 7, .mSymbolName = "SystemPosition" },   { .mSymbolValue = 8, .mSymbolName = "GroundConstraint" }, { .mSymbolValue = 9, .mSymbolName = "Shake" },            { .mSymbolValue = 10, .mSymbolName = "Circle" },
	{ .mSymbolValue = 11, .mSymbolName = "Away" },                 { .mSymbolValue = -1, .mSymbolName = nullptr }
};

constinit const DefField gParticleFieldDefFields[] = {
	{ .mFieldName = "FieldType", .mFieldOffset = offsetof(ParticleField, mFieldType), .mFieldType = DefFieldType::DT_ENUM, .mExtraData = gParticleTypeSymbols },
	{ .mFieldName = "x", .mFieldOffset = offsetof(ParticleField, mX), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "y", .mFieldOffset = offsetof(ParticleField, mY), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr },
};
constinit const DefMap gParticleFieldDefMap = { .mMapFields = gParticleFieldDefFields, .mDefSize = sizeof(ParticleField), .mConstructorFunc = ParticleFieldConstructor };

constinit const DefField gEmitterDefFields[] = {
	{ .mFieldName = "Image", .mFieldOffset = offsetof(PvzpEmitterDefinition,mImage), .mFieldType = DefFieldType::DT_IMAGE, .mExtraData = nullptr },
	{ .mFieldName = "ImageRow", .mFieldOffset = offsetof(PvzpEmitterDefinition,mImageRow), .mFieldType = DefFieldType::DT_INT, .mExtraData = nullptr },
	{ .mFieldName = "ImageCol", .mFieldOffset = offsetof(PvzpEmitterDefinition,mImageCol), .mFieldType = DefFieldType::DT_INT, .mExtraData = nullptr },
	{ .mFieldName = "ImageFrames", .mFieldOffset = offsetof(PvzpEmitterDefinition,mImageFrames), .mFieldType = DefFieldType::DT_INT, .mExtraData = nullptr },
	{ .mFieldName = "Animated", .mFieldOffset = offsetof(PvzpEmitterDefinition,mAnimated), .mFieldType = DefFieldType::DT_INT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleFlags", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleFlags), .mFieldType = DefFieldType::DT_FLAGS, .mExtraData = gParticleFlagSymbols },
	{ .mFieldName = "EmitterType", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterType), .mFieldType = DefFieldType::DT_ENUM, .mExtraData = gEmitterTypeSymbols },
	{ .mFieldName = "Name", .mFieldOffset = offsetof(PvzpEmitterDefinition,mName), .mFieldType = DefFieldType::DT_STRING, .mExtraData = nullptr },
	{ .mFieldName = "SystemDuration", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemDuration), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "OnDuration", .mFieldOffset = offsetof(PvzpEmitterDefinition,mOnDuration), .mFieldType = DefFieldType::DT_STRING, .mExtraData = nullptr },
	{ .mFieldName = "CrossFadeDuration", .mFieldOffset = offsetof(PvzpEmitterDefinition,mCrossFadeDuration), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SpawnRate", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSpawnRate), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SpawnMinActive", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSpawnMinActive), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SpawnMaxActive", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSpawnMaxActive), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SpawnMaxLaunched", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSpawnMaxLaunched), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterRadius", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterRadius), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterOffsetX", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterOffsetX), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterOffsetY", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterOffsetY), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterBoxX", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterBoxX), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterBoxY", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterBoxY), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterPath", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterPath), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterSkewX", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterSkewX), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "EmitterSkewY", .mFieldOffset = offsetof(PvzpEmitterDefinition,mEmitterSkewY), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleDuration", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleDuration), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SystemRed", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemRed), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SystemGreen", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemGreen), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SystemBlue", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemBlue), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SystemAlpha", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemAlpha), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "SystemBrightness", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemBrightness), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "LaunchSpeed", .mFieldOffset = offsetof(PvzpEmitterDefinition,mLaunchSpeed), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "LaunchAngle", .mFieldOffset = offsetof(PvzpEmitterDefinition,mLaunchAngle), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "Field", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleFields), .mFieldType = DefFieldType::DT_ARRAY, .mExtraData = &gParticleFieldDefMap },
	{ .mFieldName = "SystemField", .mFieldOffset = offsetof(PvzpEmitterDefinition,mSystemFields), .mFieldType = DefFieldType::DT_ARRAY, .mExtraData = &gParticleFieldDefMap },
	{ .mFieldName = "ParticleRed", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleRed), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleGreen", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleGreen), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleBlue", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleBlue), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleAlpha", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleAlpha), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleBrightness", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleBrightness), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleSpinAngle", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleSpinAngle), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleSpinSpeed", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleSpinSpeed), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleScale", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleScale), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ParticleStretch", .mFieldOffset = offsetof(PvzpEmitterDefinition,mParticleStretch), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "CollisionReflect", .mFieldOffset = offsetof(PvzpEmitterDefinition,mCollisionReflect), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "CollisionSpin", .mFieldOffset = offsetof(PvzpEmitterDefinition,mCollisionSpin), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ClipTop", .mFieldOffset = offsetof(PvzpEmitterDefinition,mClipTop), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ClipBottom", .mFieldOffset = offsetof(PvzpEmitterDefinition,mClipBottom), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ClipLeft", .mFieldOffset = offsetof(PvzpEmitterDefinition,mClipLeft), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ClipRight", .mFieldOffset = offsetof(PvzpEmitterDefinition,mClipRight), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "AnimationRate", .mFieldOffset = offsetof(PvzpEmitterDefinition,mAnimationRate), .mFieldType = DefFieldType::DT_TRACK_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr },
};
constinit const DefMap gEmitterDefMap = { .mMapFields = gEmitterDefFields, .mDefSize = sizeof(PvzpEmitterDefinition), .mConstructorFunc = PvzpEmitterDefinitionConstructor };

constinit const DefField gParticleDefFields[] = {
	{ .mFieldName = "Emitter", .mFieldOffset = offsetof(PvzpParticleDefinition,mEmitterDefs), .mFieldType = DefFieldType::DT_ARRAY, .mExtraData = &gEmitterDefMap },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr }
};
constinit const DefMap gParticleDefMap = { .mMapFields = gParticleDefFields, .mDefSize = sizeof(PvzpParticleDefinition), .mConstructorFunc = PvzpParticleDefinitionConstructor };

constinit const DefField gReanimatorTransformDefFields[] = {
	{ .mFieldName = "x", .mFieldOffset = offsetof(ReanimatorTransform,mTransX), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "y", .mFieldOffset = offsetof(ReanimatorTransform,mTransY), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "kx", .mFieldOffset = offsetof(ReanimatorTransform,mSkewX), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "ky", .mFieldOffset = offsetof(ReanimatorTransform,mSkewY), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "sx", .mFieldOffset = offsetof(ReanimatorTransform,mScaleX), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "sy", .mFieldOffset = offsetof(ReanimatorTransform,mScaleY), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "f", .mFieldOffset = offsetof(ReanimatorTransform,mFrame), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "a", .mFieldOffset = offsetof(ReanimatorTransform,mAlpha), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "i", .mFieldOffset = offsetof(ReanimatorTransform,mImage), .mFieldType = DefFieldType::DT_IMAGE, .mExtraData = nullptr },
	{ .mFieldName = "font", .mFieldOffset = offsetof(ReanimatorTransform,mFont), .mFieldType = DefFieldType::DT_FONT, .mExtraData = nullptr },
	{ .mFieldName = "text", .mFieldOffset = offsetof(ReanimatorTransform,mText), .mFieldType = DefFieldType::DT_STRING, .mExtraData = nullptr },
	{ .mFieldName = "", .mFieldOffset = 0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr }
};
constinit const DefMap gReanimatorTransformDefMap = { .mMapFields = gReanimatorTransformDefFields, .mDefSize = sizeof(ReanimatorTransform), .mConstructorFunc = ReanimatorTransformConstructor };

constinit const DefField gReanimatorTrackDefFields[] = {
	{ .mFieldName = "name", .mFieldOffset = offsetof(ReanimatorTrack,mName), .mFieldType = DefFieldType::DT_STRING, .mExtraData = nullptr },
	{ .mFieldName = "t", .mFieldOffset = offsetof(ReanimatorTrack,mTransforms), .mFieldType = DefFieldType::DT_ARRAY, .mExtraData = &gReanimatorTransformDefMap },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr }
};
constinit const DefMap gReanimatorTrackDefMap = { .mMapFields = gReanimatorTrackDefFields, .mDefSize = sizeof(ReanimatorTrack), .mConstructorFunc = ReanimatorTrackConstructor };

constinit const DefField gReanimatorDefFields[] = {
	{ .mFieldName = "track", .mFieldOffset = offsetof(ReanimatorDefinition,mTracks), .mFieldType = DefFieldType::DT_ARRAY, .mExtraData = &gReanimatorTrackDefMap },
	{ .mFieldName = "fps", .mFieldOffset = offsetof(ReanimatorDefinition,mFPS), .mFieldType = DefFieldType::DT_FLOAT, .mExtraData = nullptr },
	{ .mFieldName = "", .mFieldOffset = 0x0, .mFieldType = DefFieldType::DT_INVALID, .mExtraData = nullptr }
};
constinit const DefMap gReanimatorDefMap = { .mMapFields = gReanimatorDefFields, .mDefSize = sizeof(ReanimatorDefinition), .mConstructorFunc = ReanimatorDefinitionConstructor };

constinit const static DefLoadResPath gDefLoadResPaths[4] = { { .mPrefix = "IMAGE_", .mDirectory = "" }, { .mPrefix = "IMAGE_", .mDirectory = "particles/" }, { .mPrefix = "IMAGE_REANIM_", .mDirectory = "reanim/" }, { .mPrefix = "IMAGE_REANIM_", .mDirectory = "images/" } };

void* ParticleFieldConstructor(void* thePointer)
{
	if (thePointer)
	{
		((ParticleField*)thePointer)->mX.mNodes = nullptr;
		((ParticleField*)thePointer)->mX.mCountNodes = 0;
		((ParticleField*)thePointer)->mY.mNodes = nullptr;
		((ParticleField*)thePointer)->mY.mCountNodes = 0;
		((ParticleField*)thePointer)->mFieldType = ParticleFieldType::FIELD_INVALID;
	}
	return thePointer;
}

void* PvzpEmitterDefinitionConstructor(void* thePointer)
{
	if (thePointer)
	{
		memset(thePointer, 0, sizeof(PvzpEmitterDefinition));
		((PvzpEmitterDefinition*)thePointer)->mImageFrames = 1;
		((PvzpEmitterDefinition*)thePointer)->mEmitterType = EmitterType::EMITTER_BOX;
		((PvzpEmitterDefinition*)thePointer)->mName = "";
		((PvzpEmitterDefinition*)thePointer)->mOnDuration = "";
		((PvzpEmitterDefinition*)thePointer)->mImageRow = 0;
		((PvzpEmitterDefinition*)thePointer)->mImageCol = 0;
		((PvzpEmitterDefinition*)thePointer)->mAnimated = 0;
		((PvzpEmitterDefinition*)thePointer)->mImage = nullptr;
		((PvzpEmitterDefinition*)thePointer)->mParticleFields.count = 0;
	}
	return thePointer;
}

void* PvzpParticleDefinitionConstructor(void* thePointer)
{
	if (thePointer)
	{
		((PvzpParticleDefinition*)thePointer)->mEmitterDefs = nullptr;
		((PvzpParticleDefinition*)thePointer)->mEmitterDefCount = 0;
	}
	return thePointer;
}

void* TrailDefinitionConstructor(void* thePointer)
{
	if (thePointer)
		std::construct_at(static_cast<TrailDefinition*>(thePointer));
	return thePointer;
}

void* ReanimatorTransformConstructor(void* thePointer)
{
	if (thePointer)
	{
		((ReanimatorTransform*)thePointer)->mTransX = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mTransY = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mSkewX = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mSkewY = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mScaleX = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mScaleY = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mFrame = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mAlpha = DEFAULT_FIELD_PLACEHOLDER;
		((ReanimatorTransform*)thePointer)->mImage = nullptr;
		((ReanimatorTransform*)thePointer)->mFont = nullptr;
		((ReanimatorTransform*)thePointer)->mText = "";
	}
	return thePointer;
}

void* ReanimatorTrackConstructor(void* thePointer)
{
	if (thePointer)
	{
		((ReanimatorTrack*)thePointer)->mName = "";
		((ReanimatorTrack*)thePointer)->mTransforms = {nullptr, 0};
	}
	return thePointer;
}

void* ReanimatorDefinitionConstructor(void* thePointer)
{
	if (thePointer)
	{
		((ReanimatorDefinition*)thePointer)->mTracks = {nullptr, 0};
		((ReanimatorDefinition*)thePointer)->mFPS = 12.0f;
		((ReanimatorDefinition*)thePointer)->mReanimAtlas = nullptr;
	}
	return thePointer;
}

unsigned int DefGetSizeString(const char** theValue) {
	return static_cast<unsigned int>(strlen(*theValue) + sizeof(unsigned int));
}

unsigned int DefinitionGetArraySize(DefinitionArrayDef* theValue, const DefMap* theDefMap) {
	unsigned int aResult = theValue->mArrayCount * theDefMap->mDefSize + sizeof(unsigned int);
	for (int i = 0; theValue->mArrayCount > i; ++i) {
		aResult += DefinitionGetDeepSize(theDefMap, (void*)((intptr_t)theValue->mArrayData + i * theDefMap->mDefSize));
	}
	return aResult;
}

unsigned int DefGetSizeFloatTrack(FloatParameterTrack* theValue) {
	return sizeof(FloatParameterTrackNode) * theValue->mCountNodes + sizeof(unsigned int);
}

unsigned int DefGetSizeImage(Image** theValue) {
	std::string aImagePath{};
	if (*theValue)
		PvzpFindImagePath(*theValue, &aImagePath);
	return static_cast<unsigned int>(aImagePath.length() + sizeof(unsigned int));
}

unsigned int DefGetSizeFont(_Font** theValue) {
	std::string aFontPath{};
	if (*theValue)
		PvzpFindFontPath(*theValue, &aFontPath);
	return static_cast<unsigned int>(aFontPath.length() + sizeof(unsigned int));
}

unsigned int DefinitionGetDeepSize(const DefMap* theDefMap, void* theDefinition) {
	unsigned int aResult = 0;
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++) {
		void* aDest = (void*)((intptr_t)theDefinition + aField->mFieldOffset);
		switch (aField->mFieldType) {
		case DefFieldType::DT_STRING:
			aResult += DefGetSizeString((const char**)aDest);
			break;
		case DefFieldType::DT_ARRAY:
			aResult += DefinitionGetArraySize((DefinitionArrayDef*)aDest, (const DefMap*)aField->mExtraData);
			break;
		case DefFieldType::DT_TRACK_FLOAT:
			aResult += DefGetSizeFloatTrack((FloatParameterTrack*)aDest);
			break;
		case DefFieldType::DT_IMAGE:
			aResult += DefGetSizeImage((Image**)aDest);
			break;
		case DefFieldType::DT_FONT:
			aResult += DefGetSizeFont((_Font**)aDest);
			break;
		default:
			continue;
		}
	}

	return aResult;
}

unsigned int DefinitionGetSize(const DefMap* theDefMap, void* theDefinition) {
	return theDefMap->mDefSize + DefinitionGetDeepSize(theDefMap, theDefinition);
}

void* DefinitionAlloc(int theSize)
{
	void* aPtr = operator new[](theSize);
	PVZP_ASSERT(aPtr);
	memset(aPtr, 0, theSize);
	return aPtr;
}

bool DefinitionLoadImage(Image** theImage, const std::string& theName)
{
	if (theName.empty())
	{
		*theImage = nullptr;
		return true;
	}

	Image* anImage = (Image*)gSexyAppBase->mResourceManager->LoadImage(theName);
	if (anImage)
	{
		*theImage = anImage;
		return true;
	}

	for (const DefLoadResPath& aLoadResPath : gDefLoadResPaths)
	{
		size_t aPrefixLen = strlen(aLoadResPath.mPrefix);
		if (aPrefixLen < theName.size())
		{
			std::string aPathToTry = aLoadResPath.mDirectory + theName.substr(aPrefixLen);
			SharedImageRef aImageRef = gSexyAppBase->GetSharedImage(aPathToTry);
			if ((Image*)aImageRef != nullptr)
			{
				PvzpAddImageToMap(&aImageRef, theName);
				PvzpMarkImageForSanding((Image*)aImageRef);
				*theImage = (Image*)aImageRef;
				return true;
			}
		}
	}
	return false;
}

bool DefinitionLoadFont(_Font** theFont, const std::string& theName)
{
	_Font* aFont = gSexyAppBase->mResourceManager->LoadFont(theName);
	*theFont = aFont;
	return aFont != nullptr;
}

bool DefinitionLoadXML(const std::string& theFileName, const DefMap* theDefMap, void* theDefinition)
{
	return DefinitionCompileAndLoad(theFileName, theDefMap, theDefinition);
}

class ByteSpanReader
{
	std::span<const std::byte> mRemaining;

public:
	ByteSpanReader(const void* theData, size_t theSize) noexcept
		: mRemaining(static_cast<const std::byte*>(theData), theSize) {}

	bool Read(void* theDst, size_t theSize) noexcept
	{
		if (theSize > mRemaining.size())
			return false;
		if (theSize > 0)
			std::memcpy(theDst, mRemaining.data(), theSize);
		mRemaining = mRemaining.subspan(theSize);
		return true;
	}

	template <typename T>
	bool Read(T& theValue) noexcept { return Read(&theValue, sizeof(T)); }

	size_t Remaining() const noexcept { return mRemaining.size(); }
};

class ByteSpanWriter
{
	std::span<std::byte> mRemaining;

public:
	ByteSpanWriter(void* theData, size_t theSize) noexcept
		: mRemaining(static_cast<std::byte*>(theData), theSize) {}

	bool Write(const void* theSrc, size_t theSize) noexcept
	{
		if (theSize > mRemaining.size())
			return false;
		if (theSize > 0)
			std::memcpy(mRemaining.data(), theSrc, theSize);
		mRemaining = mRemaining.subspan(theSize);
		return true;
	}

	template <typename T>
	bool Write(const T& theValue) noexcept { return Write(&theValue, sizeof(T)); }
};

static bool DefMapReadFromCache(ByteSpanReader& theReader, const DefMap* theDefMap, void* theDefinition);
static void DefMapWriteToCache(ByteSpanWriter& theWriter, const DefMap* theDefMap, void* theDefinition);

static bool DefReadFromCacheArray(ByteSpanReader& theReader, DefinitionArrayDef* theArray, const DefMap* theDefMap)
{
	int aDefSize;
	if (!theReader.Read(aDefSize) || aDefSize != theDefMap->mDefSize)
	{
		PvzpLogLn("cache has old def: array size");
		return false;
	}
	if (theArray->mArrayCount < 0)
		return false;
	if (theArray->mArrayCount == 0)
		return true;

	const size_t aElemSize = static_cast<size_t>(aDefSize);
	const size_t aCount = static_cast<size_t>(theArray->mArrayCount);
	if (aCount > theReader.Remaining() / aElemSize || aCount > static_cast<size_t>(INT_MAX) / aElemSize)
		return false;

	const size_t aArraySize = aElemSize * aCount;
	theArray->mArrayData = DefinitionAlloc(static_cast<int>(aArraySize));
	theReader.Read(theArray->mArrayData, aArraySize);  // bulk-read the raw data; pointers are fixed below via theDefMap
	for (int i = 0; i < theArray->mArrayCount; i++)
		if (!DefMapReadFromCache(theReader, theDefMap, static_cast<std::byte*>(theArray->mArrayData) + aElemSize * static_cast<size_t>(i)))
			return false;
	return true;
}

static bool DefReadFromCacheFloatTrack(ByteSpanReader& theReader, FloatParameterTrack* theTrack)
{
	int& aCountNodes = theTrack->mCountNodes;
	if (!theReader.Read(aCountNodes) || aCountNodes < 0)
		return false;
	if (aCountNodes > 0)
	{
		if (static_cast<size_t>(aCountNodes) > theReader.Remaining() / sizeof(FloatParameterTrackNode))
			return false;
		auto aPtr = static_cast<FloatParameterTrackNode*>(DefinitionAlloc(aCountNodes * sizeof(FloatParameterTrackNode)));
		theTrack->mNodes = aPtr;
		theReader.Read(aPtr, static_cast<size_t>(aCountNodes) * sizeof(FloatParameterTrackNode));
	}
	return true;
}

static bool ReadCacheLength(ByteSpanReader& theReader, int& theLen)
{
	return theReader.Read(theLen) && theLen >= 0 && static_cast<size_t>(theLen) <= theReader.Remaining();
}

static bool DefReadFromCacheString(ByteSpanReader& theReader, const char** theString)
{
	int aLen;
	if (!ReadCacheLength(theReader, aLen))
		return false;
	if (aLen == 0)
		*theString = "";
	else
	{
		auto aPtr = static_cast<char*>(DefinitionAlloc(aLen + 1));
		*theString = aPtr;
		theReader.Read(aPtr, static_cast<size_t>(aLen));
		aPtr[aLen] = '\0';
	}
	return true;
}

static bool DefReadFromCacheImage(ByteSpanReader& theReader, Image** theImage)
{
	int aLen;
	if (!ReadCacheLength(theReader, aLen))
		return false;
	std::string aImageName(static_cast<size_t>(aLen), '\0');
	theReader.Read(aImageName.data(), static_cast<size_t>(aLen));

	*theImage = nullptr;
	return aImageName.empty() || DefinitionLoadImage(theImage, aImageName);
}

static bool DefReadFromCacheFont(ByteSpanReader& theReader, _Font** theFont)
{
	int aLen;
	if (!ReadCacheLength(theReader, aLen))
		return false;
	std::string aFontName(static_cast<size_t>(aLen), '\0');
	theReader.Read(aFontName.data(), static_cast<size_t>(aLen));

	*theFont = nullptr;
	return aFontName.empty() || DefinitionLoadFont(theFont, aFontName);
}

static bool DefMapReadFromCache(ByteSpanReader& theReader, const DefMap* theDefMap, void* theDefinition)
{
	// Fix up the pointer-typed members of theDefinition
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++)
	{
		bool aSucceed = true;
		void* aDest = static_cast<std::byte*>(theDefinition) + aField->mFieldOffset;
		switch (aField->mFieldType)
		{
		case DefFieldType::DT_STRING:
			aSucceed = DefReadFromCacheString(theReader, (const char**)aDest);
			break;
		case DefFieldType::DT_ARRAY:
			aSucceed = DefReadFromCacheArray(theReader, (DefinitionArrayDef*)aDest, (const DefMap*)aField->mExtraData);
			break;
		case DefFieldType::DT_IMAGE:
			aSucceed = DefReadFromCacheImage(theReader, (Image**)aDest);
			break;
		case DefFieldType::DT_FONT:
			aSucceed = DefReadFromCacheFont(theReader, (_Font**)aDest);
			break;
		case DefFieldType::DT_TRACK_FLOAT:
			aSucceed = DefReadFromCacheFloatTrack(theReader, (FloatParameterTrack*)aDest);
			break;
		default:
			break;
		}

		if (!aSucceed)
			return false;
	}
	return true;
}

static uint32_t DefinitionCalcHashSymbolMap(uint32_t aSchemaHash, const DefSymbol* theSymbolMap)
{
	while (theSymbolMap->mSymbolName != nullptr)
	{
		aSchemaHash = static_cast<uint32_t>(crc32(aSchemaHash, (const Bytef*)theSymbolMap->mSymbolName, static_cast<uInt>(strlen(theSymbolMap->mSymbolName))));
		aSchemaHash = static_cast<uint32_t>(crc32(aSchemaHash, (const Bytef*)&theSymbolMap->mSymbolValue, sizeof(int)));
		theSymbolMap++;
	}
	return aSchemaHash;
}

static uint32_t DefinitionCalcHashDefMap(uint32_t aSchemaHash, const DefMap* theDefMap, PvzpList<const DefMap*>& theProgressMaps)
{
	for (PvzpListNode<const DefMap*>* aNode = theProgressMaps.mHead; aNode != nullptr; aNode = aNode->mNext)
		if (aNode->mValue == theDefMap)
			return aSchemaHash;
	theProgressMaps.AddTail(theDefMap);

	aSchemaHash = static_cast<uint32_t>(crc32(aSchemaHash, (const Bytef*)&theDefMap->mDefSize, sizeof(int)));
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++)
	{
		aSchemaHash = static_cast<uint32_t>(crc32(aSchemaHash, (const Bytef*)&aField->mFieldType, sizeof(DefFieldType)));
		aSchemaHash = static_cast<uint32_t>(crc32(aSchemaHash, (const Bytef*)&aField->mFieldOffset, sizeof(int)));
		switch (aField->mFieldType)
		{
		case DefFieldType::DT_ENUM:
		case DefFieldType::DT_FLAGS:
			aSchemaHash = DefinitionCalcHashSymbolMap(aSchemaHash, (const DefSymbol*)aField->mExtraData);
			break;
		case DefFieldType::DT_ARRAY:
			aSchemaHash = DefinitionCalcHashDefMap(aSchemaHash, (const DefMap*)aField->mExtraData, theProgressMaps);
			break;
		default:
			break;
		}
	}
	return aSchemaHash;
}

static uint32_t DefinitionCalcHash(const DefMap* theDefMap)
{
	// Uninitialised!!
	PvzpList<const DefMap*> aProgressMaps = PvzpList<const DefMap*>();
	const uint32_t aInitialHash = static_cast<uint32_t>(crc32(0L, (Bytef*)Z_NULL, 0)) + 1;
	uint32_t aResult = DefinitionCalcHashDefMap(aInitialHash, theDefMap, aProgressMaps);

	// PvzpList destructor is called upon it going out of scope.
	return aResult;
}

void* DefinitionUncompressCompiledBuffer(void* theCompressedBuffer, size_t theCompressedBufferSize, size_t& theUncompressedSize, const std::string& theCompiledFilePath)
{
	// The first two dwords are a CompressedDefinitionHeader, so the buffer must be at least 8 bytes
	if (theCompressedBufferSize < 8)
	{
		PvzpLogLn("Compile def too small: {}", theCompiledFilePath);
		return nullptr;
	}
	CompressedDefinitionHeader* aHeader = (CompressedDefinitionHeader*)theCompressedBuffer;
	if (aHeader->mCookie != 0xDEADFED4L)
	{
		PvzpLogLn("Compiled fire cookie wrong: {}", theCompiledFilePath);
		return nullptr;
	}

	Bytef* aUncompressedBuffer = (Bytef*)DefinitionAlloc(aHeader->mUncompressedSize);
	Bytef* aSrc = (Bytef*)((intptr_t)theCompressedBuffer + sizeof(CompressedDefinitionHeader));  // the compressed data starts right after the header
	// BuGFIXX!!
	uLongf aUncompressedSizeResult = aHeader->mUncompressedSize;  // out-param receiving the actual uncompressed size
	[[maybe_unused]] int aResult = uncompress(aUncompressedBuffer, &aUncompressedSizeResult, aSrc, theCompressedBufferSize - sizeof(CompressedDefinitionHeader));  // Compiler can't work out that this is used in the Debug build
	PVZP_ASSERT(aResult == Z_OK);
	PVZP_ASSERT(aUncompressedSizeResult == aHeader->mUncompressedSize);
	theUncompressedSize = aHeader->mUncompressedSize;
	return aUncompressedBuffer;
}

std::string DefinitionGetCompiledFilePathFromXMLFilePath(const std::string& theXMLFilePath)
{
	return "compiled/" + theXMLFilePath + ".compiled";
}

static std::string DefinitionGetCompiledCacheFullPath(const std::string& theCompiledFilePath)
{
	std::string aCacheRoot = (sizeof(void*) == 8) ? "cache64/" : "cache32/";
	return GetAppDataPath(aCacheRoot + theCompiledFilePath);
}

static bool DefinitionGetFileModTime(const std::string& theFilePath, std::filesystem::file_time_type& theTime)
{
	std::error_code ec;
	theTime = std::filesystem::last_write_time(Sexy::PathFromU8(theFilePath), ec);
	return !ec;
}

bool DefinitionReadCompiledFile(const std::string& theCompiledFilePath, const DefMap* theDefMap, void* theDefinition)
{
	PerfTimer aTimer;
	aTimer.Start();

	std::string aFullCompiledPath = DefinitionGetCompiledCacheFullPath(theCompiledFilePath);
	std::unique_ptr<FILE, decltype(&fclose)> aFile(Sexy::OpenDiskFile(Sexy::PathFromU8(aFullCompiledPath), "rb"), &fclose);
	if (!aFile)
		aFile.reset(Sexy::OpenResourceFile(theCompiledFilePath, "rb"));	// the working directory is not always the resource folder
	if (!aFile) return false;

	fseek(aFile.get(), 0, SEEK_END);
	const long aFileSize = ftell(aFile.get());
	fseek(aFile.get(), 0, SEEK_SET);
	const size_t aCompressedSize = aFileSize > 0 ? static_cast<size_t>(aFileSize) : 0;
	std::vector<uint8_t> aCompressedBuffer(aCompressedSize);
	if (aCompressedSize < sizeof(CompressedDefinitionHeader) || fread(aCompressedBuffer.data(), 1, aCompressedSize, aFile.get()) != aCompressedSize) {
		PvzpLogLn("Failed to read compiled file: {}", theCompiledFilePath);
		return false;
	}

	size_t aUncompressedSize;
	std::unique_ptr<uint8_t[]> aUncompressedBuffer(
		static_cast<uint8_t*>(DefinitionUncompressCompiledBuffer(aCompressedBuffer.data(), aCompressedSize, aUncompressedSize, theCompiledFilePath)));
	if (!aUncompressedBuffer) return false;

	uint32_t aDefHash = DefinitionCalcHash(theDefMap);  // CRC checked against the stored hash below
	if (aUncompressedSize < theDefMap->mDefSize + sizeof(uint32_t)) {
		PvzpLogLn("Compiled file size too small: {}", theCompiledFilePath);
		return false;
	} // must hold the definition data plus the stored hash


	ByteSpanReader aReader(aUncompressedBuffer.get(), aUncompressedSize);
	uint32_t aCashHash = 0;
	aReader.Read(aCashHash);  // read the stored CRC hash
	if (aCashHash != aDefHash) {
		PvzpLogLn("Compiled file schema wrong: {}", theCompiledFilePath);
		return false;
	} // a hash mismatch means the cached data is stale

	// Bulk-read the raw definition data: non-pointer members are read correctly,
	// while pointer members become wild pointers fixed up by DefMapReadFromCache() below
	aReader.Read(theDefinition, theDefMap->mDefSize);
	// Fix up the wild pointers; the result is returned below
	bool aResult = DefMapReadFromCache(aReader, theDefMap, theDefinition);
	if (aResult && aReader.Remaining() != 0) {
		PvzpLogLn("Compiled file wrong size: {}", theCompiledFilePath);
		return false;
	}
	return aResult;
}

bool IsFileInPakFile(const std::string& theFilePath)
{
	PFilePtr aFile = OpenPakFile(theFilePath.c_str(), "rb");
	return aFile && !aFile->mFP;  // files opened from the pak have no backing file, so mFP is null
}

bool DefinitionIsCompiled(const std::string& theXMLFilePath)
{
	std::string aCompiledFilePath = DefinitionGetCompiledFilePathFromXMLFilePath(theXMLFilePath);
	if (IsFileInPakFile(aCompiledFilePath))
		return true;

	std::string aFullCompiledPath = DefinitionGetCompiledCacheFullPath(aCompiledFilePath);
	std::filesystem::file_time_type aCompiledFileTime{};
	if (!DefinitionGetFileModTime(aFullCompiledPath, aCompiledFileTime))
	{
		if (!DefinitionGetFileModTime(aCompiledFilePath, aCompiledFileTime))
			return false;
	}

	std::filesystem::file_time_type aXMLFileTime{};
	if (!DefinitionGetFileModTime(theXMLFilePath, aXMLFileTime))
	{
		PvzpLogLn("Can't find source file to compile '{}'", theXMLFilePath);
		return false;
	}

	return aXMLFileTime <= aCompiledFileTime;
}

void DefinitionFillWithDefaults(const DefMap* theDefMap, void* theDefinition)
{
	memset(theDefinition, 0, theDefMap->mDefSize);
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++)
		if (aField->mFieldType == DefFieldType::DT_STRING)
			*(const char**)((uintptr_t)theDefinition + aField->mFieldOffset) = "";
}

void DefinitionXmlError(XMLParser* theXmlParser, std::string_view theMessage)
{
	int aLine = theXmlParser->GetCurrentLineNum();
	std::string aFileName = theXmlParser->GetFileName();
	PvzpLogLn("{}({}): XML Definition Error: {}", aFileName, aLine, theMessage);
}

bool DefinitionReadXMLString(XMLParser* theXmlParser, std::string& theValue)
{
	XMLElement aXMLElement;
	if (!theXmlParser->NextElement(&aXMLElement))
	{
		DefinitionXmlError(theXmlParser, "Missing element value");
		return false;
	}
	if (aXMLElement.mType == XMLElement::TYPE_END)
		return true;
	else if (aXMLElement.mType != XMLElement::TYPE_ELEMENT)  // anything else here should be definition content
	{
		DefinitionXmlError(theXmlParser, "unknown element type");
		return false;
	}

	theValue = aXMLElement.mValue;

	if (!theXmlParser->NextElement(&aXMLElement))
	{
		DefinitionXmlError(theXmlParser, "Can't read element end");
		return false;
	}
	if (aXMLElement.mType != XMLElement::TYPE_END)  // an end tag is expected here
	{
		DefinitionXmlError(theXmlParser, "Missing element end");
		return false;
	}
	return true;
}

bool DefSymbolValueFromString(const DefSymbol* theSymbolMap, const char* theName, int* theResultValue)
{
	while (theSymbolMap->mSymbolName != nullptr)
	{
		if (Sexy::StrEqualsIgnoreCase(theName, theSymbolMap->mSymbolName))
		{
			*theResultValue = theSymbolMap->mSymbolValue;
			return true;
		}
		theSymbolMap++;
	}
	return false;
}

bool DefinitionReadIntField(XMLParser* theXmlParser, int* theValue)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (sscanf(aStringValue.c_str(), "%d", theValue) == 1)
		return true;

	DefinitionXmlError(theXmlParser, std::format("Can't parse int value '{}'", aStringValue));
	return false;
}

bool DefinitionReadFloatField(XMLParser* theXmlParser, float* theValue)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (sscanf(aStringValue.c_str(), "%f", theValue) == 1)
		return true;

	DefinitionXmlError(theXmlParser, std::format("Can't parse float value '{}'", aStringValue));
	return false;
}

bool DefinitionReadStringField(XMLParser* theXmlParser, const char** theValue)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (aStringValue.empty())
	{
		*theValue = "";
	}
	else
	{
		char* aPtr = static_cast<char*>(DefinitionAlloc(static_cast<int>(aStringValue.size() + 1)));
		memcpy(aPtr, aStringValue.c_str(), aStringValue.size() + 1);
		*theValue = aPtr;
	}
	return true;
}

bool DefinitionReadEnumField(XMLParser* theXmlParser, int* theValue, const DefSymbol* theSymbolMap)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (DefSymbolValueFromString(theSymbolMap, aStringValue.c_str(), theValue))
		return true;

	DefinitionXmlError(theXmlParser, std::format("Can't parse enum value '{}'", aStringValue));
	return false;
}

bool DefinitionReadVector2Field(XMLParser* theXmlParser, SexyVector2* theValue)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (sscanf(aStringValue.c_str(), "%f %f", &theValue->x, &theValue->y) == 2)
		return true;

	DefinitionXmlError(theXmlParser, std::format("Can't parse vector2 value '{}'", aStringValue));
	return false;
}

bool DefinitionReadArrayField(XMLParser* theXmlParser, DefinitionArrayDef* theArray, const DefField* theField)
{
	const DefMap* aDefMap = (const DefMap*)theField->mExtraData;

	if (theArray->mArrayCount == 0)
	{
		theArray->mArrayCount = 1;
		theArray->mArrayData = DefinitionAlloc(aDefMap->mDefSize);
	}
	else
	{
		// Grow when the existing element count is a power of two
		// TODO Potential error with the bracketing for the &
		if (theArray->mArrayCount >= 1 && (theArray->mArrayCount == 1 || ((theArray->mArrayCount & (theArray->mArrayCount - 1)) == 0)))
		{
			void* anOldData = theArray->mArrayData;
			theArray->mArrayData = DefinitionAlloc(2 * theArray->mArrayCount * aDefMap->mDefSize);
			memcpy(theArray->mArrayData, anOldData, theArray->mArrayCount * aDefMap->mDefSize);
			delete[] (char *)anOldData;
		}
		theArray->mArrayCount++;
	}

	if (DefinitionLoadMap(theXmlParser, aDefMap, (unsigned char*)theArray->mArrayData + aDefMap->mDefSize * (theArray->mArrayCount - 1)))
		return true;

	DefinitionXmlError(theXmlParser, "failed to read sub def");
	return false;
}

/*
Float Track Field EBNF:
    <test>     ::= <trackdef> ("\n"+ <trackdef>?)*
    <trackdef> ::= <node> (" " <node>)*
    <node>     ::= <norange> | <range>
    <norange>  ::= <float> ("," <float>)? (" " <curve>)?
    <range>    ::= "[" (<float> | <float> (" " <curve>)? " " <float>) "]" ("," <float>)?
    <curve>    ::= "Bounce" | "EaseIn" | "EaseInOutWeak" | "EaseOut" | "FastInOutWeak"
    <float>    ::= "-"? (<natural> ("." <natural>?)? | ("." <natural>))
    <natural>  ::= <digit>+
    <digit>    ::= [0-9]
*/

/*
struct PvzpCurveStringMap {
    char *mString;
    PvzpCurves mCurveType;
};

const PvzpCurveStringMap PvzpCurveStrings[] = {
    {(char *)"Bounce",        PvzpCurves::CURVE_BOUNCE},
    {(char *)"FastInOutWeak", PvzpCurves::CURVE_FAST_IN_OUT_WEAK},
    {(char *)"EaseInOutWeak", PvzpCurves::CURVE_EASE_IN_OUT_WEAK},
    {(char *)"EaseOut",       PvzpCurves::CURVE_EASE_OUT},
    {(char *)"EaseIn",        PvzpCurves::CURVE_EASE_IN},
};
*/

constinit const DefSymbol gDefTrackEaseSymbols[] = {
	{ .mSymbolValue = PvzpCurves::CURVE_EASE_IN_OUT_WEAK,   .mSymbolName = "EaseInOutWeak" },
	{ .mSymbolValue = PvzpCurves::CURVE_FAST_IN_OUT_WEAK,   .mSymbolName = "FastInOutWeak" },
	{ .mSymbolValue = PvzpCurves::CURVE_EASE_IN_OUT,        .mSymbolName = "EaseInOut" },
	{ .mSymbolValue = PvzpCurves::CURVE_FAST_IN_OUT,        .mSymbolName = "FastInOut" },
	{ .mSymbolValue = PvzpCurves::CURVE_EASE_IN,            .mSymbolName = "EaseIn" },
	{ .mSymbolValue = PvzpCurves::CURVE_EASE_OUT,           .mSymbolName = "EaseOut" },
	{ .mSymbolValue = PvzpCurves::CURVE_EASE_SIN_WAVE,      .mSymbolName = "EaseSinWave" },
	{ .mSymbolValue = PvzpCurves::CURVE_BOUNCE_FAST_MIDDLE, .mSymbolName = "BounceFastMiddle" },
	{ .mSymbolValue = PvzpCurves::CURVE_BOUNCE_SLOW_MIDDLE, .mSymbolName = "BounceSlowMiddle" },
	{ .mSymbolValue = PvzpCurves::CURVE_BOUNCE,             .mSymbolName = "Bounce" },
	{ .mSymbolValue = PvzpCurves::CURVE_SIN_WAVE,           .mSymbolName = "SinWave" },
	{ .mSymbolValue = PvzpCurves::CURVE_LINEAR,             .mSymbolName = "Linear" },
};

bool DefinitionReadFloatTrackField(XMLParser* theXmlParser, FloatParameterTrack* theTrack)
{
	std::string aStringValue;

	if (!DefinitionReadXMLString(theXmlParser, aStringValue)) return false;

	float aValue = 0;
	int aLen = 0;

	const char *aStringChars = aStringValue.c_str();
	size_t anIdx = 0;

	theTrack->mCountNodes = 0;

	std::vector<FloatParameterTrackNode> aFloatTrackVec = std::vector<FloatParameterTrackNode>();
	FloatParameterTrackNode aTrackNode = FloatParameterTrackNode();
	while(true) {
		if (anIdx >= aStringValue.length()) {
			return false;
		}
		if (aStringChars[anIdx] == '\0') goto _m_break; // No empty strings allowed

		aTrackNode.mTime = -1;
		aTrackNode.mCurveType = PvzpCurves::CURVE_LINEAR;
		aTrackNode.mDistribution = PvzpCurves::CURVE_LINEAR;

		if (aStringChars[anIdx] == '[') {
			// <range>
			anIdx++;
			if (sscanf(aStringChars + anIdx, "%f%n", &aValue, &aLen) != 1) return false; // mLowValue
			anIdx += aLen;
			aTrackNode.mLowValue = aValue;
			aTrackNode.mHighValue = aValue;
			if (aStringChars[anIdx] != ']') {
				anIdx++; // space (' ')
				// <curve>
				for (size_t i = 0; i < sizeof(gDefTrackEaseSymbols)/sizeof(gDefTrackEaseSymbols[0]); ++i) {
					size_t aStrLen = strlen(gDefTrackEaseSymbols[i].mSymbolName);
					if (strncmp(gDefTrackEaseSymbols[i].mSymbolName, aStringChars + anIdx, aStrLen) == 0) // could be the distribution?
					{
						aTrackNode.mDistribution = (PvzpCurves)gDefTrackEaseSymbols[i].mSymbolValue;
						anIdx += aStrLen + 1; // Accounts for space (' '), expressions never end with a curve
						break;
					}
				}
				switch(sscanf(aStringChars + anIdx, "%f%n", &aValue, &aLen)) // mHighValue
				{
				case 1: // Float read successfully
					anIdx += aLen;
					aTrackNode.mHighValue = aValue;
					break;
				case 0: // No float to read just continue
					break;
				default: // Something bad happened, panic!
					return false;
				}
			}
			if (aStringChars[anIdx] != ']') return false; // Invalid format
			anIdx++;
			if (aStringChars[anIdx] == '\0') goto _m_break; // Done!

			if (aStringChars[anIdx] == ',') {
				anIdx++;
				if (sscanf(aStringChars + anIdx, "%f%n", &aValue, &aLen) != 1) return false; // mTime
				anIdx += aLen;
				aTrackNode.mTime = aValue * 0.01;
			}
			if (aStringChars[anIdx] == '\0') goto _m_break; // Done!
			anIdx++;
		} else {
			// <norange>
			if (sscanf(aStringChars + anIdx, "%f%n", &aValue, &aLen) != 1) return false; // mLow/HighValue
			anIdx += aLen;
			aTrackNode.mLowValue = aValue;
			aTrackNode.mHighValue = aValue;

			if (aStringChars[anIdx] == '\0') goto _m_break; // Done!

			if (aStringChars[anIdx] == ',') {
				anIdx++;
				if (sscanf(aStringChars + anIdx, "%f%n", &aValue, &aLen) != 1) return false; // mTime
				anIdx += aLen;
				aTrackNode.mTime = aValue * 0.01;
			}
			if (aStringChars[anIdx] == '\0') goto _m_break; // Done!
			anIdx++;
			// <curve>
			for (size_t i = 0; i < sizeof(gDefTrackEaseSymbols)/sizeof(gDefTrackEaseSymbols[0]); ++i) {
				size_t aStrLen = strlen(gDefTrackEaseSymbols[i].mSymbolName);
				if (strncmp(gDefTrackEaseSymbols[i].mSymbolName, aStringChars + anIdx, aStrLen) == 0) // mCurveType
				{
					aTrackNode.mCurveType = (PvzpCurves)gDefTrackEaseSymbols[i].mSymbolValue;
					anIdx += aStrLen;
					if (aStringChars[anIdx] == '\0') goto _m_break; // Done!
					anIdx++;
					break;
				}
			}
		}

		aFloatTrackVec.push_back(aTrackNode);
	}
	_m_break:
	aFloatTrackVec.push_back(aTrackNode);

	// Search forward for a timestamp:
	size_t aBaseIdx = 0;
	anIdx = 0;
	float high = 0.0;
	float low = 0.0;
	do {
		for(anIdx = aBaseIdx; anIdx < aFloatTrackVec.size(); ++anIdx) {
			if (aFloatTrackVec[anIdx].mTime >= 0.0){
				// Found a timestamp!
				high = aFloatTrackVec[anIdx].mTime;
				goto _m_found; // Since we break out anIdx isn't incremented.
			}
		}
		// Didn't find another value, we're finished.
		// Since we did break, anIdx == aFloatTrackVec.size(), which means final value is set
		high = 1.0;
	_m_found:
		// Going backwards set previous timestamps
		for(size_t i = aBaseIdx; i < anIdx; ++i) { // Iterate up to anIdx - 1
			float interp;
			if (((anIdx - 1) - aBaseIdx) != 0) interp = ((float)(i - aBaseIdx))/((float)((anIdx - 1) - aBaseIdx));
			else if (aBaseIdx == 0) interp = 0.0;
			else interp = 1.0;
			aFloatTrackVec[i].mTime = high*interp + low*(1 - interp);
		}
		// Start again
		aBaseIdx = anIdx + 1;
		low = high;
	} while (aBaseIdx < aFloatTrackVec.size());


	/*
    PvzpLogLn("{} | {}", aStringChars, aFloatTrackVec.size());
    for (auto &i : aFloatTrackVec) {
        PvzpLogLn("{:f}", i.mTime);
    }
    */

	size_t alloc_size = aFloatTrackVec.size() * sizeof(FloatParameterTrackNode);
	theTrack->mNodes = (FloatParameterTrackNode*)DefinitionAlloc(static_cast<int>(alloc_size));
	if (!theTrack->mNodes) return false;

	::memcpy(theTrack->mNodes, aFloatTrackVec.data(), alloc_size);
	theTrack->mCountNodes = static_cast<int32_t>(aFloatTrackVec.size());

	return true;
}

bool DefinitionReadFlagField(XMLParser* theXmlParser, const std::string& theElementName, uint32_t* theResultValue, const DefSymbol* theSymbolMap)
{
	int aValue;
	if (!DefSymbolValueFromString(theSymbolMap, theElementName.c_str(), &aValue))
		return false;

	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	float aFlag; // This was obviously a bug, the casting is wrong, although amusingly it just woks since it's just a bit
	if (sscanf(aStringValue.c_str(), "%f", &aFlag) != 1)
	{
		DefinitionXmlError(theXmlParser, std::format("Can't parse int value '{}'", aStringValue));
		return false;
	}

	// Still I'll let the compiler work out the optimisation
	int aFlag_int = aFlag;

	if (theResultValue) {
		if (aFlag_int)
		{
			*theResultValue |= 1 << aValue;
		}
		else
		{
			*theResultValue &= ~(1 << aValue);
		}
	}

	return true;
}

bool DefinitionReadImageField(XMLParser* theXmlParser, Image** theImage)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (DefinitionLoadImage(theImage, aStringValue))
		return true;

	std::string aMessage = std::format("Failed to find image '{}' in {}", aStringValue, theXmlParser->GetFileName());
	PvzpErrorMessageBox(aMessage, "Missing image");

	return false;
}

bool DefinitionReadFontField(XMLParser* theXmlParser, _Font** theFont)
{
	std::string aStringValue;
	if (!DefinitionReadXMLString(theXmlParser, aStringValue))
		return false;

	if (DefinitionLoadFont(theFont, aStringValue))
		return true;

	std::string aMessage = std::format("Failed to find font '{}' in {}", aStringValue, theXmlParser->GetFileName());
	PvzpErrorMessageBox(aMessage, "Missing font");

	return false;
}

bool DefinitionReadField(XMLParser* theXmlParser, const DefMap* theDefMap, void* theDefinition, bool* theDone)
{
	if (theXmlParser->HasFailed())
		return false;

	XMLElement aXMLElement = XMLElement();
	if (!theXmlParser->NextElement(&aXMLElement) || aXMLElement.mType == XMLElement::TYPE_END)
	{
		*theDone = true;
		return true;
	}
	if (aXMLElement.mType != XMLElement::TYPE_START)  // a start tag is expected here; the content is read by the field readers
	{
		DefinitionXmlError(theXmlParser, "Missing element start");
		return false;
	}

	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++)
	{
		void* pVar = (void*)((uintptr_t)theDefinition + aField->mFieldOffset);
		// Missing pvar field for some reason!
		if (aField->mFieldType == DefFieldType::DT_FLAGS && DefinitionReadFlagField(theXmlParser, aXMLElement.mValue, (uint32_t*)pVar, (const DefSymbol*)aField->mExtraData))
			return true;

		if (Sexy::StrEqualsIgnoreCase(aXMLElement.mValue, aField->mFieldName))
		{
			bool aSuccess;
			switch (aField->mFieldType)
			{
			case DefFieldType::DT_INT:
				aSuccess = DefinitionReadIntField(theXmlParser, (int*)pVar);
				break;
			case DefFieldType::DT_FLOAT:
				aSuccess = DefinitionReadFloatField(theXmlParser, (float*)pVar);
				break;
			case DefFieldType::DT_STRING:
				aSuccess = DefinitionReadStringField(theXmlParser, (const char**)pVar);
				break;
			case DefFieldType::DT_ENUM:
				aSuccess = DefinitionReadEnumField(theXmlParser, (int*)pVar, (const DefSymbol*)aField->mExtraData);
				break;
			case DefFieldType::DT_VECTOR2:
				aSuccess = DefinitionReadVector2Field(theXmlParser, (SexyVector2*)pVar);
				break;
			case DefFieldType::DT_ARRAY:
				aSuccess = DefinitionReadArrayField(theXmlParser, (DefinitionArrayDef*)pVar, aField);
				break;
			case DefFieldType::DT_TRACK_FLOAT:
				aSuccess = DefinitionReadFloatTrackField(theXmlParser, (FloatParameterTrack*)pVar);
				break;
			case DefFieldType::DT_IMAGE:
				aSuccess = DefinitionReadImageField(theXmlParser, (Image**)pVar);
				break;
			case DefFieldType::DT_FONT:
				aSuccess = DefinitionReadFontField(theXmlParser, (_Font**)pVar);
				break;
			default:
				aSuccess = false;
				PVZP_ASSERT(false);
				break;
			}
			if (aSuccess)
				return true;

			DefinitionXmlError(theXmlParser, std::format("Failed to read '{}' field", aXMLElement.mValue));
			return false;
		}
	}
	DefinitionXmlError(theXmlParser, std::format("Ignoring unknown element '{}'", aXMLElement.mValue));
	return false;
}

bool DefinitionLoadMap(XMLParser* theXmlParser, const DefMap* theDefMap, void* theDefinition)
{
	if (theDefMap->mConstructorFunc)
		theDefMap->mConstructorFunc(theDefinition);
	else
		DefinitionFillWithDefaults(theDefMap, theDefinition);

	bool aDone = false;
	while (!aDone)
		if (!DefinitionReadField(theXmlParser, theDefMap, theDefinition, &aDone))
			return false;
	return true;
}

static void DefWriteToCacheString(ByteSpanWriter& theWriter, const char** theValue) {
	uint32_t aStringSize = static_cast<uint32_t>(strlen(*theValue));
	theWriter.Write(aStringSize);
	if (aStringSize > 0)
		theWriter.Write(*theValue, aStringSize);
}

static void DefWriteToCacheArray(ByteSpanWriter& theWriter, DefinitionArrayDef* theValue, const DefMap* theDefMap) {
	uint32_t aDefSize = static_cast<uint32_t>(theDefMap->mDefSize);
	theWriter.Write(aDefSize);
	theWriter.Write(theValue->mArrayData, static_cast<size_t>(aDefSize) * theValue->mArrayCount);
	for (int i = 0; i < theValue->mArrayCount; ++i)
		DefMapWriteToCache(theWriter, theDefMap, static_cast<std::byte*>(theValue->mArrayData) + i * theDefMap->mDefSize);
}

static void DefWriteToCacheFloatTrack(ByteSpanWriter& theWriter, FloatParameterTrack* theValue) {
	uint32_t aCountNodes = static_cast<uint32_t>(theValue->mCountNodes);
	theWriter.Write(aCountNodes);
	if (aCountNodes > 0)
		theWriter.Write(theValue->mNodes, static_cast<size_t>(aCountNodes) * sizeof(FloatParameterTrackNode));
}

static void DefWriteToCacheImage(ByteSpanWriter& theWriter, Image** theValue) {
	std::string aImageName{};
	if (*theValue)
		PvzpFindImagePath(*theValue, &aImageName);

	uint32_t aImageSize = static_cast<uint32_t>(aImageName.length());
	theWriter.Write(aImageSize);
	if (aImageSize > 0)
		theWriter.Write(aImageName.data(), aImageSize);
}

static void DefWriteToCacheFont(ByteSpanWriter& theWriter, _Font** theValue) {
	std::string aFontName{};
	if (*theValue) {
		PvzpFindFontPath(*theValue, &aFontName);
	}

	uint32_t aFontSize = static_cast<uint32_t>(aFontName.length());
	theWriter.Write(aFontSize);
	if (aFontSize > 0)
		theWriter.Write(aFontName.data(), aFontSize);
}

static void DefMapWriteToCache(ByteSpanWriter& theWriter, const DefMap* theDefMap, void* theDefinition) {
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++) {
		void* aDest = static_cast<std::byte*>(theDefinition) + aField->mFieldOffset;
		switch (aField->mFieldType) {
		case DefFieldType::DT_STRING:
			DefWriteToCacheString(theWriter, (const char**)aDest);
			break;
		case DefFieldType::DT_ARRAY:
			DefWriteToCacheArray(theWriter, (DefinitionArrayDef*)aDest, (const DefMap*)aField->mExtraData);
			break;
		case DefFieldType::DT_TRACK_FLOAT:
			DefWriteToCacheFloatTrack(theWriter, (FloatParameterTrack*)aDest);
			break;
		case DefFieldType::DT_IMAGE:
			DefWriteToCacheImage(theWriter, (Image**)aDest);
			break;
		case DefFieldType::DT_FONT:
			DefWriteToCacheFont(theWriter, (_Font**)aDest);
			break;
		default:
			break;
		}
	}
}

void* DefinitionCompressCompiledBuffer(void* theBuffer, unsigned int theBufferSize, unsigned int* theResultSize) {
	uLongf aCompressedSize = compressBound(theBufferSize);
	auto aCompressedBuffer = (CompressedDefinitionHeader*)DefinitionAlloc(static_cast<int>(aCompressedSize + sizeof(CompressedDefinitionHeader)));
	compress((Bytef*)((uintptr_t)aCompressedBuffer + sizeof(CompressedDefinitionHeader)), &aCompressedSize, (Bytef*)theBuffer, theBufferSize);
	aCompressedBuffer->mCookie = 0xDEADFED4;
	aCompressedBuffer->mUncompressedSize = theBufferSize;
	*theResultSize = static_cast<unsigned int>(aCompressedSize + sizeof(CompressedDefinitionHeader));
	return aCompressedBuffer;
}

bool DefinitionWriteCompiledFile(const std::string& theCompiledFilePath, const DefMap* theDefMap, void* theDefinition) {
	unsigned int aCompressedSize = 0;
	uint32_t aDefSize = DefinitionGetSize(theDefMap, theDefinition) + sizeof(uint32_t);
	std::vector<uint8_t> aDefBasePtr(aDefSize);
	uint32_t aDefHash = DefinitionCalcHash(theDefMap);

	ByteSpanWriter aWriter(aDefBasePtr.data(), aDefBasePtr.size());
	aWriter.Write(aDefHash);
	aWriter.Write(theDefinition, theDefMap->mDefSize);
	DefMapWriteToCache(aWriter, theDefMap, theDefinition);
	std::unique_ptr<uint8_t[]> aCompressedDef(
		static_cast<uint8_t*>(DefinitionCompressCompiledBuffer(aDefBasePtr.data(), aDefSize, &aCompressedSize)));

	std::string aFullCompiledPath = DefinitionGetCompiledCacheFullPath(theCompiledFilePath);
	return Sexy::WriteDiskFile(Sexy::PathFromU8(aFullCompiledPath), aCompressedDef.get(), aCompressedSize);
}

bool DefinitionCompileFile(const std::string& theXMLFilePath, const std::string& theCompiledFilePath, const DefMap* theDefMap, void* theDefinition)
{
	XMLParser aXMLParser = XMLParser();
	if (!aXMLParser.OpenFile(theXMLFilePath))
	{
		PvzpLogLn("XML file not found: {}", theXMLFilePath);
		return false;
	}
	else if (!DefinitionLoadMap(&aXMLParser, theDefMap, theDefinition))
		return false;

	return DefinitionWriteCompiledFile(theCompiledFilePath, theDefMap, theDefinition);
}

bool DefinitionCompileAndLoad(const std::string& theXMLFilePath, const DefMap* theDefMap, void* theDefinition)
{
#ifdef PVZP_DEBUG
	const bool aRequireCompiledUpToDate = true;
#else
	const bool aRequireCompiledUpToDate = false;
#endif

	std::string aCompiledFilePath = DefinitionGetCompiledFilePathFromXMLFilePath(theXMLFilePath);

	const bool aShouldTryCompiled = !aRequireCompiledUpToDate || DefinitionIsCompiled(theXMLFilePath);
	if (aShouldTryCompiled && DefinitionReadCompiledFile(aCompiledFilePath, theDefMap, theDefinition))
	{
		return true;
	}

	PerfTimer aTimer;
	aTimer.Start();
	bool aResult = DefinitionCompileFile(theXMLFilePath, aCompiledFilePath, theDefMap, theDefinition);
	PvzpLogLn("compile {} ms:'{}'", (int)aTimer.GetDuration(), aCompiledFilePath);
	if (aResult)
		return true;

#ifndef PVZP_DEBUG
	PvzpErrorMessageBox(std::format("missing resource {}", aCompiledFilePath), "Error");
	exit(0);
#endif
	return false;
}

void FloatTrackSetDefault(FloatParameterTrack& theTrack, float theValue)
{
	if (theTrack.mNodes == nullptr && theValue != 0.0f)
	{
		theTrack.mCountNodes = 1;
		FloatParameterTrackNode* aNode = (FloatParameterTrackNode*)DefinitionAlloc(sizeof(FloatParameterTrackNode));
		theTrack.mNodes = aNode;
		aNode->mTime = 0.0f;
		aNode->mLowValue = theValue;
		aNode->mHighValue = theValue;
		aNode->mCurveType = PvzpCurves::CURVE_CONSTANT;
		aNode->mDistribution = PvzpCurves::CURVE_LINEAR;
	} else if (theTrack.mNodes == nullptr) {
		theTrack.mCountNodes = 0;
	}
}

bool FloatTrackIsConstantZero(FloatParameterTrack& theTrack)
{
	return theTrack.mCountNodes == 0 || (theTrack.mCountNodes == 1 && theTrack.mNodes[0].mLowValue == 0.0f && theTrack.mNodes[0].mHighValue == 0.0f);
}

void DefinitionFreeArrayField(DefinitionArrayDef* theArray, const DefMap* theDefMap)
{
	for (int i = 0; i < theArray->mArrayCount; i++)
		DefinitionFreeMap(theDefMap, (void*)((intptr_t)theArray->mArrayData + theDefMap->mDefSize * i));  // the last argument is pData[i]
	delete[] (char *)theArray->mArrayData;
	theArray->mArrayData = nullptr;
	theArray->mArrayCount = 0;
}

void DefinitionFreeMap(const DefMap* theDefMap, void* theDefinition)
{
	for (const DefField* aField = theDefMap->mMapFields; *aField->mFieldName != '\0'; aField++)
	{
		void* aVar = (void*)((intptr_t)theDefinition + aField->mFieldOffset);
		switch (aField->mFieldType)
		{
		case DefFieldType::DT_STRING:
		{
			const char* aString = *(const char**)aVar;
			if (aString != nullptr && *aString != '\0')
				delete[] aString;
			*(const char**)aVar = nullptr;
			break;
		}
		case DefFieldType::DT_ARRAY:
			DefinitionFreeArrayField((DefinitionArrayDef*)aVar, (const DefMap*)aField->mExtraData);
			break;
		case DefFieldType::DT_TRACK_FLOAT:
			if (((FloatParameterTrack*)aVar)->mCountNodes != 0)
				delete[]((FloatParameterTrack*)aVar)->mNodes;
			((FloatParameterTrack*)aVar)->mNodes = nullptr;
			((FloatParameterTrack*)aVar)->mCountNodes = 0;
			break;
		default:
			break;
		}
	}
}
