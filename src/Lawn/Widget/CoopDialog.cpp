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

#include "CoopDialog.h"
#include "GameButton.h"
#include "../LawnCommon.h"
#include "../System/PlayerInfo.h"
#include "../../LawnApp.h"
#include "../../Resources.h"
#include "../../Net/NetSession.h"
#include "widget/WidgetManager.h"
#include <algorithm>
#include <charconv>

static constexpr int DIALOG_HEIGHT = 500;

const char* CoopDialog::StageName(int theStage)
{
	static const char* const aNames[] = { "无尽白天", "无尽黑夜", "无尽泳池", "无尽浓雾", "无尽屋顶" };
	return aNames[std::clamp(theStage, 1, 5) - 1];
}

CoopDialog::CoopDialog(LawnApp* theApp) : LawnDialog(theApp, Dialogs::DIALOG_COOP, true, "联机", "", "", Dialog::BUTTONS_NONE)
{
	mStage = 3;
	mMaxPlayers = 2;
	const char* const aLabels[] = { "创建房间", "加入房间", "", "-", "+", "开始游戏", "复制房间号", "离开房间", "返回" };
	for (int i = 0; i < NUM_BUTTONS_END - BUTTON_CREATE; i++)
		mButtons.push_back(MakeButton(BUTTON_CREATE + i, this, aLabels[i]));

	std::string aHost = mApp->mCoopDefaultHost, aName = mApp->mPlayerInfo ? mApp->mPlayerInfo->mName : "Player";
	mApp->RegistryReadString("CoopHost", &aHost);
	mApp->RegistryReadString("CoopName", &aName);
	const std::string aTexts[] = { aHost, aName, "" };
	const int aMaxChars[] = { 80, 16, 6 };
	for (int i = 0; i < NUM_EDITS; i++)
	{
		mEdits[i] = CreateEditWidget(i, this, this);
		mEdits[i]->mMaxChars = aMaxChars[i];
		mEdits[i]->mAutoCapFirstLetter = false;
		mEdits[i]->SetText(aTexts[i], true);
	}
	// the frame is drawn in whole tiles, so the width has to match them; the controls are laid out for about 490
	const int aEnds = Sexy::IMAGE_DIALOG_TOPLEFT->mWidth + Sexy::IMAGE_DIALOG_TOPRIGHT->mWidth;
	const int aTile = Sexy::IMAGE_DIALOG_TOPMIDDLE->mWidth;
	const int aWidth = aEnds + (490 - aEnds + aTile / 2) / aTile * aTile;
	Resize((BOARD_WIDTH - aWidth) / 2, (BOARD_HEIGHT - DIALOG_HEIGHT) / 2, aWidth, DIALOG_HEIGHT);
}

CoopDialog::~CoopDialog() = default;

// The stone is drawn in whole pieces, so round the width to match and keep the label centred
static void PlaceButton(LawnStoneButton* theButton, int theX, int theY, int theWidth)
{
	const int aEnds = Sexy::IMAGE_BUTTON_LEFT->mWidth + Sexy::IMAGE_BUTTON_RIGHT->mWidth;
	const int aMiddle = Sexy::IMAGE_BUTTON_MIDDLE->mWidth;
	const int aWidth = aEnds + std::max(0, (theWidth - aEnds + aMiddle / 2) / aMiddle) * aMiddle;
	theButton->Resize(theX + (theWidth - aWidth) / 2, theY, aWidth, 46);
}

void CoopDialog::Resize(int theX, int theY, int theWidth, int theHeight)
{
	LawnDialog::Resize(theX, theY, theWidth, theHeight);
	if (mButtons.empty() || !mEdits[EDIT_CODE])
		return;
	mEdits[EDIT_HOST]->Resize(145, 124, 300, 28);
	mEdits[EDIT_NAME]->Resize(145, 168, 300, 28);
	PlaceButton(Button(BUTTON_STAGE), 135, 206, 160);
	PlaceButton(Button(BUTTON_FEWER), 135, 254, 50);
	PlaceButton(Button(BUTTON_MORE), 245, 254, 50);
	PlaceButton(Button(BUTTON_CREATE), 305, 228, 140);
	mEdits[EDIT_CODE]->Resize(145, 324, 145, 28);
	PlaceButton(Button(BUTTON_JOIN), 305, 314, 140);
	PlaceButton(Button(BUTTON_CLOSE), 170, 414, 150);
	PlaceButton(Button(BUTTON_COPY), 300, 120, 150);
	PlaceButton(Button(BUTTON_LEAVE), 35, 414, 190);
	PlaceButton(Button(BUTTON_START), 255, 414, 190);
}

