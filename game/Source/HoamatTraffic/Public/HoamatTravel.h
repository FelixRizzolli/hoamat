#pragma once

#include "CoreMinimal.h"
#include "HoamatTravel.generated.h"

/** How a person goes somewhere */
UENUM(BlueprintType)
enum class EHoamatTravelMode : uint8
{
	Walk,
	Drive,
	/** On foot for short ways, by vehicle for long ones */
	Any
};

UENUM(BlueprintType)
enum class EHoamatTravelState : uint8
{
	/** Not known, or forgotten after it ended */
	None,
	/** The way is known, it is not yet time to go */
	Waiting,
	Moving,
	/** Ended: the person stands at the goal */
	Arrived,
	/** Something has been in the way for longer than Patience. The person keeps trying until somebody cancels. */
	Blocked,
	/** Ended: hit by a vehicle, held by InterruptTrip or replaced by a new trip */
	Interrupted,
	/** Ended before it began: no path or road leads there */
	NoWay
};

/** "Send person X from A to B, on foot or by vehicle, and be there in T seconds" */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTrip
{
	GENERATED_BODY()

	/** The person. One trip at a time: a new one interrupts the old one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	FName Person;

	/** World positions in cm. The nearest path or road is used, the last metres go straight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	FVector From = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	FVector To = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	EHoamatTravelMode Mode = EHoamatTravelMode::Any;

	/**
	 * Seconds from now until the person should be there, in the seconds in which the world moves, not
	 * in those of a faster game clock: (T - now) / clock speed. The person waits at From until it is time
	 * to go. 0 goes at once.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	float ArriveIn = 0;

	/** Usual walking speed in m/s. A late person walks up to a third faster. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	float WalkSpeed = 1.35f;

	/** Kind of vehicle from Content/Hoamat/Traffic/traffic.json, for example Car, Scooter, Tractor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	FName Vehicle = TEXT("Car");

	/** Seconds of standing still, other than for traffic rules, after which Blocked is reported */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Travel")
	float Patience = 30;
};

/** Where a travelling person is now */
USTRUCT(BlueprintType)
struct HOAMATTRAFFIC_API FHoamatTripStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	EHoamatTravelState State = EHoamatTravelState::None;

	/** Feet of the person, or the ground under the middle of the vehicle */
	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	FVector Position = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	float Yaw = 0;

	/** cm/s, for the walking animation */
	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	float Speed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	bool bInVehicle = false;

	/** Expected seconds until arrival */
	UPROPERTY(BlueprintReadOnly, Category = "Travel")
	float SecondsLeft = 0;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatTripChanged, FName /*Person*/, EHoamatTravelState /*State*/);

/**
 * How persons get from one place to another. HoamatTraffic only knows ways and traffic; who goes where
 * and why is decided by the caller. Trips far from the player go on in the same way without a crowd around
 * them, so that a person is always where the time says. Get it with IHoamatTravel::Get, game thread only.
 */
class HOAMATTRAFFIC_API IHoamatTravel
{
public:
	virtual ~IHoamatTravel() = default;

	/** Null while there is no traffic in this world, for example in the editor or a menu map */
	static IHoamatTravel* Get(const UWorld* World);

	/** Starts a trip. False if there is no way; State NoWay is then reported as well. */
	virtual bool StartTrip(const FHoamatTrip& Trip) = 0;

	/** Stops a person where they are, for example to talk. ResumeTrip goes on, CancelTrip forgets the trip. */
	virtual void InterruptTrip(FName Person) = 0;
	virtual bool ResumeTrip(FName Person) = 0;
	virtual void CancelTrip(FName Person) = 0;

	virtual FHoamatTripStatus GetTrip(FName Person) const = 0;

	/** Seconds that a way will take, below 0 if there is none. For planning; costs a search, so not every frame. */
	virtual float EstimateTrip(const FHoamatTrip& Trip) const = 0;

	/**
	 * The way on foot that a trip takes, whatever its Mode: world points in cm from From to To in the order of walking.
	 * Persons walk a little beside this line. False if there is no way. Costs one search, so keep the points.
	 */
	virtual bool GetRoute(const FHoamatTrip& Trip, TArray<FVector>& Points) const = 0;

	/** Whether vehicles drive at this world point; bCrossing: and people may cross there */
	virtual bool IsOnRoad(const FVector& Point, bool& bCrossing) const = 0;

	/** Called when a state changes. Bind once, it is for all persons. */
	virtual FHoamatTripChanged& OnTripChanged() = 0;
};
