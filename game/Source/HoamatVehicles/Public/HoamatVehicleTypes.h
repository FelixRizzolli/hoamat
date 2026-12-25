#pragma once

#include "CoreMinimal.h"
#include "HoamatSurface.h"
#include "HoamatVehicleData.h"
#include "HoamatVehicleTypes.generated.h"

/** One wheel as sounds, skid marks and dust need it. World positions in cm. */
USTRUCT(BlueprintType)
struct FHoamatWheelTelemetry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Wheel", meta = (ScriptName = "OnGround"))
	bool bContact = false;

	/** Where the tyre touches the ground */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	FVector Contact = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	FVector Normal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	EHoamatSurface Surface = EHoamatSurface::Asphalt;

	/** Along: 0 rolls, 1 spins, -1 is locked */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float Slip = 0;

	/** Sideways, degrees */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float SlipAngle = 0;

	/** Use of the grip. 1: at the limit, above: sliding. Tyres begin to sing at about 0.8. */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float Sliding = 0;

	/** Rubber over ground, m/s. More than 0 only while sliding. */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float SlideSpeed = 0;

	/** Speed of the tyre surface, m/s */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float RollSpeed = 0;

	/** Weight on the wheel, N */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float Load = 0;

	/** Spring, cm up from standing */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float Travel = 0;

	/** Speed of the spring, cm/s. For thumps over kerbs and holes */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float TravelSpeed = 0;

	/** Tyre pressure. 0: flat */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	float Air = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	bool bABS = false;
};

/** Everything a sound, a dashboard or another driver may want to know. New every frame. */
USTRUCT(BlueprintType)
struct FHoamatVehicleTelemetry
{
	GENERATED_BODY()

	/** Backwards is negative */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle")
	float SpeedKmh = 0;

	/** Forward, right, up in g, as the driver feels it: standing (0, 0, 1) */
	UPROPERTY(BlueprintReadOnly, Category = "Vehicle")
	FVector Acceleration = FVector(0, 0, 1);

	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float RPM = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float IdleRPM = 800;

	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float MaxRPM = 6000;

	/** Throttle that reaches the engine, 0..1 */
	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float Load = 0;

	/** Torque at the crankshaft in Nm, negative when the engine brakes */
	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float Torque = 0;

	/** Turbo pressure 0..1 */
	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float Boost = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	bool bRunning = false;

	/** The limiter cuts the fuel */
	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	bool bLimiter = false;

	/** Part of the body below water, 0..1 */
	UPROPERTY(BlueprintReadOnly, Category = "Engine")
	float Submerged = 0;

	/** -1 reverse, 0 neutral */
	UPROPERTY(BlueprintReadOnly, Category = "Gearbox")
	int32 Gear = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Gearbox")
	bool bShifting = false;

	/** Automatic or stepless gearbox: show D and R instead of numbers */
	UPROPERTY(BlueprintReadOnly, Category = "Gearbox")
	bool bAutomatic = false;

	/** After the driver aids */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	float Throttle = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	float Brake = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	bool bHandbrake = false;

	/** Of the front wheels, degrees, right positive */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	float SteerAngle = 0;

	/** Of a two-wheeler, degrees, right positive */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	float Lean = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Aids")
	bool bABS = false;

	UPROPERTY(BlueprintReadOnly, Category = "Aids")
	bool bTractionControl = false;

	/** Front left, front right, rear left, ... A single wheel counts once. */
	UPROPERTY(BlueprintReadOnly, Category = "Wheel")
	TArray<FHoamatWheelTelemetry> Wheels;
};

/** A hit of the bodywork */
USTRUCT(BlueprintType)
struct FHoamatImpact
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	FVector Location = FVector::ZeroVector;

	/** Away from what was hit */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	FVector Normal = FVector::UpVector;

	/** Change of speed in km/h. 5: parking bump, 30: serious, 60: wreck */
	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	float Strength = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	TObjectPtr<AActor> Other;

	UPROPERTY(BlueprintReadOnly, Category = "Impact")
	EHoamatSurface Surface = EHoamatSurface::Asphalt;
};

/** Driver aids, an option of the player. The vehicle's own equipment is a separate question. */
USTRUCT(BlueprintType)
struct FHoamatDriveAids
{
	GENERATED_BODY()

	/** Also for vehicles that never had it */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bABS = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bTractionControl = false;

	/** False: not even where the real vehicle has it */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bFactoryAids = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bAutoGears = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bAutoClutch = true;

	/** Stands still by itself and does not roll back when starting uphill */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aids")
	bool bHillHold = true;
};

/** What a driver does with the pedals. For AI drivers: one call per frame with SetDriverInput. */
USTRUCT(BlueprintType)
struct FHoamatDriverInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver")
	float Throttle = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver")
	float Brake = 0;

	/** Angle of the front wheels in degrees, right positive. The hands still need their time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver")
	float SteerAngle = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver")
	bool bHandbrake = false;

	/** Throttle drives backwards */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver")
	bool bReverse = false;
};

UENUM(BlueprintType)
enum class EHoamatPartState : uint8
{
	Closed,
	/** Opened by somebody */
	Open,
	/** The lock is broken, it swings */
	Loose,
	Lost
};

/** A dent. In the vehicle's axes from the ground under its middle, cm */
USTRUCT(BlueprintType)
struct FHoamatVehicleDent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	FVector Position = FVector::ZeroVector;

	/** Where the metal goes, and how far */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	FVector Push = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	float Radius = 40;
};

/** Everything that is broken. Part of the save block. */
USTRUCT(BlueprintType)
struct FHoamatVehicleDamage
{
	GENERATED_BODY()

	/** 1 is new. Below 0.5 it loses power and smokes, at 0 the engine is dead. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	float Engine = 1;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	TArray<FHoamatVehicleDent> Dents;

	/** By name of the part, only those that are not closed */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	TMap<FName, EHoamatPartState> Parts;

	/** Tyre pressure of every wheel */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	TArray<float> Air;

	/** Bent steering of every wheel, degrees */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	TArray<float> Bent;

	/** Seconds it burns already. 0: no fire */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	float Fire = 0;

	/** Black and dead */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Damage")
	bool bBurntOut = false;
};

/** Save block of one vehicle */
USTRUCT(BlueprintType)
struct FHoamatVehicleSave
{
	GENERATED_BODY()

	/** UHoamatVehicleData::Key, to find the data again in the catalog */
	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	FName Key;

	/** Ground under the middle of the vehicle */
	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	FTransform Place;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	bool bHandbrake = false;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	bool bEngineOn = true;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	bool bFrontDrive = false;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	FName Skin;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "Save")
	FHoamatVehicleDamage Damage;
};
