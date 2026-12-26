#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatMainTest.generated.h"

/**
 * With -HoamatMainTest=<report> the game starts as for a player: title, new game, the real map, nothing passed by hand.
 * Then it looks whether every module is alive, saves, and quits. The gate after every merge, see tools\test-main.ps1.
 * With -HoamatProfile it measures instead: 15 s standing and 15 s driving at the church square of Montan, each a region of
 * the trace, see tools\profile-main.ps1.
 */
UCLASS()
class UHoamatMainTest : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Phase != EPhase::Over; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

private:
	enum class EPhase : uint8 { Title, Loading, Settling, GettingOut, Looking, Saving, Arriving, Standing, Driving, Over };

	FString ReportFile;
	TArray<FString> Report;
	EPhase Phase = EPhase::Title;
	double Since = 0;
	int32 Failed = 0;
	bool bSaved = false;
	bool bProfile = false;
	/** Milliseconds: the whole frame, and the game thread without waiting */
	TArray<float> Frames, Game;
	FVector From = FVector::ZeroVector;

	void Go(EPhase To);
	void Check(bool bOk, const FString& What);
	void Finish();
	void Key(FName Name, bool bDown) const;
	/** What has to be there while the player still sits in the vehicle, and what on foot */
	void LookInVehicle();
	void LookOnFoot();
	void LookAtWays();
	void NoteTimes(const TCHAR* Where);
};
