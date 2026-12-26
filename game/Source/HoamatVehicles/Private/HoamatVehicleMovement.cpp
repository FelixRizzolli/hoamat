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
	/** Where a wheel feels the ground, in parts of its radius before and behind the hub, from back to front */
	constexpr double Rays[] = { -0.95, -0.5, 0, 0.5, 0.95 };
	/** Steeper than that between two rays is an edge, and its place is looked for in so many halvings */
	constexpr double EdgeSlope = 0.7;
	constexpr int32 EdgeSteps = 4;
	/** The cheap way without edges and walls */
	constexpr double FewRays[] = { -0.6, 0, 0.6 };
	int32 WheelRays = 5;
	FAutoConsoleVariableRef WheelRaysVariable(TEXT("Hoamat.WheelRays"), WheelRays, TEXT("5: wheels feel edges and walls, 3: the cheap way, kerbs of every height feel alike"));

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
	Evens.Init(0, Num);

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

bool UHoamatVehicleMovement::FeelGround(int32 Wheel, const FBody& Body, float DeltaTime, FContact& Contact, bool bMiddleOnly)
{
	const bool bBefore = Contact.bHit;
	const FVector PointBefore = Contact.Point;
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

	struct FProbe
	{
		double Off = 0;
		double Height = -1e9;
		double Slope = 1;
		bool bHit = false;
		FHitResult Hit;
	};
	const auto Probe = [&](double Off)
	{
		FProbe Out;
		Out.Off = Off;
		const double Depth = FMath::Sqrt(Radius * Radius - Off * Off);
		// a wall higher than the hub is for the chassis
		const FVector From = Hub + Ahead * Off + Up * FMath::Min(Axle.Bump, 0.25 * Radius);
		const FVector To = Hub + Ahead * Off - Up * (Depth + Droop + 0.03);
		if (GetWorld()->LineTraceSingleByChannel(Out.Hit, From * 100, To * 100, Channel, Query, Response) && !Out.Hit.bStartPenetrating)
		{
			Out.Slope = FVector::DotProduct(Out.Hit.ImpactNormal, Up);
			if (Out.Slope >= 0.3)
			{
				Out.bHit = true;
				Out.Height = FVector::DotProduct(Out.Hit.ImpactPoint / 100 - Hub, Up);
			}
		}
		return Out;
	};

	double Best = -1e9;
	FHitResult BestHit;
	const auto Use = [&](const FProbe& One)
	{
		if (!One.bHit)
		{
			return;
		}
		// how far the spring must be pressed for the wheel to touch this point
		const double Travel = One.Height + (One.Off == 0 ? Radius / One.Slope : FMath::Sqrt(Radius * Radius - One.Off * One.Off));
		if (Travel > Best + 0.002)
		{
			Best = Travel;
			BestHit = One.Hit;
			Contact.Point = One.Hit.ImpactPoint / 100;
			// beside the middle it is an edge: the force goes through the hub
			Contact.Normal = One.Off == 0 ? FVector(One.Hit.ImpactNormal) : (Hub + Up * Travel - Contact.Point).GetSafeNormal();
			Contact.bHit = true;
		}
	};

	constexpr int32 MaxRays = UE_ARRAY_COUNT(Rays);
	const bool bEdges = WheelRays >= MaxRays;
	const TConstArrayView<double> Where = bEdges ? MakeArrayView(Rays) : MakeArrayView(FewRays);
	const int32 NumRays = Where.Num(), Centre = NumRays / 2;
	// what lies behind the wheel has just been felt in front of it
	const int32 First = bMiddleOnly ? Centre : bEdges && Solver.State.ForwardSpeed > 2 ? 1 : 0;
	const int32 End = bMiddleOnly ? Centre + 1 : bEdges && Solver.State.ForwardSpeed < -2 ? NumRays - 1 : NumRays;
	const double Travel = Solver.State.Wheels[Wheel].Travel;
	FProbe Probes[MaxRays];
	// The middle and the ends first. The rays between them are only needed near something uneven, which the end in front feels first
	Probes[Centre] = Probe(0);
	double& Even = Evens[Wheel];
	bool bInner = true;
	if (bEdges && !bMiddleOnly)
	{
		// on even ground the ends reach nothing: the wheel is round
		const auto OnPlane = [&](const FVector& Point) { return FMath::Abs(FVector::DotProduct(Point - Probes[Centre].Hit.ImpactPoint, Probes[Centre].Hit.ImpactNormal)) < 1.5; };
		bool bEven = Probes[Centre].bHit && bBefore && OnPlane(PointBefore * 100);
		for (int32 i : { 0, NumRays - 1 })
		{
			if (i >= First && i < End)
			{
				Probes[i] = Probe(Where[i] * Radius);
				bEven = bEven && !Probes[i].Hit.bStartPenetrating && (!Probes[i].Hit.bBlockingHit || OnPlane(Probes[i].Hit.ImpactPoint));
			}
		}
		// Where the box hangs above the start of the rays or the wheel stands out of it, a wall between the two is felt by neither
		const FVector Place = Solver.Hub(Wheel) + Data->CentreOfMass / 100;
		const double Way = Place.X > Data->BoxCentre.X / 100 ? 1 : -1;
		const bool bGap = Place.Z + FMath::Min(Axle.Bump, 0.25 * Radius) < (Data->BoxCentre.Z - Data->BoxSize.Z / 2) / 100 + 0.02
			|| Way * (Place.X - Data->BoxCentre.X / 100) + Radius > Data->BoxSize.X / 200;
		if (bGap && Solver.State.ForwardSpeed * Way > -0.1)
		{
			const int32 Before = Walls.Num();
			FeelWall(Hub + Up * Travel, Ahead * Way, Radius);
			bEven = bEven && Walls.Num() == Before;
		}
		Even = bEven ? Even + FMath::Abs(Solver.State.ForwardSpeed) * DeltaTime : 0;
		bInner = Even < 2 * Radius;
	}
	for (int32 i = First; i < End; ++i)
	{
		const bool bEnd = bEdges && (i == 0 || i == NumRays - 1);
		if (i != Centre && !bEnd && bInner)
		{
			Probes[i] = Probe(Where[i] * Radius);
		}
	}
	// the middle first: on a plain road it is the only one that counts
	Use(Probes[Centre]);
	for (int32 i = bInner ? First : End; i < End; ++i)
	{
		const FProbe& One = Probes[i];
		const bool bInside = One.Hit.bStartPenetrating;
		const FProbe& Inner = Probes[One.Off > 0 ? i - 1 : One.Off < 0 ? i + 1 : i];
		// an edge above the hub cannot be climbed: the wheel stands against it like against a house
		if (bEdges && One.Off != 0 && (bInside || (One.bHit && One.Height > Travel && One.Height - Inner.Height > 0.5 * Radius)))
		{
			FeelWall(Hub + Up * Travel, Ahead * FMath::Sign(One.Off), Radius);
			continue;
		}
		Use(One);
		if (!bEdges || i + 1 == End || Probes[i + 1].Hit.bStartPenetrating || Probes[i + 1].Height > Travel || (!Probes[i].bHit && !Probes[i + 1].bHit)
			|| FMath::Abs(Probes[i + 1].Height - Probes[i].Height) < EdgeSlope * (Probes[i + 1].Off - Probes[i].Off))
		{
			continue;
		}
		// a kerb between two rays: the wheel touches it where it ends, so how hard it pushes back follows from its height
		const bool bFront = Probes[i + 1].Height > Probes[i].Height;
		FProbe High = Probes[bFront ? i + 1 : i], Low = Probes[bFront ? i : i + 1];
		for (int32 Step = 0; Step < EdgeSteps; ++Step)
		{
			const FProbe Middle = Probe((High.Off + Low.Off) / 2);
			(Middle.bHit && (!Low.bHit || Middle.Height - Low.Height > High.Height - Middle.Height) ? High : Low) = Middle;
		}
		Use(High);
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

void UHoamatVehicleMovement::FeelWall(const FVector& Hub, const FVector& Way, double Radius)
{
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatWheel), true, GetOwner());
	const FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Hub * 100, (Hub + Way * Radius) * 100, Chassis->GetCollisionObjectType(), Query, Response)
		&& !Hit.bStartPenetrating && FMath::Abs(Hit.ImpactNormal.Z) < 0.3)
	{
		Walls.Add({ Hub, Hit.ImpactNormal, Radius - Hit.Distance / 100 });
	}
}

