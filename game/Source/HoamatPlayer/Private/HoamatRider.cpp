#include "HoamatRider.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHands.h"
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#include "HoamatPersonCamera.h"
#include "HoamatPlayerWorld.h"

namespace
{
	constexpr float SearchReach = 320;	// from the person to the side of the vehicle
	constexpr float Around = 42;		// room between the vehicle and somebody who walks around it
	constexpr float RollingSpeed = 160;	// getting in and out normally up to here, cm/s
	constexpr float LongestWay = 25;	// seconds, with all tries
	constexpr double Obstacle = 2000;	// a way with something in it counts as this much longer, cm
	constexpr double OtherSide = 1500;	// the same for a door that is not the own one
	constexpr int32 FromHere = -1;
	constexpr int32 FirstDoor = 4;
	constexpr float JumpSpeed = 330;	// above this the person falls when leaving

	/** Does a level line cross the box? */
	bool Crosses(const FVector& A, const FVector& B, const FBox2D& Box)
	{
		return FMath::LineBoxIntersection2D(Box, FVector2D(A), FVector2D(B));
	}
}

AHoamatPerson* UHoamatRider::Person() const
{
	return CastChecked<AHoamatPerson>(GetOwner());
}

AActor* UHoamatRider::GetVehicle() const
{
	return Ride.IsValid() ? Ride->GetOwner() : nullptr;
}

bool UHoamatRider::Refuse(const TCHAR* Why)
{
	OnRefused.Broadcast(HoamatPlayerText(Why));
	return false;
}

UHoamatRide* UHoamatRider::FindRide() const
{
	const UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>();
	UHoamatRide* Best = nullptr;
	float BestDistance = SearchReach;
	const FVector Here = Person()->GetBodyLocation();
	for (const TWeakObjectPtr<UHoamatRide>& Each : World->Rides)
	{
		if (!Each.IsValid() || Each->bLocked || Each->GetOwner() == GetVehicle() || Each->GetSpeed().Size() > RollingSpeed)
		{
			continue;
		}
		const FTransform Base = Each->GetBase();
		if (FVector::DistSquared(Base.GetLocation(), Here) > FMath::Square(1200.0))
		{
			continue;
		}
		const FHoamatRideData& Data = Each->GetData();
		const FVector Seen = Base.InverseTransformPosition(Here);
		const float Distance = FMath::Sqrt(FBox(Data.Min, Data.Max).ComputeSquaredDistanceToPoint(Seen));
		if (Distance < BestDistance)
		{
			Best = Each.Get();
			BestDistance = Distance;
		}
	}
	return Best;
}

bool UHoamatRider::FindRoom(const UHoamatRide& Of, const FVector& Beside, FVector& Feet, bool bFromInside) const
{
	const AHoamatPerson& Who = *Person();
	const UCapsuleComponent* Capsule = Who.GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float Half = Who.GetDefaultHalfHeight();
	const FTransform Base = Of.GetBase();
	// upright, however the vehicle lies
	const FTransform Level(FRotator(0, Base.Rotator().Yaw, 0), Base.GetLocation());
	const FVector Point = Level.TransformPosition(FVector(Beside.X, Beside.Y, 0));

	FCollisionQueryParams Query(NAME_None, false, &Who);
	const FCollisionResponseParams Response(Capsule->GetCollisionResponseToChannels());
	FCollisionQueryParams Beyond = Query;
	Beyond.AddIgnoredActor(Of.GetOwner());
	const UWorld* World = GetWorld();
	FHitResult Ground;
	if (!World->LineTraceSingleByChannel(Ground, Point + FVector(0, 0, 130), Point - FVector(0, 0, 170), ECC_Pawn, Beyond, Response)
		|| Ground.bStartPenetrating || Ground.ImpactNormal.Z < 0.62f)
	{
		return false;
	}
	Feet = Ground.ImpactPoint;
	if (Who.GetPersonMovement()->WaterAt(Feet) > FHoamatPlayerSettings::Get().Move.WadeDepth)
	{
		return false;
	}
	// on a slope the round end of the capsule needs a little more height
	const float Raise = 3 + Radius * (1 / Ground.ImpactNormal.Z - 1);
	const FVector Middle = Feet + FVector(0, 0, Half + Raise);
	if (World->OverlapBlockingTestByChannel(Middle, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius - 2, Half - 2), Query, Response))
	{
		return false;
	}
	if (bFromInside)
	{
		// no wall between the vehicle and the place
		const FHoamatRideData& Data = Of.GetData();
		const FVector Side(FMath::Clamp(Beside.X, Data.Min.X, Data.Max.X), FMath::Clamp(Beside.Y, Data.Min.Y, Data.Max.Y), 0);
		const FVector From = Level.TransformPosition(Side * 0.6) + FVector(0, 0, 90);
		FHitResult Wall;
		if (World->SweepSingleByChannel(Wall, From, Middle, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(15), Beyond, Response))
		{
			return false;
		}
	}
	return true;
}

