#include "HoamatTasksPlayer.h"
#include "HoamatTasksSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TaskJson.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString TasksFolder()
	{
		FString Out;
		return FParse::Value(FCommandLine::Get(), TEXT("TasksData="), Out) ? Out : FPaths::ProjectContentDir() / TEXT("Hoamat/Tasks");
	}

	FString PeopleFolder()
	{
		FString Out;
		return FParse::Value(FCommandLine::Get(), TEXT("PeopleData="), Out) ? Out : FPaths::ProjectContentDir() / TEXT("Hoamat/People/Data");
	}

	/** A small world with the subsystem, without a map */
	struct FTaskTestWorld
	{
		UWorld* World = nullptr;
		UHoamatTasksSubsystem* Tasks = nullptr;

		FTaskTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
			Tasks = World->GetSubsystem<UHoamatTasksSubsystem>();
		}
		~FTaskTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTasksPlayedTest, "Hoamat.Tasks.Played", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHoamatTasksPlayedTest::RunTest(const FString& Parameters)
{
	FTaskFiles Files;
	for (const FString& Folder : { TasksFolder(), PeopleFolder() })
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Folder / TEXT("*.json")), true, false);
		for (const FString& File : Found)
		{
			FString Content;
			FFileHelper::LoadFileToString(Content, *(Folder / File));
			Files.Emplace(File, Content);
		}
	}
	// metres by road between the places, if the test script made them
	TSharedPtr<FJsonObject> Table;
	FString Name, Json;
	if (FParse::Value(FCommandLine::Get(), TEXT("TasksRoads="), Name) && FFileHelper::LoadFileToString(Json, *Name))
	{
		Table = TaskJson::Parse(Json);
	}
	FTaskData Places;
	for (const TPair<FString, FString>& File : Files)
	{
		if (File.Key == TEXT("places.json"))
		{
			Places.AddFile(File.Key, File.Value);
		}
	}
	struct FNear
	{
		FVector2D At;
		FString Id;
		TSharedPtr<FJsonObject> Row;
	};
	TArray<FNear> Known;
	for (const TPair<FName, FTaskPlace>& Place : Places.Places)
	{
		const FString Id = Place.Key.ToString();
		if (const TSharedPtr<FJsonObject> Row = Table.IsValid() ? TaskJson::Object(*Table, *Id) : nullptr)
		{
			Known.Add({ Place.Value.At, Id, Row });
		}
	}
	const auto Road = [&Known](const FVector2D& A, const FVector2D& B) -> float
	{
		const double Straight = FVector2D::Distance(A, B);
		if (Known.Num() == 0 || Straight < 150)
		{
			return float(Straight * 1.3);
		}
		const auto Closest = [&Known](const FVector2D& At)
		{
			int32 Best = 0;
			for (int32 i = 1; i < Known.Num(); ++i)
			{
				Best = FVector2D::DistSquared(Known[i].At, At) < FVector2D::DistSquared(Known[Best].At, At) ? i : Best;
			}
			return Best;
		};
		const int32 From = Closest(A), To = Closest(B);
		return From == To ? float(Straight * 1.3) : float(FMath::Max(Straight, TaskJson::Double(*Known[From].Row, *Known[To].Id, 2 * Straight)));
	};

	const double Begin = FPlatformTime::Seconds();
	FTaskChecks Checks;
	Checks.Run(Files, Road);
	for (const FString& Line : Checks.Report)
	{
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s"), *Line);
	}
	for (const FString& Line : Checks.Remarks)
	{
		UE_LOG(LogTemp, Display, TEXT("HOAMAT remark: %s"), *Line);
	}
	for (const FString& Line : Checks.Failures)
	{
		AddError(Line);
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %d tasks played in %.1f s, roads %s"), Checks.Played, FPlatformTime::Seconds() - Begin, Known.Num() > 0 ? TEXT("known") : TEXT("guessed"));
	return TestTrue(TEXT("Tasks were played"), Checks.Played > 100);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTasksWorldTest, "Hoamat.Tasks.World", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHoamatTasksWorldTest::RunTest(const FString& Parameters)
{
	FTaskTestWorld Test;
	UHoamatTasksSubsystem* Tasks = Test.Tasks;
	if (!TestNotNull(TEXT("Subsystem"), Tasks) || !TestTrue(TEXT("Data is read"), Tasks->StartTasks()))
	{
		return false;
	}
	TestEqual(TEXT("Problems in the data"), Tasks->GetData().Problems.Num(), 0);
	TestEqual(TEXT("Start money"), Tasks->GetMoney(), int64(25000));
	for (const FTaskDef& Def : Tasks->GetData().Tasks)
	{
		for (const FTaskStep& Step : Def.Steps)
		{
			const bool bVehicle = Step.Kind->Goal == ETaskGoal::Carry && !Step.bHomes && !Tasks->GetData().Thing(Step.What).Vehicle.IsNone();
			TestTrue(Def.Id.ToString() + TEXT(": says that the vehicle has to stop at the goal"), !bVehicle || (Step.Text.IsEmpty() && !Step.Kind->VehicleText.IsEmpty()));
		}
	}

	// a job in the world with the stand-in
	FTestTaskWorld& Around = Tasks->GetStandIn();
	Around.Me = Tasks->GetData().Place(TEXT("m_square"))->At;
	const TArray<FHoamatTaskOffer> Offers = Tasks->GetOffers(NAME_None);
	TestTrue(TEXT("Somebody has work on a morning"), Offers.Num() > 3);
	if (Offers.Num() == 0 || !TestTrue(TEXT("A job starts"), Tasks->StartJob(Offers[0].Id)))
	{
		return false;
	}
	Tasks->Tick(0.1f);
	TestEqual(TEXT("One line in the list"), Tasks->GetTasks().Num(), 1);
	TestFalse(TEXT("It has a text"), Tasks->GetTasks()[0].Step.IsEmpty());

	// save, a new game, load
	Tasks->ReportBroken(TEXT("fence"), 42, FVector(Around.Me * 100, 0), true);
	const FHoamatTasksState Saved = Tasks->CaptureState();
	Tasks->RestoreState(nullptr);
	TestEqual(TEXT("A new game has no tasks"), Tasks->GetTasks().Num(), 0);
	TestEqual(TEXT("A new game has nothing broken"), Tasks->GetRepairs().Num(), 0);
	Tasks->RestoreState(&Saved);
	TestEqual(TEXT("Loaded again"), Tasks->GetTasks().Num(), 1);
	TestEqual(TEXT("Broken again"), Tasks->GetRepairs().Num(), 1);
	TestEqual(TEXT("Saved is loaded"), Tasks->CaptureState().Json, Saved.Json);

	// police up to the release
	TestFalse(TEXT("Nobody saw it"), Tasks->ReportOffence(TEXT("Robbery"), FVector(Around.Me * 100, 0), 9, 1, false, false));
	Tasks->ReportOffence(TEXT("Robbery"), FVector(Around.Me * 100, 0), 9, 1, true, false);
	Tasks->ReportOffence(TEXT("Assault"), FVector(Around.Me * 100, 0), 9, 1, true, false);
	TestTrue(TEXT("Step 3"), Tasks->GetAttention().Step >= 3);
	bool bHeld = false;
	float Seconds = 0;
	for (; Seconds < 400 && !(bHeld && Tasks->GetAttention().Phase == TEXT("Calm")); Seconds += 0.1f)
	{
		Tasks->Tick(0.1f);
		bHeld |= Tasks->GetAttention().Phase == TEXT("Held");
	}
	TestTrue(TEXT("Arrested and released"), bHeld && Tasks->GetAttention().Step == 0);
	TestTrue(TEXT("It cost money"), Tasks->GetMoney() < 25000);
	TestFalse(TEXT("A child is never hurt"), Tasks->ReportHurt(1, FVector::ZeroVector, true, true));

	// cost of a frame with much going on
	for (const FHoamatTaskOffer& Offer : Tasks->GetOffers(NAME_None))
	{
		Tasks->StartJob(Offer.Id);
	}
	for (const FTaskDef& Def : Tasks->GetData().Tasks)
	{
		if (Def.bStory)
		{
			Around.SetHook(Def.Id, TEXT("active"));
		}
	}
	for (int32 i = 0; i < 100; ++i)
	{
		Tasks->ReportBroken(TEXT("lamp"), 100 + i, FVector((Around.Me + FVector2D(i * 30, 0)) * 100, 0), false);
	}
	Tasks->ReportOffence(TEXT("Explosion"), FVector(Around.Me * 100, 0), 10, 1, true, false);
	Tasks->Tick(1.1f);
	Around.bHidden = true;
	const int32 Running = Tasks->GetTasks().Num();
	const double Begin = FPlatformTime::Seconds();
	double Worst = 0;
	for (int32 i = 0; i < 600; ++i)
	{
		const double Before = FPlatformTime::Seconds();
		Tasks->Tick(1 / 60.f);
		Worst = FMath::Max(Worst, FPlatformTime::Seconds() - Before);
	}
	const double Mean = (FPlatformTime::Seconds() - Begin) / 600;
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %d tasks, %d broken places, police step %d: %.3f ms a frame, worst %.3f ms"), Running, Tasks->GetRepairs().Num(), Tasks->GetAttention().Step, 1000 * Mean, 1000 * Worst);
	return TestTrue(TEXT("Less than a third of a millisecond"), Mean < 0.00033);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTasksOldSaveTest, "Hoamat.Tasks.OldSave", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Saves from the time when a place was the middle of its house go on with the same homes, now at their doors */
bool FHoamatTasksOldSaveTest::RunTest(const FString& Parameters)
{
	FTaskTestWorld Before, Now;
	if (!TestTrue(TEXT("Data is read"), Before.Tasks->StartTasks() && Now.Tasks->StartTasks()))
	{
		return false;
	}
	int32 Moved = 0;
	for (TPair<FName, FTaskPlace>& Place : const_cast<FTaskData&>(Before.Tasks->GetData()).Places)
	{
		Moved += Place.Value.Out.IsZero() ? 0 : 1;
		Place.Value.At = Place.Value.Middle;
		Place.Value.Out = FVector2D::ZeroVector;
	}
	TestTrue(TEXT("Places of houses are at the door"), Moved > 100);

	const auto Homes = [](UHoamatTasksSubsystem& Tasks, const FTaskRun& Run)
	{
		TArray<FName> Out;
		for (const FVector2D& Spot : Run.Main.Spots)
		{
			FName Found;
			for (const FName& Home : Tasks.GetData().Homes(Tasks.GetRunner().CurrentStep(Run)->HomesTown))
			{
				Found = Tasks.GetData().Place(Home)->At.Equals(Spot, 0.01) ? Home : Found;
			}
			Out.Add(Found);
		}
		return Out;
	};
	int32 Rounds = 0;
	for (const FTaskDef& Def : Now.Tasks->GetData().Tasks)
	{
		for (int32 Index = 0; Index < Def.Steps.Num(); ++Index)
		{
			if (!Def.Steps[Index].bHomes)
			{
				continue;
			}
			for (int32 Seed = 1; Seed <= 20; ++Seed)
			{
				const TSharedPtr<FJsonObject> Old = TaskJson::Parse(FString::Printf(TEXT("{\"running\": [{\"id\": \"%s\", \"index\": %d, \"seed\": %d, \"main\": {\"done\": 1, \"begun\": true}}]}"), *Def.Id.ToString(), Index, Seed * 977));
				Before.Tasks->GetRunner().Load(Old.Get());
				const FTaskRun* Then = Before.Tasks->GetRunner().FindRun(Def.Id);
				// what the old game writes is what the new one reads
				const TSharedRef<FJsonObject> Saved = MakeShared<FJsonObject>();
				Before.Tasks->GetRunner().Save(*Saved);
				Now.Tasks->GetRunner().Load(&*Saved);
				const FTaskRun* Goes = Now.Tasks->GetRunner().FindRun(Def.Id);
				if (!TestTrue(FString::Printf(TEXT("%s goes on"), *Def.Id.ToString()), Then && Goes && Goes->Index == Index && Goes->Main.Done == Then->Main.Done))
				{
					return false;
				}
				const TArray<FName> Same = Homes(*Before.Tasks, *Then);
				TestTrue(FString::Printf(TEXT("%s, seed %d: the same homes in the same order"), *Def.Id.ToString(), Seed), !Same.Contains(FName()) && Same == Homes(*Now.Tasks, *Goes));
				++Rounds;
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %d old saves in the middle of a round loaded, %d places moved to the door"), Rounds, Moved);
	return TestTrue(TEXT("There are rounds"), Rounds > 0);
}

#endif
