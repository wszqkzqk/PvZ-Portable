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

#include "RelayServer.h"
#include <algorithm>

using namespace Net;

static constexpr size_t MAX_CONNECTIONS = 2000;
static constexpr size_t MAX_OUTPUT = 32 * 1024 * 1024;	// a client that stops reading is dropped
static constexpr size_t MAX_CLIENT_FRAME = 1024;
static constexpr auto RECONNECT_GRACE = std::chrono::seconds(60);	// the room waits this long, then plays on
static constexpr auto EMPTY_ROOM_LIFETIME = std::chrono::minutes(10);
static constexpr auto HELLO_TIMEOUT = std::chrono::seconds(10);

RelayServer::~RelayServer()
{
	Stop();
}

bool RelayServer::Listen(uint16_t thePort)
{
	mListener = Startup() ? Net::Listen(thePort) : INVALID;
	return mListener != INVALID;
}

bool RelayServer::RunInThread(uint16_t thePort)
{
	if (!Listen(thePort))
		return false;
	mStop = false;
	mThread = std::thread([this] { while (!mStop) Step(5); });
	return true;
}

void RelayServer::Stop()
{
	mStop = true;
	if (mThread.joinable())
		mThread.join();
	for (auto& aConnection : mConnections)
		Close(aConnection->mSocket);
	mConnections.clear();
	mRooms.clear();
	Close(mListener);
}

void RelayServer::Step(int theTimeoutMs)
{
	std::vector<PollItem> anItems;
	anItems.push_back({ mListener });
	for (auto& aConnection : mConnections)
		anItems.push_back({ aConnection->mSocket, !aConnection->mOut.empty() });
	Poll(anItems, theTimeoutMs);

	const Clock::time_point aNow = Clock::now();
	const size_t aPolled = mConnections.size();
	if (anItems[0].mReadable)
	{
		for (Socket aSocket = Accept(mListener); aSocket != INVALID; aSocket = Accept(mListener))
		{
			if (mConnections.size() >= MAX_CONNECTIONS)
			{
				Close(aSocket);
				continue;
			}
			auto aConnection = std::make_unique<Connection>();
			aConnection->mSocket = aSocket;
			aConnection->mConnectedAt = aConnection->mLastHeard = aNow;
			mConnections.push_back(std::move(aConnection));
		}
	}

	for (size_t i = 0; i < aPolled; i++)
	{
		Connection& aConnection = *mConnections[i];
		if ((anItems[i + 1].mReadable || anItems[i + 1].mFailed) && !aConnection.mDead)	// a closed connection may still hold a Leave
		{
			uint8_t aBuffer[4096];
			int aSize;
			while ((aSize = Receive(aConnection.mSocket, aBuffer, sizeof(aBuffer))) > 0)
			{
				aConnection.mLastHeard = aNow;
				aConnection.mIn.insert(aConnection.mIn.end(), aBuffer, aBuffer + aSize);
				if (!ConsumeFrames(aConnection.mIn, [&](int theType, Reader& theReader) { return HandleMessage(aConnection, theType, theReader); }) ||
					aConnection.mIn.size() > MAX_CLIENT_FRAME + 3)
				{
					aConnection.mDead = true;
					break;
				}
			}
			if (aSize < 0 || anItems[i + 1].mFailed)
				aConnection.mDead = true;
		}
		if (aNow - aConnection.mLastHeard > std::chrono::milliseconds(SILENCE_MS))
			aConnection.mDead = true;
		if (!aConnection.mRoom && aNow - aConnection.mConnectedAt > HELLO_TIMEOUT)
			aConnection.mDead = true;
	}

	for (auto anItr = mRooms.begin(); anItr != mRooms.end();)
	{
		Room& aRoom = *anItr->second;
		UpdateRoom(aRoom, aNow);
		const bool aEmpty = std::none_of(aRoom.mPlayers.begin(), aRoom.mPlayers.end(), [](auto& p) { return p.second.mConnection; });
		if (!aEmpty)
			aRoom.mEmptySince = aNow;
		if (aEmpty && (!aRoom.mStarted || aNow - aRoom.mEmptySince > EMPTY_ROOM_LIFETIME))
			anItr = mRooms.erase(anItr);
		else
			++anItr;
	}

	for (auto& aConnection : mConnections)
	{
		size_t aSent = 0;
		while (aSent < aConnection->mOut.size())
		{
			const int aSize = Send(aConnection->mSocket, aConnection->mOut.data() + aSent, aConnection->mOut.size() - aSent);
			if (aSize < 0)
				aConnection->mDead = true;
			if (aSize <= 0)
				break;
			aSent += static_cast<size_t>(aSize);
		}
		aConnection->mOut.erase(aConnection->mOut.begin(), aConnection->mOut.begin() + static_cast<std::ptrdiff_t>(aSent));
		if (aConnection->mOut.size() > MAX_OUTPUT)
			aConnection->mDead = true;
	}
	for (auto& aConnection : mConnections)
	{
		if (aConnection->mDead)
			Drop(*aConnection);
	}
	std::erase_if(mConnections, [](auto& c) { return c->mDead; });
}