bool UHoamatRider::IsWayFree(const FVector& From, const FVector& To) const
{
	const AHoamatPerson& Who = *Person();
	const UCapsuleComponent* Capsule = Who.GetCapsuleComponent();
	const float Step = FHoamatPlayerSettings::Get().Move.StepHeight;
	const float Radius = Capsule->GetScaledCapsuleRadius() - 4;
	// the lower end is raised, so that kerbs and slopes do not count as walls
	const float Half = FMath::Max(Radius, Who.GetDefaultHalfHeight() - Step / 2 - 2);
	const FTransform Base = Ride->GetBase();
	const FVector A = Base.TransformPosition(From);
	const FVector B = Base.TransformPosition(To);
	FCollisionQueryParams Query(NAME_None, false, &Who);
	Query.AddIgnoredActor(Ride->GetOwner());
	const FCollisionResponseParams Response(Capsule->GetCollisionResponseToChannels());
	const UWorld* World = GetWorld();
	const int32 Count = FMath::Max(1, FMath::CeilToInt32(FVector::Dist2D(A, B) / 25));
	double Height = Who.GetBodyLocation().Z;
	FVector Before = A;
	for (int32 Index = 0; Index <= Count; ++Index)
	{
		FVector At = FMath::Lerp(A, B, double(Index) / Count);
		At.Z = Index == 0 ? FMath::Max(Height, A.Z) : Height;
		FHitResult Ground;
		if (!World->LineTraceSingleByChannel(Ground, At + FVector(0, 0, 110), At - FVector(0, 0, 260), ECC_Pawn, Query, Response)
			|| Ground.bStartPenetrating || (Index > 0 && Ground.ImpactPoint.Z - Height > Step))
		{
			return false;
		}
		Height = Ground.ImpactPoint.Z;
		const FVector Middle(At.X, At.Y, Height + Step + 4 + Half);
		FHitResult Wall;
		if (Index > 0 && World->SweepSingleByChannel(Wall, FVector(Before.X, Before.Y, FMath::Max(Before.Z, Middle.Z)), Middle, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, Half), Query, Response))
		{
			return false;
		}
		Before = Middle;
	}
	return true;
}

