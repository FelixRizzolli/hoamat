#include "HoamatPeoplePlanner.h"

#include "HoamatPeopleMath.h"
#include "HoamatPeopleSettings.h"

namespace
{
	constexpr int32 PerDay = PeopleCalendar::MinutesPerDay;
	/** Minutes of a duty that may be cut off so that the person is in time for the next one */
	constexpr int32 LeaveDutyEarly = 30;
	/** Late by more than this is counted */
	constexpr int32 LateMinutes = 10;
	constexpr int32 LongestLinger = 45;
	constexpr int32 LongestLieIn = 90;
	constexpr float ShortWalk = 300;
	/** In cm: shorter ways go straight */
	constexpr float ShortestWay = 800;
	/** Time for waiting at roads, the same as in HoamatTraffic */
	constexpr float WaitsAtRoads = 1.1f;
	constexpr int32 MaxNotes = 60;
	constexpr int32 EveningHour = 20;

	/** What the chance is for, so that two questions about the same person do not get the same answer */
	enum EChance : uint32 { HappensToday, Jitter, WhichActivity, Bedtime, LieIn, StartNeeds, Seat, LikesPlace, Mood, Duration, OrderOfDay };
}

void FPeoplePlanner::Init(const FPeopleData& InData, const UHoamatPeopleSettings& InSettings, const IPeopleWorld& InWorld, uint32 InSeed)
{
	Data = &InData;
	Settings = &InSettings;
	World = &InWorld;
	Seed = InSeed;
	Routes.Reset();

	const int32 Count = Data->Persons.Num();
	Family.Reset();
	Family.SetNum(Count);
	Blocks.Reset();
	Blocks.SetNum(Count);
	static const TSet<FName> Relatives = { TEXT("spouse"), TEXT("partner"), TEXT("parent"), TEXT("child"), TEXT("sibling"), TEXT("grandparent"), TEXT("grandchild"), TEXT("relative") };
	for (int32 i = 0; i < Count; ++i)
	{
		for (const FPeopleRelation& Relation : Data->Persons[i].Relations)
		{
			if (Relatives.Contains(Relation.Kind) && Data->Persons[Relation.Other].Home == Data->Persons[i].Home)
			{
				Family[i].Add(Relation.Other);
			}
		}
		// an own block replaces the one of the plan with the same id
		const FPeoplePerson& P = Data->Persons[i];
		for (const FPeopleBlock& Block : P.Blocks)
		{
			Blocks[i].Add({ &Block, i });
		}
		if (P.Plan >= 0)
		{
			for (const FPeopleBlock& Block : Data->Plans[P.Plan].Blocks)
			{
				if (!P.Blocks.ContainsByPredicate([&Block](const FPeopleBlock& Own) { return Own.Id == Block.Id; }))
				{
					Blocks[i].Add({ &Block, i });
				}
			}
		}
	}
	// blocks done together also belong to the others
	TArray<int32> OwnCount;
	for (const TArray<FOwnedBlock>& Own : Blocks)
	{
		OwnCount.Add(Own.Num());
	}
	for (int32 i = 0; i < Count; ++i)
	{
		for (int32 b = 0; b < OwnCount[i]; ++b)
		{
			const FOwnedBlock Shared = Blocks[i][b];
			TArray<int32> Others = Shared.Block->bFamily ? Family[i] : TArray<int32>();
			for (const FName Id : Shared.Block->With)
			{
				const int32 Other = Data->FindPerson(Id);
				if (Other >= 0 && Other != i)
				{
					Others.AddUnique(Other);
				}
			}
			for (const int32 Other : Others)
			{
				if (!Blocks[Other].ContainsByPredicate([&Shared](const FOwnedBlock& Known) { return Known.Block->Id == Shared.Block->Id; }))
				{
					Blocks[Other].Add(Shared);
				}
			}
		}
	}
}

int32 FPeoplePlanner::WakeOf(int32 Person, int32 Day) const
{
	const int32 Plan = Data->Persons[Person].Plan;
	return Day * PerDay + (Plan >= 0 ? Data->Plans[Plan].Wake : FPeoplePlan().Wake);
}

FVector2D FPeoplePlanner::PosOf(int32 Place, int32 Spot) const
{
	return Spot >= 0 ? Data->Spots[Spot].Pos : Place >= 0 ? Data->Places[Place].Pos : FVector2D::ZeroVector;
}

bool FPeoplePlanner::IsBadAt(int32 Minute) const
{
	return Minute < BadUntil || World->WeatherAt(Minute).IsBad();
}

FPeopleContext FPeoplePlanner::ContextAt(int32 Person, int32 Minute) const
{
	const int32 Day = Minute / PerDay;
	FPeopleContext C;
	if (Day == DayContext.Day)
	{
		C = DayContext;
	}
	else
	{
		Data->SetDay(C, Day);
	}
	C.Person = &Data->Persons[Person];
	C.PersonIndex = Person;
	C.Minute = Minute % PerDay;
	C.Weather = World->WeatherAt(Minute);
	return C;
}

void FPeoplePlanner::Start(int32 Day)
{
	BadUntil = 0;
	Report = FPeopleReport();
	Plans.Reset();
	Plans.SetNum(Data->Persons.Num());
	Versions.Init(0, Data->Persons.Num());
	Ledger.Reset();
	Ledger.SetNum(Data->Spots.Num());
	Today = Day - 1;
	Phase = EPhase::Done;
	for (int32 i = 0; i < Plans.Num(); ++i)
	{
		const FPeoplePerson& P = Data->Persons[i];
		FPeopleEntry Night;
		Night.From = Night.Arrive = (Day - 1) * PerDay;
		Night.End = WakeOf(i, Day);
		Night.Activity = Data->Sleep;
		Night.Place = P.Home;
		Night.Spot = P.Bed;
		Night.Pos = PosOf(P.Home, P.Bed);
		Night.Kind = EPeopleEntry::Sleep;
		Claim(Night.Spot, Night.Arrive, Night.End, i);
		Plans[i].Add(Night);
	}
}

void FPeoplePlanner::BeginDay(int32 Day)
{
	Today = Day;
	Phase = EPhase::Duties;
	Cursor = 0;
	Wishes.Reset();
	Wishes.SetNum(Data->Persons.Num());
	Data->SetDay(DayContext, Day);
	ClockFactor = 1 + FMath::Max(0.f, World->ClockSpeed() - 1) * Settings->FastClockShare;

	// another order every day, so that not always the same person finds the bar full. Small children follow others, so they come last.
	Order.Reset();
	TArray<uint32> Keys;
	for (int32 i = 0; i < Data->Persons.Num(); ++i)
	{
		Order.Add(i);
		const bool bSmall = Data->Persons[i].AgeOn(DayContext.Date) < Settings->AloneFromAge;
		Keys.Add((PeopleMath::Mix(PeopleMath::Mix(Seed + OrderOfDay, Day), Data->Persons[i].Key) >> 1) | (bSmall ? 0x80000000u : 0));
	}
	Order.Sort([&Keys](int32 A, int32 B) { return Keys[A] != Keys[B] ? Keys[A] < Keys[B] : A < B; });

	OpenTimes.Reset();
	OpenTimes.SetNum(Data->Places.Num());
	for (int32 Other = Day - 1; Other <= Day + 1; ++Other)
	{
		FPeopleContext C;
		Data->SetDay(C, Other);
		for (int32 i = 0; i < Data->Places.Num(); ++i)
		{
			for (const FPeopleOpen& Row : Data->Places[i].Open)
			{
				C.Weather = World->WeatherAt(Other * PerDay + Row.From);
				C.Minute = Row.From;
				if (Row.When.Test(C))
				{
					OpenTimes[i].Emplace(Other * PerDay + Row.From, Other * PerDay + Row.To);
				}
			}
		}
	}
}

