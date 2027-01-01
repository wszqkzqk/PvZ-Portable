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

#ifndef PVZP_LAWN_WIDGET_COOPDIALOG_H
#define PVZP_LAWN_WIDGET_COOPDIALOG_H

#include "LawnDialog.h"
#include "widget/EditListener.h"
#include <memory>
#include <string>
#include <vector>

class LawnEditWidget;

// Create or join a room, then wait in it until the host starts
class CoopDialog : public LawnDialog, public EditListener
{
public:
	CoopDialog(LawnApp* theApp);
	~CoopDialog() override;

	void	Draw(Graphics* g) override;
	void	Update() override;
	void	Resize(int theX, int theY, int theWidth, int theHeight) override;
	void	AddedToManager(WidgetManager* theWidgetManager) override;
	void	RemovedFromManager(WidgetManager* theWidgetManager) override;
	void	ButtonDepress(int theId) override;
	void	KeyDown(KeyCode theKey) override;
	void	EditWidgetText(int, const std::string&) override {}

	static const char* StageName(int theStage);

private:
	enum { BUTTON_CREATE = 100, BUTTON_JOIN, BUTTON_STAGE, BUTTON_FEWER, BUTTON_MORE, BUTTON_START, BUTTON_COPY, BUTTON_LEAVE, BUTTON_CLOSE, NUM_BUTTONS_END };
	enum { EDIT_HOST, EDIT_NAME, EDIT_CODE, NUM_EDITS };

	LawnStoneButton*	Button(int theId) { return mButtons[theId - BUTTON_CREATE].get(); }
	bool				ParseHost(std::string& theHost, uint16_t& thePort);
	void				ShowControls();

	std::vector<std::unique_ptr<LawnStoneButton>>	mButtons;
	std::unique_ptr<LawnEditWidget>					mEdits[NUM_EDITS];
	int												mStage;
	int												mMaxPlayers;
	std::string										mMessage;
	int												mShownState = -1;
};

#endif
