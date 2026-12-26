#include "HoamatGameMode.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "HoamatPlayerController.h"
#include "HoamatPlayerControls.h"
#include "HoamatProgress.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** A saved vehicle this far above or below the ground stood on ground that has been changed */
	constexpr float MovedGround = 100;

	bool IsRoad(const FHitResult& Hit)
	{
		const UStaticMeshComponent* Component = Cast<UStaticMeshComponent>(Hit.GetComponent());
		const FString Mesh = Component && Component->GetStaticMesh() ? Component->GetStaticMesh()->GetName() : FString();
		return Mesh.StartsWith(TEXT("SM_Road")) || Mesh.StartsWith(TEXT("SM_Bridge"));
	}

	/** Height of the ground at a point, searched from a little above it */
	bool FindGround(const UWorld* World, const FVector& Near, FVector& Ground, bool* bOnRoad = nullptr, const AActor* Ignored = nullptr)
	{
		FHitResult Hit;
		const FCollisionQueryParams Query(NAME_None, true, Ignored);
		if (!World->LineTraceSingleByChannel(Hit, Near + FVector(0, 0, 300), Near - FVector(0, 0, 1000), ECC_Visibility, Query))
		{
			return false;
		}
		Ground = Hit.ImpactPoint;
		if (bOnRoad)
		{
			*bOnRoad = IsRoad(Hit);
		}
		return true;
	}

	/** How far the road goes from a point in one direction */
	float RoadLength(const UWorld* World, FVector From, const FVector& Direction, float Step, float Reach)
	{
		float Length = 0;
		while (Length < Reach)
		{
			FVector Ground;
			bool bRoad = false;
			if (!FindGround(World, From + Direction * Step, Ground, &bRoad) || !bRoad)
			{
				break;
			}
			From = Ground;
			Length += Step;
		}
		return Length;
	}

	/** Turns a point near a road into a place in the right hand lane, facing along the road */
	void AlignToRoad(const UWorld* World, FVector& Ground, FRotator& Facing)
	{
		bool bRoad = false;
		if (!FindGround(World, Ground, Ground, &bRoad) || !bRoad)
		{
			return;
		}

		float Best = 0;
		float Yaw = Facing.Yaw;
		for (int32 Angle = 0; Angle < 180; Angle += 3)
		{
			const FVector Direction = FRotator(0, Angle, 0).Vector();
			const float Ahead = RoadLength(World, Ground, Direction, 100, 4000);
			const float Behind = RoadLength(World, Ground, -Direction, 100, 4000);
			if (Ahead + Behind > Best)
			{
				Best = Ahead + Behind;
				Yaw = Ahead >= Behind ? Angle : Angle + 180;
			}
		}
		Facing = FRotator(0, Yaw, 0);

		// move to the middle of the road, then into the right hand lane
		const FVector Right = FRotator(0, Yaw + 90, 0).Vector();
		const float ToRight = RoadLength(World, Ground, Right, 25, 600);
		const float ToLeft = RoadLength(World, Ground, -Right, 25, 600);
		const float Lane = (ToRight + ToLeft) / 4;
		FindGround(World, Ground + Right * ((ToRight - ToLeft) / 2 + Lane), Ground);
	}

	/** Is the road here as wide as this in every direction? */
	bool IsRoadWide(const UWorld* World, const FVector& Ground, float Width)
	{
		for (int32 Angle = 0; Angle < 180; Angle += 15)
		{
			const FVector Direction = FRotator(0, Angle, 0).Vector();
			if (RoadLength(World, Ground, Direction, 100, Width) + RoadLength(World, Ground, -Direction, 100, Width) < Width)
			{
				return false;
			}
		}
		return true;
	}

	/** The closest place around a point in the lane of a wide road with nothing in the way. In a town the point itself can lie in a house or a narrow lane. */
	bool FindStart(const UWorld* World, const FVector2D& Near, FVector& Ground, FRotator& Facing, const AActor* Ignored)
	{
		constexpr float Step = 500;
		constexpr float Reach = 40000;
		constexpr float Width = 600;
		const FVector Room(400, 150, 100);
		const FCollisionQueryParams Query(NAME_None, true, Ignored);
		for (float Radius = 0; Radius <= Reach; Radius += Step)
		{
			const int32 Count = FMath::Max(1, FMath::CeilToInt(2 * PI * Radius / Step));
			for (int32 i = 0; i < Count; ++i)
			{
				const FVector2D At = Near + FVector2D(Radius, 0).GetRotated(360.f * i / Count);
				FHitResult Hit;
				if (!World->LineTraceSingleByChannel(Hit, FVector(At, 500000), FVector(At, -50000), ECC_Visibility, Query) || !IsRoad(Hit) || !IsRoadWide(World, Hit.ImpactPoint, Width))
				{
					continue;
				}
				FVector Place = Hit.ImpactPoint;
				FRotator Along = Facing;
				AlignToRoad(World, Place, Along);
				if (!World->OverlapBlockingTestByChannel(Place + FVector(0, 0, 170), Along.Quaternion(), ECC_Vehicle, FCollisionShape::MakeBox(Room), FCollisionQueryParams(NAME_None, false, Ignored)))
				{
					Ground = Place;
					Facing = Along;
					return true;
				}
			}
		}
		return false;
	}
}

