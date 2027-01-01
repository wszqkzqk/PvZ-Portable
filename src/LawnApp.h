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

#ifndef PVZP_LAWNAPP_H
#define PVZP_LAWNAPP_H

#include "ConstEnums.h"
#include "SexyAppFramework/SexyApp.h"
#include "PvzpLib/PvzpFoley.h"
#include <memory>
#include <cstdint>

class Board;
class GameSelector;
class ChallengeDefinition;
class SeedChooserScreen;
class AwardScreen;
class CreditScreen;
class PvzpFoley;
class PoolEffect;
class ZenGarden;
class PottedPlant;
class EffectSystem;
class PvzpParticleSystem;
class Reanimation;
class ReanimatorCache;
class ProfileMgr;
class PlayerInfo;
class Music;
class TitleScreen;
class ChallengeScreen;
class StoreScreen;
class AlmanacDialog;
class TypingCheck;

namespace Sexy
{
class Dialog;
class Graphics;
class ButtonWidget;
};

using namespace Sexy;

class LevelStats
{
public:
	int								mUnusedLawnMowers;

public:
	LevelStats() { Reset(); }
	inline void						Reset() { mUnusedLawnMowers = 0; }
};

namespace Net { class NetSession; }

class LawnApp : public SexyApp
{
public:
	Board*							mBoard;
	std::unique_ptr<TitleScreen>	mTitleScreen;
	std::unique_ptr<GameSelector>	mGameSelector;
	std::unique_ptr<SeedChooserScreen>	mSeedChooserScreen;
	std::unique_ptr<AwardScreen>	mAwardScreen;
	std::unique_ptr<CreditScreen>	mCreditScreen;
	std::unique_ptr<ChallengeScreen>	mChallengeScreen;
	std::unique_ptr<PvzpFoley>		mSoundSystem;
	std::string						mReferId;
	std::string						mRegisterLink;
	std::string						mMod;
	bool							mRegisterResourcesLoaded;
	bool							mCheatKeys;
	GameMode						mGameMode;
	GameScenes						mGameScene;
	bool							mLoadingZombiesThreadCompleted;
	bool							mFirstTimeGameSelector;
	int								mGamesPlayed;
	int								mMaxExecutions;
	int								mMaxPlays;
	int								mMaxTime;
	bool							mEasyPlantingCheat;
	std::unique_ptr<PoolEffect>		mPoolEffect;
	std::unique_ptr<ZenGarden>		mZenGarden;
	std::unique_ptr<EffectSystem>	mEffectSystem;
	std::unique_ptr<ReanimatorCache>	mReanimatorCache;
	std::unique_ptr<ProfileMgr>		mProfileMgr;
	PlayerInfo*						mPlayerInfo;
	std::unique_ptr<LevelStats>		mLastLevelStats;
	std::atomic<bool>					mCloseRequest;
	uint32_t						mAppCounter;
	std::unique_ptr<Music>			mMusic;
	ReanimationID					mCrazyDaveReanimID;
	CrazyDaveState					mCrazyDaveState;
	int								mCrazyDaveBlinkCounter;
	ReanimationID					mCrazyDaveBlinkReanimID;
	int								mCrazyDaveMessageIndex;
	std::string						mCrazyDaveMessageText;
	int								mAppRandSeed;
	intptr_t						mSessionID;
	int								mPlayTimeActiveSession;
	int								mPlayTimeInactiveSession;
	BoardResult						mBoardResult;
	bool							mSawYeti;
	std::unique_ptr<TypingCheck>	mKonamiCheck;
	std::unique_ptr<TypingCheck>	mMustacheCheck;
	std::unique_ptr<TypingCheck>	mMoustacheCheck;
	std::unique_ptr<TypingCheck>	mSuperMowerCheck;
	std::unique_ptr<TypingCheck>	mSuperMowerCheck2;
	std::unique_ptr<TypingCheck>	mFutureCheck;
	std::unique_ptr<TypingCheck>	mPinataCheck;
	std::unique_ptr<TypingCheck>	mDanceCheck;
	std::unique_ptr<TypingCheck>	mDaisyCheck;
	std::unique_ptr<TypingCheck>	mSukhbirCheck;
	bool							mMustacheMode;
	bool							mSuperMowerMode;
	bool							mFutureMode;
	bool							mPinataMode;
	bool							mDanceMode;
	bool							mDaisyMode;
	bool							mSukhbirMode;
	std::unique_ptr<Net::NetSession> mNetSession; // co-op room, from the lobby to the end of the game
	std::string						mCoopDefaultHost; // -relay=<host>: suggested until the player has entered another one
	bool							mCoopMode; // enlarged co-op board; mGameMode is one of the endless survival stages
#ifdef PVZP_DEBUG
	int								mCoopTestStage; // -cooptest=<1-5>: jump straight into a co-op stage and auto-pick seeds
	bool							mCoopBot = false; // -coopbot=1: play by itself, 2: and zoom in and out
	bool							mCoopBotZoom = false;
	bool							mCoopBotDialogs = false; // 3: and open menus
	int								mCoopTestSun = 0; // -coopsun=<n>: starting sun, must be the same for all players
	int								mCoopTestDrop = 0; // -coopdrop=<turn>: cut the connection once
	int								mCoopAutoStart = 0; // -coopstart=<n>: the host starts once n players are in
	std::string						mCoopArgHost;
	std::string						mCoopArgName = "Player";
	std::string						mCoopArgJoin;
	int								mCoopArgCreate = 0;
	int								mCoopTestCamera; // -coopcam=<y>: initial camera position for tests
	int								mCoopTestFastTicks; // -coopfast=<n>: run the first n board ticks at 20x
#endif
	TrialType						mTrialType;
	bool							mDebugTrialLocked;
	bool							mMuteSoundsForCutscene;

public:
	LawnApp();
	~LawnApp() override;

