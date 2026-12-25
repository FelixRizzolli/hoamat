#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HoamatPlayerController.generated.h"

class AHoamatVehicle;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/** Keyboard and gamepad controls for driving. */
UCLASS()
class HOAMAT_API AHoamatPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHoamatPlayerController();

	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

	/** Presses or releases a key as the player would, for automated tests */
	UFUNCTION(BlueprintCallable, Category = "Test")
	void SimulateKey(FName Key, float Value);

	/** Looks from a fixed point instead of the vehicle's camera, for screenshots */
	UFUNCTION(BlueprintCallable, Category = "Test")
	void ViewFrom(FVector Eye, FVector Target, float FieldOfView = 60);

	/** Goes back to the vehicle's camera */
	UFUNCTION(BlueprintCallable, Category = "Test")
	void ViewVehicle();

private:
	UPROPERTY()
	TObjectPtr<UInputMappingContext> Controls;

	UPROPERTY()
	TObjectPtr<class ACameraActor> FixedCamera;

	UPROPERTY()
	TObjectPtr<UInputAction> Throttle;
	UPROPERTY()
	TObjectPtr<UInputAction> Brake;
	UPROPERTY()
	TObjectPtr<UInputAction> Steer;
	UPROPERTY()
	TObjectPtr<UInputAction> Handbrake;
	UPROPERTY()
	TObjectPtr<UInputAction> Look;
	UPROPERTY()
	TObjectPtr<UInputAction> CameraSwitch;
	UPROPERTY()
	TObjectPtr<UInputAction> Reset;
	UPROPERTY()
	TObjectPtr<UInputAction> SwitchVehicle;
	UPROPERTY()
	TObjectPtr<UInputAction> QuickSave;
	UPROPERTY()
	TObjectPtr<UInputAction> QuickLoad;

	UPROPERTY()
	TObjectPtr<UInputAction> FourWheelDrive;

	void CreateControls();
	/** The walking controls come later than those for driving, and with every player */
	void JoinFootControls();
	TWeakObjectPtr<UInputMappingContext> JoinedFoot;
	UFUNCTION()
	void OnSettingChanged(FName Id);
	AHoamatVehicle* Vehicle() const;

	void OnThrottle(const FInputActionValue& Value);
	void OnBrake(const FInputActionValue& Value);
	void OnSteer(const FInputActionValue& Value);
	void OnHandbrake(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnCamera();
	void OnReset();
	void OnSwitchVehicle();
	void OnHandbrakePressed();
	bool HandbrakeToggles() const;
	void OnQuickSave();
	void OnQuickLoad();
	void OnFourWheelDrive();
};
