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

#ifndef PVZP_NET_NETSOCKET_H
#define PVZP_NET_NETSOCKET_H

#include <cstdint>
#include <string>
#include <vector>

// Thin non-blocking TCP layer. System headers stay in the .cpp so their macros do not leak into the game.
namespace Net
{
using Socket = intptr_t;
constexpr Socket INVALID = -1;

bool		Startup();
Socket		Listen(uint16_t thePort);
Socket		Accept(Socket theListener);
Socket		Connect(const std::string& theHost, uint16_t thePort); // returns while still connecting
void		Close(Socket& theSocket);
void	FinishSending(Socket theSocket);	// before Close: lets data in flight arrive

struct PollItem
{
	Socket	mSocket = INVALID;
	bool	mWantWrite = false;
	bool	mReadable = false;
	bool	mWritable = false;
	bool	mFailed = false;
};
void		Poll(std::vector<PollItem>& theItems, int theTimeoutMs);

// > 0: bytes moved, 0: would block, < 0: connection is gone
int			Send(Socket theSocket, const uint8_t* theData, size_t theSize);
int			Receive(Socket theSocket, uint8_t* theData, size_t theSize);
}

#endif
