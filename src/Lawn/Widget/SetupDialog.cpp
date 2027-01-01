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

#include "SetupDialog.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <SDL3/SDL.h>

#include "../../LawnApp.h"
#include "FileSystem.h"
#include "graphics/BitmapFont.h"
#include "graphics/Graphics.h"
#include "misc/FileDialog.h"
#include "misc/KeyCodes.h"
#include "misc/ZipFile.h"
#include "paklib/PakInterface.h"
#include "widget/DialogButton.h"
#include "widget/WidgetManager.h"

using namespace Sexy;

static constexpr Color kAccent(78, 204, 163);
static constexpr Color kBg(26, 26, 46);
static constexpr int kTitleGap = 6;
static constexpr char kAssetStageDir[] = "staging_import";
static constexpr char kSaveStageDir[] = "staging_saves_raw";

static int TitleHeight(_Font& theFont)
{
	return theFont.GetHeight() + kTitleGap;
}

static void PickFile(SetupDialog* theDialog, FileDialogKind theKind, std::string_view theDefaultName, std::function<void(const std::string&)> theCallback)
{
	theDialog->mPicking = true;
	ShowFileDialog(theKind, theDefaultName, [theDialog, aCallback = std::move(theCallback)](const std::string& thePath, const std::string& theError) {
		theDialog->mPicking = false;
		if (!theError.empty())
			theDialog->SetStatus("Error: " + theError);
		else if (!thePath.empty())
			aCallback(thePath);
		else
			theDialog->RefreshState();
	});
	theDialog->RefreshState();
}

static bool IsSaveFileName(const std::string& theName)
{
	return (theName.starts_with("user") && theName.ends_with(".dat")) ||
		(theName.starts_with("game") && (theName.ends_with(".dat") || theName.ends_with(".v4")));
}

static bool HasSaveFiles(const std::filesystem::path& theDir)
{
	std::error_code aEc;
	for (const auto& aEntry : std::filesystem::directory_iterator(theDir, aEc))
		if (aEntry.is_regular_file(aEc) && IsSaveFileName(PathToU8(aEntry.path().filename())))
			return true;
	return false;
}

static bool HasAssetRootLayout(const std::filesystem::path& theDir)
{
	std::error_code aEc;
	return std::filesystem::is_regular_file(theDir / "main.pak", aEc) ||
		std::filesystem::is_regular_file(theDir / "properties" / "resources.xml", aEc);
}

static std::filesystem::path FindAssetRoot(const std::filesystem::path& theDir)
{
	if (HasAssetRootLayout(theDir))
		return theDir;
	std::error_code aEc;
	for (const auto& aEntry : std::filesystem::directory_iterator(theDir, aEc))
		if (aEntry.is_directory(aEc) && HasAssetRootLayout(aEntry.path()))
			return aEntry.path();
	return {};
}

static std::filesystem::path FindSaveRoot(const std::filesystem::path& theDir)
{
	if (HasSaveFiles(theDir))
		return theDir;
	if (HasSaveFiles(theDir / "userdata"))
		return theDir / "userdata";
	std::error_code aEc;
	for (const auto& aEntry : std::filesystem::directory_iterator(theDir, aEc))
		if (aEntry.is_directory(aEc))
		{
			if (HasSaveFiles(aEntry.path()))
				return aEntry.path();
			if (HasSaveFiles(aEntry.path() / "userdata"))
				return aEntry.path() / "userdata";
		}
	return {};
}

static bool CopyDirContents(const std::filesystem::path& theSrc, const std::filesystem::path& theDst, bool theSavesOnly = false)
{
	std::error_code aEc;
	std::filesystem::create_directories(theDst, aEc);
	if (aEc)
		return false;
	if (std::filesystem::equivalent(theSrc, theDst, aEc))
		return true;
	const auto aRel = theDst.lexically_relative(theSrc);
	if (!aRel.empty() && *aRel.begin() != "..")
		return false;
	for (const auto& aEntry : std::filesystem::directory_iterator(theSrc, aEc))
	{
		if (theSavesOnly && (!aEntry.is_regular_file(aEc) || !IsSaveFileName(PathToU8(aEntry.path().filename()))))
			continue;
		std::filesystem::copy(aEntry.path(), theDst / aEntry.path().filename(),
			std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, aEc);
		if (aEc)
			return false;
	}
	return !aEc;
}