void CoopDialog::AddedToManager(WidgetManager* theWidgetManager)
{
	LawnDialog::AddedToManager(theWidgetManager);
	for (auto& aButton : mButtons)
		AddWidget(aButton.get());
	for (auto& anEdit : mEdits)
		AddWidget(anEdit.get());
	ShowControls();
}

void CoopDialog::RemovedFromManager(WidgetManager* theWidgetManager)
{
	LawnDialog::RemovedFromManager(theWidgetManager);
	for (auto& aButton : mButtons)
		RemoveWidget(aButton.get());
	for (auto& anEdit : mEdits)
		RemoveWidget(anEdit.get());
}

void CoopDialog::ShowControls()
{
	const Net::NetSession* aSession = mApp->mNetSession.get();
	const int aState = aSession ? 1 + static_cast<int>(aSession->mState) : 0;
	const bool aInRoom = aSession && aSession->mState != Net::NetSession::State::Connecting;
	for (int i = BUTTON_CREATE; i < NUM_BUTTONS_END; i++)
	{
		const bool aRoomButton = i == BUTTON_START || i == BUTTON_COPY || i == BUTTON_LEAVE;
		const bool aVisible = aSession ? i == BUTTON_LEAVE || (aInRoom && aRoomButton) : !aRoomButton;
		Button(i)->SetVisible(aVisible);
	}
	for (auto& anEdit : mEdits)
		anEdit->SetVisible(!aSession);
	Button(BUTTON_START)->SetDisabled(!aInRoom || aSession->mHostId != aSession->mPlayerId);
	Button(BUTTON_STAGE)->SetLabel(StageName(mStage));
	mShownState = aState;
}

void CoopDialog::Update()
{
	LawnDialog::Update();
	if (mApp->mNetSession && mApp->mNetSession->mState == Net::NetSession::State::Failed)
	{
		mMessage = mApp->mNetSession->mError;
		mApp->mNetSession.reset();
	}
	ShowControls();
	MarkDirty();
}

void CoopDialog::Draw(Graphics* g)
{
	LawnDialog::Draw(g);
	const Color aText(224, 187, 98);
	const Color aBright(255, 240, 160);
	auto Label = [&](const std::string& theText, int theX, int theY, const Color& theColor, DrawStringJustification theAlign)
	{
		PvzpDrawString(g, theText, theX, theY, Sexy::FONT_DWARVENTODCRAFT18, theColor, theAlign);
	};

	const Net::NetSession* aSession = mApp->mNetSession.get();
	if (!aSession)
	{
		for (auto& anEdit : mEdits)
			DrawEditBox(g, anEdit.get());
		Label("主机", 120, 146, aText, DrawStringJustification::DS_ALIGN_RIGHT);
		Label("名字", 120, 190, aText, DrawStringJustification::DS_ALIGN_RIGHT);
		Label("场地", 120, 236, aText, DrawStringJustification::DS_ALIGN_RIGHT);
		Label("人数", 120, 284, aText, DrawStringJustification::DS_ALIGN_RIGHT);
		Label(std::to_string(mMaxPlayers), 215, 284, aBright, DrawStringJustification::DS_ALIGN_CENTER);
		Label("房间号", 120, 346, aText, DrawStringJustification::DS_ALIGN_RIGHT);
		Label(mMessage.empty() ? "主机留空，就在这台电脑上开房" : mMessage, mWidth / 2, 396, mMessage.empty() ? aText : Color(255, 120, 90), DrawStringJustification::DS_ALIGN_CENTER);
		return;
	}
	if (aSession->mState == Net::NetSession::State::Connecting)
	{
		Label("正在连接……", mWidth / 2, 250, aBright, DrawStringJustification::DS_ALIGN_CENTER);
		return;
	}

	Label("房间号", 45, 150, aText, DrawStringJustification::DS_ALIGN_LEFT);
	Label(aSession->mCode, 210, 150, aBright, DrawStringJustification::DS_ALIGN_CENTER);
	Label(std::string(StageName(aSession->mStage)) + "   " + std::to_string(aSession->mPlayers.size()) + " / " + std::to_string(aSession->mMaxPlayers) + " 人",
		45, 190, aText, DrawStringJustification::DS_ALIGN_LEFT);
	int aIndex = 0;
	for (const auto& [anId, aPlayer] : aSession->mPlayers)
	{
		if (aIndex == 12)
		{
			Label("……", 60, 398, aText, DrawStringJustification::DS_ALIGN_LEFT);
			break;
		}
		Label(aPlayer.mName + (anId == aSession->mHostId ? " (房主)" : ""), 45 + aIndex % 2 * 210, 226 + aIndex / 2 * 28, aBright, DrawStringJustification::DS_ALIGN_LEFT);
		aIndex++;
	}
}

