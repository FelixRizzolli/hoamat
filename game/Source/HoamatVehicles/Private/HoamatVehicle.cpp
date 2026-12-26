#include "HoamatVehicle.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "HoamatParking.h"
#include "HoamatVehicleDamageComponent.h"
#include "HoamatVehicleMovement.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace
{
	constexpr float FlipResetSeconds = 3;
	constexpr float CameraReturnSpeed = 1;
	/** One crash is felt over several frames, they are added up */
	constexpr float ImpactSeconds = 0.08f;
	constexpr float DrownSeconds = 2;       // engine below water
	constexpr float LampZone = 45;          // cm from the ends of the vehicle
	constexpr float ImpactFrom = 3;         // km/h
	constexpr float RestingWeight = 0.7f;   // km/h per frame, of a vehicle lying on its roof
	constexpr float FallFrom = 15;          // km/h
	constexpr float FallLean = 62;          // degrees
	/** Standing person: half the width and half the height, cm */
	const FVector Person(30, 30, 80);
	constexpr float KmhPerCms = 0.036f;
}

AHoamatVehicle::AHoamatVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Chassis = CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));
	Chassis->SetCollisionProfileName(TEXT("Vehicle"));
	Chassis->BodyInstance.bSimulatePhysics = true;
	Chassis->BodyInstance.bUseCCD = true;
	Chassis->SetNotifyRigidBodyCollision(true);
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
	Steer = Look(TEXT("Steer"));

	for (const TCHAR* Name : { TEXT("WheelFL"), TEXT("WheelFR"), TEXT("WheelRL"), TEXT("WheelRR") })
	{
		Wheels.Add(Look(Name));
	}

	Movement = CreateDefaultSubobject<UHoamatVehicleMovement>(TEXT("Movement"));
	Wreck = CreateDefaultSubobject<UHoamatVehicleDamageComponent>(TEXT("Wreck"));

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

AHoamatVehicle* AHoamatVehicle::SpawnVehicle(const UObject* Context, UHoamatVehicleData* VehicleData, FVector Ground, FRotator Facing)
{
	UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (!World || !VehicleData)
	{
		return nullptr;
	}
	const FTransform At(Facing, Ground + Facing.RotateVector(VehicleData->BoxCentre + FVector(0, 0, 10)));
	AHoamatVehicle* Vehicle = World->SpawnActorDeferred<AHoamatVehicle>(StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Vehicle->Data = VehicleData;
	Vehicle->FinishSpawning(At);
	return Vehicle;
}

FVector AHoamatVehicle::ToChassis(const FVector& Point) const
{
	return Point - Data->BoxCentre;
}

void AHoamatVehicle::PreInitializeComponents()
{
	Super::PreInitializeComponents();
	if (!Data || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}

	// the physics body has to be made again with its size and mass
	const bool bWasRegistered = Chassis->IsRegistered();
	if (bWasRegistered)
	{
		Chassis->DestroyPhysicsState();
	}
	Chassis->SetBoxExtent(Data->BoxSize / 2, false);
	Movement->SetUp(Chassis, Data);
	if (bWasRegistered)
	{
		Chassis->CreatePhysicsState();
	}
	Chassis->OnComponentHit.AddUniqueDynamic(this, &AHoamatVehicle::OnChassisHit);

	Body->SetStaticMesh(Data->BodyMesh);
	Glass->SetStaticMesh(Data->GlassMesh);
	Interior->SetStaticMesh(Data->InteriorMesh);
	Badges->SetStaticMesh(Data->BadgesMesh);
	Steer->SetStaticMesh(Data->SteerMesh);
	for (UStaticMeshComponent* Mesh : { Body, Glass, Interior, Badges })
	{
		Mesh->SetRelativeLocation(-Data->BoxCentre);
	}
	for (int32 i = Wheels.Num(); i < Data->NumWheels(); ++i)
	{
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this);
		Mesh->SetupAttachment(Chassis);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->RegisterComponent();
		Wheels.Add(Mesh);
	}
	for (int32 i = 0; i < Data->WheelMeshes.Num() && i < Wheels.Num(); ++i)
	{
		Wheels[i]->SetStaticMesh(Data->WheelMeshes[i]);
	}
	for (const FHoamatSeat& Seat : Data->Seats)
	{
		USceneComponent* Point = NewObject<USceneComponent>(this);
		Point->SetupAttachment(Chassis);
		Point->SetRelativeLocationAndRotation(ToChassis(Seat.Position), FRotator(0, Seat.Yaw, 0));
		Point->RegisterComponent();
		SeatPoints.Add(Point);
	}
	People.SetNum(Data->Seats.Num());

	ChaseArm->TargetArmLength = Data->ChaseDistance;
	ChaseArm->SetRelativeLocation(FVector(0, 0, Data->ChaseHeight - Data->BoxCentre.Z));
	ChaseArm->SetRelativeRotation(FRotator(-8, 0, 0));
	DriverCamera->SetRelativeLocation(ToChassis(Data->DriverEye));

	Wreck->SetUp(this, Movement);
	if (Data->Skins.Num() > 0)
	{
		SetSkin(Data->Skins[0].Name);
	}
	Movement->FillTelemetry(Telemetry);
	UpdateWheelMeshes();
}

void AHoamatVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Data)
	{
		return;
	}
	Movement->bHasRider = HasDriver();
	Movement->FillTelemetry(Telemetry);
	if (Movement->Drowning > DrownSeconds && Wreck->State.Engine > 0)
	{
		Wreck->Drown();
	}

	if (LastImpact >= 0 && GetWorld()->GetTimeSeconds() - LastImpact > ImpactSeconds)
	{
		LastImpact = -1;
		if (Pending.Strength > ImpactFrom)
		{
			if (Data->MaxLean > 0 && Pending.Strength > FallFrom && !IsDown())
			{
				Movement->Solver.State.bDown = true;
				OnFall.Broadcast(this);
			}
			Wreck->Hit(Pending);
			OnImpact.Broadcast(this, Pending);
		}
	}
	if (Data->MaxLean > 0 && !IsDown() && FMath::Abs(Telemetry.Lean) > FallLean)
	{
		Movement->Solver.State.bDown = true;
		OnFall.Broadcast(this);
	}

	const bool bLies = GetActorUpVector().Z < 0.3f || IsDown();
	FlippedTime = bLies && HasDriver() && GetVelocity().Size() < 200 ? FlippedTime + DeltaSeconds : 0;
	if (FlippedTime > FlipResetSeconds)
	{
		ResetUpright();
	}

	CameraTurn = FMath::FInterpTo(CameraTurn, 0, DeltaSeconds, CameraReturnSpeed);
	ChaseArm->SetRelativeRotation(FRotator(-8, CameraTurn, 0));

	// the engine of a bicycle is its rider: the cranks turn while he pedals and rest while it rolls
	if (Telemetry.Throttle > .02f && FMath::Abs(Movement->Solver.State.ForwardSpeed) > .3)
	{
		CrankAngle = FMath::Fmod(CrankAngle + Movement->Solver.State.EngineOmega * DeltaSeconds, 2 * UE_DOUBLE_PI);
	}
	StandOut = FMath::FInterpConstantTo(StandOut, HasDriver() || GetVelocity().Size() > 50 ? 0 : 1, DeltaSeconds, 2.5f);

	UpdateWheelMeshes();
	UpdateGauges();
	UpdateLights();
}

void AHoamatVehicle::SetLights(bool bHeadlamps, int32 Blink)
{
	bLamps = bHeadlamps;
	Blinker = Blink;
	UpdateLights();
	if (AHoamatVehicle* Pulled = Trailer.Get())
	{
		Pulled->SetLights(bHeadlamps, Blink);
	}
}

const UStaticMeshComponent* AHoamatVehicle::FindBlueLamp() const
{
	TInlineComponentArray<UStaticMeshComponent*> Meshes(this);
	for (const UStaticMeshComponent* Mesh : Meshes)
	{
		if (Mesh == Interior || Mesh->bHiddenInGame || !Mesh->IsVisible() || !Mesh->GetStaticMesh())
		{
			continue;
		}
		for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
		{
			float Is = 0;
			const UMaterialInterface* Material = Mesh->GetMaterial(i);
			if (Material && Material->GetScalarParameterValue(TEXT("BlueLight"), Is) && Is > 0)
			{
				return Mesh;
			}
		}
	}
	return nullptr;
}

void AHoamatVehicle::SetBlueLight(bool bOn)
{
	const UStaticMeshComponent* Lamp = bOn ? FindBlueLamp() : nullptr;
	bBlue = Lamp != nullptr;
	if (bBlue && !BlueGlow)
	{
		BlueGlow = NewObject<UPointLightComponent>(this);
		BlueGlow->SetupAttachment(Chassis);
		BlueGlow->SetRelativeLocation(FVector(.1f * Data->BoxSize.X, 0, .5f * Data->BoxSize.Z + 40));
		BlueGlow->IntensityUnits = ELightUnits::Candelas;
		BlueGlow->Intensity = 0;
		BlueGlow->LightColor = FColor(20, 60, 255);
		BlueGlow->AttenuationRadius = 2500;
		BlueGlow->CastShadows = false;
		BlueGlow->RegisterComponent();
	}
	else if (!bBlue && BlueGlow)
	{
		BlueGlow->DestroyComponent();
		BlueGlow = nullptr;
	}
	UpdateLights();
}

