#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatPlayerSettings.h"
#include "HoamatRide.h"
#include "HoamatRider.generated.h"

class AHoamatPerson;
class APlayerController;

UENUM(BlueprintType)
enum class EHoamatRiding : uint8
{
	None,
	/** Walks around the vehicle to the door */
	Coming,
	/** Pulls the driver out */
	Taking,
	GettingIn,
	Riding,
	GettingOut,
};

DECLARE_MULTICAST_DELEGATE_OneParam(FHoamatRefused, const FText& /*Why*/);

/** Gets a person into vehicles and out again, and passes the player's control on */
UCLASS()
class HOAMATPLAYER_API UHoamatRider : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Walks to the best door and gets in. Says no if that is not possible. */
	UFUNCTION(BlueprintCallable, Category = "Rider")
	bool Enter(UHoamatRide* NewRide);

	/** Gets out on a free side. From a fast vehicle the person jumps and rolls. */
	UFUNCTION(BlueprintCallable, Category = "Rider")
	bool Leave();

	/** Sits in the vehicle at once, for the start of the game and for loading */
	bool SitIn(UHoamatRide* NewRide, FName Seat = NAME_None);

	/** Stops everything and frees the seat; the person stays where it is */
	void LetGo();

	UFUNCTION(BlueprintPure, Category = "Rider")
	EHoamatRiding GetRiding() const { return Riding; }
	UHoamatRide* GetRide() const { return Ride.Get(); }
	AActor* GetVehicle() const;
	FName GetSeat() const { return Seat; }
	/** 0 at the door, 1 on the seat */
	float GetProgress() const { return Alpha; }

	/** Nearest vehicle the person could get into from here */
	UHoamatRide* FindRide() const;

	/** Is thrown out of the seat to the side and lands on the ground */
	void PulledOut(const FVector& Feet, const FVector& Velocity, AActor* By);

	/** Not possible, with a reason for the player */
	FHoamatRefused OnRefused;

	void Update(float DeltaSeconds);

private:
	TWeakObjectPtr<UHoamatRide> Ride;
	/** The player who drives with this person, while the vehicle is the pawn */
	TWeakObjectPtr<APlayerController> Player;
	EHoamatRiding Riding = EHoamatRiding::None;
	FName Seat;
	/** Seat whose door is used; from the other side the person slides across */
	FName DoorSeat;
	/** The driver who is pulled out first */
	TWeakObjectPtr<AHoamatPerson> Victim;
	float PullTime = 0;

	TArray<FVector> Path;	// seen from the vehicle
	float Seconds = 0;
	/** Time without coming nearer to the next point, and the least distance to it so far */
	float StuckSeconds = 0;
	float Nearest = UE_BIG_NUMBER;
	/** Ends of the way in Path: Start, a corner of the vehicle, or a door from FirstDoor on */
	TArray<int32> Stops;
	/** Parts of the way on which the person got stuck, as pairs of stops */
	TSet<FIntPoint> Failed;
	float Alpha = 0;
	float Steering = 0;
	/** Feet at the door, seen from the vehicle */
	FTransform Outside;

	AHoamatPerson* Person() const;
	bool Refuse(const TCHAR* Why);
	/** Where to stand at a point beside the vehicle. False if there is no room. */
	bool FindRoom(const UHoamatRide& Of, const FVector& Beside, FVector& Feet, bool bFromInside) const;
	/** Can the person walk straight from one point to the other? Both seen from the vehicle. */
	bool IsWayFree(const FVector& From, const FVector& To) const;
	/** Chooses the door and the way to it, without the parts that failed. False if there is none. */
	bool PlanWay();
	FTransform SeatPlace(const FHoamatRideSeat& Of) const;
	FHoamatStance SeatStance(const FHoamatRideSeat& Of) const;
	void Attach(const FTransform& FeetInRide);
	void Pose(float At);
	void Detach(const FVector& Feet, float Yaw);
	void StartGettingIn();
	void GiveControl(APawn* To);
	void Come(float DeltaSeconds);
	void Take(float DeltaSeconds);
};