bool UHoamatRider::PlanWay()
{
	const FHoamatRideData& Data = Ride->GetData();
	const FHoamatRideSeat* Wanted = Ride->FindSeat(Seat);
	const FVector Start = Ride->GetBase().InverseTransformPosition(Person()->GetBodyLocation());
	const FVector2D Room(Around, Around);
	const FBox2D Keep(FVector2D(Data.Min) - Room * 0.7, FVector2D(Data.Max) + Room * 0.7);
	// who stands right beside the vehicle only must not walk through it
	FBox2D KeepStart = Keep;
	if (Keep.IsInside(FVector2D(Start)))
	{
		KeepStart = FBox2D(FVector2D(Data.Min) + Room / 4, FVector2D(Data.Max) - Room / 4);
	}
	const bool bInside = KeepStart.IsInside(FVector2D(Start));
	const FVector2D Low = FVector2D(Data.Min) - Room;
	const FVector2D High = FVector2D(Data.Max) + Room;
	TArray<FVector> Points = { FVector(Low.X, Low.Y, 0), FVector(High.X, Low.Y, 0), FVector(High.X, High.Y, 0), FVector(Low.X, High.Y, 0) };
	for (const FHoamatRideSeat& Each : Data.Seats)
	{
		Points.Add(Each.Door);
	}

	// length of a part of the way; one with something in it counts as very long, but it may be a mistake
	TMap<FIntPoint, double> Known;
	const auto Length = [&](int32 From, int32 To)
	{
		if (const double* Found = Known.Find({ From, To }))
		{
			return *Found;
		}
		const FVector& A = From == FromHere ? Start : Points[From];
		const double Out = FVector::Dist2D(A, Points[To]) + (IsWayFree(A, Points[To]) ? 0 : Obstacle);
		return Known.Add({ From, To }, Out);
	};
	const auto Passes = [&](int32 From, int32 To)
	{
		return !Failed.Contains({ From, To })
			&& !(From == FromHere ? !bInside && Crosses(Start, Points[To], KeepStart) : Crosses(Points[From], Points[To], Keep));
	};

	// after getting stuck the nearest door is good, and nothing that looks shut is tried again
	const bool bStuck = Failed.Num() > 0;
	const double Aside = bStuck ? 300 : OtherSide;
	double Best = UE_BIG_NUMBER;
	for (int32 Index = 0; Index < Data.Seats.Num(); ++Index)
	{
		const FHoamatRideSeat& Each = Data.Seats[Index];
		FVector Feet;
		// a driver is pulled out through his own door only
		if ((&Each != Wanted && (Victim.IsValid() || Ride->GetOccupant(Each.Id))) || !FindRoom(*Ride, Each.Door, Feet, true))
		{
			continue;
		}
		const int32 Door = FirstDoor + Index;
		const double Extra = &Each == Wanted ? 0 : Aside + (Each.Door.Y * Wanted->Door.Y < 0 ? 0 : 200);
		const auto Take = [&](const TArray<int32>& Try, double Cost)
		{
			if (Cost < Best)
			{
				Best = Cost;
				Stops = Try;
				DoorSeat = Each.Id;
			}
		};
		const auto Allowed = [&](int32 From, int32 To) { return Passes(From, To) && !(bStuck && Length(From, To) >= Obstacle); };
		if (Allowed(FromHere, Door))
		{
			Take({ FromHere, Door }, Extra + Length(FromHere, Door));
		}
		for (int32 First = 0; First < 4; ++First)
		{
			for (const int32 Way : { 1, 3 })
			{
				// from corner to corner, until the door is in sight
				TArray<int32> Try = { FromHere, First };
				while (Try.Num() < 5 && !Passes(Try.Last(), Door))
				{
					Try.Add((Try.Last() + Way) % 4);
				}
				Try.Add(Door);
				double Cost = Extra;
				bool bPasses = true;
				for (int32 At = 1; At < Try.Num() && bPasses && Cost < Best; ++At)
				{
					bPasses = Allowed(Try[At - 1], Try[At]);
					Cost += bPasses ? Length(Try[At - 1], Try[At]) : 0;
				}
				if (bPasses)
				{
					Take(Try, Cost);
				}
			}
		}
	}
	if (Best == UE_BIG_NUMBER)
	{
		return false;
	}
	Path.Reset();
	for (int32 At = 1; At < Stops.Num(); ++At)
	{
		Path.Add(Points[Stops[At]]);
	}
	StuckSeconds = 0;
	Nearest = UE_BIG_NUMBER;
	return true;
}

bool UHoamatRider::Enter(UHoamatRide* NewRide)
{
	AHoamatPerson& Who = *Person();
	if (Riding != EHoamatRiding::None || !NewRide || Who.GetPersonState() != EHoamatPersonState::OnFoot || Who.GetPersonMovement()->IsClimbing())
	{
		return false;
	}
	if (NewRide->bLocked)
	{
		return Refuse(TEXT("ride.locked"));
	}
	if (NewRide->GetSpeed().Size() > RollingSpeed)
	{
		return Refuse(TEXT("ride.moving"));
	}
	// the driver's seat first, then any free one
	const FHoamatRideData& Data = NewRide->GetData();
	const FHoamatRideSeat* Wanted = NewRide->GetDriverSeat();
	AHoamatPerson* Driver = NewRide->GetDriver();
	const bool bSimple = !Driver && NewRide->HasSimpleDriver(false);
	Victim = nullptr;
	if (Driver || bSimple)
	{
		// taking a car from somebody, but never with a child in it
		for (const FHoamatRideSeat& Each : Data.Seats)
		{
			if (UHoamatHealth::IsProtected(NewRide->GetOccupant(Each.Id)))
			{
				return Refuse(TEXT("ride.child"));
			}
		}
		if (UHoamatHealth::IsProtected(NewRide->GetOwner()))
		{
			return Refuse(TEXT("ride.child"));
		}
		FVector Beside;
		if (!Wanted || !FindRoom(*NewRide, Wanted->Door, Beside, true))
		{
			return Refuse(TEXT("ride.blocked"));
		}
		if (bSimple && NewRide->HasSimpleDriver(true))
		{
			Driver = NewRide->GetDriver();
		}
		Victim = Driver;
	}
	else
	{
		Wanted = nullptr;
	}
	for (const FHoamatRideSeat& Each : Data.Seats)
	{
		if (!Victim.IsValid() && !NewRide->GetOccupant(Each.Id) && (!Wanted || (Each.bDrives && !Wanted->bDrives)))
		{
			Wanted = &Each;
		}
	}
	if (!Wanted)
	{
		return Refuse(TEXT("ride.full"));
	}
	Ride = NewRide;
	Seat = Wanted->Id;
	Failed.Reset();
	// its own door, or another one if that is shut in
	if (!PlanWay())
	{
		UE_LOG(LogTemp, Display, TEXT("Getting into %s: no door with room and a way to it"), *NewRide->GetOwner()->GetName());
		Ride.Reset();
		Victim = nullptr;
		return Refuse(TEXT("ride.blocked"));
	}
	Who.GetHands()->Drop();
	Seconds = 0;
	Riding = EHoamatRiding::Coming;
	return true;
}

