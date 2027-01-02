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

#ifndef PVZP_LAWN_WIDGET_SETUPDIALOG_H
#define PVZP_LAWN_WIDGET_SETUPDIALOG_H

#include "widget/Dialog.h"
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <vector>

class LawnApp;

namespace Sexy
{
class DialogButton;
class Widget;
}

struct SetupRow
{
	Sexy::Widget* mLeft;
	Sexy::Widget* mRight;
	const char* mTitle;
	int mY;
	int mH;
};

struct SetupTaskResult
{
	bool mOk = false;
	std::filesystem::path mStagedRoot;
	std::string mMessage;
	bool mIsAssets = false;
};

class SetupDialog : public Sexy::Dialog
{
public:
	enum ButtonId
	{
		BTN_IMPORT_ASSETS_ZIP = 100,
		BTN_IMPORT_ASSETS_DIR,
		BTN_EXPORT_SAVES,
		BTN_IMPORT_SAVES_ZIP,
		BTN_IMPORT_SAVES_DIR,
		BTN_RECORD_DEMO,
		BTN_PLAY_DEMO,
		BTN_START_GAME,
	};

	LawnApp*						mApp;
	Sexy::Widget*					mBody;
	std::vector<Sexy::DialogButton*>	mButtons;
	Sexy::DialogButton*				mStartButton;
	Sexy::Widget*					mCursorToggle;
	Sexy::Widget*					mAdvancedToggle;
	std::string						mStatus;
	std::vector<SetupRow>			mRows;
	int								mRowH = 0;
	int								mRowStride = 0;
	int								mVisibleRows = 0;
	int								mScrollRow = 0;
	int								mDragStartY = 0;
	int								mDragLastY = 0;
	int								mDragAccum = 0;
	int								mColX = 0;
	int								mColW = 0;
	int								mHeaderY = 0;
	int								mTextY = 0;
	bool							mDragMoved = false;
	bool							mShowAdvanced = false;
	bool							mPicking = false;
	std::future<SetupTaskResult>	mTask;

	SetupDialog(LawnApp* theApp, const std::string& theMessage);
	~SetupDialog() override;

	void					AddedToManager(Sexy::WidgetManager* theWidgetManager) override;
	void					Draw(Sexy::Graphics* g) override;
	void					MouseDown(int theX, int theY, int theBtnNum, int theClickCount) override;
	void					MouseDrag(int theX, int theY) override;
	void					Update() override;
	void					KeyDown(Sexy::KeyCode theKey) override;
	void					MouseWheel(int theDelta) override;

	void					ButtonDepress(int theId) override;
	void					ButtonMouseEnter(int theId) override;
	void					ButtonMouseLeave(int theId) override;
	void					StyleButton(Sexy::DialogButton* theBtn, bool theHover, bool theReady);

	Sexy::DialogButton*		FindButton(int theId) const;
	bool					IsButtonSupported(int theId) const;
	void					UpdateFonts();
	void					Layout();
	void					PositionRows();
	int						MaxScrollRow() const;
	void					ScrollBy(int theRows);
	void					ToggleAdvanced();
	void					BeginDrag();
	void					UpdateDrag();
	bool					IsBusy() const { return mTask.valid() || mPicking; }
	void					RunTask(const std::string& theBusyText, bool theIsAssets, std::function<SetupTaskResult()> theWork);
	void					SetStatus(const std::string& theText);
	void					RefreshState();
	void					ImportAssets(bool theIsZip, const std::string& thePath);
	void					FinishAssetImport(const std::filesystem::path& theStagedRoot, std::string theError);
	void					ImportSaves(bool theIsZip, const std::string& thePath);
	void					ExportSaves(const std::string& thePath);
};

#endif // PVZP_LAWN_WIDGET_SETUPDIALOG_H
