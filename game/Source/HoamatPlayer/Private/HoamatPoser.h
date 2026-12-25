#pragma once

#include "CoreMinimal.h"
#include "HoamatPersonAnim.h"

class AHoamatPerson;
class UAnimSequence;

/** A walking clip, measured when it is loaded */
struct FHoamatStride
{
	const UAnimSequence* Clip = nullptr;
	float Length = 1;	// seconds
	float Speed = 0;	// cm/s
	float Phase = 0;	// part of the clip at which the left foot is furthest in front
};

/** Decides from the movement of a person what its body does: steps, lean, landing, feet, look */
struct FHoamatPoser
{
	void Load(TArray<TObjectPtr<UObject>>& Keep);
	void Update(AHoamatPerson& Person, float DeltaSeconds, FHoamatBodyInput& Out);

	/** Bends the knees after a landing with this speed */
	void Land(float Speed);

	/** Vertical offset of the mesh that hides steps of the capsule */
	float StepOffset = 0;

	/** 0 to 1 over one pair of steps, for footstep sounds: left foot down near 0.05, right near 0.55 */
	float Phase = 0;

	/** Set to forget everything that is smoothed, after a jump to another place */
	bool bCut = true;

	/** Turn of the head: to the right, up */
	FVector2D GetLook() const { return FVector2D(LookYaw, LookPitch); }

private:
	FHoamatStride Walks[8];
	FHoamatStride Jogs[8];
	const UAnimSequence* Idle = nullptr;
	const UAnimSequence* JumpUp = nullptr;
	const UAnimSequence* Fall = nullptr;

	double Time = 0;
	float Moving = 0;
	float Air = 0;
	float AirTime = 0;
	float Dip = 0;
	float DipSpeed = 0;
	float Crouch = 0;
	float Stance = 0;
	float Slide = 0;
	float Drop = 0;
	float Lift[2] = { 0, 0 };
	FVector Normal[2] = { FVector::UpVector, FVector::UpVector };
	float LookYaw = 0;
	float LookPitch = 0;
	float LeanForward = 0;
	float LeanRight = 0;
	float LastYaw = 0;
	float LastSpeed = 0;
	float LastZ = 0;

	static FHoamatStride Measure(const UAnimSequence* Clip);
	void PlaceFeet(const AHoamatPerson& Person, float DeltaSeconds, bool bGrounded);
	FHoamatStance ClimbStance(const AHoamatPerson& Person) const;
};
