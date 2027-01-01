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

#include "NetSocket.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
using NativeSocket = SOCKET;
#define poll WSAPoll
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using NativeSocket = int;
#endif
#include <algorithm>
#include <chrono>
#include <thread>

static bool WouldBlock()
{
#ifdef _WIN32
	const int anError = WSAGetLastError();
	return anError == WSAEWOULDBLOCK || anError == WSAEINPROGRESS || anError == WSAENOTCONN;
#else
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR || errno == ENOTCONN;
#endif
}

static void Configure(NativeSocket theSocket)
{
	int aYes = 1;
	setsockopt(theSocket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&aYes), sizeof(aYes));
	setsockopt(theSocket, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&aYes), sizeof(aYes));
#ifdef _WIN32
	u_long aNonBlocking = 1;
	ioctlsocket(theSocket, FIONBIO, &aNonBlocking);
#else
	fcntl(theSocket, F_SETFL, fcntl(theSocket, F_GETFL, 0) | O_NONBLOCK);
#endif
}

bool Net::Startup()
{
#ifdef _WIN32
	static const bool aReady = [] { WSADATA aData; return WSAStartup(MAKEWORD(2, 2), &aData) == 0; }();
	return aReady;
#else
	std::signal(SIGPIPE, SIG_IGN);
	return true;
#endif
}

Net::Socket Net::Listen(uint16_t thePort)
{
	NativeSocket aSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (static_cast<Socket>(aSocket) == INVALID)
		return INVALID;

	int aYes = 1;
#ifdef _WIN32
	setsockopt(aSocket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&aYes), sizeof(aYes));
#else
	setsockopt(aSocket, SOL_SOCKET, SO_REUSEADDR, &aYes, sizeof(aYes));
#endif
	sockaddr_in anAddress{};
	anAddress.sin_family = AF_INET;
	anAddress.sin_addr.s_addr = htonl(INADDR_ANY);
	anAddress.sin_port = htons(thePort);
	Socket aResult = static_cast<Socket>(aSocket);
	if (bind(aSocket, reinterpret_cast<sockaddr*>(&anAddress), sizeof(anAddress)) != 0 || listen(aSocket, 64) != 0)
	{
		Close(aResult);
		return INVALID;
	}
	Configure(aSocket);
	return aResult;
}

Net::Socket Net::Accept(Socket theListener)
{
	NativeSocket aSocket = accept(static_cast<NativeSocket>(theListener), nullptr, nullptr);
	if (static_cast<Socket>(aSocket) == INVALID)
		return INVALID;
	Configure(aSocket);
	return static_cast<Socket>(aSocket);
}

Net::Socket Net::Connect(const std::string& theHost, uint16_t thePort)
{
	addrinfo aHints{};
	aHints.ai_family = AF_UNSPEC;
	aHints.ai_socktype = SOCK_STREAM;
	addrinfo* aList = nullptr;
	if (getaddrinfo(theHost.c_str(), std::to_string(thePort).c_str(), &aHints, &aList) != 0 || aList == nullptr)
		return INVALID;

	// the relay listens on IPv4, so prefer that when a name resolves to both
	addrinfo* aPick = aList;
	for (addrinfo* anInfo = aList; anInfo; anInfo = anInfo->ai_next)
	{
		if (anInfo->ai_family == AF_INET)
		{
			aPick = anInfo;
			break;
		}
	}
	NativeSocket aSocket = socket(aPick->ai_family, aPick->ai_socktype, aPick->ai_protocol);
	Socket aResult = static_cast<Socket>(aSocket);
	if (aResult != INVALID)
	{
		Configure(aSocket);
		if (connect(aSocket, aPick->ai_addr, static_cast<int>(aPick->ai_addrlen)) != 0 && !WouldBlock())
			Close(aResult);
	}
	freeaddrinfo(aList);
	return aResult;
}

void Net::Close(Socket& theSocket)
{
	if (theSocket == INVALID)
		return;
#ifdef _WIN32
	closesocket(static_cast<NativeSocket>(theSocket));
#else
	close(static_cast<NativeSocket>(theSocket));
#endif
	theSocket = INVALID;
}

void Net::FinishSending(Socket theSocket)
{
#ifdef _WIN32
	shutdown(static_cast<NativeSocket>(theSocket), SD_SEND);
#else
	shutdown(static_cast<NativeSocket>(theSocket), SHUT_WR);
#endif
	uint8_t aBuffer[4096];	// closing with unread data would reset the connection
	while (Receive(theSocket, aBuffer, sizeof(aBuffer)) > 0) {}
}

void Net::Poll(std::vector<PollItem>& theItems, int theTimeoutMs)
{
	std::vector<pollfd> aFds(theItems.size());
	for (size_t i = 0; i < theItems.size(); i++)
	{
		aFds[i].fd = static_cast<NativeSocket>(theItems[i].mSocket);
		aFds[i].events = static_cast<short>(POLLIN | (theItems[i].mWantWrite ? POLLOUT : 0));
	}
	if (aFds.empty())
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(theTimeoutMs));
		return;
	}
	if (poll(aFds.data(), static_cast<unsigned int>(aFds.size()), theTimeoutMs) <= 0)
		return;
	for (size_t i = 0; i < theItems.size(); i++)
	{
		theItems[i].mReadable = (aFds[i].revents & (POLLIN | POLLHUP)) != 0;
		theItems[i].mWritable = (aFds[i].revents & POLLOUT) != 0;
		theItems[i].mFailed = (aFds[i].revents & (POLLERR | POLLNVAL)) != 0;
	}
}

int Net::Send(Socket theSocket, const uint8_t* theData, size_t theSize)
{
	const auto aResult = send(static_cast<NativeSocket>(theSocket), reinterpret_cast<const char*>(theData), static_cast<int>(std::min<size_t>(theSize, 65536)), 0);
	return aResult >= 0 ? static_cast<int>(aResult) : WouldBlock() ? 0 : -1;
}

int Net::Receive(Socket theSocket, uint8_t* theData, size_t theSize)
{
	const auto aResult = recv(static_cast<NativeSocket>(theSocket), reinterpret_cast<char*>(theData), static_cast<int>(theSize), 0);
	return aResult > 0 ? static_cast<int>(aResult) : aResult == 0 ? -1 : WouldBlock() ? 0 : -1;
}