static bool ReplaceDir(const std::filesystem::path& theStaged, const std::filesystem::path& theDest)
{
	namespace fs = std::filesystem;
	std::error_code aEc;
	fs::path aBackup = theDest;
	aBackup += ".bak";
	fs::remove_all(aBackup, aEc);

	const bool aHadDest = fs::exists(theDest, aEc);
	if (aHadDest)
	{
		fs::rename(theDest, aBackup, aEc);
		if (aEc)
			return false;
	}

	fs::rename(theStaged, theDest, aEc);
	if (!aEc)
	{
		fs::remove_all(aBackup, aEc);
		return true;
	}
	if (aHadDest)
		fs::rename(aBackup, theDest, aEc);
	return false;
}

class SetupDisclosure final : public Widget
{
public:
	SetupDialog* mSetup;

	explicit SetupDisclosure(SetupDialog* theSetup) : mSetup(theSetup)
	{
		mDoFinger = true;
	}

	void Draw(Graphics* g) override
	{
		g->SetFont(mSetup->mLinesFont.get());
		g->SetColor(mIsOver ? kAccent : Color(150, 156, 172));
		const std::string aLabel = mSetup->mShowAdvanced ? "v Advanced" : "> Advanced";
		const int aBaseline = (mHeight + mSetup->mLinesFont->GetAscent()) / 2;
		g->DrawString(aLabel, (mWidth - mSetup->mLinesFont->StringWidth(aLabel)) / 2, aBaseline);
	}

	void MouseDown(int, int, int, int) override
	{
		mSetup->BeginDrag();
	}

	void MouseDrag(int, int) override
	{
		mSetup->UpdateDrag();
	}

	void MouseUp(int, int, int, int) override
	{
		if (!mSetup->mDragMoved && !mSetup->IsBusy() && mIsOver && mWidgetManager->mHasFocus)
			mSetup->ToggleAdvanced();
	}

	void MouseEnter() override { MarkDirty(); }
	void MouseLeave() override { MarkDirty(); }
};

class SetupButton final : public DialogButton
{
public:
	SetupDialog* mSetup;

	SetupButton(int theId, SetupDialog* theSetup)
		: DialogButton(nullptr, theId, theSetup), mSetup(theSetup)
	{
	}

	void MouseDown(int theX, int theY, int theBtnNum, int theClickCount) override
	{
		mSetup->BeginDrag();
		ButtonWidget::MouseDown(theX, theY, theBtnNum, theClickCount);
	}

	void MouseDrag(int, int) override
	{
		mSetup->UpdateDrag();
	}
};

class SetupToggle final : public Widget
{
public:
	SetupDialog* mSetup;

	explicit SetupToggle(SetupDialog* theSetup) : mSetup(theSetup)
	{
		mDoFinger = true;
	}

	void Draw(Graphics* g) override
	{
		const int aBox = mSetup->mWidth < mSetup->mHeight ? 24 : 20;
		const int aBoxY = (mHeight - aBox) / 2;
		g->SetColor(kAccent);
		g->FillRect(0, aBoxY, aBox, aBox);
		g->SetColor(kBg);
		g->FillRect(1, aBoxY + 1, aBox - 2, aBox - 2);
		if (mSetup->mApp->mGameCursorOverride.value_or(mSetup->mApp->mGameCursorPref))
		{
			g->SetColor(kAccent);
			const int aThick = std::max(2, aBox / 10);
			for (int i = 0; i < aThick; ++i)
			{
				const int aDy = i - aThick / 2;
				g->DrawLine(aBox * 22 / 100, aBoxY + aBox * 50 / 100 + aDy, aBox * 42 / 100, aBoxY + aBox * 70 / 100 + aDy);
				g->DrawLine(aBox * 42 / 100, aBoxY + aBox * 70 / 100 + aDy, aBox * 78 / 100, aBoxY + aBox * 28 / 100 + aDy);
			}
		}

		g->SetFont(mSetup->mLinesFont.get());
		g->SetColor(mSetup->mColors.mLines);
		g->DrawString("Show in-game cursor", aBox + 10, aBoxY + (aBox + mSetup->mLinesFont->GetAscent()) / 2);
	}

	void MouseDown(int, int, int, int) override
	{
		mSetup->BeginDrag();
	}

	void MouseDrag(int, int) override
	{
		mSetup->UpdateDrag();
	}

