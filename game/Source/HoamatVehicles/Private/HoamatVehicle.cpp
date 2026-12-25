#include "HoamatVehicle.h"

#include "Camera/CameraComponent.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/SpringArmComponent.h"
#include "HoamatVehicleData.h"

namespace
{
	constexpr float FlipResetSeconds = 3;
	constexpr float AirAngularDamping = 3;
	constexpr float CameraReturnSpeed = 1;
}

AHoamatVehicle::AHoamatVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Chassis = CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));
	Chassis->SetCollisionProfileName(TEXT("Vehicle"));
	Chassis->BodyInstance.bSimulatePhysics = true;
	Chassis->BodyInstance.bUseCCD = true;
	SetRootComponent(Chassis);

	const auto Look = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Mesh->SetupAttachment(Chassis);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Mesh;
	};
	Body = Look(TEXT("Body"));
	Glass = Look(TEXT("Glass"));
	Interior = Look(TEXT("Interior"));
	Badges = Look(TEXT("Badges"));

	for (const TCHAR* Name : { TEXT("WheelFL"), TEXT("WheelFR"), TEXT("WheelRL"), TEXT("WheelRR") })
	{
		Wheels.Add(Look(Name));
	}

	Movement = CreateDefaultSubobject<UChaosWheeledVehicleMovementComponent>(TEXT("Movement"));
	// registered in PreInitializeComponents, when the data is known
	Movement->bAutoRegister = false;

	ChaseArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseArm"));
	ChaseArm->SetupAttachment(Chassis);
	ChaseArm->bDoCollisionTest = true;
	ChaseArm->bInheritPitch = false;
	ChaseArm->bInheritRoll = false;
	ChaseArm->bEnableCameraRotationLag = true;
	ChaseArm->CameraRotationLagSpeed = 3;

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseArm);

	DriverCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("DriverCamera"));
	DriverCamera->SetupAttachment(Chassis);
	DriverCamera->SetAutoActivate(false);
}

void AHoamatVehicle::PreInitializeComponents()
{
	Super::PreInitializeComponents();
	if (!Data || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}

	Chassis->SetBoxExtent(Data->BoxSize / 2);
	Body->SetStaticMesh(Data->BodyMesh);
	Glass->SetStaticMesh(Data->GlassMesh);
	Interior->SetStaticMesh(Data->InteriorMesh);
	Badges->SetStaticMesh(Data->BadgesMesh);
	for (UStaticMeshComponent* Mesh : { Body, Glass, Interior, Badges })
	{
		Mesh->SetRelativeLocation(-Data->BoxCentre);
	}
	UStaticMesh* const WheelMeshes[] = { Data->WheelFrontLeftMesh, Data->WheelFrontRightMesh,
		Data->WheelRearLeftMesh, Data->WheelRearRightMesh };
	for (int32 i = 0; i < Wheels.Num(); ++i)
	{
		Wheels[i]->SetStaticMesh(WheelMeshes[i]);
		PlaceWheelMesh(i, WheelPosition(i), FQuat::Identity);
	}

	ChaseArm->TargetArmLength = Data->ChaseDistance;
	ChaseArm->SetRelativeLocation(FVector(0, 0, Data->ChaseHeight - Data->BoxCentre.Z));
	ChaseArm->SetRelativeRotation(FRotator(-8, 0, 0));
	DriverCamera->SetRelativeLocation(Data->DriverEye - Data->BoxCentre);

	SetUpMovement();
}

FVector AHoamatVehicle::WheelPosition(int32 Index) const
{
	FVector Position = Index < 2 ? Data->FrontWheelPosition : Data->RearWheelPosition;
	Position.Y *= Index % 2 == 0 ? -1 : 1;
	return Position - Data->BoxCentre;
}