bool FPeoplePlanner::Step()
{
	if (Phase == EPhase::Done)
	{
		return false;
	}
	if (Cursor < Order.Num())
	{
		const int32 Person = Order[Cursor++];
		if (Data->Persons[Person].Home < 0)
		{
			return true;
		}
		switch (Phase)
		{
		case EPhase::Duties:
			Collect(Person);
			Reserve(Person, true);
			break;
		case EPhase::Wishes:
			Reserve(Person, false);
			break;
		default:
			Fill(Person);
		}
		return true;
	}
	Cursor = 0;
	Phase = EPhase(int32(Phase) + 1);
	return Phase != EPhase::Done;
}

void FPeoplePlanner::PlanDay(int32 Day)
{
	BeginDay(Day);
	while (Step())
	{
	}
}

bool FPeoplePlanner::TrimWeather(int32 Activity, int32& From, int32& To) const
{
	const FPeopleActivity& A = Data->Activities[Activity];
	if (!A.bOutdoor || A.bAnyWeather)
	{
		return true;
	}
	int32 BestFrom = From, BestTo = From;
	int32 Dry = From;
	for (int32 Time = From; Time < To; Time = (Time / 60 + 1) * 60)
	{
		if (IsBadAt(Time))
		{
			Dry = (Time / 60 + 1) * 60;
			continue;
		}
		const int32 End = FMath::Min(To, (Time / 60 + 1) * 60);
		if (End - Dry > BestTo - BestFrom)
		{
			BestFrom = Dry;
			BestTo = End;
		}
	}
	const int32 Shortest = FMath::Min(To - From, Settings->ShortestStay);
	From = BestFrom;
	To = BestTo;
	return To - From >= Shortest && To > From;
}

bool FPeoplePlanner::IsStaff(int32 Person, int32 Place) const
{
	return Place >= 0 && Data->Persons[Person].Work == Place;
}

bool FPeoplePlanner::TrimOpen(int32 Place, int32& From, int32& To, bool bStaff) const
{
	if (Data->Places[Place].Open.Num() == 0)
	{
		return true;
	}
	const int32 Extra = bStaff ? Settings->StaffMinutes : 0;
	int32 BestFrom = 0, BestTo = 0;
	for (const TPair<int32, int32>& Open : OpenTimes[Place])
	{
		const int32 A = FMath::Max(From, Open.Key - Extra);
		const int32 B = FMath::Min(To, Open.Value + Extra);
		if (B <= A)
		{
			continue;
		}
		if (bStaff && BestTo > BestFrom)
		{
			// staff stay inside over the noon break
			BestFrom = FMath::Min(BestFrom, A);
			BestTo = FMath::Max(BestTo, B);
		}
		else if (B - A > BestTo - BestFrom)
		{
			BestFrom = A;
			BestTo = B;
		}
	}
	const int32 Shortest = FMath::Min(To - From, Settings->ShortestStay);
	From = BestFrom;
	To = BestTo;
	return To > From && To - From >= Shortest;
}

void FPeoplePlanner::Collect(int32 Person)
{
	const FPeoplePerson& P = Data->Persons[Person];
	const int32 Wake = WakeOf(Person, Today);
	const int32 NextWake = WakeOf(Person, Today + 1);
	const int32 Latest = NextWake - 60;

	TArray<FWish> Found;
	FPeopleContext C = DayContext;
	C.Person = &P;
	C.PersonIndex = Person;
	for (const FOwnedBlock& Owned : Blocks[Person])
	{
		const FPeopleBlock& B = *Owned.Block;
		const uint32 OwnerKey = Data->Persons[Owned.Owner].Key;
		FWish W;
		W.Block = &B;
		W.Owner = Owned.Owner;
		W.bMust = B.bMust;
		W.From = Today * PerDay + B.From;
		// long before getting up means after midnight
		W.From += W.From < Wake - 180 ? PerDay : 0;
		W.To = W.From + B.To - B.From;

		C.Weather = World->WeatherAt(W.From);
		C.Minute = W.From % PerDay;
		if (!B.When.Test(C) || PeopleMath::Roll(Seed, HappensToday, Today, OwnerKey, B.Key) >= B.Chance)
		{
			continue;
		}
		const float Shift = PeopleMath::Roll(Seed, Jitter, Today, OwnerKey, B.Key);
		if (B.bMust)
		{
			W.From -= FMath::RoundToInt32(Shift * B.Jitter);
		}
		else
		{
			const int32 Minutes = FMath::RoundToInt32((2 * Shift - 1) * B.Jitter);
			W.From += Minutes;
			W.To += Minutes;
		}

		// with a choice, nobody picks the garden in the rain
		const bool bBad = C.Weather.IsBad();
		float Total = 0;
		TArray<float, TInlineAllocator<8>> Weights;
		for (const TPair<int32, float>& Option : B.Activities)
		{
			const FPeopleActivity& A = Data->Activities[Option.Key];
			const float* Like = P.Likes.Find(Option.Key);
			Weights.Add(bBad && A.bOutdoor && !A.bAnyWeather ? 0 : Option.Value * (Like ? *Like : 1));
			Total += Weights.Last();
		}
		W.Activity = B.Activities[0].Key;
		float Pick = PeopleMath::Roll(Seed, WhichActivity, Today, OwnerKey, B.Key) * Total;
		for (int32 i = 0; i < Weights.Num() && Total > 0; ++i)
		{
			if (Weights[i] > 0)
			{
				W.Activity = B.Activities[i].Key;
				if ((Pick -= Weights[i]) < 0)
				{
					break;
				}
			}
		}
		if (!TrimWeather(W.Activity, W.From, W.To))
		{
			Report.BadWeather += W.bMust;
			continue;
		}
		W.From = FMath::Max(W.From, Wake);
		W.To = FMath::Min(W.To, Latest);
		if (W.To > W.From)
		{
			Found.Add(W);
		}
	}

	// the more important ones take their time first
	Found.StableSort([](const FWish& A, const FWish& B)
	{
		return A.Block->Priority != B.Block->Priority ? A.Block->Priority > B.Block->Priority : A.bMust != B.bMust ? A.bMust : A.From < B.From;
	});
	TArray<FWish>& Chosen = Wishes[Person];
	for (FWish& W : Found)
	{
		const int32 Shortest = FMath::Min(W.To - W.From, Settings->ShortestStay);
		int32 BestFrom = W.From, BestTo = W.From;
		int32 Free = W.From;
		// Chosen is kept sorted by time
		for (const FWish& Other : Chosen)
		{
			if (Other.To <= Free || Other.From >= W.To)
			{
				continue;
			}
			if (Other.From - Free > BestTo - BestFrom)
			{
				BestFrom = Free;
				BestTo = Other.From;
			}
			Free = Other.To;
		}
		if (W.To - Free > BestTo - BestFrom)
		{
			BestFrom = Free;
			BestTo = W.To;
		}
		if (BestTo - BestFrom < Shortest)
		{
			Report.Overruled += W.bMust;
			continue;
		}
		W.From = BestFrom;
		W.To = BestTo;
		int32 At = 0;
		while (At < Chosen.Num() && Chosen[At].From < W.From)
		{
			++At;
		}
		Chosen.Insert(W, At);
	}

	// on a free morning people stay in bed longer
	FWish Bed;
	Bed.Activity = Data->Sleep;
	Bed.Place = P.Home;
	Bed.Spot = P.Bed;
	if (DayContext.Weekday >= 5 || DayContext.bPublicHoliday)
	{
		Bed.From = Wake;
		Bed.To = Wake + FMath::RoundToInt32(PeopleMath::Roll(Seed, LieIn, Today, P.Key) * LongestLieIn);
		Bed.To = Chosen.Num() > 0 ? FMath::Min(Bed.To, Chosen[0].From - 45) : Bed.To;
		if (Bed.To - Bed.From >= Settings->ShortestStay)
		{
			Claim(Bed.Spot, Bed.From, Bed.To, Person);
			Chosen.Insert(Bed, 0);
		}
	}

	const int32 Bedtime = Today * PerDay + (P.Plan >= 0 ? Data->Plans[P.Plan].Sleep : FPeoplePlan().Sleep);
	Bed.bSleep = true;
	Bed.From = Bedtime + FMath::RoundToInt32(PeopleMath::Roll(Seed, EChance::Bedtime, Today, P.Key) * 40 - 20);
	Bed.From = FMath::Min(Chosen.Num() > 0 ? FMath::Max(Bed.From, Chosen.Last().To) : Bed.From, Latest);
	Bed.To = NextWake;
	Claim(Bed.Spot, Bed.From, Bed.To, Person);
	Chosen.Add(Bed);
}

