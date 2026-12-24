#pragma once

#include "CoreMinimal.h"
#include "HoamatCharacterPart.h"
#include "HoamatCreatorIdle.generated.h"

class AHoamatCreatorStudio;

/**
 * Life of the person in the studio: breathing, blinking, small movements of eyes and head, and a look to the
 * camera while the face is turned to it. It is laid over what SetFaceControls sets, which always has priority.
 * Does nothing without a studio in the level.
 */
UCLASS()
class HOAMATCHARACTER_API UHoamatCreatorIdle : public UHoamatCharacterPart
{
	GENERATED_BODY()

public:
	/** A person who enters the studio stands square to the front. SetStill(false) brings the animation back. */
	virtual void Build(AHoamatCharacter& Character) override;

	virtual void Tick(AHoamatCharacter& Character, float DeltaSeconds) override;

private:
	TWeakObjectPtr<AHoamatCreatorStudio> Studio;
	bool bSearched = false;
	float Time = 0;
	float NextBlink = 1.5f;
	float BlinkTime = -1;
	float NextGlance = 1;
	/** Where the eyes wander to, away from their main direction, in degrees */
	FVector2D Glance = FVector2D::ZeroVector;
	FVector2D GlanceNow = FVector2D::ZeroVector;
	/** The part of the way to the camera that the head has made, in degrees */
	FVector2D Head = FVector2D::ZeroVector;
};