void AHoamatVehicle::SetUpMovement()
{
	Movement->SetUpdatedComponent(Chassis);

	Movement->WheelSetups.SetNum(Wheels.Num());
	for (int32 i = 0; i < Wheels.Num(); ++i)
	{
		FChaosWheelSetup& Setup = Movement->WheelSetups[i];
		Setup.WheelClass = i < 2 ? Data->FrontWheel : Data->RearWheel;
		// a name is required, but without a skeletal mesh only the offset counts
		Setup.BoneName = Wheels[i]->GetFName();
		Setup.AdditionalOffset = WheelPosition(i);
	}

	Movement->Mass = Data->Mass;
	Movement->bEnableCenterOfMassOverride = true;
	Movement->CenterOfMassOverride = Data->CentreOfMass - Data->BoxCentre;
	Movement->InertiaTensorScale = Data->InertiaScale;
	Movement->DragCoefficient = Data->DragCoefficient;
	Movement->ChassisWidth = Data->FrontalSize.X;
	Movement->ChassisHeight = Data->FrontalSize.Y;

	float PeakTorque = 1;
	FRichCurve* Torque = Movement->EngineSetup.TorqueCurve.GetRichCurve();
	Torque->Reset();
	for (const FVector2D& Point : Data->TorqueCurve)
	{
		Torque->AddKey(Point.X, Point.Y);
		PeakTorque = FMath::Max<float>(PeakTorque, Point.Y);
	}
	Movement->EngineSetup.MaxTorque = PeakTorque;
	Movement->EngineSetup.MaxRPM = Data->MaxRPM;
	Movement->EngineSetup.EngineIdleRPM = Data->IdleRPM;
	Movement->EngineSetup.EngineBrakeEffect = 0.1f;

	FVehicleTransmissionConfig& Gearbox = Movement->TransmissionSetup;
	Gearbox.bUseAutomaticGears = true;
	Gearbox.bUseAutoReverse = true;
	Gearbox.ForwardGearRatios = Data->GearRatios;
	Gearbox.ReverseGearRatios = { Data->ReverseRatio };
	Gearbox.FinalRatio = Data->FinalRatio;
	Gearbox.ChangeUpRPM = Data->ShiftUpRPM;
	Gearbox.ChangeDownRPM = Data->ShiftDownRPM;
	Gearbox.GearChangeTime = 0.3f;
	Gearbox.TransmissionEfficiency = 0.9f;

	Movement->DifferentialSetup.DifferentialType = Data->Drive;
	Movement->DifferentialSetup.FrontRearSplit = 0.5f;

	Movement->SteeringSetup.SteeringType = ESteeringType::Ackermann;
	FRichCurve* Steering = Movement->SteeringSetup.SteeringCurve.GetRichCurve();
	Steering->Reset();
	for (const FVector2D& Point : Data->SteeringCurve)
	{
		// the engine reads this curve in miles per hour
		Steering->AddKey(Point.X / 1.609344f, Point.Y);
	}

	Movement->RegisterComponent();
}

void AHoamatVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Data)
	{
		return;
	}

	// close the throttle smoothly at the speed limit
	const float Room = Data->SpeedLimitKmh > 0 ? FMath::Clamp((Data->SpeedLimitKmh - GetSpeedKmh()) / 2, 0.f, 1.f) : 1.f;
	Movement->SetThrottleInput(GetGear() < 0 ? Throttle : Throttle * Room);

	// hold a standing vehicle, so that it does not roll away on a slope. Not the brake, because
	// holding that selects reverse.
	const bool bParked = Throttle == 0 && Brake == 0 && FMath::Abs(GetSpeedKmh()) < 1.5f;
	Movement->SetHandbrakeInput(bHandbrake || bParked);

	// a resting body falls asleep, and the engine only wakes skeletal meshes on input
	if (Throttle > 0 || Brake > 0)
	{
		Chassis->WakeRigidBody();
	}

	const bool bInAir = GetWheelsOnGround() == 0;
	Chassis->SetAngularDamping(bInAir ? AirAngularDamping : 0);

	FlippedTime = GetActorUpVector().Z < 0.3f && GetVelocity().Size() < 200 ? FlippedTime + DeltaSeconds : 0;
	if (FlippedTime > FlipResetSeconds)
	{
		ResetUpright();
	}

	CameraTurn = FMath::FInterpTo(CameraTurn, 0, DeltaSeconds, CameraReturnSpeed);
	ChaseArm->SetRelativeRotation(FRotator(-8, CameraTurn, 0));

	UpdateWheelMeshes();
}

