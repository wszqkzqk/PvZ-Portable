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

#ifndef PVZP_NET_NETSESSION_H
#define PVZP_NET_NETSESSION_H

#include "NetProtocol.h"
#include "NetSocket.h"
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Net
{
class RelayServer;

// One player's connection to a room, from the lobby until the game ends
class NetSession
{
public:
	enum class State { Connecting, Lobby, Playing, Failed };
	struct PlayerInfo
	{
		std::string	mName;
		bool		mConnected = false;
		int			mCursorX = 0;
		int			mCursorY = 0;
		int			mCursorSeed = 255;
		bool		mHasCursor = false;
	};
	struct TurnCommand
	{
		int						mPlayer;
		std::vector<uint8_t>	mData;
	};

	NetSession();
	~NetSession();

	// An empty host starts a relay inside this process
	bool	Create(const std::string& theHost, uint16_t thePort, const std::string& theBuild, const std::string& theName, int theStage, int theMaxPlayers);
	bool	Join(const std::string& theHost, uint16_t thePort, const std::string& theBuild, const std::string& theName, const std::string& theCode);
	void	Update();		// network I/O; call once per app frame

	void	SendStart();
	void	SendCommand(const Writer& theCommand);
	void	SendPause(bool thePause);
	void	SendCursor(int theX, int theY, int theSeed);
	void	SendHash(uint32_t theTurn, uint32_t theHash);

	int		TicksToRun();	// how many board ticks to simulate in this app frame
	bool	BeginTick(std::vector<TurnCommand>& theCommands);	// true when this tick opens a turn; fills in its commands
	int		BufferedTicks() const;
	bool	IsCatchingUp() const { return BufferedTicks() > 20 * TICKS_PER_TURN; }

	State						mState = State::Connecting;
	std::string					mError;			// UTF-8, ready to show
	std::string					mCode;
	int							mPlayerId = -1;
	int							mHostId = 0;
	int							mStage = 3;
	int							mMaxPlayers = 2;
	uint32_t					mSeed = 0;
	std::map<int, PlayerInfo>	mPlayers;
	PauseReason					mPauseReason = PauseReason::Running;
	int							mPausePlayer = 0;
	int64_t						mDesyncTurn = -1;
	uint32_t					mTurn = 0;		// turn being simulated
	uint32_t					mReplayTurns = 0;	// turns that ran before this player joined
	bool						mReconnecting = false;
	bool						mLostCommands = false;	// set by a reconnection: commands sent just before may never have arrived
#ifdef PVZP_DEBUG
	void	TestDrop() { Fail("test"); }
#endif

private:
	void	SendJoin(const std::string& theCode);
	bool	Open(const std::string& theHost, uint16_t thePort);
	void	Fail(const std::string& theError, bool theMayReconnect = true);
	void	HandleMessage(ServerMsg theType, Reader& theReader);

	std::unique_ptr<RelayServer>	mLocalServer;
	Socket							mSocket = INVALID;
	std::vector<uint8_t>			mIn;
	std::vector<uint8_t>			mOut;
	std::deque<std::vector<TurnCommand>> mTurns;
	int								mTickInTurn = 0;
	bool							mBuffering = true;
	int								mLowestBuffer = 1000;	// of the current observation period
	int								mObservedFrames = 0;
	int								mSurplusTicks = 0;		// buffered without need; adds to the delay of every click
	int								mConnectFrames = 0;
	std::string						mHost, mBuild, mName;
	uint16_t						mPort = 0;
	uint32_t						mToken = 0;		// proves that a reconnection owns the seat
	std::chrono::steady_clock::time_point mLastUpdate, mLastHeard, mLastPing;
	int								mAttempts = 0;
	uint32_t						mReceivedTurns = 0;
	uint32_t						mSkipTurns = 0;		// turns the relay repeats after a reconnection
};
}

#endif
