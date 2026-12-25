#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatTitleMode.generated.h"

/** Game mode of the title screen: no player in the world, the interface does everything */
UCLASS()
class HOAMATUI_API AHoamatTitleMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatTitleMode() { DefaultPawnClass = nullptr; }
};