	void MouseUp(int, int, int, int) override
	{
		if (!mSetup->mDragMoved && !mSetup->IsBusy() && mIsOver && mWidgetManager->mHasFocus)
			mSetup->mApp->ToggleGameDrawnCursor();
	}
};

class SetupBody final : public Widget
{
public:
	SetupDialog* mSetup;

	explicit SetupBody(SetupDialog* theSetup) : mSetup(theSetup)
	{
		mHasAlpha = true;
	}

	void Draw(Graphics* g) override
	{
		const auto& aRows = mSetup->mRows;
		const int aOffsetY = -aRows[mSetup->mScrollRow].mY;
		g->SetFont(mSetup->mLinesFont.get());
		g->SetColor(mSetup->mColors.mHeader);
		for (int i = mSetup->mScrollRow; i < mSetup->mScrollRow + mSetup->mVisibleRows; ++i)
			if (aRows[i].mTitle)
				g->DrawString(aRows[i].mTitle, 0, aRows[i].mY + aOffsetY + mSetup->mLinesFont->GetAscent());

		const int aContentH = aRows.back().mY + aRows.back().mH;
		if (aContentH > mHeight)
		{
			const int aTrackX = mWidth - 6;
			g->SetColor(Color(43, 43, 64));
			g->FillRect(aTrackX, 0, 4, mHeight);
			const int aThumbH = std::max(24, mHeight * mHeight / aContentH);
			const int aMaxScrollY = std::max(1, aContentH - mHeight);
			const int aThumbY = std::min(mHeight - aThumbH, (mHeight - aThumbH) * -aOffsetY / aMaxScrollY);
			g->SetColor(kAccent);
			g->FillRect(aTrackX, aThumbY, 4, aThumbH);
		}
	}

	void MouseDown(int, int, int, int) override
	{
		mSetup->BeginDrag();
	}

	void MouseDrag(int, int) override
	{
		mSetup->UpdateDrag();
	}
};

SetupDialog::SetupDialog(LawnApp* theApp, const std::string& theMessage)
	: Dialog(nullptr, nullptr, Dialogs::DIALOG_SETUP, true, "PvZ Portable Setup", "", "", BUTTONS_NONE),
	  mApp(theApp),
	  mBody(new SetupBody(this)),
	  mStartButton(new SetupButton(BTN_START_GAME, this)),
	  mCursorToggle(new SetupToggle(this)),
	  mAdvancedToggle(new SetupDisclosure(this)),
	  mStatus(theMessage)
{
	SetColors({kAccent, Color(225, 225, 225), kAccent, kAccent, kAccent, kBg, Color(88, 96, 128)});

	auto addButton = [&](int theId, const std::string& theLabel) {
		auto* aBtn = new SetupButton(theId, this);
		aBtn->mLabel = theLabel;
		aBtn->mVisible = false;
		mButtons.push_back(aBtn);
	};

	addButton(BTN_IMPORT_ASSETS_ZIP, "Import from ZIP");
	addButton(BTN_IMPORT_ASSETS_DIR, "Import from Folder");
	addButton(BTN_EXPORT_SAVES, "Export ZIP");
	addButton(BTN_IMPORT_SAVES_ZIP, "Import from ZIP");
	addButton(BTN_IMPORT_SAVES_DIR, "Import from Folder");
	addButton(BTN_RECORD_DEMO, "Record...");
	addButton(BTN_PLAY_DEMO, "Play...");

	mStartButton->mLabel = "Start Game";
	mStartButton->mVisible = false;

	RefreshState();
}

SetupDialog::~SetupDialog()
{
	if (mTask.valid())
	{
		mTask.wait();
		std::error_code aEc;
		std::filesystem::remove_all(PathFromU8(GetAppDataPath(kAssetStageDir)), aEc);
		std::filesystem::remove_all(PathFromU8(GetAppDataPath(kSaveStageDir)), aEc);
	}
	RemoveAllWidgets(true, true);
}

void SetupDialog::AddedToManager(WidgetManager* theWidgetManager)
{
	Dialog::AddedToManager(theWidgetManager);
	AddWidget(mBody);
	for (auto* aBtn : mButtons)
		mBody->AddWidget(aBtn);
	mBody->AddWidget(mAdvancedToggle);
	AddWidget(mCursorToggle);
	AddWidget(mStartButton);
}