AHoamatGameMode::AHoamatGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AHoamatPlayerController::StaticClass();

	// optional, so that the vehicle assets can be generated while it does not exist yet
	static ConstructorHelpers::FObjectFinderOptional<UHoamatVehicleCatalog> Found(TEXT("/Game/Hoamat/Vehicles/DA_VehicleCatalog.DA_VehicleCatalog"));
	Catalog = Found.Get();
}

void AHoamatGameMode::RestartPlayer(AController* Player)
{
	if (!Player)
	{
		return;
	}
	const AActor* Start = FindPlayerStart(Player);
	FVector Ground = Start ? Start->GetActorLocation() : FVector::ZeroVector;
	FRotator Facing = Start ? Start->GetActorRotation() : FRotator::ZeroRotator;
	const APlayerStart* Placed = Cast<APlayerStart>(Start);
	if (Placed && Placed->PlayerStartTag == TEXT("Exact"))
	{
		FindGround(GetWorld(), Ground, Ground);
	}
	else
	{
		AlignToRoad(GetWorld(), Ground, Facing);
	}

	if (AHoamatVehicle* Vehicle = SpawnVehicle(Current, Ground, Facing))
	{
		Drive(Player, Vehicle, Facing);
	}
}

AHoamatVehicle* AHoamatGameMode::SpawnVehicle(int32 Index, const FVector& Ground, const FRotator& Facing)
{
	if (!Catalog || !Catalog->Vehicles.IsValidIndex(Index))
	{
		UE_LOG(LogTemp, Error, TEXT("No vehicle %d in /Game/Hoamat/Vehicles/DA_VehicleCatalog"), Index);
		return nullptr;
	}
	UHoamatVehicleData* Data = Catalog->Vehicles[Index];
	const FTransform At(Facing, Ground + FVector(0, 0, Data->BoxCentre.Z + 10));
	AHoamatVehicle* Vehicle = GetWorld()->SpawnActorDeferred<AHoamatVehicle>(AHoamatVehicle::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Vehicle->Data = Data;
	Vehicle->FinishSpawning(At);
	return Vehicle;
}

void AHoamatGameMode::Drive(AController* Player, AHoamatVehicle* Vehicle, const FRotator& View)
{
	Player->Possess(Vehicle);
	Player->SetControlRotation(View);
	if (UHoamatProgressSubsystem* Progress = UHoamatProgressSubsystem::Get(this))
	{
		Progress->SetVehicle(Vehicle->Data->GetFName());
	}
}

void AHoamatGameMode::UseVehicle(AController* Player, int32 Index)
{
	AHoamatVehicle* Old = Player ? Cast<AHoamatVehicle>(Player->GetPawn()) : nullptr;
	if (!Old || !Catalog || !Catalog->Vehicles.IsValidIndex(Index))
	{
		return;
	}
	FVector Ground = Old->GetActorLocation();
	FHitResult Hit;
	FCollisionQueryParams Query(NAME_None, true, Old);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Ground + FVector(0, 0, 200), Ground - FVector(0, 0, 2000), ECC_Visibility, Query))
	{
		Ground = Hit.ImpactPoint;
	}
	const FRotator Facing(0, Old->GetActorRotation().Yaw, 0);
	Player->UnPossess();
	Old->Destroy();

	Current = Index;
	if (AHoamatVehicle* Vehicle = SpawnVehicle(Index, Ground, Facing))
	{
		Drive(Player, Vehicle, Facing);
	}
}

void AHoamatGameMode::NextVehicle(AController* Player)
{
	if (Catalog && Catalog->Vehicles.Num() > 0)
	{
		UseVehicle(Player, (Current + 1) % Catalog->Vehicles.Num());
	}
}

void AHoamatGameMode::ChooseVehicle(int32 Index)
{
	if (Index != Current)
	{
		UseVehicle(GetWorld()->GetFirstPlayerController(), Index);
	}
}

bool AHoamatGameMode::CaptureWorld(FHoamatWorldState& Out) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	if (!Pawn)
	{
		return false;
	}
	Out.PlayerLocation = Pawn->GetActorLocation();
	Out.ViewRotation = Player->GetControlRotation();
	for (TActorIterator<AHoamatVehicle> It(GetWorld()); It; ++It)
	{
		const UPrimitiveComponent* Chassis = Cast<UPrimitiveComponent>(It->GetRootComponent());
		if (!It->Data || !Chassis)
		{
			continue;
		}
		FHoamatVehicleState& Vehicle = Out.Vehicles.AddDefaulted_GetRef();
		Vehicle.Vehicle = It->Data->GetFName();
		Vehicle.DisplayName = It->Data->DisplayName.ToString();
		Vehicle.Location = It->GetActorLocation();
		Vehicle.Rotation = It->GetActorRotation();
		Vehicle.Velocity = Chassis->GetPhysicsLinearVelocity();
		Vehicle.Spin = Chassis->GetPhysicsAngularVelocityInDegrees();
		Vehicle.bDriven = *It == Pawn;
	}
	return true;
}

