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

#ifndef PVZP_NET_NETPROTOCOL_H
#define PVZP_NET_NETPROTOCOL_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Wire format: u16 payload size, u8 message type, payload. Integers are little endian, strings are u8 length + bytes.
//
// The relay owns the clock. While a room runs, it closes a turn every TURN_MS, puts the commands it received into that
// turn and sends it to everyone. Clients simulate TICKS_PER_TURN board ticks per turn, so all boards see the same
// commands on the same tick. The relay keeps the turn log, which lets a (re)joining player catch up from the start.
namespace Net
{
constexpr uint8_t	PROTOCOL_VERSION = 2;
constexpr uint16_t	DEFAULT_PORT = 24680;
constexpr int		TICKS_PER_TURN = 5;
constexpr int		TURN_MS = 50;
constexpr int		PING_MS = 2000;			// clients always send something this often
constexpr int		SILENCE_MS = 12000;		// without any data for this long, a connection is dead
constexpr int		MAX_PLAYERS = 250;
constexpr size_t	MAX_NAME = 24;
constexpr size_t	MAX_COMMAND = 200;
constexpr uint8_t	SERVER_PLAYER = 255;	// sender id of commands the relay itself puts into a turn

enum class ClientMsg : uint8_t
{
	Create = 1,	// u8 protocol, str build, u8 stage, u8 max players, str name
	Join,		// u8 protocol, str build, str room code, str name, u32 seat token (0: new player)
	Start,
	Command,	// raw command bytes
	Hash,		// u32 turn, u32 hash
	Pause,		// u8 on
	Cursor,		// i16 x, i16 y, u8 seed type; not part of the simulation
	Leave,		// quits for good, so nobody has to wait for a reconnection
	Ping		// answered with Pong
};

enum class ServerMsg : uint8_t
{
	Welcome = 1,	// str room code, u8 own id, u8 stage, u8 max players, u32 seat token
	Error,			// u8 ErrorCode
	Players,		// u8 host id, u8 count, { u8 id, u8 connected, str name }
	Started,		// u32 seed, u32 turns that already ran
	Turn,			// u32 turn, u8 count, { u8 player, u8 size, bytes }
	EmptyTurns,		// u32 first turn, u32 count
	Paused,			// u8 PauseReason, u8 player
	Desync,			// u32 turn, u8 player
	Cursor,			// u8 player, i16 x, i16 y, u8 seed type
	Pong
};

enum class ErrorCode : uint8_t { Version = 1, NoRoom, RoomFull, BadRequest, ServerFull };
enum class PauseReason : uint8_t { Running, Player, Disconnected };

enum class Command : uint8_t
{
	Plant = 1,	// u8 col, u8 row, u8 seed, u8 imitated seed, u8 bank index
	Shovel,		// u32 plant id
	Collect,	// u32 coin id
	CobCannon,	// u32 plant id, i16 x, i16 y
	Ready,		// u8 count, { u8 seed, u8 imitated seed }
	PlayerJoined,	// u8 player (relay only)
	PlayerLeft		// u8 player (relay only)
};

class Writer
{
public:
	std::vector<uint8_t> mData;

	Writer& U8(int theValue) { mData.push_back(static_cast<uint8_t>(theValue)); return *this; }
	Writer& U16(int theValue) { return U8(theValue & 0xFF).U8((theValue >> 8) & 0xFF); }
	Writer& U32(uint32_t theValue) { return U16(static_cast<int>(theValue & 0xFFFF)).U16(static_cast<int>(theValue >> 16)); }
	Writer& Str(std::string_view theValue)
	{
		theValue = theValue.substr(0, 255);
		U8(static_cast<int>(theValue.size()));
		mData.insert(mData.end(), theValue.begin(), theValue.end());
		return *this;
	}
	Writer& Bytes(const uint8_t* theData, size_t theSize) { mData.insert(mData.end(), theData, theData + theSize); return *this; }
};

// Reading past the end yields zeros and clears mOk
class Reader
{
public:
	const uint8_t*	mData;
	size_t			mSize;
	size_t			mPos = 0;
	bool			mOk = true;

	Reader(const uint8_t* theData, size_t theSize) : mData(theData), mSize(theSize) {}
	int U8()
	{
		if (mPos >= mSize) { mOk = false; return 0; }
		return mData[mPos++];
	}
	int U16() { const int aLow = U8(); return aLow | (U8() << 8); }
	int I16() { return static_cast<int16_t>(U16()); }
	uint32_t U32() { const uint32_t aLow = static_cast<uint32_t>(U16()); return aLow | (static_cast<uint32_t>(U16()) << 16); }
	const uint8_t* Bytes(size_t theSize)
	{
		if (mSize - mPos < theSize) { mOk = false; mPos = mSize; return nullptr; }
		const uint8_t* aResult = mData + mPos;
		mPos += theSize;
		return aResult;
	}
	std::string Str()
	{
		const size_t aSize = static_cast<size_t>(U8());
		const uint8_t* aBytes = Bytes(aSize);
		return aBytes ? std::string(reinterpret_cast<const char*>(aBytes), aSize) : std::string();
	}
};

template <typename MsgType>
void AppendFrame(std::vector<uint8_t>& theOut, MsgType theType, const std::vector<uint8_t>& thePayload)
{
	theOut.push_back(static_cast<uint8_t>(thePayload.size() & 0xFF));
	theOut.push_back(static_cast<uint8_t>(thePayload.size() >> 8));
	theOut.push_back(static_cast<uint8_t>(theType));
	theOut.insert(theOut.end(), thePayload.begin(), thePayload.end());
}

// Calls theHandler(type, Reader&) for every complete frame and drops those bytes; stops when it returns false
template <typename Handler>
bool ConsumeFrames(std::vector<uint8_t>& theIn, Handler&& theHandler)
{
	size_t aPos = 0;
	bool aContinue = true;
	while (aContinue && theIn.size() - aPos >= 3)
	{
		const size_t aSize = theIn[aPos] | (theIn[aPos + 1] << 8);
		if (theIn.size() - aPos < 3 + aSize)
			break;
		Reader aReader(theIn.data() + aPos + 3, aSize);
		aContinue = theHandler(theIn[aPos + 2], aReader);
		aPos += 3 + aSize;
	}
	theIn.erase(theIn.begin(), theIn.begin() + static_cast<std::ptrdiff_t>(aPos));
	return aContinue;
}
}

#endif
