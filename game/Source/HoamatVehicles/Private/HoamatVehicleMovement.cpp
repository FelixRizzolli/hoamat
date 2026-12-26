#include "HoamatVehicleMovement.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HoamatSurface.h"
#include "HoamatVehicleSetup.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsSettings.h"

using namespace HoamatDrive;

namespace
{
	constexpr double WaterDensity = 1000;
	constexpr float FloodSeconds = 45;       // until a car below water is full
	constexpr float DrainSeconds = 60;
	/** A standing vehicle sleeps after this time and looks for its ground this often, seconds */
	constexpr float SleepAfter = 1;
	constexpr float LookAgain = 0.5f;
	/** Holding the brake this long at standstill drives backwards */
	constexpr float BackAfter = 0.15f;
	/** Where the three rays of a wheel stand, part of its radius */
	constexpr double Rays[] = { 0, 0.6, -0.6 };

	double CostSeconds = 0;
	int32 CostCount = 0;
	FAutoConsoleCommand CostCommand(TEXT("Hoamat.VehicleCost"), TEXT("Logs the mean time of one vehicle and frame since the last call"),
		FConsoleCommandDelegate::CreateLambda([]
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT vehicle cost: %.1f us, %d vehicle frames"), CostCount ? CostSeconds / CostCount * 1e6 : 0, CostCount);
			CostSeconds = 0;
			CostCount = 0;
		}));

	struct FCostScope
	{
		const double Start = FPlatformTime::Seconds();
		~FCostScope()
		{
			CostSeconds += FPlatformTime::Seconds() - Start;
			++CostCount;
		}
	};
}

UHoamatVehicleMovement::UHoamatVehicleMovement()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UHoamatVehicleMovement::SetUp(UPrimitiveComponent* InChassis, const UHoamatVehicleData* InData)
{
	Chassis = InChassis;
	Data = InData;
	Solver.Setup = MakeSetup(*Data);
	Solver.Reset();
	bFrontDrive = !Data->bPartTimeFourWheel;
	const int32 Num = Solver.Setup.NumWheels();
	Contacts.SetNum(Num);
	Surfaces.Init(EHoamatSurface::Asphalt, Num);
	TravelSpeeds.Init(0, Num);

	// The engine needs mass and shape of the mass for crashes. It works them out for an even box and
	// scales them, so give the difference.
	FBodyInstance& Body = Chassis->BodyInstance;
	Body.SetMassOverride(Data->Mass, true);
	Body.COMNudge = Data->CentreOfMass - Data->BoxCentre;
	const auto Even = [](double A, double B) { return (A * A + B * B) / 12; };
	const FVector Box = Data->BoxSize;
	const FVector Gyration = Data->Gyration;
	Body.InertiaTensorScale = FVector(Gyration.X * Gyration.X / Even(Box.Y, Box.Z),
		Gyration.Y * Gyration.Y / Even(Box.X, Box.Z), Gyration.Z * Gyration.Z / Even(Box.X, Box.Y));
	Chassis->SetEnableGravity(false);    // the solver adds it
	Chassis->SetLinearDamping(0);
	Chassis->SetAngularDamping(0);
}

void UHoamatVehicleMovement::Restart()
{
	const bool bRunning = Solver.State.bRunning;
	Solver.Reset();
	Solver.State.bRunning = bRunning || bEngineOn;
	Throttle = Brake = Steering = 0;
	bBackwards = false;
	BackTime = 0;
	LastVelocity = FVector::ZeroVector;
	Wake();
}

void UHoamatVehicleMovement::Wake()
{
	StillTime = 0;
	bResting = false;
	if (Chassis)
	{
		Chassis->WakeRigidBody();
	}
}

