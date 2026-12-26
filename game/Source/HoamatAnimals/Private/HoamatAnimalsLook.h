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
	/** Frame time and time of the graphics card with the models, with stand-ins and without animals */
	double Cost[3][3] = {};
	UPROPERTY(Transient)
	TObjectPtr<class ACharacter> Walker;
	FVector From = FVector::ZeroVector;
	float Inside = 0, Longest = 0, InsideNow = 0, Nearest = 1000, HeldUp = 0, HeldUpNow = 0;
	void Compare(class UHoamatAnimalsSubsystem& Animals, float DeltaTime);
	UPROPERTY(Transient)
	TObjectPtr<class APawn> Vehicle;
	int32 Target = 0;
	bool bFlat = false;
	float Fastest = 0, AtImpact = 0, Slowest = 1000, Highest = 0, Tilt = 0, Closest = 1000;
	int32 Bumped = 0;
	/** 0: the person stands beside the Golf, 1: gets in, 2: drives, 3: all is told */
	int32 Phase = 0;
	float InPhase = 0, Contact = -1, LastSpeed = 0, CowHigh = 0;
	FVector2D CowFrom = FVector2D::ZeroVector;
	FString Before;
	UFUNCTION()
	void OnAnimal(const struct FHoamatAnimalEvent& Event);
	void DriveInto(class UHoamatAnimalsSubsystem& Animals, const struct FAnimalHerd& Herd, float DeltaTime, const TCHAR* Name, float Kmh, float Start);
	void WalkThrough(class UHoamatAnimalsSubsystem& Animals, const struct FAnimalHerd& Herd, float DeltaTime, bool bSprint);
};
