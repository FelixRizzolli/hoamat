#pragma once

#include "CoreMinimal.h"
#include "ChaosVehicleWheel.h"
#include "HoamatWheels.generated.h"

/** Base of the front wheels: steered. Each vehicle has a Blueprint child with its sizes. */
UCLASS(Blueprintable)
class HOAMATVEHICLES_API UHoamatFrontWheel : public UChaosVehicleWheel
{
	GENERATED_BODY()

public:
	UHoamatFrontWheel();
};

/** Base of the rear wheels: held by the handbrake. */
UCLASS(Blueprintable)
class HOAMATVEHICLES_API UHoamatRearWheel : public UChaosVehicleWheel
{
	GENERATED_BODY()

public:
	UHoamatRearWheel();
};
