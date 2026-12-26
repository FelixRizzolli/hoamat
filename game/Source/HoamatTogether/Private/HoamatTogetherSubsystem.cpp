#include "HoamatTogetherSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatEventCatcher.h"
#include "HoamatVehicle.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TogetherFade.h"
#include "TogetherLink.h"
#include "WorldPartition/WorldPartitionRuntimeCell.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatDeeds.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatPerson.h"
#include "HoamatRider.h"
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
	/** After a jump the ground has to carry for so many frames; its collision can come later than its picture */
	constexpr int32 SolidFrames = 4;
	/** Then he is let go in any case, s */
	constexpr float LongestJump = 30;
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

bool UHoamatTogetherSubsystem::FindGround(const FVector2D& Centimetres, FVector& Out, const AActor* Ignored, FString* Surface, double From) const
{
	FHitResult Hit;
	const FCollisionQueryParams Query(NAME_None, true, Ignored);
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Centimetres, From), FVector(Centimetres, -50000), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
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

bool UHoamatTogetherSubsystem::IsGroundLoaded(const FVector2D& Centimetres, float Radius) const
{
	const UWorldPartitionSubsystem* Parts = GetWorld()->GetSubsystem<UWorldPartitionSubsystem>();
	FWorldPartitionStreamingQuerySource Around(FVector(Centimetres, 0));
	Around.bUseGridLoadingRange = false;
	Around.Radius = Radius;
	return !Parts || Parts->IsStreamingCompleted(EWorldPartitionRuntimeCellState::Activated, { Around }, false);
}

void UHoamatTogetherSubsystem::JumpTo(const FVector2D& Centimetres, TOptional<double> Feet)
{
	Jump.Emplace();
	Jump->To = Centimetres;
	Jump->Feet = Feet;
	Jump->Since = GetWorld()->GetTimeSeconds();
}

void UHoamatTogetherSubsystem::HoldJump()
{
	APawn* Pawn = PlayerPawn();
	if (!Jump || !Pawn)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
#if WITH_HOAMAT_PLAYER
	AHoamatPerson* Person = Cast<AHoamatPerson>(Pawn);
	if (Person && (Person->IsDown() || Person->GetPersonState() == EHoamatPersonState::GettingUp))
	{
		// who lies is where his limp body is, and would be back there in the next frame
		UE_CLOG(!Jump->bLay, LogHoamatTogether, Log, TEXT("Jump to (%.0f, %.0f) waits until the player no longer lies"), Jump->To.X / 100, Jump->To.Y / 100);
		Jump->bLay = true;
		Jump->Since = Now;
		return;
	}
#endif
	if (!Jump->bHeld)
	{
#if WITH_HOAMAT_PLAYER
		if (Person)
		{
			// he may be on the way into or out of a vehicle
			Person->GetRider()->LetGo();
		}
#endif
		Jump->bHeld = true;
		Jump->Height = Pawn->GetActorLocation().Z;
	}
	ACharacter* Walker = Cast<ACharacter>(Pawn);
	if (Walker)
	{
		Walker->GetCharacterMovement()->StopMovementImmediately();
		Walker->GetCharacterMovement()->DisableMovement();
	}
	Pawn->SetActorLocation(FVector(Jump->To, Jump->Height), false, nullptr, ETeleportType::ResetPhysics);
	if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Pawn->GetRootComponent()); Root && Root->IsSimulatingPhysics())
	{
		Root->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Root->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}

	FVector Ground;
	FString Surface;
	const bool bGround = Jump->Feet
		? FindGround(Jump->To, Ground, Pawn, &Surface, *Jump->Feet + 100)
		: FindGround(Jump->To, Ground, Pawn, &Surface);
	FHitResult Hit;
	const FCollisionQueryParams Query(NAME_None, false, Pawn);
	const bool bCarries = bGround && IsGroundLoaded(Jump->To)
		&& GetWorld()->LineTraceSingleByChannel(Hit, Ground + FVector(0, 0, 150), Ground - FVector(0, 0, 50), ECC_Pawn, Query);
	Jump->Solid = bCarries ? Jump->Solid + 1 : 0;
	const bool bTooLong = Now - Jump->Since > LongestJump;
	if (bTooLong && !Jump->bWarned)
	{
		Jump->bWarned = true;
		UE_LOG(LogHoamatTogether, Warning, TEXT("Jump to (%.0f, %.0f): after %.0f s there is still %s"), Jump->To.X / 100, Jump->To.Y / 100, LongestJump, bGround ? *(TEXT("nothing to stand on, only ") + Surface) : TEXT("no ground"));
	}
	if (Jump->Solid < SolidFrames && !(bTooLong && bGround))
	{
		return;
	}
	Jump.Reset();
	const float Yaw = Pawn->GetActorRotation().Yaw;
	if (AHoamatVehicle* Car = Cast<AHoamatVehicle>(Pawn))
	{
		Car->PlaceOnGround(Ground, FRotator(0, Yaw, 0));
		return;
	}
	if (Walker)
	{
		Walker->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	}
#if WITH_HOAMAT_PLAYER
	if (Person)
	{
		// also who was held by a vehicle or a bench gets his collision back; without it he would sink into the ground
		Person->Release(Ground, Yaw);
		return;
	}
#endif
	Pawn->SetActorLocation(Ground + FVector(0, 0, 100), false, nullptr, ETeleportType::ResetPhysics);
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
	Black = MakeUnique<FTogetherFade>(*this);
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
	for (const FMake Make : { &MakeLevelsLink, &MakeTasksLink, &MakeSoundLink, &MakePlayerLink, &MakePeopleLink, &MakeTrafficLink, &MakeScreensLink, &MakeDestructionLink, &MakeHornLink, &MakeFieldsLink, &MakeAnimalsLink, &MakeSaveLink })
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
	HoldJump();
	Black->Tick(DeltaTime);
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
	Black.Reset();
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
