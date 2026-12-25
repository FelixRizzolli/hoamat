#include "HoamatHands.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#include "HoamatPersonAnim.h"
#include "HoamatPlayerWorld.h"
#include "HoamatRider.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	constexpr float ChestHeight = 128;
	constexpr float ShoveSeconds = 0.55f;
	constexpr float ShoveHit = 0.16f;
	constexpr float BlendSeconds = 0.12f;

	/** How far a hand is in front of the hips */
	double HandAhead(const UAnimSequence& Clip, const TCHAR* Hand, double Time)
	{
		const FReferenceSkeleton& Bones = Clip.GetSkeleton()->GetReferenceSkeleton();
		FTransform Out;
		for (int32 Index = Bones.FindBoneIndex(Hand); Index > 0; Index = Bones.GetParentIndex(Index))
		{
			FTransform Local;
			Clip.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Time), false);
			Out = Out * Local;
		}
		// the mesh looks along Y
		return Out.GetLocation().Y;
	}
}

AHoamatPerson* UHoamatHands::Person() const
{
	return CastChecked<AHoamatPerson>(GetOwner());
}

void UHoamatHands::Load(TArray<TObjectPtr<UObject>>& Keep)
{
	for (const TCHAR* Role : { TEXT("Blow1"), TEXT("Blow2"), TEXT("Blow3") })
	{
		const FString* Path = FHoamatPlayerSettings::Get().Clips.Find(Role);
		UAnimSequence* Found = Path ? LoadObject<UAnimSequence>(nullptr, **Path) : nullptr;
		if (!Found)
		{
			continue;
		}
		Keep.Add(Found);
		FBlow Blow;
		Blow.Clip = Found;
		double Best = -UE_BIG_NUMBER;
		for (int32 Sample = 0; Sample < 60; ++Sample)
		{
			const double Time = Found->GetPlayLength() * Sample / 60;
			const double Ahead = FMath::Max(HandAhead(*Found, TEXT("hand_l"), Time), HandAhead(*Found, TEXT("hand_r"), Time));
			if (Ahead > Best)
			{
				Best = Ahead;
				Blow.HitTime = Time;
			}
		}
		UE_LOG(LogTemp, Verbose, TEXT("Blow %s: %.2f s, hits at %.2f s"), *Found->GetName(), Found->GetPlayLength(), Blow.HitTime);
		Blows.Add(Blow);
	}
}

bool UHoamatHands::IsFree() const
{
	const AHoamatPerson& Who = *Person();
	return Who.GetPersonState() == EHoamatPersonState::OnFoot && !Who.GetPersonMovement()->IsClimbing() && !Who.GetPersonMovement()->IsFalling()
		&& (Who.GetRider()->GetRiding() == EHoamatRiding::None || Who.GetRider()->GetRiding() == EHoamatRiding::Taking);
}

bool UHoamatHands::Punch()
{
	if (!IsFree() || Carried.IsValid() || ShoveTime >= 0 || Blows.IsEmpty())
	{
		return false;
	}
	if (Clip)
	{
		// pressed during a blow: the next one follows
		bAgain = bHitDone;
		return bAgain;
	}
	if (SinceBlow > 1.2f)
	{
		Next = 0;
	}
	const FBlow& Blow = Blows[Next];
	Next = (Next + 1) % Blows.Num();
	Clip = Blow.Clip;
	// the long preparation of the clip is skipped, the blow lands shortly after the key
	ClipTime = FMath::Max(0.f, Blow.HitTime - 0.28f);
	HitTime = Blow.HitTime;
	bHitDone = false;
	bAgain = false;
	return true;
}

bool UHoamatHands::Shove()
{
	if (!IsFree() || Carried.IsValid() || Clip || ShoveTime >= 0)
	{
		return false;
	}
	ShoveTime = 0;
	bShoveDone = false;
	return true;
}

