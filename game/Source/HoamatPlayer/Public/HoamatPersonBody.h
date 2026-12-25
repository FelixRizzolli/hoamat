#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HoamatPerson.h"
#include "HoamatRider.h"
#include "HoamatPersonBody.generated.h"

/** What a person does in this frame, for a body that plays its own animations */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatPersonMotion
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Motion") EHoamatPersonState State = EHoamatPersonState::OnFoot;
	/** Over the ground, in cm/s; 0 while something else moves the person */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float Speed = 0;
	/** Way compared with the front of the body in degrees: 0 forward, 90 right, 180 back */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float Direction = 0;
	/** 0 to 1 over two steps, left foot down near 0.05, right near 0.55 */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float StepPhase = 0;
	/** Upwards, in cm/s: above zero in the first half of a jump */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float RiseSpeed = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bCrouched = false;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bInAir = false;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bSliding = false;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bClimbing = false;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float ClimbProgress = 0;
	/** Pose of the seat from player.json, for example sitBench, sitCar, straddle; none without a seat */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") FName Sits;
	/** Way into a vehicle or out of it. Progress is 0 at the door and 1 on the seat, also when getting out. */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") EHoamatRiding Riding = EHoamatRiding::None;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float RideProgress = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bDrives = false;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") bool bCarries = false;
	/** Turn of the head compared with the body, in degrees */
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float LookYaw = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Motion") float LookPitch = 0;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UHoamatPersonBody : public UInterface
{
	GENERATED_BODY()
};

/**
 * A visible body for a person, given to AHoamatPerson::SetBody. The actor or one of its components may
 * have this interface; it is not needed for a body that only copies the pose.
 *
 * Two ways, also mixed:
 *  - copy the finished pose of Person.GetMesh() by bone name: local rotations, and the move of the pelvis
 *    scaled by the length of the legs. Then climbing, sitting, getting in and falling work at once.
 *  - play own animations from Motion.
 */
class HOAMATPLAYER_API IHoamatPersonBody
{
	GENERATED_BODY()

public:
	/** Every frame before the bones of the person are computed. What copies them has to tick after GetMesh(). */
	virtual void ShowPerson(const AHoamatPerson& Person, const FHoamatPersonMotion& Motion) = 0;
};
