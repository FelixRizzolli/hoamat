#pragma once

#include "CoreMinimal.h"

class UHoamatVehicleData;

/** What is wanted of a place for a vehicle */
struct FHoamatParkingWish
{
	/** Centimetres. The height counts only for Top and Bottom. */
	FVector Near = FVector::ZeroVector;
	/** The ground is looked for between these heights */
	double Top = 500000;
	double Bottom = -50000;
	/** The first places are so far away */
	float From = 600;
	/** Tried first, degrees */
	TOptional<double> Yaw;
	const AActor* Ignored = nullptr;
};

enum class EHoamatParking : uint8
{
	/** Nothing found, the vehicle must not be put anywhere */
	None,
	/** Near, on even ground, the driver's door can be reached and the way ahead is free */
	Good,
	/** The same, but further away than 25 m */
	Far,
	/** On a road or its verge, even and free, but the door or the way ahead may be blocked */
	Road
};

/** Looks for a place where a vehicle can stand and drive off */
struct HOAMATVEHICLES_API FHoamatParking
{
	static EHoamatParking Find(const UWorld& World, const UHoamatVehicleData& Data, const FHoamatParkingWish& Wish, FVector& Ground, FRotator& Facing);

	/** No wall or high kerb between its wheels */
	static bool StandsEven(const UWorld& World, const UHoamatVehicleData& Data, const FTransform& OnGround, const FHoamatParkingWish& Wish);
};