void UHoamatHands::Strike(bool bShove)
{
	AHoamatPerson& Who = *Person();
	const FHoamatHandSettings& Settings = FHoamatPlayerSettings::Get().Hands;
	const FVector Forward = Who.GetActorForwardVector();
	const FVector Chest = Who.GetBodyLocation() + FVector(0, 0, Who.IsCrouched() ? 80 : ChestHeight - 10);
	const float Reach = bShove ? Settings.ShoveReach : Settings.PunchReach;

	TArray<FHitResult> Hits;
	FCollisionObjectQueryParams Objects(FCollisionObjectQueryParams::AllDynamicObjects);
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	const FCollisionQueryParams Query(NAME_None, false, &Who);
	GetWorld()->SweepMultiByObjectType(Hits, Chest, Chest + Forward * Reach, FQuat::Identity, Objects, FCollisionShape::MakeSphere(bShove ? 34 : 22), Query);

	// people first, then the nearest other thing
	const FHitResult* Best = nullptr;
	for (const FHitResult& Hit : Hits)
	{
		if (!Hit.GetActor() || UHoamatHealth::IsProtected(Hit.GetActor()))
		{
			continue;
		}
		const bool bPerson = Hit.GetActor()->IsA<APawn>() && Hit.GetActor()->FindComponentByClass<UHoamatHealth>();
		if (bPerson || !Best)
		{
			Best = &Hit;
		}
		if (bPerson)
		{
			break;
		}
	}
	UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>();
	World->OnDanger.Broadcast(Chest, 1500, &Who);
	if (!Best)
	{
		return;
	}
	AActor* Target = Best->GetActor();
	const FVector Where = Best->bStartPenetrating ? Chest + Forward * 40 : FVector(Best->ImpactPoint);
	if (AHoamatPerson* Other = Cast<AHoamatPerson>(Target))
	{
		Other->TakeShove(Forward * (bShove ? Settings.ShoveSpeed : Settings.PunchSpeed), bShove ? Settings.ShoveBalance : Settings.PunchBalance, &Who);
	}
	else if (UPrimitiveComponent* Part = Best->GetComponent(); Part && Part->IsSimulatingPhysics(Best->BoneName))
	{
		// a person moves small things fast and big ones hardly
		const float Impulse = bShove ? Settings.ShoveImpulse : Settings.PunchImpulse;
		const float Most = Part->GetMass() * 600;
		Part->AddImpulseAtLocation(Forward * FMath::Min(Impulse * 100, Most), Where, Best->BoneName);
	}
	if (const float Damage = bShove ? 0 : Settings.PunchDamage; Damage > 0)
	{
		UGameplayStatics::ApplyPointDamage(Target, Damage, Forward, *Best, Who.GetController(), &Who, UDamageType::StaticClass());
	}
	World->OnStruck.Broadcast(*Best, bShove, &Who);
}

UPrimitiveComponent* UHoamatHands::FindLoose() const
{
	const AHoamatPerson& Who = *Person();
	if (!IsFree() || Carried.IsValid() || IsBusy())
	{
		return nullptr;
	}
	const FHoamatHandSettings& Settings = FHoamatPlayerSettings::Get().Hands;
	const FVector Middle = Who.GetBodyLocation() + Who.GetActorForwardVector() * 60 + FVector(0, 0, 65);
	TArray<FOverlapResult> Near;
	const FCollisionQueryParams Query(NAME_None, false, &Who);
	GetWorld()->OverlapMultiByObjectType(Near, Middle, FQuat::Identity, FCollisionObjectQueryParams(ECC_PhysicsBody), FCollisionShape::MakeCapsule(55, 80), Query);
	UPrimitiveComponent* Best = nullptr;
	double Nearest = UE_BIG_NUMBER;
	for (const FOverlapResult& Result : Near)
	{
		UPrimitiveComponent* Thing = Result.GetComponent();
		// people and vehicles are no luggage
		if (!Thing || !Thing->IsSimulatingPhysics() || Thing->IsA<USkeletalMeshComponent>() || Cast<APawn>(Thing->GetOwner())
			|| Thing->GetMass() > Settings.CarryMass || Thing->Bounds.BoxExtent.GetMax() > Settings.CarrySize / 2)
		{
			continue;
		}
		const double Distance = FVector::Dist(Thing->Bounds.Origin, Middle);
		if (Distance < Nearest)
		{
			Nearest = Distance;
			Best = Thing;
		}
	}
	return Best;
}