void AHoamatVehicle::UpdateGauges()
{
	// only the player's own dials move, nobody reads those of the others
	if (!Data || !HasPlayer())
	{
		return;
	}
	const bool bPower = Movement->bEngineOn && !Wreck->State.bBurntOut;
	// there is no fuel in the game yet: the tank stays rather full
	const FVector4 Values(FMath::Abs(Telemetry.SpeedKmh), bPower ? Telemetry.RPM : 0, bPower ? .65 : 0, bPower ? .5 : 0);
	// signs of tools/vehicles/digits.py: 11 P, 12 R, 13 N, 14 D
	const bool bParked = Telemetry.bHandbrake && FMath::Abs(Telemetry.SpeedKmh) < 1;
	const float Sign = bParked ? 11 : Telemetry.Gear < 0 ? 12 : Telemetry.Gear == 0 ? 13 : 14;
	for (UStaticMeshComponent* Mesh : { Interior.Get(), Steer.Get() })
	{
		if (Mesh && Mesh->GetStaticMesh())
		{
			Mesh->SetCustomPrimitiveDataVector4(12, Values);
			Mesh->SetCustomPrimitiveDataFloat(16, Sign);
		}
	}
}

void AHoamatVehicle::UpdateLights()
{
	if (!Data)
	{
		return;
	}
	// cd/m2. Instruments must be readable below a sunny windscreen by day, and must not dazzle at night.
	// Red and amber lamps instead in parts of the brightest white of the picture, see lights() of the importer.
	const AHoamatVehicle* Front = Movement->TowedBy.IsValid() ? CastChecked<AHoamatVehicle>(Movement->TowedBy->GetOwner()) : this;
	const bool bPower = Front->Movement->bEngineOn && Front->HasDriver() && !Wreck->State.bBurntOut;
	const bool bShine = bLamps && !Wreck->State.bBurntOut;
	const bool bBlink = Blinker != 0 && FMath::Fmod(GetWorld()->GetTimeSeconds(), .7) < .38;
	// with headlamps on it is dark: weaker, else every lamp turns into a white spot
	const float Amber = 1;
	const FVector4f Lamps(bPower ? (bLamps ? 12 : 300) : 0, bShine ? .08f * Data->HeadlampCandela : 0, bPower && Front->Telemetry.Brake > .02f ? 1 : bShine ? .3f : 0,
		bPower && Front->Telemetry.Gear < 0 ? (bLamps ? 300 : 4500) : 0);
	const FVector4f Blinks(bBlink && Blinker != 1 ? Amber : 0, bBlink && Blinker > 0 ? Amber : 0, 0, 0);
	// two short flashes on the left, then two on the right
	const double Phase = FMath::Fmod(GetWorld()->GetTimeSeconds(), .56) / .56;
	const bool bFlash = bBlue && FMath::Fmod(Phase * 2, .5) < .3 && FMath::Fmod(Phase, .5) < .45;
	const FVector2f Blue(bFlash && Phase < .5 ? 15000 : 0, bFlash && Phase >= .5 ? 15000 : 0);
	if (BlueGlow)
	{
		BlueGlow->SetIntensity(bFlash ? 400 : 0);
	}
	const bool bGlow = bPower && bLamps && Data->InteriorMesh && HasPlayer();
	if (bGlow && !CabinGlow)
	{
		CabinGlow = NewObject<UPointLightComponent>(this);
		CabinGlow->SetupAttachment(Chassis);
		// between wheel and driver, so that dash, wheel and doors get an outline
		CabinGlow->SetRelativeLocation(ToChassis(FVector(Data->DriverEye.X + 22, .5f * Data->DriverEye.Y, Data->DriverEye.Z - 6)));
		CabinGlow->IntensityUnits = ELightUnits::Candelas;
		CabinGlow->Intensity = Data->CabinCandela;
		CabinGlow->SourceRadius = 15;
		CabinGlow->SpecularScale = 0;	// else it shines back from every mirror
		CabinGlow->bUseTemperature = true;
		CabinGlow->Temperature = 5000;
		CabinGlow->AttenuationRadius = 170;
		CabinGlow->CastShadows = false;
		CabinGlow->RegisterComponent();
	}
	else if (!bGlow && CabinGlow)
	{
		CabinGlow->DestroyComponent();
		CabinGlow = nullptr;
	}
	if (Lamps == LampLight && Blinks == BlinkLight && Blue == BlueNow)
	{
		return;
	}
	LampLight = Lamps;
	BlinkLight = Blinks;
	BlueNow = Blue;
	// the material tells front from back and left from right by the place in the vehicle. Red and clear things that are
	// no lamps lie further inside; in the cabin only instruments light up.
	const float Nose = Data->BoxCentre.X + .5f * Data->BoxSize.X - LampZone, Tail = Data->BoxCentre.X - .5f * Data->BoxSize.X + LampZone;
	TInlineComponentArray<UStaticMeshComponent*> Meshes(this);
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		const FVector Shift = Wreck->ShiftOf(Mesh);
		Mesh->SetCustomPrimitiveDataVector4(0, FVector4(Lamps));
		Mesh->SetCustomPrimitiveDataVector4(4, FVector4(Blinks.X, Blinks.Y, Shift.Y, Mesh == Interior ? 0 : 1));
		Mesh->SetCustomPrimitiveDataVector4(8, FVector4(Nose + Shift.X, Tail + Shift.X, Blue.X, Blue.Y));
	}
	if (bShine && !Beam && Data->Kind != TEXT("trailer"))
	{
		Beam = NewObject<USpotLightComponent>(this);
		Beam->SetupAttachment(Chassis);
		Beam->SetRelativeLocationAndRotation(FVector(.5f * Data->BoxSize.X + 5, 0, ToChassis(FVector(0, 0, Data->HeadlampHeight)).Z), FRotator::ZeroRotator);
		Beam->IntensityUnits = ELightUnits::Candelas;
		Beam->Intensity = Data->HeadlampCandela;
		Beam->InnerConeAngle = Data->BeamMaterial ? 40 : 3;
		Beam->OuterConeAngle = 42;
		Beam->AttenuationRadius = 8000;
		Beam->bUseTemperature = true;
		Beam->Temperature = Data->HeadlampKelvin;
		Beam->LightFunctionMaterial = Data->BeamMaterial;
		// shadows are only worth their price for the player
		Beam->CastShadows = IsPlayerControlled();
		Beam->RegisterComponent();
	}
	else if (!bShine && Beam)
	{
		Beam->DestroyComponent();
		Beam = nullptr;
	}
}

