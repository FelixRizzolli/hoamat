#include "HoamatVehicleRide.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HoamatVehicle.h"
#include "HoamatPerson.h"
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
	const AHoamatVehicle* Vehicle = CastChecked<AHoamatVehicle>(GetOwner());
	const float Lock = Vehicle->Data && Vehicle->Data->Axles.Num() > 0 ? Vehicle->Data->Axles[0].Steer : 0;
	return Lock > 0 ? FMath::Clamp(Vehicle->GetTelemetry().SteerAngle / Lock, -1.f, 1.f) : 0;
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
