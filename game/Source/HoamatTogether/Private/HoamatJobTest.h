#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatJobTest.generated.h"

class AHoamatVehicle;
class UHoamatTasksSubsystem;
struct FHoamatTaskView;

/**
 * With -HoamatJobTest=<report> the job "apple_run" is done from start to end in the running game, with the real person,
 * the real keys and the real tractor, and quits. Only the ways between the places are left out: there the test moves the
 * player. See tools\test-jobs.ps1. With -HoamatShort only a part of it, then saving and loading, see tools\test-short.ps1.
 */
UCLASS()
class UHoamatJobTest : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Steps.Num() > 0; }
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
	float StepTime = 0;
	double StepStart = 0;

	int32 Loads = 0;
	int32 Before = 0;
	int64 Money = 0;
	/** Centimetres */
	FVector2D Goal = FVector2D::ZeroVector;
	bool bPlaced = false;
	/** Where the player was sent last */
	FVector2D Sent = FVector2D::ZeroVector;
	float NextAnswer = 0;
	int32 Tries = 0;
	bool bKey = false;

	void Check(bool bOk, const FString& What);
	void Note(const FString& What);
	void Do(TFunction<void()> Work);
	void Wait(float Seconds);
	/** Fails and ends the test after so many seconds */
	void Until(const FString& Name, float Timeout, TFunction<bool()> Condition);
	void Shoot(const FString& Name) const;
	void Picture(const FString& Name);
	void Finish();

	void Key(FName Name, bool bDown) const;
	void Tap(FName Name);
	/** With the arrow keys and Enter in the window of the talk */
	void PickAnswer(int32 Index) const;
	APawn* Pawn() const;
	AHoamatVehicle* Car() const;
	UHoamatTasksSubsystem* Tasks() const;
	bool FindJob(FHoamatTaskView& Out) const;
	AHoamatVehicle* Tractor() const;
	/** Moves the player beside a place and holds him until the ground is there */
	bool Put(const FVector2D& Centimetres, float Beside);
	void Look(const FVector& At) const;

	void Talk();
	void Load();
	void LoadAll();
	void Steer(float Seconds, float Metres);
	void EndShort();
	void Alive(const TCHAR* When);
	/** With -HoamatLending instead of the job: looks for a place for the vehicle of every job beside its giver, without driving */
	bool LendNext();
	int32 Lending = 0;
	double PlacedAt = 0;
	TWeakObjectPtr<AActor> Wall;
	/** Where the lent tractor stood a moment before */
	FTransform Stood;
	/** With -HoamatShort: lend, get in, drive, get out, save, break a lamp, load */
	bool bShort = false;
	/** Where the drive began, then where the player saved */
	FVector Origin = FVector::ZeroVector;
	FString Slot;
	int64 LampId = 0;
	/** Where it stood when the job began */
	FTransform Lent;
};
