#include "HoamatFieldsSubsystem.h"
#include "HoamatFieldsView.h"

#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	/** Vineyards, orchards and houses' edges on the valley floor near Auer; metres */
	const FVector Busy(-5376, 20992, 0);

	/** Remembers like the destruction and the damage list */
	class FHoamatFieldsEar : public IHoamatFieldsGame
	{
	public:
		static int64 IdOf(const FVector& Foot) { return FMath::RoundToInt64(Foot.X / 10) * 1000003 + FMath::RoundToInt64(Foot.Y / 10); }
		virtual int32 AddThing(FName Kind, const FVector& Foot, float Yaw, float Length, FState& Out) override
		{
			Out.Id = IdOf(Foot);
			if (const FBroken* Old = Broken.Find(Out.Id))
			{
				Out.Stage = Old->Stage;
				Out.Yaw = Old->Yaw;
			}
			Kinds.FindOrAdd(Kind) += 1;
			Live += 1;
			Added += 1;
			return Added;
		}
		virtual void RemoveThing(int32 Thing) override { Live -= 1; }
		virtual void FindBroken(const FVector& Place, float Radius, TArray<FBroken>& Out) const override
		{
			for (const TPair<int64, FBroken>& One : Broken)
			{
				if (FVector::Dist2D(One.Value.Foot, Place) < Radius)
				{
					Out.Add(One.Value);
				}
			}
		}
		virtual float GetSeason() const override { return Season; }

		TMap<int64, FBroken> Broken;
		TMap<FName, int32> Kinds;
		int32 Live = 0, Added = 0;
		float Season = 2;
	};

	/** A small world with a flat floor 260 m above the sea, without a map */
	struct FFieldsWorld
	{
		UWorld* World = nullptr;
		UHoamatFieldsSubsystem* Fields = nullptr;
		AHoamatFieldsView* View = nullptr;
		FHoamatFieldsEar Ear;
		TArray<float> Own;
		int32 Before = 0;

		FFieldsWorld()
		{
			// also without the plants there has to be something to count
			if (IConsoleVariable* StandIns = IConsoleManager::Get().FindConsoleVariable(TEXT("Hoamat.Fields.StandIns")))
			{
				Before = StandIns->GetInt();
				StandIns->Set(2);
			}
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
			Fields = World->GetSubsystem<UHoamatFieldsSubsystem>();
			View = Fields->GetView();
			AActor* Floor = World->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Floor);
			Floor->SetRootComponent(Box);
			Box->SetBoxExtent(FVector(4000000, 4000000, 100));
			Box->SetCollisionProfileName(TEXT("BlockAll"));
			Box->RegisterComponent();
			Floor->SetActorLocation(FVector(Busy.X * 100, Busy.Y * 100, 25900));
			Fields->SetGame(&Ear);
		}
		~FFieldsWorld()
		{
			Fields->SetGame(nullptr);
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			if (IConsoleVariable* StandIns = IConsoleManager::Get().FindConsoleVariable(TEXT("Hoamat.Fields.StandIns")))
			{
				StandIns->Set(Before);
			}
		}
		void Run(float Seconds, const FVector& Speed = FVector::ZeroVector)
		{
			for (float Time = 0; Time < Seconds; Time += 1 / 60.f)
			{
				if (View->Eye.IsSet())
				{
					View->Eye = View->Eye.GetValue() + Speed * (1 / 60.0);
				}
				World->Tick(LEVELTICK_All, 1 / 60.f);
				Own.Add(Fields->GetCounts().Milliseconds);
				FTSTicker::GetCoreTicker().Tick(1 / 60.f);
				GFrameCounter++;
				// the jobs run in real time
				FPlatformProcess::Sleep(0.004f);
			}
		}
		bool Settle(const FVector& Metres, float Most = 240)
		{
			View->Eye = FVector(Metres.X * 100, Metres.Y * 100, 26200);
			Run(0.5f);
			for (float Time = 0; Time < Most && !Fields->IsSettled(); Time += 0.25f)
			{
				ProcessAsyncLoading(true, false, 0.01);
				Run(0.25f);
			}
			return Fields->IsSettled();
		}
		FString Costs()
		{
			Own.Sort();
			const FString Out = FString::Printf(TEXT("middle %.3f, 99 %% %.3f, worst %.3f ms"), Own[Own.Num() / 2], Own[Own.Num() * 99 / 100], Own.Last());
			Own.Reset();
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatFieldsStreamTest, "Hoamat.Fields.Stream", Flags)
bool FHoamatFieldsStreamTest::RunTest(const FString&)
{
	FFieldsWorld W;
	if (!TestNotNull(TEXT("There are fields"), W.View))
	{
		return false;
	}
	TestTrue(TEXT("Everything is there after a while"), W.Settle(Busy));
	const FHoamatFieldsCounts Here = W.Fields->GetCounts();
	AddInfo(FString::Printf(TEXT("HOAMAT %d tiles, %d meshes in %d groups, %d card groups with %d triangles, %d can break; %s"), Here.Tiles, Here.Meshes, Here.MeshGroups, Here.CardGroups, Here.CardTriangles, Here.Things, *W.Costs()));
	TestTrue(TEXT("Real meshes near"), Here.Meshes > 2000);
	TestTrue(TEXT("Cards further away"), Here.CardTriangles > 20000);
	TestTrue(TEXT("Things can break"), Here.Things > 200);
	TestTrue(TEXT("Ground read back"), W.View->CheckGround() < 0.02f);
	int32 Classes[6] = {};
	for (int32 i = 0; i < 4000; ++i)
	{
		Classes[W.Fields->GroundAt(FVector(Busy.X - 100 + i % 200, Busy.Y - 100 + i / 20, 0) * 100)] += 1;
	}
	TestTrue(TEXT("Soil and grass under the rows"), Classes[1] > 0 && Classes[2] > 0);
	// 40 s at 120 km/h
	W.Run(40, FVector(0, -3333, 0));
	const FHoamatFieldsCounts Then = W.Fields->GetCounts();
	AddInfo(FString::Printf(TEXT("HOAMAT after 1.3 km at 120 km/h: %d tiles, %d meshes, %d can break; %s"), Then.Tiles, Then.Meshes, Then.Things, *W.Costs()));
	TestEqual(TEXT("As many things here as there"), W.Ear.Live, Then.Things);
	// far away: everything goes
	TestTrue(TEXT("Settles where nothing is"), W.Settle(FVector(400000, 400000, 0)));
	W.Run(2);
	const FHoamatFieldsCounts Gone = W.Fields->GetCounts();
	TestEqual(TEXT("No tiles"), Gone.Tiles, 0);
	TestEqual(TEXT("No meshes"), Gone.Meshes, 0);
	TestEqual(TEXT("No things"), W.Ear.Live, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatFieldsBreakTest, "Hoamat.Fields.Break", Flags)
bool FHoamatFieldsBreakTest::RunTest(const FString&)
{
	FFieldsWorld W;
	if (!TestNotNull(TEXT("There are fields"), W.View) || !TestTrue(TEXT("Everything is there"), W.Settle(Busy)))
	{
		return false;
	}
	const int32 Meshes = W.Fields->GetCounts().Meshes;
	TArray<FVector> Feet;
	for (const FFieldsKind& Kind : W.View->GetCatalog().Kinds)
	{
		FVector Foot;
		float Yaw = 0;
		if (!Kind.Thing.IsNone() && W.View->FindThing(Kind.Thing, Foot, Yaw))
		{
			W.Fields->ThingChanged(Foot, 1, Yaw + 90);
			W.Run(0.2f);
			W.Fields->ThingChanged(Foot, 2, Yaw + 90);
			Feet.Add(Foot);
			IHoamatFieldsGame::FBroken One;
			One.Foot = Foot;
			One.Stage = 2;
			One.Yaw = Yaw + 90;
			W.Ear.Broken.Add(FHoamatFieldsEar::IdOf(Foot), One);
		}
	}
	TestTrue(TEXT("Something was broken"), Feet.Num() >= 3);
	W.Run(3);
	TestEqual(TEXT("All of them are remembered"), W.Fields->GetCounts().Broken, Feet.Num());
	TestTrue(TEXT("Nothing got lost"), W.Fields->GetCounts().Meshes >= Meshes);
	// away and back: it still lies there, also when it is built from cards again
	TestTrue(TEXT("Away"), W.Settle(Busy + FVector(0, -9000, 0)));
	TestTrue(TEXT("Back"), W.Settle(Busy));
	TestEqual(TEXT("Still broken"), W.Fields->GetCounts().Broken, Feet.Num());
	// a saved game in which nothing is broken, and back again
	const TMap<int64, IHoamatFieldsGame::FBroken> Saved = W.Ear.Broken;
	W.Ear.Broken.Reset();
	W.Fields->CompareAll();
	TestEqual(TEXT("Whole after loading"), W.Fields->GetCounts().Broken, 0);
	W.Ear.Broken = Saved;
	W.Fields->CompareAll();
	TestEqual(TEXT("Broken after loading"), W.Fields->GetCounts().Broken, Feet.Num());
	TestTrue(TEXT("Settles again"), W.Settle(Busy));
	W.Ear.Broken.Reset();
	for (const FVector& Foot : Feet)
	{
		W.Fields->ThingChanged(Foot, 0, 0);
	}
	TestTrue(TEXT("Settles after the repair"), W.Settle(Busy));
	TestEqual(TEXT("Repaired"), W.Fields->GetCounts().Broken, 0);
	TestEqual(TEXT("As before"), W.Fields->GetCounts().Meshes, Meshes);
	AddInfo(FString::Printf(TEXT("HOAMAT %d kinds broken and repaired; %s"), Feet.Num(), *W.Costs()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatFieldsSeasonTest, "Hoamat.Fields.Season", Flags)
bool FHoamatFieldsSeasonTest::RunTest(const FString&)
{
	FFieldsWorld W;
	if (!TestNotNull(TEXT("There are fields"), W.View) || !TestTrue(TEXT("Everything is there"), W.Settle(Busy)))
	{
		return false;
	}
	const int32 Meshes = W.Fields->GetCounts().Meshes;
	for (const float Season : { 0.f, 1.f, 3.f })
	{
		W.Ear.Season = Season;
		W.Run(1);
		TestTrue(TEXT("Settles in the new season"), W.Settle(Busy));
		const int32 Now = W.Fields->GetCounts().Meshes;
		TestTrue(TEXT("As many meshes in every season"), FMath::Abs(Now - Meshes) < Meshes / 5);
	}
	AddInfo(FString::Printf(TEXT("HOAMAT seasons: %s"), *W.Costs()));
	return true;
}

#endif
