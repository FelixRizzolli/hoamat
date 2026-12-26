#pragma once

#include "CoreMinimal.h"

/**
 * What the fields need from their neighbours. The module that joins all fills it and calls
 * UHoamatFieldsSubsystem::SetGame. As it is here it works alone: summer, a light wind, nothing breaks.
 * Places are in centimetres.
 */
class HOAMATFIELDS_API IHoamatFieldsGame
{
public:
	virtual ~IHoamatFieldsGame() = default;

	/** What a thing that can break is now */
	struct FState
	{
		int64 Id = 0;
		/** 0 whole, 1 damaged, 2 broken */
		int32 Stage = 0;
		/** Where the blow went to, in degrees */
		float Yaw = 0;
	};
	struct FBroken
	{
		FVector Foot = FVector::ZeroVector;
		int32 Stage = 0;
		float Yaw = 0;
	};

	// HoamatDestruction. Only sections near the player are there.
	/** Kind of breakables.json; Length in metres along the row, 0: as in the kind. -1: it does not know it. */
	virtual int32 AddThing(FName Kind, const FVector& Foot, float Yaw, float Length, FState& Out) { return INDEX_NONE; }
	virtual void RemoveThing(int32 Thing) {}

	/** HoamatSave, the damage list: everything that is broken around a place, for tiles that come into sight */
	virtual void FindBroken(const FVector& Place, float Radius, TArray<FBroken>& Out) const {}

	// HoamatSky
	/** 0 winter, 1 spring, 2 summer, 2.5 ripe, 3 autumn */
	virtual float GetSeason() const { return 2; }
	/** m/s */
	virtual FVector2D GetWind(const FVector& Place) const { return FVector2D(1.5, 0.6); }
};