	bool							KillNewOptionsDialog();
	void							GotFocus() override;
	void							LostFocus() override;
	bool							IsNetGame() const { return mCoopMode && mNetSession != nullptr; }
	bool							IsCoopReplay() const; // re-simulating turns from before this player (re)joined
	void							DoCoopDialog();
	void							CoopCreateRoom(const std::string& theHost, uint16_t thePort, const std::string& theName, int theStage, int theMaxPlayers);
	void							CoopJoinRoom(const std::string& theHost, uint16_t thePort, const std::string& theName, const std::string& theCode);
	std::string						GetCoopBuildId();
	void							UpdateNetSession();
	void							UpdateNetGame();
#ifdef PVZP_DEBUG
	void							UpdateCoopTest();
#endif
	void							InitHook() override;
	bool							WantsPinch() override;
	void							Pinch(float theScale, float theFromX, float theFromY, float theToX, float theToY) override;
	void							WriteToRegistry() override;
	void							ReadFromRegistry() override;
	void							LoadingThreadProc() override;
	virtual void					LoadingCompleted();
	void							LoadingThreadCompleted() override;
	void							URLOpenFailed(const std::string& theURL) override;
	void							URLOpenSucceeded(const std::string& theURL) override;
	bool							OpenURL(const std::string& theURL, bool shutdownOnOpen) override;
	bool							DebugKeyDown(int theKey) override;
	void							HandleCmdLineParam(std::string_view theParamName, std::string_view theParamValue) override;
	void							ConfirmQuit();
	void							ConfirmCheckForUpdates() { ; }
	void							CheckForUpdates() { ; }
	void							DoUserDialog();
	void							FinishUserDialog(bool isYes);
	void							DoCreateUserDialog();
	void							DoCheatDialog();
	void							FinishCheatDialog(bool isYes);
	void							FinishCreateUserDialog(bool isYes);
	std::string						GetFormattedString(std::string_view theComponentId, std::string_view theDefault, ...);
	void							DoConfirmDeleteUserDialog(const std::string& theName);
	void							FinishConfirmDeleteUserDialog(bool isYes);
	void							DoRenameUserDialog(const std::string& theName);
	void							FinishRenameUserDialog(bool isYes);
	void							FinishNameError(int theId);
	void							FinishRestartConfirmDialog();
	void							DoConfirmSellDialog(const std::string& theMessage);
	void							FinishTimesUpDialog();
	void							KillBoard();
	void							MakeNewBoard();
	void							StartPlaying();
	bool							TryLoadGame();
	void							NewGame();
	void							PreNewGame(GameMode theGameMode, bool theLookForSavedGame);
	void							ShowGameSelector();
	void							KillGameSelector();
	void							ShowAwardScreen(AwardType theAwardType, bool theShowAchievements);
	void							KillAwardScreen();
	void							ShowSeedChooserScreen();
	void							KillSeedChooserScreen();
	void							DoHighScoreDialog();
	void							DoBackToMain();
	void							DoConfirmBackToMain();
	void							DoNewOptions(bool theFromGameSelector);
	void							ShowZombatarTOS();
	void							DoRegister();
	void							DoRegisterError();
	bool							CanDoRegisterDialog();
	bool					WriteCurrentUserConfig();
	void							DoNeedRegisterDialog();
	void							DoContinueDialog();
	void							DoPauseDialog();
	void							FinishModelessDialogs();
	Dialog*							DoDialog(int theDialogId, bool isModal, const std::string& theDialogHeader, const std::string& theDialogLines, const std::string& theDialogFooter, int theButtonMode) override;
	virtual Dialog*					DoDialogDelay(int theDialogId, bool isModal, const std::string& theDialogHeader, const std::string& theDialogLines, const std::string& theDialogFooter, int theButtonMode);
	void							Shutdown() override;
	void							ShutdownHook() override;
	void							Init() override;
	void							Start() override;
	Dialog*							NewDialog(int theDialogId, bool isModal, const std::string& theDialogHeader, const std::string& theDialogLines, const std::string& theDialogFooter, int theButtonMode) override;
	bool							KillDialog(int theDialogId) override;
	void							ModalOpen() override;
	void							ModalClose() override;
	void							PreDisplayHook() override;
	bool							ChangeDirHook(const char* theIntendedPath) override;
	virtual bool					NeedRegister();
	virtual void					UpdateRegisterInfo();
	void							ButtonPress(int theId) override;
	void							ButtonDepress(int theId) override;
	void							ButtonDownTick(int theId) override;
	void							ButtonMouseEnter(int theId) override;
	void							ButtonMouseLeave(int theId) override;
	void							ButtonMouseMove(int theId, int theX, int theY) override;
	void							UpdateFrames() override;
	bool							UpdateAppStep(bool* updated) override;
	bool							UpdateApp() override;
	bool					IsAdventureMode();
	bool					IsSurvivalMode();
	bool							IsContinuousChallenge();
	bool					IsArtChallenge();
	bool							NeedPauseGame();
	virtual void					ShowResourceError(bool doExit = false);
	void							ToggleSlowMo();
	void							ToggleFastMo();
	void							PlayFoley(FoleyType theFoleyType);
	void							PlayFoleyPitch(FoleyType theFoleyType, float thePitch);
	void							PlaySample(intptr_t theSoundNum) override;
	void							FastLoad(GameMode theGameMode);
	static std::string				GetStageString(int theLevel);
	void					KillChallengeScreen();
	void							ShowChallengeScreen(ChallengePage thePage);
	const ChallengeDefinition&			GetCurrentChallengeDef();
	void							CheckForGameEnd();
	void							CloseRequestAsync() override;
	bool					IsChallengeWithoutSeedBank();
	AlmanacDialog*					DoAlmanacDialog(SeedType theSeedType = SeedType::SEED_NONE, ZombieType theZombieType = ZombieType::ZOMBIE_INVALID);
	bool							KillAlmanacDialog();
	int								GetSeedsAvailable();
	Reanimation*					AddReanimation(float theX, float theY, int theRenderOrder, ReanimationType theReanimationType);
	PvzpParticleSystem*				AddPvzpParticle(float theX, float theY, int theRenderOrder, ParticleEffect theEffect);
	ParticleSystemID		ParticleGetID(PvzpParticleSystem* theParticle);
	PvzpParticleSystem*	ParticleGet(ParticleSystemID theParticleID);
	PvzpParticleSystem*	ParticleTryToGet(ParticleSystemID theParticleID);
	ReanimationID		ReanimationGetID(Reanimation* theReanimation);
	Reanimation*			ReanimationGet(ReanimationID theReanimationID);
	Reanimation*			ReanimationTryToGet(ReanimationID theReanimationID);
	void							RemoveReanimation(ReanimationID theReanimationID);
	void							RemoveParticle(ParticleSystemID theParticleID);
	StoreScreen*					ShowStoreScreen();
	void							KillStoreScreen();
	bool							HasSeedType(SeedType theSeedType);
	void					EndLevel();
	inline bool						IsIceDemo() { return false; }
	bool					IsShovelLevel();
	bool					IsWallnutBowlingLevel();
	bool					IsMiniBossLevel();
	bool					IsSlotMachineLevel();
	bool					IsLittleTroubleLevel();
	bool					IsStormyNightLevel();
	bool					IsFinalBossLevel();
	bool					IsBungeeBlitzLevel();
	static SeedType		GetAwardSeedForLevel(int theLevel);
	std::string						GetCrazyDaveText(int theMessageIndex);
	bool					CanShowAlmanac();
	bool					IsNight();
	bool					CanShowStore();
	bool					HasBeatenChallenge(GameMode theGameMode);
	PottedPlant*					GetPottedPlantByIndex(int thePottedPlantIndex);
	static bool			IsSurvivalNormal(GameMode theGameMode);
	static bool			IsSurvivalHard(GameMode theGameMode);
	static bool			IsSurvivalEndless(GameMode theGameMode);
	bool					HasFinishedAdventure();
	bool					IsFirstTimeAdventureMode();
	bool					CanSpawnYetis();
	void							CrazyDaveEnter();
	void							UpdateCrazyDave();
	void							CrazyDaveTalkIndex(int theMessageIndex);
	void							CrazyDaveTalkMessage(const std::string& theMessage);
	void							CrazyDaveLeave();
	void							DrawCrazyDave(Graphics* g);
	void							CrazyDaveDie();
	void							CrazyDaveStopTalking();
	void							PreloadForUser();
	int								GetNumPreloadingTasks();
	int								LawnMessageBox(int theDialogId, const char* theHeaderName, const char* theLinesName, const char* theButton1Name, const char* theButton2Name, int theButtonMode);
	void							ShowCreditScreen();
	void							KillCreditScreen();
	static std::string				Pluralize(int theCount, const char* theSingular, const char* thePlural);
	int								GetNumTrophies(ChallengePage thePage);
	bool					EarnedGoldTrophy();
	inline bool						IsRegistered() { return false; }
	inline bool						IsExpired() { return false; }
	inline bool						IsDRMConnected() { return false; }
	bool					IsScaryPotterLevel();
	static bool			IsEndlessScaryPotter(GameMode theGameMode);
	bool					IsSquirrelLevel();
	bool					IsIZombieLevel();
	bool					CanShowZenGarden();
	static std::string				GetMoneyString(int theAmount);
	bool							AdvanceCrazyDaveText();
	bool					IsWhackAZombieLevel();
	void							UpdatePlayTimeStats();
	void							BetaAddFile(std::list<std::string>& theUploadFileList, std::string theFileName, std::string theShortName);
	bool							CanPauseNow();
	bool					IsPuzzleMode();
	bool					IsChallengeMode();
	static bool			IsEndlessIZombie(GameMode theGameMode);
	void							CrazyDaveDoneHanding();
	inline std::string				GetCurrentLevelName() { return "Unknown"; }
	int					TrophiesNeedForGoldSunflower();
	int					GetCurrentChallengeIndex();
	void							LoadGroup(const char* theGroupName, int theGroupAveMsToLoad);
	void							CrazyDaveStopSound();
	bool					IsTrialStageLocked();
	void					FinishZenGardenToturial();
	bool							UpdatePlayerProfileForFinishingLevel();
	bool							SaveFileExists();
	bool					CanDoPinataMode();
	bool					CanDoDanceMode();
	bool					CanDoDaisyMode();
	void							SwitchScreenMode(bool wantWindowed, bool is3d, bool force = false) override;
	static void			CenterDialog(Dialog* theDialog, int theWidth, int theHeight);
};

std::string							LawnGetCurrentLevelName();
bool								LawnGetCloseRequest();
bool								LawnHasUsedCheatKeys();
void								BetaSubmitFunc();

extern bool gIsPartnerBuild;
extern bool gFastMo;
extern bool gSlowMo;
extern LawnApp* gLawnApp;
extern int gSlowMoCounter;


#endif	// PVZP_LAWNAPP_H
