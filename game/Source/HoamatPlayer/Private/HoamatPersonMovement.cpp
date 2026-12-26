#include "HoamatPersonMovement.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PhysicsVolume.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	constexpr float ProbeAhead = 25;
	constexpr float SafeSlope = 0.85f;
	constexpr float LoseGrip = 0.2f;	// seconds on too steep ground until the feet slip
	const FName MeasuredBed(TEXT("MeasuredBed"));

	/** 0 before From, 1 after To, smooth between */
	float Part(float Alpha, float From, float To)
	{
		return FMath::SmoothStep(0.f, 1.f, FMath::Clamp((Alpha - From) / (To - From), 0.f, 1.f));
	}
}

FHoamatGroundQuery& UHoamatPersonMovement::GroundQuery()
{
	static FHoamatGroundQuery Query;
	return Query;
}

UHoamatPersonMovement::UHoamatPersonMovement()
{
	Settings = &FHoamatPlayerSettings::Get();
	const FHoamatMoveSettings& Move = Settings->Move;

	GravityScale = 1;
	bOrientRotationToMovement = true;
	bUseSeparateBrakingFriction = true;
	BrakingFriction = 0;
	GroundFriction = Move.TurnGrip;
	MaxStepHeight = Move.StepHeight;
	SetWalkableFloorAngle(Move.SteepestGround);
	// the speed is meant along the slope, as legs feel it
	bMaintainHorizontalGroundVelocity = false;
	JumpZVelocity = Move.JumpSpeed;
	AirControl = Move.AirControl;
	AirControlBoostMultiplier = 1;
	FallingLateralFriction = 0;
	BrakingDecelerationFalling = 0;
	NavAgentProps.bCanCrouch = true;
	bCanWalkOffLedgesWhenCrouching = true;
	SetCrouchedHalfHeight(Move.CrouchHeight / 2);
	PerchRadiusThreshold = 12;
	bRunPhysicsWithNoController = true;

	// a person pushes with a limited force, whatever stands in the way (1 N = 100 kg cm/s2)
	bEnablePhysicsInteraction = true;
	bPushForceScaledToMass = false;
	bTouchForceScaledToMass = false;
	bScalePushForceToVelocity = true;
	PushForceFactor = Move.PushForce * 100;
	// the engine multiplies the push on a resting body by 30
	InitialPushForceFactor = PushForceFactor / 30;
	bPushForceUsingZOffset = false;
	TouchForceFactor = 0;
	RepulsionForce = 0;
	StandingDownwardForceScale = 1;
}

const FHoamatGroundKind* UHoamatPersonMovement::KindOf(const FHitResult& Hit) const
{
	TArray<FString, TInlineAllocator<4>> Names;
	if (const UPhysicalMaterial* Material = Hit.PhysMaterial.Get())
	{
		Names.Add(Material->GetName());
	}
	if (const UPrimitiveComponent* Component = Hit.GetComponent())
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Component);
		if (Mesh && Mesh->GetStaticMesh())
		{
			Names.Add(Mesh->GetStaticMesh()->GetName());
		}
		Names.Add(Component->GetName());
		Names.Add(Component->GetClass()->GetName());
	}
	for (const FString& Name : Names)
	{
		for (const FHoamatGroundKind& Kind : Settings->Ground)
		{
			if (Kind.Names.ContainsByPredicate([&Name](const FString& Start) { return Name.StartsWith(Start); }))
			{
				return &Kind;
			}
		}
	}
	return Settings->Ground.Num() ? &Settings->Ground[0] : nullptr;
}

float UHoamatPersonMovement::WaterAt(const FVector& Point, UPrimitiveComponent** Surface) const
{
	const FVector Top = Point + FVector(0, 0, 220);
	const FVector Bottom = Point - FVector(0, 0, 600);
	FCollisionQueryParams Query(NAME_None, true, CharacterOwner);
	Query.bReturnPhysicalMaterial = true;
	const FHoamatGroundKind* Water = nullptr;
	const UPrimitiveComponent* WaterMesh = nullptr;
	float WaterZ = 0;
	float BedZ = Bottom.Z;
	// the surface of the water comes first, the ground below it second
	for (int32 Try = 0; Try < 3; ++Try)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Top, Bottom, ECC_Visibility, Query))
		{
			break;
		}
		const FHoamatGroundKind* Kind = KindOf(Hit);
		if (!Kind || !Kind->bWater)
		{
			BedZ = Hit.ImpactPoint.Z;
			break;
		}
		if (!Water)
		{
			Water = Kind;
			WaterZ = Hit.ImpactPoint.Z;
			WaterMesh = Hit.GetComponent();
			if (Surface)
			{
				*Surface = Hit.GetComponent();
			}
		}
		Query.AddIgnoredComponent(Hit.GetComponent());
	}
	if (Water)
	{
		const float Measured = WaterZ - BedZ;
		return WaterMesh->ComponentHasTag(MeasuredBed) ? Measured : FMath::Max(Measured, Water->AssumedDepth);
	}
	if (const APhysicsVolume* Volume = GetPhysicsVolume(); Volume && Volume->bWaterVolume)
	{
		return FMath::Max(0.f, Volume->GetComponentsBoundingBox().Max.Z - BedZ);
	}
	return 0;
}

