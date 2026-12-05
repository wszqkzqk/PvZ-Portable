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

#ifndef PVZP_LAWN_SYSTEM_REANIMATIONLAWN_H
#define PVZP_LAWN_SYSTEM_REANIMATIONLAWN_H

#include "../../ConstEnums.h"
#include "../../PvzpLib/PvzpList.h"
#include <array>
#include <memory>
namespace Sexy
{
	class Graphics;
	class MemoryImage;
};
using namespace Sexy;

class LawnApp;
class ReanimCacheImageVariation
{
public:
	SeedType                mSeedType;
	DrawVariation           mDrawVariation;
	MemoryImage*            mImage;
};
typedef PvzpList<ReanimCacheImageVariation> ImageVariationList;

class Reanimation;
class ReanimatorCache
{
public:
	std::array<std::unique_ptr<MemoryImage>, SeedType::NUM_SEED_TYPES> mPlantImages;
	ImageVariationList      mImageVariationList;
	std::array<std::unique_ptr<MemoryImage>, LawnMowerType::NUM_MOWER_TYPES> mLawnMowers;
	std::array<std::unique_ptr<MemoryImage>, ZombieType::NUM_CACHED_ZOMBIE_TYPES> mZombieImages;
	LawnApp*                mApp;

public:
	ReanimatorCache();
	~ReanimatorCache();

	void                    ReanimatorCacheInitialize();
	void                    ReanimatorCacheDispose();
	void                    DrawCachedPlant(Graphics* g, float thePosX, float thePosY, SeedType theSeedType, DrawVariation theDrawVariation);
	void                    DrawCachedMower(Graphics* g, float thePosX, float thePosY, LawnMowerType theMowerType);
	void                    DrawCachedZombie(Graphics* g, float thePosX, float thePosY, ZombieType theZombieType);
	std::unique_ptr<MemoryImage> MakeBlankMemoryImage(int theWidth, int theHeight);
	std::unique_ptr<MemoryImage> MakeCachedPlantFrame(SeedType theSeedType, DrawVariation theDrawVariation);
	std::unique_ptr<MemoryImage> MakeCachedMowerFrame(LawnMowerType theMowerType);
	std::unique_ptr<MemoryImage> MakeCachedZombieFrame(ZombieType theZombieType);
	void         GetPlantImageSize(SeedType theSeedType, int& theOffsetX, int& theOffsetY, int& theWidth, int& theHeight);
	void                    DrawReanimatorFrame(Graphics* g, float thePosX, float thePosY, ReanimationType theReanimationType, const char* theTrackName, DrawVariation theDrawVariation);
	void                    UpdateReanimationForVariation(Reanimation* theReanim, DrawVariation theDrawVariation);
};

#endif
