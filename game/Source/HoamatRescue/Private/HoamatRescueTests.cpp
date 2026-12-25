#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "HoamatRescueStage.h"
#include "HoamatRescueSubsystem.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatRescueTest, "Hoamat.Rescue.Units", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A real fire of HoamatDestruction is put out by the crew, somebody is picked up, a policeman follows */
bool FHoamatRescueTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	World->GetWorldSettings()->NotifyBeginPlay();
	UHoamatRescueSubsystem* Rescue = UHoamatRescueSubsystem::Get(World);
	UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(World);
	FRescueStandIn Game;
	Rescue->Connect(&Game);
	World->SpawnActor<AHoamatRescueStage>()->Build();
	TArray<float> Costs;
	float Seconds = 0;
	const auto Run = [&](float Most, TFunctionRef<bool()> Until)
	{
		float T = 0;
		for (; T < Most && !Until(); T += 1 / 30.f)
		{
			World->Tick(LEVELTICK_All, 1 / 30.f);
			GFrameCounter++;
			Game.Move(1 / 30.f);
			Costs.Add(Rescue->GetMilliseconds());
		}
		Seconds += T;
		return T;
	};

	Run(1, [] { return false; });
	TestTrue(TEXT("it burns"), Fire->Ignite(FVector(0, 0, 60), 1, nullptr) > 0);
	int32 Unit = Rescue->Send(TEXT("FireEngine"), FVector2D(-110, 0), FVector2D(0, 0), false, true);
	TestEqual(TEXT("siren"), Game.Sirens, 1);
	bool bLine = false;
	const auto Phase = [&] { const FRescueUnit* One = Rescue->GetCore().Find(Unit); return One ? One->Phase : ERescuePhase::Lost; };
	const float Way = Run(90, [&] { return Phase() == ERescuePhase::Working; });
	float Far = 1000;
	const float Work = Run(500, [&]
	{
		const FRescueUnit* One = Rescue->GetCore().Find(Unit);
		bLine |= One->bLine;
		for (const FRescuePerson& Person : One->Crew)
		{
			for (const FFireSpot& Spot : Fire->GetCore().GetSpots())
			{
				Far = Spot.bFlames ? FMath::Min(Far, float(FVector::Dist2D(Spot.At, Person.At))) : Far;
			}
		}
		return One->Phase == ERescuePhase::Finished;
	});
	TestEqual(TEXT("done"), int32(Phase()), int32(ERescuePhase::Finished));
	TestEqual(TEXT("the fire is out"), Fire->GetFires().Num(), 0);
	TestTrue(TEXT("nobody goes into the flames"), Far > 4);
	Rescue->Dismiss(Unit);
	Run(5, [] { return false; });
	TestNull(TEXT("away"), Rescue->GetCore().Find(Unit));
	AddInfo(FString::Printf(TEXT("fire engine: on the way %.0f s, work %.0f s, hydrant %d, nobody nearer than %.1f m"), Way, Work, bLine, Far));

	Game.bLies = true;
	Game.PatientAt = FVector(-30, -30, 0);
	Unit = Rescue->Send(TEXT("Ambulance"), FVector2D(-80, -30), FVector2D(-30, -30), false, true);
	Run(120, [&] { return Phase() == ERescuePhase::Finished; });
	TestEqual(TEXT("picked up"), Game.Gone, 1);
	Rescue->Dismiss(Unit);

	Game.PlayerAt = FVector(-40, -60, 0);
	Unit = Rescue->Send(TEXT("Officer"), FVector2D(-100, -60), FVector2D(-40, -60), true, true);
	Run(25, [] { return false; });
	const FRescueUnit* Man = Rescue->GetCore().Find(Unit);
	TestTrue(TEXT("policeman is there and on the ground"), Man && FVector::Dist2D(Man->Crew[0].At, Game.PlayerAt) < 3.1 && FMath::Abs(Man->Crew[0].At.Z) < 0.1);
	Costs.Sort();
	AddInfo(FString::Printf(TEXT("rescue: %.0f s played, median %.3f, 99 %% %.3f, worst %.3f ms"), Seconds, Costs[Costs.Num() / 2], Costs[Costs.Num() * 99 / 100], Costs.Last()));
	Rescue->Connect(nullptr);
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
