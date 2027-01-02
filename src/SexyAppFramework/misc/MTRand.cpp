/*
Copyright (C) 1997 - 2002, Makoto Matsumoto and Takuji Nishimura,
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

3. The names of its contributors may not be used to endorse or promote
products derived from this software without specific prior written
permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


Any feedback is very welcome.
http://www.math.sci.hiroshima-u.ac.jp/~m-mat/MT/emt.html
email: m-mat @ math.sci.hiroshima-u.ac.jp (remove space)
*/

#include "MTRand.h"
#include "Debug.h"
#include <cstdint>
#include <stdio.h>

using namespace Sexy;

/* Period parameters */
constexpr const int MTRAND_M = 397;
constexpr const uint32_t MATRIX_A = 0x9908b0df;   /* constant vector a */
constexpr const uint32_t UPPER_MASK = 0x80000000; /* most significant w-r bits */
constexpr const uint32_t LOWER_MASK = 0x7fffffff; /* least significant r bits */

/* Tempering parameters */
constexpr uint32_t TEMPERING_MASK_B = 0x9d2c5680;
constexpr uint32_t TEMPERING_MASK_C = 0xefc60000;
constexpr uint32_t TEMPERING_SHIFT_U(uint32_t y) { return y >> 11; }
constexpr uint32_t TEMPERING_SHIFT_S(uint32_t y) { return y << 7; }
constexpr uint32_t TEMPERING_SHIFT_T(uint32_t y) { return y << 15; }
constexpr uint32_t TEMPERING_SHIFT_L(uint32_t y) { return y >> 18; }


MTRand::MTRand(const std::string& theSerialData)
{
	SRand(theSerialData);
}

MTRand::MTRand(uint32_t seed)
{
	SRand(seed);
}

MTRand::MTRand()
{
	SRand(4357);
}

static int gRandAllowed = 0;
void MTRand::SetRandAllowed(bool allowed)
{
	if (allowed)
	{
		if (gRandAllowed>0)
			gRandAllowed--;
		else
			DBG_ASSERT(false); // mismatched calls
	}
	else
		gRandAllowed++;
}

void MTRand::SRand(const std::string& theSerialData)
{
	if (theSerialData.size() == MTRAND_N*4 + 4)
	{
		// little-endian, 4 bytes per word: independent of host byte order
		const char* aPtr = theSerialData.c_str();
		for (int i = 0; i < MTRAND_N; i++)
		{
			mt[i] = static_cast<uint32_t>(static_cast<unsigned char>(aPtr[0])) |
				(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[1])) << 8) |
				(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[2])) << 16) |
				(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[3])) << 24);
			aPtr += 4;
		}
		mti = static_cast<int>(
			static_cast<uint32_t>(static_cast<unsigned char>(aPtr[0])) |
			(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[1])) << 8) |
			(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[2])) << 16) |
			(static_cast<uint32_t>(static_cast<unsigned char>(aPtr[3])) << 24));
		if (mti < 1 || mti > MTRAND_N) // reject out-of-range index before it can drive a negative read
			SRand(4357);
	}
	else
		SRand(4357);
}

void MTRand::SRand(uint32_t seed)
{
	if (seed == 0)
		seed = 4357;

	/* setting initial seeds to mt[MTRAND_N] using         */
	/* the generator Line 25 of Table 1 in          */
	/* [KNUTH 1981, The Art of Computer Programming */
	/*    Vol. 2 (2nd Ed.), pp102]                  */
	mt[0] = seed;
	for (mti=1; mti< MTRAND_N; mti++)
	{
		mt[mti] =
			(1812433253U * (mt[mti-1] ^ (mt[mti-1] >> 30)) + static_cast<uint32_t>(mti));
		/* See Knuth TAOCP Vol2. 3rd Ed. P.106 for multiplier. */
		/* In the previous versions, MSBs of the seed affect   */
		/* only MSBs of the array mt[].                        */
		/* 2002/01/09 modified by Makoto Matsumoto             */
	}
}

uint32_t MTRand::Next()
{
	DBG_ASSERT(gRandAllowed==0);
	return NextNoAssert();
}

uint32_t MTRand::NextNoAssert()
{
	uint32_t y;

	if (mti >= MTRAND_N) {
		int kk;

		for (kk=0;kk<MTRAND_N-MTRAND_M;kk++) {
			y = (mt[kk]&UPPER_MASK)|(mt[kk+1]&LOWER_MASK);
			mt[kk] = mt[kk+MTRAND_M] ^ (y >> 1) ^ ((0U - (y & 0x1U)) & MATRIX_A); // (y & 1) ? MATRIX_A : 0 via all-ones mask, branch- and table-free for auto-vectorization
		}
		for (;kk<MTRAND_N-1;kk++) {
			y = (mt[kk]&UPPER_MASK)|(mt[kk+1]&LOWER_MASK);
			mt[kk] = mt[kk+(MTRAND_M-MTRAND_N)] ^ (y >> 1) ^ ((0U - (y & 0x1U)) & MATRIX_A);
		}
		y = (mt[MTRAND_N-1]&UPPER_MASK)|(mt[0]&LOWER_MASK);
		mt[MTRAND_N-1] = mt[MTRAND_M-1] ^ (y >> 1) ^ ((0U - (y & 0x1U)) & MATRIX_A);

		mti = 0;
	}

	y = mt[mti++];
	y ^= TEMPERING_SHIFT_U(y);
	y ^= TEMPERING_SHIFT_S(y) & TEMPERING_MASK_B;
	y ^= TEMPERING_SHIFT_T(y) & TEMPERING_MASK_C;
	y ^= TEMPERING_SHIFT_L(y);

	return y & 0x7FFFFFFF;
}

uint32_t MTRand::NextNoAssert(uint32_t range)
{
	return NextNoAssert() % range;
}

uint32_t MTRand::Next(uint32_t range)
{
	DBG_ASSERT(gRandAllowed==0);
	return NextNoAssert( range );
}

float MTRand::NextNoAssert(float range)
{
	return (float) ((double)NextNoAssert() / (double)0x7FFFFFFF * range);
}

float MTRand::Next(float range)
{
	DBG_ASSERT(gRandAllowed==0);
	return NextNoAssert(range);
}

std::string MTRand::Serialize()
{
	std::string aString;

	// little-endian, 4 bytes per word: independent of host byte order
	aString.resize(MTRAND_N*4 + 4);
	char* aPtr = aString.data();
	for (int i = 0; i < MTRAND_N; i++)
	{
		uint32_t aValue = mt[i];
		*aPtr++ = static_cast<char>(aValue & 0xFF);
		*aPtr++ = static_cast<char>((aValue >> 8) & 0xFF);
		*aPtr++ = static_cast<char>((aValue >> 16) & 0xFF);
		*aPtr++ = static_cast<char>((aValue >> 24) & 0xFF);
	}
	uint32_t aMti = static_cast<uint32_t>(mti);
	*aPtr++ = static_cast<char>(aMti & 0xFF);
	*aPtr++ = static_cast<char>((aMti >> 8) & 0xFF);
	*aPtr++ = static_cast<char>((aMti >> 16) & 0xFF);
	*aPtr++ = static_cast<char>((aMti >> 24) & 0xFF);

	return aString;
}
