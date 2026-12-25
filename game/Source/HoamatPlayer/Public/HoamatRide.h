#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatRide.generated.h"

class AHoamatPerson;

/**
 * One place in or on a vehicle. All points in cm seen from the ground under the middle of the vehicle:
 * X forward, Y right, Z up.
 */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatRideSeat
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() bool bDrives = false;
	/** Middle of the hips of a sitting person */
	UPROPERTY() FVector Hip = FVector::ZeroVector;
	/** Where the feet stand on the ground before getting in */
	UPROPERTY() FVector Door = FVector::ZeroVector;
	/** What the hand takes hold of when getting in */
	UPROPERTY() FVector Handle = FVector::ZeroVector;
	/** Way of getting in, from the mounts of rides.json */
	UPROPERTY() FName Mount = TEXT("door");
	/** Pose from the stances of player.json */
	UPROPERTY() FName Stance = TEXT("sitCar");
};

/** One moment of getting in, linearly mixed with the next one */
USTRUCT()
struct HOAMATPLAYER_API FHoamatMountKey
{
	GENERATED_BODY()

	/** Part of the whole time */
	UPROPERTY() float At = 0;
	/** 0 at the door, 1 on the seat */
	UPROPERTY() float Along = 0;
	/** Added height in cm */
	UPROPERTY() float Up = 0;
	/** 0 standing, 1 sitting */
	UPROPERTY() float Sit = 0;
	/** Hand on the handle */
	UPROPERTY() float Hold = 0;
	/** Raises the foot on the far side, for the leg over a saddle */
	UPROPERTY() float LegOver = 0;
	/** Position of the door, 1 is open */
	UPROPERTY() float Door = 0;
};

/** A way of getting in or on. Getting out runs backwards. */
USTRUCT()
struct HOAMATPLAYER_API FHoamatMount
{
	GENERATED_BODY()

	UPROPERTY() float InSeconds = 1.6f;
	UPROPERTY() float OutSeconds = 1.3f;
	/** Faces the vehicle at the door, otherwise its front */
	UPROPERTY() bool bFacing = false;
	UPROPERTY() TArray<FHoamatMountKey> Keys;

	FHoamatMountKey Sample(float At) const;
};

/** Seats and controls of one vehicle, from Content/Hoamat/Player/rides.json */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatRideData
{
	GENERATED_BODY()

	/** Outer size without mirrors */
	UPROPERTY() FVector Min = FVector(-190, -80, 0);
	UPROPERTY() FVector Max = FVector(190, 80, 140);
	UPROPERTY() TArray<FHoamatRideSeat> Seats;
	/** Middle of the steering wheel or handlebar */
	UPROPERTY() FVector Wheel = FVector(35, -35, 85);
	/** Radius of the wheel, or half the width of the handlebar */
	UPROPERTY() float WheelRadius = 18;
	/** Leaning in degrees. Wheel: 0 stands upright, 90 lies flat. Handlebar: how far the steering axis leans back. */
	UPROPERTY() float WheelTilt = 25;
	UPROPERTY() bool bHandlebar = false;
	/** Turn of wheel or handlebar at full steering, in degrees, as far as the hands go along */
	UPROPERTY() float WheelTurn = 75;
};

/** Everything of rides.json */
USTRUCT()
struct HOAMATPLAYER_API FHoamatRideBook
{
	GENERATED_BODY()

	UPROPERTY() TMap<FName, FHoamatMount> Mounts;
	UPROPERTY() TMap<FName, FHoamatRideData> Rides;

	static const FHoamatRideBook& Get();
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatDoorMoved, class UHoamatRide& /*Ride*/, FName /*Seat*/, float /*Open, 0 to 1*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatRideTaken, class UHoamatRide& /*Ride*/, AHoamatPerson& /*From*/, AHoamatPerson& /*By*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatSeatChanged, class UHoamatRide& /*Ride*/, FName /*Seat*/, AHoamatPerson* /*Now in it, or null*/);

/**
 * Makes an actor something a person can get into. The base class works from rides.json and the size of
 * the actor; a vehicle module derives from it to give speed and steering and to hear about the driver.
 */
UCLASS(ClassGroup = Hoamat, meta = (BlueprintSpawnableComponent))
class HOAMATPLAYER_API UHoamatRide : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Key in rides.json. Without an entry there the seats are guessed from the size of the actor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ride")
	FName Id;

	/** Set by others, for example while the vehicle is locked or belongs to a cutscene */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ride")
	bool bLocked = false;

	const FHoamatRideData& GetData() const;

	/** The ground under the middle of the vehicle, with its turn */
	virtual FTransform GetBase() const;
	virtual FText GetDisplayName() const;
	/** -1 left to 1 right */
	virtual float GetSteering() const { return 0; }
	virtual FVector GetSpeed() const;
	/** Called when somebody takes or leaves the driver's seat. Leaving has to stop the vehicle softly. */
	virtual void DriverChanged(AHoamatPerson* Driver) {}

	/**
	 * A driver who is not a person on a seat yet, as in simple traffic: returns true if there is one, and
	 * puts a real person on the seat (UHoamatRider::SitIn) when bMake is set.
	 */
	virtual bool HasSimpleDriver(bool bMake) { return false; }

	/** For vehicle doors, sounds and lights */
	FHoamatDoorMoved OnDoorMoved;
	FHoamatSeatChanged OnSeatChanged;
	/** Somebody was pulled out of the driver's seat, for people and police */
	FHoamatRideTaken OnTaken;

	const FHoamatRideSeat* FindSeat(FName Seat) const;
	const FHoamatRideSeat* GetDriverSeat() const;
	AHoamatPerson* GetOccupant(FName Seat) const;
	AHoamatPerson* GetDriver() const;
	void SetOccupant(FName Seat, AHoamatPerson* Person);

	static UHoamatRide* Of(const AActor* Actor);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	TMap<FName, TWeakObjectPtr<AHoamatPerson>> People;
	mutable TOptional<FHoamatRideData> Guessed;
};