void UHoamatRider::Come(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	Seconds += DeltaSeconds;
	const FTransform Base = Ride->GetBase();
	const FString Name = Ride->GetOwner()->GetName();
	if (Who.GetPersonState() != EHoamatPersonState::OnFoot || (Seconds > 0.35f && Who.GetWish().Size() > 0.4))
	{
		// fell over, or the player wants to go somewhere else
		LetGo();
		return;
	}
	if (Ride->GetSpeed().Size() > RollingSpeed)
	{
		UE_LOG(LogTemp, Display, TEXT("Getting into %s: it drove away"), *Name);
		LetGo();
		Refuse(TEXT("ride.moving"));
		return;
	}
	if (Seconds > LongestWay || Path.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("Getting into %s: not there after %.0f s, on the way to the door of %s"), *Name, Seconds, *DoorSeat.ToString());
		LetGo();
		Refuse(TEXT("ride.blocked"));
		return;
	}
	const FVector Target = Base.TransformPosition(Path[0]);
	const FVector Way = (Target - Who.GetBodyLocation()) * FVector(1, 1, 0);
	const float Distance = Way.Size();
	const float Reach = Path.Num() > 1 ? 35 : 16;
	// a person who slips to and fro moves as well, so only coming nearer counts
	const bool bNearer = Distance < Nearest - 4;
	Nearest = bNearer ? Distance : Nearest;
	StuckSeconds = bNearer ? 0 : StuckSeconds + DeltaSeconds;
	if (Distance < Reach || (Path.Num() == 1 && Distance < 45 && StuckSeconds > 0.3f))
	{
		Path.RemoveAt(0);
		Stops.RemoveAt(0);
		StuckSeconds = 0;
		Nearest = UE_BIG_NUMBER;
		if (Path.IsEmpty())
		{
			StartGettingIn();
		}
		return;
	}
	if (StuckSeconds > 0.9f)
	{
		// another way round, or another door
		const FName Old = DoorSeat;
		Failed.Add({ FromHere, Stops[1] });
		Failed.Add({ Stops[0], Stops[1] });
		const bool bAgain = PlanWay();
		UE_LOG(LogTemp, Display, TEXT("Getting into %s: stuck at %s on the way to the door of %s, %.0f cm missing, %s"), *Name, *Who.GetBodyLocation().ToCompactString(), *Old.ToString(), Distance,
			!bAgain ? TEXT("no other way") : DoorSeat == Old ? TEXT("tries another way") : TEXT("tries another door"));
		if (!bAgain)
		{
			LetGo();
			Refuse(TEXT("ride.blocked"));
		}
		return;
	}
	const float Slow = Path.Num() > 1 ? 1 : FMath::Clamp(Distance / 110, 0.3f, 1.f);
	Who.AddMovementInput(Way.GetSafeNormal(), Slow);
	Who.LookAt(Base.TransformPosition(Ride->FindSeat(Seat)->Hip + FVector(0, 0, 40)));
}