void UHoamatPersonMovement::ReadGround(float DeltaSeconds)
{
	Ground = FHoamatGround();
	Slope = 0;
	const FVector Feet = GetActorFeetLocation();
	UPrimitiveComponent* Surface = nullptr;
	WaterDepth = WaterAt(Feet, &Surface);
	if (Surface && UpdatedPrimitive)
	{
		// water carries nobody
		UpdatedPrimitive->IgnoreComponentWhenMoving(Surface, true);
	}
	if (!IsMovingOnGround() || !CurrentFloor.IsWalkableFloor())
	{
		return;
	}
	FCollisionQueryParams Query(NAME_None, true, CharacterOwner);
	FCollisionResponseParams Response;
	UpdatedPrimitive->InitSweepCollisionParams(Query, Response);
	Query.bTraceComplex = true;
	Query.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	const FVector From = Feet + FVector(0, 0, 30);
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 90), UpdatedPrimitive->GetCollisionObjectType(), Query, Response))
	{
		if (const FHoamatGroundKind* Kind = KindOf(Hit))
		{
			Ground.Kind = Kind->Id;
		}
	}
	GroundQuery().ExecuteIfBound(GetWorld(), Feet, Ground);

	const FVector Normal = CurrentFloor.HitResult.ImpactNormal;
	Slope = Normal.Z > 0.1f ? -(Velocity.GetSafeNormal2D() | Normal) / Normal.Z : 0;

	const bool bSafe = !bSliding && WaterDepth < 5 && Normal.Z > SafeSlope;
	DryTime = bSafe ? DryTime + DeltaSeconds : 0;
	if (DryTime > 0.5f || (bSafe && LastDry.IsZero()))
	{
		LastDry = Feet;
		DryTime = 0;
	}
}

float UHoamatPersonMovement::HoldOf(const FHoamatGroundKind& Kind) const
{
	return FMath::Lerp(Kind.HoldDry, Kind.HoldWet, FMath::Clamp(Ground.Wetness, 0.f, 1.f));
}

void UHoamatPersonMovement::StopMovementImmediately()
{
	Super::StopMovementImmediately();
	bSliding = false;
	SteepTime = 0;
}

void UHoamatPersonMovement::UpdateSlide(float DeltaSeconds)
{
	const FHoamatGroundKind* Kind = Settings->FindGround(Ground.Kind);
	if (!Kind || !IsMovingOnGround() || !CurrentFloor.IsWalkableFloor())
	{
		bSliding = false;
		SteepTime = 0;
		return;
	}
	// the middle of the capsule can touch an edge; only a real slope counts
	const FVector Normal = CurrentFloor.HitResult.ImpactNormal;
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp<float>(Normal.Z, 0, 1)));
	const float Hold = HoldOf(*Kind);
	// one steep bump in a meadow is a foothold, not a slide
	SteepTime = Angle > Hold ? SteepTime + DeltaSeconds : 0;
	bSliding = bSliding ? Angle > Hold || (Velocity.Size() > 60 && Angle > 12) : SteepTime > LoseGrip;
}

void UHoamatPersonMovement::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	StaggerTime = FMath::Max(0.f, StaggerTime - DeltaSeconds);
	bStoppedByWater = false;
	if (MovementMode != MOVE_None && !IsClimbing())
	{
		ReadGround(DeltaSeconds);
		UpdateSlide(DeltaSeconds);
		if (bSliding)
		{
			bWantsToCrouch = false;
		}
		if (WaterDepth > Settings->Move.RescueDepth)
		{
			OnRescue.Broadcast();
		}
	}
	else
	{
		bSliding = false;
		SteepTime = 0;
	}

	const float Fast = FMath::Clamp<float>(Velocity.Size2D() / Settings->Move.Sprint, 0, 1);
	RotationRate.Yaw = FMath::Lerp(Settings->Move.TurnSlow, Settings->Move.TurnFast, Fast);
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}