void SetupDialog::Draw(Graphics* g)
{
	g->SetColor(kBg);
	g->FillRect(0, 0, mWidth, mHeight);

	g->SetFont(mHeaderFont.get());
	g->SetColor(mColors.mHeader);
	const int aTitleX = mColX + (mColW - mHeaderFont->StringWidth(mDialogHeader)) / 2;
	g->DrawString(mDialogHeader, aTitleX, mHeaderY + mHeaderFont->GetAscent());

	g->SetFont(mLinesFont.get());
	g->SetColor(mColors.mLines);
	WriteWordWrapped(g, Rect(mColX, mTextY, mColW, 0), mDialogLines, mLinesFont->GetLineSpacing(), 0);
}

void SetupDialog::MouseDown(int, int, int, int)
{
	BeginDrag();
}

void SetupDialog::MouseDrag(int, int)
{
	UpdateDrag();
}

void SetupDialog::StyleButton(DialogButton* theBtn, bool theHover, bool theReady)
{
	if (theBtn->mDisabled)
	{
		const Color aMuted(74, 80, 98);
		theBtn->SetColors({Color(130, 136, 148), Color(130, 136, 148), aMuted, aMuted, Color(48, 51, 68), Color(48, 51, 68)});
		return;
	}

	const bool aFooter = theBtn->mId == BTN_START_GAME;
	const bool aAssetBtn = theBtn->mId == BTN_IMPORT_ASSETS_ZIP || theBtn->mId == BTN_IMPORT_ASSETS_DIR;

	const bool aPrimary = aFooter || (aAssetBtn && !theReady);
	const Color aBorder = theHover || aPrimary ? kAccent : Color(96, 118, 148);
	const Color aBg = aPrimary ? (theHover ? Color(110, 228, 184) : kAccent)
		: (theHover ? Color(66, 76, 106) : (aAssetBtn ? Color(35, 37, 55) : Color(44, 46, 68)));
	const Color aLabel = aPrimary ? Color(12, 28, 22) : Color(240, 240, 240);
	theBtn->SetColors({aLabel, aPrimary ? Color(0, 0, 0) : Color(255, 255, 255), aBorder, aBorder, aBg, aBg});
}

void SetupDialog::ButtonMouseEnter(int theId)
{
	if (DialogButton* aBtn = FindButton(theId))
		StyleButton(aBtn, true, mApp->HasValidResources());
}

void SetupDialog::ButtonMouseLeave(int theId)
{
	if (DialogButton* aBtn = FindButton(theId))
		StyleButton(aBtn, false, mApp->HasValidResources());
}

DialogButton* SetupDialog::FindButton(int theId) const
{
	if (theId == BTN_START_GAME)
		return mStartButton;
	for (auto* aBtn : mButtons)
		if (aBtn->mId == theId)
			return aBtn;
	return nullptr;
}

bool SetupDialog::IsButtonSupported(int theId) const
{
	switch (theId)
	{
		case BTN_IMPORT_ASSETS_DIR:
		case BTN_IMPORT_SAVES_DIR:
			return IsFileDialogSupported(FileDialogKind::OpenFolder);
		default:
			return true;
	}
}

void SetupDialog::UpdateFonts()
{
	const int aScale = (mApp->mWidth < mApp->mHeight && mApp->mWidth >= 420) ? 2 : 1;
	if (!mLinesFont || mLinesFont->GetHeight() != 16 * aScale)
	{
		mLinesFont = std::make_unique<BitmapFont>(aScale);
		for (auto* aBtn : mButtons)
			aBtn->SetFont(mLinesFont.get());
		mStartButton->SetFont(mLinesFont.get());
	}
	const int aHeaderScale = mApp->mWidth >= 340 ? 2 : 1;
	if (!mHeaderFont || mHeaderFont->GetHeight() != 16 * aHeaderScale)
	{
		if (aHeaderScale == aScale)
			mHeaderFont.reset(mLinesFont->Duplicate());
		else
			mHeaderFont = std::make_unique<BitmapFont>(aHeaderScale);
	}
}