void AHoamatVehicle::UpdateWheelMeshes()
{
	const HoamatDrive::FSolver& Solver = Movement->Solver;
	const int32 Extra = Solver.Setup.NumWheels() + 1;
	Carriers.SetNum(Extra + 4);
	// a single front wheel turns around the axis of its fork, together with fork and handlebar
	const bool bFork = Data->SteerMesh || Data->SteerRake != 0;
	const float Rake = FMath::DegreesToRadians(Data->SteerRake);
	const FQuat Fork(FVector(-FMath::Sin(Rake), 0, FMath::Cos(Rake)), Solver.State.SteerAngle);
	const FVector Pivot = ToChassis(Data->SteerPivot);
	for (int32 i = 0; i < Solver.Setup.NumWheels(); ++i)
	{
		const HoamatDrive::FWheel& Wheel = Solver.State.Wheels[i];
		bool bRight = false;
		const bool bInFork = bFork && Solver.AxleOf(i, bRight) == 0;
		// rolling forward turns the top of the wheel to the front
		const FQuat Spin(FVector(0, 1, 0), Wheel.Angle);
		FVector Hub = ToChassis(Movement->HubPosition(i));
		FQuat Turn = FQuat(FVector::UpVector, Wheel.Steer);
		if (bInFork)
		{
			Hub = Pivot + Fork.RotateVector(Hub - Pivot);
			Turn = Fork;
		}
		PlaceWheelMesh(i, Hub, Turn * Spin);
		const FVector Rest = ToChassis(Data->CentreOfMass + Solver.Hub(i) * 100);
		Carriers[i + 1] = FTransform(Turn, Hub - Turn.RotateVector(Rest));
	}
	const auto Around = [this](const FVector& Point, const FQuat& Turn)
	{
		const FVector Middle = ToChassis(Point);
		return FTransform(Turn, Middle - Turn.RotateVector(Middle));
	};
	// the pedals stay level while the cranks go round
	const FQuat Cranks(FVector(0, 1, 0), CrankAngle);
	Carriers[Extra] = Around(Data->CrankPivot, Cranks);
	Carriers[Extra + 1] = Around(Data->PedalLPivot, Cranks.Inverse()) * Carriers[Extra];
	Carriers[Extra + 2] = Around(Data->PedalRPivot, Cranks.Inverse()) * Carriers[Extra];
	Carriers[Extra + 3] = Around(Data->StandPivot, FQuat(Data->StandAxis.GetSafeNormal(), FMath::DegreesToRadians(Data->StandAngle * StandOut)));
	Carriers[0] = FTransform(Fork, Pivot - Fork.RotateVector(Pivot));
	if (Data->SteerMesh)
	{
		Steer->SetRelativeLocationAndRotation(Pivot - Fork.RotateVector(Data->SteerMeshPivot), Fork);
	}
}

