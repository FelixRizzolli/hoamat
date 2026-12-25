#include "HoamatFieldsSubsystem.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HoamatFieldsStage.h"
#include "HoamatFieldsView.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatFields, Log, All);

namespace
{
	TAutoConsoleVariable<int32> CVarOn(TEXT("Hoamat.Fields.On"), 1, TEXT("0: vineyards, orchards and trees are hidden and nothing more is loaded"));

	FAutoConsoleCommandWithWorld CountHere(TEXT("Hoamat.Fields.Count"), TEXT("How much there is, and what it costs"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UHoamatFieldsSubsystem* Own = UHoamatFieldsSubsystem::Get(World))
			{
				const FHoamatFieldsCounts Now = Own->GetCounts();
				UE_LOG(LogHoamatFields, Display, TEXT("%d tiles, %d meshes in %d groups, %d card groups with %d triangles, %d can break, %d broken, %.3f ms, worst %.3f ms%s"), Now.Tiles, Now.Meshes, Now.MeshGroups,
					Now.CardGroups, Now.CardTriangles, Now.Things, Now.Broken, Now.Milliseconds, Now.Worst, Own->IsSettled() ? TEXT("") : TEXT(", still building"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs SeasonHere(TEXT("Hoamat.Fields.Season"), TEXT("0 winter, 1 spring, 2 summer, 2.5 ripe, 3 autumn, -1 as the calendar says"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatFieldsSubsystem* Own = UHoamatFieldsSubsystem::Get(World))
			{
				Own->ForceSeason(Args.Num() > 0 ? FCString::Atof(*Args[0]) : -1);
			}
		}));
}

UHoamatFieldsSubsystem* UHoamatFieldsSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatFieldsSubsystem>() : nullptr;
}

bool UHoamatFieldsSubsystem::DoesSupportWorldType(const EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void UHoamatFieldsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FActorSpawnParameters How;
	How.ObjectFlags |= RF_Transient;
	View = InWorld.SpawnActor<AHoamatFieldsView>(How);
	if (View && !View->Init(*this))
	{
		View->Destroy();
		View = nullptr;
	}
	FString Folder;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatFieldsStage="), Folder))
	{
		InWorld.SpawnActor<AHoamatFieldsStage>()->Play(Folder);
	}
}

void UHoamatFieldsSubsystem::Deinitialize()
{
	if (View)
	{
		View->Finish();
		View = nullptr;
	}
	Super::Deinitialize();
}

TStatId UHoamatFieldsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatFieldsSubsystem, STATGROUP_Tickables);
}

void UHoamatFieldsSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!View)
	{
		return;
	}
	const bool bOn = CVarOn.GetValueOnGameThread() != 0;
	if (View->IsHidden() == bOn)
	{
		View->SetActorHiddenInGame(!bOn);
	}
	if (!bOn)
	{
		return;
	}
	const double Begin = FPlatformTime::Seconds();
	View->Step(DeltaTime, Forced >= 0 ? Forced : Neighbour().GetSeason());
	Last = float((FPlatformTime::Seconds() - Begin) * 1000);
	Worst = FMath::Max(Worst, Last);
}

void UHoamatFieldsSubsystem::SetGame(IHoamatFieldsGame* InGame)
{
	Game = InGame;
	if (View)
	{
		View->CompareAll();
	}
}

void UHoamatFieldsSubsystem::ThingChanged(FVector Place, int32 Stage, float Yaw)
{
	if (View)
	{
		FFieldsWound Wound;
		Wound.Stage = uint8(FMath::Clamp(Stage, 0, 2));
		Wound.Yaw = Yaw;
		View->Changed(Place, Wound);
	}
}

bool UHoamatFieldsSubsystem::ThingChangedById(int64 Id, int32 Stage, float Yaw)
{
	FFieldsWound Wound;
	Wound.Stage = uint8(FMath::Clamp(Stage, 0, 2));
	Wound.Yaw = Yaw;
	return View && View->ChangedById(Id, Wound);
}

void UHoamatFieldsSubsystem::CompareAll()
{
	if (View)
	{
		View->CompareAll();
	}
}

bool UHoamatFieldsSubsystem::IsSettled() const
{
	return !View || View->IsSettled();
}

int32 UHoamatFieldsSubsystem::GroundAt(FVector Place) const
{
	return View ? View->GroundAt(Place) : 0;
}

FHoamatFieldsCounts UHoamatFieldsSubsystem::GetCounts()
{
	FHoamatFieldsCounts Out;
	if (View)
	{
		View->Count(Out);
	}
	Out.Milliseconds = Last;
	Out.Worst = Worst;
	Worst = 0;
	return Out;
}

void UHoamatFieldsSubsystem::ForceSeason(float Season)
{
	Forced = Season;
}
