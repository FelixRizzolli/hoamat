#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatCharacterData.h"
#include "HoamatCharacterTestMode.generated.h"

class AHoamatCharacter;
class ACameraActor;
class FJsonObject;

/**
 * Test level for the character: one character, a bare panel of sliders and a camera.
 * With -HoamatShots=<file.json> it takes the listed pictures, measures, and quits.
 */
UCLASS()
class HOAMATCHARACTER_API AHoamatCharacterTestMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatCharacterTestMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<AHoamatCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;

	TSharedPtr<class SWidget> Panel;
	TMap<FName, float> Face;
	bool bWalking = false;
	int32 View = 0;

	// picture script
	TSharedPtr<FJsonObject> Script;
	FString OutDir;
	int32 Shot = -1;
	int32 Frames = 0;
	int32 LoadingFrames = 0;
	float LongestLoadingFrame = 0;
	TArray<FString> Report;
	TArray<double> FrameTimes;
	TArray<double> GpuTimes;
	int32 Phase = 0;
	double MemoryBefore = 0;

	void ShowPanel();
	void ChangeLook(TFunctionRef<void(FHoamatLook&)> Change);
	void ViewFrom(const FVector& Eye, const FVector& Target, float FieldOfView);
	void NextView();
	void SetFace(FName Control, float Value);
	/** True once the pulling of the slider is over */
	bool Drag(const FJsonObject& Wanted);
	void ApplyShot(const FJsonObject& Shot);
	void Frame(const FJsonObject& Shot);
	void TickScript(float DeltaSeconds);
	void Measure();
	void FinishScript();
};
