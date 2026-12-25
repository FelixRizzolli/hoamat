#pragma once

#include "CoreMinimal.h"
#include "HoamatRide.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatVehicleRide.generated.h"

/** Lets persons get into an AHoamatVehicle. The seats are found in rides.json under the name of its data. */
UCLASS()
class HOAMAT_API UHoamatVehicleRide : public UHoamatRide
{
	GENERATED_BODY()

public:
	virtual FTransform GetBase() const override;
	virtual FText GetDisplayName() const override;
	virtual float GetSteering() const override;
	virtual void DriverChanged(AHoamatPerson* Driver) override;
};

/** Adds a UHoamatVehicleRide to every vehicle, whoever puts it into the world */
UCLASS()
class HOAMAT_API UHoamatVehicleRides : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;

private:
	FDelegateHandle Spawned;

	void Add(AActor* Actor);
};