void SetupDialog::Layout()
{
	const int aAvailW = mApp->mWidth;
	const int aAvailH = mApp->mHeight;
	const bool aPortrait = aAvailW < aAvailH;

	mColW = std::min(560, std::max(120, aAvailW - 48));
	mColX = (aAvailW - mColW) / 2;

	mRowH = aPortrait ? 44 : 34;
	const int aRowGap = aPortrait ? 10 : 8;
	mRowStride = mRowH + aRowGap;
	const int aBtnH = aPortrait ? 44 : 36;
	const int aPadY = aPortrait ? 28 : 24;
	const int aFooterH = mRowH + 4 + aBtnH + 12;
	const bool aReady = mApp->HasValidResources();

	FindButton(BTN_IMPORT_ASSETS_ZIP)->mLabel = aReady ? "Re-import from ZIP" : "Import from ZIP";
	FindButton(BTN_IMPORT_ASSETS_DIR)->mLabel = aReady ? "Re-import from Folder" : "Import from Folder";

	Graphics g;
	g.SetFont(mLinesFont.get());
	const int aTextH = GetWordWrappedHeight(&g, mColW, mDialogLines, mLinesFont->GetLineSpacing());
	const int aHeaderH = mHeaderFont->GetHeight() + 10 + aTextH + 16;

	mRows.clear();
	int aContentH = 0;
	const int aTitleH = TitleHeight(*mLinesFont);
	const int aGroupGap = aPortrait ? 16 : 12;
	const char* aPendingTitle = nullptr;
	auto addRow = [&](const char* theTitle, Widget* theLeft, Widget* theRight = nullptr) {
		if (theTitle)
			aPendingTitle = theTitle;
		if (!theLeft && !theRight)
			return;
		const bool aNewGroup = aPendingTitle != nullptr;
		if (aContentH > 0)
			aContentH += aNewGroup ? aGroupGap : aRowGap;
		const int aRowTitleH = aNewGroup ? aTitleH : 0;
		mRows.push_back({theLeft, theRight, aPendingTitle, aContentH, aRowTitleH + mRowH});
		aContentH += aRowTitleH + mRowH;
		aPendingTitle = nullptr;
	};
	auto addBtnRow = [&](const char* theTitle, int theLeft, int theRight = -1) {
		addRow(theTitle, IsButtonSupported(theLeft) ? FindButton(theLeft) : nullptr,
			theRight >= 0 && IsButtonSupported(theRight) ? FindButton(theRight) : nullptr);
	};

	if (aPortrait)
	{
		addBtnRow("Game Assets", BTN_IMPORT_ASSETS_ZIP);
		addBtnRow(nullptr, BTN_IMPORT_ASSETS_DIR);
	}
	else
		addBtnRow("Game Assets", BTN_IMPORT_ASSETS_ZIP, BTN_IMPORT_ASSETS_DIR);

	addRow(nullptr, mAdvancedToggle);
	if (mShowAdvanced)
	{
		if (aPortrait)
		{
			addBtnRow("Saves", BTN_IMPORT_SAVES_ZIP);
			addBtnRow(nullptr, BTN_IMPORT_SAVES_DIR);
			addBtnRow(nullptr, BTN_EXPORT_SAVES);
			addBtnRow("Replays (.dmo)", BTN_RECORD_DEMO);
			addBtnRow(nullptr, BTN_PLAY_DEMO);
		}
		else
		{
			addBtnRow("Saves", BTN_IMPORT_SAVES_ZIP, BTN_IMPORT_SAVES_DIR);
			addBtnRow(nullptr, BTN_EXPORT_SAVES);
			addBtnRow("Replays (.dmo)", BTN_RECORD_DEMO, BTN_PLAY_DEMO);
		}
	}

	const int aAvailBodyH = std::max(0, aAvailH - aPadY * 2 - aHeaderH - aFooterH);
	const int aBodyH = std::min(aContentH, aAvailBodyH);
	const int aTop = std::min(
		aContentH <= aAvailBodyH ? std::max(aPadY, (aAvailH - aHeaderH - aBodyH - aFooterH) / 2) : aPadY,
		aAvailH - aPadY - aHeaderH - aBodyH - aFooterH);

	mHeaderY = aTop;
	mTextY = aTop + mHeaderFont->GetHeight() + 10;
	const int aBodyY = aTop + aHeaderH;
	mBody->Resize(mColX, aBodyY, mColW, aBodyH);

	const int aFooterY = aBodyY + aBodyH + 12;
	mCursorToggle->SetVisible(true);
	mCursorToggle->Resize(mColX, aFooterY, mColW, mRowH);

	mStartButton->SetVisible(true);
	mStartButton->Resize(mColX, aFooterY + mRowH + 4, mColW, aBtnH);
	for (auto* aBtn : mButtons)
	{
		const bool aNeedsAssets = aBtn->mId == BTN_RECORD_DEMO || aBtn->mId == BTN_PLAY_DEMO;
		aBtn->SetDisabled(IsBusy() || (aNeedsAssets && !aReady));
		StyleButton(aBtn, aBtn->mIsOver, aReady);
	}
	mStartButton->SetDisabled(IsBusy() || !aReady);
	StyleButton(mStartButton, mStartButton->mIsOver, aReady);

	Resize(0, 0, aAvailW, aAvailH);
	mScrollRow = std::clamp(mScrollRow, 0, MaxScrollRow());
	PositionRows();
}

