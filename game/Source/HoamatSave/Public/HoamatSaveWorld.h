#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"
#include "UObject/Interface.h"
#include "HoamatSaveWorld.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UHoamatSaveWorld : public UInterface
{
	GENERATED_BODY()
};

/**
 * The game mode implements this to be saved. A game mode without it, such as the one of the main menu,
 * has nothing to save.
 */
class HOAMATSAVE_API IHoamatSaveWorld
{
	GENERATED_BODY()

public:
	/** Fills in the vehicles, the player, the time and the weather. False when there is no player yet. */
	virtual bool CaptureWorld(FHoamatWorldState& Out) const = 0;

	/** Puts everything back. The surroundings of the place are loaded already. False when it is not possible. */
	virtual bool RestoreWorld(const FHoamatWorldState& State) = 0;

	/**
	 * For a new game with a choice: puts the player into this vehicle (None: the usual one) at this place (null: the
	 * usual start). The surroundings are loaded already. False when it is not possible; the player stays at the start.
	 */
	virtual bool StartAt(FName Vehicle, const FVector2D* Place) = 0;

	/** On the wheels (or feet) and the right way up. Crashes are noticed by the save system itself. */
	virtual bool IsOnGround() const = 0;
};
