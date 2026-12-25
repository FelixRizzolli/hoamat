#include "HoamatPlayerWorld.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHealth.h"
#include "HoamatInteractable.h"
#include "HoamatPerson.h"
#include "HoamatPlayerControls.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	constexpr double CellSize = 500;

	FIntPoint CellOf(const FVector& Where)
	{
		return FIntPoint(FMath::FloorToInt32(Where.X / CellSize), FMath::FloorToInt32(Where.Y / CellSize));
	}
}

bool UHoamatPlayerWorld::DoesSupportWorldType(const EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

TStatId UHoamatPlayerWorld::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatPlayerWorld, STATGROUP_Tickables);
}

void UHoamatPlayerWorld::Add(UHoamatInteractable* Thing)
{
	if (Thing->bMoves)
	{
		Moving.AddUnique(Thing);
	}
	else
	{
		Thing->Cell = CellOf(Thing->GetComponentLocation());
		Cells.FindOrAdd(Thing->Cell).AddUnique(Thing);
	}
}

void UHoamatPlayerWorld::Remove(UHoamatInteractable* Thing)
{
	Moving.RemoveSwap(Thing);
	if (TArray<TWeakObjectPtr<UHoamatInteractable>>* Cell = Cells.Find(Thing->Cell))
	{
		Cell->RemoveSwap(Thing);
	}
}

void UHoamatPlayerWorld::Find(const FVector& Where, float Reach, TArray<UHoamatInteractable*>& Out) const
{
	const auto Try = [&](const TWeakObjectPtr<UHoamatInteractable>& Thing)
	{
		if (Thing.IsValid() && FVector::DistSquared(Thing->GetComponentLocation(), Where) < FMath::Square(Reach))
		{
			Out.Add(Thing.Get());
		}
	};
	const FIntPoint Low = CellOf(Where - FVector(Reach));
	const FIntPoint High = CellOf(Where + FVector(Reach));
	for (int32 X = Low.X; X <= High.X; ++X)
	{
		for (int32 Y = Low.Y; Y <= High.Y; ++Y)
		{
			if (const TArray<TWeakObjectPtr<UHoamatInteractable>>* Cell = Cells.Find(FIntPoint(X, Y)))
			{
				for (const TWeakObjectPtr<UHoamatInteractable>& Thing : *Cell)
				{
					Try(Thing);
				}
			}
		}
	}
	for (const TWeakObjectPtr<UHoamatInteractable>& Thing : Moving)
	{
		Try(Thing);
	}
}

void UHoamatPlayerWorld::Thrown(UPrimitiveComponent* Thing, AHoamatPerson* By)
{
	if (Thing)
	{
		UE_LOG(LogTemp, Verbose, TEXT("Thrown: %s, %.1f kg, %.0f cm/s from %s"), *Thing->GetName(), Thing->GetMass(), Thing->GetPhysicsLinearVelocity().Size(), *Thing->Bounds.Origin.ToCompactString());
		Flights.Add({ Thing, By, Thing->Bounds.Origin, 0 });
		OnDanger.Broadcast(Thing->Bounds.Origin, 1500, By);
	}
}

void UHoamatPlayerWorld::Fly(float DeltaSeconds)
{
	for (int32 Index = Flights.Num() - 1; Index >= 0; --Index)
	{
		FFlight& Flight = Flights[Index];
		UPrimitiveComponent* Thing = Flight.Thing.Get();
		Flight.Seconds += DeltaSeconds;
		const FVector Velocity = Thing ? Thing->GetPhysicsLinearVelocity() : FVector::ZeroVector;
		if (!Thing || !Thing->IsSimulatingPhysics() || Flight.Seconds > 6 || (Flight.Seconds > 0.3f && Velocity.Size() < 150))
		{
			UE_LOG(LogTemp, Verbose, TEXT("Rests after %.2f s"), Flight.Seconds);
			Flights.RemoveAtSwap(Index);
			continue;
		}
		// the capsules of persons do not collide with loose things, so the hit is found here
		const FVector Now = Thing->Bounds.Origin;
		FCollisionQueryParams Query(NAME_None, false, Flight.By.Get());
		Query.AddIgnoredActor(Thing->GetOwner());
		FHitResult Hit;
		const FCollisionShape Shape = FCollisionShape::MakeSphere(FMath::Clamp(Thing->Bounds.BoxExtent.GetMin(), 3.0, 40.0));
		if (GetWorld()->SweepSingleByObjectType(Hit, Flight.Last, Now, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), Shape, Query) && !UHoamatHealth::IsProtected(Hit.GetActor()))
		{
			AHoamatPerson* By = Flight.By.Get();
			const float Momentum = Thing->GetMass() * Velocity.Size() / 100;	// Ns
			if (AHoamatPerson* Other = Cast<AHoamatPerson>(Hit.GetActor()))
			{
				Other->TakeShove(Velocity.GetSafeNormal() * FMath::Min(400.f, Momentum * 6), Momentum / 45, By);
			}
			UGameplayStatics::ApplyPointDamage(Hit.GetActor(), FMath::Min(40.f, Momentum * 0.6f), Velocity.GetSafeNormal(), Hit, By ? By->GetController() : nullptr, By, UDamageType::StaticClass());
			Thing->SetPhysicsLinearVelocity(Velocity * -0.15 + FVector(0, 0, 60));
			Flights.RemoveAtSwap(Index);
			continue;
		}
		Flight.Last = Now;
	}
}

void UHoamatPlayerWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Fly(DeltaSeconds);
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Player = It->Get();
		if (Player && Player->IsLocalController() && !Player->FindComponentByClass<UHoamatPlayerControls>())
		{
			UHoamatPlayerControls* Controls = NewObject<UHoamatPlayerControls>(Player, TEXT("PlayerControls"));
			Controls->RegisterComponent();
		}
	}
}