bool UHoamatHands::PickUp(UPrimitiveComponent* Thing)
{
	if (!Thing || !IsFree() || Carried.IsValid())
	{
		return false;
	}
	AHoamatPerson& Who = *Person();
	CarriedMass = Thing->GetMass();
	Carried = Thing;
	CarriedActor = Thing->GetOwner();
	OldProfile = Thing->GetCollisionProfileName();
	// upright and square to the person, in the turn that is nearest
	const float Turn = FMath::GridSnap(FRotator::NormalizeAxis(Thing->GetComponentRotation().Yaw - Who.GetActorRotation().Yaw), 90.f);
	const FRotator Carry(0, Who.GetActorRotation().Yaw + Turn, 0);
	Thing->SetSimulatePhysics(false);
	Thing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Thing->SetWorldRotation(Carry, false, nullptr, ETeleportType::TeleportPhysics);
	Thing->UpdateBounds();
	const FBoxSphereBounds Local = Thing->CalcBounds(FTransform(FRotator(0, Turn, 0), FVector::ZeroVector, Thing->GetComponentScale()));
	HalfSize = Local.BoxExtent;
	Origin = -Local.Origin;
	Raised = 0;
	Thing->AttachToComponent(Who.GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	Who.GetPersonMovement()->SpeedScale = FMath::GetMappedRangeValueClamped(FVector2f(3, FHoamatPlayerSettings::Get().Hands.CarryMass), FVector2f(1, 0.45f), CarriedMass);
	return true;
}

FVector UHoamatHands::CarryPlace() const
{
	// seen from the middle of the capsule: from the ground to the belly
	const float Half = Person()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Low = HalfSize.Z + 5;
	const float High = FMath::Clamp(118 - HalfSize.Z * 0.3f, 95.f, 118.f);
	return FVector(24 + HalfSize.X, 0, FMath::Lerp(Low, High, FMath::SmoothStep(0.25f, 1.f, Raised)) - Half);
}

UPrimitiveComponent* UHoamatHands::LetLoose()
{
	UPrimitiveComponent* Thing = Carried.Get();
	Carried.Reset();
	Person()->GetPersonMovement()->SpeedScale = 1;
	if (Thing)
	{
		Thing->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		Thing->SetCollisionProfileName(OldProfile);
		Thing->SetSimulatePhysics(true);
	}
	return Thing;
}

void UHoamatHands::Drop()
{
	Clip = nullptr;
	ShoveTime = -1;
	LetLoose();
}

bool UHoamatHands::PutDown()
{
	if (!Carried.IsValid())
	{
		return false;
	}
	AHoamatPerson& Who = *Person();
	const FTransform Body = Who.GetActorTransform();
	const float Half = Who.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FCollisionQueryParams Query(NAME_None, false, &Who);
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector(HalfSize.X, HalfSize.Y, FMath::Max(1.0, HalfSize.Z - 4)));
	const FVector Top = Body.TransformPosition(FVector(34 + HalfSize.X, 0, 40));
	FHitResult Hit;
	if (!GetWorld()->SweepSingleByChannel(Hit, Top, Top - FVector(0, 0, Half + 80), Body.GetRotation(), ECC_PhysicsBody, Shape, Query) || Hit.bStartPenetrating)
	{
		return false;
	}
	const FVector Middle = Hit.Location + FVector(0, 0, 5);
	Carried->SetWorldLocation(Middle + Body.GetRotation().RotateVector(Origin), false, nullptr, ETeleportType::TeleportPhysics);
	LetLoose();
	return true;
}

bool UHoamatHands::Throw(float Strength)
{
	if (!Carried.IsValid())
	{
		return false;
	}
	AHoamatPerson& Who = *Person();
	const FHoamatHandSettings& Settings = FHoamatPlayerSettings::Get().Hands;
	// not through a wall: the thing starts where there is room
	const FVector Middle = Who.GetActorTransform().TransformPosition(CarryPlace());
	const FVector From = Who.GetActorLocation() + FVector(0, 0, 25);
	FHitResult Wall;
	const FCollisionQueryParams Query(NAME_None, false, &Who);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(FMath::Max(4.0, HalfSize.GetMin() * 0.9));
	if (GetWorld()->SweepSingleByChannel(Wall, From, Middle, FQuat::Identity, ECC_PhysicsBody, Shape, Query) && Wall.Time < 0.8f)
	{
		return false;
	}
	FRotator View = Who.GetViewRotation();
	View.Pitch = FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) + 14, -40.0, 70.0);
	// the arm gives everything about the same energy, light things reach the speed of the hand
	const float Speed = FMath::Min(Settings.ThrowSpeed, 100 * FMath::Sqrt(2 * Settings.ThrowEnergy / FMath::Max(0.1f, CarriedMass)));
	UPrimitiveComponent* Thing = LetLoose();
	Thing->SetPhysicsLinearVelocity(View.Vector() * Speed * FMath::Lerp(0.35f, 1.f, FMath::Clamp(Strength, 0.f, 1.f)) + Who.GetVelocity());
	Thing->SetPhysicsAngularVelocityInDegrees(Who.GetActorRightVector() * 200);
	Reach();
	GetWorld()->GetSubsystem<UHoamatPlayerWorld>()->Thrown(Thing, &Who);
	return true;
}

