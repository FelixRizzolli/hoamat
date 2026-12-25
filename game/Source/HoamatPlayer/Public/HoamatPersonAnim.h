#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPersonAnim.generated.h"

class UAnimSequence;

/** One animation clip in the mix */
struct FHoamatClipSample
{
	const UAnimSequence* Clip = nullptr;
	float Time = 0;
	float Weight = 0;
};

/**
 * What the body shall look like in this frame. Directions and lengths as seen from the person:
 * X forward, Y right, Z up from the ground under the feet, in cm and degrees.
 */
struct HOAMATPLAYER_API FHoamatBodyInput
{
	TArray<FHoamatClipSample> Clips;

	/** Added to the animation; the feet stay where they are */
	FVector PelvisMove = FVector::ZeroVector;
	/** Leaning of the whole upper body from the hips: forward, right */
	float LeanForward = 0;
	float LeanRight = 0;
	/** Bending of the spine on top of that */
	float Spine = 0;

	/** Pose from targets, blended over the animation */
	FHoamatStance Stance;
	float StanceWeight = 0;

	/** A blow or gesture: the upper body always, the legs only while standing */
	const UAnimSequence* Action = nullptr;
	float ActionTime = 0;
	float ActionWeight = 0;

	/** Hands at given points, over everything else, for carrying */
	FVector HandTarget[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float HandWeight = 0;
	/** 0 stands, 1 walks */
	float Moving = 0;

	/** Ground under left and right foot compared with the ground under the person */
	float FootLift[2] = { 0, 0 };
	FVector FootNormal[2] = { FVector::UpVector, FVector::UpVector };

	float LookYaw = 0;
	float LookPitch = 0;

	/** Remembered local bone transforms by mesh bone, for getting up after a fall */
	TArray<FTransform> Held;
	float HeldWeight = 0;
};

/**
 * Pose of a person without an animation blueprint: clips, then the stance, then feet on the ground,
 * then the look of the head. Works on every mesh with the bone names of the engine's mannequin.
 */
UCLASS(Transient, NotBlueprintable)
class HOAMATPLAYER_API UHoamatPersonAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	FHoamatBodyInput Input;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
