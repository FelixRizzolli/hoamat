#pragma once

#include "CoreMinimal.h"
#include "HoamatTrafficTypes.generated.h"

/** Time and weather as far as traffic cares. Given by whoever owns them, see SetConditions. */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficConditions
{
	GENERATED_BODY()

	/** Local time, 0 to 24 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	float Hour = 10;

	/** 1 to 12. Tractors in the harvest, motorcycles in summer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	int32 Month = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	bool bWeekend = false;

	/** Rain or snow, 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	float Wet = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	bool bLamps = false;
};

UENUM(BlueprintType)
enum class EHoamatTrafficEvent : uint8
{
	/** A driver hoots. VehicleId */
	Horn,
	/** Two vehicles, or a vehicle and Actor. Strength in km/h */
	Crash,
	/** A passer-by was hit and lies on the ground. PersonId, Strength in km/h, Actor if it was the player's vehicle */
	PersonHit,
	/** A driver got out after a crash, out of fear or because somebody took the vehicle. VehicleId, PersonId */
	DriverOut,
	/** People run away from Place */
	Panic,
	/** A unit is where it was sent, or close behind the one it follows. UnitId */
	UnitThere,
	/** A unit has not got on for a while. UnitId */
	UnitBlocked,
	/** A unit crashed or found no way. UnitId; it will not come any more */
	UnitLost
};

USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	EHoamatTrafficEvent Event = EHoamatTrafficEvent::Horn;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FVector Place = FVector::ZeroVector;

	/** km/h */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Strength = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 VehicleId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 PersonId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 UnitId = 0;

	/** Kind of the vehicle from traffic.json */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FName Kind;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	TWeakObjectPtr<AActor> Actor;
};

/** One vehicle of the traffic */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficVehicle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FName Kind;

	/** Model from traffic.json, for example Golf */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FName Model;

	/** On the ground under the middle */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FTransform Transform;

	/** cm/s along the vehicle */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Speed = 0;

	/** Length, width and height in cm */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FVector Size = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	bool bHasDriver = false;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	bool bParked = false;

	/** Set while the vehicle is a real one with physics */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	TWeakObjectPtr<AActor> Actor;
};

UENUM(BlueprintType)
enum class EHoamatPosture : uint8
{
	Walk,
	Stand,
	Sit,
	Run,
	Lie
};

/** One passer-by, or a travelling person */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficPerson
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Id = 0;

	/** Chooses the looks, always the same for one person. Passers-by are adults. */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Seed = 0;

	/** Name from FHoamatTrip, none for passers-by */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FName Person;

	/** Between the feet */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FTransform Transform;

	/** cm/s */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Speed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	EHoamatPosture Posture = EHoamatPosture::Stand;
};

/** Sends a vehicle of the police, the ambulance or the fire brigade, or anybody who follows somebody */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatUnitOrder
{
	GENERATED_BODY()

	/** Kind from traffic.json: Police, Ambulance, FireEngine, or any other */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	FName Kind = TEXT("Police");

	/** Where to go. Not used while there is a Target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	FVector Place = FVector::ZeroVector;

	/** Follows this one and stays behind it */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	TWeakObjectPtr<AActor> Target;

	/** Others make way, red lights and priority do not count */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	bool bBlueLight = true;

	/** Where it starts. Zero: out of sight, 300 m away or more */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Traffic")
	FVector From = FVector::ZeroVector;
};

UENUM(BlueprintType)
enum class EHoamatUnitState : uint8
{
	None,
	/** The way is being looked for */
	Starting,
	Driving,
	There,
	Lost
};

USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatUnitStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	EHoamatUnitState State = EHoamatUnitState::None;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FHoamatTrafficVehicle Vehicle;

	/** At free speed, below 0 if not known */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float SecondsLeft = -1;
};

/** A place on a road, for example for a road block */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatRoadSpot
{
	GENERATED_BODY()

	/** Middle of the road; X points along the way of travel */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FTransform Transform;

	/** From edge to edge, cm */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Width = 0;

	/** Along the road from where the search began, cm */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Distance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	bool bOneWay = false;
};

/** What a saved game keeps of the traffic. Everything else fills in again by itself. */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficSave
{
	GENERATED_BODY()

	/** Vehicles that stand around without a driver: Kind, Look, place, yaw */
	UPROPERTY(SaveGame)
	TArray<FName> LeftKinds;

	UPROPERTY(SaveGame)
	TArray<uint8> LeftLooks;

	UPROPERTY(SaveGame)
	TArray<FVector> LeftPlaces;

	UPROPERTY(SaveGame)
	TArray<float> LeftYaws;

	/** Closed roads: middle and radius in cm */
	UPROPERTY(SaveGame)
	TArray<FVector4> Closed;
};

USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrafficStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Vehicles = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Parked = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Persons = 0;

	/** Game thread, ms per frame, mean and worst since the last call of ResetStats */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Milliseconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Worst = 0;

	/** Half of the frames took less, and 95 of 100 */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Median = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Most = 0;

	/** Of these for the simulation and for the drawing */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Simulation = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	float Drawing = 0;

	/** Parts of the drawing: handing over the instances, moving the collision, looking for the ground */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	FVector DrawingParts = FVector::ZeroVector;

	/** Vehicles that are real actors at the moment */
	UPROPERTY(BlueprintReadOnly, Category = "Traffic")
	int32 Real = 0;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FHoamatTrafficReported, const FHoamatTrafficReport&);

/**
 * Bodies for persons near the player, made by whoever has them. Until somebody calls SetBodies the
 * traffic draws simple figures. Game thread only.
 */
class HOAMATTRAFFIC_API IHoamatTrafficBodies
{
public:
	virtual ~IHoamatTrafficBodies() = default;

	/** A person comes near. False: no body free, the traffic draws its simple figure and asks again later. */
	virtual bool ShowPerson(const FHoamatTrafficPerson& Person) = 0;
	/** Every frame for persons that are shown */
	virtual void MovePerson(const FHoamatTrafficPerson& Person) = 0;
	virtual void HidePerson(int32 Id) = 0;
};