void SetupDialog::PositionRows()
{
	const int aTotalRows = static_cast<int>(mRows.size());
	const int aContentH = mRows.back().mY + mRows.back().mH;
	const int aContentW = mBody->mWidth - (aContentH > mBody->mHeight ? 12 : 0);
	const int aHalf = (aContentW - 12) / 2;
	const int aOffsetY = -mRows[mScrollRow].mY;
	const int aTitlePad = TitleHeight(*mLinesFont);

	for (auto* aBtn : mButtons)
		aBtn->SetVisible(false);
	mAdvancedToggle->SetVisible(false);

	mVisibleRows = 0;
	for (int i = mScrollRow; i < aTotalRows; ++i)
	{
		const auto& aRow = mRows[i];
		const int aY = aRow.mY + aOffsetY + (aRow.mTitle ? aTitlePad : 0);
		const int aBtnH = std::min(mRowH, mBody->mHeight - aY);
		if (aBtnH <= 0)
			break;
		++mVisibleRows;
		if (aRow.mLeft)
		{
			aRow.mLeft->SetVisible(true);
			aRow.mLeft->Resize(0, aY, aRow.mRight ? aHalf : aContentW, aBtnH);
		}
		if (aRow.mRight)
		{
			aRow.mRight->SetVisible(true);
			aRow.mRight->Resize(aHalf + 12, aY, aContentW - aHalf - 12, aBtnH);
		}
	}
	MarkDirty();
}

int SetupDialog::MaxScrollRow() const
{
	const int aTotalRows = static_cast<int>(mRows.size());
	const int aContentH = mRows.back().mY + mRows.back().mH;
	int aMaxRow = 0;
	while (aMaxRow + 1 < aTotalRows && aContentH - mRows[aMaxRow].mY > mBody->mHeight)
		++aMaxRow;
	return aMaxRow;
}

void SetupDialog::ScrollBy(int theRows)
{
	const int aNewRow = std::clamp(mScrollRow + theRows, 0, MaxScrollRow());
	if (aNewRow == mScrollRow)
		return;
	mScrollRow = aNewRow;
	PositionRows();
}

void SetupDialog::ToggleAdvanced()
{
	mShowAdvanced = !mShowAdvanced;
	Layout();
}

void SetupDialog::BeginDrag()
{
	mDragStartY = mDragLastY = mWidgetManager->mLastMouseY;
	mDragAccum = 0;
	mDragMoved = false;
}

void SetupDialog::UpdateDrag()
{
	if (mBody->mHeight <= 0 || static_cast<int>(mRows.size()) <= mVisibleRows)
		return;

	const int aY = mWidgetManager->mLastMouseY;
	if (!mDragMoved)
	{
		if (std::abs(aY - mDragStartY) < 8)
			return;
		mDragMoved = true;
		if (Widget* aDown = mWidgetManager->mLastDownWidget)
		{
			aDown->mIsDown = false;
			aDown->MarkDirty();
		}
	}

	mDragAccum += mDragLastY - aY;
	mDragLastY = aY;
	const int aRows = mDragAccum / mRowStride;
	if (aRows != 0)
	{
		mDragAccum -= aRows * mRowStride;
		ScrollBy(aRows);
	}
}

void SetupDialog::Update()
{
	Dialog::Update();
	if (mTask.valid() && mTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		const auto aResult = mTask.get();
		if (aResult.mIsAssets)
			FinishAssetImport(aResult.mStagedRoot, aResult.mOk ? "" : aResult.mMessage);
		else
			SetStatus(aResult.mOk ? aResult.mMessage : "Error: " + aResult.mMessage);
	}
	if (mWidgetManager->mDownButtons == 0)
		mDragMoved = false;
	if (mApp->mWidth != mWidth || mApp->mHeight != mHeight)
	{
		UpdateFonts();
		Layout();
	}
}

