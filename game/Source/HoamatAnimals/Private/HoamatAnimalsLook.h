#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatAnimalsLook.generated.h"

/** Takes pictures of real herds for a look: only with -HoamatAnimalsLook=<folder> on the command line */
UCLASS()
class UHoamatAnimalsLook : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatAnimalsLook, STATGROUP_Tickables); }

private:
	int32 Shot = -1;
	float Time = 0;
	bool bTaken = false;
	bool bPlaced = false;
	UPROPERTY(Transient)
	TObjectPtr<class ACameraActor> Camera;
	double Frames = 0, Think = 0, Draw = 0;
};
