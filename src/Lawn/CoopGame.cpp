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

// Co-op: turns local input into commands for the relay and carries out the commands every player receives.
#include "Board.h"
#include "Coin.h"
#include "CursorObject.h"
#include "CutScene.h"
#include "Plant.h"
#include "SeedPacket.h"
#include "Zombie.h"
#include "Widget/GameButton.h"
#include "Widget/SeedChooserScreen.h"
#include "../LawnApp.h"
#include "../Resources.h"
#include "../Net/NetSession.h"
#include "../PvzpLib/PvzpDebug.h"
#include "../PvzpLib/PvzpFoley.h"
#include "../PvzpLib/PvzpLog.h"
#include "graphics/Font.h"
#include "graphics/GLInterface.h"
#include "graphics/Graphics.h"
#include "widget/WidgetManager.h"
#include <algorithm>
#include <bit>
#include <SDL3/SDL.h>

using Net::Command;
using Net::Writer;

static const Color gPlayerColors[] = {
	Color(255, 236, 80), Color(110, 220, 255), Color(255, 140, 200), Color(150, 255, 120),
	Color(255, 170, 80), Color(200, 160, 255), Color(255, 110, 100), Color(230, 230, 230)
};

static const Color& PlayerColor(int thePlayer)
{
	return gPlayerColors[static_cast<size_t>(thePlayer) % std::size(gPlayerColors)];
}

void Board::CoopSendPlant(int theGridX, int theGridY)
{
	const int aBankIndex = mCursorObject->mSeedBankIndex;
	mApp->mNetSession->SendCommand(Writer().U8(static_cast<int>(Command::Plant)).U8(theGridX).U8(theGridY)
		.U8(static_cast<int>(mCursorObject->mType)).U8(static_cast<int>(mCursorObject->mImitaterType)).U8(aBankIndex));
	mCoopPendingPlants.push_back({ theGridX, theGridY, mCursorObject->mType, mCursorObject->mImitaterType, SDL_GetTicks() });
	const SeedType aPlantingType = GetSeedTypeInCursor();
	mApp->PlayFoley(IsPoolSquare(theGridX, theGridY) && !Plant::IsFlying(aPlantingType) ? FoleyType::FOLEY_PLANT_WATER : FoleyType::FOLEY_PLANT);
	ClearCursor();	// the packet stays dark until the command comes back
}

// Shown from the click until the command comes back, so that planting feels immediate
void Board::CoopDrawPendingPlant(Graphics* g, const CoopPendingPlant& thePlant)
{
	const SeedType aPlantingType = thePlant.mType == SeedType::SEED_IMITATER ? thePlant.mImitaterType : thePlant.mType;
	Graphics aPlantGraphics(*g);
	aPlantGraphics.Translate(GridToPixelX(thePlant.mGridX, thePlant.mGridY), GridToPixelY(thePlant.mGridX, thePlant.mGridY));
	Plant::DrawSeedType(&aPlantGraphics, thePlant.mType, thePlant.mImitaterType, DrawVariation::VARIATION_NORMAL, 0.0f,
		PlantDrawHeightOffset(this, nullptr, aPlantingType, thePlant.mGridX, thePlant.mGridY));
}

int Board::CoopPendingCost()
{
	int aCost = 0;
	for (const CoopPendingPlant& aPlant : mCoopPendingPlants)
		aCost += GetCurrentPlantCost(aPlant.mType == SeedType::SEED_IMITATER ? aPlant.mImitaterType : aPlant.mType, SeedType::SEED_NONE);
	return aCost;
}