float UHoamatPersonMovement::GetMaxSpeed() const
{
	const FHoamatMoveSettings& Move = Settings->Move;
	if (MovementMode == MOVE_Falling)
	{
		return Move.Sprint;
	}
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking)
	{
		return Super::GetMaxSpeed();
	}
	float Speed = IsCrouching() ? Move.Crouch : Gait == EHoamatGait::Walk ? Move.Walk : Gait == EHoamatGait::Jog ? Move.Jog : Move.Sprint;

	// Tobler's hiking function: fastest slightly downhill, slower both ways from there
	Speed *= FMath::Min(1.05f, FMath::Exp(-Move.SlopeSlowdown * (FMath::Abs(Slope + 0.05f) - 0.05f)));
	if (const FHoamatGroundKind* Kind = Settings->FindGround(Ground.Kind))
	{
		Speed *= Kind->Speed;
	}
	Speed *= FMath::Lerp(1.f, Move.SnowSpeed, FMath::Clamp(Ground.SnowDepth / 50, 0.f, 1.f));
	Speed *= FMath::Lerp(1.f, 0.35f, FMath::Clamp(WaterDepth / Move.WadeDepth, 0.f, 1.f));
	if (!bOrientRotationToMovement && Acceleration.SizeSquared() > 1)
	{
		const double Facing = Acceleration.GetSafeNormal2D() | UpdatedComponent->GetForwardVector();
		Speed *= FMath::GetMappedRangeValueClamped(FVector2D(-0.5, 0.3), FVector2D(Move.Backwards, 1), Facing);
	}
	return Speed * SpeedScale * (StaggerTime > 0 ? 0.3f : 1.f);
}

float UHoamatPersonMovement::GetMaxAcceleration() const
{
	const FHoamatMoveSettings& Move = Settings->Move;
	const float Fast = FMath::Clamp<float>(Velocity.Size2D() / Move.Sprint, 0, 1);
	return Move.Acceleration * FMath::Lerp(1.f, Move.AccelerationAtSprint, Fast) * (1 - 0.3f * Ground.Wetness);
}

float UHoamatPersonMovement::GetMaxBrakingDeceleration() const
{
	return MovementMode == MOVE_Walking ? Settings->Move.Braking * (1 - 0.4f * Ground.Wetness) : Super::GetMaxBrakingDeceleration();
}

FRotator UHoamatPersonMovement::GetDeltaRotation(float DeltaTime) const
{
	return bSliding || IsClimbing() ? FRotator::ZeroRotator : Super::GetDeltaRotation(DeltaTime);
}

bool UHoamatPersonMovement::CanAttemptJump() const
{
	return !bSliding && StaggerTime <= 0 && WaterDepth < 40 && Super::CanAttemptJump();
}

void UHoamatPersonMovement::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (bSliding && IsMovingOnGround())
	{
		Slide(DeltaTime);
	}
	else
	{
		Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
	}
	if (IsMovingOnGround())
	{
		const FVector Dry = KeepDry(Velocity);
		bStoppedByWater |= !Dry.Equals(Velocity, 1);
		Velocity = Dry;
	}
}

void UHoamatPersonMovement::Slide(float DeltaTime)
{
	const FHoamatGroundKind* Kind = Settings->FindGround(Ground.Kind);
	const FVector Normal = CurrentFloor.HitResult.ImpactNormal;
	const float Sin = FMath::Sqrt(FMath::Max(0.f, 1 - FMath::Square<float>(Normal.Z)));
	const FVector Down = Normal.GetSafeNormal2D();
	const float Weight = FMath::Abs(GetGravityZ());
	float Friction = (Kind ? Kind->SlideFriction : 0.5f) * (1 - 0.35f * Ground.Wetness);
	if (Kind)
	{
		// where shoes would hold, the heels dig in and end the slide after some metres
		const float Hold = FMath::Tan(FMath::DegreesToRadians(HoldOf(*Kind)));
		const float Steep = Sin / FMath::Max<float>(Normal.Z, 0.1f);
		Friction = Steep < Hold ? FMath::Max(Friction, Hold * 1.05f) : Friction;
	}

	// gravity pulls down the slope, friction works against the movement
	Velocity += Down * Weight * Sin * DeltaTime;
	const float Drag = Weight * Friction * Normal.Z * DeltaTime;
	const float Speed = Velocity.Size();
	Velocity *= Speed > Drag ? (Speed - Drag) / Speed : 0;
	// only a little steering to the sides
	const FVector Side = Acceleration.GetSafeNormal2D();
	Velocity += (Side - Down * (Side | Down)) * Settings->Move.SlideSteering * DeltaTime;
	Velocity = Velocity.GetClampedToMaxSize(Settings->Move.SlideMaxSpeed);
}

