#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HoamatPeoplePoses.h"
#include "HoamatPeopleAnim.generated.h"

class UAnimSequence;

/** One clip of the mix */
struct FPeopleClip
{
	const UAnimSequence* Clip = nullptr;
	float Time = 0;
	float Weight = 0;
};

struct FPeopleBodyInput
{
	/** Standing, walking, running */
	FPeopleClip Clips[3];
	FPeopleStance Stance;
	float LookYaw = 0;
	float LookPitch = 0;
	/** 0 to 1: looks at a point, so the head does not follow the clip and the bent back */
	float LookOn = 0;
};

/** Pose of a stand-in without an animation blueprint: clips, then the stance, then the look of the head. For the engine's mannequin. */
UCLASS(Transient, NotBlueprintable)
class UHoamatPeopleAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	FPeopleBodyInput Input;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
