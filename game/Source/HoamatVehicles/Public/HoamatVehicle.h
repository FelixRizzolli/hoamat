#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HoamatVehicle.generated.h"

class UBoxComponent;
class UCameraComponent;
class UChaosWheeledVehicleMovementComponent;
class UHoamatVehicleData;
class USpringArmComponent;
class UStaticMeshComponent;

/**
 * A drivable four wheel vehicle. A box carries the physics, the meshes are only looks, and all
 * numbers come from a UHoamatVehicleData. Set Data between SpawnActorDeferred and FinishSpawning.
 */
UCLASS()
class HOAMATVEHICLES_API AHoamatVehicle : public APawn
{
	GENERATED_BODY()

public:
	AHoamatVehicle();

	virtual void PreInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	TObjectPtr<UHoamatVehicleData> Data;

	// Driving. Throttle and brake are 0..1, steering is -1 (left) to 1 (right).
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetThrottle(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetBrake(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetSteering(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetHandbrake(bool bOn);

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	bool GetHandbrake() const { return bHandbrake; }

	/** Puts the vehicle back on its wheels where it is */
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void ResetUpright();

	/** Moves the vehicle so that its wheels stand on this ground point, and stops it */
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void PlaceOnGround(FVector Ground, FRotator Facing);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void ToggleCamera();

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void TurnCamera(float Degrees);

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	float GetSpeedKmh() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	int32 GetGear() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	float GetRpm() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	int32 GetWheelsOnGround() const;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> Chassis;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Glass;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Interior;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Badges;

	/** Front left, front right, rear left, rear right */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> Movement;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> ChaseArm;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> DriverCamera;

	void SetUpMovement();
	FVector WheelPosition(int32 Index) const;
	void UpdateWheelMeshes();
	void PlaceWheelMesh(int32 Index, const FVector& Hub, const FQuat& Turn);

	float Throttle = 0;
	float Brake = 0;
	bool bHandbrake = false;
	float CameraTurn = 0;
	float FlippedTime = 0;
};