void FPeoplePlanner::Miss(int32 Person, const FWish& Wish, int32& Counter, const TCHAR* Why)
{
	if (!Wish.bMust)
	{
		++Report.WishesDropped;
		return;
	}
	++Counter;
	if (Report.Notes.Num() < MaxNotes)
	{
		Report.Notes.Add(FString::Printf(TEXT("%s %s: %s %s at %s, %02d:%02d to %02d:%02d, %s"),
			*PeopleCalendar::DateOf(Wish.From / PerDay).ToString(TEXT("%m-%d")), *Data->Persons[Person].Id.ToString(),
			Wish.Block ? *Wish.Block->Id.ToString() : TEXT("-"), *Data->Activities[Wish.Activity].Id.ToString(),
			Wish.Place >= 0 ? *Data->Places[Wish.Place].Id.ToString() : TEXT("-"),
			Wish.From % PerDay / 60, Wish.From % 60, Wish.To % PerDay / 60, Wish.To % 60, Why));
	}
}

void FPeoplePlanner::Reserve(int32 Person, bool bMust)
{
	for (FWish& W : Wishes[Person])
	{
		if (!W.Block || W.bMust != bMust || W.Spot >= 0)
		{
			continue;
		}
		Report.Duties += bMust;
		const FPeoplePerson& Owner = Data->Persons[W.Owner];
		TArray<int32, TInlineAllocator<8>> Candidates;
		// church and "any": the nearest ones first
		auto Nearest = [&](TFunctionRef<bool(int32)> Fits, int32 Most)
		{
			const FVector2D Home = Data->Places[Owner.Home].Pos;
			TArray<TPair<double, int32>> Sorted;
			for (int32 i = 0; i < Data->Places.Num(); ++i)
			{
				if (Fits(i))
				{
					Sorted.Emplace(FVector2D::DistSquared(Home, Data->Places[i].Pos), i);
				}
			}
			Sorted.Sort();
			for (int32 i = 0; i < FMath::Min(Most, Sorted.Num()); ++i)
			{
				Candidates.Add(Sorted[i].Value);
			}
		};
		const FPeopleActivity& A = Data->Activities[W.Activity];
		switch (W.Block->At)
		{
		case EPeopleAt::Place: Candidates.Add(W.Block->Place); break;
		case EPeopleAt::Home: Candidates.Add(Owner.Home); break;
		case EPeopleAt::Work: Candidates.Add(Owner.Work); break;
		case EPeopleAt::School: Candidates.Add(Owner.School); break;
		case EPeopleAt::Church:
			if (Owner.Church >= 0) { Candidates.Add(Owner.Church); }
			else { Nearest([this](int32 i) { return Data->Places[i].Kind == TEXT("church"); }, 1); }
			break;
		case EPeopleAt::Any:
			Nearest([&A](int32 i) { return A.Places.Contains(i); }, 8);
			break;
		}

		bool bKnown = false, bOpen = false;
		for (const int32 Place : Candidates)
		{
			if (Place < 0)
			{
				continue;
			}
			bKnown = true;
			W.Place = Place;
			int32 From = W.From, To = W.To;
			if (!(bMust && IsStaff(Person, Place)) && !TrimOpen(Place, From, To, bMust || W.Block->At == EPeopleAt::Work))
			{
				continue;
			}
			bOpen = true;
			const int32 Spot = FindSpot(Person, Place, W.Activity, From, To);
			if (Spot >= 0)
			{
				W.From = From;
				W.To = To;
				W.Spot = Spot;
				Claim(Spot, From, To, Person);
				break;
			}
		}
		if (W.Spot < 0)
		{
			Miss(Person, W, !bKnown ? Report.NoPlace : !bOpen ? Report.Closed : Report.NoSpot,
				!bKnown ? TEXT("no such place") : !bOpen ? TEXT("closed") : TEXT("no free spot"));
		}
	}
	if (!bMust)
	{
		Wishes[Person].RemoveAll([](const FWish& W) { return W.Spot < 0; });
	}
}

