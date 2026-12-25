#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HoamatUiGame.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UHoamatUiGame : public UInterface
{
	GENERATED_BODY()
};

/** The game mode implements this for what the screens want from the game */
class HOAMATUI_API IHoamatUiGame
{
	GENERATED_BODY()

public:
	/** The player picked a vehicle in the garage. Index in the vehicle catalog. */
	virtual void ChooseVehicle(int32 Index) = 0;
};
