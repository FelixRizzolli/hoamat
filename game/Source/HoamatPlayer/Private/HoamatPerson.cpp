#include "HoamatPerson.h"

#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHands.h"
#include "HoamatHealth.h"
#include "HoamatInteractable.h"
#include "HoamatInteractor.h"
#include "HoamatPersonAnim.h"
#include "HoamatPersonBody.h"
#include "HoamatPersonCamera.h"
#include "HoamatPoser.h"
#include "HoamatRider.h"
#include "PhysicsEngine/PhysicsAsset.h"

namespace
{
	constexpr float CapsuleRadius = 28;
	constexpr float CapsuleHalfHeight = 90;
	constexpr float FloorGap = 2;	// the engine keeps capsules this far above the floor
	constexpr float VehicleSearch = 350;
	constexpr float RestSpeed = 25;
	const FName PelvisBone(TEXT("pelvis"));
	const FName ChestBone(TEXT("spine_03"));
	const FName HeadBone(TEXT("head"));
}

AHoamatPerson::AHoamatPerson(FVTableHelper& Helper) : Super(Helper)
{
}

AHoamatPerson::~AHoamatPerson() = default;

AHoamatPerson::AHoamatPerson(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UHoamatPersonMovement>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	PersonMovement = CastChecked<UHoamatPersonMovement>(GetCharacterMovement());

	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->InitCapsuleSize(CapsuleRadius, CapsuleHalfHeight);
	// Only for movement tests. As a physical body the capsule would stop a car like a wall; what vehicles
	// do to a person is decided in UpdateVehicles.
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	USkeletalMeshComponent* Shape = GetMesh();
	Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shape->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Shape->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Shape->BoundsScale = 1.5f;

	bUseControllerRotationYaw = false;

	Camera = CreateDefaultSubobject<UHoamatPersonCamera>(TEXT("Camera"));
	Camera->SetupAttachment(Capsule);
	Rider = CreateDefaultSubobject<UHoamatRider>(TEXT("Rider"));
	Interactor = CreateDefaultSubobject<UHoamatInteractor>(TEXT("Interactor"));
	Health = CreateDefaultSubobject<UHoamatHealth>(TEXT("Health"));
	Hands = CreateDefaultSubobject<UHoamatHands>(TEXT("Hands"));
}

void AHoamatPerson::BeginPlay()
{
	Super::BeginPlay();
	Poser = MakeUnique<FHoamatPoser>();
	LoadStandIn();
	PersonMovement->OnRescue.AddUObject(this, &AHoamatPerson::Rescue);
	Health->OnKnockedOut.AddWeakLambda(this, [this](UHoamatHealth&, AActor* By) { FallOver(FVector::ZeroVector, By); });
	// the pose is decided in Tick, before the mesh works on it
	GetMesh()->AddTickPrerequisiteActor(this);
	PlaceMesh();
}

void AHoamatPerson::EndPlay(const EEndPlayReason::Type Reason)
{
	Hands->Drop();
	Rider->LetGo();
	Super::EndPlay(Reason);
}

void AHoamatPerson::LoadStandIn()
{
	const FHoamatPlayerSettings& Settings = FHoamatPlayerSettings::Get();
	USkeletalMesh* Shape = LoadObject<USkeletalMesh>(nullptr, *Settings.Mesh);
	if (!Shape)
	{
		UE_LOG(LogTemp, Warning, TEXT("No body for persons: %s is missing. Run tools\\get-mannequin.ps1."), *Settings.Mesh);
		return;
	}
	Poser->Load(Loaded);
	Hands->Load(Loaded);
	GetMesh()->SetSkeletalMesh(Shape);
	if (UPhysicsAsset* Physics = LoadObject<UPhysicsAsset>(nullptr, *Settings.Physics))
	{
		GetMesh()->SetPhysicsAsset(Physics, true);
	}
	GetMesh()->SetAnimInstanceClass(UHoamatPersonAnim::StaticClass());
}