FPeoplePlanner::FWay FPeoplePlanner::WayTo(const FFill& State, const FVector2D& To, int32 ToPlace) const
{
	const float Metres = FVector2D::Distance(State.Pos, To) / 100 * Settings->Detour;
	FWay Result;
	if (Metres < 5)
	{
		return Result;
	}
	const FPeoplePerson& P = Data->Persons[State.Person];
	float Speed = Settings->WalkSpeed;
	float Extra = 0;
	if (Metres > ShortWalk)
	{
		const bool bTake = State.bVehicle || (State.Place == P.Home && (P.bVehicleAlways
			|| (P.bVehicleForWork && ToPlace == P.Work) || (P.bVehicleForFar && Metres > Settings->FarDistance)));
		if (!P.Vehicle.IsNone() && bTake)
		{
			static const TSet<FName> Pedalled = { TEXT("bicycle"), TEXT("bike"), TEXT("ebike"), TEXT("e_bike") };
			Result.Way = Pedalled.Contains(P.Vehicle) ? EPeopleWay::Cycle : EPeopleWay::Drive;
			Speed = Result.Way == EPeopleWay::Cycle ? Settings->CycleSpeed : Settings->DriveSpeed;
			Extra = Result.Way == EPeopleWay::Cycle ? 0 : Settings->DriveExtraMinutes;
		}
		else if (Metres > Settings->LongestWalk)
		{
			Result.Way = EPeopleWay::Ride;
			Speed = Settings->RideSpeed;
			Extra = Settings->RideExtraMinutes;
		}
	}
	Result.Minutes = FMath::CeilToInt32((Metres / Speed / 60 + Extra) * ClockFactor);
	return Result;
}

void FPeoplePlanner::Pass(FFill& State, int32 Minutes) const
{
	for (int32 i = 0; i < PeopleWords::MaxNeeds; ++i)
	{
		const float Rate = Settings->NeedsPerHour.IsValidIndex(i) ? Settings->NeedsPerHour[i] : 0;
		State.Needs[i] = FMath::Clamp(State.Needs[i] + Rate * Minutes / 60, 0.f, 1.f);
	}
}

void FPeoplePlanner::AddEntry(FFill& State, FPeopleEntry Entry)
{
	Entry.From = State.Time;
	Pass(State, Entry.End - State.Time);
	if (Entry.Activity >= 0)
	{
		const FPeopleActivity& A = Data->Activities[Entry.Activity];
		for (int32 i = 0; i < PeopleWords::MaxNeeds; ++i)
		{
			State.Needs[i] = FMath::Max(0.f, State.Needs[i] - A.Gives[i]);
		}
		++State.Counts.FindOrAdd(Entry.Activity);
	}
	if (Entry.Kind == EPeopleEntry::Free)
	{
		++Report.Free.FindOrAdd(Entry.Activity);
	}
	State.Time = Entry.End;
	State.Pos = Entry.Pos;
	State.Place = Entry.Place;
	State.Last = Entry.Activity;
	State.bVehicle = Entry.Place != Data->Persons[State.Person].Home
		&& (State.bVehicle || Entry.Way == EPeopleWay::Drive || Entry.Way == EPeopleWay::Cycle);
	State.bInRain = false;
	Plans[State.Person].Add(Entry);
}

bool FPeoplePlanner::AddHome(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd)
{
	const FPeoplePerson& P = Data->Persons[State.Person];
	if (P.Home < 0)
	{
		return false;
	}
	const FVector2D Middle = Data->Places[P.Home].Pos;
	const FWay There = WayTo(State, Middle, P.Home);
	FFill AtHome;
	AtHome.Person = State.Person;
	AtHome.Pos = Middle;
	AtHome.Place = P.Home;
	const int32 Arrive = State.Time + There.Minutes;
	const int32 Longest = GapEnd - WayTo(AtHome, NextPos, NextPlace).Minutes - Arrive;
	if (Longest < 10)
	{
		return false;
	}
	int32 Stay = 40 + FMath::RoundToInt32(80 * PeopleMath::Roll(Seed, Duration, P.Key, State.Time));
	Stay = Longest - Stay < LongestLinger ? Longest : Stay;

	FPeopleEntry Entry;
	Entry.Activity = Data->StayHome;
	Entry.Spot = FindSpot(State.Person, P.Home, Entry.Activity, Arrive, Arrive + Stay);
	if (Entry.Spot < 0 && P.Bed >= 0 && IsFree(P.Bed, Arrive, Arrive + Stay, State.Person))
	{
		Entry.Spot = P.Bed;
	}
	if (Entry.Spot < 0)
	{
		return false;
	}
	Claim(Entry.Spot, Arrive, Arrive + Stay, State.Person);
	Entry.Arrive = Arrive;
	Entry.End = Arrive + Stay;
	Entry.Travel = There.Minutes;
	Entry.Way = There.Way;
	Entry.Place = P.Home;
	Entry.Pos = PosOf(P.Home, Entry.Spot);
	AddEntry(State, Entry);
	return true;
}

bool FPeoplePlanner::AddShelter(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd)
{
	constexpr float Farthest = 20000;
	int32 Best = INDEX_NONE;
	double BestDistance = FMath::Min<double>(Farthest, FVector2D::Distance(State.Pos, Data->Places[Data->Persons[State.Person].Home].Pos));
	for (const int32 Place : Data->Activities[Data->Shelter].Places)
	{
		const double Distance = FVector2D::Distance(State.Pos, Data->Places[Place].Pos);
		int32 From = State.Time, To = State.Time + 30;
		if (Data->Places[Place].bShelter && Distance < BestDistance && TrimOpen(Place, From, To, false) && From == State.Time)
		{
			Best = Place;
			BestDistance = Distance;
		}
	}
	if (Best < 0)
	{
		return false;
	}
	const FWay There = WayTo(State, Data->Places[Best].Pos, Best);
	FFill Inside = State;
	Inside.Pos = Data->Places[Best].Pos;
	Inside.Place = Best;
	FPeopleEntry Entry;
	Entry.Activity = Data->Shelter;
	Entry.Arrive = State.Time + There.Minutes;
	const int32 Stay = 15 + FMath::RoundToInt32(20 * PeopleMath::Roll(Seed, Duration, Data->Persons[State.Person].Key, State.Time));
	Entry.End = FMath::Min(Entry.Arrive + Stay, GapEnd - WayTo(Inside, NextPos, NextPlace).Minutes);
	Entry.Spot = Entry.End - Entry.Arrive >= 5 ? FindSpot(State.Person, Best, Entry.Activity, Entry.Arrive, Entry.End) : INDEX_NONE;
	if (Entry.Spot < 0)
	{
		return false;
	}
	Claim(Entry.Spot, Entry.Arrive, Entry.End, State.Person);
	Entry.Travel = There.Minutes;
	Entry.Way = There.Way;
	Entry.Place = Best;
	Entry.Pos = PosOf(Best, Entry.Spot);
	AddEntry(State, Entry);
	return true;
}