FControls UHoamatVehicleMovement::ReadPedals(float DeltaTime)
{
	FControls Controls;
	const bool bFactory = Aids.bFactoryAids;
	Controls.bABS = Aids.bABS || (bFactory && Data->bHasABS);
	Controls.bTraction = Aids.bTractionControl || (bFactory && Data->bHasTractionControl);
	Controls.bHold = Aids.bHillHold;
	Controls.bLockFront = bLockFront;
	Controls.bLockRear = bLockRear;
	Controls.bLockCentre = bLockCentre || (Data->bPartTimeFourWheel && bFrontDrive);
	Controls.bFrontDrive = bFrontDrive;
	Controls.bRider = bHasRider;
	Controls.bEngine = bEngineOn;

	if (const UHoamatVehicleMovement* Front = TowedBy.Get())
	{
		// no foot of its own on the brake, or the pulling vehicle would have to tear it loose
		Controls.bHold = Front->bResting;
		Controls.Brake = Front->Solver.State.BrakePressure;
		Controls.Handbrake = Front->bHandbrake || (Front->bAi && Front->Ai.bHandbrake) ? 1 : 0;
		return Controls;
	}

	if (bAi)
	{
		Controls.Throttle = Ai.Throttle;
		Controls.Brake = Ai.Brake;
		Controls.Handbrake = Ai.bHandbrake || bHandbrake ? 1 : 0;
		Controls.Steer = FMath::DegreesToRadians(double(Ai.SteerAngle));
		Controls.bSteerAngle = true;
		Controls.Direction = Ai.bReverse ? -1 : 1;
		return Controls;
	}

	Controls.Handbrake = bHandbrake ? 1 : 0;
	Controls.Steer = Steering;
	Controls.Throttle = Throttle;
	Controls.Brake = Brake;
	if (!Aids.bAutoGears && Data->Gearbox == EHoamatGearbox::Manual)
	{
		Controls.bAutoShift = false;
		Controls.Gear = ManualGear;
		Controls.Clutch = Aids.bAutoClutch ? -1 : Clutch;
		return Controls;
	}

	// holding the brake at standstill drives backwards, then the pedals change their roles
	const double Speed = Solver.State.ForwardSpeed;
	if (!bBackwards)
	{
		BackTime = Brake > 0.05f && Throttle < 0.05f && FMath::Abs(Speed) < 0.4 ? BackTime + DeltaTime : 0;
		bBackwards = BackTime > BackAfter;
	}
	else if (Throttle > 0.05f && Speed > -0.4)
	{
		bBackwards = false;
		BackTime = 0;
	}
	if (bBackwards)
	{
		Controls.Direction = -1;
		Controls.Throttle = Brake;
		Controls.Brake = Throttle;
	}
	return Controls;
}