void Board::CoopExecute(int thePlayer, const std::vector<uint8_t>& theCommand)
{
	Net::Reader aReader(theCommand.data(), theCommand.size());
	const Command aCommand = static_cast<Command>(aReader.U8());
	const bool aIsMine = thePlayer == mApp->mNetSession->mPlayerId;

	if (thePlayer == Net::SERVER_PLAYER)
	{
		const int aSubject = aReader.U8();
		if (aCommand == Command::PlayerJoined)
		{
			// someone who joins after the seeds were chosen starts with those of the first player
			if (!mCoopPlayers.empty() && !mCutScene->mSeedChoosing)
			{
				mCoopPlayers[aSubject].mSeeds = mCoopPlayers.begin()->second.mSeeds;
				CoopDealCards(mCoopPlayers[aSubject]);
				if (aSubject == mApp->mNetSession->mPlayerId)
					CoopApplySeeds();
			}
			mCoopPlayers[aSubject].mReady = false;
		}
		else if (aCommand == Command::PlayerLeft)
		{
			mCoopPlayers.erase(aSubject);
			CoopCheckReady();
		}
		return;
	}

	if (aCommand == Command::Ready)
	{
		if (!mCoopPlayers.contains(thePlayer) || !mCutScene->mSeedChoosing)
			return;
		CoopPlayer& aPlayer = mCoopPlayers[thePlayer];
		aPlayer.mSeeds.clear();
		for (int i = std::min(aReader.U8(), SEEDBANK_MAX); i > 0; i--)
		{
			const SeedType aType = static_cast<SeedType>(aReader.U8());
			const int anImitated = aReader.U8();
			if (aType < SeedType::SEED_PEASHOOTER || aType >= SeedType::NUM_SEEDS_IN_CHOOSER)
				return;
			aPlayer.mSeeds.emplace_back(aType, anImitated < SeedType::NUM_SEEDS_IN_CHOOSER ? static_cast<SeedType>(anImitated) : SeedType::SEED_NONE);
		}
		aPlayer.mReady = aReader.mOk;
		CoopCheckReady();
		return;
	}

	if (mApp->mGameScene != GameScenes::SCENE_PLAYING)
		return;

	switch (aCommand)
	{
	case Command::Plant:
	{
		const int aGridX = aReader.U8();
		const int aGridY = aReader.U8();
		const SeedType aType = static_cast<SeedType>(aReader.U8());
		const int anImitated = aReader.U8();
		const int aBankIndex = aReader.U8();
		if (!aReader.mOk || aGridX >= MAX_GRID_SIZE_X || aGridY >= GridRows() || aType >= SeedType::NUM_SEEDS_IN_CHOOSER ||
			(aType == SeedType::SEED_IMITATER && anImitated >= SeedType::SEED_IMITATER))
			return;
		const SeedType anImitaterType = anImitated < SeedType::NUM_SEEDS_IN_CHOOSER ? static_cast<SeedType>(anImitated) : SeedType::SEED_NONE;
		const SeedType aPlantingType = aType == SeedType::SEED_IMITATER ? anImitaterType : aType;

		bool aWasShown = false;
		if (aIsMine)
		{
			const auto aPending = std::find_if(mCoopPendingPlants.begin(), mCoopPendingPlants.end(), [&](const CoopPendingPlant& thePlant)
				{ return thePlant.mGridX == aGridX && thePlant.mGridY == aGridY && thePlant.mType == aType; });
			if (aPending != mCoopPendingPlants.end())
			{
#ifdef PVZP_DEBUG
				PvzpLogLn("coop: latency {} ms", SDL_GetTicks() - aPending->mSentAt);
#endif
				mCoopPendingPlants.erase(aPending);
				aWasShown = true;
			}
		}

		SeedPacket* aPacket = aIsMine && aBankIndex < mSeedBank->mNumPackets ? &mSeedBank->mSeedPackets[aBankIndex] : nullptr;
		if (aPacket && aPacket->mPacketType != aType)
			aPacket = nullptr;

		// another player may have taken the square or the sun in the meantime
		const int aCost = GetCurrentPlantCost(aPlantingType, SeedType::SEED_NONE);
		if (CanPlantAt(aGridX, aGridY, aPlantingType) != PlantingReason::PLANTING_OK || !CanTakeSunMoney(aCost))
		{
			if (aPacket)
			{
				aPacket->Activate();
				mApp->PlaySample(Sexy::SOUND_BUZZER);
			}
			return;
		}
		mSunMoney -= aCost;
		if (const auto aPlayer = mCoopPlayers.find(thePlayer); aPlayer != mCoopPlayers.end() && aBankIndex < static_cast<int>(aPlayer->second.mCards.size()))
		{
			CoopPlayer::Card& aCard = aPlayer->second.mCards[aBankIndex];
			if (aCard.mType == aType)
			{
				aCard.mRefreshing = true;
				aCard.mRefreshCounter = 0;
				aCard.mRefreshTime = Plant::GetRefreshTime(aCard.mType, aCard.mImitaterType);
			}
		}

		bool aIsAwake = false;
		int aWakeUpCounter = 0;
		RemovePlantsReplacedBy(aGridX, aGridY, aPlantingType, aIsAwake, aWakeUpCounter);
		mCoopMutePlanting = aWasShown;
		Plant* aPlant = AddPlant(aGridX, aGridY, aType, anImitaterType);
		mCoopMutePlanting = false;
		if (aIsAwake)
			aPlant->SetSleeping(false);
		else
			aPlant->mWakeUpCounter = aWakeUpCounter;
		if (aPacket)
		{
			aPacket->Deactivate();
			aPacket->WasPlanted();
		}
		break;
	}

	case Command::Shovel:
		if (Plant* aPlant = mPlants.DataArrayTryToGet(aReader.U32()); aPlant && !aPlant->mDead)
			ShovelPlant(aPlant);
		break;

	case Command::Collect:
		if (Coin* aCoin = mCoins.DataArrayTryToGet(aReader.U32()); aCoin && !aCoin->mDead && !aCoin->mIsBeingCollected)
		{
			if (!aCoin->mCoopFlying)	// heard when it was clicked
				aCoin->PlayCollectSound();
			aCoin->Collect();
		}
		break;

	case Command::CobCannon:
		if (Plant* aPlant = mPlants.DataArrayTryToGet(aReader.U32()); aPlant && !aPlant->mDead && aPlant->mState == PlantState::STATE_COBCANNON_READY)
		{
			const int aX = aReader.I16();
			const int aY = aReader.I16();
			if (aReader.mOk)
				aPlant->CobCannonFire(aX, std::clamp(aY, 0, WorldHeight()));
		}
		break;

	default:
		break;
	}
}