void UHoamatVehicleMovement::PushFromWalls(const FBody& Body, float DeltaTime)
{
	// the chassis takes up impulses only in the next frame, so two wheels at the same wall must count here what the other one did
	FVector Velocity = Body.Velocity, Spin = Body.Spin;
	const FVector Inertia = Chassis->GetInertiaTensor() / 10000;
	const double Mass = Chassis->GetMass();
	for (const FWall& Wall : Walls)
	{
		const FVector Arm = Wall.Hub - Chassis->GetCenterOfMass() / 100;
		const FVector Twist = Body.Rotation.UnrotateVector(FVector::CrossProduct(Arm, Wall.Normal));
		const double Give = 1 / Mass + Twist.X * Twist.X / Inertia.X + Twist.Y * Twist.Y / Inertia.Y + Twist.Z * Twist.Z / Inertia.Z;
		const double Speed = FVector::DotProduct(Velocity + FVector::CrossProduct(Spin, Arm), Wall.Normal);
		// back out of the wall slowly, not with a jump
		const double Wanted = FMath::Min(0.2 * Wall.Depth / DeltaTime, 0.5);
		if (Speed < Wanted)
		{
			const double Impulse = (Wanted - Speed) / Give;
			Chassis->AddImpulseAtLocation(Wall.Normal * Impulse * 100, Wall.Hub * 100);
			Velocity += Wall.Normal * (Impulse / Mass);
			Spin += Body.Rotation.RotateVector(Twist * Impulse / Inertia);
		}
	}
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
	// nothing floats higher than with the water half up its doors
	const double Lift = FMath::Min(WaterDensity * Size.X * Size.Y * Size.Z * Tight, 2 * Data->Mass * (1 - Flood)) + Data->Mass * .17;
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
	Walls.Reset();
	if (bResting && Controls.Throttle <= 0.01 && Controls.Brake <= 0.01 && FMath::Abs(Controls.Steer) <= 0.01 && !Chassis->RigidBodyIsAwake())
	{
		// is the ground still there? One ray per wheel tells that, except for a wheel on an edge
		bool bAll = true;
		for (int32 i = 0; i < Num && bAll; ++i)
		{
			bAll = FeelGround(i, Middle, Delta, Contacts[i], true) || FeelGround(i, Middle, Delta, Contacts[i]);
		}
		if (bAll)
		{
			RestTime = 0;
			return;
		}
	}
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

	// A tyre that runs against a high edge is pressed in deep within one frame. It must not throw the vehicle back like a spring
	for (const FContact& Contact : Contacts)
	{
		if (Contact.bHit && Contact.Normal.Z < 0.7)
		{
			const FVector Back = Contact.Normal.GetSafeNormal2D();
			const double Came = FVector::DotProduct(Before, Back), Goes = FVector::DotProduct(Body.Velocity, Back);
			const double Most = FMath::Max3(0.3, -0.2 * Came, Came + 5 * Delta);
			if (Goes > Most)
			{
				Body.Velocity -= Back * (Goes - Most);
			}
		}
	}

	for (int32 i = 0; i < Num; ++i)
	{
		TravelSpeeds[i] = (Solver.State.Wheels[i].Travel - Travels[i]) / Delta;
	}
	Chassis->AddImpulse((Body.Velocity - Before) * 100, NAME_None, true);
	Chassis->AddAngularImpulseInRadians(Body.Spin - SpinBefore, NAME_None, true);

	PushFromWalls(Body, Delta);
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
