#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatVehicleSolver.h"
#include "HoamatVehicleTypes.h"
#include "HoamatVehicleMovement.generated.h"

class UPrimitiveComponent;

/**
 * Moves the chassis of a vehicle: feels the ground under the wheels, lets the solver work out the frame
 * and gives the physics engine the change of speed. Collisions stay with the engine.
 */
UCLASS()
class UHoamatVehicleMovement : public UActorComponent
{
	GENERATED_BODY()

public:
	UHoamatVehicleMovement();

	/** Before the chassis is registered */
	void SetUp(UPrimitiveComponent* InChassis, const UHoamatVehicleData* InData);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

	// pedals and levers
	float Throttle = 0;
	float Brake = 0;
	float Steering = 0;
	float Clutch = 0;
	bool bHandbrake = false;
	/** What pulls this trailer: its brakes follow that vehicle */
	TWeakObjectPtr<UHoamatVehicleMovement> TowedBy;
	bool bEngineOn = true;

	/** Part of the body below water, and how full it has run, both 0..1 */
	float Submerged = 0;
	float Flood = 0;
	/** Seconds the engine has been below water */
	float Drowning = 0;
	bool bFrontDrive = true;
	bool bLockFront = false;
	bool bLockRear = false;
	bool bLockCentre = false;
	int32 ManualGear = 1;
	bool bAi = false;
	FHoamatDriverInput Ai;
	FHoamatDriveAids Aids;
	bool bHasRider = false;

	void Restart();
	void Wake();
	void FillTelemetry(FHoamatVehicleTelemetry& Out) const;
	/** Hub now, from the ground under the middle of the vehicle, cm */
	FVector HubPosition(int32 Wheel) const;
	int32 WheelsOnGround() const;
	bool IsResting() const { return bResting; }

	HoamatDrive::FSolver Solver;

private:
	bool FeelGround(int32 Wheel, const HoamatDrive::FBody& Body, float DeltaTime, HoamatDrive::FContact& Contact, bool bMiddleOnly = false);
	/** Notes a wall higher than the hub that the wheel stands against. The box of the chassis alone would miss it, it hangs higher. */
	void FeelWall(const FVector& Hub, const FVector& Way, double Radius);
	void PushFromWalls(const HoamatDrive::FBody& Body, float DeltaTime);
	HoamatDrive::FControls ReadPedals(float DeltaTime);
	/** Buoyancy and current. Water runs in, so that a car floats for a while and then sinks. */
	void Swim(float DeltaTime);
	bool MayRest(const HoamatDrive::FBody& Body, const HoamatDrive::FControls& Controls) const;

	UPROPERTY()
	TObjectPtr<UPrimitiveComponent> Chassis;

	UPROPERTY()
	TObjectPtr<const UHoamatVehicleData> Data;

	struct FWall
	{
		FVector Hub;
		FVector Normal;
		double Depth;
	};

	TArray<HoamatDrive::FContact> Contacts;
	TArray<FWall> Walls;
	TArray<EHoamatSurface> Surfaces;
	TArray<double> TravelSpeeds;
	/** How far each wheel has rolled since the ground was last uneven, m */
	TArray<double> Evens;
	FVector Felt = FVector(0, 0, 1);
	FVector LastVelocity = FVector::ZeroVector;
	float StillTime = 0;
	float RestTime = 0;
	float BackTime = 0;
	bool bBackwards = false;
	bool bResting = false;
};