void AHoamatVehicle::PlaceWheelMesh(int32 Index, const FVector& Hub, const FQuat& Turn)
{
	// turn around the centre of the mesh, wherever its pivot is
	const UStaticMesh* Mesh = Wheels[Index]->GetStaticMesh();
	const FVector Centre = Mesh ? Mesh->GetBounds().Origin : FVector::ZeroVector;
	Wheels[Index]->SetRelativeLocationAndRotation(Hub - Turn.RotateVector(Centre), Turn);
}

void AHoamatVehicle::OnChassisHit(UPrimitiveComponent* HitComponent, AActor* Other, UPrimitiveComponent* OtherComponent, FVector Impulse, const FHitResult& Hit)
{
	const float Strength = Impulse.Size() / Data->Mass * KmhPerCms - RestingWeight;
	if (Strength <= 0 || (Coupling && Other && Other == Trailer.Get()))
	{
		return;
	}
	if (LastImpact < 0)
	{
		LastImpact = GetWorld()->GetTimeSeconds();
		LastStrength = 0;
		Pending = FHoamatImpact();
	}
	Pending.Strength += Strength;
	if (Strength > LastStrength)
	{
		LastStrength = Strength;
		Pending.Location = Hit.ImpactPoint;
		Pending.Normal = Impulse.GetSafeNormal();
		if (FVector::DotProduct(Pending.Normal, GetActorLocation() - Pending.Location) < 0)
		{
			Pending.Normal *= -1;
		}
		Pending.Other = Other;
		if (UHoamatGround* Ground = UHoamatGround::Get(this))
		{
			Pending.Surface = Ground->SurfaceAt(Hit);
		}
	}
}

void AHoamatVehicle::SetThrottle(float Value)
{
	Movement->Throttle = FMath::Clamp(Value, 0.f, 1.f);
}

void AHoamatVehicle::SetBrake(float Value)
{
	Movement->Brake = FMath::Clamp(Value, 0.f, 1.f);
}

void AHoamatVehicle::SetSteering(float Value)
{
	Movement->Steering = FMath::Clamp(Value, -1.f, 1.f);
}

bool AHoamatVehicle::GetHandbrake() const
{
	return Movement->bHandbrake;
}

void AHoamatVehicle::SetHandbrake(bool bOn)
{
	Movement->bHandbrake = bOn;
}

void AHoamatVehicle::SetDriverInput(const FHoamatDriverInput& Input)
{
	bAiDrives = true;
	Movement->bAi = true;
	Movement->Ai = Input;
	Movement->Ai.Throttle = FMath::Clamp(Input.Throttle, 0.f, 1.f);
	Movement->Ai.Brake = FMath::Clamp(Input.Brake, 0.f, 1.f);
}

void AHoamatVehicle::StopDriverInput()
{
	bAiDrives = false;
	Movement->bAi = false;
	Movement->Throttle = Movement->Brake = Movement->Steering = 0;
}

void AHoamatVehicle::SetEngineOn(bool bOn)
{
	Movement->bEngineOn = bOn;
	if (bOn && GetDamage().Engine > 0)
	{
		Movement->Solver.State.bRunning = true;
		Movement->Solver.State.EngineOmega = FMath::Max(Movement->Solver.State.EngineOmega, Data->IdleRPM / 9.55);
	}
	Movement->Wake();
}

void AHoamatVehicle::SetGear(int32 Gear)
{
	Movement->ManualGear = FMath::Clamp(Gear, -1, Data->GearRatios.Num());
}

void AHoamatVehicle::SetClutch(float Value)
{
	Movement->Clutch = FMath::Clamp(Value, 0.f, 1.f);
}

void AHoamatVehicle::SetFourWheelDrive(bool bOn)
{
	Movement->bFrontDrive = bOn || !Data->bPartTimeFourWheel;
}

bool AHoamatVehicle::IsFourWheelDrive() const
{
	int32 Driven = 0;
	for (const FHoamatAxle& Axle : Data->Axles)
	{
		Driven += Axle.DriveShare > 0 ? 1 : 0;
	}
	return Driven > 1 && Movement->bFrontDrive;
}

bool AHoamatVehicle::HasSwitchableFrontAxle() const
{
	return Data && Data->bPartTimeFourWheel;
}

void AHoamatVehicle::SetDifferentialLocks(bool bFront, bool bRear, bool bCentre)
{
	const TArray<FHoamatAxle>& Axles = Data->Axles;
	Movement->bLockFront = bFront && Axles.Num() > 0 && Axles[0].bCanLock;
	Movement->bLockRear = bRear && Axles.Num() > 1 && Axles.Last().bCanLock;
	Movement->bLockCentre = bCentre && Data->bCanLockCentre;
}