template <typename Predicate>
void RelayServer::Broadcast(Room& theRoom, ServerMsg theType, const std::vector<uint8_t>& thePayload, Predicate&& theFilter)
{
	for (auto& [anId, aPlayer] : theRoom.mPlayers)
	{
		if (aPlayer.mConnection && theFilter(anId))
			AppendFrame(aPlayer.mConnection->mOut, theType, thePayload);
	}
}

void RelayServer::Broadcast(Room& theRoom, ServerMsg theType, const std::vector<uint8_t>& thePayload)
{
	Broadcast(theRoom, theType, thePayload, [](int) { return true; });
}

void RelayServer::SendError(Connection& theConnection, ErrorCode theError)
{
	AppendFrame(theConnection.mOut, ServerMsg::Error, Writer().U8(static_cast<int>(theError)).mData);
}

static std::string CleanName(const std::string& theName)
{
	std::string aName;
	size_t aLength = std::min(theName.size(), MAX_NAME);
	while (aLength > 0 && aLength < theName.size() && (theName[aLength] & 0xC0) == 0x80)
		aLength--;	// do not cut a UTF-8 character in half
	for (const char aChar : theName.substr(0, aLength))
	{
		if (static_cast<unsigned char>(aChar) >= 0x20 && aChar != 0x7F)
			aName += aChar;
	}
	return aName.empty() ? "Player" : aName;
}