bool FPeoplePlanner::AddFree(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd)
{
	if (State.bInRain)
	{
		State.bInRain = false;
		if (AddShelter(State, NextPos, NextPlace, GapEnd))
		{
			return true;
		}
	}

	struct FOption
	{
		float Score = 0;
		int32 Activity = INDEX_NONE;
		int32 Place = INDEX_NONE;
		int32 Arrive = 0;
		int32 Latest = 0;
		FWay Way;
	};
	TArray<FOption, TInlineAllocator<64>> Options;

	const FPeoplePerson& P = Data->Persons[State.Person];
	const FPeopleContext C = ContextAt(State.Person, State.Time);
	const int32 Hour = State.Time % PerDay / 60;
	const bool bChild = State.Age < Settings->AdultAge;
	const bool bBad = IsBadAt(State.Time);
	auto Noise = [&](int32 Activity) { return Settings->ChoiceNoise * (PeopleMath::Roll(Seed, Mood, P.Key, State.Time, Activity) - 0.5f) * 2; };
	auto Liked = [&P](int32 Activity) { const float* Like = P.Likes.Find(Activity); return Like ? *Like : 1.f; };

	FOption& Home = Options.AddDefaulted_GetRef();
	Home.Activity = Data->StayHome;
	Home.Score = (Settings->StayHomeScore + State.Needs[PeopleWords::Rest] * 0.5f + (0.5f - P.Traits[PeopleWords::Sociable]) * 0.3f) * Liked(Data->StayHome)
		+ (Hour >= EveningHour || Hour < 6 ? 0.4f : 0.f) + (bBad ? 0.2f : 0.f) - (State.Last == Data->StayHome ? 0.25f : 0.f) + Noise(Data->StayHome);

	for (int32 a = 0; a < Data->Activities.Num() && !(bChild && (Hour >= EveningHour || Hour < 6)); ++a)
	{
		const FPeopleActivity& A = Data->Activities[a];
		const int32* Count = State.Counts.Find(a);
		if (!A.bFree || a == State.Last || (Count && *Count >= A.MaxPerDay) || (A.bOutdoor && !A.bAnyWeather && bBad) || !A.When.Test(C))
		{
			continue;
		}
		float Score = A.Base;
		for (int32 i = 0; i < PeopleWords::MaxNeeds; ++i)
		{
			Score += A.NeedWeight[i] * State.Needs[i];
		}
		for (int32 i = 0; i < PeopleWords::MaxTraits; ++i)
		{
			Score += A.TraitWeight[i] * (P.Traits[i] - 0.5f);
		}
		Score = Score * Liked(a) - (Count ? 0.3f * *Count : 0) + Noise(a);
		if (Score <= 0)
		{
			continue;
		}

		// everybody has favourite places; near ones are chosen more often
		int32 Best[2] = { INDEX_NONE, INDEX_NONE };
		double BestRank[2] = { MAX_dbl, MAX_dbl };
		for (const int32 Place : A.Places)
		{
			const FPeoplePlace& Target = Data->Places[Place];
			if (Place != P.Home && (Target.Kind == TEXT("home") || (bChild && Target.Kind == TEXT("bar"))))
			{
				continue;
			}
			const double Distance = FVector2D::Distance(State.Pos, Target.Pos);
			if (Distance > A.MaxDistance)
			{
				continue;
			}
			const double Rank = (Distance + 5000) * (0.5 + PeopleMath::Roll(Seed, LikesPlace, P.Key, Place));
			if (Rank < BestRank[0])
			{
				BestRank[1] = BestRank[0];
				Best[1] = Best[0];
				BestRank[0] = Rank;
				Best[0] = Place;
			}
			else if (Rank < BestRank[1])
			{
				BestRank[1] = Rank;
				Best[1] = Place;
			}
		}
		for (int32 b = 0; b < 2 && Best[b] >= 0; ++b)
		{
			FOption Option;
			Option.Activity = a;
			Option.Place = Best[b];
			const FVector2D Target = Data->Places[Best[b]].Pos;
			Option.Way = WayTo(State, Target, Best[b]);
			Option.Arrive = State.Time + Option.Way.Minutes;
			FFill There;
			There.Person = State.Person;
			There.Pos = Target;
			There.Place = Best[b];
			There.bVehicle = State.bVehicle || Option.Way.Way == EPeopleWay::Drive || Option.Way.Way == EPeopleWay::Cycle;
			Option.Latest = GapEnd - WayTo(There, NextPos, NextPlace).Minutes;
			const int32 At = Option.Arrive % PerDay;
			const bool bInTime = A.Times.Num() == 0 || A.Times.ContainsByPredicate([At](const TPair<int32, int32>& T)
			{
				return T.Key <= T.Value ? At >= T.Key && At < T.Value : At >= T.Key || At < T.Value;
			});
			if (bInTime && Option.Latest - Option.Arrive >= A.MinMinutes)
			{
				Option.Score = Score - Option.Way.Minutes * 0.01f - 0.1f * b;
				Options.Add(Option);
			}
		}
	}

	Options.StableSort([](const FOption& X, const FOption& Y) { return X.Score > Y.Score; });
	for (const FOption& Option : Options)
	{
		if (Option.Place < 0)
		{
			if (AddHome(State, NextPos, NextPlace, GapEnd))
			{
				return true;
			}
			continue;
		}
		const FPeopleActivity& A = Data->Activities[Option.Activity];
		int32 From = Option.Arrive;
		int32 To = From + FMath::RoundToInt32(FMath::Lerp(float(A.MinMinutes), float(A.MaxMinutes), PeopleMath::Roll(Seed, Duration, P.Key, State.Time, Option.Activity)));
		To = FMath::Min(To, Option.Latest);
		if (!TrimOpen(Option.Place, From, To, false) || !TrimWeather(Option.Activity, From, To) || From != Option.Arrive || To - From < A.MinMinutes)
		{
			continue;
		}
		FPeopleEntry Entry;
		Entry.Spot = FindSpot(State.Person, Option.Place, Option.Activity, From, To);
		if (Entry.Spot < 0)
		{
			continue;
		}
		Claim(Entry.Spot, From, To, State.Person);
		Entry.Arrive = From;
		Entry.End = To;
		Entry.Travel = Option.Way.Minutes;
		Entry.Way = Option.Way.Way;
		Entry.Activity = Option.Activity;
		Entry.Place = Option.Place;
		Entry.Pos = PosOf(Option.Place, Entry.Spot);
		AddEntry(State, Entry);
		return true;
	}
	return false;
}

