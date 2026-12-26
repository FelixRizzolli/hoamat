#pragma once

#include "CoreMinimal.h"

class IPeopleMovement;

/** A way on foot from one place to another, in cm */
struct FPeopleRoute
{
	TArray<FVector> Points;
	/** 0 if no way leads there */
	float Length = 0;

	/** 0 is the start, 1 the end */
	FVector At(float Part) const;
};

/**
 * The ways of the persons without a body, each searched once and then kept. A search costs about 0.1 ms, so
 * the caller decides how many it makes in a frame.
 */
class HOAMATPEOPLE_API FPeopleRoutes
{
public:
	/** Null if nobody has searched this way yet */
	const FPeopleRoute* Find(const FVector2D& From, const FVector2D& To) const;
	const FPeopleRoute& Search(const FVector& From, const FVector& To, const IPeopleMovement& Movement);
	void Reset() { Known.Reset(); }
	int32 Num() const { return Known.Num(); }

private:
	/** Start and end in half metres */
	using FKey = TPair<FIntPoint, FIntPoint>;
	/** About 1 KB each */
	static constexpr int32 MostKnown = 6000;

	TMap<FKey, FPeopleRoute> Known;

	static FKey KeyOf(const FVector2D& From, const FVector2D& To);
};