void Board::CoopCheckReady()
{
	if (!mCutScene->mSeedChoosing || mCoopPlayers.empty())
		return;
	for (const auto& [anId, aPlayer] : mCoopPlayers)
	{
		if (!aPlayer.mReady)
			return;
	}
	for (auto& [anId, aPlayer] : mCoopPlayers)
	{
		aPlayer.mReady = false;
		CoopDealCards(aPlayer);
	}
	CoopApplySeeds();
	mCoopViewedPlayer = -1;
	mCutScene->EndSeedChooser();
}

void Board::CoopApplySeeds()
{
	const auto anItr = mCoopPlayers.find(mApp->mNetSession->mPlayerId);
	if (anItr == mCoopPlayers.end())
		return;
	const auto& aSeeds = anItr->second.mSeeds;
	for (int i = 0; i < mSeedBank->mNumPackets && i < static_cast<int>(aSeeds.size()); i++)
	{
		SeedPacket& aPacket = mSeedBank->mSeedPackets[i];
		aPacket.SetPacketType(aSeeds[i].first, aSeeds[i].second);
		if (mApp->mSeedChooserScreen)
		{
			const ChosenSeed& aChosen = mApp->mSeedChooserScreen->mChosenSeeds[aSeeds[i].first];
			if (aChosen.mRefreshing)
			{
				aPacket.mRefreshCounter = aChosen.mRefreshCounter;
				aPacket.mRefreshTime = Plant::GetRefreshTime(aPacket.mPacketType, aPacket.mImitaterType);
				aPacket.mRefreshing = true;
				aPacket.mActive = false;
			}
		}
	}
}

// The seed banks of the others are not transmitted; they follow from the chosen seeds and the plantings
void Board::CoopDealCards(CoopPlayer& thePlayer)
{
	const std::vector<CoopPlayer::Card> anOldCards = std::move(thePlayer.mCards);
	thePlayer.mCards.clear();
	for (const auto& [aType, anImitaterType] : thePlayer.mSeeds)
	{
		SeedPacket aPacket;
		aPacket.SetPacketType(aType, anImitaterType);
		CoopPlayer::Card aCard = { aType, anImitaterType, aPacket.mRefreshing, 0, aPacket.mRefreshTime };
		const auto anOld = std::find_if(anOldCards.begin(), anOldCards.end(), [&](const CoopPlayer::Card& theCard) { return theCard.mType == aCard.mType; });
		if (anOld != anOldCards.end() && anOld->mRefreshing)	// seeds taken into the next round keep recharging
		{
			aCard.mRefreshing = true;
			aCard.mRefreshCounter = anOld->mRefreshCounter;
			aCard.mRefreshTime = Plant::GetRefreshTime(aType, anImitaterType);
		}
		thePlayer.mCards.push_back(aCard);
	}
}

