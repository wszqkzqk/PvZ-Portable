#ifndef PVZP_SEXYAPPFRAMEWORK_MISC_MTRAND_H
#define PVZP_SEXYAPPFRAMEWORK_MISC_MTRAND_H

#include <string>
#include <stdint.h>

namespace Sexy
{

constexpr const int MTRAND_N = 624;

class MTRand
{
	uint32_t mt[MTRAND_N]; /* the array for the state vector  */
	int mti;

public:
	MTRand(const std::string& theSerialData);
	MTRand(uint32_t seed);
	MTRand();

	void SRand(const std::string& theSerialData);
	void SRand(uint32_t seed);
	uint32_t NextNoAssert();
	uint32_t Next();
	uint32_t NextNoAssert(uint32_t range);
	uint32_t Next(uint32_t range);
	float NextNoAssert(float range);
	float Next( float range );

	std::string Serialize();

	static void SetRandAllowed(bool allowed);
};

struct MTAutoDisallowRand
{
	MTAutoDisallowRand() { MTRand::SetRandAllowed(false); }
	~MTAutoDisallowRand() { MTRand::SetRandAllowed(true); }
};

}

#endif //PVZP_SEXYAPPFRAMEWORK_MISC_MTRAND_H
