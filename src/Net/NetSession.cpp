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

#include "NetSession.h"
#include "RelayServer.h"
#include <algorithm>

using namespace Net;

static constexpr int CONNECT_TIMEOUT_FRAMES = 1000;
static constexpr int RETRY_FRAMES = 200;
static constexpr int MAX_ATTEMPTS = 25;
static constexpr int JITTER_TURNS = 2;	// refill to this many turns after running dry

NetSession::NetSession() = default;

NetSession::~NetSession()
{
	if (mState == State::Playing && !mReconnecting && mSocket != INVALID)
	{
		AppendFrame(mOut, ClientMsg::Leave, {});
		Send(mSocket, mOut.data(), mOut.size());
		FinishSending(mSocket);
	}
	Close(mSocket);
}

void NetSession::Fail(const std::string& theError, bool theMayReconnect)
{
	if (mState == State::Playing && theMayReconnect && mAttempts < MAX_ATTEMPTS)
	{
		Close(mSocket);
		mSocket = INVALID;
		mIn.clear();
		mOut.clear();
		mReconnecting = true;
		mConnectFrames = 0;
		return;
	}
	mState = State::Failed;
	if (mError.empty())
		mError = theError;
	Close(mSocket);
}

bool NetSession::Open(const std::string& theHost, uint16_t thePort)
{
	if (!Startup())
	{
		Fail("网络无法使用");
		return false;
	}
	mSocket = Connect(theHost.empty() ? "127.0.0.1" : theHost, thePort);
	if (mSocket == INVALID)
	{
		Fail("找不到主机");
		return false;
	}
	return true;
}

void NetSession::SendJoin(const std::string& theCode)
{
	AppendFrame(mOut, ClientMsg::Join, Writer().U8(PROTOCOL_VERSION).Str(mBuild).Str(theCode).Str(mName).U32(mToken).mData);
}

bool NetSession::Create(const std::string& theHost, uint16_t thePort, const std::string& theBuild, const std::string& theName, int theStage, int theMaxPlayers)
{
	if (theHost.empty())
	{
		mLocalServer = std::make_unique<RelayServer>();
		if (!mLocalServer->RunInThread(thePort))
		{
			Fail("端口被占用，无法开房");
			return false;
		}
	}
	mHost = theHost;
	mPort = thePort;
	mBuild = theBuild;
	mName = theName;
	if (!Open(theHost, thePort))
		return false;
	AppendFrame(mOut, ClientMsg::Create, Writer().U8(PROTOCOL_VERSION).Str(theBuild).U8(theStage).U8(theMaxPlayers).Str(theName).mData);
	return true;
}

bool NetSession::Join(const std::string& theHost, uint16_t thePort, const std::string& theBuild, const std::string& theName, const std::string& theCode)
{
	mHost = theHost;
	mPort = thePort;
	mBuild = theBuild;
	mName = theName;
	if (!Open(theHost, thePort))
		return false;
	SendJoin(theCode);
	return true;
}

