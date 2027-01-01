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

#ifndef PVZP_NET_RELAYSERVER_H
#define PVZP_NET_RELAYSERVER_H

#include "NetProtocol.h"
#include "NetSocket.h"
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace Net
{
// Rooms, turn clock and turn log. Used by the standalone pvz-relay program and by "host on this PC".
class RelayServer
{
public:
	~RelayServer();

	bool	Listen(uint16_t thePort);
	void	Step(int theTimeoutMs);
	bool	RunInThread(uint16_t thePort);
	void	Stop();

	int		mTurnMs = TURN_MS;	// tests run faster

private:
	using Clock = std::chrono::steady_clock;
	struct Room;
	struct Connection
	{
		Socket					mSocket = INVALID;
		std::vector<uint8_t>	mIn;
		std::vector<uint8_t>	mOut;
		Room*					mRoom = nullptr;
		int						mPlayer = -1;
		bool					mDead = false;
		Clock::time_point		mConnectedAt;
		Clock::time_point		mLastHeard;
	};
	struct Player
	{
		std::string			mName;
		Connection*			mConnection = nullptr;
		bool				mLeft = false;
		uint32_t			mToken = 0;
		Clock::time_point	mLostAt;
	};
	struct LoggedTurn
	{
		uint32_t				mTurn;
		std::vector<uint8_t>	mPayload;
	};
	struct Room
	{
		std::string				mCode;
		std::string				mBuild;
		int						mStage = 0;
		int						mMaxPlayers = 2;
		int						mHost = 0;
		bool					mStarted = false;
		uint32_t				mSeed = 0;
		uint32_t				mTurn = 0;			// next turn to close
		Clock::time_point		mNextTurnAt;
		Clock::time_point		mEmptySince;
		std::map<int, Player>	mPlayers;
		std::set<int>			mPausers;
		PauseReason				mPauseReason = PauseReason::Running;
		int						mPausePlayer = 0;
		std::vector<uint8_t>	mPending;			// commands of the open turn
		int						mPendingCount = 0;
		std::vector<LoggedTurn>	mLog;				// only turns with commands
		std::map<uint32_t, std::pair<uint32_t, int>> mHashes;
		bool					mDesyncReported = false;
	};

	bool	HandleMessage(Connection& theConnection, int theType, Reader& theReader);
	bool	HandleHello(Connection& theConnection, bool theCreate, Reader& theReader);
	void	Attach(Connection& theConnection, Room& theRoom, int thePlayer);
	void	AddCommand(Room& theRoom, int thePlayer, const uint8_t* theData, size_t theSize);
	void	SendLog(Room& theRoom, Connection& theConnection);
	void	SendPlayers(Room& theRoom);
	void	UpdatePause(Room& theRoom, bool theForceSend = false);
	void	UpdateRoom(Room& theRoom, Clock::time_point theNow);
	void	Drop(Connection& theConnection);
	void	SendError(Connection& theConnection, ErrorCode theError);
	template <typename Predicate>
	void	Broadcast(Room& theRoom, ServerMsg theType, const std::vector<uint8_t>& thePayload, Predicate&& theFilter);
	void	Broadcast(Room& theRoom, ServerMsg theType, const std::vector<uint8_t>& thePayload);

	Socket										mListener = INVALID;
	std::vector<std::unique_ptr<Connection>>	mConnections;
	std::map<std::string, std::unique_ptr<Room>> mRooms;
	std::random_device							mRandom;
	std::thread									mThread;
	std::atomic<bool>							mStop = false;
};
}

#endif