void AHoamatPerson::SetBody(AActor* NewBody)
{
	if (Body && Body != NewBody)
	{
		Body->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	Body = NewBody;
	BodyShows.Reset();
	GetMesh()->SetHiddenInGame(Body != nullptr, false);
	if (!Body)
	{
		return;
	}
	Body->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	// copies of the pose are taken after it is finished
	Body->AddTickPrerequisiteComponent(GetMesh());
	if (Body->Implements<UHoamatPersonBody>())
	{
		BodyShows = Body;
	}
	for (UActorComponent* Part : Body->GetComponents())
	{
		if (Part->IsA<USkeletalMeshComponent>())
		{
			Part->AddTickPrerequisiteComponent(GetMesh());
		}
		if (!BodyShows.IsValid() && Part->Implements<UHoamatPersonBody>())
		{
			BodyShows = Part;
		}
	}
}

FHoamatPersonMotion AHoamatPerson::GetMotion() const
{
	FHoamatPersonMotion Out;
	Out.State = State;
	if (State == EHoamatPersonState::OnFoot)
	{
		const FVector Way = GetActorQuat().UnrotateVector(GetVelocity());
		Out.bClimbing = PersonMovement->IsClimbing();
		Out.ClimbProgress = Out.bClimbing ? PersonMovement->GetClimbProgress() : 0;
		Out.Speed = Out.bClimbing ? 0 : Way.Size2D();
		Out.Direction = Out.Speed > 5 ? FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)) : 0;
		Out.bInAir = PersonMovement->IsFalling();
		Out.RiseSpeed = Out.bInAir ? Way.Z : 0;
		Out.bSliding = PersonMovement->IsSliding();
		Out.bCrouched = IsCrouched();
	}
	Out.Riding = Rider->GetRiding();
	const UHoamatRide* In = Rider->GetRide();
	const bool bSeat = Out.Riding == EHoamatRiding::GettingIn || Out.Riding == EHoamatRiding::Riding || Out.Riding == EHoamatRiding::GettingOut;
	if (const FHoamatRideSeat* Seat = In && bSeat ? In->FindSeat(Rider->GetSeat()) : nullptr)
	{
		Out.Sits = Seat->Stance;
		Out.RideProgress = Rider->GetProgress();
		Out.bDrives = Seat->bDrives && Out.Riding == EHoamatRiding::Riding;
	}
	else if (const UHoamatInteractable* Bench = Interactor->GetSeat())
	{
		Out.Sits = Bench->GetKind().Stance;
	}
	Out.bCarries = Hands->GetCarried() != nullptr;
	if (Poser)
	{
		Out.StepPhase = Poser->Phase;
		Out.LookYaw = Poser->GetLook().X;
		Out.LookPitch = Poser->GetLook().Y;
	}
	return Out;
}

void AHoamatPerson::PlaceMesh()
{
	const float Gap = State == EHoamatPersonState::Held ? 0 : FloorGap;
	const float Offset = Poser ? Poser->StepOffset : 0;
	GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, Offset - Gap - GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()), FRotator(0, -90, 0));
}