bool CoopDialog::ParseHost(std::string& theHost, uint16_t& thePort)
{
	theHost = mEdits[EDIT_HOST]->mString;
	thePort = Net::DEFAULT_PORT;
	const size_t aColon = theHost.rfind(':');
	if (aColon != std::string::npos)
	{
		const char* aEnd = theHost.data() + theHost.size();
		const auto aResult = std::from_chars(theHost.data() + aColon + 1, aEnd, thePort);
		if (aResult.ec != std::errc() || aResult.ptr != aEnd || thePort == 0)
			return false;
		theHost.resize(aColon);
	}
	return true;
}

void CoopDialog::ButtonDepress(int theId)
{
	switch (theId)
	{
	case BUTTON_STAGE:
		mStage = mStage % 5 + 1;
		break;
	case BUTTON_FEWER:
		mMaxPlayers = std::max(mMaxPlayers - 1, 1);
		break;
	case BUTTON_MORE:
		mMaxPlayers = std::min(mMaxPlayers + 1, Net::MAX_PLAYERS);
		break;
	case BUTTON_CREATE:
	case BUTTON_JOIN:
	{
		std::string aHost;
		uint16_t aPort;
		mMessage.clear();
		if (!ParseHost(aHost, aPort))
		{
			mMessage = "主机写得不对";
			break;
		}
		const std::string& aName = mEdits[EDIT_NAME]->mString;
		mApp->RegistryWriteString("CoopHost", mEdits[EDIT_HOST]->mString);
		mApp->RegistryWriteString("CoopName", aName);
		if (theId == BUTTON_CREATE)
			mApp->CoopCreateRoom(aHost, aPort, aName, mStage, mMaxPlayers);
		else
			mApp->CoopJoinRoom(aHost, aPort, aName, mEdits[EDIT_CODE]->mString);
		break;
	}
	case BUTTON_START:
		if (mApp->mNetSession)
			mApp->mNetSession->SendStart();
		break;
	case BUTTON_COPY:
		if (mApp->mNetSession)
			mApp->CopyToClipboard(mApp->mNetSession->mCode);
		break;
	case BUTTON_LEAVE:
		mApp->mNetSession.reset();
		break;
	case BUTTON_CLOSE:
		mApp->KillDialog(Dialogs::DIALOG_COOP);
		return;
	default:
		LawnDialog::ButtonDepress(theId);
		return;
	}
	ShowControls();
}

void CoopDialog::KeyDown(KeyCode theKey)
{
	if (theKey == KeyCode::KEYCODE_ESCAPE)
	{
		if (mApp->mNetSession)
			mApp->mNetSession.reset();
		else
			mApp->KillDialog(Dialogs::DIALOG_COOP);
	}
}
