#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "HoamatPeopleAppearance.h"
#include "HoamatPeopleMath.h"
#include "HoamatPeoplePoses.h"
#include "HoamatPeopleSettings.h"
#include "HoamatPeopleStandIns.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if WITH_DEV_AUTOMATION_TESTS

// Run with tools\test-people.ps1, which also makes the 300 invented persons these tests need.

namespace
{
	constexpr float M = 100;
	constexpr int32 PerDay = PeopleCalendar::MinutesPerDay;
	/** The speed of the clock in the game: a day takes 2.4 hours */
	constexpr float GameClock = 10;
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	/** A simulation without a world */
	struct FTestPeople
	{
		FPeopleData Data;
		FStandInPeopleWorld World;
		FStandInPeopleMovement Movement;
		FNoPeopleBodies Bodies;
		UHoamatPeopleSettings* Settings = nullptr;
		FPeopleSim Sim;
		FPeopleView View;
		TArray<FString> Problems;

		FTestPeople() { Settings = NewObject<UHoamatPeopleSettings>(); Settings->AddToRoot(); }
		~FTestPeople() { Settings->RemoveFromRoot(); }

		bool Load()
		{
			FString Folder;
			FParse::Value(FCommandLine::Get(), TEXT("PeopleData="), Folder);
			FParse::Value(FCommandLine::Get(), TEXT("PeopleShare="), Settings->FastClockShare);
			return Data.Load(Folder, Problems);
		}

		void Start(const FDateTime& Time, uint32 Seed, float Speed)
		{
			World.Time = (Time - PeopleCalendar::DateOf(0)).GetTotalMinutes();
			World.Seed = Seed;
			World.Speed = Speed;
			Movement.World = &World;
			Sim.Init(Data, *Settings, World, Movement, Bodies, Seed);
		}

		void StandAt(const FVector2D& Pos, const FVector& Direction = FVector::ForwardVector)
		{
			View.Player = FVector(Pos, 0);
			View.Eye = View.Player + FVector(0, 0, 170);
			View.Direction = Direction;
			View.Velocity = FVector::ZeroVector;
		}

		void Tick(float Seconds)
		{
			World.Time += Seconds * World.Speed / 60;
			Sim.Tick(Seconds, View);
		}

		void Run(float Seconds, float Step = 0.1f)
		{
			for (float Time = 0; Time < Seconds; Time += Step)
			{
				Tick(Step);
			}
		}

		/** First visible grown-up near the player */
		int32 FindAdult(TFunctionRef<bool(const FPeoplePerson&)> Fits, float Metres = 50) const
		{
			for (int32 i = 0; i < Data.Persons.Num(); ++i)
			{
				if (Sim.HasBody(i) && Sim.CanBeHurt(i) && Sim.ReactionOf(i) == EHoamatReaction::None
					&& FVector::Dist2D(Sim.PositionOf(i), View.Player) < Metres * M && Fits(Data.Persons[i]))
				{
					return i;
				}
			}
			return INDEX_NONE;
		}

		FVector2D Square() const
		{
			const int32 Square = Data.FindPlace(TEXT("square_montan"));
			return Data.Places[Square >= 0 ? Square : FMath::Max(0, Data.Places.IndexOfByPredicate([](const FPeoplePlace& P) { return P.Kind == TEXT("square"); }))].Pos;
		}
	};

	/** Some tests know places and numbers of tools/people/make_test_people.py */
	bool IsOwnData(FAutomationTestBase& Test, const FPeopleData& Data)
	{
		if (Data.FindPlace(TEXT("playground_montan")) >= 0)
		{
			return true;
		}
		Test.AddInfo(TEXT("HOAMAT left out: this test needs the invented test persons"));
		return false;
	}

	/** As if somebody had built the room of this house */
	void BuildRoom(FPeopleData& Data, FPeoplePlace& Place)
	{
		Place.bClosed = false;
		for (int32 i = 0; i < Place.NumSpots; ++i)
		{
			Data.Spots[Place.FirstSpot + i].bHidden = false;
		}
	}

	struct FTestOffers : public IPeopleOffers
	{
		int32 Accepted = 0;
		bool bPossible = false;

		virtual TArray<FPeopleOffer> Offers(FName) const override { return { { TEXT("apple_run"), INVTEXT("Apples"), INVTEXT("Forty crates!") } }; }
		virtual bool Accept(FName Offer, FText& Answer) override
		{
			Accepted += bPossible;
			Answer = INVTEXT("Not today");
			return bPossible;
		}
	};

	struct FWeek
	{
		uint32 Fingerprint = 0;
		uint32 LiveHash = 0;
		int32 DoubleUse = 0;
		int32 Crowded = 0;
		int32 Samples = 0;
		int32 InPlace = 0;
		double SumMs = 0;
		int64 Ticks = 0;
		TArray<float> PerTick;
		double SumBusyMs = 0;
		int64 BusyTicks = 0;
		TArray<float> Busy;
	};

	/** The player walks through the villages and drives from one to the next */
	FWeek SimulateWeek(FTestPeople& T, const FDateTime& Monday, uint32 Seed, int32 Days, float Speed, float Step)
	{
		FWeek Week;
		T.Start(Monday, Seed, Speed);
		FRandomStream Random(Seed);
		TArray<int32> Targets;
		for (int32 i = 0; i < T.Data.Places.Num(); ++i)
		{
			if (T.Data.Places[i].Kind != TEXT("home") && T.Data.Places[i].Kind != TEXT("vineyard"))
			{
				Targets.Add(i);
			}
		}
		FVector2D Pos = T.Square();
		FVector2D Goal = Pos;
		float Rest = 0;
		const double End = T.World.Time + Days * PerDay;
		double NextSample = T.World.Time;
		int32 NextHour = 0;
		while (T.World.Time < End)
		{
			FVector2D To = Goal - Pos;
			if (To.Size() < 5 * M)
			{
				if ((Rest -= Step) <= 0)
				{
					// mostly stay in the same village
					const FName Town = T.Data.Places[Targets[Random.RandHelper(Targets.Num())]].Town;
					int32 Target = Targets[Random.RandHelper(Targets.Num())];
					for (int32 Try = 0; Try < 10 && FVector2D::Distance(T.Data.Places[Target].Pos, Pos) > 500 * M && Random.FRand() < 0.9f; ++Try)
					{
						Target = Targets[Random.RandHelper(Targets.Num())];
					}
					Goal = T.Data.Places[Target].Pos;
					Rest = Random.FRandRange(20, 240);
					To = Goal - Pos;
				}
			}
			const bool bDrive = To.Size() > 500 * M;
			const float PlayerSpeed = To.Size() < 5 * M ? 0 : (bDrive ? 14 : 1.6f) * M;
			const FVector2D Direction = To.GetSafeNormal();
			Pos += Direction * PlayerSpeed * Step;
			T.StandAt(Pos, Direction.IsNearlyZero() ? T.View.Direction : FVector(Direction, 0));
			T.View.Velocity = FVector(Direction * PlayerSpeed, 0);
			T.View.bInVehicle = bDrive;
			T.Tick(Step);

			++Week.Ticks;
			Week.SumMs += T.Sim.Stats.Milliseconds;
			Week.PerTick.Add(T.Sim.Stats.Milliseconds);
			if (T.Sim.Stats.Bodies >= 30)
			{
				++Week.BusyTicks;
				Week.SumBusyMs += T.Sim.Stats.Milliseconds;
				Week.Busy.Add(T.Sim.Stats.Milliseconds);
			}
			if (Week.Ticks % 20 == 0)
			{
				Week.Crowded += T.Sim.CountCrowdedSpots();
			}
			if (int32(T.World.Time / 60) != NextHour)
			{
				NextHour = int32(T.World.Time / 60);
				Week.DoubleUse += T.Sim.Planner.CountDoubleUse();
				Week.Fingerprint = PeopleMath::Mix(Week.Fingerprint, T.Sim.Planner.Fingerprint());
			}
			if (T.World.Time >= NextSample)
			{
				NextSample += 5;
				for (int32 i = 0; i < T.Data.Persons.Num(); ++i)
				{
					if (!T.Sim.HasBody(i))
					{
						continue;
					}
					const FVector Real = T.Sim.PositionOf(i);
					Week.LiveHash = PeopleMath::Mix(Week.LiveHash, uint32(FMath::RoundToInt32(Real.X)) ^ uint32(FMath::RoundToInt32(Real.Y)) << 8 ^ i);
					const TArray<FPeopleEntry>& Entries = T.Sim.Planner.Entries(i);
					const int32 At = T.Sim.Planner.Find(i, T.World.Time);
					if (Entries.IsValidIndex(At) && T.World.Time > Entries[At].Arrive + 10 && T.Sim.ReactionOf(i) == EHoamatReaction::None)
					{
						++Week.Samples;
						Week.InPlace += FVector2D::Distance(FVector2D(Real), Entries[At].Pos) < 3 * M;
					}
				}
			}
		}
		Week.Busy.Sort();
		return Week;
	}

