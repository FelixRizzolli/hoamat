#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HoamatCharacterPart.generated.h"

class AHoamatCharacter;
struct FHoamatLook;

/**
 * One topic of the character, such as skin or clothes. The character makes one object of every class derived
 * from this, so a topic is added with its own files alone. Components a part needs are created in Build.
 */
UCLASS(Abstract)
class HOAMATCHARACTER_API UHoamatCharacterPart : public UObject
{
	GENERATED_BODY()

public:
	/** Parts with a lower number come first. The skin has to be there before make-up. */
	virtual int32 GetOrder() const { return 0; }

	/** The base body has changed: all its meshes and materials are new */
	virtual void Build(AHoamatCharacter& Character) {}

	/** The look has changed. Called after Build too. Only do what differs from the last call, sliders call this every frame. */
	virtual void Apply(AHoamatCharacter& Character, const FHoamatLook& Look) {}

	virtual void Tick(AHoamatCharacter& Character, float DeltaSeconds) {}
};