void Board::CoopUpdateCards()
{
	if (!mApp->IsNetGame() || mApp->mGameScene != GameScenes::SCENE_PLAYING)
		return;
	for (auto& [anId, aPlayer] : mCoopPlayers)
	{
		for (CoopPlayer::Card& aCard : aPlayer.mCards)
		{
			if (aCard.mRefreshing && ++aCard.mRefreshCounter > aCard.mRefreshTime)
				aCard.mRefreshing = false;
		}
	}
}

// Null while the own seed bank is shown
const Board::CoopPlayer* Board::CoopViewedPlayer()
{
	if (!mApp->IsNetGame() || mApp->mGameScene != GameScenes::SCENE_PLAYING || mCoopViewedPlayer == mApp->mNetSession->mPlayerId)
		return nullptr;
	const auto anItr = mCoopPlayers.find(mCoopViewedPlayer);
	return anItr != mCoopPlayers.end() ? &anItr->second : nullptr;
}

// Goes through the other players and then back to the own seed bank
int Board::CoopNextViewedPlayer()
{
	for (auto anItr = mCoopPlayers.upper_bound(CoopViewedPlayer() ? mCoopViewedPlayer : -1); anItr != mCoopPlayers.end(); ++anItr)
	{
		if (anItr->first != mApp->mNetSession->mPlayerId)
			return anItr->first;
	}
	return -1;
}

static const Rect COOP_BANK_BUTTON(550, -10, 128, 46);

bool Board::CoopSeedBankMouseDown(int x, int y)
{
	if (!mApp->IsNetGame() || mApp->mGameScene != GameScenes::SCENE_PLAYING || mBoardFadeOutCounter >= 0)
		return false;
	if (COOP_BANK_BUTTON.Contains(x, y) && (CoopViewedPlayer() || CoopNextViewedPlayer() >= 0))
		mCoopViewedPlayer = CoopNextViewedPlayer();
	else if (CoopViewedPlayer() && mSeedBank->ContainsPoint(x, y))
		mCoopViewedPlayer = -1;
	else
		return false;
	mApp->PlaySample(Sexy::SOUND_TAP);
	return true;
}

void Board::CoopDrawSeedBankButton(Graphics* g)
{
	if (!mApp->IsNetGame() || mApp->mGameScene != GameScenes::SCENE_PLAYING)
		return;
	const int aNext = CoopNextViewedPlayer();
	if (!CoopViewedPlayer() && aNext < 0)
		return;
	const bool anIsOver = !mApp->mTouchInput && mApp->GetDialogCount() == 0 &&
		COOP_BANK_BUTTON.Contains(mApp->mWidgetManager->mLastMouseX, mApp->mWidgetManager->mLastMouseY);
	DrawStoneButton(g, COOP_BANK_BUTTON.mX, COOP_BANK_BUTTON.mY, COOP_BANK_BUTTON.mWidth, COOP_BANK_BUTTON.mHeight, false, anIsOver,
		aNext < 0 ? "我的卡槽" : CoopViewedPlayer() ? "下一位" : "队友卡槽");
}

