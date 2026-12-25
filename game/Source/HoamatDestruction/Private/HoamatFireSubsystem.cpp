#include "HoamatFireSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireView.h"

namespace
{
	constexpr double Cm = 100;
	/** A broken hydrant, litres per second, and how far it splashes in metres */
	constexpr float Hydrant = 8, Splash = 4;
	/** Seconds in the heat until a vehicle burns */
	constexpr float VehicleSeconds = 25;

	FAutoConsoleCommandWithWorldAndArgs FireHere(TEXT("Hoamat.Break.Fire"), TEXT("Lights what the camera looks at, strength 0..1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UHoamatFireSubsystem* Own = UHoamatFireSubsystem::Get(World);
			const APlayerController* Player = World->GetFirstPlayerController();
			if (Own && Player)
			{
				FVector Eye;
				FRotator Turn;
				Player->GetPlayerViewPoint(Eye, Turn);
				FHitResult Hit;
				if (World->LineTraceSingleByChannel(Hit, Eye, Eye + Turn.Vector() * 5000, ECC_Visibility))
				{
					Own->Ignite(Hit.ImpactPoint, Args.Num() > 0 ? FCString::Atof(*Args[0]) : 1.f, Player->GetPawn());
				}
			}
		}));
}

UHoamatFireSubsystem* UHoamatFireSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatFireSubsystem>() : nullptr;
}

bool UHoamatFireSubsystem::DoesSupportWorldType(const EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void UHoamatFireSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Break = Collection.InitializeDependency<UHoamatDestructionSubsystem>();
	if (Break)
	{
		Core.Init(Break->GetCore(), Break->GetData());
		Core.Grass = [this](const FVector& At) { return Break->GetGame().DryGrass(At * Cm); };
	}
}

void UHoamatFireSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FActorSpawnParameters How;
	How.ObjectFlags |= RF_Transient;
	View = InWorld.SpawnActor<AHoamatFireView>(How);
	View->Init(*this);
}

int32 UHoamatFireSubsystem::Ignite(FVector Place, float Strength, AActor* By)
{
	return Break ? Core.Ignite(Place / Cm, FMath::Clamp(Strength, 0.f, 1.f), Break->GetGame().FireWeather(Place), Break->IsPlayerActor(By)) : 0;
}

void UHoamatFireSubsystem::Water(FVector Place, float Radius, float Litres)
{
	Core.Water(Place / Cm, Radius / float(Cm), Litres);
}

TArray<FHoamatFireInfo> UHoamatFireSubsystem::GetFires() const
{
	TArray<FHoamatFireInfo> Out;
	for (const FFireBlaze& Blaze : Core.GetBlazes())
	{
		FHoamatFireInfo& One = Out.AddDefaulted_GetRef();
		One.Fire = Blaze.Id;
		One.Place = Blaze.At * Cm;
		One.Size = FMath::Clamp(Blaze.Power / 12, 0.f, 1.f);
		One.bByPlayer = Blaze.bPlayer;
		float Most = -1;
		for (const FFireSpot& Spot : Core.GetSpots())
		{
			if (Spot.Fire == Blaze.Id && Spot.Power > Most)
			{
				Most = Spot.Power;
				One.Place = Spot.At * Cm;
			}
		}
	}
	return Out;
}

void UHoamatFireSubsystem::Quiet(int32 Fire)
{
	if (const FVector* Place = Sounds.Find(Fire))
	{
		Break->GetGame().PlayLasting(FName(*FString::Printf(TEXT("Fire%d"), Fire)), TEXT("Fire"), *Place, false);
		Sounds.Remove(Fire);
	}
}

FHoamatFireSave UHoamatFireSubsystem::GetSave() const
{
	FHoamatFireSave Out;
	Out.Fires = bPending ? Pending : Core.Save();
	return Out;
}

void UHoamatFireSubsystem::SetSave(const FHoamatFireSave& Save)
{
	Pending = Save.Fires;
	bPending = true;
}