void SetupDialog::KeyDown(KeyCode theKey)
{
	if (IsBusy())
		return;

	switch (theKey)
	{
		case KeyCode::KEYCODE_UP:
			ScrollBy(-1);
			break;
		case KeyCode::KEYCODE_DOWN:
			ScrollBy(1);
			break;
		case KeyCode::KEYCODE_PRIOR:
			ScrollBy(-mVisibleRows);
			break;
		case KeyCode::KEYCODE_NEXT:
			ScrollBy(mVisibleRows);
			break;
		case KeyCode::KEYCODE_HOME:
			ScrollBy(-static_cast<int>(mRows.size()));
			break;
		case KeyCode::KEYCODE_END:
			ScrollBy(static_cast<int>(mRows.size()));
			break;
		default:
			break;
	}
}

void SetupDialog::MouseWheel(int theDelta)
{
	ScrollBy(-theDelta);
}

void SetupDialog::SetStatus(const std::string& theText)
{
	mStatus = theText;
	RefreshState();
}

void SetupDialog::RefreshState()
{
	UpdateFonts();
	mDialogLines = mApp->HasValidResources()
		? "Game assets are ready."
		: "Game assets not found.\nProvide main.pak and properties/ from PvZ GOTY Edition.";
	if (!mStatus.empty())
		mDialogLines += "\n" + mStatus;

	Layout();
}

void SetupDialog::RunTask(const std::string& theBusyText, bool theIsAssets, std::function<SetupTaskResult()> theWork)
{
	if (IsBusy())
		return;
	mStatus = theBusyText;
	mTask = std::async(std::launch::async, [theIsAssets, aWork = std::move(theWork)]() -> SetupTaskResult {
		try
		{
			auto aResult = aWork();
			aResult.mIsAssets = theIsAssets;
			return aResult;
		}
		catch (const std::exception& aEx)
		{
			return {false, {}, aEx.what(), theIsAssets};
		}
	});
	RefreshState();
}

void SetupDialog::ImportAssets(bool theIsZip, const std::string& thePath)
{
	RunTask("Importing game assets...", true, [aIsZip = theIsZip, aPath = thePath, aStageDir = PathFromU8(GetAppDataPath(kAssetStageDir))]() -> SetupTaskResult {
		namespace fs = std::filesystem;
		std::error_code aEc;
		fs::remove_all(aStageDir, aEc);

		std::string aError;
		fs::path aSrcRoot;
		if (aIsZip)
		{
			if (ExtractZip(aPath, aStageDir, &aError))
			{
				aSrcRoot = FindAssetRoot(aStageDir);
				if (aSrcRoot.empty())
					aError = "Archive does not contain valid main.pak and properties/.";
			}
		}
		else
		{
			const fs::path aFound = FindAssetRoot(PathFromU8(aPath));
			if (aFound.empty())
				aError = "Folder does not contain valid main.pak and properties/.";
			else if (!CopyDirContents(aFound, aStageDir))
				aError = "Failed to copy game assets.";
			else
				aSrcRoot = aStageDir;
		}
		if (aError.empty() && !LawnApp::IsValidResourceDir(PathToU8(aSrcRoot)))
		{
			aError = "Invalid main.pak or properties/resources.xml.";
			aSrcRoot.clear();
		}
		return {aError.empty(), aSrcRoot, aError};
	});
}

void SetupDialog::FinishAssetImport(const std::filesystem::path& theStagedRoot, std::string theError)
{
	namespace fs = std::filesystem;
	const auto aStageDir = PathFromU8(GetAppDataPath(kAssetStageDir));
	const auto aDestDir = PathFromU8(GetAppDataPath("resources"));
	std::error_code aEc;

	bool aOk = theError.empty();
	bool aUnloadedPak = false;
	if (aOk)
	{
		if (RemoveTrailingSlash(GetResourceFolder()) == RemoveTrailingSlash(PathToU8(aDestDir)))
		{
			// Windows locks open main.pak files in low-memory mode.
			gPakInterface->Clear();
			aUnloadedPak = true;
		}
		aOk = ReplaceDir(theStagedRoot, aDestDir);
		if (!aOk)
			theError = "Failed to store imported resources.";
	}
	fs::remove_all(aStageDir, aEc);

	if (aOk)
	{
		mApp->UseResourceDir(GetAppDataPath("resources"));
		SetStatus("Game assets imported successfully.");
	}
	else
	{
		if (aUnloadedPak)
			mApp->UseResourceDir(GetResourceFolder());
		SetStatus("Error: " + theError);
	}
}