bool UHoamatVehicleMovement::FeelGround(int32 Wheel, const FBody& Body, float DeltaTime, FContact& Contact)
{
	Contact.bHit = false;
	if (Solver.Damage[Wheel].bLost)
	{
		return false;
	}
	bool bRight = false;
	const FAxle& Axle = Solver.Setup.Axles[Solver.AxleOf(Wheel, bRight)];
	const double Radius = Solver.Radius(Wheel);
	const double Droop = Axle.Load / Axle.Spring;
	const FVector Up = Body.Rotation.RotateVector(FVector::UpVector);
	const double Turn = Solver.State.Wheels[Wheel].Steer;
	const FVector Ahead = Body.Rotation.RotateVector(FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0));
	const FVector Hub = Body.Position + Body.Rotation.RotateVector(Solver.Hub(Wheel));

	FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatWheel), true, GetOwner());
	Query.bReturnPhysicalMaterial = true;
	Query.bReturnFaceIndex = true;
	const FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
	const ECollisionChannel Channel = Chassis->GetCollisionObjectType();

	double Best = -1e9;
	FHitResult BestHit;
	for (const double Ray : Rays)
	{
		const double Off = Ray * Radius;
		const double Depth = FMath::Sqrt(Radius * Radius - Off * Off);
		// a wall higher than the hub is for the chassis
		const FVector From = Hub + Ahead * Off + Up * FMath::Min(Axle.Bump, 0.25 * Radius);
		const FVector To = Hub + Ahead * Off - Up * (Depth + Droop + 0.03);
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, From * 100, To * 100, Channel, Query, Response) || Hit.bStartPenetrating)
		{
			continue;
		}
		const double Slope = FVector::DotProduct(Hit.ImpactNormal, Up);
		if (Slope < 0.3)
		{
			continue;
		}
		// how far the spring must be pressed for the wheel to touch this point
		const double Height = FVector::DotProduct(Hit.ImpactPoint / 100 - Hub, Up);
		const double Travel = Ray == 0 ? Height + Radius / Slope : Height + Depth;
		if (Travel > Best + 0.002)
		{
			Best = Travel;
			BestHit = Hit;
			Contact.Point = Hit.ImpactPoint / 100;
			Contact.Normal = Hit.ImpactNormal;
			if (Ray != 0)
			{
				// an edge: the force goes through the hub
				const FVector Centre = Hub + Up * Travel;
				Contact.Normal = (Centre - Contact.Point).GetSafeNormal();
			}
			Contact.bHit = true;
		}
	}
	if (!Contact.bHit)
	{
		return false;
	}

	FHoamatGrip Grip;
	if (UHoamatGround* Ground = GetWorld()->GetSubsystem<UHoamatGround>())
	{
		Grip = Ground->GripAt(BestHit);
	}
	const FHoamatAxle& Look = Data->Axles[Solver.AxleOf(Wheel, bRight)];
	Contact.Ground.Grip = Grip.Grip * FMath::Lerp(1.f, Look.LooseGrip, Grip.Loose);
	Contact.Ground.Slide = Grip.Slide;
	Contact.Ground.Slip = Grip.Slip;
	Contact.Ground.Rolling = Grip.Rolling;
	Surfaces[Wheel] = Grip.Surface;
	return true;
}

void UHoamatVehicleMovement::Swim(float DeltaTime)
{
	const UHoamatGround* Ground = GetWorld()->GetSubsystem<UHoamatGround>();
	const FTransform Place = Chassis->GetComponentTransform();
	FHoamatWater Water;
	const float Reach = Data->BoxSize.GetMax() / 2;
	Submerged = 0;
	if (!Ground || !Ground->FindWater(Place.GetLocation(), Water) || Place.GetLocation().Z - Reach > Water.Height)
	{
		Flood = FMath::Max(0.f, Flood - DeltaTime / DrainSeconds);
		Drowning = 0;
		return;
	}
	const auto Below = [&Water](double Z, double Height) { return FMath::Clamp((Water.Height - Z) / Height + .5, 0.0, 1.0); };
	// a car is a leaky box, a scooter or an open trailer is not even that
	const FVector Size = Data->BoxSize / 100;
	const double Tight = Data->MaxLean > 0 || Data->Kind == TEXT("trailer") ? 0 : .5 * (1 - Flood);
	const double Lift = WaterDensity * Size.X * Size.Y * Size.Z * Tight + Data->Mass * .17;
	const FVector Areas(Size.Y * Size.Z, Size.X * Size.Z, Size.X * Size.Y);
	const FQuat Turn = Place.GetRotation();
	for (int32 i = 0; i < 8; ++i)
	{
		const FVector Corner((i & 1) ? .25 : -.25, (i & 2) ? .25 : -.25, (i & 4) ? .25 : -.25);
		const FVector At = Place.TransformPosition(Corner * Data->BoxSize);
		const double Part = Below(At.Z, FMath::Max(.5 * Data->BoxSize.Z, 10.f)) / 8;
		if (Part <= 0)
		{
			continue;
		}
		Submerged += Part;
		const FVector Drift = Turn.UnrotateVector(Water.Flow - Chassis->GetPhysicsLinearVelocityAtPoint(At)) / 100;
		FVector Push;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			// slim from the front, broad from the side. Never more than it takes to swim along.
			const double Drag = .5 * WaterDensity * (Axis == 0 ? .7 : 1.1) * Areas[Axis] * (FMath::Abs(Drift[Axis]) + .4) * Part * DeltaTime;
			Push[Axis] = Drift[Axis] * FMath::Min(Drag, .5 * Data->Mass / 8);
		}
		const FVector Impulse = Turn.RotateVector(Push) + FVector(0, 0, Lift * Gravity * Part * DeltaTime);
		Chassis->AddImpulseAtLocation(Impulse * 100, At);
	}
	Flood = FMath::Min(1.f, Flood + DeltaTime * Submerged / FloodSeconds);
	const FVector Engine = Data->EnginePlace.IsZero() ? FVector(.38f * Data->BoxSize.X, 0, .1f * Data->BoxSize.Z) : Data->EnginePlace - Data->BoxCentre;
	Drowning = Place.TransformPosition(Engine).Z < Water.Height ? Drowning + DeltaTime : 0;
	if (Submerged > .5f && Data->MaxLean > 0)
	{
		Solver.State.bDown = true;
	}
}