	void Describe(FAutomationTestBase& Test, const TCHAR* Name, const FTestPeople& T, const FWeek& W)
	{
		const FPeopleReport& R = T.Sim.Planner.Report;
		const FPeopleStats& S = T.Sim.Stats;
		Test.AddInfo(FString::Printf(TEXT("HOAMAT %s: %d duties, %d done, %d missed (%d no spot, %d closed, %d no place, %d too late), %d late, %d off for weather, %d overruled, %d wishes dropped, %d replans"),
			Name, R.Duties, R.Done, R.Missed(), R.NoSpot, R.Closed, R.NoPlace, R.TooLate, R.Late, R.BadWeather, R.Overruled, R.WishesDropped, R.Replans));
		Test.AddInfo(FString::Printf(TEXT("HOAMAT %s: %d doubly used spots planned, %d in fact, %d waited for a spot, %d stuck, %d asked again, %d seen appearing, %d held back, %d appeared, most bodies %d, %d reactions"),
			Name, W.DoubleUse, W.Crowded, S.SpotTaken, S.Stuck, S.Retries, S.SeenPops, S.HeldBack, S.Appeared, S.MostBodies, S.Reactions));
		Test.AddInfo(FString::Printf(TEXT("HOAMAT %s: %.1f%% of the visible persons in the place of their plan (%d samples)"), Name, 100.f * W.InPlace / FMath::Max(1, W.Samples), W.Samples));
		Test.AddInfo(FString::Printf(TEXT("HOAMAT %s: %lld frames, %.4f ms on average; with 30 bodies and more %lld frames, %.4f ms, 99%% below %.4f ms; longest %.3f ms"),
			Name, W.Ticks, W.SumMs / FMath::Max<int64>(1, W.Ticks), W.BusyTicks, W.SumBusyMs / FMath::Max<int64>(1, W.BusyTicks),
			W.Busy.Num() > 0 ? W.Busy[W.Busy.Num() * 99 / 100] : 0.f, S.LongestMilliseconds));
		FString Free;
		TArray<TPair<int32, int32>> Counts = R.Free.Array();
		Counts.Sort([](const TPair<int32, int32>& A, const TPair<int32, int32>& B) { return A.Value > B.Value; });
		for (const TPair<int32, int32>& Count : Counts)
		{
			Free += FString::Printf(TEXT(" %s %d"), *T.Data.Activities[Count.Key].Id.ToString(), Count.Value);
		}
		Test.AddInfo(FString::Printf(TEXT("HOAMAT %s free time:%s"), Name, *Free));
		for (int32 i = 0; i < FMath::Min(12, R.Notes.Num()); ++i)
		{
			Test.AddInfo(TEXT("HOAMAT missed ") + R.Notes[i]);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleDataTest, "Hoamat.People.Data", Flags)
bool FPeopleDataTest::RunTest(const FString&)
{
	using namespace PeopleCalendar;
	TestEqual(TEXT("24 December 2026 is a Thursday"), Weekday(DayOf(FDateTime(2026, 12, 24))), 3);
	TestEqual(TEXT("Easter 2026"), Easter(2026), FDateTime(2026, 4, 5));
	TestEqual(TEXT("Easter 2027"), Easter(2027), FDateTime(2027, 3, 28));
	TestEqual(TEXT("June is summer"), Season(FDateTime(2026, 6, 12)), 1);
	TestEqual(TEXT("January is winter"), Season(FDateTime(2026, 1, 12)), 3);

	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	if (!IsOwnData(*this, T.Data))
	{
		return true;
	}
	TestEqual(TEXT("problems"), T.Problems.Num(), 0);
	TestEqual(TEXT("persons"), T.Data.Persons.Num(), 300);
	FPeopleContext C;
	T.Data.SetDay(C, DayOf(FDateTime(2026, 12, 25)));
	TestTrue(TEXT("Christmas is a holiday"), C.bPublicHoliday && C.Holidays.Contains(TEXT("christmas")) && C.Holidays.Contains(TEXT("christmas_break")));
	T.Data.SetDay(C, DayOf(FDateTime(2026, 6, 4)));
	TestTrue(TEXT("Corpus Christi follows Easter"), C.Holidays.Contains(TEXT("corpus_christi")));

	int32 Foreign = 0;
	FPeopleCondition Native;
	Native.bAlways = false;
	Native.Native.Add(TEXT("ro"));
	C.Data = &T.Data;
	for (const FPeoplePerson& P : T.Data.Persons)
	{
		C.Person = &P;
		TestEqual(TEXT("condition native"), Native.Test(C), P.MotherTongue == TEXT("ro"));
		Foreign += P.MotherTongue == TEXT("ro");
		TestFalse(TEXT("everybody has a first language"), P.MotherTongue.IsNone());
	}
	TestEqual(TEXT("one person with another mother tongue"), Foreign, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleLooksTest, "Hoamat.People.Looks", Flags)
bool FPeopleLooksTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	const FDateTime Date(2026, 12, 25);
	FPeopleWeather Cold, Warm;
	Cold.Temperature = -4;
	Warm.Temperature = 27;
	int32 Bodies = 0, Children = 0;
	TSet<FString> Faces;
	for (const FPeoplePerson& P : T.Data.Persons)
	{
		const FPeopleAppearance Winter = FPeopleAppearance::Of(P, Date, Cold);
		const FPeopleAppearance Again = FPeopleAppearance::Of(P, Date, Cold);
		const FPeopleAppearance Summer = FPeopleAppearance::Of(P, Date, Warm);
		TestEqual(TEXT("children get no adult body"), Winter.bHasBody, P.AgeOn(Date) >= FPeopleAppearance::YoungestBody);
		if (!Winter.bHasBody)
		{
			++Children;
			continue;
		}
		++Bodies;
		TestTrue(TEXT("the same look every time"), Winter.Sliders.OrderIndependentCompareEqual(Again.Sliders) && Winter.Choices.OrderIndependentCompareEqual(Again.Choices));
		TestTrue(TEXT("the weather only changes clothes"), Winter.Sliders.OrderIndependentCompareEqual(Summer.Sliders) && Winter.Choices[TEXT("face_shape")] == Summer.Choices[TEXT("face_shape")]);
		TestNotEqual(TEXT("legs are dressed"), Winter.Choices[TEXT("clothes_legs")], FName(TEXT("none")));
		TestNotEqual(TEXT("a jacket in the cold"), Winter.Choices[TEXT("clothes_jacket")], FName(TEXT("none")));
		TestTrue(TEXT("men wear what men can"), Winter.Base == TEXT("Woman") || Winter.Choices[TEXT("clothes_legs")] != TEXT("skirt"));
		TestTrue(TEXT("women have no beard"), Winter.Base == TEXT("Man") || !Winter.Choices.Contains(TEXT("hair_beard")));
		for (const TPair<FName, float>& Slider : Winter.Sliders)
		{
			TestTrue(TEXT("sliders in range"), Slider.Value >= -1 && Slider.Value <= 1);
		}
		Faces.Add(FString::Printf(TEXT("%s %s %s %.2f"), *Winter.Base.ToString(), *Winter.Choices[TEXT("face_shape")].ToString(), *Winter.Choices[TEXT("face_shape_b")].ToString(), Winter.Sliders[TEXT("face_mix")]));
	}
	TestTrue(TEXT("hardly two faces are the same"), Faces.Num() > Bodies * 95 / 100);
	AddInfo(FString::Printf(TEXT("HOAMAT looks: %d adults with %d different faces, %d children without a body of the creator"), Bodies, Faces.Num(), Children));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeoplePlanTest, "Hoamat.People.Plans", Flags)
bool FPeoplePlanTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	// four weeks in different seasons, only plans
	for (const FDateTime Monday : { FDateTime(2026, 1, 12), FDateTime(2026, 6, 8), FDateTime(2026, 9, 14), FDateTime(2026, 12, 21) })
	{
		T.World.Seed = 3;
		T.World.Time = (Monday - PeopleCalendar::DateOf(0)).GetTotalMinutes();
		FPeoplePlanner Planner;
		Planner.Init(T.Data, *T.Settings, T.World, 3);
		const int32 First = PeopleCalendar::DayOf(Monday);
		Planner.Start(First);
		const double Before = FPlatformTime::Seconds();
		for (int32 Day = First; Day < First + 7; ++Day)
		{
			Planner.PlanDay(Day);
		}
		const double Ms = (FPlatformTime::Seconds() - Before) * 1000 / 7;
		int32 Gaps = 0, Backwards = 0, Longest = 0;
		for (int32 i = 0; i < T.Data.Persons.Num(); ++i)
		{
			const TArray<FPeopleEntry>& Entries = Planner.Entries(i);
			for (int32 e = 1; e < Entries.Num(); ++e)
			{
				Gaps += Entries[e].From != Entries[e - 1].End;
				Backwards += Entries[e].Arrive < Entries[e].From || Entries[e].End <= Entries[e].Arrive;
				Longest = FMath::Max(Longest, Entries[e].Leave() - Entries[e].From);
			}
		}
		const FPeopleReport& R = Planner.Report;
		AddInfo(FString::Printf(TEXT("HOAMAT plans from %s: %.2f ms per day, %d duties, %d missed, %d late, %d off for weather, longest time standing around %d min"),
			*Monday.ToString(TEXT("%Y-%m-%d")), Ms, R.Duties, R.Missed(), R.Late, R.BadWeather, Longest));
		TestEqual(TEXT("doubly used spots"), Planner.CountDoubleUse(), 0);
		TestEqual(TEXT("gaps in the plans"), Gaps, 0);
		TestEqual(TEXT("entries that end before they begin"), Backwards, 0);
		TestTrue(TEXT("less than 1% of the duties missed"), R.Missed() * 100 < R.Duties);
		TestEqual(TEXT("done and missed are all"), R.Done + R.Missed(), R.Duties);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleStaffTest, "Hoamat.People.Staff", Flags)
bool FPeopleStaffTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	// every shop is closed to customers all day; who works there still comes
	for (FPeoplePlace& Place : T.Data.Places)
	{
		if (Place.Kind == TEXT("shop"))
		{
			FPeopleOpen Never;
			Never.To = 1;
			Place.Open = { Never };
		}
	}
	T.World.Time = (FDateTime(2026, 6, 9) - PeopleCalendar::DateOf(0)).GetTotalMinutes();
	FPeoplePlanner Planner;
	Planner.Init(T.Data, *T.Settings, T.World, 3);
	const int32 Day = PeopleCalendar::DayOf(FDateTime(2026, 6, 9));
	Planner.Start(Day);
	Planner.PlanDay(Day);
	int32 Staff = 0, Customers = 0;
	for (int32 i = 0; i < T.Data.Persons.Num(); ++i)
	{
		for (const FPeopleEntry& E : Planner.Entries(i))
		{
			if (E.Place >= 0 && T.Data.Places[E.Place].Kind == TEXT("shop"))
			{
				const bool bStaff = T.Data.Persons[i].Work == E.Place;
				Staff += bStaff;
				Customers += !bStaff && E.Arrive % PerDay > 10;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT closed shops: %d visits of staff, %d of customers"), Staff, Customers));
	TestTrue(TEXT("staff work in a closed shop"), Staff > 0);
	TestEqual(TEXT("no customers in a closed shop"), Customers, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleDoorsTest, "Hoamat.People.Doors", Flags)
bool FPeopleDoorsTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	// every house gets a door 8 m east of its middle and a path of two steps round a corner to it
	constexpr float Floor = 300;
	for (FPeoplePlace& Place : T.Data.Places)
	{
		if (Place.bIndoor)
		{
			const FVector Middle(Place.Pos, 0);
			Place.Path = { Middle + FVector(2000, 1500, 0), Middle + FVector(2000, 0, 0), Middle + FVector(800, 0, 0) };
			for (int32 i = 0; i < Place.NumSpots; ++i)
			{
				T.Data.Spots[Place.FirstSpot + i].Height = Floor;
			}
		}
	}
	T.Start(FDateTime(2026, 6, 9, 5), 4, GameClock);
	T.StandAt(T.Square());
	int32 AtDoors = 0, Inside = 0, WrongHeight = 0, Lost = 0;
	const double End = T.World.Time + PerDay;
	for (int32 Frame = 0; T.World.Time < End; ++Frame)
	{
		T.Tick(0.1f);
		for (int32 i = 0; Frame % 10 == 0 && i < T.Data.Persons.Num(); ++i)
		{
			const int32 Place = T.Sim.HasBody(i) ? T.Sim.PlaceOf(i) : INDEX_NONE;
			const FVector At = T.Sim.HasBody(i) ? T.Sim.PositionOf(i) : FVector::ZeroVector;
			Lost += T.Sim.HasBody(i) && (At.ContainsNaN() || At.IsNearlyZero());
			if (Place >= 0 && T.Data.Places[Place].bIndoor && T.Sim.ActivityOf(i) >= 0)
			{
				++Inside;
				WrongHeight += !FMath::IsNearlyEqual(At.Z, double(Floor), 1.);
			}
			for (int32 p = 0; T.Sim.HasBody(i) && p < T.Data.Places.Num(); ++p)
			{
				AtDoors += T.Data.Places[p].bIndoor && FVector2D::Distance(FVector2D(At), FVector2D(T.Data.DoorOf(p))) < 100;
			}
		}
	}
	const FPeopleStats& S = T.Sim.Stats;
	AddInfo(FString::Printf(TEXT("HOAMAT doors: %d samples at doors, %d inside, %d at a wrong height, %d stuck, %d asked again, %d seen appearing, %d appeared"), AtDoors, Inside, WrongHeight, S.Stuck, S.Retries, S.SeenPops, S.Appeared));
	TestTrue(TEXT("persons go through doors"), AtDoors > 0);
	TestEqual(TEXT("everybody inside stands on the floor of the data"), WrongHeight, 0);
	TestEqual(TEXT("stuck persons"), S.Stuck, 0);
	TestEqual(TEXT("seen appearing"), S.SeenPops, 0);
	TestEqual(TEXT("lost persons"), Lost, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleWeekTest, "Hoamat.People.Week", Flags)
bool FPeopleWeekTest::RunTest(const FString&)
{
	const FDateTime Monday(2026, 6, 8);
	FTestPeople A, B, Other;
	if (!TestTrue(TEXT("data loads"), A.Load() && B.Load() && Other.Load()))
	{
		return false;
	}
	const FWeek First = SimulateWeek(A, Monday, 11, 7, GameClock, 0.1f);
	Describe(*this, TEXT("week"), A, First);
	const FWeek Second = SimulateWeek(B, Monday, 11, 7, GameClock, 0.1f);
	const FWeek Third = SimulateWeek(Other, Monday, 12, 1, GameClock, 0.1f);
	// the same frame twice: what is slow in both runs is our own work, the rest is the PC doing something else
	float Longest = 0;
	int32 LongestAt = 0, Slow = 0;
	for (int32 i = 0; i < FMath::Min(First.PerTick.Num(), Second.PerTick.Num()); ++i)
	{
		const float Ms = FMath::Min(First.PerTick[i], Second.PerTick[i]);
		Slow += Ms > 1.5f;
		if (Ms > Longest)
		{
			Longest = Ms;
			LongestAt = i;
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT week, faster of two runs of each frame: longest %.3f ms at minute %d of the day, %d frames above 1.5 ms"), Longest, LongestAt / 60 % PerDay, Slow));
	TestEqual(TEXT("the same seed gives the same plans"), First.Fingerprint, Second.Fingerprint);
	TestEqual(TEXT("the same seed gives the same movements"), First.LiveHash, Second.LiveHash);
	TestNotEqual(TEXT("another seed gives another week"), First.Fingerprint, Third.Fingerprint);

	const FPeopleReport& R = A.Sim.Planner.Report;
	TestTrue(TEXT("less than 1% of the duties missed"), R.Missed() * 100 < R.Duties);
	TestEqual(TEXT("doubly used spots in the plan"), First.DoubleUse, 0);
	TestEqual(TEXT("two persons on one spot"), First.Crowded, 0);
	TestEqual(TEXT("stuck persons"), A.Sim.Stats.Stuck, 0);
	TestEqual(TEXT("appeared or vanished in view"), A.Sim.Stats.SeenPops, 0);
	TestTrue(TEXT("persons are where their plan says"), First.InPlace > 0.9f * First.Samples);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleTroubleTest, "Hoamat.People.Trouble", Flags)
bool FPeopleTroubleTest::RunTest(const FString&)
{
	// fast clock, ways that do not work, rain nobody expected
	FTestPeople Fast, Broken, Wet;
	if (!TestTrue(TEXT("data loads"), Fast.Load() && Broken.Load() && Wet.Load()))
	{
		return false;
	}
	const FDateTime Tuesday(2026, 6, 9);
	const FWeek Quick = SimulateWeek(Fast, Tuesday, 5, 3, 20, 0.05f);
	Describe(*this, TEXT("clock x20"), Fast, Quick);
	TestEqual(TEXT("fast clock: two persons on one spot"), Quick.Crowded, 0);
	TestEqual(TEXT("fast clock: seen appearing"), Fast.Sim.Stats.SeenPops, 0);

	Broken.Movement.BrokenShare = 0.05f;
	const FWeek Bad = SimulateWeek(Broken, Tuesday, 5, 2, 4, 0.25f);
	Describe(*this, TEXT("5% broken ways"), Broken, Bad);
	TestTrue(TEXT("broken ways were noticed"), Broken.Sim.Stats.Retries > 0);
	TestTrue(TEXT("and the persons arrive nevertheless"), Bad.InPlace > 0.85f * Bad.Samples);

	Wet.StandAt(Wet.Square());
	Wet.World.Seed = 5;
	Wet.Start(FDateTime(2026, 6, 9, 9), 5, 1);
	Wet.Run(5);
	const int32 Hour = int32(Wet.World.Time / 60);
	auto Outside = [&Wet]
	{
		int32 Count = 0;
		for (int32 i = 0; i < Wet.Data.Persons.Num(); ++i)
		{
			const int32 Activity = Wet.Sim.ActivityOf(i);
			// the police on patrol and the water guard stay out in any weather
			Count += Activity >= 0 && Wet.Data.Activities[Activity].bOutdoor && !Wet.Data.Activities[Activity].bAnyWeather;
		}
		return Count;
	};
	const int32 Before = Outside();
	FPeopleWeather Storm;
	Storm.Kind = EHoamatPeopleWeather::Storm;
	Wet.World.RealByHour.Add(Hour, Storm);
	Wet.World.RealByHour.Add(Hour + 1, Storm);
	Wet.Run(1200);
	AddInfo(FString::Printf(TEXT("HOAMAT sudden storm: %d persons working or sitting outside before, %d after 20 minutes, %d plans changed"), Before, Outside(), Wet.Sim.Planner.Report.Replans));
	TestTrue(TEXT("somebody was outside"), Before > 5);
	TestEqual(TEXT("nobody stays in the storm"), Outside(), 0);
	TestEqual(TEXT("no doubly used spots after the change"), Wet.Sim.Planner.CountDoubleUse(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleReactionTest, "Hoamat.People.Reactions", Flags)
bool FPeopleReactionTest::RunTest(const FString&)
{
	{
		FTestPeople Known;
		if (Known.Load() && !IsOwnData(*this, Known.Data))
		{
			return true;
		}
	}
	auto Fresh = [this](FTestPeople& T)
	{
		if (!T.Load())
		{
			AddError(TEXT("no data"));
			return false;
		}
		T.StandAt(T.Square());
		T.Start(FDateTime(2026, 6, 12, 17, 45), 4, 1);
		T.World.RealByHour.Add(int32(T.World.Time / 60), FPeopleWeather());
		T.World.RealByHour.Add(int32(T.World.Time / 60) + 1, FPeopleWeather());
		T.Run(20);
		return true;
	};
	auto Anybody = [](const FPeoplePerson&) { return true; };

	{
		FTestPeople T;
		if (!Fresh(T)) { return false; }
		AddInfo(FString::Printf(TEXT("HOAMAT square: %d bodies, %d near"), T.Sim.Stats.Bodies, T.Sim.Stats.Near));
		int32 Said = 0;
		T.Sim.OnSaid.AddLambda([&Said](const FPeopleLine& Line) { ++Said; });
		const int32 Person = T.FindAdult(Anybody, 25);
		if (!TestTrue(TEXT("somebody is near"), Person >= 0)) { return false; }

		// horn, again and again
		const float Before = T.Sim.Mind.OpinionOf(Person);
		for (int32 i = 0; i < 5; ++i)
		{
			T.Sim.Horn(T.Sim.PositionOf(Person) + FVector(300, 0, 0), true);
			T.Run(4);
		}
		TestTrue(TEXT("the horn annoys"), T.Sim.Mind.OpinionOf(Person) < Before && T.Sim.Mind.Remembers(Person, TEXT("horn"), 0) >= 3);
		TestTrue(TEXT("and somebody says so"), Said > 0);
	}
	{
		// a car comes straight at somebody
		FTestPeople T;
		if (!Fresh(T)) { return false; }
		const int32 Person = T.FindAdult(Anybody, 40);
		const FVector Was = T.Sim.PositionOf(Person);
		T.View.bInVehicle = true;
		for (float Way = 40; Way > -20; Way -= 1.2f)
		{
			T.View.Player = Was + FVector(-Way * M, 0, 0);
			T.View.Velocity = FVector(12 * M, 0, 0);
			T.Tick(0.1f);
			if (Way > 0 && Way < 1.2f)
			{
				TestTrue(TEXT("stepped aside in time"), FMath::Abs(T.Sim.PositionOf(Person).Y - Was.Y) > 1.2f * M);
			}
		}
		TestTrue(TEXT("was not run over"), T.Sim.ReactionOf(Person) != EHoamatReaction::Fallen);
	}
	{
		// a hit, seen by others
		FTestPeople T;
		if (!Fresh(T)) { return false; }
		TArray<FHoamatCrimeSeen> Seen;
		TMap<EHoamatReaction, int32> Kinds;
		T.Sim.OnCrimeSeen.AddLambda([&Seen](const FHoamatCrimeSeen& S) { Seen.Add(S); });
		T.Sim.OnReaction.AddLambda([&Kinds](int32, EHoamatReaction Kind) { ++Kinds.FindOrAdd(Kind); });
		const int32 Person = T.FindAdult(Anybody, 40);
		T.Sim.Hit(Person, FVector(800, 0, 0), true, false);
		TestEqual(TEXT("falls down"), T.Sim.ReactionOf(Person), EHoamatReaction::Fallen);
		TestTrue(TEXT("and is angry about it"), T.Sim.Mind.OpinionOf(Person) < -25);
		T.Run(60);
		FString Text;
		for (const TPair<EHoamatReaction, int32>& Kind : Kinds)
		{
			Text += FString::Printf(TEXT(" %s %d"), *StaticEnum<EHoamatReaction>()->GetNameStringByValue(int64(Kind.Key)), Kind.Value);
		}
		const int32 Calls = Seen.FilterByPredicate([](const FHoamatCrimeSeen& S) { return S.bCalledPolice; }).Num();
		AddInfo(FString::Printf(TEXT("HOAMAT assault in the square: %d witnesses, %d calls to the police;%s"), Seen.Num() - Calls, Calls, *Text));
		TestTrue(TEXT("witnesses"), Seen.Num() > Calls);
		TestTrue(TEXT("somebody calls the police"), Calls > 0);
		T.Run(300);
		TestEqual(TEXT("afterwards the life goes on"), T.Sim.ReactionOf(Person), EHoamatReaction::None);
		TestEqual(TEXT("no two persons on one spot"), T.Sim.CountCrowdedSpots(), 0);

		// the list of deeds, and a crime with its own name
		const FHoamatDeed* Deed = T.Sim.Mind.FindDeed(TEXT("attacked"), 0, true);
		TestTrue(TEXT("the deed is listed with its victim"), Deed && Deed->Person == T.Data.Persons[Person].Id && Deed->Town == TEXT("montan"));
		const int32 Witness = T.FindAdult([&](const FPeoplePerson& P) { return P.Id != T.Data.Persons[Person].Id; }, 8);
		int32 Told = 0;
		T.Sim.Mind.OnDeed.AddLambda([&Told](const FHoamatDeed&) { ++Told; });
		FHoamatCrime Theft;
		Theft.Kind = EHoamatCrime::Theft;
		Theft.What = TEXT("ape_stolen");
		Theft.Victim = T.Data.Persons[Person].Id;
		Theft.Location = T.View.Player;
		T.Sim.Crime(Theft);
		T.Sim.Crime(Theft);
		TestEqual(TEXT("the same deed twice is told once"), Told, 1);
		TestEqual(TEXT("and counted twice"), T.Sim.Mind.Deeds().Last().Count, 2);
		TestTrue(TEXT("the victim remembers it by its name"), T.Sim.Mind.Remembers(Person, TEXT("ape_stolen"), 0) > 0);
		TestTrue(TEXT("a witness too"), Witness < 0 || T.Sim.Mind.Remembers(Witness, TEXT("ape_stolen"), 0) > 0);
		FHoamatPeopleState Kept;
		T.Sim.Mind.Save(Kept);
		TestEqual(TEXT("deeds are saved"), Kept.Deeds.Num(), T.Sim.Mind.Deeds().Num());

		// everybody forgives in time
		const float Angry = T.Sim.Mind.OpinionOf(Person);
		for (int32 Day = 0; Day < 60; ++Day)
		{
			T.Sim.Mind.NextDay(int32(T.World.Time));
		}
		TestTrue(TEXT("anger fades"), Angry < -10 && T.Sim.Mind.OpinionOf(Person) > -5 && T.Sim.Mind.TakeForgiveness(Person));
	}
	{
		// children: put the player onto the playground after school
		FTestPeople T;
		if (!T.Load()) { return false; }
		int32 Child = INDEX_NONE;
		for (int32 Hour = 14; Hour < 19 && Child < 0; ++Hour)
		{
			for (const TCHAR* Place : { TEXT("playground_montan"), TEXT("playground_auer"), TEXT("square_montan"), TEXT("square_auer") })
			{
				T.StandAt(T.Data.Places[T.Data.FindPlace(Place)].Pos);
				T.Start(FDateTime(2026, 6, 12, Hour, 30), 4, 1);
				T.World.RealByHour.Add(int32(T.World.Time / 60), FPeopleWeather());
				T.Run(5);
				for (int32 i = 0; i < T.Data.Persons.Num() && Child < 0; ++i)
				{
					Child = T.Sim.HasBody(i) && !T.Sim.CanBeHurt(i) && FVector::Dist2D(T.Sim.PositionOf(i), T.View.Player) < 40 * M ? i : INDEX_NONE;
				}
				if (Child >= 0) { break; }
			}
		}
		if (!TestTrue(TEXT("a child is playing"), Child >= 0)) { return false; }
		TestFalse(TEXT("children cannot be hurt"), T.Sim.CanBeHurt(Child));
		bool bEverHurt = false;
		T.Sim.OnReaction.AddLambda([&](int32 Person, EHoamatReaction Kind)
		{
			bEverHurt |= !T.Sim.CanBeHurt(Person) && (Kind == EHoamatReaction::Fallen || Kind == EHoamatReaction::GiveIn || Kind == EHoamatReaction::FightBack);
		});
		const FVector Was = T.Sim.PositionOf(Child);
		T.Sim.Hit(Child, FVector(2000, 0, 0), true, true);
		TestEqual(TEXT("a child runs away"), T.Sim.ReactionOf(Child), EHoamatReaction::Flee);
		FHoamatCrime Crime;
		Crime.Kind = EHoamatCrime::Explosion;
		Crime.Severity = 10;
		Crime.Location = Was;
		T.Sim.Crime(Crime);
		T.Run(40);
		int32 Left = 0;
		for (int32 i = 0; i < T.Data.Persons.Num(); ++i)
		{
			Left += T.Sim.HasBody(i) && !T.Sim.CanBeHurt(i) && FVector::Dist2D(T.Sim.PositionOf(i), Was) < 25 * M;
		}
		TestFalse(TEXT("no child was ever hurt"), bEverHurt);
		TestEqual(TEXT("no child stays near the danger"), Left, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleNoticeTest, "Hoamat.People.Notice", Flags)
bool FPeopleNoticeTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	T.Start(FDateTime(2026, 6, 12, 17, 45), 4, 1);
	T.StandAt(T.Square());
	T.Run(20);
	TArray<FHoamatCrimeSeen> Seen;
	T.Sim.OnCrimeSeen.AddLambda([&Seen](const FHoamatCrimeSeen& S) { Seen.Add(S); });

	// the noise of something that breaks also reaches those who look the other way
	FHoamatCrime Damage;
	Damage.Kind = EHoamatCrime::Damage;
	Damage.Severity = 4;
	// around the square, so that it is behind the back of some of them
	for (const FVector2D& Side : { FVector2D(16, 0), FVector2D(-16, 0), FVector2D(0, 16), FVector2D(0, -16) })
	{
		Damage.Location = FVector(T.Square() + Side * M, 0);
		T.Sim.Crime(Damage);
	}
	const int32 Heard = Seen.FilterByPredicate([](const FHoamatCrimeSeen& S) { return S.bHeard; }).Num();
	const bool bSure = Seen.ContainsByPredicate([](const FHoamatCrimeSeen& S) { return S.bHeard && S.Certainty > 0.2f; });
	const int32 Before = Seen.Num();
	T.Sim.Crime(Damage);
	AddInfo(FString::Printf(TEXT("HOAMAT damage at four corners of the square: seen %d times, %d persons only heard it"), Before - Heard, Heard));
	TestTrue(TEXT("somebody only hears it"), Heard > 0);
	TestFalse(TEXT("who only heard it is not sure"), bSure);
	TestTrue(TEXT("the same noise again is not reported by the same persons"), Seen.Num() - Before < Before);

	// a fire that is nobody's fault
	T.Run(120);
	Seen.Reset();
	const int32 Deeds = T.Sim.Mind.Deeds().Num();
	FHoamatCrime Fire;
	Fire.Kind = EHoamatCrime::Fire;
	Fire.Severity = 5;
	Fire.bByPlayer = false;
	Fire.Location = FVector(T.Square() + FVector2D(20 * M, 0), 0);
	T.Sim.Crime(Fire);
	T.Run(60);
	const int32 Calls = Seen.FilterByPredicate([](const FHoamatCrimeSeen& S) { return S.bCalledPolice && S.Crime.Kind == EHoamatCrime::Fire; }).Num();
	AddInfo(FString::Printf(TEXT("HOAMAT fire of nobody: %d calls"), Calls));
	TestTrue(TEXT("somebody calls because of the fire"), Calls > 0);
	TestEqual(TEXT("the player has nothing to do with it"), T.Sim.Mind.Deeds().Num(), Deeds);

	// spots behind a closed door: a room with ten places, all others go through the door
	FTestPeople Room;
	Room.Load();
	int32 Hidden = 0;
	for (FPeoplePlace& Place : Room.Data.Places)
	{
		if (Place.Kind == TEXT("bar"))
		{
			BuildRoom(Room.Data, Place);
		}
		for (int32 i = 10; Place.Kind == TEXT("bar") && Place.bIndoor && i < Place.NumSpots; ++i, ++Hidden)
		{
			Room.Data.Spots[Place.FirstSpot + i].bHidden = true;
		}
	}
	Room.Start(FDateTime(2026, 6, 13, 9), 4, GameClock);
	Room.StandAt(Room.Data.Places[FMath::Max(0, Room.Data.Places.IndexOfByPredicate([](const FPeoplePlace& P) { return P.Kind == TEXT("bar") && P.bIndoor; }))].Pos);
	TMap<int32, int32> There;
	int32 Longest = 0, Visible = 0;
	for (int32 Second = 0; Second < 4000; ++Second)
	{
		Room.Run(1);
		for (int32 i = 0; i < Room.Data.Persons.Num(); ++i)
		{
			const int32 Spot = Room.Sim.HasBody(i) ? Room.Sim.SpotOf(i) : INDEX_NONE;
			const bool bAt = Spot >= 0 && Room.Sim.ActivityOf(i) >= 0 && Room.Sim.ReactionOf(i) == EHoamatReaction::None;
			int32& Count = There.FindOrAdd(i);
			Count = bAt && Room.Data.Spots[Spot].bHidden ? Count + 1 : 0;
			Longest = FMath::Max(Longest, Count);
			Visible += bAt && !Room.Data.Spots[Spot].bHidden && Room.Data.Spots[Spot].bIndoor;
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT room: %d spots behind doors, longest visible there %d s, %d samples of guests in the room"), Hidden, Longest, Visible));
	TestTrue(TEXT("nobody stands visible behind the door"), Hidden > 0 && Longest <= 3);
	TestTrue(TEXT("the room itself has guests"), Visible > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeoplePosesTest, "Hoamat.People.Poses", Flags)
bool FPeoplePosesTest::RunTest(const FString&)
{
	static const TCHAR* const Gestures[] = { TEXT("idle"), TEXT("talk"), TEXT("listen"), TEXT("nod"), TEXT("shake_head"), TEXT("wave"), TEXT("shrug"), TEXT("point"), TEXT("laugh"), TEXT("angry"), TEXT("scared"), TEXT("drink"),
		TEXT("eat"), TEXT("write"), TEXT("read"), TEXT("phone"), TEXT("sweep"), TEXT("dig"), TEXT("prune"), TEXT("pick"), TEXT("carry"), TEXT("load"), TEXT("hammer"), TEXT("pray"), TEXT("kneel"), TEXT("sit"), TEXT("sleep"),
		TEXT("cook"), TEXT("play"), TEXT("dance"), TEXT("clap"), TEXT("umbrella") };
	static const TCHAR* const Kinds[] = { TEXT(""), TEXT("sit"), TEXT("sit_table"), TEXT("desk"), TEXT("stand"), TEXT("stand_bar"), TEXT("pray"), TEXT("work_field") };
	int32 Count = 0, Broken = 0, Below = 0, TooFar = 0;
	for (const TCHAR* Gesture : Gestures)
	{
		for (const TCHAR* Kind : Kinds)
		{
			for (int32 k = 0; k < 40; ++k)
			{
				const float Seat = k % 3 == 0 ? 0 : k % 3 == 1 ? 40 : 75;
				const FPeopleStance S = PeoplePoses::Of(Gesture, Kind, k * 0.37f, 0.9f + k % 4 * 0.05f, Seat, k % 8 == 7);
				++Count;
				Broken += S.Hips.ContainsNaN() || S.Hand[0].ContainsNaN() || S.Hand[1].ContainsNaN() || S.Foot[0].ContainsNaN() || S.Foot[1].ContainsNaN() || !FMath::IsFinite(S.HipsPitch + S.Spine + S.Neck);
				const FVector Up = FRotator(S.HipsPitch - S.Spine * 0.7f, 0, 0).RotateVector(FVector::UpVector);
				for (int32 i = 0; i < 2; ++i)
				{
					Below += S.Legs > 0.5f && S.Foot[i].Z < 5;
					const FVector Shoulder = S.Hips + Up * 46 + FVector(0, i == 0 ? -17 : 17, 0);
					// the arm is 55 cm long, a bit more is a stretched arm
					const bool bFar = S.Arm[i] > 0.5f && FVector::Dist(Shoulder, S.Hips + S.Hand[i]) > 66;
					TooFar += bFar;
					if (bFar && k == 0)
					{
						AddInfo(FString::Printf(TEXT("HOAMAT arm too short: %s at %s, hand %d, %.0f cm"), Gesture, Kind, i, FVector::Dist(Shoulder, S.Hips + S.Hand[i])));
					}
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT poses: %d looked at, %d broken, %d feet in the floor, %d hands out of reach"), Count, Broken, Below, TooFar));
	TestEqual(TEXT("broken poses"), Broken, 0);
	TestEqual(TEXT("feet in the floor"), Below, 0);
	TestTrue(TEXT("hands are in reach"), TooFar * 50 < Count);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleAwaitedTest, "Hoamat.People.Awaited", Flags)
bool FPeopleAwaitedTest::RunTest(const FString&)
{
	// without stand-in figures only those get a body who have a job for the player
	struct FOneGiver final : FTestOffers
	{
		FName Giver;
		virtual TArray<FPeopleOffer> Offers(FName Person) const override { return Person == Giver ? FTestOffers::Offers(Person) : TArray<FPeopleOffer>(); }
	};
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	T.Start(FDateTime(2026, 6, 13, 11), 4, 1);
	T.StandAt(T.Square());
	T.Sim.Resync();
	T.Run(3);
	const int32 Giver = T.FindAdult([](const FPeoplePerson&) { return true; }, 60);
	if (!TestTrue(TEXT("somebody is at the square"), Giver >= 0))
	{
		return false;
	}
	T.Sim.bOnlyAwaited = true;
	T.Sim.Resync();
	T.Run(3);
	TestEqual(TEXT("without jobs nobody has a body"), T.Sim.Stats.Bodies, 0);

	FOneGiver Jobs;
	Jobs.Giver = T.Data.Persons[Giver].Id;
	T.Sim.ConnectOffers(&Jobs);
	T.StandAt(FVector2D(T.Sim.PositionOf(Giver)) - FVector2D(150, 0));
	T.Sim.Resync();
	T.Run(1);
	TestTrue(TEXT("the giver has one"), T.Sim.HasBody(Giver));
	TestEqual(TEXT("and nobody else"), T.Sim.Stats.Bodies, 1);
	T.StandAt(FVector2D(T.Sim.PositionOf(Giver)) - FVector2D(150, 0));
	T.Tick(0.05f);
	TestTrue(TEXT("and can be talked to"), T.Sim.StartTalk(Giver));
	T.Sim.EndTalk();
	T.Sim.ConnectOffers(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleSightTest, "Hoamat.People.Sight", Flags)
bool FPeopleSightTest::RunTest(const FString&)
{
	// every house gets a door and a path to it; nobody can enter them, except where people eat and buy
	const auto Build = [](FTestPeople& T)
	{
		for (int32 i = 0; i < T.Data.Places.Num(); ++i)
		{
			FPeoplePlace& Place = T.Data.Places[i];
			if (Place.bIndoor)
			{
				const FVector Middle(Place.Pos, 0);
				Place.Path = { Middle + FVector(2000, 1500, 0), Middle + FVector(2000, 0, 0), Middle + FVector(800, 0, 0) };
				if (Place.Kind == TEXT("bar") || Place.Kind == TEXT("restaurant") || Place.Kind == TEXT("bakery") || Place.Kind == TEXT("shop"))
				{
					BuildRoom(T.Data, Place);
				}
				else
				{
					T.Data.CloseHouse(i);
				}
			}
		}
	};
	const auto InPicture = [](const FTestPeople& T, const FVector& At)
	{
		const FVector2D To = FVector2D(At) - FVector2D(T.View.Eye);
		return To.Size() < 170 * M && (To.GetSafeNormal() | FVector2D(T.View.Direction).GetSafeNormal()) > T.View.Cosine;
	};
	const auto AtDoor = [](const FTestPeople& T, const FVector& At)
	{
		return T.Data.Places.ContainsByPredicate([&T, &At](const FPeoplePlace& P) { return P.bIndoor && P.Path.Num() > 0 && FVector2D::Distance(FVector2D(P.Path.Last()), FVector2D(At)) < 2 * M; });
	};
	// a day in the village, in the open and with walls everywhere
	int32 Held[2] = {};
	for (int32 bWalls = 0; bWalls < 2; ++bWalls)
	{
		FTestPeople T;
		T.Load();
		Build(T);
		T.Start(FDateTime(2026, 6, 9, 5), 4, GameClock);
		if (bWalls)
		{
			T.Sim.IsBlocked = [](const FVector&, const FVector&) { return true; };
		}
		TArray<int32> Targets;
		for (int32 i = 0; i < T.Data.Places.Num(); ++i)
		{
			if (FVector2D::Distance(T.Data.Places[i].Pos, T.Square()) < 400 * M)
			{
				Targets.Add(i);
			}
		}
		FRandomStream Random(7);
		FVector2D Pos = T.Square(), Goal = Pos;
		TArray<FVector> Last;
		Last.Init(FVector::ZeroVector, T.Data.Persons.Num());
		int32 Pops = 0, Doors = 0, Changes = 0, InClosed = 0, InRooms = 0;
		const double End = T.World.Time + PerDay;
		for (float Time = 0; T.World.Time < End; Time += 0.1f)
		{
			if (FVector2D::Distance(Pos, Goal) < M)
			{
				Goal = T.Data.Places[Targets[Random.RandHelper(Targets.Num())]].Pos + FVector2D(1200, 300);
			}
			const FVector2D Ahead = (Goal - Pos).GetSafeNormal();
			Pos += Ahead * 16;
			T.StandAt(Pos, FVector(Ahead, 0));
			T.Tick(0.1f);
			for (int32 i = 0; i < Last.Num(); ++i)
			{
				const FVector At = T.Sim.HasBody(i) ? T.Sim.PositionOf(i) : FVector::ZeroVector;
				if (Time > 5 && At.IsZero() != Last[i].IsZero())
				{
					const FVector& Where = At.IsZero() ? Last[i] : At;
					const bool bDoor = AtDoor(T, Where);
					++Changes;
					Doors += bDoor;
					if (!bDoor && !bWalls && InPicture(T, Where) && ++Pops <= 5)
					{
						AddInfo(FString::Printf(TEXT("HOAMAT %s %s in view, %.0f m away"), *T.Data.Persons[i].Id.ToString(), At.IsZero() ? TEXT("vanished") : TEXT("appeared"), FVector2D::Distance(FVector2D(Where), Pos) / M));
					}
				}
				if (!At.IsZero() && T.Sim.ActivityOf(i) >= 0 && T.Sim.SpotOf(i) >= 0 && T.Data.Spots[T.Sim.SpotOf(i)].bIndoor)
				{
					(T.Data.Places[T.Sim.PlaceOf(i)].bClosed ? InClosed : InRooms) += 1;
				}
				Last[i] = At;
			}
		}
		AddInfo(FString::Printf(TEXT("HOAMAT sight%s: %d came or went, %d of them at a door, %d in view; %d samples in closed houses, %d in rooms; %d held back, own count %d, most bodies %d"),
			bWalls ? TEXT(" behind walls") : TEXT(""), Changes, Doors, Pops, InClosed, InRooms, T.Sim.Stats.HeldBack, T.Sim.Stats.SeenPops, T.Sim.Stats.MostBodies));
		TestEqual(TEXT("nobody comes or goes in view"), Pops, 0);
		TestEqual(TEXT("the own count says the same"), T.Sim.Stats.SeenPops, 0);
		TestEqual(TEXT("nobody stands in a closed house"), InClosed, 0);
		TestTrue(TEXT("persons use the doors"), Doors > 0);
		TestTrue(TEXT("the rooms have guests"), InRooms > 0);
		Held[bWalls] = T.Sim.Stats.HeldBack;
	}
	TestTrue(TEXT("walls hide those who appear"), Held[1] < Held[0]);

	// who has a job for the player can be met at every hour
	struct FOneGiver final : FTestOffers
	{
		FName Giver;
		virtual TArray<FPeopleOffer> Offers(FName Person) const override { return Person == Giver ? FTestOffers::Offers(Person) : TArray<FPeopleOffer>(); }
	};
	FTestPeople G;
	if (!TestTrue(TEXT("data loads"), G.Load()))
	{
		return false;
	}
	Build(G);
	const int32 Giver = G.Data.Persons.IndexOfByPredicate([&G](const FPeoplePerson& P) { return P.Home >= 0 && G.Data.Places[P.Home].bClosed && P.Born.GetYear() < 1995; });
	if (!TestTrue(TEXT("somebody lives in a closed house"), Giver >= 0))
	{
		return false;
	}
	FOneGiver Jobs;
	Jobs.Giver = G.Data.Persons[Giver].Id;
	G.Start(FDateTime(2026, 6, 9, 0, 10), 4, 1);
	G.Sim.bOnlyAwaited = true;
	G.Sim.ConnectOffers(&Jobs);
	int32 Met = 0, OnTheWay = 0, AtDoors = 0;
	for (int32 Hour = 0; Hour < 24; ++Hour)
	{
		G.World.Time = (FDateTime(2026, 6, 9, Hour, 10) - PeopleCalendar::DateOf(0)).GetTotalMinutes();
		G.Tick(0.1f);
		G.StandAt(FVector2D(G.Sim.PositionOf(Giver)) - FVector2D(100 * M, 0));
		G.Run(4);
		const FVector At = G.Sim.PositionOf(Giver);
		G.StandAt(FVector2D(At) - FVector2D(150, 0));
		G.Tick(0.05f);
		const bool bHere = G.Sim.HasBody(Giver) && G.Sim.CanBeMet(Giver);
		if (bHere && G.Sim.FindPartner(G.View.Player, G.View.Direction) == Giver && G.Sim.StartTalk(Giver))
		{
			++Met;
			AtDoors += AtDoor(G, At);
			G.Sim.EndTalk();
		}
		else if (bHere && G.Sim.ActivityOf(Giver) < 0 && !AtDoor(G, At))
		{
			++OnTheWay;
		}
		else
		{
			AddError(FString::Printf(TEXT("%s cannot be met at %d:10"), *Jobs.Giver.ToString(), Hour));
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT giver: met at %d hours, %d of them at a door, %d hours on the way"), Met, AtDoors, OnTheWay));
	TestTrue(TEXT("also at the door of a closed house"), AtDoors > 0);
	TestTrue(TEXT("hardly ever on the way"), OnTheWay < 5);

	// a job that begins while the player looks at the house: out through the door, and in again after it
	G.Sim.ConnectOffers(nullptr);
	G.World.Time = (FDateTime(2026, 6, 10, 2) - PeopleCalendar::DateOf(0)).GetTotalMinutes();
	G.Tick(0.1f);
	const FVector Door = G.Data.DoorOf(G.Data.Persons[Giver].Home);
	G.StandAt(FVector2D(Door) + FVector2D(20 * M, 0), FVector(-1, 0, 0));
	G.Run(5);
	TestFalse(TEXT("asleep behind the door"), G.Sim.HasBody(Giver));
	G.Sim.ConnectOffers(&Jobs);
	bool bFromDoor = false;
	for (int32 i = 0; i < 100 && !bFromDoor; ++i)
	{
		G.Tick(0.1f);
		bFromDoor = G.Sim.HasBody(Giver) && FVector2D::Distance(FVector2D(G.Sim.PositionOf(Giver)), FVector2D(Door)) > 100;
	}
	TestTrue(TEXT("comes out of the door"), bFromDoor);
	G.Run(8);
	TestTrue(TEXT("waits in front of it"), G.Sim.HasBody(Giver) && FVector2D::Distance(FVector2D(G.Sim.PositionOf(Giver)), FVector2D(Door)) < 20);
	G.Sim.ConnectOffers(nullptr);
	G.Run(10);
	TestFalse(TEXT("goes in when there is nothing more to do"), G.Sim.HasBody(Giver));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleStartTest, "Hoamat.People.Start", Flags)
bool FPeopleStartTest::RunTest(const FString&)
{
	// planning a little in each frame leads to the same day as planning at once
	FTestPeople Once, Spread;
	if (!TestTrue(TEXT("data loads"), Once.Load() && Spread.Load()))
	{
		return false;
	}
	const FDateTime Time(2026, 6, 13, 11);
	Once.Start(Time, 4, 1);
	Spread.Start(Time, 4, 1);
	Spread.Sim.FrameLimit = 0.5f;
	Spread.Sim.Resync();
	TestTrue(TEXT("does not wait for the plan"), Spread.Sim.IsStarting());
	Spread.StandAt(Spread.Square());
	int32 Frames = 0;
	for (; Spread.Sim.IsStarting() && Frames < 5000; ++Frames)
	{
		TestEqual(TEXT("nobody appears before"), Spread.Sim.Stats.Appeared, 0);
		Spread.Sim.Tick(0.001f, Spread.View);
	}
	TestFalse(TEXT("is ready"), Spread.Sim.IsStarting());
	int32 Different = 0;
	for (int32 i = 0; i < Once.Data.Persons.Num(); ++i)
	{
		const TArray<FPeopleEntry>& A = Once.Sim.Planner.Entries(i);
		const TArray<FPeopleEntry>& B = Spread.Sim.Planner.Entries(i);
		bool bSame = A.Num() == B.Num();
		for (int32 k = 0; bSame && k < A.Num(); ++k)
		{
			bSame = A[k].Arrive == B[k].Arrive && A[k].End == B[k].End && A[k].Spot == B[k].Spot && A[k].Activity == B[k].Activity;
		}
		Different += !bSame;
	}
	TestEqual(TEXT("persons with another day"), Different, 0);
	AddInfo(FString::Printf(TEXT("HOAMAT start spread over %d frames"), Frames));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleGazeTest, "Hoamat.People.Gaze", Flags)
bool FPeopleGazeTest::RunTest(const FString&)
{
	// the heads of the figures as they are drawn: a grown-up with the mannequin and a child
	UWorld* World = UWorld::CreateWorld(EWorldType::Inactive, false);
	AHoamatStandInPeople* Actor = World->SpawnActor<AHoamatStandInPeople>();
	Actor->Load();
	FPeoplePerson Adult, Child;
	Adult.Look.Height = 1.8f;
	Child.Look.Height = 1.2f;
	Actor->Show(0, Adult, FVector(100, 0, 0), 0);
	Actor->Show(1, Child, FVector(100, 300, 0), 0);
	AddInfo(FString::Printf(TEXT("HOAMAT gaze: %d mannequins"), Actor->NumMannequins()));
	constexpr float Step = 0.05f;
	World->DeltaTimeSeconds = Step;
	for (const FName Gesture : { FName(TEXT("idle")), FName(TEXT("talk")), FName(TEXT("shrug")), FName(TEXT("listen")) })
	{
		for (const FVector& Offset : { FVector(200, 0, 160), FVector(170, 100, 160), FVector(150, -120, 250), FVector(200, 40, 70), FVector(120, 0, 210) })
		{
			for (int32 Person = 0; Person < 2; ++Person)
			{
				const FVector Eyes = FVector(100, 300 * Person, 0) + Offset;
				Actor->Pose(Person, Gesture, FName());
				Actor->Look(Person, &Eyes);
			}
			for (float Time = 0; Time < 1; Time += Step)
			{
				Actor->Update();
				TInlineComponentArray<USkeletalMeshComponent*> Bodies(Actor);
				for (USkeletalMeshComponent* Body : Bodies)
				{
					Body->bEnableUpdateRateOptimizations = false;
					Body->TickAnimation(Step, false);
					Body->RefreshBoneTransforms();
				}
			}
			Actor->Update();
			for (int32 Person = 0; Person < 2; ++Person)
			{
				const FTransform Head = Actor->GetHead(Person);
				const FVector To = FVector(100, 300 * Person, 0) + Offset - Head.GetLocation();
				const float Angle = FMath::RadiansToDegrees(FMath::Acos(Head.GetRotation().GetForwardVector() | To.GetSafeNormal()));
				AddInfo(FString::Printf(TEXT("HOAMAT gaze: person %d, %s, player at %s: %.1f degrees beside him"), Person, *Gesture.ToString(), *Offset.ToCompactString(), Angle));
				TestTrue(TEXT("less than 10 degrees beside the player"), Angle < 10);
			}
		}
	}
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleTalkTest, "Hoamat.People.Talk", Flags)
bool FPeopleTalkTest::RunTest(const FString&)
{
	FTestPeople T;
	if (!TestTrue(TEXT("data loads"), T.Load()))
	{
		return false;
	}
	if (!IsOwnData(*this, T.Data))
	{
		return true;
	}
	// go to the giver of the hook, wherever the plan says he is
	const int32 Hero = T.Data.Hooks[0].Giver;
	struct FWatched final : FNoPeopleBodies
	{
		int32 Person = INDEX_NONE;
		float Yaw = 0;
		bool bLooks = false;
		FVector At = FVector::ZeroVector;
		virtual void Place(int32 Who, const FVector&, float InYaw, float, bool, bool) override { Yaw = Who == Person ? InYaw : Yaw; }
		virtual void LookAt(int32 Who, const FVector* Point) override
		{
			if (Who == Person)
			{
				bLooks = Point != nullptr;
				At = Point ? *Point : At;
			}
		}
	};
	FWatched Watched;
	Watched.Person = Hero;
	T.Start(FDateTime(2026, 6, 13, 11), 4, 1);
	T.Sim.Connect(T.World, T.Movement, Watched);
	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) - FVector2D(150, 0));
	T.Sim.Resync();
	T.Run(3);
	if (!TestTrue(TEXT("the person has a body"), T.Sim.HasBody(Hero)))
	{
		return false;
	}
	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) - FVector2D(150, 0));
	TArray<FString> Events;
	T.Sim.OnEvent.AddLambda([&Events](int32, FName Name, const FString& Value) { Events.Add(Name.ToString() + TEXT("=") + Value); });
	int32 HookChanges = 0;
	T.Sim.Mind.OnHookChanged.AddLambda([&HookChanges](FName, FName, FName) { ++HookChanges; });

	TestTrue(TEXT("first talk"), T.Sim.StartTalk(Hero));
	TestEqual(TEXT("small talk with a stranger"), T.Data.Dialogues[T.Sim.Talk().Dialogue].Id, FName(TEXT("small_talk")));
	TestEqual(TEXT("two answers at first"), T.Sim.Talk().Options.Num(), 2);
	T.Run(1);
	const auto LooksAtMe = [&T, &Watched, Hero]
	{
		const FVector Head = T.Sim.PositionOf(Hero) + FVector(0, 0, 160), Me = T.View.Player + FVector(0, 0, 160);
		const FVector To = Me - Head;
		return Watched.bLooks && FMath::RadiansToDegrees(FMath::Acos((Watched.At - Head).GetSafeNormal() | To.GetSafeNormal())) < 10
			&& FMath::Abs(FMath::FindDeltaAngleDegrees(Watched.Yaw, float(To.Rotation().Yaw))) < 10;
	};
	TestTrue(TEXT("looks at the player after a second"), LooksAtMe());
	// around him and up the slope
	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) + FVector2D(60, 150));
	T.View.Player.Z = 120;
	T.Run(1);
	TestTrue(TEXT("and still when the player goes uphill"), LooksAtMe());
	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) - FVector2D(150, 0));
	T.View.Player.Z = -100;
	T.Run(1);
	TestTrue(TEXT("and downhill"), LooksAtMe());
	T.View.Player.Z = 0;
	TestTrue(TEXT("the talk stays open"), T.Sim.Talk().IsOpen());
	T.Sim.Choose(1);
	TestFalse(TEXT("an answer without next ends the talk"), T.Sim.Talk().IsOpen());
	TestEqual(TEXT("an insult costs opinion"), T.Sim.Mind.OpinionOf(Hero), -10.f);
	TestEqual(TEXT("and is remembered"), T.Sim.Mind.Remembers(Hero, TEXT("insulted"), 0), 1);

	TestTrue(TEXT("second talk"), T.Sim.StartTalk(Hero));
	TestEqual(TEXT("now the secret"), T.Data.Dialogues[T.Sim.Talk().Dialogue].Id, FName(TEXT("secret")));
	TestEqual(TEXT("hook offered"), T.Sim.Mind.HookState(TEXT("lost_keys")), FName(TEXT("offered")));
	T.Sim.Choose(0);
	TestEqual(TEXT("hook active"), T.Sim.Mind.HookState(TEXT("lost_keys")), FName(TEXT("active")));
	TestEqual(TEXT("hook events"), HookChanges, 2);
	TestTrue(TEXT("event of the dialogue"), Events.Contains(TEXT("gave_map=3")));
	TestEqual(TEXT("leads the way"), T.Sim.ReactionOf(Hero), EHoamatReaction::Lead);
	const FVector From = T.Sim.PositionOf(Hero);
	T.Run(5);
	TestTrue(TEXT("and walks"), FVector::Dist2D(From, T.Sim.PositionOf(Hero)) > 3 * M);

	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) - FVector2D(150, 0));
	T.Tick(0.05f);
	T.Sim.StartTalk(Hero);
	TestTrue(TEXT("third talk"), T.Sim.Talk().IsOpen());
	TestEqual(TEXT("a third answer after the insult"), T.Sim.Talk().Options.Num(), 3);
	T.StandAt(FVector2D(T.Sim.PositionOf(Hero)) - FVector2D(3000, 0));
	T.Tick(0.05f);
	TestFalse(TEXT("walking away ends the talk"), T.Sim.Talk().IsOpen());

	// a job, first impossible, then taken
	FTestOffers Jobs;
	T.Sim.ConnectOffers(&Jobs);
	const int32 Busy = T.FindAdult([](const FPeoplePerson&) { return true; }, 200);
	const int32 Giver = Busy >= 0 ? Busy : Hero;
	for (const bool bPossible : { false, true })
	{
		Jobs.bPossible = bPossible;
		T.StandAt(FVector2D(T.Sim.PositionOf(Giver)) - FVector2D(150, 0));
		T.Tick(0.05f);
		TestTrue(TEXT("talk about a job"), T.Sim.StartTalk(Giver));
		const int32 Answer = T.Sim.Talk().Options.IndexOfByPredicate([](const FPeopleOption& O) { return O.Kind == EPeopleAnswer::AskOffer; });
		TestTrue(TEXT("the job is an answer"), Answer >= 0);
		T.Sim.Choose(Answer);
		TestEqual(TEXT("the pitch"), T.Sim.Talk().Line.Text.ToString(), FString(TEXT("Forty crates!")));
		TestEqual(TEXT("yes and no"), T.Sim.Talk().Options.Num(), 2);
		T.Sim.Choose(0);
		TestEqual(TEXT("an impossible job is explained, a taken one ends the talk"), T.Sim.Talk().IsOpen(), !bPossible);
		T.Sim.EndTalk();
	}
	TestEqual(TEXT("job taken once"), Jobs.Accepted, 1);
	T.Sim.ConnectOffers(nullptr);

	// saving and loading
	FHoamatPeopleState Saved, Again;
	T.Sim.Mind.Save(Saved);
	T.Sim.Mind.Reset(T.Data);
	TestEqual(TEXT("forgotten"), T.Sim.Mind.OpinionOf(Hero), 0.f);
	T.Sim.Mind.Load(Saved);
	T.Sim.Mind.Save(Again);
	TestEqual(TEXT("opinion is back"), T.Sim.Mind.OpinionOf(Hero), -10.f);
	TestEqual(TEXT("hook is back"), T.Sim.Mind.HookState(TEXT("lost_keys")), FName(TEXT("active")));
	TestTrue(TEXT("saved twice is the same"), FHoamatPeopleState::StaticStruct()->CompareScriptStruct(&Saved, &Again, 0));

	// after loading, everybody is where the same clock puts them
	const uint32 Before = T.Sim.Planner.Fingerprint();
	T.Sim.Resync();
	const uint32 After = T.Sim.Planner.Fingerprint();
	T.Sim.Resync();
	TestEqual(TEXT("the plans come back"), After, T.Sim.Planner.Fingerprint());
	TestEqual(TEXT("the same as before loading"), Before, After);
	return true;
}

/** Ways that go east or west first and then north or south */
struct FCornerWays : public FStandInPeopleMovement
{
	mutable int32 Searches = 0;

	static FVector2D Corner(const FVector2D& From, const FVector2D& To) { return FVector2D(To.X, From.Y); }
	virtual bool HasWays() const override { return true; }
	virtual bool Route(const FVector& From, const FVector& To, TArray<FVector>& Points) const override
	{
		++Searches;
		Points = { From, FVector(To.X, From.Y, From.Z), To };
		return true;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeopleWaysTest, "Hoamat.People.Ways", Flags)
bool FPeopleWaysTest::RunTest(const FString&)
{
	FPeopleRoute Bend;
	Bend.Points = { FVector(0, 0, 0), FVector(3000, 0, 300), FVector(3000, 1000, 300) };
	Bend.Length = 4000;
	TestEqual(TEXT("half of the way"), Bend.At(0.5f), FVector(2000, 0, 200));
	TestEqual(TEXT("behind the corner"), Bend.At(0.875f), FVector(3000, 500, 300));
	TestEqual(TEXT("the end"), Bend.At(1), FVector(3000, 1000, 300));

	FTestPeople Straight, T;
	if (!TestTrue(TEXT("data loads"), Straight.Load() && T.Load()))
	{
		return false;
	}
	FCornerWays Ways;
	Ways.World = &T.World;
	const FDateTime Morning(2026, 6, 9, 6, 0);
	Straight.Start(Morning, 5, GameClock);
	T.Start(Morning, 5, GameClock);
	T.Sim.Connect(T.World, Ways, T.Bodies);
	// far away: this is about the persons without a body
	Straight.StandAt(FVector2D(1e7, 1e7));
	T.StandAt(FVector2D(1e7, 1e7));

	const double Started = T.World.Time;
	int32 Walking = 0, Guessed = 0, Beside = 0, Late = 0, MostInFrame = 0;
	for (int32 i = 0; i < 9000; ++i)
	{
		const int32 Before = Ways.Searches;
		T.Tick(0.1f);
		Straight.Tick(0.1f);
		MostInFrame = FMath::Max(MostInFrame, Ways.Searches - Before);
		// the first minute is for finding the ways of those who are out already
		if (i < 600 || i % 10 != 0)
		{
			continue;
		}
		for (int32 p = 0; p < T.Data.Persons.Num(); ++p)
		{
			const FPeopleWhere Where = T.Sim.Planner.Where(p, T.World.Time, Ways);
			const TArray<FPeopleEntry>& Entries = T.Sim.Planner.Entries(p);
			if (Where.Way < 0 || !Entries.IsValidIndex(Where.Entry) || Where.Entry == 0 || Entries[Where.Entry].Way != EPeopleWay::Walk)
			{
				continue;
			}
			const FPeopleEntry& E = Entries[Where.Entry];
			const FPeopleEntry& Last = Entries[Where.Entry - 1];
			const FVector2D From = Last.Kind == EPeopleEntry::OnTheWay ? Last.Pos : T.Data.EntranceOf(Last.Place, Last.Spot);
			const FVector2D To = T.Data.EntranceOf(E.Place, E.Spot);
			if (FVector2D::Distance(From, To) < 10 * M)
			{
				continue;
			}
			const FVector2D Corner = FCornerWays::Corner(From, To);
			++Walking;
			Guessed += Where.bGuessed;
			Beside += FMath::Min(FMath::PointDistToSegment(FVector(Where.Pos, 0), FVector(From, 0), FVector(Corner, 0)),
				FMath::PointDistToSegment(FVector(Where.Pos, 0), FVector(Corner, 0), FVector(To, 0))) > M;
			// too little time only if the stay before leaves no more
			const double Metres = (FVector2D::Distance(From, Corner) + FVector2D::Distance(Corner, To)) / M;
			const double Needs = Metres / T.Settings->WalkSpeed / 60 * (1 + (GameClock - 1) * T.Settings->FastClockShare);
			Late += E.Leave() > E.From && E.Leave() > Started + 30 && E.Arrive - E.Leave() < Needs;
		}
	}
	AddInfo(FString::Printf(TEXT("HOAMAT ways: %d looks at walkers, %d guessed, %d beside the way, %d too late, %d searches, at most %d in a frame"),
		Walking, Guessed, Beside, Late, Ways.Searches, MostInFrame));
	TestTrue(TEXT("somebody walks"), Walking > 20);
	TestEqual(TEXT("all ways are known in time"), Guessed, 0);
	TestEqual(TEXT("nobody is beside the way"), Beside, 0);
	TestEqual(TEXT("everybody leaves in time"), Late, 0);
	TestTrue(TEXT("one search per frame"), MostInFrame <= 1);
	TestEqual(TEXT("what they do does not depend on the ways"), T.Sim.Planner.Fingerprint(), Straight.Sim.Planner.Fingerprint());
	return true;
}

#endif