void AHoamatVehicle::UpdateWheelMeshes()
{
	if (!Movement->PhysicsVehicleOutput() || Movement->Wheels.Num() != Wheels.Num())
	{
		return;
	}
	for (int32 i = 0; i < Wheels.Num(); ++i)
	{
		const UChaosVehicleWheel* Wheel = Movement->Wheels[i];
		const FVector Suspension(0, 0, Wheel->GetSuspensionOffset());
		const FQuat Steer = FRotator(0, Wheel->GetSteerAngle(), 0).Quaternion();
		const FQuat Spin = FRotator(Wheel->GetRotationAngle(), 0, 0).Quaternion();
		PlaceWheelMesh(i, WheelPosition(i) + Suspension, Steer * Spin);
	}
}

void AHoamatVehicle::PlaceWheelMesh(int32 Index, const FVector& Hub, const FQuat& Turn)
{
	// turn around the centre of the mesh, wherever its pivot is
	const UStaticMesh* Mesh = Wheels[Index]->GetStaticMesh();
	const FVector Centre = Mesh ? Mesh->GetBounds().Origin : FVector::ZeroVector;
	Wheels[Index]->SetRelativeLocationAndRotation(Hub - Turn.RotateVector(Centre), Turn);
}

void AHoamatVehicle::SetThrottle(float Value)
{
	Throttle = FMath::Clamp(Value, 0.f, 1.f);
}

void AHoamatVehicle::SetBrake(float Value)
{
	Brake = FMath::Clamp(Value, 0.f, 1.f);
	Movement->SetBrakeInput(Brake);
}

void AHoamatVehicle::SetSteering(float Value)
{
	Movement->SetSteeringInput(FMath::Clamp(Value, -1.f, 1.f));
}

void AHoamatVehicle::SetHandbrake(bool bOn)
{
	bHandbrake = bOn;
}

void AHoamatVehicle::ResetUpright()
{
	FVector Ground = GetActorLocation() - FVector(0, 0, Data ? Data->BoxCentre.Z : 0);
	FHitResult Hit;
	FCollisionQueryParams Query(NAME_None, true, this);
	const FVector Above = GetActorLocation() + FVector(0, 0, 200);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Above, Above - FVector(0, 0, 2000), ECC_Visibility, Query))
	{
		Ground.Z = Hit.ImpactPoint.Z;
	}
	PlaceOnGround(Ground, GetActorRotation());
}

void AHoamatVehicle::PlaceOnGround(FVector Ground, FRotator Facing)
{
	const FRotator Level(0, Facing.Yaw, 0);
	const FVector Centre = Data ? Data->BoxCentre : FVector::ZeroVector;
	const FVector Location = Ground + Level.RotateVector(FVector(Centre.X, Centre.Y, 0)) + FVector(0, 0, Centre.Z + 10);
	SetActorLocationAndRotation(Location, Level, false, nullptr, ETeleportType::ResetPhysics);
	Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Movement->ResetVehicleState();
	Throttle = 0;
	Brake = 0;
}

void AHoamatVehicle::ToggleCamera()
{
	const bool bToDriver = ChaseCamera->IsActive();
	ChaseCamera->SetActive(!bToDriver);
	DriverCamera->SetActive(bToDriver);
}

void AHoamatVehicle::TurnCamera(float Degrees)
{
	CameraTurn = FMath::Clamp(CameraTurn + Degrees, -180.f, 180.f);
}

float AHoamatVehicle::GetSpeedKmh() const
{
	return Movement->GetForwardSpeed() * 0.036f;
}

int32 AHoamatVehicle::GetGear() const
{
	return Movement->GetCurrentGear();
}

float AHoamatVehicle::GetRpm() const
{
	return Movement->GetEngineRotationSpeed();
}

int32 AHoamatVehicle::GetWheelsOnGround() const
{
	int32 Count = 0;
	if (Movement->PhysicsVehicleOutput())
	{
		for (int32 i = 0; i < Movement->Wheels.Num(); ++i)
		{
			Count += Movement->GetWheelState(i).bInContact ? 1 : 0;
		}
	}
	return Count;
}
