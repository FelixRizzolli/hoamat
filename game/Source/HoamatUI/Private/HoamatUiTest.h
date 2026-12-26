#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "HoamatUiTest.generated.h"

class SHoamatUiRoot;
class SWidget;
class UHoamatSaveSubsystem;
class UHoamatSettingsSubsystem;
class UHoamatUiSubsystem;
class UHoamatVehicleCatalog;

/** Notes which job the notebook reports */
UCLASS()
class UHoamatUiTestListener : public UObject
{
	GENERATED_BODY()

public:
	FName Task;

	UFUNCTION()
	void OnTask(FName Picked) { Task = Picked; }
};

/**
 * Uses the interface like a player, with real keys, buttons, sticks and clicks, and quits. See tools\test-ui.ps1.
 *   -HoamatUiTest=<report>      checks
 *   -HoamatUiShots=<folder>     afterwards opens every screen and saves a picture of it
 *   -HoamatUiSet=<a;b;..>       the variants for the pictures, see Use
 *   -HoamatUiPlay               at last starts a new game in the real world, drives, saves and loads
 * It has its own folder for saves and settings; those of the player stay as they are.
 */
class FHoamatUiTest
{
public:
	static TSharedPtr<FHoamatUiTest> FromCommandLine(UHoamatUiSubsystem* Ui);
	void Tick(float Delta);

private:
	struct FStep
	{
		TFunction<void()> Do;
		int32 Wait = 4;
		/** Comes after the frames; no answer within the time is a failed check */
		TFunction<bool()> Until;
		FString What;
	};

	UHoamatUiSubsystem* Ui = nullptr;
	FString ReportFile;
	FString ShotFolder;
	FString Folder;
	FString Prefix;
	TArray<FString> Report;
	TArray<FStep> Steps;
	int32 Next = 0;
	int32 Frames = 0;
	double Since = 0;
	int32 Failed = 0;
	FVector2D Cursor = FVector2D(10, 10);
	TSet<FString> Overflowing;
	TStrongObjectPtr<UHoamatVehicleCatalog> Vehicles;
	TStrongObjectPtr<UHoamatUiTestListener> Listener;
	int32 Vehicle = 0;
	bool bDriving = true;
	FVector Place = FVector::ZeroVector;

	void Add(TFunction<void()> Do, int32 Wait = 4) { Steps.Add({ MoveTemp(Do), Wait }); }
	void WaitFor(const FString& What, TFunction<bool()> Until) { Steps.Add({ [] {}, 4, MoveTemp(Until), What }); }
	void Hold(const FKey& Key, bool bDown);
	void Check(bool bOk, const FString& What);
	void Shot(const FString& Name);
	void Finish();

	SHoamatUiRoot& Root() const;
	UHoamatSettingsSubsystem& Settings() const;
	UHoamatSaveSubsystem& Saves() const;

	void Press(const FKey& Key);
	void Analog(const FKey& Key, float Value);
	void MouseMove(const FVector2D& To);
	void MouseDown(const FVector2D& At);
	void MouseUp(const FVector2D& At);
	void Click(const FString& Id);
	FVector2D CentreOf(const FString& Id);

	void MakeVehicles();
	void MakeSaves();
	/** Notes texts that are cut off or overlap the edge of their widget */
	void LookForOverflow(const FString& Where);
	void Walk(const TSharedRef<SWidget>& Widget, const FSlateRect& Room, const FString& Where);

	/** Starts afresh with these settings: 'name=it,language=it,ui_scale=1.3,size=1280x720'. The name is the folder of the pictures. */
	void Use(const FString& Variant);
	void ToTitle();
	void ToGame();
	void BuildTest();
	void BuildShots();
	void BuildPlay();
	/** Moves every volume slider in the world that is open now and looks at the sound module */
	void CheckVolumes(const FString& Where);
	/** Every item can be reached with the arrow keys alone */
	void CheckReach(const FString& Where);
	void Reach(const FString& Where, TSharedRef<TSet<FString>> Seen, TSharedRef<TArray<FString>> Open);
};