// Draws the cards of the viewed player in place of the own ones, in the coordinates of the seed bank
bool Board::CoopDrawViewedCards(Graphics* g)
{
	const CoopPlayer* aPlayer = CoopViewedPlayer();
	if (!aPlayer)
		return false;
	for (int i = 0; i < mSeedBank->mNumPackets && i < static_cast<int>(aPlayer->mCards.size()); i++)
	{
		const CoopPlayer::Card& aCard = aPlayer->mCards[i];
		const SeedType aUseType = aCard.mType == SeedType::SEED_IMITATER && aCard.mImitaterType != SeedType::SEED_NONE ? aCard.mImitaterType : aCard.mType;
		const float aPercentDark = aCard.mRefreshing && aCard.mRefreshTime > 0 ? static_cast<float>(aCard.mRefreshTime - aCard.mRefreshCounter) / aCard.mRefreshTime : 0.0f;
		const bool aUsable = CanTakeSunMoney(GetCurrentPlantCost(aCard.mType, aCard.mImitaterType)) && PlantingRequirementsMet(aUseType);
		DrawSeedPacket(g, GetSeedPacketPositionX(i), 8.0f, aCard.mType, aCard.mImitaterType, aPercentDark, aUsable ? 255 : 128, true, true);
	}

	const auto anItr = mApp->mNetSession->mPlayers.find(mCoopViewedPlayer);
	const std::string aText = (anItr != mApp->mNetSession->mPlayers.end() ? anItr->second.mName : "") + " 的卡槽";
	const Color& aColor = PlayerColor(mCoopViewedPlayer);
	const int aWidth = Sexy::FONT_BRIANNETOD16->StringWidth(aText) + 24;
	const int aLeft = (mSeedBank->mWidth - aWidth) / 2;
	g->SetColor(aColor);
	g->FillRect(aLeft - 2, mSeedBank->mHeight, aWidth + 4, 28);
	g->SetColor(Color(40, 24, 12));
	g->FillRect(aLeft, mSeedBank->mHeight, aWidth, 26);
	PvzpDrawString(g, aText, mSeedBank->mWidth / 2, mSeedBank->mHeight + 20, Sexy::FONT_BRIANNETOD16, aColor, DrawStringJustification::DS_ALIGN_CENTER);
	return true;
}

uint32_t Board::CoopHash()
{
	uint32_t aHash = 2166136261U;
	auto Mix = [&aHash](uint32_t theValue) { aHash = (aHash ^ theValue) * 16777619U; };
	Mix(static_cast<uint32_t>(mMainCounter));
	Mix(static_cast<uint32_t>(mSunMoney));
	Mix(static_cast<uint32_t>(mCurrentWave));
	Mix(static_cast<uint32_t>(mApp->mGameScene));
	Mix(Sexy::PeekSimRand());
	for (Plant* aPlant : mPlants)
	{
		Mix(static_cast<uint32_t>(aPlant->mSeedType) << 16 | static_cast<uint32_t>(aPlant->mPlantCol) << 8 | static_cast<uint32_t>(aPlant->mRow));
		Mix(static_cast<uint32_t>(aPlant->mPlantHealth));
	}
	for (Zombie* aZombie : mZombies)
	{
		Mix(static_cast<uint32_t>(aZombie->mZombieType) << 8 | static_cast<uint32_t>(aZombie->mRow));
		Mix(std::bit_cast<uint32_t>(aZombie->mPosX));
		Mix(static_cast<uint32_t>(aZombie->mBodyHealth));
	}
	Mix(static_cast<uint32_t>(mCoins.mSize));
	Mix(static_cast<uint32_t>(mProjectiles.mSize));
	return aHash;
}

// Runs once per app frame, after the simulation ticks
void Board::CoopUpdateLocal()
{
	Net::NetSession& aSession = *mApp->mNetSession;
	if (aSession.mLostCommands)
	{
		aSession.mLostCommands = false;
		mCoopPendingPlants.clear();
		for (Coin* aCoin : mCoins)
			aCoin->mCoopFlying = false;
		if (mCoopPausing)
			aSession.SendPause(true);	// the relay forgets it when a connection drops
		for (int i = 0; i < mSeedBank->mNumPackets; i++)
		{
			SeedPacket& aPacket = mSeedBank->mSeedPackets[i];
			if (!aPacket.mActive && !aPacket.mRefreshing && aPacket.mPacketType != SeedType::SEED_NONE)
				aPacket.Activate();
		}
		if (mApp->mSeedChooserScreen && mApp->mSeedChooserScreen->mCoopWaiting)
			mApp->mSeedChooserScreen->SendCoopSeeds();
	}
	for (Coin* aCoin : mCoins)
	{
		if (aCoin->mCoopFlying && !aCoin->mCoopArrived)
			aCoin->CoopUpdateFlight();
	}
	UpdateCamera();
	UpdateMousePosition();
	mCursorPreview->Update();
	mCursorObject->Update();

	const int aSeed = IsPlantInCursor() ? static_cast<int>(GetSeedTypeInCursor()) :
		mCursorObject->mCursorType == CursorType::CURSOR_TYPE_SHOVEL ? 254 : 255;
	const int aX = std::clamp(static_cast<int>(ScreenToWorldX(mApp->mWidgetManager->mLastMouseX)), 0, BOARD_WIDTH - 1);
	const int aY = static_cast<int>(ScreenToWorldY(mApp->mWidgetManager->mLastMouseY));
	if (++mCoopFrame % 10 == 0 && mApp->mGameScene == GameScenes::SCENE_PLAYING &&
		(aX != mCoopSentX || aY != mCoopSentY || aSeed != mCoopSentSeed))
	{
		mCoopSentX = aX;
		mCoopSentY = aY;
		mCoopSentSeed = aSeed;
		aSession.SendCursor(aX, aY, aSeed);
	}

#ifdef PVZP_DEBUG
	if (mApp->mCoopBot)
		CoopUpdateBot();
#endif
}