bool UHoamatVehicleMovement::MayRest(const FBody& Body, const FControls& Controls) const
{
	if (Controls.Throttle > 0.01 || Controls.Brake > 0.01 || !Controls.bHold || Solver.State.bDown || (Submerged > 0 && Flood < 1)
		|| Body.Velocity.Size() > 0.03 || Body.Spin.Size() > 0.03 || FMath::Abs(Solver.State.SteerAngle) > 0.01 || FMath::Abs(Controls.Steer) > 0.01)
	{
		return false;
	}
	return WheelsOnGround() == Solver.Setup.NumWheels();
}

void UHoamatVehicleMovement::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (!Data || !Chassis || !Chassis->IsSimulatingPhysics() || DeltaTime <= 0)
	{
		return;
	}
	const FCostScope Cost;
	// the physics engine cuts long frames the same way
	const float Delta = FMath::Min(DeltaTime, UPhysicsSettings::Get()->MaxPhysicsDeltaTime);
	const FControls Controls = ReadPedals(Delta);

	if (bResting)
	{
		RestTime += DeltaTime;
		const bool bPedals = Controls.Throttle > 0.01 || Controls.Brake > 0.01 || FMath::Abs(Controls.Steer) > 0.01 || !Controls.bHold;
		if (!bPedals && !Chassis->RigidBodyIsAwake() && RestTime < LookAgain)
		{
			return;
		}
	}

	FBody Body;
	Body.Position = Chassis->GetCenterOfMass() / 100;
	Body.Rotation = Chassis->GetComponentQuat();
	Body.Velocity = Chassis->GetPhysicsLinearVelocity() / 100;
	Body.Spin = Chassis->GetPhysicsAngularVelocityInRadians();

	// feel the ground where the vehicle will be in the middle of the frame
	FBody Middle = Body;
	Middle.Position += Body.Velocity * (Delta / 2);
	const FVector Half = Body.Spin * (Delta / 4);
	Middle.Rotation = FQuat(Half.X, Half.Y, Half.Z, 1) * Body.Rotation;
	Middle.Rotation.Normalize();
	const int32 Num = Contacts.Num();
	int32 Found = 0;
	for (int32 i = 0; i < Num; ++i)
	{
		Found += FeelGround(i, Middle, Delta, Contacts[i]) ? 1 : 0;
	}
	if (bResting)
	{
		RestTime = 0;
		if (Found == Num && !Chassis->RigidBodyIsAwake() && Controls.Throttle <= 0.01 && Controls.Brake <= 0.01 && FMath::Abs(Controls.Steer) <= 0.01)
		{
			return;    // the ground is still there
		}
		Wake();
	}

	const FVector Before = Body.Velocity;
	const FVector SpinBefore = Body.Spin;
	TArray<double, TInlineAllocator<MaxWheels>> Travels;
	for (int32 i = 0; i < Num; ++i)
	{
		Travels.Add(Solver.State.Wheels[i].Travel);
	}

	Solver.Step(Body, Contacts, Controls, Delta);

	for (int32 i = 0; i < Num; ++i)
	{
		TravelSpeeds[i] = (Solver.State.Wheels[i].Travel - Travels[i]) / Delta;
	}
	Chassis->AddImpulse((Body.Velocity - Before) * 100, NAME_None, true);
	Chassis->AddAngularImpulseInRadians(Body.Spin - SpinBefore, NAME_None, true);

	Swim(Delta);

	// what the driver feels, crashes included
	const FVector Real = (Before - LastVelocity) / Delta + FVector(0, 0, Gravity);
	LastVelocity = Before;
	Felt = FMath::Lerp(Felt, Chassis->GetComponentQuat().UnrotateVector(Real) / Gravity, FMath::Min(Delta * 15, 1.f));

	StillTime = MayRest(Body, Controls) ? StillTime + Delta : 0;
	if (StillTime > SleepAfter)
	{
		Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Chassis->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
		Chassis->PutRigidBodyToSleep();
		LastVelocity = FVector::ZeroVector;
		bResting = true;
		RestTime = 0;
	}
}

