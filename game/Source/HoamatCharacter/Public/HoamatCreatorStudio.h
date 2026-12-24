#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatCreatorStudio.generated.h"

class FJsonObject;
class UHoamatCharacterData;
class UMaterialInstanceDynamic;
class UTexture;

/**
 * The room of the character creator: light presets and what surrounds the person.
 * The values are in Content/Hoamat/Characters/Studio/studio.json, the level is made by make_character_studio.py.
 */
UCLASS()
class HOAMATCHARACTER_API AHoamatCreatorStudio : public AActor
{
	GENERATED_BODY()

public:
	AHoamatCreatorStudio();

	/** The base bodies, so that they are cooked with the level */
	UPROPERTY(EditAnywhere, Category = "Studio")
	TArray<TObjectPtr<UHoamatCharacterData>> People;

	UPROPERTY(EditAnywhere, Category = "Studio")
	TObjectPtr<UTexture> Day;

	UPROPERTY(EditAnywhere, Category = "Studio")
	TObjectPtr<UTexture> Night;

	/** Whether characters breathe, blink and look around here */
	bool bIdleLife = true;

	/** soft, day, evening or neutral */
	void SetLight(FName Name);

	FName GetLight() const { return Light; }
	TArray<FName> GetLights() const;

	/** Exposure in EV100 and white point of the present preset */
	float GetExposure() const { return Exposure; }
	float GetWhite() const { return White; }

	/** Strength of the small light at the camera, which is seen as a point of light in the eyes */
	float GetEyeLight() const { return EyeLight; }

	/** The settings file, read once */
	static const FJsonObject& Settings();

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<class ULightComponent>> Lights;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Views;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Glows;

	FName Light;
	float Exposure = 2.4f;
	float White = 6500;
	float EyeLight = 0;
};