void AHoamatVehicle::SetAids(const FHoamatDriveAids& Aids)
{
	Movement->Aids = Aids;
	Movement->ManualGear = FMath::Max(GetGear(), 1);
	Movement->Wake();
}

FHoamatDriveAids AHoamatVehicle::GetAids() const
{
	return Movement->Aids;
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
	FRotator Facing(0, GetActorRotation().Yaw, 0);
	if (Data)
	{
		FHoamatParkingWish Wish;
		Wish.Near = Ground;
		Wish.Top = Ground.Z + 400;
		Wish.Bottom = Ground.Z - 2000;
		Wish.From = 200;
		Wish.Yaw = Facing.Yaw;
		Wish.Ignored = this;
		// across a wall it would only hang there again
		FVector Better;
		FRotator Turned;
		if (!FHoamatParking::StandsEven(*GetWorld(), *Data, FTransform(Facing, Ground), Wish) && FHoamatParking::Find(*GetWorld(), *Data, Wish, Better, Turned) != EHoamatParking::None)
		{
			Ground = Better;
			Facing = Turned;
		}
	}
	PlaceOnGround(Ground, Facing);
}

void AHoamatVehicle::PlaceOnGround(FVector Ground, FRotator Facing)
{
	const FRotator Level(0, Facing.Yaw, 0);
	const FVector Centre = Data ? Data->BoxCentre : FVector::ZeroVector;
	const FVector Location = Ground + Level.RotateVector(FVector(Centre.X, Centre.Y, 0)) + FVector(0, 0, Centre.Z + 10);
	SetActorLocationAndRotation(Location, Level, false, nullptr, ETeleportType::ResetPhysics);
	Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	if (Data)
	{
		Movement->Restart();
	}
	FlippedTime = 0;
	LastImpact = -1;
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
	return FVector::DotProduct(GetVelocity(), GetActorForwardVector()) * KmhPerCms;
}

int32 AHoamatVehicle::GetGear() const
{
	const HoamatDrive::FState& State = Movement->Solver.State;
	return State.ShiftTimer > 0 ? State.NextGear : State.Gear;
}

float AHoamatVehicle::GetRpm() const
{
	return Telemetry.RPM;
}

int32 AHoamatVehicle::GetWheelsOnGround() const
{
	return Movement->WheelsOnGround();
}

int32 AHoamatVehicle::GetNumSeats() const
{
	return SeatPoints.Num();
}

FTransform AHoamatVehicle::GetSeat(int32 Index) const
{
	return SeatPoints.IsValidIndex(Index) ? SeatPoints[Index]->GetComponentTransform() : GetActorTransform();
}

USceneComponent* AHoamatVehicle::GetSeatPoint(int32 Index) const
{
	return SeatPoints.IsValidIndex(Index) ? SeatPoints[Index] : nullptr;
}

bool AHoamatVehicle::FindExit(int32 Index, FTransform& Exit) const
{
	if (!Data || !Data->Seats.IsValidIndex(Index))
	{
		return false;
	}
	const FRotator Level(0, GetActorRotation().Yaw, 0);
	const FVector Middle = GetActorTransform().TransformPosition(-Data->BoxCentre);
	const FVector Own = Data->Seats[Index].Exit;
	const FVector Far(0, 0, 300);
	FCollisionQueryParams Query(NAME_None, true, this);
	// own side, other side, behind, in front
	for (const FVector& Way : { Own, FVector(Own.X, -Own.Y, 0), FVector(-Data->BoxSize.X / 2 - 60, 0, 0), FVector(Data->BoxSize.X / 2 + 60, 0, 0) })
	{
		const FVector At = Middle + Level.RotateVector(Way);
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 120), At - Far, ECC_Visibility, Query) || Hit.ImpactNormal.Z < 0.6f)
		{
			continue;
		}
		const FVector Stands = Hit.ImpactPoint + FVector(0, 0, Person.Z + 15);
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(Person.X, Person.Z);
		if (GetWorld()->OverlapBlockingTestByChannel(Stands, FQuat::Identity, ECC_Pawn, Shape, Query))
		{
			continue;
		}
		Exit = FTransform(FRotator(0, (Middle - At).Rotation().Yaw, 0), Hit.ImpactPoint);
		return true;
	}
	return false;
}

bool AHoamatVehicle::TakeSeat(int32 Index, AActor* Taker)
{
	if (!People.IsValidIndex(Index) || !Taker || (People[Index].IsValid() && People[Index] != Taker))
	{
		return false;
	}
	LeaveSeat(Taker);
	People[Index] = Taker;
	return true;
}

void AHoamatVehicle::LeaveSeat(AActor* Leaver)
{
	for (TWeakObjectPtr<AActor>& Place : People)
	{
		if (Place == Leaver)
		{
			Place = nullptr;
		}
	}
}

