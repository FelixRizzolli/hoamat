#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "HoamatCreatorCamera.generated.h"

class AHoamatCharacter;
class AHoamatCreatorStudio;
class URectLightComponent;

/** A camera with a lens that can be shifted sideways: the person moves aside without being seen from the side */
UCLASS()
class HOAMATCHARACTER_API UHoamatCreatorLens : public UCameraComponent
{
	GENERATED_BODY()

public:
	/** In half screen widths, positive moves the picture to the left */
	float Shift = 0;
	/** In half screen heights, positive moves the picture up */
	float Rise = 0;

	virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;
};

/**
 * The camera of the character creator. It stays in front of the person and frames what the interface asks for,
 * following height and sliders. Orbit turns the person like on a turntable, so that the light and the room
 * behind stay good from every side. Views and their limits are in studio.json.
 */
UCLASS()
class HOAMATCHARACTER_API AHoamatCreatorCamera : public ACameraActor
{
	GENERATED_BODY()

public:
	AHoamatCreatorCamera(const FObjectInitializer& ObjectInitializer);

	/** full, torso, face, eyes, mouth, hair, side, back, hands, feet, as in the catalog. The same view again does nothing. */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetView(FName View);

	/** Degrees to add. Positive yaw turns the front of the person to the left of the screen, positive pitch looks from higher up. */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void Orbit(float Yaw, float Pitch);

	/** Steps to add, one mouse wheel click is 1. Positive comes closer. */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void Zoom(float Steps);

	/** Share of the screen height that a toolbar covers at the bottom */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetToolOffset(float Share);

	/** Share of the screen width that an interface panel covers: positive on the right, negative on the left */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetPanelOffset(float Share);

	/** soft, day, evening or neutral */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetLight(FName Light);

	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetIdleLife(bool bOn);

	/** Undoes orbit and zoom of the present view */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void ResetView();

	/** Without this the first character of the level is taken */
	UFUNCTION(BlueprintCallable, Category = "Creator")
	void SetCharacter(AHoamatCharacter* NewCharacter);

	UFUNCTION(BlueprintPure, Category = "Creator")
	FName GetView() const { return View; }

	UFUNCTION(BlueprintPure, Category = "Creator")
	FName GetLight() const;

	/** Goes to the wanted framing at once instead of moving there */
	void Snap() { bSnap = true; }

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Creator")
	TObjectPtr<URectLightComponent> EyeLight;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatCreatorStudio> Studio;

	FName View = TEXT("full");
	float Yaw = 0;
	float Pitch = 0;
	float Steps = 0;
	float Panel = 0;
	float Tools = 0;
	bool bSnap = true;
	float BaseYaw = 0;

	// where the camera is now, on its way to the wanted values
	FVector Target = FVector::ZeroVector;
	FVector Anchor = FVector::ZeroVector;
	float Height = 200;
	float Width = 0;
	float NowYaw = 0;
	float NowPitch = 0;
	float NowFov = 28;
	float NowPanel = 0;
	float NowTools = 0;
	float NowStop = 4;

	const class FJsonObject* ViewSettings(FName Name) const;
	void Find();
};
