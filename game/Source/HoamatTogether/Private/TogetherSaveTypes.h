#pragma once

#include "CoreMinimal.h"
#include "TogetherSaveTypes.generated.h"

/** Block "clock", only while there is no sky */
USTRUCT()
struct FTogetherClockSave
{
	GENERATED_BODY()

	UPROPERTY()
	FDateTime Time = FDateTime(2026, 6, 15, 10, 0, 0);
};

/** A block of a module that gives bytes */
USTRUCT()
struct FTogetherBytesSave
{
	GENERATED_BODY()

	UPROPERTY()
	FString Base64;
};

USTRUCT()
struct FTogetherLentVehicle
{
	GENERATED_BODY()

	UPROPERTY()
	FName Tag;

	UPROPERTY()
	FName Vehicle;

	UPROPERTY()
	FVector Place = FVector::ZeroVector;
};

/** Block "lent": which of the vehicles belong to a job */
USTRUCT()
struct FTogetherLentSave
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FTogetherLentVehicle> Vehicles;
};

/** Block "vehicle_state": damage and switches of the vehicles, in the order of the block "world" */
USTRUCT()
struct FTogetherVehiclesSave
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FString> Vehicles;
};