AActor* AHoamatVehicle::GetPersonOn(int32 Index) const
{
	return People.IsValidIndex(Index) ? People[Index].Get() : nullptr;
}

bool AHoamatVehicle::HasPlayer() const
{
	return IsPlayerControlled() || People.ContainsByPredicate([](const TWeakObjectPtr<AActor>& One)
	{
		const APawn* Pawn = Cast<APawn>(One.Get());
		return Cast<APlayerController>(One.Get()) || (Pawn && Pawn->IsPlayerControlled());
	});
}

bool AHoamatVehicle::HasDriver() const
{
	if (Controller || bAiDrives)
	{
		return true;
	}
	for (int32 i = 0; i < People.Num(); ++i)
	{
		if (People[i].IsValid() && Data->Seats[i].bDriver)
		{
			return true;
		}
	}
	return false;
}

void AHoamatVehicle::OpenPart(FName Part, bool bOpen)
{
	Wreck->Open(Part, bOpen);
}

EHoamatPartState AHoamatVehicle::GetPart(FName Part) const
{
	return Wreck->State.Parts.FindRef(Part);
}

TArray<FName> AHoamatVehicle::GetPartNames() const
{
	TArray<FName> Names;
	for (const FHoamatPartLook& Part : Data->Parts)
	{
		Names.Add(Part.Name);
	}
	return Names;
}

TArray<FName> AHoamatVehicle::GetSkinNames() const
{
	TArray<FName> Names;
	for (int32 i = 0; Data && i < Data->Skins.Num(); ++i)
	{
		Names.Add(Data->Skins[i].Name);
	}
	return Names;
}

bool AHoamatVehicle::SetSkin(FName Name)
{
	const FHoamatVehicleSkin* Wanted = Data ? Data->Skins.FindByPredicate([Name](const FHoamatVehicleSkin& One) { return One.Name == Name; }) : nullptr;
	if (!Wanted)
	{
		return false;
	}
	if (Skin == Name)
	{
		return true;
	}
	// the assets have the colours of the first skin, so most vehicles need no materials of their own
	const bool bColours = Skin != NAME_None || Wanted != &Data->Skins[0];
	Skin = Name;
	const bool bHadBlue = bBlue;
	static const FName Colour = TEXT("Color");
	TInlineComponentArray<UStaticMeshComponent*> Meshes(this);
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		if (Mesh->IsEditorOnly())
		{
			continue;	// the editor's picture of a camera
		}
		// not SetVisibility, that belongs to lost parts and broken glass
		Mesh->SetHiddenInGame(Wanted->HiddenMeshes.Contains(Mesh->GetStaticMesh()));
		if (!bColours || !Mesh->GetStaticMesh())
		{
			continue;
		}
		const TArray<FName> Slots = Mesh->GetMaterialSlotNames();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			const bool bPainted = Data->Skins.ContainsByPredicate([&](const FHoamatVehicleSkin& One) { return One.Colours.Contains(Slots[i]); });
			UMaterialInstanceDynamic* Own = bPainted ? Mesh->CreateDynamicMaterialInstance(i) : nullptr;
			if (!Own)
			{
				continue;
			}
			FLinearColor Value;
			if (const FLinearColor* Named = Wanted->Colours.Find(Slots[i]))
			{
				Own->SetVectorParameterValue(Colour, *Named);
			}
			else if (Own->Parent && Own->Parent->GetVectorParameterValue(Colour, Value))
			{
				Own->SetVectorParameterValue(Colour, Value);
			}
		}
	}
	if (bHadBlue)
	{
		SetBlueLight(true);     // off if the new look has no blue lamps
	}
	return true;
}

void AHoamatVehicle::Damage(FVector Location, FVector Direction, float Strength)
{
	FHoamatImpact Impact;
	Impact.Location = Location;
	Impact.Normal = Direction.GetSafeNormal();
	Impact.Strength = Strength;
	Wreck->Hit(Impact);
	OnImpact.Broadcast(this, Impact);
}

void AHoamatVehicle::PunctureTyre(int32 Wheel)
{
	Wreck->Puncture(Wheel);
}

void AHoamatVehicle::Ignite()
{
	Wreck->Ignite();
}

void AHoamatVehicle::Extinguish()
{
	Wreck->Extinguish();
}

void AHoamatVehicle::Repair()
{
	Wreck->Repair();
}

const FHoamatVehicleDamage& AHoamatVehicle::GetDamage() const
{
	return Wreck->State;
}

bool AHoamatVehicle::IsDown() const
{
	return Movement->Solver.State.bDown;
}

