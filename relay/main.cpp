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

// Standalone relay: run it on a machine every player can reach, e.g. a small VPS.
#include "Net/RelayServer.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
	const int aPort = argc > 1 ? std::atoi(argv[1]) : Net::DEFAULT_PORT;
	if (aPort < 1 || aPort > 65535)
	{
		std::fprintf(stderr, "usage: pvz-relay [port] [ms per turn, for tests]\n");
		return 2;
	}
	Net::RelayServer aServer;
	if (argc > 2)
		aServer.mTurnMs = std::max(1, std::atoi(argv[2]));
	if (!aServer.Listen(static_cast<uint16_t>(aPort)))
	{
		std::fprintf(stderr, "pvz-relay: cannot listen on port %d\n", aPort);
		return 1;
	}
	std::printf("pvz-relay: listening on port %d\n", aPort);
	std::fflush(stdout);
	for (;;)
		aServer.Step(5);
}
