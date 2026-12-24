#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "HoamatVehicleData.generated.h"

class UChaosVehicleWheel;
class UStaticMesh;

/**
 * Everything that makes one vehicle different from another. The assets are generated from
 * Content/Python/vehicles.json. Lengths are in cm, seen from the ground under the middle of the
 * vehicle: X forward, Y right, Z up.
 */
UCLASS(BlueprintType)
class HOAMATVEHICLES_API UHoamatVehicleData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Name")
	FText DisplayName;

	// Looks. Swap these meshes to use a better model; the physics does not depend on them.
	// Body, glass, interior and badges have their origin on the ground at the centre. Every wheel turns
	// around the centre of its mesh bounds, so it may sit anywhere in its own file.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> BodyMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> GlassMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> InteriorMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> BadgesMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> WheelFrontLeftMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> WheelFrontRightMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> WheelRearLeftMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> WheelRearRightMesh;

	// Chassis: the collision box and the mass properties.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector BoxSize = FVector(400, 170, 110);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector BoxCentre = FVector(0, 0, 85);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	float Mass = 1300;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector CentreOfMass = FVector(10, 0, 55);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector InertiaScale = FVector(1, 1, 1);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	float DragCoefficient = 0.32f;

	/** Frontal area as width and height */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector2D FrontalSize = FVector2D(170, 130);

	// Wheels. Radius, springs and brakes live in the wheel classes.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	TSubclassOf<UChaosVehicleWheel> FrontWheel;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	TSubclassOf<UChaosVehicleWheel> RearWheel;

	/** Centre of the right wheel. The left one is mirrored. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	FVector FrontWheelPosition = FVector(130, 76, 31);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	FVector RearWheelPosition = FVector(-130, 76, 31);

	// Engine and gearbox
	/** Points of (rpm, torque in Nm) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<FVector2D> TorqueCurve;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float MaxRPM = 6000;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float IdleRPM = 850;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ShiftUpRPM = 5200;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ShiftDownRPM = 2000;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<float> GearRatios;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ReverseRatio = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float FinalRatio = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	EVehicleDifferential Drive = EVehicleDifferential::FrontWheelDrive;

	/** The throttle closes at this speed. 0 means no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float SpeedLimitKmh = 0;

	/** Points of (speed in km/h, part of the full steering angle) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<FVector2D> SteeringCurve;

	// Cameras
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	float ChaseDistance = 600;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	float ChaseHeight = 180;

	/** Second camera: above the bonnet for closed bodies, the driver's head for an open cab */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	FVector DriverEye = FVector(70, 0, 130);
};

/** The vehicles the player can switch between, in this order. */
UCLASS(BlueprintType)
class HOAMATVEHICLES_API UHoamatVehicleCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicles")
	TArray<TObjectPtr<UHoamatVehicleData>> Vehicles;
};