void NetSession::Update()
{
	const auto aNow = std::chrono::steady_clock::now();
	if (mSocket == INVALID || aNow - mLastUpdate > std::chrono::seconds(1))
		mLastHeard = aNow;	// not connected, or this program itself stood still
	mLastUpdate = aNow;
	if (mSocket == INVALID)
	{
		if (!mReconnecting || ++mConnectFrames < RETRY_FRAMES)
			return;
		mConnectFrames = 0;
		mAttempts++;
		if (!Open(mHost, mPort))
			return;
		SendJoin(mCode);
	}
	if ((mState == State::Connecting || mReconnecting) && ++mConnectFrames > CONNECT_TIMEOUT_FRAMES)
	{
		Fail("连接超时");
		return;
	}

	std::vector<PollItem> anItems{ { mSocket, !mOut.empty() } };
	Poll(anItems, 0);
	if (anItems[0].mFailed)
	{
		Fail(mState == State::Connecting ? "无法连接到主机" : "与主机的连接已断开");
		return;
	}
	if (anItems[0].mReadable)
	{
		uint8_t aBuffer[16384];
		int aSize;
		while ((aSize = Receive(mSocket, aBuffer, sizeof(aBuffer))) > 0)
		{
			mIn.insert(mIn.end(), aBuffer, aBuffer + aSize);
			mLastHeard = aNow;
		}
		ConsumeFrames(mIn, [this](int theType, Reader& theReader) { HandleMessage(static_cast<ServerMsg>(theType), theReader); return mState != State::Failed; });
		if (aSize < 0 && mState != State::Failed)
			Fail("与主机的连接已断开");
	}
	if (mSocket != INVALID && mState != State::Connecting && !mReconnecting)
	{
		if (aNow - mLastHeard > std::chrono::milliseconds(SILENCE_MS))
		{
			Fail("与主机的连接已断开");
			return;
		}
		if (aNow - mLastPing > std::chrono::milliseconds(PING_MS))
		{
			mLastPing = aNow;
			AppendFrame(mOut, ClientMsg::Ping, {});
		}
	}
	if (mSocket != INVALID && anItems[0].mWritable && !mOut.empty())
	{
		const int aSize = Send(mSocket, mOut.data(), mOut.size());
		if (aSize < 0)
			Fail("与主机的连接已断开");
		else
			mOut.erase(mOut.begin(), mOut.begin() + aSize);
	}
}

void NetSession::HandleMessage(ServerMsg theType, Reader& theReader)
{
	switch (theType)
	{
	case ServerMsg::Welcome:
		mCode = theReader.Str();
		mPlayerId = theReader.U8();
		mStage = std::clamp(theReader.U8(), 1, 5);
		mMaxPlayers = theReader.U8();
		mToken = theReader.U32();
		if (mReconnecting)
			break;	// the turns follow
		mState = State::Lobby;
		break;

	case ServerMsg::Error:
		switch (static_cast<ErrorCode>(theReader.U8()))
		{
		case ErrorCode::Version:	Fail("游戏版本不同，不能一起玩", false); break;
		case ErrorCode::NoRoom:		Fail("没有这个房间", false); break;
		case ErrorCode::RoomFull:	Fail("房间人数已满", false); break;
		default:					Fail("主机不接受这个要求", false); break;
		}
		break;

	case ServerMsg::Players:
	{
		mHostId = theReader.U8();
		std::map<int, PlayerInfo> aPlayers;
		for (int i = theReader.U8(); i > 0 && theReader.mOk; i--)
		{
			const int anId = theReader.U8();
			PlayerInfo anInfo = mPlayers.contains(anId) ? mPlayers[anId] : PlayerInfo();
			anInfo.mConnected = theReader.U8() != 0;
			anInfo.mName = theReader.Str();
			aPlayers[anId] = anInfo;
		}
		mPlayers = std::move(aPlayers);
		if (mPlayers.contains(mPlayerId))
			mName = mPlayers[mPlayerId].mName;	// the relay makes names unique; a reconnection must use that one
		break;
	}

	case ServerMsg::Started:
		mSeed = theReader.U32();
		if (mReconnecting)
		{
			mReconnecting = false;
			mLostCommands = true;
			mAttempts = 0;
			mSkipTurns = mReceivedTurns;
			break;
		}
		mReplayTurns = theReader.U32();
		mReceivedTurns = 0;
		mTurns.clear();
		mTurn = 0;
		mTickInTurn = 0;
		mState = State::Playing;
		break;

	case ServerMsg::Turn:
	{
		theReader.U32();
		std::vector<TurnCommand> aCommands;
		for (int i = theReader.U8(); i > 0 && theReader.mOk; i--)
		{
			const int aPlayer = theReader.U8();
			const size_t aSize = static_cast<size_t>(theReader.U8());
			if (const uint8_t* aData = theReader.Bytes(aSize))
				aCommands.push_back({ aPlayer, std::vector<uint8_t>(aData, aData + aSize) });
		}
		if (mSkipTurns > 0)
		{
			mSkipTurns--;
			break;
		}
		mReceivedTurns++;
		mTurns.push_back(std::move(aCommands));
		break;
	}

	case ServerMsg::EmptyTurns:
	{
		theReader.U32();
		const uint32_t aCount = std::min(theReader.U32(), 100000000U);
		const uint32_t aSkipped = std::min(aCount, mSkipTurns);
		mSkipTurns -= aSkipped;
		mReceivedTurns += aCount - aSkipped;
		mTurns.resize(mTurns.size() + aCount - aSkipped);
		break;
	}

	case ServerMsg::Paused:
		mPauseReason = static_cast<PauseReason>(theReader.U8());
		mPausePlayer = theReader.U8();
		break;

	case ServerMsg::Desync:
		mDesyncTurn = theReader.U32();
		break;

	case ServerMsg::Cursor:
	{
		const auto anItr = mPlayers.find(theReader.U8());
		if (anItr != mPlayers.end())
		{
			anItr->second.mCursorX = theReader.I16();
			anItr->second.mCursorY = theReader.I16();
			anItr->second.mCursorSeed = theReader.U8();
			anItr->second.mHasCursor = true;
		}
		break;
	}

	case ServerMsg::Pong:
		break;
	}
}