void UHoamatRider::Take(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	AHoamatPerson* Driver = Victim.Get();
	const FHoamatRideSeat* Door = Ride->FindSeat(DoorSeat);
	if (!Driver || !Door || Who.GetPersonState() != EHoamatPersonState::OnFoot || Ride->GetSpeed().Size() > RollingSpeed)
	{
		LetGo();
		return;
	}
	const float Before = PullTime;
	PullTime += DeltaSeconds;
	const FTransform Base = Ride->GetBase();
	// faces the seat, opens the door, reaches in
	const FVector ToSeat = Base.TransformPosition(Ride->FindSeat(Seat)->Hip) - Who.GetActorLocation();
	Who.SetActorRotation(FMath::RInterpTo(Who.GetActorRotation(), FRotator(0, ToSeat.Rotation().Yaw, 0), DeltaSeconds, 9));
	Ride->OnDoorMoved.Broadcast(*Ride, DoorSeat, FMath::SmoothStep(0.15f, 0.5f, PullTime));
	if (Before < 0.6f && PullTime >= 0.6f)
	{
		Who.GetHands()->Reach();
	}
	if (Before < 0.85f && PullTime >= 0.85f)
	{
		const float Side = Door->Door.Y < 0 ? -1 : 1;
		// lands behind the one who pulls, towards the back of the vehicle
		FVector Feet;
		if (!FindRoom(*Ride, Door->Door + FVector(-95, Side * 25, 0), Feet, false) && !FindRoom(*Ride, Door->Door + FVector(95, Side * 25, 0), Feet, false))
		{
			Feet = Who.GetBodyLocation() + Base.TransformVectorNoScale(FVector(0, Side * 60, 0));
		}
		UHoamatRide* Taken = Ride.Get();
		Driver->GetRider()->PulledOut(Feet, Base.TransformVectorNoScale(FVector(-60, Side * 170, 40)), &Who);
		Taken->OnTaken.Broadcast(*Taken, *Driver, Who);
		GetWorld()->GetSubsystem<UHoamatPlayerWorld>()->OnDanger.Broadcast(Feet, 2500, &Who);
	}
	if (PullTime > 1.4f)
	{
		Victim = nullptr;
		StartGettingIn();
	}
}

void UHoamatRider::PulledOut(const FVector& Feet, const FVector& Velocity, AActor* By)
{
	AHoamatPerson& Who = *Person();
	APawn* Vehicle = Cast<APawn>(GetVehicle());
	APlayerController* Driver = Vehicle ? Vehicle->GetController<APlayerController>() : nullptr;
	LetGo();
	if (Driver && Driver == Player.Get())
	{
		GiveControl(&Who);
	}
	Who.Release(Feet, Who.GetActorRotation().Yaw);
	Who.FallOver(Velocity, By);
}

void UHoamatRider::StartGettingIn()
{
	if (Victim.IsValid() && Ride->GetOccupant(Seat) == Victim.Get())
	{
		Riding = EHoamatRiding::Taking;
		PullTime = 0;
		Person()->GetPersonMovement()->StopMovementImmediately();
		return;
	}
	if (Ride->GetOccupant(Seat))
	{
		LetGo();
		Refuse(TEXT("ride.full"));
		return;
	}
	AHoamatPerson& Who = *Person();
	Outside = FTransform(Who.GetActorQuat(), Who.GetBodyLocation()).GetRelativeTransform(Ride->GetBase());
	Who.Hold();
	Ride->SetOccupant(Seat, &Who);
	Riding = EHoamatRiding::GettingIn;
	Alpha = 0;
	Attach(Outside);
}

FTransform UHoamatRider::SeatPlace(const FHoamatRideSeat& Of) const
{
	return FTransform(Of.Hip - FHoamatPlayerSettings::Get().Stance(Of.Stance).Pelvis);
}