bool RelayServer::HandleHello(Connection& theConnection, bool theCreate, Reader& theReader)
{
	const int aProtocol = theReader.U8();
	const std::string aBuild = theReader.Str();
	if (aProtocol != PROTOCOL_VERSION)
	{
		SendError(theConnection, ErrorCode::Version);
		return true;
	}

	if (theCreate)
	{
		const int aStage = theReader.U8();
		const int aMaxPlayers = theReader.U8();
		const std::string aName = CleanName(theReader.Str());
		if (!theReader.mOk || aStage < 1 || aStage > 5 || aMaxPlayers < 1 || aMaxPlayers > MAX_PLAYERS)
		{
			SendError(theConnection, ErrorCode::BadRequest);
			return true;
		}

		static constexpr char CODE_CHARS[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";	// 32 letters without lookalikes
		auto aRoom = std::make_unique<Room>();
		do
		{
			aRoom->mCode.clear();
			for (int i = 0; i < 6; i++)
				aRoom->mCode += CODE_CHARS[mRandom() % 32];
		} while (mRooms.contains(aRoom->mCode));
		aRoom->mBuild = aBuild;
		aRoom->mStage = aStage;
		aRoom->mMaxPlayers = aMaxPlayers;
		aRoom->mSeed = mRandom();
		aRoom->mEmptySince = Clock::now();
		aRoom->mPlayers[0].mName = aName;
		Room& aRoomRef = *aRoom;
		mRooms[aRoom->mCode] = std::move(aRoom);
		Attach(theConnection, aRoomRef, 0);
		return true;
	}

	std::string aCode = theReader.Str();
	std::transform(aCode.begin(), aCode.end(), aCode.begin(), [](unsigned char c) { return static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c); });
	const std::string aName = CleanName(theReader.Str());
	const uint32_t aToken = theReader.U32();
	auto anItr = mRooms.find(aCode);
	if (!theReader.mOk || anItr == mRooms.end())
	{
		SendError(theConnection, ErrorCode::NoRoom);
		return true;
	}
	Room& aRoom = *anItr->second;
	if (aRoom.mBuild != aBuild)
	{
		SendError(theConnection, ErrorCode::Version);
		return true;
	}

	// a reconnection may arrive before the old connection is known to be dead
	for (auto& [anId, aPlayer] : aRoom.mPlayers)
	{
		if (aToken != 0 && aPlayer.mToken == aToken)
		{
			if (aPlayer.mConnection)
			{
				aPlayer.mConnection->mRoom = nullptr;
				aPlayer.mConnection->mDead = true;
				aPlayer.mConnection = nullptr;
				aRoom.mPausers.erase(anId);
			}
			Attach(theConnection, aRoom, anId);
			return true;
		}
	}

	// the same name coming back takes its old seat
	for (auto& [anId, aPlayer] : aRoom.mPlayers)
	{
		if (!aPlayer.mConnection && aPlayer.mName == aName)
		{
			Attach(theConnection, aRoom, anId);
			return true;
		}
	}

	const auto aCount = std::count_if(aRoom.mPlayers.begin(), aRoom.mPlayers.end(), [](auto& p) { return !p.second.mLeft; });
	int anId = 0;
	while (aRoom.mPlayers.contains(anId))
		anId++;
	if (aCount >= aRoom.mMaxPlayers || anId >= MAX_PLAYERS)
	{
		SendError(theConnection, ErrorCode::RoomFull);
		return true;
	}
	std::string aUnique = aName;
	for (int aSuffix = 2; std::any_of(aRoom.mPlayers.begin(), aRoom.mPlayers.end(), [&](auto& p) { return p.second.mName == aUnique; }); aSuffix++)
		aUnique = aName + std::to_string(aSuffix);
	aRoom.mPlayers[anId].mName = aUnique;
	aRoom.mPlayers[anId].mLeft = aRoom.mStarted;	// announced by Attach
	Attach(theConnection, aRoom, anId);
	return true;
}

void RelayServer::Attach(Connection& theConnection, Room& theRoom, int thePlayer)
{
	Player& aPlayer = theRoom.mPlayers[thePlayer];
	aPlayer.mConnection = &theConnection;
	theConnection.mRoom = &theRoom;
	theConnection.mPlayer = thePlayer;
	while (aPlayer.mToken == 0)
		aPlayer.mToken = mRandom();
	AppendFrame(theConnection.mOut, ServerMsg::Welcome, Writer().Str(theRoom.mCode).U8(thePlayer).U8(theRoom.mStage).U8(theRoom.mMaxPlayers).U32(aPlayer.mToken).mData);
	SendPlayers(theRoom);
	if (theRoom.mStarted)
	{
		SendLog(theRoom, theConnection);
		if (aPlayer.mLeft)
		{
			const uint8_t aCommand[] = { static_cast<uint8_t>(Command::PlayerJoined), static_cast<uint8_t>(thePlayer) };
			AddCommand(theRoom, SERVER_PLAYER, aCommand, sizeof(aCommand));
		}
		UpdatePause(theRoom, true);
	}
	aPlayer.mLeft = false;
}

void RelayServer::SendLog(Room& theRoom, Connection& theConnection)
{
	AppendFrame(theConnection.mOut, ServerMsg::Started, Writer().U32(theRoom.mSeed).U32(theRoom.mTurn).mData);
	uint32_t aNext = 0;
	for (const LoggedTurn& aTurn : theRoom.mLog)
	{
		if (aTurn.mTurn > aNext)
			AppendFrame(theConnection.mOut, ServerMsg::EmptyTurns, Writer().U32(aNext).U32(aTurn.mTurn - aNext).mData);
		AppendFrame(theConnection.mOut, ServerMsg::Turn, aTurn.mPayload);
		aNext = aTurn.mTurn + 1;
	}
	if (theRoom.mTurn > aNext)
		AppendFrame(theConnection.mOut, ServerMsg::EmptyTurns, Writer().U32(aNext).U32(theRoom.mTurn - aNext).mData);
}

