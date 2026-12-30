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

#ifndef PVZP_LAWN_WIDGET_SEEDCHOOSERSCREEN_H
#define PVZP_LAWN_WIDGET_SEEDCHOOSERSCREEN_H

#include "../../ConstEnums.h"
#include "../../PvzpLib/PvzpCommon.h"
#include "widget/Widget.h"
#include <memory>
using namespace Sexy;

class Board;
class LawnApp;
class GameButton;
class ToolTipWidget;
namespace Sexy
{
class MTRand;
}

class ChosenSeed
{
public:
	int                     mX;
	int                     mY;
	int                     mTimeStartMotion;
	int                     mTimeEndMotion;
	int                     mStartX;
	int                     mStartY;
	int                     mEndX;
	int                     mEndY;
	SeedType                mSeedType;
	ChosenSeedState         mSeedState;
	int                     mSeedIndexInBank;
	bool                    mRefreshing;
	int                     mRefreshCounter;
	SeedType                mImitaterType;
	bool                    mCrazyDavePicked;
};

class SeedChooserScreen : public Widget
{
private:
	enum
	{
		SeedChooserScreen_Start = 100,
		SeedChooserScreen_Random = 101,
		SeedChooserScreen_ViewLawn = 102,
		SeedChooserScreen_Almanac = 103,
		SeedChooserScreen_Menu = 104,
		SeedChooserScreen_Store = 105,
		SeedChooserScreen_Imitater = 106,
		SeedChooserScreen_Page = 107
	};

public:
	std::unique_ptr<GameButton> mStartButton;
	std::unique_ptr<GameButton> mRandomButton;
	std::unique_ptr<GameButton> mViewLawnButton;
	std::unique_ptr<GameButton> mStoreButton;
	std::unique_ptr<GameButton> mAlmanacButton;
	std::unique_ptr<GameButton> mMenuButton;
	std::unique_ptr<GameButton> mImitaterButton;
	std::unique_ptr<GameButton> mPageButton;
	std::unique_ptr<GameButton>	mPrevButton;   // mod
	int                     mPage = 0;         // mod: 0 = original plants, 1 = mod plants
	ChosenSeed              mChosenSeeds[NUM_SEED_TYPES];
	LawnApp*                mApp;
	Board*                  mBoard;
	int                     mNumSeedsToChoose;
	int                     mSeedChooserAge;
	int                     mSeedsInFlight;
	int                     mSeedsInBank;
	std::unique_ptr<ToolTipWidget> mToolTip;
	int                     mToolTipSeed;
	int                     mLastMouseX;
	int                     mLastMouseY;
	SeedChooserState        mChooseState;
	int                     mViewLawnTime;

public:
	SeedChooserScreen();
	~SeedChooserScreen() override;

	static int   PickFromWeightedArrayUsingSpecialRandSeed(PvzpWeightedArray* theArray, int theCount, MTRand& theLevelRNG);
	void                    CrazyDavePickSeeds();
	bool                    Has7Rows();
	static bool             IsChooserSeed(SeedType theSeedType) { return theSeedType < NUM_SEEDS_IN_CHOOSER || theSeedType == SEED_CARAMELPEASHOOTER; }
	static int              GetSeedPage(SeedType theSeedType) { return theSeedType == SEED_CARAMELPEASHOOTER ? 1 : 0; }
	void                    TogglePage();
	bool                    IsOnHiddenPage(const ChosenSeed& theSeed) const { return theSeed.mSeedState == SEED_IN_CHOOSER && GetSeedPage(theSeed.mSeedType) != mPage; }
	void                    MouseWheel(int theDelta) override;
	void                    GetSeedPositionInChooser(int theIndex, int& x, int& y);
	void         GetSeedPositionInBank(int theIndex, int& x, int& y);
	unsigned int SeedNotRecommendedToPick(SeedType theSeedType);
	bool         SeedNotAllowedToPick(SeedType theSeedType);
	bool         SeedNotAllowedDuringTrial(SeedType theSeedType);
	void                    Draw(Graphics* g) override;
	void                    UpdateViewLawn();
	void                    LandFlyingSeed(ChosenSeed& theChosenSeed);
	void                    UpdateCursor();
	void                    Update() override;
	bool         DisplayRepickWarningDialog(const char* theMessage);
	bool                    FlyersAreComming();
	bool                    FlyProtectionCurrentlyPlanted();
	bool                    CheckSeedUpgrade(SeedType theSeedTypeTo, SeedType theSeedTypeFrom);
	void                    OnStartButton();
	void                    PickRandomSeeds();
	virtual void            ButtonDepress(int theId);
	SeedType                SeedHitTest(int x, int y);
	SeedType                FindSeedInBank(int theIndexInBank);
	void         EnableStartButton(bool theEnabled);
	void                    ClickedSeedInBank(ChosenSeed& theChosenSeed);
	void                    ClickedSeedInChooser(ChosenSeed& theChosenSeed);
	void                    ShowToolTip();
	void         RemoveToolTip();
	void         CancelLawnView();
	void                    MouseUp(int x, int y, int theClickCount) override;
	void                    UpdateImitaterButton();
	void                    MouseDown(int x, int y, int theClickCount) override;
	bool         PickedPlantType(SeedType theSeedType);
	void                    CloseSeedChooser();
	void                    KeyDown(KeyCode theKey) override;
	void                    KeyChar(char theChar) override;
	void                    UpdateAfterPurchase();
};

#endif
