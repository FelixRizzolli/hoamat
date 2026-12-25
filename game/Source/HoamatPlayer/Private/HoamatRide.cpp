#include "HoamatRide.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HoamatPerson.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPlayerWorld.h"

const FHoamatRideBook& FHoamatRideBook::Get()
{
	static const FHoamatRideBook Book = []
	{
		FHoamatRideBook New;
		FHoamatPlayerSettings::Read(TEXT("rides.json"), StaticStruct(), &New);
		return New;
	}();
	return Book;
}

FHoamatMountKey FHoamatMount::Sample(float At) const
{
	if (Keys.IsEmpty())
	{
		FHoamatMountKey Out;
		Out.Along = Out.Sit = At;
		return Out;
	}
	int32 Next = 0;
	while (Next < Keys.Num() && Keys[Next].At < At)
	{
		++Next;
	}
	const FHoamatMountKey& B = Keys[FMath::Min(Next, Keys.Num() - 1)];
	const FHoamatMountKey& A = Keys[FMath::Max(0, Next - 1)];
	const float Length = B.At - A.At;
	const float Alpha = Length > 0 ? FMath::SmoothStep(0.f, 1.f, FMath::Clamp((At - A.At) / Length, 0.f, 1.f)) : 1;
	FHoamatMountKey Out;
	Out.At = At;
	Out.Along = FMath::Lerp(A.Along, B.Along, Alpha);
	Out.Up = FMath::Lerp(A.Up, B.Up, Alpha);
	Out.Sit = FMath::Lerp(A.Sit, B.Sit, Alpha);
	Out.Hold = FMath::Lerp(A.Hold, B.Hold, Alpha);
	Out.LegOver = FMath::Lerp(A.LegOver, B.LegOver, Alpha);
	Out.Door = FMath::Lerp(A.Door, B.Door, Alpha);
	return Out;
}

UHoamatRide* UHoamatRide::Of(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UHoamatRide>() : nullptr;
}

void UHoamatRide::BeginPlay()
{
	Super::BeginPlay();
	if (UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
	{
		World->Rides.Add(this);
	}
}

void UHoamatRide::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
	{
		World->Rides.RemoveSwap(this);
	}
	Super::EndPlay(Reason);
}

const FHoamatRideData& UHoamatRide::GetData() const
{
	if (const FHoamatRideData* Known = FHoamatRideBook::Get().Rides.Find(Id))
	{
		return *Known;
	}
	if (!Guessed)
	{
		FHoamatRideData Out;
		const FBox Box = GetOwner()->CalculateComponentsBoundingBoxInLocalSpace(false);
		if (Box.IsValid)
		{
			const FVector Half = Box.GetExtent();
			Out.Min = FVector(-Half.X, -Half.Y, 0);
			Out.Max = FVector(Half.X, Half.Y, Half.Z * 2);
		}
		for (const float Side : { -1.f, 1.f })
		{
			FHoamatRideSeat Seat;
			Seat.Id = Side < 0 ? TEXT("driver") : TEXT("passenger");
			Seat.bDrives = Side < 0;
			Seat.Hip = FVector(-10, Side * FMath::Min(Out.Max.Y * 0.45, 40.0), FMath::Min(Out.Max.Z * 0.4, 100.0));
			Seat.Door = FVector(15, Side * (Out.Max.Y + 48), 0);
			Seat.Handle = FVector(-15, Side * Out.Max.Y, 85);
			Out.Seats.Add(Seat);
		}
		Out.Wheel = Out.Seats[0].Hip + FVector(45, 0, 38);
		Guessed = Out;
	}
	return *Guessed;
}

FTransform UHoamatRide::GetBase() const
{
	const FBox Box = GetOwner()->CalculateComponentsBoundingBoxInLocalSpace(false);
	const FVector Bottom = Box.IsValid ? FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z) : FVector::ZeroVector;
	const FTransform Actor = GetOwner()->GetActorTransform();
	return FTransform(Actor.GetRotation(), Actor.TransformPosition(Bottom));
}

FText UHoamatRide::GetDisplayName() const
{
	return HoamatPlayerText(TEXT("ride.any"));
}

FVector UHoamatRide::GetSpeed() const
{
	return GetOwner()->GetVelocity();
}

const FHoamatRideSeat* UHoamatRide::FindSeat(FName Seat) const
{
	return GetData().Seats.FindByPredicate([Seat](const FHoamatRideSeat& Each) { return Each.Id == Seat; });
}

const FHoamatRideSeat* UHoamatRide::GetDriverSeat() const
{
	return GetData().Seats.FindByPredicate([](const FHoamatRideSeat& Each) { return Each.bDrives; });
}

AHoamatPerson* UHoamatRide::GetOccupant(FName Seat) const
{
	const TWeakObjectPtr<AHoamatPerson>* Found = People.Find(Seat);
	return Found ? Found->Get() : nullptr;
}

AHoamatPerson* UHoamatRide::GetDriver() const
{
	const FHoamatRideSeat* Seat = GetDriverSeat();
	return Seat ? GetOccupant(Seat->Id) : nullptr;
}

void UHoamatRide::SetOccupant(FName Seat, AHoamatPerson* Person)
{
	if (GetOccupant(Seat) == Person)
	{
		return;
	}
	People.Add(Seat, Person);
	const FHoamatRideSeat* Found = FindSeat(Seat);
	if (Found && Found->bDrives)
	{
		DriverChanged(Person);
	}
	OnSeatChanged.Broadcast(*this, Seat, Person);
}
