#pragma once

#include "CoreMinimal.h"
#include "Misc/Crc.h"

/** Chance that only depends on what is asked, never on the order of calls: the same seed gives the same week */
namespace PeopleMath
{
	inline uint32 Key(FName Id)
	{
		return FCrc::StrCrc32(*Id.ToString().ToLower());
	}

	inline uint32 Mix(uint32 Hash, uint32 Value)
	{
		Hash ^= Value + 0x9e3779b9u + (Hash << 6) + (Hash >> 2);
		Hash ^= Hash >> 16;
		Hash *= 0x85ebca6bu;
		Hash ^= Hash >> 13;
		Hash *= 0xc2b2ae35u;
		return Hash ^ (Hash >> 16);
	}

	/** Degrees */
	inline float YawTo(const FVector& From, const FVector& To)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X));
	}

	/** 0 to 1 */
	template <typename... Values>
	float Roll(uint32 Seed, Values... Parts)
	{
		uint32 Hash = Seed;
		((Hash = Mix(Hash, uint32(Parts))), ...);
		return float(Hash >> 8) / float(1 << 24);
	}
}