bool FPeoplePlanner::AddFollow(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd)
{
	// small children go along with a grown-up of the family
	const FPeopleEntry* Best = nullptr;
	for (const int32 Other : Family[State.Person])
	{
		if (Data->Persons[Other].AgeOn(DayContext.Date) < Settings->AdultAge)
		{
			continue;
		}
		for (const FPeopleEntry& Entry : Plans[Other])
		{
			static const TSet<FName> Allowed = { TEXT("playground"), TEXT("park"), TEXT("square"), TEXT("shop"), TEXT("bakery"), TEXT("restaurant"),
				TEXT("church"), TEXT("market"), TEXT("viewpoint"), TEXT("sports"), TEXT("cemetery") };
			if (Entry.Arrive >= State.Time && Entry.End <= GapEnd && !Entry.bMust && Entry.Place >= 0
				&& Allowed.Contains(Data->Places[Entry.Place].Kind) && (!Best || Entry.Arrive < Best->Arrive))
			{
				Best = &Entry;
			}
		}
	}
	if (!Best)
	{
		return AddHome(State, NextPos, NextPlace, GapEnd);
	}
	const FPeopleEntry Lead = *Best;
	const FWay There = WayTo(State, Lead.Pos, Lead.Place);
	if (Lead.Arrive - There.Minutes - State.Time >= Settings->ShortestGap && AddHome(State, Lead.Pos, Lead.Place, Lead.Arrive))
	{
		return true;
	}
	FFill With = State;
	With.Pos = Lead.Pos;
	With.Place = Lead.Place;
	const int32 Arrive = FMath::Max(Lead.Arrive, State.Time + There.Minutes);
	const int32 End = FMath::Min(Lead.End, GapEnd - WayTo(With, NextPos, NextPlace).Minutes);
	if (End - Arrive >= 10)
	{
		FPeopleEntry Entry;
		Entry.Activity = Lead.Activity;
		Entry.Spot = FindSpot(State.Person, Lead.Place, Lead.Activity, Arrive, End);
		if (Entry.Spot < 0)
		{
			Entry.Activity = Data->Shelter;
			Entry.Spot = FindSpot(State.Person, Lead.Place, Data->Shelter, Arrive, End);
		}
		if (Entry.Spot >= 0)
		{
			Claim(Entry.Spot, Arrive, End, State.Person);
			Entry.Arrive = Arrive;
			Entry.End = End;
			Entry.Travel = There.Minutes;
			Entry.Way = There.Way;
			Entry.Place = Lead.Place;
			Entry.Pos = PosOf(Lead.Place, Entry.Spot);
			AddEntry(State, Entry);
			return true;
		}
	}
	return AddHome(State, NextPos, NextPlace, GapEnd);
}

void FPeoplePlanner::FillGaps(FFill& State, TArray<FWish>& Fixed)
{
	const int32 Person = State.Person;
	TArray<FPeopleEntry>& Plan = Plans[Person];
	const bool bSmall = State.Age < Settings->AloneFromAge;
	for (FWish& F : Fixed)
	{
		const FVector2D Next = PosOf(F.Place, F.Spot);
		while (F.From - State.Time - WayTo(State, Next, F.Place).Minutes >= Settings->ShortestGap)
		{
			if (!(bSmall ? AddFollow(State, Next, F.Place, F.From) : AddFree(State, Next, F.Place, F.From)))
			{
				break;
			}
		}

		const FWay There = WayTo(State, Next, F.Place);
		FPeopleEntry* Last = Plan.Num() > State.First && Plan.Last().Kind != EPeopleEntry::OnTheWay ? &Plan.Last() : nullptr;
		const int32 Need = State.Time + There.Minutes - F.From;
		if (Need > 0 && Last)
		{
			// leave the last place earlier to be in time
			const int32 Stay = Last->End - Last->Arrive;
			const bool bImportant = F.bMust || F.bSleep;
			const int32 Allowed = Last->bMust ? (F.bMust ? FMath::Min(LeaveDutyEarly, Stay / 2) : 0) : bImportant ? Stay - 10 : Stay / 2;
			const int32 Cut = FMath::Clamp(Need, 0, FMath::Max(0, Allowed));
			Shrink(Last->Spot, Last->Arrive, Person, Last->Arrive, Last->End - Cut);
			Last->End -= Cut;
			State.Time -= Cut;
		}

		int32 Arrive = FMath::Max(F.From, State.Time + There.Minutes);
		if (F.bSleep)
		{
			Arrive = FMath::Min(Arrive, F.To - 5);
		}
		else if (F.To - Arrive < FMath::Min(Settings->ShortestStay, F.To - F.From))
		{
			Shrink(F.Spot, F.From, Person, 0, 0);
			Miss(Person, F, Report.TooLate, TEXT("too late"));
			continue;
		}
		if (F.bMust)
		{
			++Report.Done;
			Report.Late += Arrive - F.From > LateMinutes;
		}

		// rather stay a little longer than stand around
		const int32 Idle = Arrive - There.Minutes - State.Time;
		if (Idle > 0 && Last && Last->Spot >= 0 && (Last->Place == Data->Persons[Person].Home || Idle <= LongestLinger)
			&& IsFree(Last->Spot, Last->End, Last->End + Idle, Person))
		{
			int32 From = Last->End, To = Last->End + Idle;
			if ((Last->bMust && IsStaff(Person, Last->Place)) || (TrimOpen(Last->Place, From, To, Last->bMust) && To - From == Idle))
			{
				Shrink(Last->Spot, Last->Arrive, Person, Last->Arrive, To);
				Last->End = To;
				State.Time = To;
			}
		}

		Shrink(F.Spot, F.From, Person, Arrive, F.To);
		FPeopleEntry Entry;
		Entry.Arrive = Arrive;
		Entry.End = F.To;
		Entry.Travel = There.Minutes;
		Entry.Way = There.Way;
		Entry.Activity = F.Activity;
		Entry.Place = F.Place;
		Entry.Spot = F.Spot;
		Entry.Pos = Next;
		Entry.Block = F.Block;
		Entry.bMust = F.bMust;
		Entry.Kind = F.bSleep ? EPeopleEntry::Sleep : EPeopleEntry::Block;
		AddEntry(State, Entry);
	}
}

void FPeoplePlanner::Fill(int32 Person)
{
	const FPeoplePerson& P = Data->Persons[Person];
	FFill State;
	State.Person = Person;
	State.Age = P.AgeOn(DayContext.Date);
	State.Time = WakeOf(Person, Today);
	State.Place = P.Home;
	State.Pos = PosOf(P.Home, P.Bed);
	State.First = Plans[Person].Num();
	for (int32 i = 0; i < PeopleWords::MaxNeeds; ++i)
	{
		State.Needs[i] = 0.7f * PeopleMath::Roll(Seed, StartNeeds, Today, P.Key, i);
	}
	State.Needs[PeopleWords::Rest] = 0.1f;
	FillGaps(State, Wishes[Person]);
	Wishes[Person].Empty();
	++Versions[Person];
}

bool FPeoplePlanner::IsInBadWeather(int32 Person, int32 Now, int32 Minutes) const
{
	for (int32 i = Find(Person, Now); i < Plans[Person].Num(); ++i)
	{
		const FPeopleEntry& E = Plans[Person][i];
		if (E.Arrive >= Now + Minutes)
		{
			break;
		}
		if (E.Activity >= 0 && Data->Activities[E.Activity].bOutdoor && !Data->Activities[E.Activity].bAnyWeather)
		{
			for (int32 Time = FMath::Max(Now, E.Arrive); Time < FMath::Min(E.End, Now + Minutes); Time += 60)
			{
				if (IsBadAt(Time))
				{
					return true;
				}
			}
		}
	}
	return false;
}

