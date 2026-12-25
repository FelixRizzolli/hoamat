#pragma once

#include "CoreMinimal.h"

/**
 * What the body of a stand-in shall do, for a person of 180 cm. Seen from the person: X forward, Y right,
 * Z up from the floor, in cm and degrees. Hands are measured from the hips, so they fit sitting and standing.
 */
struct FPeopleStance
{
	FVector Hips = FVector(0, 0, 94);
	/** Above zero leans back; 90 lies on the back */
	float HipsPitch = 0;
	/** Bending of the back and of the neck, forward */
	float Spine = 0;
	float Neck = 0;
	/** Left and right */
	FVector Hand[2] = { FVector(4, -26, -10), FVector(4, 26, -10) };
	FVector Foot[2] = { FVector(0, -11, 9), FVector(0, 11, 9) };
	float KneesOut = 0.15f;
	float ElbowsOut = 0.5f;
	/** 0 leaves hips and feet to walking and standing, 1 puts them where they are above */
	float Legs = 0;
	float Arm[2] = { 0, 0 };

	void MixTo(const FPeopleStance& Other, float Part);
};

enum class EPeopleProp : uint8 { None, Glass, Phone, Book, Broom, Hoe, Hammer, Box, Umbrella };

namespace PeoplePoses
{
	/** Time in seconds, with another start for every person. Size is the height of the person / 180 cm, Seat in cm or 0. */
	FPeopleStance Of(FName Gesture, FName SpotKind, float Time, float Size, float Seat, bool bMoving);
	EPeopleProp PropOf(FName Gesture, FName SpotKind);
	/** Middle joint of an arm or leg that reaches from Root to End and bends towards Pole. Moves End if it is too far. */
	FVector Joint(const FVector& Root, FVector& End, float Upper, float Lower, const FVector& Pole);
}
