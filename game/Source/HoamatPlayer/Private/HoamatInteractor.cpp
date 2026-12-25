#include "HoamatInteractor.h"

#include "Engine/World.h"
#include "Components/PrimitiveComponent.h"
#include "HoamatHands.h"
#include "HoamatInteractable.h"
#include "HoamatPerson.h"
#include "HoamatPlayerWorld.h"
#include "HoamatRider.h"

namespace
{
	constexpr float SearchEvery = 0.08f;
	constexpr float ChestHeight = 120;
	constexpr float LookAngle = 38;
	constexpr float NearEnough = 85;
	constexpr float SitSeconds = 0.9f;
}

AHoamatPerson* UHoamatInteractor::Person() const
{
	return CastChecked<AHoamatPerson>(GetOwner());
}

void UHoamatInteractor::Search()
{
	AHoamatPerson& Who = *Person();
	UHoamatInteractable* Best = nullptr;
	const bool bFree = Who.GetPersonState() == EHoamatPersonState::OnFoot && !Who.GetPersonMovement()->IsClimbing() && Who.GetRider()->GetRiding() == EHoamatRiding::None;
	if (bFree && Who.IsPlayerControlled())
	{
		const FVector Chest = Who.GetBodyLocation() + FVector(0, 0, ChestHeight);
		FVector Eye;
		FRotator View;
		Who.GetController()->GetPlayerViewPoint(Eye, View);
		const FVector Look = View.Vector();
		TArray<UHoamatInteractable*> Near;
		GetWorld()->GetSubsystem<UHoamatPlayerWorld>()->Find(Chest, 400, Near);
		double BestScore = UE_BIG_NUMBER;
		for (UHoamatInteractable* Thing : Near)
		{
			const FVector Point = Thing->GetPoint();
			const double Distance = FVector::Dist(Point, Chest);
			if (!Thing->bEnabled || Distance > Thing->GetKind().Reach)
			{
				continue;
			}
			const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((Point - Eye).GetSafeNormal() | Look, -1.0, 1.0)));
			const bool bInFront = ((Point - Chest).GetSafeNormal2D() | Who.GetActorForwardVector()) > 0.3;
			if (Angle > LookAngle && !(Distance < NearEnough && bInFront))
			{
				continue;
			}
			// the last one keeps a small lead, so that the prompt does not flicker
			const double Score = Distance / 100 + Angle / 25 - (Thing == Target.Get() ? 0.3 : 0);
			if (Score >= BestScore)
			{
				continue;
			}
			FHitResult Wall;
			FCollisionQueryParams Query(NAME_None, false, &Who);
			Query.AddIgnoredActor(Thing->GetOwner());
			if (GetWorld()->LineTraceSingleByChannel(Wall, Chest, Point, ECC_Visibility, Query) && Wall.Time < 0.95f)
			{
				continue;
			}
			Best = Thing;
			BestScore = Score;
		}
	}
	Loose = !Best && bFree && Who.IsPlayerControlled() ? Who.GetHands()->FindLoose() : nullptr;
	if (Best != Target.Get())
	{
		Target = Best;
		HeldTime = -1;
	}
	Ride = bFree && Who.IsPlayerControlled() ? Who.GetRider()->FindRide() : nullptr;
}

void UHoamatInteractor::Press()
{
	if (IsSitting())
	{
		StandUp();
		return;
	}
	UHoamatHands* Hands = Person()->GetHands();
	if (Hands->GetCarried())
	{
		Hands->PutDown();
		return;
	}
	if (Loose.IsValid())
	{
		Hands->PickUp(Loose.Get());
		return;
	}
	if (UHoamatInteractable* Thing = Target.Get())
	{
		if (Thing->GetKind().HoldSeconds > 0)
		{
			HeldTime = 0;
		}
		else
		{
			Thing->Use(*Person());
			SearchTime = 0;
		}
	}
}

void UHoamatInteractor::Release()
{
	HeldTime = -1;
}

