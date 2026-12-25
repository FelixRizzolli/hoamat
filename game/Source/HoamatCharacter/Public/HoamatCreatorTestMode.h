#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatCreatorTestMode.generated.h"

class AHoamatCharacter;
class AHoamatCreatorCamera;
class AHoamatCreatorStudio;
class FJsonObject;

/**
 * Game mode of L_CharacterCreator until the interface brings its own: one person, the camera, and keys to try
 * the studio. With -HoamatStudioShots=<file.json> it takes the listed pictures, measures, and quits.
 */
UCLASS()
class HOAMATCHARACTER_API AHoamatCreatorTestMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatCreatorTestMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<AHoamatCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatCreatorCamera> Camera;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatCreatorStudio> Studio;

	TSharedPtr<FJsonObject> Script;
	FString OutDir;
	int32 Shot = -1;
	int32 Frames = 0;
	int32 Picture = 0;
	float Waited = 0;
	TArray<double> GpuTimes;
	TArray<FString> Report;
	int32 ViewIndex = 0;
	int32 LightIndex = 0;

	void Apply(const FJsonObject& Wanted);
	void TickScript(float DeltaSeconds);
	void TickKeys();
};
