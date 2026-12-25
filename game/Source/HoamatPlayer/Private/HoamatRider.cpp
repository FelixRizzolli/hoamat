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

TArray<FVector> UHoamatRider::FindPath(const UHoamatRide& To, const FVector& Door) const
{
	const FHoamatRideData& Data = To.GetData();
	const FVector Start = To.GetBase().InverseTransformPosition(Person()->GetBodyLocation());
	const FVector2D Room(Around, Around);
	const FBox2D Keep(FVector2D(Data.Min) - Room * 0.7, FVector2D(Data.Max) + Room * 0.7);
	const FVector2D Low = FVector2D(Data.Min) - Room;
	const FVector2D High = FVector2D(Data.Max) + Room;
	const FVector Corners[4] = { FVector(Low.X, Low.Y, 0), FVector(High.X, Low.Y, 0), FVector(High.X, High.Y, 0), FVector(Low.X, High.Y, 0) };
	if (!Crosses(Start, Door, Keep))
	{
		return { Door };
	}
	TArray<FVector> Best;
	double Shortest = UE_BIG_NUMBER;
	for (int32 First = 0; First < 4; ++First)
	{
		if (Crosses(Start, Corners[First], Keep))
		{
			continue;
		}
		for (const int32 Way : { 1, 3 })
		{
			// from corner to corner, until the door is in sight
			TArray<FVector> Try;
			double Length = FVector::Dist2D(Start, Corners[First]);
			int32 At = First;
			Try.Add(Corners[At]);
			while (Try.Num() < 4 && Crosses(Corners[At], Door, Keep))
			{
				const int32 Next = (At + Way) % 4;
				Length += FVector::Dist2D(Corners[At], Corners[Next]);
				At = Next;
				Try.Add(Corners[At]);
			}
			Length += FVector::Dist2D(Corners[At], Door);
			Try.Add(Door);
			if (Length < Shortest)
			{
				Shortest = Length;
				Best = Try;
			}
		}
	}
	return Best.Num() ? Best : TArray<FVector>{ Door };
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
	// its own door, or the shortest way through another one
	const FHoamatRideSeat* Through = nullptr;
	FVector Feet;
	if (FindRoom(*NewRide, Wanted->Door, Feet, true))
	{
		Through = Wanted;
	}
	else
	{
		for (const FHoamatRideSeat& Each : Data.Seats)
		{
			if (!NewRide->GetOccupant(Each.Id) && FindRoom(*NewRide, Each.Door, Feet, true))
			{
				Through = &Each;
				break;
			}
		}
	}
	if (!Through)
	{
		return Refuse(TEXT("ride.blocked"));
	}
	Who.GetHands()->Drop();
	Ride = NewRide;
	Seat = Wanted->Id;
	DoorSeat = Through->Id;
	Path = FindPath(*NewRide, Through->Door);
	Seconds = 0;
	StuckSeconds = 0;
	Riding = EHoamatRiding::Coming;
	return true;
}

void UHoamatRider::Come(float DeltaSeconds)
{
	AHoamatPerson& Who = *Person();
	Seconds += DeltaSeconds;
	const FTransform Base = Ride->GetBase();
	const bool bChanged = Who.GetPersonState() != EHoamatPersonState::OnFoot || (Seconds > 0.35f && Who.GetWish().Size() > 0.4);
	if (bChanged || Ride->GetSpeed().Size() > RollingSpeed || Seconds > 9 || Path.IsEmpty())
	{
		LetGo();
		return;
	}
	const FVector Target = Base.TransformPosition(Path[0]);
	const FVector Way = (Target - Who.GetBodyLocation()) * FVector(1, 1, 0);
	const float Distance = Way.Size();
	const float Reach = Path.Num() > 1 ? 35 : 16;
	StuckSeconds = Who.GetVelocity().Size2D() < 20 ? StuckSeconds + DeltaSeconds : 0;
	if (Distance < Reach || (Path.Num() == 1 && Distance < 45 && StuckSeconds > 0.3f))
	{
		Path.RemoveAt(0);
		StuckSeconds = 0;
		if (Path.IsEmpty())
		{
			StartGettingIn();
		}
		return;
	}
	if (StuckSeconds > 0.9f)
	{
		LetGo();
		Refuse(TEXT("ride.blocked"));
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
