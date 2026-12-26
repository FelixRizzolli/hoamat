#include "HoamatMainTest.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "RenderTimer.h"
#include "TogetherLink.h"
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleData.h"
#include "HoamatPeopleSim.h"
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "GameFramework/GameModeBase.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSaveWorld.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_SOUND
#include "HoamatRadioSubsystem.h"
#include "HoamatVehicleSound.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatPerson.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTravel.h"
#endif

bool UHoamatMainTest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatMainTest="), Unused);
}

TStatId UHoamatMainTest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatMainTest, STATGROUP_Tickables);
}

void UHoamatMainTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatMainTest="), ReportFile);
	bProfile = FParse::Param(FCommandLine::Get(), TEXT("HoamatProfile"));
#if WITH_HOAMAT_SAVE
	// the saves of the player are not touched
	Collection.InitializeDependency<UHoamatSaveSubsystem>();
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::GetPath(ReportFile) / TEXT("saves"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->UseForTest(Folder, FHoamatSaveFormat());
#endif
	Go(EPhase::Title);
}

void UHoamatMainTest::Go(EPhase To)
{
	Phase = To;
	Since = FPlatformTime::Seconds();
}

void UHoamatMainTest::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
	UE_LOG(LogHoamatTogether, Display, TEXT("MAIN %s"), *Report.Last());
}

void UHoamatMainTest::Finish()
{
	Go(EPhase::Over);
	Report.Add(FString::Printf(TEXT("%d checks failed"), Failed));
	FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void UHoamatMainTest::Key(FName Name, bool bDown) const
{
	if (APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController())
	{
		const FKey Pressed(Name);
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(Pressed, bDown ? IE_Pressed : IE_Released, bDown ? 1 : 0, 1));
	}
}

void UHoamatMainTest::NoteTimes(const TCHAR* Where)
{
	const auto Line = [](TArray<float>& Of)
	{
		Of.Sort();
		return Of.Num() ? FString::Printf(TEXT("%.1f half, %.1f at 99 %%, %.1f longest"), Of[Of.Num() / 2], Of[Of.Num() * 99 / 100], Of.Last()) : FString(TEXT("nothing"));
	};
	Report.Add(FString::Printf(TEXT("TIME %s: %d frames; frame %s; game thread %s (ms)"), Where, Frames.Num(), *Line(Frames), *Line(Game)));
	Frames.Reset();
	Game.Reset();
}

