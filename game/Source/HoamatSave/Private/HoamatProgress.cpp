#include "HoamatProgress.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatSaveLog.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSaveWorld.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const FName ProgressBlock = TEXT("progress");
	/** Seconds between two looks for new places */
	constexpr float PlacesEvery = 0.5f;
}

UHoamatProgressSubsystem* UHoamatProgressSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Instance = UGameplayStatics::GetGameInstance(WorldContext);
	return Instance ? Instance->GetSubsystem<UHoamatProgressSubsystem>() : nullptr;
}

void UHoamatProgressSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHoamatSaveSubsystem>();

	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	const TSharedRef<FJsonObject> Json = HoamatData::Load(TEXT("places.json"));
	if (Json->TryGetArrayField(TEXT("places"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			// in metres, like all source data
			const TSharedPtr<FJsonObject>& Entry = Value->AsObject();
			FHoamatPlace& Place = Places.AddDefaulted_GetRef();
			Place.Id = FName(*Entry->GetStringField(TEXT("id")));
			Place.Location = FVector2D(Entry->GetNumberField(TEXT("x")), Entry->GetNumberField(TEXT("y"))) * 100;
			Place.Radius = Entry->GetNumberField(TEXT("radius")) * 100;
		}
	}
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->RegisterStruct<FHoamatProgressState>(ProgressBlock, 1,
		[this] { return State; },
		[this](const FHoamatProgressState* In, int32) { State = In ? *In : FHoamatProgressState(); });
	bReady = true;
}

void UHoamatProgressSubsystem::Deinitialize()
{
	bReady = false;
	if (UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>())
	{
		Save->UnregisterBlock(ProgressBlock);
	}
	Super::Deinitialize();
}

TStatId UHoamatProgressSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatProgressSubsystem, STATGROUP_Tickables);
}

void UHoamatProgressSubsystem::SetVehicle(FName InVehicle)
{
	const bool bChanged = !Vehicle.IsNone() && !InVehicle.IsNone() && Vehicle != InVehicle;
	Vehicle = InVehicle;
	UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>();
	if (bChanged && !Save->IsLoading())
	{
		Save->RequestAutoSave(TEXT("vehicle"));
	}
}

double UHoamatProgressSubsystem::GetOdometer(FName Of) const
{
	return State.Odometer.FindRef(Of.IsNone() ? Vehicle : Of);
}

double UHoamatProgressSubsystem::GetTotalDistance() const
{
	double Sum = 0;
	for (const TPair<FName, double>& Pair : State.Odometer)
	{
		Sum += Pair.Value;
	}
	return Sum;
}

FName UHoamatProgressSubsystem::NearestPlace(FVector Location) const
{
	FName Best;
	double Least = TNumericLimits<double>::Max();
	for (const FHoamatPlace& Place : Places)
	{
		const double Distance = FVector2D::DistSquared(Place.Location, FVector2D(Location));
		if (Distance < Least)
		{
			Least = Distance;
			Best = Place.Id;
		}
	}
	return Best;
}

void UHoamatProgressSubsystem::Tick(float DeltaSeconds)
{
	const UWorld* World = GetWorld();
	const IHoamatSaveWorld* Mode = World ? Cast<IHoamatSaveWorld>(World->GetAuthGameMode()) : nullptr;
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController(GetWorld());
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>();
	if (!Mode || !Pawn || World->IsPaused() || Save->IsLoading())
	{
		return;
	}
	State.PlaytimeSeconds += DeltaSeconds;

	if (!Vehicle.IsNone() && Mode->IsOnGround())
	{
		// from the speed, so that putting the vehicle elsewhere does not count. Below 10 cm/s it only trembles.
		const double Speed = Pawn->GetVelocity().Size() / 100;
		if (Speed > 0.1)
		{
			State.Odometer.FindOrAdd(Vehicle) += Speed * DeltaSeconds;
			State.TopSpeedKmh = FMath::Max(State.TopSpeedKmh, float(Speed * 3.6));
		}
	}

	PlacesAge += DeltaSeconds;
	if (PlacesAge < PlacesEvery)
	{
		return;
	}
	PlacesAge = 0;
	for (const FHoamatPlace& Place : Places)
	{
		if (!IsDiscovered(Place.Id) && FVector2D::Distance(Place.Location, FVector2D(Pawn->GetActorLocation())) < Place.Radius)
		{
			State.Places.Add(Place.Id, State.PlaytimeSeconds);
			OnPlaceDiscovered.Broadcast(Place.Id);
			Save->RequestAutoSave(TEXT("place"));
		}
	}
}
