#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatFadeTest.generated.h"

/**
 * With -HoamatFadeTest=<report> the running game is made black for a jump in time and place and for a loaded game, and it is
 * looked whether the player sees, does and suffers nothing meanwhile. See tools\test-fade.ps1.
 */
UCLASS()
class UHoamatFadeTest : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Steps.IsValidIndex(Next); }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

private:
	struct FStep
	{
		FString Name;
		TFunction<bool()> Do;
		float Timeout = 0;
	};

	FString ReportFile;
	TArray<FString> Report;
	TArray<FStep> Steps;
	int32 Next = 0;
	int32 Failed = 0;
	double Since = 0;

	/** Centimetres */
	FVector From = FVector::ZeroVector;
	FVector2D To = FVector2D::ZeroVector;
	FDateTime Before;
	float Health = 0;
	bool bJumped = false;
	bool bWasBlack = false;
	FString Slot;

	void Check(bool bOk, const FString& What);
	void Do(TFunction<void()> Work);
	void Until(const FString& Name, float Timeout, TFunction<bool()> Condition);
	void Wait(float Seconds);
	void Finish();
	void Key(FName Name, bool bDown) const;
	void Shoot(const FString& Name) const;
	APawn* Pawn() const;
	void CheckStands(const FString& Where, const FVector2D& Place);
};