TArray<FHoamatPrompt> UHoamatInteractor::GetPrompts() const
{
	TArray<FHoamatPrompt> Out;
	if (IsSitting())
	{
		Out.Add({ TEXT("IA_Use"), HoamatPlayerText(TEXT("use.standup")), FText::GetEmpty(), -1, Seat->GetComponentLocation() });
		return Out;
	}
	if (const UPrimitiveComponent* Carried = Person()->GetHands()->GetCarried())
	{
		Out.Add({ TEXT("IA_Use"), HoamatPlayerText(TEXT("use.putdown")), FText::GetEmpty(), -1, Carried->Bounds.Origin });
		Out.Add({ TEXT("IA_Punch"), HoamatPlayerText(TEXT("use.throw")), FText::GetEmpty(), -1, Carried->Bounds.Origin });
		return Out;
	}
	if (Loose.IsValid())
	{
		Out.Add({ TEXT("IA_Use"), HoamatPlayerText(TEXT("use.pickup")), FText::GetEmpty(), -1, Loose->Bounds.Origin });
	}
	if (const UHoamatInteractable* Thing = Target.Get())
	{
		const float Seconds = Thing->GetKind().HoldSeconds;
		Out.Add({ TEXT("IA_Use"), Thing->GetVerb(), Thing->Subject, Seconds > 0 ? FMath::Clamp(HeldTime / Seconds, 0.f, 1.f) : -1, Thing->GetPoint() });
	}
	if (const UHoamatRide* Near = Ride.Get())
	{
		Out.Add({ TEXT("IA_Vehicle"), HoamatPlayerText(TEXT("ride.enter")), Near->GetDisplayName(), -1, Near->GetBase().GetLocation() + FVector(0, 0, 110) });
	}
	return Out;
}

bool UHoamatInteractor::SitOn(UHoamatInteractable* NewSeat)
{
	AHoamatPerson& Who = *Person();
	if (!NewSeat || IsSitting() || Who.GetPersonState() != EHoamatPersonState::OnFoot)
	{
		return false;
	}
	Before = FTransform(Who.GetActorQuat(), Who.GetBodyLocation());
	Seat = NewSeat;
	NewSeat->bEnabled = false;
	SitAlpha = 0;
	bStanding = false;
	Who.Hold();
	return true;
}

void UHoamatInteractor::StandUp()
{
	bStanding = true;
}

void UHoamatInteractor::UpdateSitting(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	UHoamatInteractable* On = Seat.Get();
	SitAlpha = FMath::Clamp(SitAlpha + (bStanding ? -DeltaSeconds : DeltaSeconds) / SitSeconds, 0.f, 1.f);
	if (SitAlpha >= 1 && Who.GetWish().Size() > 0.5)
	{
		StandUp();
	}
	const FHoamatStance& Sitting = FHoamatPlayerSettings::Get().Stance(On->GetKind().Stance);
	const FQuat Facing = FRotator(0, On->GetComponentRotation().Yaw, 0).Quaternion();
	const FVector Place = On->GetComponentLocation() - Facing.RotateVector(Sitting.Pelvis);
	// first turns with the back to the seat, a step in front of it, then goes down
	const float Turn = FMath::SmoothStep(0.f, 0.45f, SitAlpha);
	const float Down = FMath::SmoothStep(0.35f, 1.f, SitAlpha);
	const FVector Front = FVector(Place.X, Place.Y, Before.GetLocation().Z) + Facing.RotateVector(FVector(8, 0, 0));
	const FVector Feet = FMath::Lerp(FMath::Lerp(Before.GetLocation(), Front, Turn), FVector(Place.X, Place.Y, FMath::Min(Place.Z, Before.GetLocation().Z + 25)), Down);
	const FQuat Look = FQuat::Slerp(Before.GetRotation(), Facing, Turn);
	Who.SetActorLocationAndRotation(Feet + FVector(0, 0, Who.GetDefaultHalfHeight()), Look);
	FHoamatStance Out = FHoamatStance::Mix(FHoamatPlayerSettings::Get().Stance(TEXT("stand")), Sitting, Down);
	// the hips meet the seat exactly
	Out.Pelvis.Z = FMath::Lerp(Out.Pelvis.Z, On->GetComponentLocation().Z - Feet.Z, Down);
	Who.SetStance(Out, FMath::Min(1.f, Down * 1.6f));
	if (bStanding && SitAlpha <= 0)
	{
		On->bEnabled = true;
		Seat.Reset();
		Who.Release(Before.GetLocation(), Facing.Rotator().Yaw);
	}
}

void UHoamatInteractor::Update(float DeltaSeconds)
{
	if (Seat.IsStale())
	{
		// the bench is gone
		Seat.Reset();
		Person()->Release(Before.GetLocation(), Before.Rotator().Yaw);
	}
	if (IsSitting())
	{
		UpdateSitting(DeltaSeconds);
		return;
	}
	SearchTime -= DeltaSeconds;
	if (SearchTime <= 0)
	{
		SearchTime = SearchEvery;
		Search();
	}
	UHoamatInteractable* Thing = Target.Get();
	if (Thing && HeldTime >= 0)
	{
		HeldTime += DeltaSeconds;
		if (HeldTime >= Thing->GetKind().HoldSeconds)
		{
			HeldTime = -1;
			Thing->Use(*Person());
			SearchTime = 0;
		}
	}
	if (Thing)
	{
		Person()->LookAt(Thing->GetPoint());
	}
}