void SetupDialog::ImportSaves(bool theIsZip, const std::string& thePath)
{
	RunTask("Importing save data...", false, [aIsZip = theIsZip, aPath = thePath]() -> SetupTaskResult {
		namespace fs = std::filesystem;
		const auto aRawDir = PathFromU8(GetAppDataPath(kSaveStageDir));
		const auto aUserDir = PathFromU8(GetAppDataPath("userdata"));
		std::error_code aEc;
		fs::remove_all(aRawDir, aEc);

		std::string aError;
		fs::path aSrcRoot;
		if (aIsZip)
		{
			if (ExtractZip(aPath, aRawDir, &aError))
			{
				aSrcRoot = FindSaveRoot(aRawDir);
				if (aSrcRoot.empty())
					aError = "Archive does not contain valid save files.";
			}
		}
		else
		{
			aSrcRoot = FindSaveRoot(PathFromU8(aPath));
			if (aSrcRoot.empty())
				aError = "Folder does not contain valid save files.";
		}

		const bool aOk = !aSrcRoot.empty() && CopyDirContents(aSrcRoot, aUserDir, true);
		if (!aOk && aError.empty())
			aError = "Failed to copy save files.";
		fs::remove_all(aRawDir, aEc);
		return {aOk, {}, aOk ? "Save data imported successfully." : aError};
	});
}

void SetupDialog::ExportSaves(const std::string& thePath)
{
	RunTask("Exporting save data...", false, [aPath = thePath]() -> SetupTaskResult {
		std::string aError;
		const bool aOk = WriteZip(aPath, PathFromU8(GetAppDataPath("userdata")), &aError);
		return {aOk, {}, aOk ? "Save data exported successfully." : aError};
	});
}

void SetupDialog::ButtonDepress(int theId)
{
	if (mDragMoved || IsBusy())
	{
		mDragMoved = false;
		return;
	}

	switch (theId)
	{
		case BTN_START_GAME:
			mApp->mStartGameRequested = true;
			break;

		case BTN_RECORD_DEMO:
		{
			const time_t aNow = time(nullptr);
			const tm aTM = *localtime(&aNow);
			const std::string aName = std::format("pvzp-{:04d}{:02d}{:02d}-{:02d}{:02d}{:02d}.dmo",
				aTM.tm_year + 1900, aTM.tm_mon + 1, aTM.tm_mday, aTM.tm_hour, aTM.tm_min, aTM.tm_sec);
			PickFile(this, FileDialogKind::SaveDemo, aName, [this](const std::string& thePath) {
				mApp->mPendingDemo = LawnApp::PendingDemoSession{true, thePath};
			});
			break;
		}

		case BTN_PLAY_DEMO:
			PickFile(this, FileDialogKind::OpenDemo, "", [this](const std::string& thePath) {
				mApp->mPendingDemo = LawnApp::PendingDemoSession{false, thePath};
			});
			break;

		case BTN_IMPORT_ASSETS_ZIP:
		case BTN_IMPORT_ASSETS_DIR:
		{
			const bool aIsZip = theId == BTN_IMPORT_ASSETS_ZIP;
			PickFile(this, aIsZip ? FileDialogKind::OpenZip : FileDialogKind::OpenFolder, "", [this, aIsZip](const std::string& thePath) {
				ImportAssets(aIsZip, thePath);
			});
			break;
		}

		case BTN_EXPORT_SAVES:
			PickFile(this, FileDialogKind::SaveZip, "pvz-portable-savedata.zip", [this](const std::string& thePath) {
				ExportSaves(thePath);
			});
			break;

		case BTN_IMPORT_SAVES_ZIP:
		case BTN_IMPORT_SAVES_DIR:
		{
			const bool aIsZip = theId == BTN_IMPORT_SAVES_ZIP;
			PickFile(this, aIsZip ? FileDialogKind::OpenZip : FileDialogKind::OpenFolder, "", [this, aIsZip](const std::string& thePath) {
				ImportSaves(aIsZip, thePath);
			});
			break;
		}
	}
}