bool AHoamatVehicle::HitchTo(AHoamatVehicle* Pulled)
{
	if (!Data || !Data->bHasHitch || !Pulled || Pulled == this || !Pulled->Data || !Pulled->Data->bHasDrawbar || Trailer.IsValid())
	{
		return false;
	}
	const FVector Hook = GetActorTransform().TransformPosition(ToChassis(Data->Hitch));
	const FRotator Facing(0, GetActorRotation().Yaw, 0);
	const FVector Eye = Pulled->ToChassis(Pulled->Data->Drawbar);
	Pulled->SetActorLocationAndRotation(Hook - Facing.RotateVector(Eye), Facing, false, nullptr, ETeleportType::ResetPhysics);
	Pulled->Movement->Restart();

	Coupling = NewObject<UPhysicsConstraintComponent>(this);
	Coupling->SetupAttachment(Chassis);
	Coupling->RegisterComponent();
	Coupling->SetWorldLocationAndRotation(Hook, Facing);
	Coupling->SetLinearXLimit(LCM_Locked, 0);
	Coupling->SetLinearYLimit(LCM_Locked, 0);
	Coupling->SetLinearZLimit(LCM_Locked, 0);
	Coupling->SetAngularSwing1Limit(ACM_Limited, 85);
	Coupling->SetAngularSwing2Limit(ACM_Limited, 40);
	Coupling->SetAngularTwistLimit(ACM_Limited, 40);
	Coupling->SetDisableCollision(true);
	Coupling->SetConstrainedComponents(Chassis, NAME_None, Pulled->Chassis, NAME_None);
	Trailer = Pulled;
	Pulled->Movement->TowedBy = Movement;
	Movement->Solver.Towed = Pulled->Data->Mass;
	Pulled->Movement->Wake();
	Pulled->SetLights(bLamps, Blinker);
	Movement->Wake();
	return true;
}

void AHoamatVehicle::Unhitch()
{
	if (Coupling)
	{
		Coupling->BreakConstraint();
		Coupling->DestroyComponent();
		Coupling = nullptr;
	}
	if (AHoamatVehicle* Pulled = Trailer.Get())
	{
		Pulled->Movement->TowedBy = nullptr;
		Pulled->SetLights(false);
	}
	Trailer = nullptr;
	Movement->Solver.Towed = 0;
}

AHoamatVehicle* AHoamatVehicle::GetTrailer() const
{
	return Trailer.Get();
}

FHoamatVehicleSave AHoamatVehicle::GetSave() const
{
	FHoamatVehicleSave Save;
	if (Data)
	{
		Save.Key = Data->Key;
		Save.Place = FTransform(GetActorQuat(), GetActorTransform().TransformPosition(-Data->BoxCentre));
		Save.Velocity = GetVelocity();
		Save.bHandbrake = Movement->bHandbrake;
		Save.bEngineOn = Movement->bEngineOn;
		Save.bFrontDrive = Movement->bFrontDrive;
		Save.Skin = Skin;
		Save.Damage = Wreck->State;
	}
	return Save;
}

void AHoamatVehicle::ApplySave(const FHoamatVehicleSave& Save)
{
	if (!Data)
	{
		return;
	}
	SetActorLocationAndRotation(Save.Place.TransformPosition(Data->BoxCentre), Save.Place.GetRotation(), false, nullptr, ETeleportType::ResetPhysics);
	Movement->Restart();
	Chassis->SetPhysicsLinearVelocity(Save.Velocity);
	Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Movement->bHandbrake = Save.bHandbrake;
	Movement->bEngineOn = Save.bEngineOn;
	SetFourWheelDrive(Save.bFrontDrive);
	SetSkin(Save.Skin);
	Movement->Solver.Roll(Save.Velocity.Size() / 100);
	Wreck->Apply(Save.Damage);
}

TArray<uint8> AHoamatVehicle::ToBytes(const FHoamatVehicleSave& Save)
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	FObjectAndNameAsStringProxyArchive Archive(Writer, false);
	FHoamatVehicleSave Copy = Save;
	// field names are written too, so that later versions can still read it
	FHoamatVehicleSave::StaticStruct()->SerializeTaggedProperties(Archive, reinterpret_cast<uint8*>(&Copy), FHoamatVehicleSave::StaticStruct(), nullptr);
	return Bytes;
}

bool AHoamatVehicle::FromBytes(const TArray<uint8>& Bytes, FHoamatVehicleSave& Save)
{
	if (Bytes.Num() == 0)
	{
		return false;
	}
	FMemoryReader Reader(Bytes, true);
	FObjectAndNameAsStringProxyArchive Archive(Reader, true);
	FHoamatVehicleSave::StaticStruct()->SerializeTaggedProperties(Archive, reinterpret_cast<uint8*>(&Save), FHoamatVehicleSave::StaticStruct(), nullptr);
	return !Archive.IsError();
}
