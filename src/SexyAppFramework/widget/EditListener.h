/*
 * Portions of this file are based on the PopCap Games Framework
 * Copyright (C) 2005-2009 PopCap Games, Inc.
 *
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later AND LicenseRef-PopCap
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

#ifndef PVZP_SEXYAPPFRAMEWORK_WIDGET_EDITLISTENER_H
#define PVZP_SEXYAPPFRAMEWORK_WIDGET_EDITLISTENER_H

#include "Common.h"
#include "misc/KeyCodes.h"

namespace Sexy
{

class EditListener
{
public:
	virtual void			EditWidgetText(int theId, const std::string& theString) = 0;

//	virtual bool			AllowKey(int theId, KeyCode theKey) { return true; }
//	virtual bool			AllowChar(int theId, char theChar) { return true; }
//	virtual bool			AllowText(int theId, const std::string& theText) { return true; }
};

}

#endif //PVZP_SEXYAPPFRAMEWORK_WIDGET_EDITLISTENER_H
