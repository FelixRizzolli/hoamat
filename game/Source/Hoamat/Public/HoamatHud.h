#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HoamatHud.generated.h"

/** Vehicle name, speed, gear and the controls. */
UCLASS()
class HOAMAT_API AHoamatHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
