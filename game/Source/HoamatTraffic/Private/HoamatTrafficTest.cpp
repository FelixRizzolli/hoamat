#if WITH_DEV_AUTOMATION_TESTS

#include "HoamatTrafficSettings.h"
#include "Algo/Find.h"
#include "Async/Async.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

using namespace HoamatTraffic;

namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** Settings and lanes of the area, read once */
	struct FArea
	{
		FSettings Set;
		FNetwork Net;
		FString Error;
		bool bGood = false;
	};

	const FArea& Area()
	{
		static FArea Out;
		static bool bRead = false;
		if (!bRead)
		{
			bRead = true;
			FString Name = TEXT("auer-montan");
			FParse::Value(FCommandLine::Get(), TEXT("HoamatTraffic="), Name);
			TMap<FString, FString> Maps;
			Out.bGood = ReadSettings(Out.Set, Maps, Out.Error) && ReadNetwork(Name, Out.Net, Out.Error);
		}
		return Out;
	}

	/** The lane or the one the other way, whichever is nearer to the goal */
	int32 QuickerSide(FSim& Sim, const FNetwork& Net, int32 Lane, float S, int32 Goal, ERoads Roads)
	{
		const int32 Other = Net.Lanes[Lane].Opposite;
		if (Other == INDEX_NONE)
		{
			return Lane;
		}
		const float Here = Sim.TimeToGoal(Lane, S, Goal, Roads), There = Sim.TimeToGoal(Other, 6, Goal, Roads);
		return Here < 0 || (There >= 0 && There < Here) ? Other : Lane;
	}

	struct FPlaceAndTime
	{
		const TCHAR* Name;
		float X, Y, Hour;
		int32 Month;
		bool bWeekend;
	};
	const FPlaceAndTime Hours[] = {
		{ TEXT("Auer.Evening"), -4060, 16950, 17, 5, false },
		{ TEXT("Auer.Morning"), -4060, 16950, 7.5f, 3, false },
		{ TEXT("Auer.Night"), -4060, 16950, 23, 0, false },
		{ TEXT("Montan.Harvest"), -3560, 18450, 17, 8, false },
		{ TEXT("Montan.Sunday"), -3560, 18450, 11, 6, true },
		{ TEXT("Valley.Harvest"), -4900, 20300, 17, 9, false },
	};

	/** What happened in an hour */
	struct FHourResult
	{
		int32 Crashes = 0, Hurt = 0, Blocked = 0, OffRoad = 0;
		double Driven = 0;
		TArray<FString> Notes;
	};

	void RunHour(const FArea& A, const FPlaceAndTime& H, int32 Seed, FHourResult& R)
	{
		FSim Sim(A.Net, A.Set, Seed);
		Sim.Centre = FVector3f(H.X, H.Y, 300);
		Sim.Now = FNow{ H.Hour, H.Month, H.bWeekend, 0 };
		Sim.Fill();
		int32 &Crashes = R.Crashes, &Hurt = R.Hurt, &Blocked = R.Blocked, &OffRoad = R.OffRoad;
		int64 Vehicles = 0, Walkers = 0;
		double Sum = 0, Worst = 0;
		struct FSlow { int32 Step; double Time, Processor; };
		TArray<FSlow> Slow;		// the worst ones: did they work that long or wait for the processor?
		TSet<uint64> Touching;
		TSet<uint32> Stuck;
		constexpr int32 Steps = 72000;
		for (int32 i = 0; i < Steps; ++i)
		{
			FPlatformTime::UpdateThreadCPUTime();
			const double Before = FPlatformTime::Seconds();
			Sim.Tick();
			const double Time = FPlatformTime::Seconds() - Before;
			Sum += Time;
			Worst = FMath::Max(Worst, Time);
			if (Time > .02)
			{
				FPlatformTime::UpdateThreadCPUTime();
				Slow.Add({ i, Time, FPlatformTime::GetLastIntervalThreadCPUTimeInSeconds() });
			}
			Vehicles += Sim.NumVehicles;
			Walkers += Sim.NumWalkers;
			TSet<uint64> Now;
			for (const FHit& Hit : Sim.Hits)
			{
				const FVehicle& V = Sim.Vehicles[Hit.A];
				const bool bOther = Hit.B != INDEX_NONE;
				const uint64 Key = uint64(V.Id) << 32 | (bOther ? Sim.Vehicles[Hit.B].Id : Sim.Walkers[Hit.Walker].Id);
				Now.Add(Key);
				const bool bMoves = V.Speed > .3f || (bOther && Sim.Vehicles[Hit.B].Speed > .3f);
				if (bMoves && !Touching.Contains(Key))
				{
					++(bOther ? Crashes : Hurt);
					R.Notes.Add(FString::Printf(TEXT("%.0f s: %s touches %s at %.0f %.0f, %.1f m/s"), Sim.Time, *A.Set.Kinds[V.Kind].Name.ToString(),
						bOther ? TEXT("a vehicle") : TEXT("a person"), Hit.P.X, Hit.P.Y, Hit.Speed));
				}
			}
			Touching = MoveTemp(Now);
			if (i % 20 == 0)
			{
				for (const FVehicle& V : Sim.Vehicles)
				{
					if (V.State != EDrive::Driving)
					{
						continue;
					}
					const FLane& Lane = A.Net.Lanes[V.Path[V.On]];
					if (Lane.bPath)
					{
						bool bKnown = true;
						if (V.Stuck > 60)
						{
							Stuck.Add(V.Id, &bKnown);
							Blocked += !bKnown;
						}
					}
					else if (Lane.Left == INDEX_NONE && Lane.Right == INDEX_NONE)
					{
						const float Width = A.Net.WidthAt(V.Path[V.On], V.S), Half = A.Set.Kinds[V.Kind].Width / 2;
						const bool bTwoWay = Lane.Opposite != INDEX_NONE;
						OffRoad += V.Side - Half < (bTwoWay ? -Width * .75f : -Width * .5f) - .5f || V.Side + Half > (bTwoWay ? Width * .25f : Width * .5f) + .5f;
					}
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("HOAMAT hour %s seed %d: vehicles %d persons %d driven %.0f km walked %.0f km collisions %d persons touched %d stood a minute in a junction %d off the road %d s given up %d step mean %.3f ms worst %.2f ms"),
			H.Name, Seed, int32(Vehicles / Steps), int32(Walkers / Steps), Sim.Counts.Driven, Sim.Counts.Walked, Crashes, Hurt, Blocked, OffRoad, Sim.Counts.GivenUp, Sum / Steps * 1000, Worst * 1000);
		Slow.Sort([](const FSlow& X, const FSlow& Y) { return X.Time > Y.Time; });
		FString Text;
		double Lost = 0;
		for (int32 i = 0; i < Slow.Num(); ++i)
		{
			Lost += Slow[i].Time - Slow[i].Processor;
			Text += i < 5 ? FString::Printf(TEXT(" step %d took %.0f ms with %.0f ms of processor;"), Slow[i].Step, Slow[i].Time * 1000, Slow[i].Processor * 1000) : FString();
		}
		UE_LOG(LogTemp, Display, TEXT("HOAMAT slow %s seed %d: %d steps above 20 ms, waited %.0f ms in all;%s"), H.Name, Seed, Slow.Num(), Lost * 1000, *Text);
		R.Driven = Sim.Counts.Driven;
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FHoamatTrafficHourTest, "Hoamat.Traffic.Hour", Flags)

void FHoamatTrafficHourTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const FPlaceAndTime& H : Hours)
	{
		Names.Add(H.Name);
		Commands.Add(H.Name);
	}
}