FVector UHoamatPersonMovement::KeepDry(const FVector& Wanted) const
{
	const float Speed = Wanted.Size2D();
	if (Speed < 1 || !CharacterOwner)
	{
		return Wanted;
	}
	const FVector Feet = GetActorFeetLocation();
	const FVector Direction = Wanted.GetSafeNormal2D();
	const float Ahead = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius() + ProbeAhead + Speed * 0.12f;
	const float Limit = FMath::Max(Settings->Move.WadeDepth, WaterDepth);
	const auto IsDry = [&](const FVector& Way) { return WaterAt(Feet + Way * Ahead) <= Limit; };
	if (IsDry(Direction))
	{
		return Wanted;
	}
	// along the bank if that is possible
	for (const float Angle : { 25.f, 50.f, 75.f })
	{
		for (const float Side : { 1.f, -1.f })
		{
			const FVector Way = Direction.RotateAngleAxis(Angle * Side, FVector::UpVector);
			if (IsDry(Way))
			{
				return Way * Speed * FMath::Cos(FMath::DegreesToRadians(Angle));
			}
		}
	}
	return FVector::ZeroVector;
}

void UHoamatPersonMovement::Stagger(float Seconds)
{
	StaggerTime = FMath::Max(StaggerTime, Seconds);
}

FHoamatLedge UHoamatPersonMovement::FindLedge(const FVector& Direction) const
{
	FHoamatLedge Out;
	const FHoamatClimbSettings& Climb = Settings->Climb;
	const FVector From = GetActorFeetLocation();
	const FVector Ahead = Direction.GetSafeNormal2D();
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = CharacterOwner->GetDefaultHalfHeight();
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
	FCollisionQueryParams Query(NAME_None, false, CharacterOwner);
	FCollisionResponseParams Response;
	Capsule->InitSweepCollisionParams(Query, Response);
	const UWorld* World = GetWorld();
	const auto Trace = [&](FHitResult& Hit, const FVector& A, const FVector& B)
	{
		return World->LineTraceSingleByChannel(Hit, A, B, Channel, Query, Response) && !Hit.bStartPenetrating;
	};
	const auto IsFree = [&](const FVector& Feet)
	{
		const FVector Centre = Feet + FVector(0, 0, HalfHeight + 3);
		return !World->OverlapBlockingTestByChannel(Centre, FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Radius * 0.9f, HalfHeight - 1), Query, Response);
	};

	// the face of the wall, somewhere between shin and chest
	FHitResult Wall;
	bool bWall = false;
	for (float Height = Climb.LowestEdge - 4; Height < 140 && !bWall; Height += 14)
	{
		const FVector A = From + FVector(0, 0, Height);
		bWall = Trace(Wall, A, A + Ahead * (Radius + Climb.Reach)) && FMath::Abs(Wall.ImpactNormal.Z) < 0.5f;
	}
	const FVector Into = -Wall.ImpactNormal.GetSafeNormal2D();
	if (!bWall || (Into | Ahead) < 0.6f)
	{
		return Out;
	}

	// its upper side
	const FVector Face(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, From.Z);
	const FVector Inside = Face + Into * 8;
	FHitResult Top;
	if (!Trace(Top, Inside + FVector(0, 0, Climb.ClimbHeight + 25), Inside + FVector(0, 0, Climb.LowestEdge - 5)) || Top.ImpactNormal.Z < 0.75f)
	{
		return Out;
	}
	Out.Height = Top.ImpactPoint.Z - From.Z;
	if (Out.Height < Climb.LowestEdge || Out.Height > Climb.ClimbHeight)
	{
		return Out;
	}
	Out.Into = Into;
	Out.Edge = FVector(Face.X, Face.Y, Top.ImpactPoint.Z);

	// thin and low enough to swing over, with ground behind it
	for (float Depth = 25; Out.Height <= Climb.VaultHeight && Depth <= Climb.VaultDepth + 1; Depth += 17)
	{
		FHitResult Behind;
		const FVector At = Out.Edge + Into * (Depth + Radius + 12);
		if (!Trace(Behind, At + FVector(0, 0, 30), At - FVector(0, 0, Out.Height + 130)) || Behind.ImpactPoint.Z > Out.Edge.Z - 30
			|| Behind.ImpactNormal.Z < 0.7f || !IsFree(Behind.ImpactPoint) || WaterAt(Behind.ImpactPoint) > Settings->Move.WadeDepth)
		{
			continue;
		}
		// nothing may hang low over the wall
		const FVector Middle = Out.Edge + Into * Depth / 2 + FVector(0, 0, 75);
		if (!World->OverlapBlockingTestByChannel(Middle, FQuat::Identity, Channel, FCollisionShape::MakeSphere(35), Query, Response))
		{
			Out.Kind = EHoamatClimb::Vault;
			Out.Landing = Behind.ImpactPoint;
			return Out;
		}
	}

	FHitResult Stand;
	const FVector At = Out.Edge + Into * (Radius + 6);
	if (Trace(Stand, At + FVector(0, 0, 40), At - FVector(0, 0, 40)) && Stand.ImpactNormal.Z > 0.75f && IsFree(Stand.ImpactPoint))
	{
		Out.Kind = EHoamatClimb::Climb;
		Out.Landing = Stand.ImpactPoint;
	}
	return Out;
}