void UHoamatMainTest::Tick(float DeltaSeconds)
{
	if (Phase == EPhase::Standing || Phase == EPhase::Driving)
	{
		Frames.Add(DeltaSeconds * 1000);
		Game.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
	}
	const double Time = FPlatformTime::Seconds() - Since;
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	switch (Phase)
	{
	case EPhase::Title:
		if (Time > 5)
		{
#if WITH_HOAMAT_SAVE
			// what the button of the title screen does
			GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->NewGame();
			Go(EPhase::Loading);
#else
			Check(false, TEXT("there is no HoamatSave to begin a new game"));
			Finish();
#endif
		}
		break;
	case EPhase::Loading:
	{
		bool bThere = Pawn && GetGameInstance()->GetWorld()->GetMapName().Contains(TEXT("L_AuerMontan"));
#if WITH_HOAMAT_SAVE
		bThere = bThere && !GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->IsLoading();
#endif
		if (bThere)
		{
			Check(true, FString::Printf(TEXT("a new game begins on %s after %.0f s"), *GetGameInstance()->GetWorld()->GetMapName(), Time));
			Go(EPhase::Settling);
		}
		else if (Time > 150)
		{
			Check(false, FString::Printf(TEXT("no player on the map after %.0f s, the world is %s"), Time, *GetNameSafe(GetGameInstance()->GetWorld())));
			Finish();
		}
		break;
	}
	case EPhase::Settling:
		if (Time > 12 && bProfile)
		{
#if WITH_HOAMAT_SAVE
			const FVector2D Square(-361230, 1903170);
			IHoamatSaveWorld* Mode = Cast<IHoamatSaveWorld>(GetGameInstance()->GetWorld()->GetAuthGameMode());
			Check(Mode && Mode->StartAt(NAME_None, &Square), TEXT("a vehicle stands at the church square"));
#endif
			Go(EPhase::Arriving);
		}
		else if (Time > 12)
		{
			LookInVehicle();
			Key(TEXT("F"), true);
			Go(EPhase::GettingOut);
		}
		break;
	case EPhase::GettingOut:
	{
		if (Time > 0.15)
		{
			Key(TEXT("F"), false);
		}
#if WITH_HOAMAT_PLAYER
		const bool bOut = Cast<AHoamatPerson>(Pawn) != nullptr;
		if (bOut || Time > 12)
		{
			Check(bOut, FString::Printf(TEXT("the person gets out, after %.1f s"), Time));
			Go(EPhase::Looking);
		}
#else
		Check(false, TEXT("there is no HoamatPlayer"));
		Go(EPhase::Looking);
#endif
		break;
	}
	case EPhase::Looking:
		if (Time > 3)
		{
			LookOnFoot();
			Go(EPhase::Saving);
#if WITH_HOAMAT_SAVE
			struct FSaved { FString Slot; EHoamatSlotKind Kind; EHoamatSaveResult Result; };
			UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>();
			UHoamatTogetherSubsystem::Get(GetGameInstance()->GetWorld())->Listen<FSaved>(Save->OnSaveFinished, [this](const FSaved& In)
			{
				if (!bSaved && In.Kind == EHoamatSlotKind::Quick)
				{
					bSaved = true;
					Check(In.Result == EHoamatSaveResult::Ok, FString::Printf(TEXT("the game is saved: %s"), *StaticEnum<EHoamatSaveResult>()->GetNameStringByValue(int64(In.Result))));
				}
			});
			Save->QuickSave();
#endif
		}
		break;
	case EPhase::Saving:
		if (bSaved || Time > 20)
		{
			if (!bSaved)
			{
				Check(false, TEXT("no answer to saving in 20 s"));
			}
			Finish();
		}
		break;
	case EPhase::Arriving:
		if (Time > 25)
		{
			TRACE_BEGIN_REGION(TEXT("Standing"));
			Go(EPhase::Standing);
		}
		break;
	case EPhase::Standing:
		if (Time > 15)
		{
			TRACE_END_REGION(TEXT("Standing"));
			NoteTimes(TEXT("standing"));
			From = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
			Key(TEXT("W"), true);
			TRACE_BEGIN_REGION(TEXT("Driving"));
			Go(EPhase::Driving);
		}
		break;
	case EPhase::Driving:
		if (Time > 15)
		{
			TRACE_END_REGION(TEXT("Driving"));
			Key(TEXT("W"), false);
			NoteTimes(TEXT("driving"));
			Report.Add(FString::Printf(TEXT("     %.0f m from the start, %.0f km/h at the end"), Pawn ? FVector::Dist(From, Pawn->GetActorLocation()) / 100 : 0., Pawn ? Pawn->GetVelocity().Size() * 0.036 : 0.));
			Finish();
		}
		break;
	default:
		break;
	}
}

void UHoamatMainTest::LookInVehicle()
{
	UWorld* World = GetGameInstance()->GetWorld();
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	const AHoamatVehicle* Car = Player ? Cast<AHoamatVehicle>(Player->GetPawn()) : nullptr;
	Check(Car && Car->GetWheelsOnGround() >= 3, FString::Printf(TEXT("the player sits in %s, %d wheels on the ground"), *GetNameSafe(Car), Car ? Car->GetWheelsOnGround() : 0));
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(World);
	Check(Hub != nullptr, TEXT("the modules are connected"));
	for (const FString& Line : Hub ? Hub->Describe() : TArray<FString>())
	{
		Report.Add(TEXT("     ") + Line.Replace(TEXT("\n"), TEXT(" | ")));
	}
#if WITH_HOAMAT_SOUND
	const UHoamatVehicleSound* Voice = Car ? Car->FindComponentByClass<UHoamatVehicleSound>() : nullptr;
	Check(Voice && Voice->GetState().bEngineOn, TEXT("its engine has a sound"));
	const UHoamatRadioSubsystem* Radio = World->GetSubsystem<UHoamatRadioSubsystem>();
	Check(Radio && Radio->IsPlaying(), TEXT("the radio plays"));
#else
	Check(false, TEXT("there is no HoamatSound"));
#endif
}

void UHoamatMainTest::LookOnFoot()
{
	UWorld* World = GetGameInstance()->GetWorld();
#if WITH_HOAMAT_TASKS
	const UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(World);
	const int32 Known = Tasks && Tasks->IsReady() ? Tasks->GetData().Tasks.Num() : 0;
	Check(Known > 0, FString::Printf(TEXT("%d jobs and stories are known, %d on offer now"), Known, Known ? Tasks->GetOffers(NAME_None).Num() : 0));
#else
	Check(false, TEXT("there is no HoamatTasks"));
#endif
#if WITH_HOAMAT_ANIMALS
	const UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(World);
	const int32 Near = Animals ? Animals->GetCore().Count() : 0;
	Check(Near > 0, FString::Printf(TEXT("%d animals are near"), Near));
#else
	Check(false, TEXT("there is no HoamatAnimals"));
#endif
#if WITH_HOAMAT_PEOPLE
	// only those who have something for the player get a body, and not here; whether they appear is a matter of test-jobs.ps1
	const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(World);
	int32 Villagers = 0, Awake = 0;
	for (int32 i = 0; People && People->GetData() && i < People->GetData()->Persons.Num(); ++i)
	{
		++Villagers;
		Awake += People->CanMeet(People->GetData()->Persons[i].Id) ? 1 : 0;
	}
	Check(Awake > 0, FString::Printf(TEXT("%d villagers are known, %d can be met now"), Villagers, Awake));
	LookAtWays();
#else
	Report.Add(TEXT("     no HoamatPeople yet, so nobody else is there"));
#endif
}