FHoamatStance UHoamatRider::SeatStance(const FHoamatRideSeat& Of) const
{
	FHoamatStance Out = FHoamatPlayerSettings::Get().Stance(Of.Stance);
	if (!Of.bDrives)
	{
		return Out;
	}
	// hands on the wheel, turning with it
	const FHoamatRideData& Data = Ride->GetData();
	const FVector Middle = Data.Wheel - SeatPlace(Of).GetLocation();
	const float Turn = Steering * Data.WheelTurn;
	if (Data.bHandlebar)
	{
		// the steering axis leans back, so the grip on the outer side of the bend also rises
		const FVector Axis = FRotator(Data.WheelTilt, 0, 0).RotateVector(FVector::UpVector);
		const FVector Side = FQuat(Axis, FMath::DegreesToRadians(Turn)).RotateVector(FVector::RightVector);
		Out.HandL = Middle - Side * Data.WheelRadius;
		Out.HandR = Middle + Side * Data.WheelRadius;
		Out.Grip = 1;
		Out.BarL = Side;
		Out.BarR = -Side;
		return Out;
	}
	const FVector Top = FRotator(-Data.WheelTilt, 0, 0).RotateVector(FVector::UpVector);
	const auto Rim = [&](float Degrees)
	{
		const float Angle = FMath::DegreesToRadians(Degrees);
		return Middle + (Top * FMath::Cos(Angle) + FVector::RightVector * FMath::Sin(Angle)) * Data.WheelRadius;
	};
	Out.HandL = Rim(Turn - 80);
	Out.HandR = Rim(Turn + 80);
	const auto Along = [&](float Degrees)
	{
		const float Angle = FMath::DegreesToRadians(Degrees);
		return FVector::RightVector * FMath::Cos(Angle) - Top * FMath::Sin(Angle);
	};
	Out.Grip = 1;
	Out.BarL = Along(Turn - 80);
	Out.BarR = -Along(Turn + 80);
	return Out;
}

