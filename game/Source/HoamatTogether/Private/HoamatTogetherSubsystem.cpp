#include "HoamatTogetherSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatEventCatcher.h"
#include "HoamatVehicle.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TogetherLink.h"
#include "WorldPartition/WorldPartitionRuntimeCell.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatDeeds.h"
#endif

DEFINE_LOG_CATEGORY(LogHoamatTogether);

namespace
{
	/** Speed of the clock while there is no sky, the same as the sky has */
	constexpr float OwnClockSpeed = 10;
	/** Snow covers everything from this depth on, cm */
	constexpr float FullSnow = 8;
	/** Heavy rain, mm per hour */
	constexpr float HeavyRain = 8;
}

FName FTogetherWeather::KindOf(FName Sky, float Precipitation, float Celsius)
{
	const FString Name = Sky.ToString();
	return Name == TEXT("Thunderstorm") ? TEXT("storm")
		: Precipitation > 0.1f ? (Celsius < 1 ? TEXT("snow") : TEXT("rain"))
		: Name.Contains(TEXT("Fog")) ? TEXT("fog")
		: Name == TEXT("Clear") || Name == TEXT("Fair") ? TEXT("clear") : TEXT("cloudy");
}

UHoamatTogetherSubsystem::UHoamatTogetherSubsystem() = default;
UHoamatTogetherSubsystem::UHoamatTogetherSubsystem(FVTableHelper& Helper) : Super(Helper) {}
UHoamatTogetherSubsystem::~UHoamatTogetherSubsystem() = default;

UHoamatTogetherSubsystem* UHoamatTogetherSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatTogetherSubsystem>() : nullptr;
}

bool UHoamatTogetherSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// tests of a single module set its conditions themselves
	return !FParse::Param(FCommandLine::Get(), TEXT("HoamatAlone")) && Super::ShouldCreateSubsystem(Outer);
}

bool UHoamatTogetherSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatTogetherSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatTogetherSubsystem, STATGROUP_Tickables);
}

FDateTime UHoamatTogetherSubsystem::Now() const
{
#if WITH_HOAMAT_SKY
	if (const UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(this); Sky && Sky->GetSkyActor())
	{
		return Sky->GetLocalTime();
	}
#endif
	return OwnClock;
}

float UHoamatTogetherSubsystem::ClockSpeed() const
{
#if WITH_HOAMAT_SKY
	if (const UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(this); Sky && Sky->GetSkyActor())
	{
		return Sky->GetTimeScale();
	}
#endif
	return OwnClockSpeed;
}

void UHoamatTogetherSubsystem::SkipMinutes(int32 Minutes)
{
#if WITH_HOAMAT_SKY
	if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(this))
	{
		Sky->SkipHours(Minutes / 60.f);
	}
#endif
	OwnClock += FTimespan::FromMinutes(Minutes);
}

FTogetherWeather UHoamatTogetherSubsystem::Weather(const FVector& Where) const
{
	FTogetherWeather Out;
#if WITH_HOAMAT_SKY
	const UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(this);
	if (!Sky || !Sky->GetSkyActor())
	{
		return Out;
	}
	const FHoamatSurfaceState Ground = Sky->GetSurface(Where);
	Out.Celsius = Sky->GetTemperature(Where);
	Out.Kind = FTogetherWeather::KindOf(Sky->GetWeather(), Sky->GetPrecipitation(), Out.Celsius);
	Out.Wind = Sky->GetWind(Where) / 100;
	Out.Rain = Out.Celsius < 1 ? 0 : FMath::Clamp(Sky->GetPrecipitation() / HeavyRain, 0.f, 1.f);
	Out.Wet = Ground.Wetness;
	Out.Snow = FMath::Clamp(Ground.SnowDepth / FullSnow, 0.f, 1.f);
	Out.SunHeight = Sky->GetSunElevation();
#endif
	return Out;
}

APawn* UHoamatTogetherSubsystem::PlayerPawn() const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	return Player ? Player->GetPawn() : nullptr;
}

FVector2D UHoamatTogetherSubsystem::PlayerPlace() const
{
	const APawn* Pawn = PlayerPawn();
	return Pawn ? FVector2D(Pawn->GetActorLocation()) / 100 : FVector2D::ZeroVector;
}

bool UHoamatTogetherSubsystem::FindGround(const FVector2D& Centimetres, FVector& Out, const AActor* Ignored, FString* Surface) const
{
	FHitResult Hit;
	const FCollisionQueryParams Query(NAME_None, true, Ignored);
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Centimetres, 500000), FVector(Centimetres, -50000), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		return false;
	}
	Out = Hit.ImpactPoint;
	if (Surface)
	{
		const UStaticMeshComponent* Shown = Cast<UStaticMeshComponent>(Hit.GetComponent());
		*Surface = Shown && Shown->GetStaticMesh() ? Shown->GetStaticMesh()->GetName() : GetNameSafe(Hit.GetComponent());
	}
	return true;
}

