#include "HoamatGameMode.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerStart.h"
#include "HoamatHud.h"
#include "HoamatPlayerController.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Height of the ground at a point, searched from a little above it */
	bool FindGround(const UWorld* World, const FVector& Near, FVector& Ground, bool* bOnRoad = nullptr)
	{
		FHitResult Hit;
		const FCollisionQueryParams Query(NAME_None, true);
		if (!World->LineTraceSingleByChannel(Hit, Near + FVector(0, 0, 300), Near - FVector(0, 0, 1000), ECC_Visibility, Query))
		{
			return false;
		}
		Ground = Hit.ImpactPoint;
		if (bOnRoad)
		{
			const UStaticMeshComponent* Component = Cast<UStaticMeshComponent>(Hit.GetComponent());
			const FString Mesh = Component && Component->GetStaticMesh() ? Component->GetStaticMesh()->GetName() : FString();
			*bOnRoad = Mesh.StartsWith(TEXT("SM_Road")) || Mesh.StartsWith(TEXT("SM_Bridge"));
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
}

AHoamatGameMode::AHoamatGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AHoamatPlayerController::StaticClass();
	HUDClass = AHoamatHud::StaticClass();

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
		Player->Possess(Vehicle);
		Player->SetControlRotation(Facing);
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
		Player->Possess(Vehicle);
		Player->SetControlRotation(Facing);
	}
}

void AHoamatGameMode::NextVehicle(AController* Player)
{
	if (Catalog && Catalog->Vehicles.Num() > 0)
	{
		UseVehicle(Player, (Current + 1) % Catalog->Vehicles.Num());
	}
}