void UHoamatRider::Attach(const FTransform& FeetInRide)
{
	AHoamatPerson& Who = *Person();
	USceneComponent* Root = GetVehicle()->GetRootComponent();
	if (Who.GetRootComponent()->GetAttachParent() != Root)
	{
		Who.AttachToComponent(Root, FAttachmentTransformRules::KeepWorldTransform);
	}
	const FTransform World = FeetInRide * Ride->GetBase();
	const FVector Middle = World.TransformPositionNoScale(FVector(0, 0, Who.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
	Who.SetActorLocationAndRotation(Middle, World.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
}

void UHoamatRider::Pose(float At)
{
	AHoamatPerson& Who = *Person();
	const FHoamatRideSeat* To = Ride->FindSeat(Seat);
	const FHoamatRideSeat* Door = Ride->FindSeat(DoorSeat);
	if (!To || !Door)
	{
		return;
	}
	static const FHoamatMount Plain;
	const FHoamatMount* Mount = FHoamatRideBook::Get().Mounts.Find(Door->Mount);
	const FHoamatMountKey Key = (Mount ? *Mount : Plain).Sample(At);

	const FTransform Inside = SeatPlace(*To);
	// at the door the person turns to the vehicle or to its front first
	const float DoorYaw = Mount && Mount->bFacing ? (Door->Door.Y < 0 ? 90 : -90) : 0;
	const FQuat Turned = FQuat::Slerp(Outside.GetRotation(), FRotator(0, DoorYaw, 0).Quaternion(), FMath::SmoothStep(0.f, 0.2f, At));
	FTransform Place(FQuat::Slerp(Turned, Inside.GetRotation(), Key.Along), FMath::Lerp(Outside.GetLocation(), Inside.GetLocation(), Key.Along) + FVector(0, 0, Key.Up));
	Attach(Place);

	const auto Seen = [&Place](const FVector& Point) { return Place.InverseTransformPositionNoScale(Point); };
	const FHoamatStance& Stand = FHoamatPlayerSettings::Get().Stance(TEXT("stand"));
	FHoamatStance Out = FHoamatStance::Mix(Stand, SeatStance(*To), Key.Sit);
	const float Side = Door->Door.Y < 0 ? -1 : 1;
	if (Key.Hold > 0)
	{
		FVector& Hand = Side < 0 ? Out.HandR : Out.HandL;
		Hand = FMath::Lerp(Hand, Seen(Door->Handle), Key.Hold);
	}
	if (Key.LegOver > 0)
	{
		// the leg on the far side goes over the back
		FVector& Foot = Side < 0 ? Out.FootR : Out.FootL;
		Foot += FVector(-22 * FMath::Min(1.f, Key.LegOver / 50), 0, Key.LegOver);
	}
	const float Busy = FMath::Max(Key.Sit, FMath::Max(Key.Hold, FMath::Min(1.f, Key.LegOver / 20)));
	Who.SetStance(Out, FMath::Clamp(Busy * 1.5f, 0.f, 1.f));
	Ride->OnDoorMoved.Broadcast(*Ride, DoorSeat, Key.Door);
}

void UHoamatRider::GiveControl(APawn* To)
{
	APlayerController* Who = Player.Get();
	if (!Who || !To || Who->GetPawn() == To)
	{
		return;
	}
	const FRotator Looking = Who->PlayerCameraManager ? Who->PlayerCameraManager->GetCameraRotation() : Who->GetControlRotation();
	// the camera glides from one pawn to the other instead of jumping
	const bool bManaged = Who->bAutoManageActiveCameraTarget;
	Who->bAutoManageActiveCameraTarget = false;
	Who->Possess(To);
	Who->bAutoManageActiveCameraTarget = bManaged;
	Who->SetControlRotation(FRotator(FMath::Clamp(FRotator::NormalizeAxis(Looking.Pitch), -40.0, 20.0), Looking.Yaw, 0));
	Who->SetViewTargetWithBlend(To, FHoamatPlayerSettings::Get().Camera.VehicleBlendSeconds, VTBlend_Cubic, 0, true);
}

bool UHoamatRider::SitIn(UHoamatRide* NewRide, FName NewSeat)
{
	const FHoamatRideSeat* To = !NewRide ? nullptr : NewSeat.IsNone() ? NewRide->GetDriverSeat() : NewRide->FindSeat(NewSeat);
	if (!To || (NewRide->GetOccupant(To->Id) && NewRide->GetOccupant(To->Id) != Person()))
	{
		return false;
	}
	LetGo();
	AHoamatPerson& Who = *Person();
	if (APlayerController* Control = Who.GetController<APlayerController>())
	{
		Player = Control;
	}
	else if (const APawn* Vehicle = Cast<APawn>(NewRide->GetOwner()))
	{
		Player = Vehicle->GetController<APlayerController>();
	}
	Ride = NewRide;
	Seat = DoorSeat = To->Id;
	Outside = FTransform(To->Door);
	Who.Hold();
	Ride->SetOccupant(Seat, &Who);
	Riding = EHoamatRiding::Riding;
	Alpha = 1;
	Pose(1);
	if (To->bDrives)
	{
		GiveControl(Cast<APawn>(Ride->GetOwner()));
	}
	return true;
}

bool UHoamatRider::Leave()
{
	if (Riding != EHoamatRiding::Riding || !Ride.IsValid())
	{
		return false;
	}
	AHoamatPerson& Who = *Person();
	const FHoamatRideData& Data = Ride->GetData();
	const FHoamatRideSeat* From = Ride->FindSeat(Seat);
	const FVector Speed = Ride->GetSpeed();

	// own door, other doors, behind, in front
	TArray<FVector> Places = { From->Door };
	TArray<FName> Doors = { From->Id };
	for (const FHoamatRideSeat& Each : Data.Seats)
	{
		if (Each.Id != From->Id)
		{
			Places.Add(Each.Door);
			Doors.Add(Each.Id);
		}
	}
	Places.Append({ FVector(Data.Min.X - 45, 0, 0), FVector(Data.Max.X + 45, 0, 0) });
	Doors.Append({ From->Id, From->Id });
	FVector Feet;
	int32 Free = 0;
	while (Free < Places.Num() && !FindRoom(*Ride, Places[Free], Feet, true))
	{
		++Free;
	}
	if (Free == Places.Num())
	{
		return Refuse(TEXT("ride.noroom"));
	}

	const FTransform Base = Ride->GetBase();
	if (Speed.Size() > JumpSpeed)
	{
		// jumps to the side and rolls
		const FVector Aside = Base.TransformVectorNoScale(FVector(0, Places[Free].Y < 0 ? -1 : 1, 0));
		UHoamatRide* Old = Ride.Get();
		LetGo();
		GiveControl(&Who);
		Who.Release(Feet, Speed.Rotation().Yaw);
		// the vehicle must not run over whoever just left it in the same frame
		Who.FallOver(Speed * 0.75 + Aside * 260 + FVector(0, 0, 130), Old->GetOwner());
		return true;
	}

	DoorSeat = Doors[Free];
	Outside = FTransform(FRotator(0, Base.Rotator().Yaw, 0).Quaternion(), Feet).GetRelativeTransform(Base);
	Riding = EHoamatRiding::GettingOut;
	Alpha = 1;
	if (From->bDrives)
	{
		Ride->DriverChanged(nullptr);
		GiveControl(&Who);
	}
	return true;
}

void UHoamatRider::Detach(const FVector& Feet, float Yaw)
{
	LetGo();
	Person()->Release(Feet, Yaw);
}

void UHoamatRider::LetGo()
{
	AHoamatPerson& Who = *Person();
	UHoamatRide* Old = Ride.Get();
	const EHoamatRiding Was = Riding;
	Ride.Reset();
	Riding = EHoamatRiding::None;
	Path.Reset();
	Victim = nullptr;
	if (Was == EHoamatRiding::None || Was == EHoamatRiding::Coming || Was == EHoamatRiding::Taking)
	{
		if (Was == EHoamatRiding::Taking && Old)
		{
			Old->OnDoorMoved.Broadcast(*Old, DoorSeat, 0);
		}
		return;
	}
	if (Who.GetRootComponent()->GetAttachParent())
	{
		Who.DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	Who.SetActorRotation(FRotator(0, Who.GetActorRotation().Yaw, 0));
	Who.SetStance(FHoamatStance(), 0);
	if (Old)
	{
		Old->OnDoorMoved.Broadcast(*Old, DoorSeat, 0);
		if (Old->GetOccupant(Seat) == &Who)
		{
			Old->SetOccupant(Seat, nullptr);
		}
	}
}

void UHoamatRider::Update(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	if (APlayerController* Control = Who.GetController<APlayerController>())
	{
		Player = Control;
	}
	if (Riding == EHoamatRiding::None)
	{
		return;
	}
	if (!Ride.IsValid())
	{
		// the vehicle is gone: into the one the player has now, or back on the feet
		const APlayerController* Control = Player.Get();
		UHoamatRide* Now = Control ? UHoamatRide::Of(Control->GetPawn()) : nullptr;
		const bool bWasIn = Riding != EHoamatRiding::Coming && Riding != EHoamatRiding::Taking;
		LetGo();
		if (bWasIn && !(Now && !Now->GetDriver() && SitIn(Now)))
		{
			Who.Release(Who.GetBodyLocation(), Who.GetActorRotation().Yaw);
			GiveControl(&Who);
		}
		return;
	}

	const FHoamatRideSeat* At = Ride->FindSeat(DoorSeat);
	const FHoamatMount* Mount = At ? FHoamatRideBook::Get().Mounts.Find(At->Mount) : nullptr;
	Steering = FMath::FInterpTo(Steering, Ride->GetSteering(), DeltaSeconds, 9);
	switch (Riding)
	{
	case EHoamatRiding::Coming:
		Come(DeltaSeconds);
		break;

	case EHoamatRiding::Taking:
		Take(DeltaSeconds);
		break;

	case EHoamatRiding::GettingIn:
		Alpha += DeltaSeconds / FMath::Max(0.1f, Mount ? Mount->InSeconds : 1.5f);
		if (Alpha >= 1)
		{
			Alpha = 1;
			Riding = EHoamatRiding::Riding;
			Pose(1);
			if (const FHoamatRideSeat* Taken = Ride->FindSeat(Seat); Taken && Taken->bDrives && Who.GetController())
			{
				GiveControl(Cast<APawn>(Ride->GetOwner()));
			}
			break;
		}
		Pose(Alpha);
		break;

	case EHoamatRiding::Riding:
	{
		if (const FHoamatRideSeat* Taken = Ride->FindSeat(Seat))
		{
			Who.SetStance(SeatStance(*Taken), 1);
		}
		break;
	}

	case EHoamatRiding::GettingOut:
		Alpha -= DeltaSeconds / FMath::Max(0.1f, Mount ? Mount->OutSeconds : 1.2f);
		if (Alpha <= 0)
		{
			const FTransform Place = Outside * Ride->GetBase();
			FVector Feet = Place.GetLocation();
			// the vehicle may have rolled since the door was opened
			const FHoamatRideData& Data = Ride->GetData();
			TArray<FVector> Places = { Outside.GetLocation() };
			for (const FHoamatRideSeat& Each : Data.Seats)
			{
				Places.Add(Each.Door);
			}
			Places.Append({ FVector(Data.Min.X - 45, 0, 0), FVector(Data.Max.X + 45, 0, 0) });
			for (const FVector& Beside : Places)
			{
				if (FindRoom(*Ride, Beside, Feet, true))
				{
					break;
				}
			}
			Detach(Feet, Place.Rotator().Yaw);
			break;
		}
		Pose(Alpha);
		break;

	default:
		break;
	}
}