#ifdef PVZP_DEBUG
// Plays through the same entry points as the mouse, so tests cover the scrolled board too
void Board::CoopUpdateBot()
{
	if (mApp->mCoopBotDialogs)
	{
		if (mCoopFrame % 1500 == 700)
			mApp->DoNewOptions(false);
		else if (mCoopFrame % 1500 == 730)
			mApp->DoAlmanacDialog();
		else if (mCoopFrame % 1500 == 790)
		{
			mApp->KillAlmanacDialog();
			mApp->KillNewOptionsDialog();
		}
		for (const char aChar : std::string_view("FUTUREDANCEDAISIES"))
			DoTypingCheck(static_cast<KeyCode>(aChar));
	}
	const bool aEndurance = mApp->mCoopTestSun >= 9900;	// fill the lawn as fast as possible
	if (mApp->mGameScene != GameScenes::SCENE_PLAYING || mCoopFrame % (aEndurance ? 3 : 25) != 0)
		return;

	for (Coin* aCoin : mCoins)
	{
		if (!aCoin->mDead && !aCoin->mIsBeingCollected)
		{
			aCoin->MouseDown(0, 0, 1);
			return;
		}
	}

	if (IsPlantInCursor())
	{
		if (Rand(15) == 0)	// may have no place at all, like upgrades
		{
			RefreshSeedPacketFromCursor();
			return;
		}
		const int aGridX = Rand(MAX_GRID_SIZE_X);
		const int aGridY = Rand(GridRows());
		// alternate between the whole board and views zoomed in on the target
		const int aWorldX = GridToPixelX(aGridX, aGridY) + 40;
		const int aWorldY = GridToPixelY(aGridX, aGridY) + 40;
		if (mApp->mCoopBotZoom)
			SetView(ViewFitZoom() + Rand(1.0f - ViewFitZoom()), aWorldY - 300.0f);
		const int aX = static_cast<int>(WorldToScreenX(aWorldX));
		const int aY = static_cast<int>(WorldToScreenY(aWorldY));
		mApp->mWidgetManager->mLastMouseX = aX;
		mApp->mWidgetManager->mLastMouseY = aY;
		MouseDownWithPlant(aX, aY, 1);
		return;
	}
	if (Rand(60) == 0)
	{
		for (Plant* aPlant : mPlants)
		{
			if (!aPlant->mDead && Rand(8) == 0)
			{
				mApp->mNetSession->SendCommand(Writer().U8(static_cast<int>(Command::Shovel)).U32(mPlants.DataArrayGetID(aPlant)));
				return;
			}
		}
	}
	SeedPacket& aPacket = mSeedBank->mSeedPackets[Rand(mSeedBank->mNumPackets)];
	if (aEndurance && aPacket.mRefreshing)
		aPacket.Activate();
	if (aPacket.CanPickUp())
		aPacket.MouseDown(0, 0, 1);
}
#endif