/** Hours of traffic on the real network: who touches whom, who stands in a junction, who leaves the road */
bool FHoamatTrafficHourTest::RunTest(const FString& Command)
{
	const FArea& A = Area();
	if (!TestTrue(TEXT("Lanes are there: ") + A.Error, A.bGood))
	{
		return false;
	}
	const FPlaceAndTime& H = *Algo::FindByPredicate(Hours, [&](const FPlaceAndTime& P) { return Command == P.Name; });
	// single hours with the same rules have between 0 and 5 collisions, so four of them count together
	constexpr int32 Seeds = 4;
	FHourResult Results[Seeds];
	TArray<TFuture<void>> Others;
	for (int32 i = 1; i < Seeds; ++i)
	{
		Others.Add(Async(EAsyncExecution::Thread, [&A, &H, &Results, i] { RunHour(A, H, i + 1, Results[i]); }));
	}
	RunHour(A, H, 1, Results[0]);
	for (const TFuture<void>& Other : Others)
	{
		Other.Wait();
	}
	float Crashes = 0, Hurt = 0, Blocked = 0, OffRoad = 0;
	double Driven = 0;
	for (int32 i = 0; i < Seeds; ++i)
	{
		const FHourResult& R = Results[i];
		Crashes += float(R.Crashes) / Seeds;
		Hurt += float(R.Hurt) / Seeds;
		Blocked += float(R.Blocked) / Seeds;
		OffRoad += float(R.OffRoad) / Seeds;
		Driven += R.Driven / Seeds;
		for (const FString& Note : R.Notes)
		{
			AddInfo(FString::Printf(TEXT("seed %d, "), i + 1) + Note);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT mean of %d hours %s: collisions %.2f persons touched %.2f stood a minute in a junction %.2f off the road %.1f s"), Seeds, H.Name, Crashes, Hurt, Blocked, OffRoad);
	TestTrue(TEXT("Junctions stay open"), Blocked <= 20);
	TestTrue(TEXT("Nobody drives into another vehicle more than now and then"), Crashes <= 3);
	TestTrue(TEXT("People are hardly ever touched"), Hurt <= 10);
	TestTrue(TEXT("Vehicles stay on the road"), OffRoad <= 30);
	TestTrue(TEXT("Something is going on"), Driven > 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTrafficSameTest, "Hoamat.Traffic.SameSeed", Flags)

/** The same seed gives the same traffic, with and without other threads for the routes */
bool FHoamatTrafficSameTest::RunTest(const FString&)
{
	const FArea& A = Area();
	if (!TestTrue(TEXT("Lanes are there: ") + A.Error, A.bGood))
	{
		return false;
	}
	FVector3f Sums[2] = { FVector3f::ZeroVector, FVector3f::ZeroVector };
	for (int32 Run = 0; Run < 2; ++Run)
	{
		FSim Sim(A.Net, A.Set, 7);
		TMap<FTableJob*, TFuture<void>> Jobs;
		if (Run == 1)
		{
			Sim.StartJob = [&](const TSharedPtr<FTableJob>& Job) { Jobs.Add(Job.Get(), Async(EAsyncExecution::ThreadPool, [Job] { Job->Run(); })); };
			Sim.FinishJob = [&](FTableJob& Job) { Jobs.FindAndRemoveChecked(&Job).Wait(); };
		}
		Sim.Centre = FVector3f(-4060, 16950, 240);
		Sim.Now.Hour = 17;
		Sim.Fill();
		for (int32 i = 0; i < 6000; ++i)
		{
			Sim.Tick();
		}
		for (const FVehicle& V : Sim.Vehicles)
		{
			Sums[Run] += V.State != EDrive::Free ? V.Pose.P : FVector3f::ZeroVector;
		}
		for (const FWalker& W : Sim.Walkers)
		{
			Sums[Run] += W.State != EWalk::Free ? W.Pose.P : FVector3f::ZeroVector;
		}
		for (auto& Pair : Jobs)
		{
			Pair.Value.Wait();
		}
	}
	TestTrue(FString::Printf(TEXT("Sum of all places: %s and %s"), *Sums[0].ToString(), *Sums[1].ToString()), Sums[0] == Sums[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTrafficFootTest, "Hoamat.Traffic.OnFoot", Flags)

/** The points of a way on foot are as long as the way, and people are on a road only where they cross it */
bool FHoamatTrafficFootTest::RunTest(const FString&)
{
	const FArea& A = Area();
	if (!TestTrue(TEXT("Lanes are there: ") + A.Error, A.bGood))
	{
		return false;
	}
	TArray<int32> Town;
	for (int32 i = 0; i < A.Net.Ways.Num(); ++i)
	{
		if (A.Net.Ways[i].bTown && A.Net.Ways[i].Kind != EWay::Crossing)
		{
			Town.Add(i);
		}
	}
	if (!TestTrue(TEXT("Ways in town"), Town.Num() > 100))
	{
		return false;
	}
	FSim Sim(A.Net, A.Set, 1);
	FRandomStream Random(5);
	int32 Trips = 0, None = 0, Marked = 0, Unmarked = 0;
	float Walked = 0, OnRoad = 0, Crossing = 0, Wrong = 0;
	for (int32 Try = 0; Try < 20000 && Trips < 300; ++Try)
	{
		const int32 From = Town[Random.RandHelper(Town.Num())], To = Town[Random.RandHelper(Town.Num())];
		const float FromS = Random.FRand() * A.Net.Ways[From].Length, ToS = Random.FRand() * A.Net.Ways[To].Length;
		const float Straight = (A.Net.OnWay(From, FromS).P - A.Net.OnWay(To, ToS).P).Size();
		if (Straight < 50 || Straight > 900)
		{
			continue;
		}
		++Trips;
		TArray<int32> Route;
		float Length = 0;
		if (!Sim.RouteOnFoot(From, FromS, To, ToS, Route, Length))
		{
			++None;
			continue;
		}
		for (const int32 Way : Route)
		{
			Marked += A.Net.Ways[Way].Kind == EWay::Crossing && A.Net.Ways[Way].bMarked;
			Unmarked += A.Net.Ways[Way].Kind == EWay::Crossing && !A.Net.Ways[Way].bMarked;
		}
		TArray<FVector3f> Line;
		A.Net.RoutePoints(From, FromS, To, ToS, Route, Line);
		float Sum = 0;
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector3f D = Line[i + 1] - Line[i];
			const float Part = FVector2f(D.X, D.Y).Size();
			Sum += Part;
			for (float S = .25f; S < Part; S += .5f)
			{
				bool bCrossing = false;
				const bool bRoad = A.Net.IsOnRoad(Line[i] + D * (S / Part), bCrossing);
				Walked += .5f;
				OnRoad += bRoad && !bCrossing ? .5f : 0;
				Crossing += bCrossing ? .5f : 0;
			}
		}
		Wrong = FMath::Max(Wrong, FMath::Abs(Sum - Length));
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT on foot: %d trips, %d without a way, %.1f km, on a road %.2f %%, on a crossing %.2f %%, crossings marked %d unmarked %d, points and length differ by %.2f m"),
		Trips, None, Walked / 1000, OnRoad / FMath::Max(Walked, 1.f) * 100, Crossing / FMath::Max(Walked, 1.f) * 100, Marked, Unmarked, Wrong);
	TestEqual(TEXT("Trips"), Trips, 300);
	TestTrue(TEXT("Nearly all have a way"), None <= 15);
	TestTrue(TEXT("The points are the way"), Wrong < 1);
	TestTrue(TEXT("On a road only on crossings"), OnRoad < Walked * .015f);
	TestTrue(TEXT("Crossings are found"), Crossing > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTrafficLongTest, "Hoamat.Traffic.LongVehicles", Flags)

/** Buses really drive and stop at bus stops, and a fire engine gets from one end of Auer to the other */
bool FHoamatTrafficLongTest::RunTest(const FString&)
{
	const FArea& A = Area();
	if (!TestTrue(TEXT("Lanes are there: ") + A.Error, A.bGood))
	{
		return false;
	}
	// a bend of no radius at the end of a lane keeps everything long out of the whole road
	int32 Sharp = 0;
	for (int32 i = 0; i < A.Net.Lanes.Num(); ++i)
	{
		Sharp += !A.Net.Lanes[i].bPath && A.Net.MinRadius[i] < 1;
	}
	TestEqual(TEXT("Lanes with a bend of no radius"), Sharp, 0);

	const FVector3f Middle(-4060, 16950, 240);
	const auto KindOf = [&](const TCHAR* Name) { return A.Set.Kinds.IndexOfByPredicate([&](const FKind& K) { return K.Name == Name; }); };
	const int32 Bus = KindOf(TEXT("Bus"));
	{
		FSim Sim(A.Net, A.Set, 2);
		Sim.Centre = Middle;
		Sim.Now.Hour = 17;
		Sim.Fill();
		TMap<uint32, float> Ways;
		for (int32 i = 0; i < 36000; ++i)
		{
			Sim.Tick();
			for (const FVehicle& V : Sim.Vehicles)
			{
				if (V.Kind == Bus && V.State == EDrive::Driving)
				{
					Ways.FindOrAdd(V.Id) += V.Speed * FSim::Step;
				}
			}
		}
		int32 Far = 0;
		float Sum = 0;
		for (const auto& Pair : Ways)
		{
			Far += Pair.Value > 500;
			Sum += Pair.Value;
		}
		UE_LOG(LogTemp, Display, TEXT("HOAMAT buses: %d in half an hour, %.1f km together, %d of them further than 500 m, %d halts at bus stops"), Ways.Num(), Sum / 1000, Far, Sim.Counts.BusStops);
		TestTrue(TEXT("Buses drive further than 500 m"), Far >= 3);
		TestTrue(TEXT("Buses stop at bus stops"), Sim.Counts.BusStops >= 3);
	}
	{
		FSim Sim(A.Net, A.Set, 5);
		Sim.Centre = Middle;
		Sim.Now.Hour = 17;
		Sim.Fill();
		int32 From = INDEX_NONE, To = INDEX_NONE;
		float FromS = 0, ToS = 0;
		Sim.NearestLane(FVector3f(-4545, 17332, 230), 80, ERoads::Rescue, From, FromS);
		Sim.NearestLane(Middle, 80, ERoads::Rescue, To, ToS);
		const int32 Goal = Sim.AddGoal(To, ToS);
		while (!Sim.Prepare(Goal, ERoads::Rescue))
		{
			Sim.Tick();
		}
		From = QuickerSide(Sim, A.Net, From, FromS, Goal, ERoads::Rescue);
		if (TestTrue(TEXT("There is a way for a fire engine"), Sim.TimeToGoal(From, FromS, Goal, ERoads::Rescue) >= 0))
		{
			const int32 Unit = Sim.AddVehicle(KindOf(TEXT("FireEngine")), From, 6, Goal, true);
			Sim.Vehicles[Unit].bKeep = true;
			Sim.Vehicles[Unit].bBlueLight = true;
			float Time = 0, Way = 0;
			while (!Sim.IsAtGoal(Unit) && Time < 600)
			{
				Sim.Tick();
				Time += FSim::Step;
				Way += Sim.Vehicles[Unit].Speed * FSim::Step;
			}
			UE_LOG(LogTemp, Display, TEXT("HOAMAT fire engine: %.0f m in %.0f s"), Way, Time);
			TestTrue(FString::Printf(TEXT("The fire engine arrives after %.0f s"), Time), Time < 600 && Way > 300);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatTrafficChaosTest, "Hoamat.Traffic.Chaos", Flags)

/** Panic, a closed road, a blue light and a wreck on the road */
bool FHoamatTrafficChaosTest::RunTest(const FString&)
{
	const FArea& A = Area();
	if (!TestTrue(TEXT("Lanes are there: ") + A.Error, A.bGood))
	{
		return false;
	}
	FSim Sim(A.Net, A.Set, 3);
	const FVector3f Middle(-4060, 16950, 240);
	Sim.Centre = Middle;
	Sim.Now.Hour = 17;
	Sim.Fill();
	const auto Run = [&](float Seconds)
	{
		for (int32 i = 0; i < Seconds / FSim::Step; ++i)
		{
			Sim.Tick();
		}
	};
	Run(60);

	// people run away, each of them and not only on average
	Sim.Frighten(Middle, 120, 1);
	TMap<uint32, float> Before;
	for (const FWalker& W : Sim.Walkers)
	{
		if (W.State == EWalk::Fleeing)
		{
			Before.Add(W.Id, (W.Pose.P - Middle).Size());
		}
	}
	Run(5);
	int32 Away = 0, Nearer = 0;
	float Way = 0;
	for (const FWalker& W : Sim.Walkers)
	{
		const float* Old = W.State != EWalk::Free ? Before.Find(W.Id) : nullptr;
		if (Old)
		{
			const float More = (W.Pose.P - Middle).Size() - *Old;
			Away += More > 1;
			Nearer += More < -1;
			Way += More;
		}
	}
	const int32 Fled = Before.Num();
	UE_LOG(LogTemp, Display, TEXT("HOAMAT panic: %d people, %d further away after 5 s, %d nearer, %.1f m on average"), Fled, Away, Nearer, Way / FMath::Max(Fled, 1));
	TestTrue(TEXT("Somebody was near"), Fled > 10);
	TestTrue(FString::Printf(TEXT("They run away: %d of %d, %d nearer"), Away, Fled, Nearer), Away >= Fled * .85f && Nearer <= Fled * .08f);

	// a closed road: after a while nobody drives in it any more
	const FVehicle* Some = Sim.Vehicles.FindByPredicate([&](const FVehicle& V) { return V.State == EDrive::Driving && !A.Net.Lanes[V.Path[V.On]].bPath && A.Net.Lanes[V.Path[V.On]].Length > 60; });
	if (TestNotNull(TEXT("A vehicle on a long lane"), Some))
	{
		const int32 Lane = Some->Path[Some->On];
		const FVector3f Place = A.Net.OnLane(Lane, A.Net.Lanes[Lane].Length / 2).P;
		Sim.SetClosed(FVector2f(Place.X, Place.Y), 5, true);
		Run(240);
		int32 In = 0;
		for (const FVehicle& V : Sim.Vehicles)
		{
			In += V.State == EDrive::Driving && V.Path[V.On] == Lane;
		}
		TestTrue(FString::Printf(TEXT("%d vehicles in the closed road"), In), In <= 1);
		Sim.SetClosed(FVector2f(Place.X, Place.Y), 5, false);
	}

	// something stands on every second parking place, for example a lent tractor: nobody is put into it
	{
		FSim Other(A.Net, A.Set, 5);
		Other.Centre = Middle;
		Other.Now.Hour = 17;
		TArray<int32> Taken;
		for (int32 i = 0; i < A.Net.Places.Num(); i += 2)
		{
			if ((FVector2f(A.Net.Places[i].P.X, A.Net.Places[i].P.Y) - FVector2f(Middle.X, Middle.Y)).Size() < 500)
			{
				FObstacle O;
				O.Id = i + 1;
				O.P = A.Net.Places[i].P;
				O.Yaw = A.Net.Places[i].Yaw;
				O.HalfLength = 2;
				O.HalfWidth = .9f;
				O.Kind = FObstacle::EKind::Vehicle;
				Other.Obstacles.Add(O);
				Taken.Add(i);
			}
		}
		Other.Fill();
		int32 Parked = 0, Inside = 0;
		for (const FVehicle& V : Other.Vehicles)
		{
			Parked += V.State == EDrive::Parked;
			Inside += V.State == EDrive::Parked && Taken.Contains(V.Place);
		}
		TestTrue(TEXT("Places for this test"), Taken.Num() > 5);
		TestEqual(FString::Printf(TEXT("Of %d parked vehicles, in something that stands there"), Parked), Inside, 0);
	}

	// a unit with a blue light is quicker than a car
	// (a single trip is luck: a lorry ahead, a level crossing)
	float Times[2] = {};
	for (int32 Trip = 0; Trip < 8; ++Trip)
	{
		const int32 i = Trip % 2;
		FSim Other(A.Net, A.Set, 1 + Trip / 2);
		Other.Centre = Middle;
		Other.Now.Hour = 17;
		Other.Fill();
		int32 From = INDEX_NONE, To = INDEX_NONE;
		float FromS = 0, ToS = 0;
		A.Net.NearestLane(FVector3f(-4545, 17332, 230), 80, false, From, FromS);
		A.Net.NearestLane(Middle, 80, false, To, ToS);
		const int32 Goal = Other.AddGoal(To, ToS);
		while (!Other.Prepare(Goal, ERoads::Car))
		{
			Other.Tick();
		}
		From = QuickerSide(Other, A.Net, From, FromS, Goal, ERoads::Car);
		const int32 Unit = Other.AddVehicle(i == 0 ? 0 : A.Set.Kinds.IndexOfByPredicate([](const FKind& K) { return K.Name == TEXT("Police"); }), From, 6, Goal, true);
		Other.Vehicles[Unit].bKeep = true;
		Other.Vehicles[Unit].bBlueLight = i == 1;
		float Time = 0;
		while (!Other.IsAtGoal(Unit) && Time < 600)
		{
			Other.Tick();
			Time += FSim::Step;
		}
		TestTrue(FString::Printf(TEXT("Trip %d arrives"), Trip), Time < 600);
		Times[i] += Time / 4;
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT chaos: car %.0f s, blue light %.0f s"), Times[0], Times[1]);
	TestTrue(FString::Printf(TEXT("Blue light %.0f s, car %.0f s"), Times[1], Times[0]), Times[1] < Times[0]);

	// somebody leaves the vehicle in the road, others get past it or turn round, nobody drives into it
	Sim.Counts = FCounts();
	int32 Left = INDEX_NONE;
	for (int32 i = 0; i < Sim.Vehicles.Num() && Left == INDEX_NONE; ++i)
	{
		const FVehicle& V = Sim.Vehicles[i];
		if (V.State == EDrive::Driving && !A.Net.Lanes[V.Path[V.On]].bPath && A.Net.Lanes[V.Path[V.On]].Class <= 4)
		{
			Left = i;
		}
	}
	if (TestTrue(TEXT("A vehicle to leave"), Left != INDEX_NONE))
	{
		TestTrue(TEXT("The driver is out"), Sim.Abandon(Left, false) != INDEX_NONE);
		int32 Hits = 0;
		for (int32 i = 0; i < 2400; ++i)
		{
			Sim.Tick();
			for (const FHit& Hit : Sim.Hits)
			{
				Hits += Hit.B == Left && Hit.Speed > 1;
			}
		}
		TestTrue(FString::Printf(TEXT("The wreck was hit in %d steps"), Hits), Hits < 10);
	}
	return true;
}

#endif
