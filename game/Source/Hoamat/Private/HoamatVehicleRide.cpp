#include "HoamatVehicleRide.h"

#include "ChaosWheeledVehicleMovementComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"

FTransform UHoamatVehicleRide::GetBase() const
{
	const AHoamatVehicle* Vehicle = CastChecked<AHoamatVehicle>(GetOwner());
	const FTransform Box = Vehicle->GetActorTransform();
	const FVector Centre = Vehicle->Data ? Vehicle->Data->BoxCentre : FVector::ZeroVector;
	return FTransform(Box.GetRotation(), Box.TransformPosition(-Centre));
}

FText UHoamatVehicleRide::GetDisplayName() const
{
	const AHoamatVehicle* Vehicle = CastChecked<AHoamatVehicle>(GetOwner());
	return Vehicle->Data ? Vehicle->Data->DisplayName : Super::GetDisplayName();
}

float UHoamatVehicleRide::GetSteering() const
{
	UChaosWheeledVehicleMovementComponent* Movement = GetOwner()->FindComponentByClass<UChaosWheeledVehicleMovementComponent>();
	return Movement ? Movement->GetSteeringInput() : 0;
}

void UHoamatVehicleRide::DriverChanged(AHoamatPerson* Driver)
{
	AHoamatVehicle* Vehicle = CastChecked<AHoamatVehicle>(GetOwner());
	if (Driver)
	{
		Vehicle->SetHandbrake(false);
	}
	else
	{
		// feet off the pedals, and nobody leaves a standing car without the handbrake
		Vehicle->SetThrottle(0);
		Vehicle->SetBrake(0);
		Vehicle->SetSteering(0);
		Vehicle->SetHandbrake(FMath::Abs(Vehicle->GetSpeedKmh()) < 12);
	}
	if (UChaosWheeledVehicleMovementComponent* Movement = Vehicle->FindComponentByClass<UChaosWheeledVehicleMovementComponent>())
	{
		// otherwise the last pedal position would stay without a controller
		Movement->SetRequiresControllerForInputs(false);
	}
}

void UHoamatVehicleRides::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	if (!World.IsGameWorld())
	{
		return;
	}
	Spawned = World.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UHoamatVehicleRides::Add));
	for (TActorIterator<AHoamatVehicle> It(&World); It; ++It)
	{
		Add(*It);
	}
}

void UHoamatVehicleRides::Deinitialize()
{
	if (Spawned.IsValid() && GetWorld())
	{
		GetWorld()->RemoveOnActorSpawnedHandler(Spawned);
	}
	Super::Deinitialize();
}

void UHoamatVehicleRides::Add(AActor* Actor)
{
	AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Actor);
	if (!Vehicle || UHoamatRide::Of(Vehicle))
	{
		return;
	}
	UHoamatVehicleRide* Ride = NewObject<UHoamatVehicleRide>(Vehicle, TEXT("Ride"));
	if (Vehicle->Data)
	{
		Ride->Id = *Vehicle->Data->GetName().RightChop(3);	// DA_Golf
	}
	Ride->RegisterComponent();
}