void UHoamatMainTest::LookAtWays()
{
#if WITH_HOAMAT_PEOPLE && WITH_HOAMAT_TRAFFIC
	const UWorld* World = GetGameInstance()->GetWorld();
	const IHoamatTravel* Travel = IHoamatTravel::Get(World);
	const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(World);
	const FPeopleSim* Sim = People ? People->GetSim() : nullptr;
	if (!Travel || !Sim)
	{
		Check(false, TEXT("there are no people or no ways for them"));
		return;
	}
	// every way on foot that is planned, looked at every 3 m
	const FPeopleData& Data = *People->GetData();
	TSet<TPair<FIntPoint, FIntPoint>> Seen;
	int32 Ways = 0, None = 0;
	double Along = 0, OnRoad = 0, AtEnds = 0, EndsOnRoad = 0, Worst = 0;
	FString WorstWay;
	for (int32 p = 0; p < Data.Persons.Num(); ++p)
	{
		const TArray<FPeopleEntry>& Plan = Sim->Planner.Entries(p);
		for (int32 i = 1; i < Plan.Num(); ++i)
		{
			const FVector2D Begin = Sim->Planner.StartOf(Plan[i - 1]);
			const FVector2D End = Data.EntranceOf(Plan[i].Place, Plan[i].Spot);
			if (Plan[i].Way != EPeopleWay::Walk || FVector2D::Distance(Begin, End) <= 800)
			{
				continue;
			}
			bool bKnown = false;
			Seen.Add({ FIntPoint(Begin.X / 100, Begin.Y / 100), FIntPoint(End.X / 100, End.Y / 100) }, &bKnown);
			if (bKnown)
			{
				continue;
			}
			FHoamatTrip Trip;
			Trip.From = Sim->Planner.HeightAt(Plan[i - 1], Begin);
			Trip.To = Sim->Planner.HeightAt(Plan[i], End);
			Trip.Mode = EHoamatTravelMode::Walk;
			TArray<FVector> Points;
			if (!Travel->GetRoute(Trip, Points))
			{
				++None;
				continue;
			}
			++Ways;
			double Bad = 0;
			for (int32 k = 1; k < Points.Num(); ++k)
			{
				const double Length = FVector::Dist2D(Points[k - 1], Points[k]) / 100;
				const int32 Parts = FMath::Max(1, FMath::CeilToInt32(Length / 3));
				// the first and the last piece go straight between the way and the place
				const bool bEnd = k == 1 || k == Points.Num() - 1;
				(bEnd ? AtEnds : Along) += Length;
				for (int32 n = 0; n < Parts; ++n)
				{
					bool bCrossing = false;
					if (Travel->IsOnRoad(FMath::Lerp(Points[k - 1], Points[k], (n + 0.5) / Parts), bCrossing) && !bCrossing)
					{
						(bEnd ? EndsOnRoad : OnRoad) += Length / Parts;
						Bad += Length / Parts;
					}
				}
			}
			if (Bad > Worst)
			{
				Worst = Bad;
				WorstWay = FString::Printf(TEXT("%s to %s"), Plan[i - 1].Place >= 0 ? *Data.Places[Plan[i - 1].Place].Id.ToString() : TEXT("a point"), Plan[i].Place >= 0 ? *Data.Places[Plan[i].Place].Id.ToString() : TEXT("a point"));
			}
		}
	}
	Report.Add(FString::Printf(TEXT("     %d ways on foot, %.1f km; %d without a way; straight ends %.1f km, %.0f m of them on a road; most on a road %.0f m, %s"),
		Ways, Along / 1000, None, AtEnds / 1000, EndsOnRoad, Worst, *WorstWay));
	// some verges and pavements touch the road in the data of the lanes: the same limit as Hoamat.Traffic.OnFoot
	Check(Ways > 0 && OnRoad < Along * 0.015, FString::Printf(TEXT("%.2f %% of the ways on foot is on a road outside a crossing"), Along > 0 ? OnRoad / Along * 100 : 0.));
#endif
}