bool AHoamatGameMode::RestoreWorld(const FHoamatWorldState& State)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Catalog || Catalog->Vehicles.IsEmpty())
	{
		return false;
	}
	Player->UnPossess();
	for (TActorIterator<AHoamatVehicle> It(GetWorld()); It; ++It)
	{
		It->Destroy();
	}
	for (const FHoamatVehicleState& Saved : State.Vehicles)
	{
		int32 Index = Catalog->Vehicles.IndexOfByPredicate([&Saved](const UHoamatVehicleData* Data) { return Data && Data->GetFName() == Saved.Vehicle; });
		if (Index == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("The saved vehicle %s does not exist any more"), *Saved.Vehicle.ToString());
			if (!Saved.bDriven)
			{
				continue;
			}
			Index = 0;
		}
		AHoamatVehicle* Vehicle = SpawnVehicle(Index, Saved.Location, Saved.Rotation);
		if (!Vehicle)
		{
			continue;
		}
		Vehicle->SetActorLocationAndRotation(Saved.Location, Saved.Rotation, false, nullptr, ETeleportType::ResetPhysics);

		if (Saved.bDriven)
		{
			// before setting the speed: getting in stops the vehicle
			Current = Index;
			Drive(Player, Vehicle, State.ViewRotation);
		}

		// the ground may have been changed since: then onto it, without the speed
		FVector Ground;
		const FVector Bottom = Saved.Location - FVector(0, 0, Vehicle->Data->BoxCentre.Z);
		if (FindGround(GetWorld(), Bottom, Ground, nullptr, Vehicle) && FMath::Abs(Ground.Z - Bottom.Z) > MovedGround)
		{
			Vehicle->PlaceOnGround(Ground, Saved.Rotation);
		}
		else if (UPrimitiveComponent* Chassis = Cast<UPrimitiveComponent>(Vehicle->GetRootComponent()))
		{
			Chassis->SetPhysicsLinearVelocity(Saved.Velocity);
			Chassis->SetPhysicsAngularVelocityInDegrees(Saved.Spin);
		}
	}
	if (!Player->GetPawn())
	{
		// saved on foot
		FVector Ground = State.PlayerLocation;
		UHoamatPlayerControls* Legs = Player->FindComponentByClass<UHoamatPlayerControls>();
		if (Legs && !State.Driven() && FindGround(GetWorld(), State.PlayerLocation, Ground))
		{
			Legs->StartOnFoot(Ground, State.ViewRotation.Yaw);
			Player->SetControlRotation(State.ViewRotation);
		}
		else
		{
			RestartPlayer(Player);
		}
	}
	return Player->GetPawn() != nullptr;
}

bool AHoamatGameMode::StartAt(FName Vehicle, const FVector2D* Place)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const APawn* Old = Player ? Player->GetPawn() : nullptr;
	if (!Old || !Catalog)
	{
		return false;
	}
	const int32 Index = Vehicle.IsNone() ? Current
		: Catalog->Vehicles.IndexOfByPredicate([Vehicle](const UHoamatVehicleData* Data) { return Data && Data->GetFName() == Vehicle; });
	FVector Ground = Old->GetActorLocation();
	FRotator Facing(0, Old->GetActorRotation().Yaw, 0);
	if (Place)
	{
		// the houses are levels of their own and would come when the vehicle stands there already
		GetWorld()->FlushLevelStreaming(EFlushLevelStreamingType::Full);
		// the height is not known: from above the highest mountains
		FHitResult Hit;
		const FCollisionQueryParams Query(NAME_None, true, Old);
		if (!GetWorld()->LineTraceSingleByChannel(Hit, FVector(*Place, 500000), FVector(*Place, -50000), ECC_Visibility, Query))
		{
			return false;
		}
		Ground = Hit.ImpactPoint;
	}
	if (Index == INDEX_NONE)
	{
		return false;
	}
	if (AHoamatVehicle* Car = Cast<AHoamatVehicle>(Player->GetPawn()))
	{
		Player->UnPossess();
		Car->Destroy();
	}
	if (Place)
	{
		if (!FindStart(GetWorld(), *Place, Ground, Facing, nullptr))
		{
			AlignToRoad(GetWorld(), Ground, Facing);
		}
	}
	else
	{
		FindGround(GetWorld(), Ground, Ground);
	}
	Current = Index;
	if (AHoamatVehicle* Car = SpawnVehicle(Index, Ground, Facing))
	{
		Drive(Player, Car, Facing);
	}
	return Player->GetPawn() != nullptr;
}

bool AHoamatGameMode::IsOnGround() const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (const ACharacter* Person = Player ? Cast<ACharacter>(Player->GetPawn()) : nullptr)
	{
		return Person->GetCharacterMovement()->IsMovingOnGround();
	}
	const AHoamatVehicle* Vehicle = Player ? Cast<AHoamatVehicle>(Player->GetPawn()) : nullptr;
	return Vehicle && Vehicle->GetWheelsOnGround() >= 3 && Vehicle->GetActorUpVector().Z > 0.5f;
}