void RelayServer::SendPlayers(Room& theRoom)
{
	Writer aWriter;
	aWriter.U8(theRoom.mHost).U8(static_cast<int>(theRoom.mPlayers.size()));
	for (auto& [anId, aPlayer] : theRoom.mPlayers)
		aWriter.U8(anId).U8(aPlayer.mConnection != nullptr).Str(aPlayer.mName);
	Broadcast(theRoom, ServerMsg::Players, aWriter.mData);
}

void RelayServer::AddCommand(Room& theRoom, int thePlayer, const uint8_t* theData, size_t theSize)
{
	if (theRoom.mPendingCount >= 255 || theSize > MAX_COMMAND)
		return;
	Writer aWriter;
	aWriter.U8(thePlayer).U8(static_cast<int>(theSize)).Bytes(theData, theSize);
	theRoom.mPending.insert(theRoom.mPending.end(), aWriter.mData.begin(), aWriter.mData.end());
	theRoom.mPendingCount++;
}

void RelayServer::UpdatePause(Room& theRoom, bool theForceSend)
{
	PauseReason aReason = PauseReason::Running;
	int aPlayerId = 0;
	for (auto& [anId, aPlayer] : theRoom.mPlayers)
	{
		if (!aPlayer.mConnection && !aPlayer.mLeft)
		{
			aReason = PauseReason::Disconnected;
			aPlayerId = anId;
			break;
		}
	}
	if (aReason == PauseReason::Running && !theRoom.mPausers.empty())
	{
		aReason = PauseReason::Player;
		aPlayerId = *theRoom.mPausers.begin();
	}
	if (theForceSend || aReason != theRoom.mPauseReason || aPlayerId != theRoom.mPausePlayer)
	{
		theRoom.mPauseReason = aReason;
		theRoom.mPausePlayer = aPlayerId;
		Broadcast(theRoom, ServerMsg::Paused, Writer().U8(static_cast<int>(aReason)).U8(aPlayerId).mData);
	}
}

void RelayServer::UpdateRoom(Room& theRoom, Clock::time_point theNow)
{
	if (!theRoom.mStarted)
		return;

	const bool aAnyone = std::any_of(theRoom.mPlayers.begin(), theRoom.mPlayers.end(), [](auto& p) { return p.second.mConnection; });
	for (auto& [anId, aPlayer] : theRoom.mPlayers)
	{
		if (aAnyone && !aPlayer.mConnection && !aPlayer.mLeft && theNow - aPlayer.mLostAt > RECONNECT_GRACE)
		{
			aPlayer.mLeft = true;
			const uint8_t aCommand[] = { static_cast<uint8_t>(Command::PlayerLeft), static_cast<uint8_t>(anId) };
			AddCommand(theRoom, SERVER_PLAYER, aCommand, sizeof(aCommand));
		}
	}
	UpdatePause(theRoom);
	if (theRoom.mPauseReason != PauseReason::Running || !aAnyone)
	{
		theRoom.mNextTurnAt = theNow + std::chrono::milliseconds(mTurnMs);
		return;
	}

	if (theNow - theRoom.mNextTurnAt > std::chrono::seconds(1))
		theRoom.mNextTurnAt = theNow;	// the machine slept; do not burst
	while (theNow >= theRoom.mNextTurnAt)
	{
		theRoom.mNextTurnAt += std::chrono::milliseconds(mTurnMs);
		Writer aWriter;
		aWriter.U32(theRoom.mTurn).U8(theRoom.mPendingCount).Bytes(theRoom.mPending.data(), theRoom.mPending.size());
		Broadcast(theRoom, ServerMsg::Turn, aWriter.mData);
		if (theRoom.mPendingCount > 0)
			theRoom.mLog.push_back({ theRoom.mTurn, std::move(aWriter.mData) });
		theRoom.mPending.clear();
		theRoom.mPendingCount = 0;
		theRoom.mTurn++;
	}
}