void UHoamatFireSubsystem::LoadNow()
{
	bPending = false;
	TArray<int32> Old;
	Sounds.GetKeys(Old);
	for (const int32 Fire : Old)
	{
		Quiet(Fire);
	}
	Hot.Reset();
	Core.Load(Pending);
	for (const FFireBlaze& One : Core.GetBlazes())
	{
		Sounds.Add(One.Id, One.At * Cm);
		Break->GetGame().PlayLasting(FName(*FString::Printf(TEXT("Fire%d"), One.Id)), TEXT("Fire"), One.At * Cm, true);
	}
}

void UHoamatFireSubsystem::PassNews()
{
	const TArray<FFireNews> All = MoveTemp(Core.News);
	Core.News.Reset();
	for (const FFireNews& One : All)
	{
		const FVector Place = One.At * Cm;
		switch (One.What)
		{
		case EFireNews::Smoke:
			// everybody is told while it only smokes
			Break->GetGame().Danger(Place, 1200, nullptr);
			break;
		case EFireNews::Began:
			Break->GetGame().FireBegan(One.Fire, Place, One.bPlayer);
			Sounds.Add(One.Fire, Place);
			Break->GetGame().PlayLasting(FName(*FString::Printf(TEXT("Fire%d"), One.Fire)), TEXT("Fire"), Place, true);
			OnFireBegan.Broadcast(One.Fire, Place, One.bPlayer);
			break;
		case EFireNews::Out:
			Quiet(One.Fire);
			Break->GetGame().FireOut(One.Fire, Place);
			OnFireOut.Broadcast(One.Fire, Place);
			break;
		default:
			break;
		}
	}
}

void UHoamatFireSubsystem::Around()
{
	for (const FVector& Jet : Break->GetJets())
	{
		Core.Water(Jet, Splash, Hydrant * SinceAround);
	}
	Break->EachVehicle([this](AActor* Vehicle, const FVector& Place)
	{
		if (Core.HeatAt(Place / Cm) > 0.35f)
		{
			float& Seconds = Hot.FindOrAdd(Vehicle);
			Seconds += SinceAround;
			if (Seconds > VehicleSeconds)
			{
				Seconds = -300;
				Break->GetGame().VehicleBurns(Vehicle);
			}
		}
	});
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	const float Heat = Pawn ? Core.HeatAt(Pawn->GetActorLocation() / Cm) : 0;
	if (Heat > 0.4f)
	{
		Break->GetGame().PlayerHeat(FMath::Min(1.f, Heat));
	}
}

void UHoamatFireSubsystem::Tick(float DeltaSeconds)
{
	const double Begin = FPlatformTime::Seconds();
	LastMilliseconds = 0;
	if (!Break)
	{
		return;
	}
	if (bPending)
	{
		LoadNow();
	}
	const TArray<FFireBlaze>& Blazes = Core.GetBlazes();
	SinceWeather += DeltaSeconds;
	if (Blazes.Num() > 0 && SinceWeather > 1)
	{
		SinceWeather = 0;
		Weather = Break->GetGame().FireWeather(Blazes[0].At * Cm);
	}
	Core.Tick(DeltaSeconds, Weather);
	PassNews();
	if (Blazes.Num() > 0)
	{
		SinceAround += DeltaSeconds;
		if (SinceAround > 0.5f)
		{
			Around();
			SinceAround = 0;
		}
		// nobody comes back while it burns
		SinceDanger += DeltaSeconds;
		if (SinceDanger > 8)
		{
			SinceDanger = 0;
			for (const FFireBlaze& One : Blazes)
			{
				double Wide = 0;
				for (const FFireSpot& Spot : Core.GetSpots())
				{
					Wide = Spot.Fire == One.Id ? FMath::Max(Wide, FVector::Dist2D(Spot.At, One.At)) : Wide;
				}
				Break->GetGame().Danger(One.At * Cm, float((Wide + 12) * Cm), nullptr);
			}
		}
	}
	LastMilliseconds = float((FPlatformTime::Seconds() - Begin) * 1000);
}