void Board::CoopDrawOverlay(Graphics* g)
{
	const Net::NetSession& aSession = *mApp->mNetSession;
	Graphics aScreen(*g);
	aScreen.mTransX -= mX;
	aScreen.mTransY -= mY;

	if (mApp->mGameScene == GameScenes::SCENE_PLAYING)
	{
		for (const auto& [anId, aPlayer] : aSession.mPlayers)
		{
			if (anId == aSession.mPlayerId || !aPlayer.mConnected || !aPlayer.mHasCursor)
				continue;
			const int aX = static_cast<int>(WorldToScreenX(aPlayer.mCursorX));
			const int aY = static_cast<int>(WorldToScreenY(aPlayer.mCursorY));
			if (aX < 0 || aX > BOARD_WIDTH || aY < 0 || aY > BOARD_HEIGHT)	// point towards players who look at another part of the lawn
			{
				PvzpDrawString(&aScreen, (aY < 0 ? "^ " : aY > BOARD_HEIGHT ? "v " : aX < 0 ? "< " : "> ") + aPlayer.mName, std::clamp(aX, 60, BOARD_WIDTH - 60), std::clamp(aY, VIEW_TOP + 20, BOARD_HEIGHT - 34),
					Sexy::FONT_BRIANNETOD16, PlayerColor(anId), DrawStringJustification::DS_ALIGN_CENTER);
				continue;
			}
			if (aPlayer.mCursorSeed < SeedType::NUM_SEEDS_IN_CHOOSER)
			{
				Graphics aSeed(aScreen);
				const float aScale = ViewObjectScale();
				SetDrawTransform(&aSeed, aScale, aScale, aX * (1.0f - aScale), aY * (1.0f - aScale));
				aSeed.SetColorizeImages(true);
				aSeed.SetColor(Color(255, 255, 255, 170));
				Plant::DrawSeedType(&aSeed, static_cast<SeedType>(aPlayer.mCursorSeed), SeedType::SEED_NONE, DrawVariation::VARIATION_NORMAL, aX - 40.0f, aY - 40.0f);
				SetDrawTransform(&aSeed, 1.0f, 1.0f, 0.0f, 0.0f);
			}
			else if (aPlayer.mCursorSeed == 254)
			{
				aScreen.DrawImage(Sexy::IMAGE_SHOVEL, aX - 20, aY - 40);
			}
			aScreen.SetColor(Color(0, 0, 0, 160));
			aScreen.FillRect(aX - 5, aY - 5, 10, 10);
			aScreen.SetColor(PlayerColor(anId));
			aScreen.FillRect(aX - 3, aY - 3, 6, 6);
			PvzpDrawString(&aScreen, aPlayer.mName, aX, aY + 22, Sexy::FONT_BRIANNETOD16, PlayerColor(anId), DrawStringJustification::DS_ALIGN_CENTER);
		}
	}

	// while choosing seeds, the chooser draws it on top of itself
	if (!(mApp->mSeedChooserScreen && mCutScene->mSeedChoosing))
		CoopDrawMessage(&aScreen);
}

// What keeps the game from running, in screen coordinates
void Board::CoopDrawMessage(Graphics* g)
{
	const Net::NetSession& aSession = *mApp->mNetSession;
	std::string aMessage;
	if (aSession.mState == Net::NetSession::State::Failed)
		aMessage = aSession.mError;
	else if (aSession.mReconnecting)
		aMessage = "连接断开，正在重新连接……";
	else if (aSession.mDesyncTurn >= 0)
		aMessage = "画面不同步，请重新开始房间";
	else if (aSession.IsCatchingUp())
		aMessage = "正在追上进度……";
	else if (aSession.mPauseReason != Net::PauseReason::Running)
	{
		const auto anItr = aSession.mPlayers.find(aSession.mPausePlayer);
		const std::string aName = anItr != aSession.mPlayers.end() ? anItr->second.mName : "";
		aMessage = aName + (aSession.mPauseReason == Net::PauseReason::Player ? " 暂停了游戏" : " 断线了，正在等待……");
	}
	else if (mApp->mSeedChooserScreen && mApp->mSeedChooserScreen->mCoopWaiting && mCutScene->mSeedChoosing)
		aMessage = "等待其他玩家选好植物……";
	if (!aMessage.empty())
	{
		g->SetColor(Color(0, 0, 0, 200));
		g->FillRect(0, 270, BOARD_WIDTH, 60);
		PvzpDrawString(g, aMessage, BOARD_WIDTH / 2, 308, Sexy::FONT_BRIANNETOD16, Color(255, 240, 160), DrawStringJustification::DS_ALIGN_CENTER);
	}
}