void FPeoplePlanner::Replan(int32 Person, int32 Now, const FVector2D& Pos)
{
	TArray<FPeopleEntry>& Plan = Plans[Person];
	const int32 First = Find(Person, Now);
	int32 Night = First;
	while (Night < Plan.Num() && Plan[Night].Kind != EPeopleEntry::Sleep)
	{
		++Night;
	}
	if (Night >= Plan.Num() || (Night == First && Now >= Plan[Night].Arrive))
	{
		return;
	}

	const FPeopleReport Before = Report;
	const TArray<FPeopleEntry> Rest(Plan.GetData() + Night + 1, Plan.Num() - Night - 1);
	const TArray<FPeopleEntry> Old(Plan.GetData() + First, Night + 1 - First);
	const bool bThere = Now >= Old[0].Arrive;

	FFill State;
	State.Person = Person;
	State.Age = Data->Persons[Person].AgeOn(PeopleCalendar::DateOf(Now / PerDay));
	State.Time = Now;
	State.Pos = Pos;
	State.Place = bThere ? Old[0].Place : INDEX_NONE;
	State.bVehicle = Old[0].Way == EPeopleWay::Drive || Old[0].Way == EPeopleWay::Cycle;
	State.bInRain = IsBadAt(Now) && !(bThere && Old[0].Spot >= 0 && Data->Spots[Old[0].Spot].bIndoor);
	for (int32 i = 0; i < PeopleWords::MaxNeeds; ++i)
	{
		State.Needs[i] = 0.7f * PeopleMath::Roll(Seed, StartNeeds, Now, Data->Persons[Person].Key, i);
	}
	for (int32 i = 0; i < First; ++i)
	{
		if (Plan[i].Activity >= 0 && Plan[i].Arrive / PerDay == Now / PerDay)
		{
			++State.Counts.FindOrAdd(Plan[i].Activity);
		}
	}

	Plan.SetNum(First);
	for (int32 i = 0; i < Old.Num(); ++i)
	{
		const bool bCurrent = i == 0 && bThere && Now > Old[0].Arrive;
		Shrink(Old[i].Spot, Old[i].Arrive, Person, Old[i].Arrive, bCurrent ? Now : Old[i].Arrive);
	}
	if (bThere && Now > Old[0].Arrive)
	{
		Plan.Add(Old[0]);
		Plan.Last().End = Now;
	}
	else
	{
		FPeopleEntry Here;
		Here.From = Here.Arrive = Here.End = Now;
		Here.Pos = Pos;
		Here.Kind = EPeopleEntry::OnTheWay;
		Plan.Add(Here);
	}
	State.First = Plan.Num();

	TArray<FWish> Fixed;
	for (const FPeopleEntry& E : Old)
	{
		if (E.Kind != EPeopleEntry::Block && E.Kind != EPeopleEntry::Sleep)
		{
			continue;
		}
		FWish W;
		W.Block = E.Block;
		W.Owner = Person;
		W.Activity = E.Activity;
		W.Place = E.Place;
		W.Spot = E.Spot;
		W.bMust = E.bMust;
		W.bSleep = E.Kind == EPeopleEntry::Sleep;
		W.From = FMath::Max(E.Arrive, Now);
		W.To = E.End;
		if (W.To <= W.From)
		{
			continue;
		}
		if (!W.bSleep)
		{
			if (!TrimWeather(W.Activity, W.From, W.To))
			{
				Report.BadWeather += W.bMust;
				continue;
			}
			W.Spot = IsFree(W.Spot, W.From, W.To, Person) ? W.Spot : FindSpot(Person, W.Place, W.Activity, W.From, W.To);
			if (W.Spot < 0)
			{
				Miss(Person, W, Report.NoSpot, TEXT("no free spot after a change"));
				continue;
			}
		}
		Claim(W.Spot, W.From, W.To, Person);
		Fixed.Add(W);
	}
	FillGaps(State, Fixed);
	Plan.Append(Rest);

	// the duties were already counted in the morning
	Report.Duties = Before.Duties;
	Report.Done = Before.Done;
	Report.Late = Before.Late;
	++Report.Replans;
	++Versions[Person];
}

void FPeoplePlanner::Forget(int32 Before)
{
	for (int32 i = 0; i < Plans.Num(); ++i)
	{
		// one more is kept: the way to the next entry begins there
		int32 Old = 0;
		while (Old + 1 < Plans[i].Num() && Plans[i][Old + 1].End <= Before)
		{
			++Old;
		}
		if (Old > 0)
		{
			Plans[i].RemoveAt(0, Old);
			++Versions[i];
		}
	}
	for (TArray<FUse>& Uses : Ledger)
	{
		int32 Old = 0;
		while (Old < Uses.Num() && Uses[Old].To <= Before)
		{
			++Old;
		}
		Uses.RemoveAt(0, Old, EAllowShrinking::No);
	}
}

int32 FPeoplePlanner::Find(int32 Person, double Now) const
{
	const TArray<FPeopleEntry>& Plan = Plans[Person];
	int32 i = 0;
	while (i < Plan.Num() && Plan[i].End <= Now)
	{
		++i;
	}
	return i;
}

FPeopleWhere FPeoplePlanner::Where(int32 Person, double Now, const IPeopleMovement& Movement) const
{
	const TArray<FPeopleEntry>& Plan = Plans[Person];
	FPeopleWhere Result;
	if (Plan.Num() == 0)
	{
		return Result;
	}
	const int32 i = Find(Person, Now);
	Result.Entry = i;
	if (i >= Plan.Num())
	{
		Result.Pos = Plan.Last().Pos;
		return Result;
	}
	const FPeopleEntry& E = Plan[i];
	const FPeopleEntry& Before = Plan[FMath::Max(0, i - 1)];
	if (Now >= E.Arrive || i == 0)
	{
		Result.Pos = E.Pos;
		Result.bIndoor = E.Spot >= 0 && Data->Spots[E.Spot].bIndoor;
	}
	else if (Now < E.Leave())
	{
		Result.Pos = Before.Pos;
		Result.bIndoor = Before.Spot >= 0 && Data->Spots[Before.Spot].bIndoor;
	}
	else
	{
		Result.Way = (Now - E.Leave()) / FMath::Max(1, E.Arrive - E.Leave());
		const FVector2D From = StartOf(Before);
		const FVector2D To = Data->EntranceOf(E.Place, E.Spot);
		const FPeopleRoute* Route = E.Way == EPeopleWay::Walk ? Routes.Find(From, To) : nullptr;
		if (Route && Route->Length > 0)
		{
			const FVector At = Route->At(Result.Way);
			Result.Pos = FVector2D(At);
			Result.Height = float(At.Z);
		}
		else
		{
			Result.Pos = Movement.OnTheWay(From, To, E.Way, Result.Way);
			Result.bGuessed = Movement.HasWays() && FVector2D::Distance(From, To) > ShortestWay;
		}
	}
	return Result;
}