int32 UHoamatVehicleMovement::WheelsOnGround() const
{
	int32 Count = 0;
	for (int32 i = 0; i < Contacts.Num(); ++i)
	{
		Count += Solver.State.Wheels[i].bContact ? 1 : 0;
	}
	return Count;
}

FVector UHoamatVehicleMovement::HubPosition(int32 Wheel) const
{
	return Data->CentreOfMass + (Solver.Hub(Wheel) + FVector(0, 0, Solver.State.Wheels[Wheel].Travel)) * 100;
}

void UHoamatVehicleMovement::FillTelemetry(FHoamatVehicleTelemetry& Out) const
{
	const FState& State = Solver.State;
	Out.SpeedKmh = State.ForwardSpeed * 3.6;
	Out.Acceleration = Felt;
	Out.RPM = Solver.Rpm();
	Out.IdleRPM = Data->IdleRPM;
	Out.MaxRPM = Data->MaxRPM;
	Out.Load = State.Load;
	Out.Torque = State.EngineTorque;
	Out.Boost = State.Boost;
	Out.bRunning = bEngineOn && State.bRunning && Data->TorqueCurve.Num() > 0;
	Out.bLimiter = State.bLimiter;
	Out.Gear = State.ShiftTimer > 0 ? State.NextGear : State.Gear;
	Out.bShifting = State.ShiftTimer > 0 || State.SinceShift < Data->ShiftTime / 2;
	Out.bAutomatic = Data->Gearbox != EHoamatGearbox::Manual;
	Out.Throttle = bAi ? Ai.Throttle : bBackwards ? Brake : Throttle;
	Out.Brake = bAi ? Ai.Brake : bBackwards ? Throttle : Brake;
	Out.bHandbrake = bHandbrake || (bAi && Ai.bHandbrake);
	Out.SteerAngle = FMath::RadiansToDegrees(State.SteerAngle);
	Out.Lean = Data->MaxLean > 0 ? FMath::RadiansToDegrees(State.Lean) : 0;
	Out.bTractionControl = State.TractionScale < 0.95;
	Out.bABS = false;
	Out.Submerged = Submerged;
	Out.Wheels.SetNum(Contacts.Num());
	for (int32 i = 0; i < Contacts.Num(); ++i)
	{
		const FWheel& Wheel = State.Wheels[i];
		FHoamatWheelTelemetry& To = Out.Wheels[i];
		To.bContact = Wheel.bContact;
		To.Contact = Contacts[i].Point * 100;
		To.Normal = Contacts[i].Normal;
		To.Surface = Surfaces[i];
		To.Slip = Wheel.Slip;
		To.SlipAngle = FMath::RadiansToDegrees(FMath::Atan(Wheel.SlipAngle));
		To.Sliding = Wheel.Sliding;
		To.SlideSpeed = Wheel.SlideSpeed;
		To.RollSpeed = Wheel.Omega * Solver.Radius(i);
		To.Load = Wheel.Load;
		To.Travel = Wheel.Travel * 100;
		To.TravelSpeed = bResting ? 0 : TravelSpeeds[i] * 100;
		To.Air = Solver.Damage[i].Air;
		To.bABS = Wheel.bABS;
		Out.bABS |= Wheel.bABS;
	}
}
