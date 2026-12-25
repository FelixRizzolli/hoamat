#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HoamatCharacterData.h"
#include "HoamatCharacterAnim.generated.h"

/** Sum of the weighted slider offsets per bone of the mesh, empty for none */
struct FHoamatPose
{
	TArray<FVector3f> Moves;
	TArray<FVector3f> Turns;
};

/**
 * Pose of the body or the face, without any animation blueprint:
 *   body: rotations of an idle or walk sequence, matched by bone name
 *   face: bones shared with the body are copied from it
 * then RigLogic (facial expressions, joint correctives), then the joint offsets of the sliders.
 * The offsets come last because RigLogic writes absolute joint positions from the DNA.
 */
UCLASS(Transient, NotBlueprintable)
class HOAMATCHARACTER_API UHoamatCharacterAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Set for the face only */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Leader;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Sequence;

	/** Position in the sequence, in seconds */
	float Time = 0;

	FHoamatPose Offsets;

	/** Rig controls such as CTRL_expressions_jawOpen */
	TMap<FName, float> Controls;

	/** Laid over Controls, which win: blinking and looking around */
	TMap<FName, float> IdleControls;

	/** Small turns of bones in the space of the mesh, after everything else: breathing and head */
	TMap<FName, FQuat> IdleTurns;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