FVector2D FPeoplePlanner::StartOf(const FPeopleEntry& Before) const
{
	return Before.Kind == EPeopleEntry::OnTheWay ? Before.Pos : Data->EntranceOf(Before.Place, Before.Spot);
}

bool FPeoplePlanner::FindWay(int32 Person, double Now, int32 Minutes, const IPeopleMovement& Movement)
{
	TArray<FPeopleEntry>& Plan = Plans[Person];
	for (int32 i = FMath::Max(1, Find(Person, Now)); i < Plan.Num() && Plan[i].Leave() < Now + Minutes; ++i)
	{
		FPeopleEntry& E = Plan[i];
		if (E.Way != EPeopleWay::Walk || Now >= E.Arrive)
		{
			continue;
		}
		const FVector2D From = StartOf(Plan[i - 1]);
		const FVector2D To = Data->EntranceOf(E.Place, E.Spot);
		if (FVector2D::Distance(From, To) <= ShortestWay)
		{
			continue;
		}
		const FPeopleRoute* Route = Routes.Find(From, To);
		const bool bSearched = !Route;
		if (bSearched)
		{
			Route = &Routes.Search(HeightAt(Plan[i - 1], From), HeightAt(E, To), Movement);
		}
		// who has left already keeps the time, so that nobody jumps
		if (!E.bMeasured && Route->Length > 0 && Now < E.Leave())
		{
			const FPeoplePerson& P = Data->Persons[Person];
			const float Speed = Settings->WalkSpeed * (P.AgeOn(PeopleCalendar::DateOf(int32(Now) / PerDay)) > 70 ? 0.8f : 1.f);
			const int32 Needs = FMath::CeilToInt32(Route->Length / 100 * WaitsAtRoads / Speed / 60 * ClockFactor);
			E.Travel = FMath::Clamp(Needs, 1, E.Arrive - FMath::FloorToInt32(Now));
		}
		E.bMeasured = true;
		if (bSearched)
		{
			return true;
		}
	}
	return false;
}

FVector FPeoplePlanner::HeightAt(const FPeopleEntry& Entry, const FVector2D& Pos) const
{
	float Height = 0;
	if (Data->Places.IsValidIndex(Entry.Place) && Data->Places[Entry.Place].Path.Num() > 0)
	{
		Height = Data->Places[Entry.Place].Path[0].Z;
	}
	else if (Data->Spots.IsValidIndex(Entry.Spot))
	{
		Height = Data->Spots[Entry.Spot].Height.Get(0);
	}
	return FVector(Pos, World->Ground(Pos, Height));
}

int32 FPeoplePlanner::FindSpot(int32 Person, int32 Place, int32 Activity, int32 From, int32 To) const
{
	const FPeoplePerson& P = Data->Persons[Person];
	if (Activity == Data->Sleep && Place == P.Home)
	{
		return P.Bed >= 0 && IsFree(P.Bed, From, To, Person) ? P.Bed : INDEX_NONE;
	}
	const FPeoplePlace& Target = Data->Places[Place];
	const FPeopleActivity& A = Data->Activities[Activity];
	if (!(Target.SpotKinds & A.SpotMask))
	{
		return INDEX_NONE;
	}
	// first the room that can be seen, what is behind the closed doors only when it is full
	for (const bool bHidden : { false, true })
	{
		for (const uint8 Kind : A.SpotKinds)
		{
			if (!(Target.SpotKinds & (1u << Kind)))
			{
				continue;
			}
			int32 Best = INDEX_NONE;
			float BestScore = -MAX_flt;
			for (int32 s = Target.FirstSpot; s < Target.FirstSpot + Target.NumSpots; ++s)
			{
				const FPeopleSpot& Spot = Data->Spots[s];
				if (Spot.Kind != Kind || (Spot.bHidden && !Target.bClosed) != bHidden || !IsFree(s, From, To, Person))
				{
					continue;
				}
				// everybody has a usual seat, but sits down with people they know
				float Score = 0.2f * PeopleMath::Roll(Seed, Seat, P.Key, s);
				if (Spot.Group >= 0)
				{
					for (const int32 Mate : Data->Groups[Spot.Group])
					{
						for (const FUse& Use : Ledger[Mate])
						{
							if (Use.From < To && Use.To > From && Use.Person != Person)
							{
								const FPeopleRelation* Relation = P.RelationTo(Use.Person);
								Score += Relation ? 0.3f + Relation->Closeness : P.Traits[PeopleWords::Sociable] - 0.7f;
							}
						}
					}
				}
				if (Score > BestScore)
				{
					Best = s;
					BestScore = Score;
				}
			}
			if (Best >= 0)
			{
				return Best;
			}
		}
	}
	return INDEX_NONE;
}

bool FPeoplePlanner::IsFree(int32 Spot, int32 From, int32 To, int32 Person) const
{
	if (Spot < 0)
	{
		return false;
	}
	for (const FUse& Use : Ledger[Spot])
	{
		if (Use.From < To && Use.To > From && Use.Person != Person)
		{
			return false;
		}
	}
	return true;
}

void FPeoplePlanner::Claim(int32 Spot, int32 From, int32 To, int32 Person)
{
	if (Spot < 0)
	{
		return;
	}
	TArray<FUse>& Uses = Ledger[Spot];
	int32 At = Uses.Num();
	while (At > 0 && Uses[At - 1].From > From)
	{
		--At;
	}
	Uses.Insert({ From, To, Person }, At);
}

void FPeoplePlanner::Shrink(int32 Spot, int32 From, int32 Person, int32 NewFrom, int32 NewTo)
{
	if (Spot < 0)
	{
		return;
	}
	TArray<FUse>& Uses = Ledger[Spot];
	const int32 At = Uses.IndexOfByPredicate([From, Person](const FUse& Use) { return Use.From == From && Use.Person == Person; });
	if (!ensureMsgf(At >= 0, TEXT("%s has no reservation there"), *Data->Persons[Person].Id.ToString()))
	{
		return;
	}
	Uses.RemoveAt(At, 1, EAllowShrinking::No);
	if (NewTo > NewFrom)
	{
		Claim(Spot, NewFrom, NewTo, Person);
	}
}

int32 FPeoplePlanner::CountDoubleUse() const
{
	int32 Count = 0;
	for (const TArray<FUse>& Uses : Ledger)
	{
		for (int32 a = 0; a < Uses.Num(); ++a)
		{
			for (int32 b = a + 1; b < Uses.Num(); ++b)
			{
				Count += Uses[a].From < Uses[b].To && Uses[b].From < Uses[a].To;
			}
		}
	}
	return Count;
}

uint32 FPeoplePlanner::Fingerprint() const
{
	uint32 Hash = Seed;
	for (int32 i = 0; i < Plans.Num(); ++i)
	{
		for (const FPeopleEntry& E : Plans[i])
		{
			for (const int32 Part : { i, E.Arrive, E.End, E.Activity, E.Spot })
			{
				Hash = PeopleMath::Mix(Hash, Part);
			}
		}
	}
	return Hash;
}