bool UHoamatTogetherSubsystem::IsGroundLoaded(const FVector2D& Centimetres) const
{
	const UWorldPartitionSubsystem* Parts = GetWorld()->GetSubsystem<UWorldPartitionSubsystem>();
	FWorldPartitionStreamingQuerySource Around(FVector(Centimetres, 0));
	Around.bUseGridLoadingRange = false;
	Around.Radius = 3000;
	return !Parts || Parts->IsStreamingCompleted(EWorldPartitionRuntimeCellState::Activated, { Around }, false);
}

void UHoamatTogetherSubsystem::ReportDeed(FName What, const FVector& Where)
{
#if WITH_HOAMAT_PEOPLE
	// the people remember it and tell it back through OnDeedDone, which ends in OnDeed
	if (IHoamatDeeds* Deeds = IHoamatDeeds::Get(GetWorld()))
	{
		Deeds->ReportDeed(What, Where);
		return;
	}
#endif
	OnDeed.Broadcast(What, Where);
}

void UHoamatTogetherSubsystem::ForVehicles(TFunction<void(AHoamatVehicle&)> Do)
{
	for (TActorIterator<AHoamatVehicle> It(GetWorld()); It; ++It)
	{
		Do(**It);
	}
	VehicleTasks.Add(MoveTemp(Do));
}

UObject* UHoamatTogetherSubsystem::Catch(TFunction<void(void*)> Do)
{
	UHoamatEventCatcher* Catcher = NewObject<UHoamatEventCatcher>(this);
	Catcher->Do = MoveTemp(Do);
	Catchers.Add(Catcher);
	return Catcher;
}

void UHoamatTogetherSubsystem::Connect()
{
	bConnected = true;
	Spawned = GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateWeakLambda(this, [this](AActor* Actor)
	{
		if (AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Actor))
		{
			for (const TFunction<void(AHoamatVehicle&)>& Do : VehicleTasks)
			{
				Do(*Vehicle);
			}
		}
	}));
#if WITH_HOAMAT_PEOPLE
	if (IHoamatDeeds* Deeds = IHoamatDeeds::Get(GetWorld()))
	{
		Deeds->OnDeedDone().AddWeakLambda(this, [this](const FHoamatDeed& Deed) { OnDeed.Broadcast(Deed.What, Deed.Location); });
	}
#endif
	if (GetWorld()->WorldType == EWorldType::Game && !FParse::Param(FCommandLine::Get(), TEXT("HoamatMessages")))
	{
		GAreScreenMessagesEnabled = false;	// the notes of the engine about shadows and memory are not for the player; they stay in the log
	}
	using FMake = TUniquePtr<FTogetherLink> (*)(UHoamatTogetherSubsystem&);
	for (const FMake Make : { &MakeTasksLink, &MakeSoundLink, &MakePlayerLink, &MakePeopleLink, &MakeScreensLink, &MakeDestructionLink, &MakeHornLink, &MakeAnimalsLink, &MakeSaveLink })
	{
		if (TUniquePtr<FTogetherLink> Link = Make(*this))
		{
			Links.Add(MoveTemp(Link));
		}
	}
	for (const FString& Line : Describe())
	{
		UE_LOG(LogHoamatTogether, Log, TEXT("Connected: %s"), *Line);
	}
}

void UHoamatTogetherSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bConnected)
	{
		// now all subsystems have begun
		Connect();
	}
	OwnClock += FTimespan::FromSeconds(double(DeltaTime) * OwnClockSpeed);
	UntilSlow -= DeltaTime;
	const bool bSlow = UntilSlow <= 0;
	for (const TUniquePtr<FTogetherLink>& Link : Links)
	{
		Link->Tick(DeltaTime);
		if (bSlow)
		{
			Link->TickSlow();
		}
	}
	UntilSlow = bSlow ? 1 : UntilSlow;
}

void UHoamatTogetherSubsystem::Deinitialize()
{
	// the last one first: the save link lets go before the neighbours it saves
	while (!Links.IsEmpty())
	{
		Links.Pop();
	}
	for (UHoamatEventCatcher* Catcher : Catchers)
	{
		Catcher->Do = nullptr;
	}
	if (Spawned.IsValid())
	{
		GetWorld()->RemoveOnActorSpawnedHandler(Spawned);
	}
	Super::Deinitialize();
}

TArray<FString> UHoamatTogetherSubsystem::Describe() const
{
	TArray<FString> Out;
	for (const TUniquePtr<FTogetherLink>& Link : Links)
	{
		Out.Add(Link->Describe());
	}
	return Out;
}
