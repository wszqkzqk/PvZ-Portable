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

#include "misc/ZipFile.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <vector>
#include <zlib.h>
#include <SDL3/SDL.h>

#include "Common.h"
#include "FileSystem.h"

namespace Sexy
{

static constexpr uint32_t kLocalHeaderSig = 0x04034B50;
static constexpr uint32_t kCentralHeaderSig = 0x02014B50;
static constexpr uint32_t kEocdSig = 0x06054B50;
static constexpr uint32_t kZip64EocdSig = 0x06064B50;
static constexpr uint32_t kZip64LocatorSig = 0x07064B50;
static constexpr uint64_t kMaxEntrySize = 512ULL * 1024 * 1024;
static constexpr uint64_t kMaxTotalSize = 2ULL * 1024 * 1024 * 1024;
static constexpr uint16_t kDosEpochDate = 0x0021; // 1980-01-01

static uint16_t ReadU16(std::span<const uint8_t> theData, size_t theOffset)
{
	uint16_t aVal;
	std::memcpy(&aVal, theData.data() + theOffset, sizeof(aVal));
	return FromLE16(aVal);
}

static uint32_t ReadU32(std::span<const uint8_t> theData, size_t theOffset)
{
	uint32_t aVal;
	std::memcpy(&aVal, theData.data() + theOffset, sizeof(aVal));
	return FromLE32(aVal);
}

static uint64_t ReadU64(std::span<const uint8_t> theData, size_t theOffset)
{
	uint64_t aVal;
	std::memcpy(&aVal, theData.data() + theOffset, sizeof(aVal));
	return FromLE64(aVal);
}

static void AppendU16(std::vector<uint8_t>& theOut, uint16_t theValue)
{
	const uint16_t aLe = ToLE16(theValue);
	const auto* aPtr = reinterpret_cast<const uint8_t*>(&aLe);
	theOut.insert(theOut.end(), aPtr, aPtr + sizeof(aLe));
}

static void AppendU32(std::vector<uint8_t>& theOut, uint32_t theValue)
{
	const uint32_t aLe = ToLE32(theValue);
	const auto* aPtr = reinterpret_cast<const uint8_t*>(&aLe);
	theOut.insert(theOut.end(), aPtr, aPtr + sizeof(aLe));
}

static bool ReadFileBytes(const std::filesystem::path& thePath, std::vector<uint8_t>& theOut)
{
	std::ifstream aFile(thePath, std::ios::binary | std::ios::ate);
	if (!aFile)
		return false;
	const auto aSize = aFile.tellg();
	if (aSize < 0)
		return false;
	theOut.resize(static_cast<size_t>(aSize));
	aFile.seekg(0, std::ios::beg);
	return theOut.empty() || static_cast<bool>(aFile.read(reinterpret_cast<char*>(theOut.data()), aSize));
}

static bool SaveFileBytes(std::string_view theFile, const uint8_t* theData, size_t theSize)
{
	const std::string aFileStr(theFile);
	SDL_IOStream* aIo = SDL_IOFromFile(aFileStr.c_str(), "wb");
	if (aIo == nullptr)
		return false;
	const bool aOk = SDL_WriteIO(aIo, theData, theSize) == theSize;
	return SDL_CloseIO(aIo) && aOk;
}

static bool Fail(std::string* theError, const std::string& theMessage)
{
	if (theError != nullptr)
		*theError = theMessage;
	return false;
}

enum class EntryPathStatus { Safe, Skip, Unsafe };

// Win32 strips trailing spaces/dots from path components, turning e.g. ".. " into "..".
static bool IsSafeSegment(std::string_view theSegment)
{
	if (theSegment.empty() || theSegment == ".." ||
		(theSegment.size() > 1 && (theSegment.back() == ' ' || theSegment.back() == '.')))
		return false;
	return std::ranges::none_of(theSegment, [](unsigned char theChar) { return theChar < 0x20 || theChar == 0x7F; });
}

static EntryPathStatus MapEntryPath(std::string_view theRawName, std::string& theRelPath)
{
	std::string aName(theRawName);
	std::replace(aName.begin(), aName.end(), '\\', '/');

	if (aName.starts_with('/') || aName.find(':') != std::string::npos)
		return EntryPathStatus::Unsafe;
	for (std::string_view aRest = aName; !aRest.empty(); )
	{
		const size_t aSep = aRest.find('/');
		if (!IsSafeSegment(aRest.substr(0, aSep)))
			return EntryPathStatus::Unsafe;
		if (aSep == std::string_view::npos)
			break;
		aRest.remove_prefix(aSep + 1);
	}

	while (aName.starts_with("./"))
		aName.erase(0, 2);
	if (aName.empty() || aName.back() == '/' || aName.starts_with("__MACOSX/"))
		return EntryPathStatus::Skip;

	const size_t aLastSlash = aName.rfind('/');
	const std::string_view aBaseName = std::string_view(aName).substr(aLastSlash == std::string::npos ? 0 : aLastSlash + 1);
	if (aBaseName.starts_with("._") || aBaseName == ".DS_Store")
		return EntryPathStatus::Skip;

	theRelPath = std::move(aName);
	return EntryPathStatus::Safe;
}

static bool InflateRaw(const uint8_t* theSrc, size_t theSrcSize, std::vector<uint8_t>& theOut)
{
	z_stream aStream{};
	aStream.next_in = const_cast<Bytef*>(theSrc);
	aStream.avail_in = static_cast<uInt>(theSrcSize);
	if (inflateInit2(&aStream, -MAX_WBITS) != Z_OK)
		return false;

	if (theOut.empty())
		theOut.resize(1);
	aStream.next_out = theOut.data();
	aStream.avail_out = static_cast<uInt>(theOut.size());
	const int aResult = inflate(&aStream, Z_FINISH);
	const bool aOk = aResult == Z_STREAM_END && aStream.total_in == theSrcSize;
	theOut.resize(aOk ? aStream.total_out : 0);
	inflateEnd(&aStream);
	return aOk;
}

bool ExtractZip(std::string_view theZipFile, const std::filesystem::path& theDestDir, std::string* theError)
{
	size_t aSize = 0;
	const std::unique_ptr<uint8_t, decltype(&SDL_free)> aData(
		static_cast<uint8_t*>(SDL_LoadFile(std::string(theZipFile).c_str(), &aSize)), &SDL_free);
	if (!aData || aSize < 22)
		return Fail(theError, "Cannot read ZIP archive.");

	const std::span<const uint8_t> aBytes(aData.get(), aSize);
	const size_t aMinPos = aBytes.size() > 22 + 65535 ? aBytes.size() - 22 - 65535 : 0;
	size_t aEocd = aBytes.size() - 22;
	bool aFound = false;
	for (;; aEocd--)
	{
		if (ReadU32(aBytes, aEocd) == kEocdSig &&
			ReadU16(aBytes, aEocd + 4) == 0 && ReadU16(aBytes, aEocd + 6) == 0 &&
			ReadU16(aBytes, aEocd + 20) == aBytes.size() - 22 - aEocd)
		{
			aFound = true;
			break;
		}
		if (aEocd == aMinPos)
			break;
	}
	if (!aFound)
		return Fail(theError, "Invalid ZIP archive (missing end record).");

	uint64_t aCount = ReadU16(aBytes, aEocd + 10);
	uint64_t aCdOffset = ReadU32(aBytes, aEocd + 16);
	if (aCount == 0xFFFF || aCdOffset == 0xFFFFFFFF)
	{
		if (aEocd < 20 || ReadU32(aBytes, aEocd - 20) != kZip64LocatorSig)
			return Fail(theError, "Truncated ZIP64 archive.");
		const uint64_t aZip64Pos = ReadU64(aBytes, aEocd - 12);
		if (aZip64Pos > aBytes.size() || aBytes.size() - aZip64Pos < 56 || ReadU32(aBytes, aZip64Pos) != kZip64EocdSig)
			return Fail(theError, "Invalid ZIP64 end record.");
		aCount = ReadU64(aBytes, aZip64Pos + 32);
		aCdOffset = ReadU64(aBytes, aZip64Pos + 48);
	}

	if (aCdOffset > aBytes.size())
		return Fail(theError, "Corrupt ZIP directory.");
	size_t aPos = static_cast<size_t>(aCdOffset);
	uint64_t aTotalUncomp = 0;
	int aExtracted = 0;
	for (uint64_t i = 0; i < aCount; ++i)
	{
		if (aBytes.size() - aPos < 46 || ReadU32(aBytes, aPos) != kCentralHeaderSig)
			return Fail(theError, "Corrupt ZIP directory.");

		const uint16_t aFlags = ReadU16(aBytes, aPos + 8);
		const uint16_t aMethod = ReadU16(aBytes, aPos + 10);
		const uint32_t aCrc = ReadU32(aBytes, aPos + 16);
		uint64_t aCompSize = ReadU32(aBytes, aPos + 20);
		uint64_t aUncompSize = ReadU32(aBytes, aPos + 24);
		const uint16_t aNameLen = ReadU16(aBytes, aPos + 28);
		const uint16_t aExtraLen = ReadU16(aBytes, aPos + 30);
		const uint16_t aCommentLen = ReadU16(aBytes, aPos + 32);
		uint64_t aLocalOffset = ReadU32(aBytes, aPos + 42);
		const size_t aRemaining = aBytes.size() - aPos - 46;
		if (aNameLen > aRemaining || aExtraLen > aRemaining - aNameLen || aCommentLen > aRemaining - aNameLen - aExtraLen)
			return Fail(theError, "Truncated ZIP entry.");

		const std::string_view aName(reinterpret_cast<const char*>(aBytes.data() + aPos + 46), aNameLen);
		size_t aExtraPos = aPos + 46 + aNameLen;
		const size_t aExtraEnd = aExtraPos + aExtraLen;
		while (aExtraEnd - aExtraPos >= 4)
		{
			const uint16_t aTag = ReadU16(aBytes, aExtraPos);
			const uint16_t aFieldLen = ReadU16(aBytes, aExtraPos + 2);
			aExtraPos += 4;
			if (aFieldLen > aExtraEnd - aExtraPos)
				break;
			if (aTag == 0x0001)
			{
				size_t aFieldPos = aExtraPos;
				const size_t aFieldEnd = aExtraPos + aFieldLen;
				if (aUncompSize == 0xFFFFFFFF && aFieldEnd - aFieldPos >= 8) { aUncompSize = ReadU64(aBytes, aFieldPos); aFieldPos += 8; }
				if (aCompSize == 0xFFFFFFFF && aFieldEnd - aFieldPos >= 8) { aCompSize = ReadU64(aBytes, aFieldPos); aFieldPos += 8; }
				if (aLocalOffset == 0xFFFFFFFF && aFieldEnd - aFieldPos >= 8) { aLocalOffset = ReadU64(aBytes, aFieldPos); }
			}
			aExtraPos += aFieldLen;
		}
		aPos = aExtraEnd + aCommentLen;

		std::string aRelPath;
		const auto aPathStatus = MapEntryPath(aName, aRelPath);
		if (aPathStatus == EntryPathStatus::Unsafe)
			return Fail(theError, "Unsafe path in ZIP archive.");
		if (aPathStatus == EntryPathStatus::Skip)
			continue;
		size_t aUtf8Offset = 0;
		char32_t aChar = 0;
		while (aUtf8Offset < aRelPath.size())
			if (!UTF8DecodeNext(aRelPath, aUtf8Offset, aChar))
				return Fail(theError, "Non-UTF-8 file name in ZIP archive.");
		if ((aFlags & 1) != 0 || (aMethod != 0 && aMethod != 8) || aUncompSize > kMaxEntrySize || aCompSize > kMaxEntrySize)
			return Fail(theError, "Unsupported or oversized ZIP entry: " + aRelPath);
		aTotalUncomp += aUncompSize;
		if (aTotalUncomp > kMaxTotalSize)
			return Fail(theError, "ZIP archive exceeds total extraction limit.");
		if (aLocalOffset > aBytes.size() || aBytes.size() - aLocalOffset < 30 || ReadU32(aBytes, aLocalOffset) != kLocalHeaderSig)
			return Fail(theError, "Corrupt local header for: " + aRelPath);

		const size_t aDataPos = static_cast<size_t>(aLocalOffset) + 30 + ReadU16(aBytes, aLocalOffset + 26) + ReadU16(aBytes, aLocalOffset + 28);
		if (aDataPos > aBytes.size() || aBytes.size() - aDataPos < aCompSize)
			return Fail(theError, "Truncated data for: " + aRelPath);

		const uint8_t* aSrc = aBytes.data() + aDataPos;
		std::vector<uint8_t> aOut;
		const uint8_t* aWriteData = aSrc;
		size_t aWriteSize = static_cast<size_t>(aCompSize);
		if (aMethod == 8)
		{
			aOut.resize(static_cast<size_t>(aUncompSize));
			if (!InflateRaw(aSrc, static_cast<size_t>(aCompSize), aOut) || aOut.size() != aUncompSize)
				return Fail(theError, "Failed to decompress: " + aRelPath);
			aWriteData = aOut.data();
			aWriteSize = aOut.size();
		}
		else if (aCompSize != aUncompSize)
			return Fail(theError, "Size mismatch for: " + aRelPath);

		const uint32_t aActualCrc = static_cast<uint32_t>(crc32(0, aWriteData, static_cast<uInt>(aWriteSize)));
		if (aActualCrc != aCrc)
			return Fail(theError, "CRC mismatch for: " + aRelPath);
		if (!WriteDiskFile(theDestDir / PathFromU8(aRelPath), aWriteData, aWriteSize))
			return Fail(theError, "Failed to write: " + aRelPath);
		++aExtracted;
	}

	return aExtracted > 0 || Fail(theError, "ZIP archive contains no importable files.");
}

bool WriteZip(std::string_view theZipFile, const std::filesystem::path& theSourceDir, std::string* theError)
{
	std::vector<std::filesystem::path> aFiles;
	std::error_code aEc;
	for (const auto& aEntry : std::filesystem::recursive_directory_iterator(theSourceDir, aEc))
	{
		if (aEntry.is_regular_file(aEc) && !aEntry.is_symlink(aEc))
			aFiles.push_back(aEntry.path());
	}
	if (aEc)
		return Fail(theError, "Cannot read source directory.");
	if (aFiles.empty())
		return Fail(theError, "No save data to export.");
	std::sort(aFiles.begin(), aFiles.end());

	struct Entry
	{
		std::string mName;
		uint32_t mCrc;
		uint32_t mSize;
		uint32_t mOffset;
	};

	std::vector<uint8_t> aOut;
	std::vector<Entry> aEntries;
	for (const auto& aFilePath : aFiles)
	{
		std::vector<uint8_t> aBytes;
		if (!ReadFileBytes(aFilePath, aBytes) || aBytes.size() > 0xFFFFFFFFULL)
			return Fail(theError, "Failed to read file for ZIP export.");

		const std::string aName = PathToU8(aFilePath.lexically_relative(theSourceDir));
		if (!IsCanonicalRelativePath(aName))
			return Fail(theError, "Unsupported file name for ZIP export: " + aName);

		const uint32_t aCrc = static_cast<uint32_t>(crc32(0, aBytes.data(), static_cast<uInt>(aBytes.size())));
		const uint32_t aSize = static_cast<uint32_t>(aBytes.size());
		const uint32_t aOffset = static_cast<uint32_t>(aOut.size());

		AppendU32(aOut, kLocalHeaderSig);
		AppendU16(aOut, 20);
		AppendU16(aOut, 0x0800);
		AppendU16(aOut, 0);
		AppendU16(aOut, 0);
		AppendU16(aOut, kDosEpochDate);
		AppendU32(aOut, aCrc);
		AppendU32(aOut, aSize);
		AppendU32(aOut, aSize);
		AppendU16(aOut, static_cast<uint16_t>(aName.size()));
		AppendU16(aOut, 0);
		aOut.insert(aOut.end(), aName.begin(), aName.end());
		aOut.insert(aOut.end(), aBytes.begin(), aBytes.end());
		aEntries.push_back({ aName, aCrc, aSize, aOffset });
		if (aEntries.size() >= 0xFFFF || aOut.size() > 0xFFFFFFFFULL)
			return Fail(theError, "Save data exceeds ZIP format limits.");
	}

	const uint32_t aCdOffset = static_cast<uint32_t>(aOut.size());
	for (const auto& aEntry : aEntries)
	{
		AppendU32(aOut, kCentralHeaderSig);
		AppendU16(aOut, 20);
		AppendU16(aOut, 20);
		AppendU16(aOut, 0x0800);
		AppendU16(aOut, 0);
		AppendU16(aOut, 0);
		AppendU16(aOut, kDosEpochDate);
		AppendU32(aOut, aEntry.mCrc);
		AppendU32(aOut, aEntry.mSize);
		AppendU32(aOut, aEntry.mSize);
		AppendU16(aOut, static_cast<uint16_t>(aEntry.mName.size()));
		AppendU16(aOut, 0);
		AppendU16(aOut, 0);
		AppendU16(aOut, 0);
		AppendU16(aOut, 0);
		AppendU32(aOut, 0);
		AppendU32(aOut, aEntry.mOffset);
		aOut.insert(aOut.end(), aEntry.mName.begin(), aEntry.mName.end());
	}
	const uint32_t aCdSize = static_cast<uint32_t>(aOut.size()) - aCdOffset;

	AppendU32(aOut, kEocdSig);
	AppendU16(aOut, 0);
	AppendU16(aOut, 0);
	AppendU16(aOut, static_cast<uint16_t>(aEntries.size()));
	AppendU16(aOut, static_cast<uint16_t>(aEntries.size()));
	AppendU32(aOut, aCdSize);
	AppendU32(aOut, aCdOffset);
	AppendU16(aOut, 0);

	return SaveFileBytes(theZipFile, aOut.data(), aOut.size()) || Fail(theError, "Failed to write ZIP file.");
}

}