void NetSession::SendStart() { if (!mReconnecting) AppendFrame(mOut, ClientMsg::Start, {}); }
void NetSession::SendCommand(const Writer& theCommand) { if (!mReconnecting) AppendFrame(mOut, ClientMsg::Command, theCommand.mData); }
void NetSession::SendPause(bool thePause) { if (!mReconnecting) AppendFrame(mOut, ClientMsg::Pause, Writer().U8(thePause).mData); }
void NetSession::SendCursor(int theX, int theY, int theSeed) { if (!mReconnecting) AppendFrame(mOut, ClientMsg::Cursor, Writer().U16(theX).U16(theY).U8(theSeed).mData); }
void NetSession::SendHash(uint32_t theTurn, uint32_t theHash) { if (!mReconnecting) AppendFrame(mOut, ClientMsg::Hash, Writer().U32(theTurn).U32(theHash).mData); }

int NetSession::BufferedTicks() const
{
	return static_cast<int>(std::min<size_t>(mTurns.size(), 100000000)) * TICKS_PER_TURN - mTickInTurn;
}

int NetSession::TicksToRun()
{
	const int aBuffered = BufferedTicks();
	if (aBuffered <= 0)
		mBuffering = true;
	if (mBuffering && aBuffered < JITTER_TURNS * TICKS_PER_TURN)
		return 0;
	mBuffering = false;
	if (IsCatchingUp())
		return std::min(aBuffered, 200);

	// The buffer only has to outlast the jitter of the connection. What was left even at the worst moment of the last
	// seconds is delay for nothing, so catch up on it unnoticeably.
	constexpr int OBSERVE_FRAMES = 400;
	constexpr int RESERVE_TICKS = 2;
	constexpr int CATCH_UP_INTERVAL = 4;
	mLowestBuffer = std::min(mLowestBuffer, aBuffered);
	if (++mObservedFrames >= OBSERVE_FRAMES)
	{
		mSurplusTicks = std::max(mLowestBuffer - RESERVE_TICKS, 0);
		mLowestBuffer = aBuffered;
		mObservedFrames = 0;
	}
	if (mSurplusTicks > 0 && aBuffered > 2 && mObservedFrames % CATCH_UP_INTERVAL == 0)
	{
		mSurplusTicks--;
		mLowestBuffer--;
		return 2;
	}
	return aBuffered > 3 * TICKS_PER_TURN ? 2 : 1;
}

bool NetSession::BeginTick(std::vector<TurnCommand>& theCommands)
{
	const bool aOpensTurn = mTickInTurn == 0;
	if (aOpensTurn)
		theCommands = mTurns.front();
	if (++mTickInTurn == TICKS_PER_TURN)
	{
		mTickInTurn = 0;
		mTurns.pop_front();
		mTurn++;
	}
	return aOpensTurn;
}
