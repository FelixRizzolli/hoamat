#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HoamatSoundTypes.h"
#include "HoamatSoundTestDrive.generated.h"

/** A vehicle without a body that drives straight on, for tests of the sound without the vehicle module */
UCLASS(NotPlaceable, Transient)
class AHoamatSoundTestDrive : public APawn, public IHoamatVehicleSoundSource
{
	GENERATED_BODY()

public:
	AHoamatSoundTestDrive();

	virtual void Tick(float DeltaTime) override;
	virtual void GetVehicleSoundState(FHoamatVehicleSoundState& Out) const override { Out = State; }

	/** Its velocity moves it */
	FHoamatVehicleSoundState State;
	/** Presses the throttle until this engine speed, 0: as set */
	float RevUpTo = 0;
};
