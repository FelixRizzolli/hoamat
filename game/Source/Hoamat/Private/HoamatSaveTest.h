#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatSaveTest.generated.h"

class AHoamatPlayerController;
class AHoamatVehicle;
class UHoamatSaveSubsystem;

/** Data of an invented system, to test adding blocks */
USTRUCT()
struct FHoamatTestMoney
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Cents = 0;

	UPROPERTY()
	TMap<FName, FVector> Purses;
};

/**
 * With -HoamatSaveTest=<report> it works through saving, loading and the settings in the running game and quits.
 * It uses its own folder; the saves and settings of the player stay as they are. See tools\test-save.ps1.
 */
UCLASS()
class UHoamatSaveTest : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Steps.Num() > 0; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

private:
	struct FStep
	{
		FString Name;
		/** Repeated every frame until it returns true */
		TFunction<bool()> Do;
		float Timeout = 0;
	};

	FString ReportFile;
	FString Folder;
	TArray<FString> Report;
	TArray<FStep> Steps;
	int32 Next = 0;
	int32 Failed = 0;
	float StepTime = 0;
	double StepStart = 0;

	// what the events brought
	int32 Saves = 0;
	int32 AutoSaves = 0;
	EHoamatSaveResult LastSave = EHoamatSaveResult::Ok;
	bool bLoaded = false;
	EHoamatSaveResult LastLoad = EHoamatSaveResult::Ok;
	TArray<EHoamatLoadPhase> Phases;

	FHoamatWorldState Remembered;
	FHoamatTestMoney Money;
	double Number = 0;
	double LongestFrame = 0;
	double LastTick = 0;
	double Odometer = 0;
	FDelegateHandle FloorHandle;

	UFUNCTION()
	void OnSaved(const FString& Slot, EHoamatSlotKind Kind, EHoamatSaveResult Result);
	UFUNCTION()
	void OnLoaded(const FString& Slot, EHoamatSaveResult Result);
	UFUNCTION()
	void OnPhase(EHoamatLoadPhase Phase);

	void Check(bool bOk, const FString& What);
	void Do(TFunction<void()> Work);
	void Wait(float Seconds);
	void Until(const FString& Name, float Timeout, TFunction<bool()> Condition);
	void SaveAnd(TFunction<void(UHoamatSaveSubsystem&)> Call, EHoamatSaveResult Expected, const FString& What);
	void LoadAnd(TFunction<void(UHoamatSaveSubsystem&)> Call, EHoamatSaveResult Expected, const FString& What);

	UHoamatSaveSubsystem& Save() const;
	AHoamatPlayerController* Player() const;
	AHoamatVehicle* Car() const;
	void Key(const TCHAR* Name, float Value);
	void RegisterMoney();
	void Harm(const FString& File, bool bCut);
	bool ReadWorld(const FString& Slot, FHoamatWorldState& Out, TArray<uint8>* Picture = nullptr) const;
	void AddFloor(const FActorsInitializedParams& Params);

	void TestFormat();
	void TestDamageList();
	void BuildDrive();
	void BuildSafety();
	void BuildFiles();
	void BuildVersions();
	void BuildTravel();
	void BuildSettings();
	void Finish();
};