void AHoamatPerson::SetCollision(bool bOn)
{
	GetCapsuleComponent()->SetCollisionEnabled(bOn ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}

FVector AHoamatPerson::GetBodyLocation() const
{
	return GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

FVector AHoamatPerson::GetHeadLocation() const
{
	return GetMesh()->GetSkeletalMeshAsset() ? GetMesh()->GetBoneLocation(HeadBone) : GetActorLocation() + FVector(0, 0, 70);
}

void AHoamatPerson::AddCameraIgnores(FCollisionQueryParams& Query) const
{
	Query.AddIgnoredActor(this);
	if (Body)
	{
		Query.AddIgnoredActor(Body);
	}
	if (const AActor* Vehicle = Rider->GetVehicle())
	{
		Query.AddIgnoredActor(Vehicle);
	}
}

// ---- Controls ----

FVector AHoamatPerson::GetWish() const
{
	return GFrameCounter - WishFrame <= 1 ? Wish : FVector::ZeroVector;
}

void AHoamatPerson::Walk(FVector2D Way)
{
	const FRotator View(0, GetViewRotation().Yaw, 0);
	Wish = View.RotateVector(FVector(Way.X, Way.Y, 0)).GetClampedToMaxSize(1);
	WishFrame = GFrameCounter;
	if (State == EHoamatPersonState::OnFoot && !Wish.IsNearlyZero(0.05))
	{
		AddMovementInput(Wish.GetSafeNormal(), Wish.Size());
	}
}

void AHoamatPerson::SetSprinting(bool bOn)
{
	bSprint = bOn;
	if (bSprint && IsCrouched())
	{
		UnCrouch();
	}
}

void AHoamatPerson::SetStrolling(bool bOn)
{
	bStroll = bOn;
}

void AHoamatPerson::ToggleCrouch()
{
	if (State != EHoamatPersonState::OnFoot)
	{
		return;
	}
	if (IsCrouched())
	{
		UnCrouch();
	}
	else
	{
		bSprint = false;
		Crouch();
	}
}

bool AHoamatPerson::CanCrouch() const
{
	return State == EHoamatPersonState::OnFoot && !PersonMovement->IsSliding() && Super::CanCrouch();
}

void AHoamatPerson::JumpOrClimb()
{
	if (State != EHoamatPersonState::OnFoot || !PersonMovement->IsMovingOnGround())
	{
		return;
	}
	if (IsCrouched())
	{
		UnCrouch();
		return;
	}
	const FVector Way = GetWish();
	const FHoamatLedge Ledge = PersonMovement->FindLedge(Way.IsNearlyZero(0.1) ? GetActorForwardVector() : Way);
	if (!PersonMovement->StartClimb(Ledge) && GivenWeight <= 0)
	{
		Jump();
	}
}

void AHoamatPerson::ToggleFirstPerson()
{
	const bool bOn = !Camera->IsFirstPerson();
	Camera->SetFirstPerson(bOn);
	// from the eyes the body follows the view, otherwise it follows the way it walks
	PersonMovement->bOrientRotationToMovement = !bOn;
	PersonMovement->bUseControllerDesiredRotation = bOn;
}

void AHoamatPerson::ChangeShoulder()
{
	Camera->SetLeftShoulder(!Camera->IsLeftShoulder());
}

// ---- Being moved by others ----

void AHoamatPerson::Hold()
{
	if (IsCrouched())
	{
		PersonMovement->bWantsToCrouch = false;
		PersonMovement->UnCrouch(false);
	}
	State = EHoamatPersonState::Held;
	PersonMovement->StopMovementImmediately();
	PersonMovement->DisableMovement();
	SetCollision(false);
}

void AHoamatPerson::Release(const FVector& Feet, float Yaw)
{
	StopLying();
	State = EHoamatPersonState::OnFoot;
	SetStance(GivenStance, 0);
	SetCollision(true);
	MoveFeet(Feet, Yaw);
	PersonMovement->SetMovementMode(MOVE_Walking);
}

void AHoamatPerson::PlaceFeet(const FVector& Feet, float Yaw)
{
	StopLying();
	MoveFeet(Feet, Yaw);
}

void AHoamatPerson::MoveFeet(const FVector& Feet, float Yaw)
{
	const FVector Middle = Feet + FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + FloorGap);
	SetActorLocationAndRotation(Middle, FRotator(0, Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
	if (Poser)
	{
		Poser->bCut = true;
	}
}

void AHoamatPerson::SetStance(const FHoamatStance& Stance, float Weight)
{
	GivenStance = Stance;
	GivenWeight = Weight;
}

void AHoamatPerson::LookAt(const FVector& Point)
{
	LookPoint = Point;
	LookFrame = GFrameCounter;
}

void AHoamatPerson::Rescue()
{
	const FVector Dry = PersonMovement->GetLastDry();
	if (Dry.IsZero() || State == EHoamatPersonState::Held)
	{
		return;
	}
	PersonMovement->StopMovementImmediately();
	PlaceFeet(Dry, GetActorRotation().Yaw);
	Camera->Cut();
	if (const APlayerController* Player = GetController<APlayerController>(); Player && Player->PlayerCameraManager)
	{
		Player->PlayerCameraManager->StartCameraFade(1, 0, 1.2f, FLinearColor::Black);
	}
}

void AHoamatPerson::FellOutOfWorld(const UDamageType& Type)
{
	if (PersonMovement->GetLastDry().IsZero())
	{
		Super::FellOutOfWorld(Type);
		return;
	}
	Rescue();
}

// ---- Reactions ----

void AHoamatPerson::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	const FHoamatMoveSettings& Move = FHoamatPlayerSettings::Get().Move;
	const FVector Velocity = PersonMovement->Velocity;
	const float Speed = -Velocity.Z;
	if (Speed > Move.FallOver)
	{
		Health->Hurt((Speed - Move.FallOver * 0.8f) * FHoamatPlayerSettings::Get().Health.FallDamage, nullptr);
		FallOver(FVector(Velocity.X, Velocity.Y, Velocity.Z * 0.3), nullptr);
		return;
	}
	if (Speed > Move.HardLanding)
	{
		PersonMovement->Stagger(FMath::GetMappedRangeValueClamped(FVector2f(Move.HardLanding, Move.FallOver), FVector2f(0.4f, 1.f), Speed));
	}
	if (Poser)
	{
		Poser->Land(Speed);
	}
}

void AHoamatPerson::StepAside(float DeltaSeconds)
{
	const FVector Here = GetActorLocation();
	TArray<FOverlapResult> Near;
	GetWorld()->OverlapMultiByObjectType(Near, Here, FQuat::Identity, FCollisionObjectQueryParams(ECC_Vehicle), FCollisionShape::MakeSphere(2500), FCollisionQueryParams(NAME_None, false, this));
	for (const FOverlapResult& Result : Near)
	{
		const UPrimitiveComponent* Vehicle = Result.GetComponent();
		const FVector Velocity = Vehicle ? Vehicle->GetPhysicsLinearVelocity() * FVector(1, 1, 0) : FVector::ZeroVector;
		const float Speed = Velocity.Size();
		if (Speed < 60)
		{
			continue;
		}
		const FVector Track = Velocity / Speed;
		const FVector Side = FVector::UpVector ^ Track;
		const FVector Between = Here - Vehicle->Bounds.Origin;
		const double Offset = Between | Side;
		const double HalfLength = Vehicle->Bounds.BoxExtent | Track.GetAbs();
		const double HalfWidth = Vehicle->Bounds.BoxExtent | Side.GetAbs();
		const double Way = (Between | Track) - HalfLength;
		const double Missing = HalfWidth + 90 - FMath::Abs(Offset);
		const double Seconds = Way / Speed;
		if (Missing > 0 && Way > -2 * HalfLength && Seconds < 1.6)
		{
			// as fast as needed, and at least a quick step
			const double Needed = FMath::Max(260.0, Missing / FMath::Max(0.05, Seconds - 0.25));
			FHitResult Blocked;
			PersonMovement->SafeMoveUpdatedComponent(Side * (Offset < 0 ? -1 : 1) * FMath::Min(Needed, 2500.0) * DeltaSeconds, GetActorQuat(), true, Blocked);
		}
	}
}

void AHoamatPerson::UpdateVehicles(float DeltaSeconds)
{
	const FVector Here = GetActorLocation();
	TArray<FOverlapResult> Near;
	const FCollisionQueryParams Query(NAME_None, false, this);
	GetWorld()->OverlapMultiByObjectType(Near, Here, FQuat::Identity, FCollisionObjectQueryParams(ECC_Vehicle), FCollisionShape::MakeSphere(VehicleSearch), Query);
	const FHoamatHitSettings& Settings = FHoamatPlayerSettings::Get().Hit;
	if (Health->bProtected)
	{
		StepAside(DeltaSeconds);
	}
	for (const FOverlapResult& Result : Near)
	{
		UPrimitiveComponent* Vehicle = Result.GetComponent();
		FVector Closest;
		if (!Vehicle || Vehicle->GetClosestPointOnCollision(Here, Closest) < 0)
		{
			continue;
		}
		const FVector Velocity = Vehicle->GetPhysicsLinearVelocityAtPoint(Closest);
		FVector Away = (Here - Closest) * FVector(1, 1, 0);
		const float Gap = Away.Size() - GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float Below = GetBodyLocation().Z - Closest.Z;
		if (Below > -5 || Velocity.Size() < 10)
		{
			// stands on it, or it stands
			continue;
		}
		Away = Away.IsNearlyZero(1) ? Velocity.GetSafeNormal2D() : Away.GetSafeNormal();
		const float Speed = (Velocity - GetVelocity()) | Away;
		if (Speed <= 0 || Gap > 3 + Speed * DeltaSeconds * 1.5f)
		{
			continue;
		}
		if (Health->bProtected)
		{
			// always gets away to the side in time
			const FVector Track = Velocity.GetSafeNormal2D();
			const FVector Side = FVector::UpVector ^ Track;
			const double Offset = (Here - Vehicle->Bounds.Origin) | Side;
			FHitResult Blocked;
			PersonMovement->SafeMoveUpdatedComponent(Side * (Offset < 0 ? -1 : 1) * FMath::Max(300.f, Speed * 1.5f) * DeltaSeconds, GetActorQuat(), true, Blocked);
			continue;
		}
		if (Speed > Settings.FallOver)
		{
			Health->Hurt((Speed - Settings.FallOver * 0.5f) * FHoamatPlayerSettings::Get().Health.VehicleDamage, Vehicle->GetOwner());
			FallOver(Velocity * Settings.Throw + FVector(0, 0, FMath::Min(Settings.Lift + Speed * 0.12f, 420.f)), Vehicle->GetOwner());
			return;
		}
		// slow vehicles push the person along
		FHitResult Wall;
		PersonMovement->Velocity += Away * (Speed + 20);
		PersonMovement->Stagger(0.25f);
		PersonMovement->SafeMoveUpdatedComponent(Away * (Speed * DeltaSeconds + 1), GetActorQuat(), true, Wall);
		if (Wall.bBlockingHit && Gap < -10)
		{
			// no room left: slips to the ground instead of being pressed into the wall
			FallOver(Velocity * 0.2, Vehicle->GetOwner());
			return;
		}
	}
}

void AHoamatPerson::FallOver(FVector Velocity, AActor* By)
{
	if (State == EHoamatPersonState::Down || Health->bProtected)
	{
		return;
	}
	Hands->Drop();
	const FVector Own = GetVelocity();
	Rider->LetGo();
	Hold();
	State = EHoamatPersonState::Down;
	SetStance(GivenStance, 0);
	StateTime = 0;
	RestTime = 0;
	LyingAt = GetActorLocation();

	USkeletalMeshComponent* Shape = GetMesh();
	if (Shape->GetPhysicsAsset())
	{
		// otherwise some ways of moving the actor also move the limp body and others do not
		Shape->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		Shape->SetCollisionProfileName(TEXT("Ragdoll"));
		Shape->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Shape->SetAllBodiesSimulatePhysics(true);
		Shape->SetPhysicsBlendWeight(1);
		Shape->SetAllPhysicsLinearVelocity(Own * 0.5 + Velocity);
		// cars hit the legs first, so the upper body stays behind
		Shape->AddImpulseToAllBodiesBelow(-Velocity * 0.25, TEXT("spine_02"), true);
		Shape->WakeAllRigidBodies();
	}
	OnFellOver.Broadcast(*this, By);
}

void AHoamatPerson::TakeShove(const FVector& Velocity, float Lost, AActor* By)
{
	if (State != EHoamatPersonState::OnFoot || Health->bProtected)
	{
		return;
	}
	// from behind nobody is prepared
	const bool bBehind = (Velocity.GetSafeNormal2D() | GetActorForwardVector()) > 0.5;
	Balance -= Lost * (bBehind ? 1.6f : 1);
	if (Balance <= 0)
	{
		Balance = 1;
		FallOver(Velocity * 1.2 + FVector(0, 0, 60), By);
		return;
	}
	PersonMovement->Velocity += Velocity * FVector(1, 1, 0);
	PersonMovement->Stagger(0.5f);
}

void AHoamatPerson::Stiffen()
{
	USkeletalMeshComponent* Shape = GetMesh();
	if (Shape->GetPhysicsAsset())
	{
		Shape->SetAllBodiesSimulatePhysics(false);
		Shape->SetPhysicsBlendWeight(0);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepWorldTransform);
	}
}

void AHoamatPerson::StopLying()
{
	if (State != EHoamatPersonState::Down && State != EHoamatPersonState::GettingUp)
	{
		return;
	}
	if (State == EHoamatPersonState::Down)
	{
		Stiffen();
		if (Health->IsOut())
		{
			Health->Set(FHoamatPlayerSettings::Get().Health.AfterwardsHealth);
		}
	}
	LyingPose.Reset();
	State = EHoamatPersonState::OnFoot;
	SetStance(GivenStance, 0);
	SetCollision(true);
	PersonMovement->StopMovementImmediately();
	PersonMovement->SetMovementMode(MOVE_Walking);
	Poser->bCut = true;
	Poser->StepOffset = 0;
	PlaceMesh();
}

void AHoamatPerson::UpdateDown(float DeltaSeconds)
{
	const FHoamatHitSettings& Settings = FHoamatPlayerSettings::Get().Hit;
	USkeletalMeshComponent* Shape = GetMesh();
	StateTime += DeltaSeconds;
	if (const FVector Moved = GetActorLocation() - LyingAt; Moved.SizeSquared() > 25)
	{
		// somebody moved the person, so the limp body goes along
		LyingAt = GetActorLocation();
		for (FBodyInstance* Part : Shape->Bodies)
		{
			if (Part && Part->IsValidBodyInstance())
			{
				FTransform Place = Part->GetUnrealWorldTransform();
				Place.AddToTranslation(Moved);
				Part->SetBodyTransform(Place, ETeleportType::ResetPhysics);
			}
		}
		// the bones follow with the next step of the physics
		return;
	}
	FVector Hips = GetActorLocation();
	float Speed = 0;
	if (Shape->GetPhysicsAsset())
	{
		Hips = Shape->GetBoneLocation(PelvisBone);
		Speed = Shape->GetPhysicsLinearVelocity(PelvisBone).Size();
	}
	// the actor follows the body, so that camera, streaming and others find it
	FHitResult Hit;
	const FCollisionQueryParams Query(NAME_None, false, this);
	FVector Feet = Hips - FVector(0, 0, 15);
	if (GetWorld()->LineTraceSingleByObjectType(Hit, Hips + FVector(0, 0, 20), Hips - FVector(0, 0, 150), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		Feet = Hit.ImpactPoint;
	}
	SetActorLocation(Feet + FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + FloorGap));
	LyingAt = GetActorLocation();

	RestTime = Speed < RestSpeed ? RestTime + DeltaSeconds : 0;
	const FHoamatHealthSettings& Healing = FHoamatPlayerSettings::Get().Health;
	if (Health->IsOut() && StateTime < Healing.OutSeconds)
	{
		return;
	}
	if ((RestTime > 0.6f && StateTime > Settings.LieSeconds) || StateTime > Settings.MostSeconds)
	{
		if (Health->IsOut())
		{
			Health->Set(Healing.AfterwardsHealth);
		}
		StartGettingUp();
	}
}

void AHoamatPerson::StartGettingUp()
{
	USkeletalMeshComponent* Shape = GetMesh();
	float Yaw = GetActorRotation().Yaw;
	TArray<FTransform> World;
	if (Shape->GetPhysicsAsset())
	{
		const FVector Up = Shape->GetBoneLocation(ChestBone) - Shape->GetBoneLocation(PelvisBone);
		const FVector Right = Shape->GetBoneLocation(TEXT("thigh_r")) - Shape->GetBoneLocation(TEXT("thigh_l"));
		bOnBack = (Right ^ Up).Z > 0;
		// from the back a person sits up and looks at the feet, from the belly it looks where the head was
		Yaw = (bOnBack ? -Up : Up).Rotation().Yaw;
		for (int32 Bone = 0; Bone < Shape->GetNumBones(); ++Bone)
		{
			World.Add(Shape->GetBoneTransform(Bone));
		}
		Stiffen();
	}

	SetCollision(true);
	FVector Place = GetActorLocation();
	const FRotator Facing(0, Yaw, 0);
	if (GetWorld()->FindTeleportSpot(this, Place, Facing))
	{
		SetActorLocationAndRotation(Place, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	}
	else if (!PersonMovement->GetLastDry().IsZero())
	{
		// lies where nobody can stand, under a car or in a gap
		MoveFeet(PersonMovement->GetLastDry(), Yaw);
	}
	State = EHoamatPersonState::GettingUp;
	StateTime = 0;
	Poser->bCut = true;
	Poser->StepOffset = 0;
	PlaceMesh();

	// the pose on the ground as local transforms seen from the new place of the mesh
	LyingPose.Reset();
	if (World.Num())
	{
		const FReferenceSkeleton& Bones = Shape->GetSkeletalMeshAsset()->GetRefSkeleton();
		World[0] = Bones.GetRefBonePose()[0] * Shape->GetComponentTransform();
		for (int32 Bone = 0; Bone < World.Num(); ++Bone)
		{
			const int32 Parent = Bones.GetParentIndex(Bone);
			LyingPose.Add(World[Bone].GetRelativeTransform(Parent == INDEX_NONE ? Shape->GetComponentTransform() : World[Parent]));
		}
	}
}

void AHoamatPerson::UpdateGettingUp(float DeltaSeconds)
{
	const FHoamatPlayerSettings& Settings = FHoamatPlayerSettings::Get();
	StateTime += DeltaSeconds;
	const float Alpha = FMath::Clamp(StateTime / Settings.Hit.GetUpSeconds, 0.f, 1.f);
	const FHoamatStance& First = Settings.Stance(bOnBack ? TEXT("sitGround") : TEXT("allFours"));
	const FHoamatStance& Second = Settings.Stance(bOnBack ? TEXT("squat") : TEXT("kneel"));
	const float Step = FMath::SmoothStep(0.3f, 0.68f, Alpha);
	SetStance(FHoamatStance::Mix(First, Second, Step), 1 - FMath::SmoothStep(0.68f, 1.f, Alpha));
	if (Alpha >= 1)
	{
		LyingPose.Reset();
		State = EHoamatPersonState::OnFoot;
		SetStance(GivenStance, 0);
		PersonMovement->SetMovementMode(MOVE_Walking);
	}
}

// ---- Every frame ----

void AHoamatPerson::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Balance = FMath::Min(1.f, Balance + FHoamatPlayerSettings::Get().Hands.BalancePerSecond * DeltaSeconds);
	const bool bForward = !GetWish().IsNearlyZero(0.1);
	PersonMovement->SetGait(bSprint && bForward ? EHoamatGait::Sprint : bStroll ? EHoamatGait::Walk : EHoamatGait::Jog);

	if (State == EHoamatPersonState::OnFoot && PersonMovement->IsSliding() && GetVelocity().Size2D() > 60)
	{
		// slides feet first
		const FRotator Way(0, GetVelocity().Rotation().Yaw, 0);
		SetActorRotation(FMath::RInterpTo(GetActorRotation(), Way, DeltaSeconds, 7));
	}
	if (State == EHoamatPersonState::OnFoot || State == EHoamatPersonState::GettingUp)
	{
		UpdateVehicles(DeltaSeconds);
	}
	switch (State)
	{
	case EHoamatPersonState::Down:
		UpdateDown(DeltaSeconds);
		break;
	case EHoamatPersonState::GettingUp:
		UpdateGettingUp(DeltaSeconds);
		break;
	default:
		Hands->Update(DeltaSeconds);
		Rider->Update(DeltaSeconds);
		Interactor->Update(DeltaSeconds);
		break;
	}

	UHoamatPersonAnim* Anim = Cast<UHoamatPersonAnim>(GetMesh()->GetAnimInstance());
	if (Anim && State != EHoamatPersonState::Down)
	{
		Poser->Update(*this, DeltaSeconds, Anim->Input);
		PlaceMesh();
	}
	if (IHoamatPersonBody* Shows = Cast<IHoamatPersonBody>(BodyShows.Get()))
	{
		Shows->ShowPerson(*this, GetMotion());
	}
}

FHoamatPersonSave AHoamatPerson::Save() const
{
	FHoamatPersonSave Out;
	Out.Feet = GetBodyLocation();
	Out.Yaw = GetActorRotation().Yaw;
	Out.View = GetControlRotation();
	Out.bCrouched = IsCrouched();
	Out.bWalk = bStroll;
	Out.bFirstPerson = Camera->IsFirstPerson();
	Out.bLeftShoulder = Camera->IsLeftShoulder();
	Out.Health = Health->Get();
	return Out;
}

void AHoamatPerson::Load(const FHoamatPersonSave& Saved)
{
	bStroll = Saved.bWalk;
	Health->Set(FMath::Max(1.f, Saved.Health));
	Camera->SetLeftShoulder(Saved.bLeftShoulder);
	if (Camera->IsFirstPerson() != Saved.bFirstPerson)
	{
		ToggleFirstPerson();
	}
	if (State != EHoamatPersonState::Held)
	{
		PlaceFeet(Saved.Feet + FVector(0, 0, 3), Saved.Yaw);
		if (Saved.bCrouched)
		{
			Crouch();
		}
	}
	if (AController* Player = GetController())
	{
		Player->SetControlRotation(Saved.View);
	}
	Camera->Cut();
}