bool RelayServer::HandleMessage(Connection& theConnection, int theType, Reader& theReader)
{
	if (theReader.mSize > MAX_CLIENT_FRAME)
		return false;
	const ClientMsg aType = static_cast<ClientMsg>(theType);
	if (aType == ClientMsg::Create || aType == ClientMsg::Join)
		return !theConnection.mRoom && HandleHello(theConnection, aType == ClientMsg::Create, theReader);
	if (!theConnection.mRoom)
		return false;

	Room& aRoom = *theConnection.mRoom;
	switch (aType)
	{
	case ClientMsg::Start:
		if (!aRoom.mStarted && theConnection.mPlayer == aRoom.mHost)
		{
			std::erase_if(aRoom.mPlayers, [](auto& p) { return !p.second.mConnection; });
			aRoom.mStarted = true;
			aRoom.mNextTurnAt = Clock::now();
			for (auto& [anId, aPlayer] : aRoom.mPlayers)
			{
				const uint8_t aCommand[] = { static_cast<uint8_t>(Command::PlayerJoined), static_cast<uint8_t>(anId) };
				AddCommand(aRoom, SERVER_PLAYER, aCommand, sizeof(aCommand));
			}
			SendPlayers(aRoom);
			Broadcast(aRoom, ServerMsg::Started, Writer().U32(aRoom.mSeed).U32(0).mData);
		}
		return true;

	case ClientMsg::Leave:
		if (aRoom.mStarted)
		{
			const uint8_t aCommand[] = { static_cast<uint8_t>(Command::PlayerLeft), static_cast<uint8_t>(theConnection.mPlayer) };
			AddCommand(aRoom, SERVER_PLAYER, aCommand, sizeof(aCommand));
			aRoom.mPlayers[theConnection.mPlayer].mLeft = true;
		}
		return false;	// drops the connection

	case ClientMsg::Command:
		if (aRoom.mStarted && theReader.mSize > 0 && theReader.mData[0] < static_cast<uint8_t>(Command::PlayerJoined))
			AddCommand(aRoom, theConnection.mPlayer, theReader.mData, theReader.mSize);
		return true;

	case ClientMsg::Hash:
	{
		const uint32_t aTurn = theReader.U32();
		const uint32_t aHash = theReader.U32();
		if (!theReader.mOk || aTurn > aRoom.mTurn)
			return false;
		const auto [anItr, aNew] = aRoom.mHashes.try_emplace(aTurn, aHash, theConnection.mPlayer);
		if (!aNew && anItr->second.first != aHash && !aRoom.mDesyncReported)
		{
			aRoom.mDesyncReported = true;
			Broadcast(aRoom, ServerMsg::Desync, Writer().U32(aTurn).U8(theConnection.mPlayer).mData);
		}
		return true;
	}

	case ClientMsg::Pause:
		if (theReader.U8())
			aRoom.mPausers.insert(theConnection.mPlayer);
		else
			aRoom.mPausers.erase(theConnection.mPlayer);
		return true;

	case ClientMsg::Cursor:
	{
		const int aSender = theConnection.mPlayer;
		if (theReader.mSize == 5)
			Broadcast(aRoom, ServerMsg::Cursor, Writer().U8(aSender).Bytes(theReader.mData, 5).mData, [aSender](int theId) { return theId != aSender; });
		return true;
	}

	case ClientMsg::Ping:
		AppendFrame(theConnection.mOut, ServerMsg::Pong, {});
		return true;

	default:
		return false;
	}
}

void RelayServer::Drop(Connection& theConnection)
{
	Close(theConnection.mSocket);
	Room* aRoom = theConnection.mRoom;
	if (!aRoom)
		return;

	theConnection.mRoom = nullptr;
	aRoom->mPausers.erase(theConnection.mPlayer);
	if (aRoom->mStarted)
	{
		Player& aPlayer = aRoom->mPlayers[theConnection.mPlayer];
		aPlayer.mConnection = nullptr;
		aPlayer.mLostAt = Clock::now();
	}
	else
	{
		aRoom->mPlayers.erase(theConnection.mPlayer);
	}
	for (auto& [anId, aPlayer] : aRoom->mPlayers)
	{
		if (aPlayer.mConnection && (!aRoom->mPlayers.contains(aRoom->mHost) || !aRoom->mPlayers[aRoom->mHost].mConnection))
		{
			aRoom->mHost = anId;
			break;
		}
	}
	SendPlayers(*aRoom);
}