void UHoamatHands::Update(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	SinceBlow += DeltaSeconds;
	if ((Clip || ShoveTime >= 0 || Carried.IsValid()) && !IsFree())
	{
		// climbing, sitting or falling needs the hands; a jump does not take the thing away
		const bool bJumps = Who.GetPersonState() == EHoamatPersonState::OnFoot && Who.GetPersonMovement()->IsFalling();
		if (!bJumps)
		{
			Drop();
			return;
		}
	}
	if (Clip)
	{
		ClipTime += DeltaSeconds;
		SinceBlow = 0;
		if (!bHitDone && ClipTime >= HitTime)
		{
			bHitDone = true;
			Strike(false);
		}
		const bool bChain = bAgain && ClipTime > HitTime + 0.18f;
		if (bChain || ClipTime > FMath::Min(HitTime + 0.55f, Clip->GetPlayLength()))
		{
			Clip = nullptr;
			if (bChain)
			{
				Punch();
			}
		}
	}
	if (ShoveTime >= 0)
	{
		ShoveTime += DeltaSeconds;
		if (!bShoveDone && ShoveTime >= ShoveHit)
		{
			bShoveDone = true;
			Strike(true);
		}
		if (ShoveTime > ShoveSeconds)
		{
			ShoveTime = -1;
		}
	}
	if (UPrimitiveComponent* Thing = Carried.Get())
	{
		Raised = FMath::Min(1.f, Raised + DeltaSeconds / 0.7f);
		Thing->SetRelativeLocation(CarryPlace() + Origin);
	}
	else if (CarriedActor.IsStale())
	{
		// it was destroyed while it was carried
		CarriedActor.Reset();
		Who.GetPersonMovement()->SpeedScale = 1;
	}
}

void UHoamatHands::Pose(FHoamatBodyInput& Out) const
{
	Out.Action = Clip;
	Out.ActionTime = ClipTime;
	Out.ActionWeight = 0;
	Out.HandWeight = 0;
	if (Clip)
	{
		const float In = FMath::Clamp((ClipTime - FMath::Max(0.f, HitTime - 0.28f)) / BlendSeconds, 0.f, 1.f);
		const float End = FMath::Min(HitTime + 0.55f, Clip->GetPlayLength());
		Out.ActionWeight = FMath::Min(In, FMath::Clamp((End - ClipTime) / 0.2f, 0.f, 1.f));
	}
	const float Half = Person()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (Carried.IsValid())
	{
		const FVector Middle = CarryPlace() + FVector(0, 0, Half);
		const float Side = FMath::Min(HalfSize.Y + 3, 42.0);
		// under the lower edge for big things, at the sides for small ones
		const FVector Hold = Middle + FVector(-HalfSize.X * 0.25, 0, -HalfSize.Z * 0.45);
		Out.HandTarget[0] = Hold - FVector(0, Side, 0);
		Out.HandTarget[1] = Hold + FVector(0, Side, 0);
		Out.HandWeight = 1;
		// bends down to take it, then leans back a little against the weight
		const float Low = 1 - FMath::SmoothStep(0.2f, 0.95f, Raised);
		Out.PelvisMove += FVector(-14, 0, -40) * Low;
		Out.Spine += 48 * Low - FMath::Min(8.f, CarriedMass * 0.3f) * (1 - Low);
	}
	else if (ShoveTime >= 0)
	{
		const float Push = FMath::Sin(FMath::Clamp(ShoveTime / (ShoveHit * 2.2f), 0.f, 1.f) * UE_PI);
		const float Weight = FMath::Min(ShoveTime / 0.08f, FMath::Clamp((ShoveSeconds - ShoveTime) / 0.2f, 0.f, 1.f));
		Out.HandTarget[0] = FVector(24 + 40 * Push, -17, ChestHeight);
		Out.HandTarget[1] = FVector(24 + 40 * Push, 17, ChestHeight);
		Out.HandWeight = FMath::Clamp(Weight, 0.f, 1.f);
		Out.Spine += 12 * Push;
	}
}