bool UHoamatPersonMovement::StartClimb(const FHoamatLedge& NewLedge)
{
	if (NewLedge.Kind == EHoamatClimb::None || !IsMovingOnGround() || IsCrouching() || bSliding)
	{
		return false;
	}
	const FHoamatClimbSettings& Climb = Settings->Climb;
	Ledge = NewLedge;
	ClimbStart = GetActorFeetLocation();
	ClimbTime = 0;
	const float High = FMath::Clamp((Ledge.Height - Climb.LowestEdge) / (Climb.ClimbHeight - Climb.LowestEdge), 0.f, 1.f);
	if (Ledge.Kind == EHoamatClimb::Vault)
	{
		// from a run it is quicker
		const float Fast = FMath::Clamp<float>(Velocity.Size2D() / Settings->Move.Jog, 0, 1);
		ClimbLength = Climb.VaultSeconds * FMath::Lerp(1.5f, 1.f, Fast) * FMath::Lerp(0.85f, 1.15f, High);
	}
	else
	{
		ClimbLength = FMath::Lerp(Climb.ClimbSecondsLow, Climb.ClimbSecondsHigh, High);
	}
	SetMovementMode(MOVE_Custom, 0);
	return true;
}

FVector UHoamatPersonMovement::ClimbPoint(float Alpha) const
{
	const FVector& End = Ledge.Landing;
	if (Ledge.Kind == EHoamatClimb::Vault)
	{
		// the feet pass above the edge while a hand holds on to it
		FVector Point = FMath::Lerp(ClimbStart, End, Alpha);
		const float Over = FMath::Max3(Ledge.Edge.Z - 35, ClimbStart.Z, End.Z);
		Point.Z = Alpha < 0.5f ? FMath::Lerp(ClimbStart.Z, Over, Part(Alpha, 0.05f, 0.45f)) : FMath::Lerp(Over, End.Z, FMath::Square(Part(Alpha, 0.55f, 1)));
		return Point;
	}
	// close to the wall, up, then over the edge
	const float Radius = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector Close = Ledge.Edge - Ledge.Into * (Radius + 4);
	FVector Point = FMath::Lerp(ClimbStart, Close, Part(Alpha, 0, 0.2f));
	Point = FMath::Lerp(Point, End, Part(Alpha, 0.55f, 0.95f));
	Point.Z = FMath::Lerp(ClimbStart.Z, End.Z, Part(Alpha, 0.15f, 0.8f));
	return Point;
}

void UHoamatPersonMovement::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}
	ClimbTime += DeltaTime;
	const float Alpha = GetClimbProgress();
	const float Half = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Target = ClimbPoint(Alpha) + FVector(0, 0, Half + 2);
	const FQuat Facing = FQuat::Slerp(UpdatedComponent->GetComponentQuat(), Ledge.Into.ToOrientationQuat(), FMath::Min(1.f, DeltaTime * 12));
	const FVector Before = UpdatedComponent->GetComponentLocation();
	// the way was checked before, and the body has to come closer to the wall than the capsule allows
	MoveUpdatedComponent(Target - Before, Facing, false);
	Velocity = (Target - Before) / DeltaTime;
	if (Alpha >= 1)
	{
		Velocity = Ledge.Into * (Ledge.Kind == EHoamatClimb::Vault && Acceleration.SizeSquared() > 1 ? 280 : 60);
		SetMovementMode(MOVE_Walking);
	}
}
