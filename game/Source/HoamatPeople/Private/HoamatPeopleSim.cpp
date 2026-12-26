#include "HoamatPeopleSim.h"

#include "Algo/Reverse.h"
#include "HoamatPeopleMath.h"
#include "HoamatPeopleSettings.h"

namespace
{
	constexpr int32 PerDay = PeopleCalendar::MinutesPerDay;
	/** The next day is planned from this hour on */
	constexpr int32 PlanningHour = 20;
	constexpr float CheckEverySeconds = 0.5f;
	constexpr float GraceSeconds = 1.5f;
	/** The clock jumped if it moved more than this between two frames */
	constexpr double JumpMinutes = 30;
	/** Further away from the path of a place in metres, nobody goes back to it */
	constexpr float OwnGround = 30;
	constexpr int32 ReplansPerFrame = 2;
	constexpr int32 RainOutlook = 180;
	/** Rain that falls now is expected to last this long, and persons about to go out are asked again and again */
	constexpr int32 RainLasts = 45;
	constexpr int32 RainSoon = 15;
	constexpr int32 RainCheckEvery = 5;
	constexpr int32 KeepMinutes = 180;
	constexpr float StuckSeconds = 20;
	constexpr float TurnSpeed = 360;
	constexpr float M = 100;

	FVector2D Flat(const FVector& V) { return FVector2D(V.X, V.Y); }
}

void FPeopleSim::Init(const FPeopleData& InData, const UHoamatPeopleSettings& InSettings, IPeopleWorld& InWorld, IPeopleMovement& InMovement, IPeopleBodies& InBodies, uint32 InSeed)
{
	Data = &InData;
	Settings = &InSettings;
	World = &InWorld;
	Movement = &InMovement;
	Bodies = &InBodies;
	Seed = InSeed;
	Random.Initialize(Seed);
	Mind.Reset(InData);
	Planner.Init(InData, InSettings, InWorld, InSeed);
	Stats = FPeopleStats();
	Stats.Known = InData.Persons.Num();
	Live.Reset();
	LiveIndex.Init(INDEX_NONE, InData.Persons.Num());
	Occupant.Init(INDEX_NONE, InData.Spots.Num());
	PlanVersion.Init(0, InData.Persons.Num());
	GreetedAt.Init(-1e9, InData.Persons.Num());
	RecklessAt.Init(-1e9, InData.Persons.Num());
	RemarksByEvent.Reset();
	for (int32 i = 0; i < InData.Remarks.Num(); ++i)
	{
		RemarksByEvent.FindOrAdd(InData.Remarks[i].Event).Add(i);
	}
	Resync();
}

void FPeopleSim::Connect(IPeopleWorld& InWorld, IPeopleMovement& InMovement, IPeopleBodies& InBodies)
{
	EndTalk();
	Grace = GraceSeconds;
	while (Live.Num() > 0)
	{
		Vanish(Live.Num() - 1);
	}
	World = &InWorld;
	Movement = &InMovement;
	Bodies = &InBodies;
	Planner.Init(*Data, *Settings, InWorld, Seed);
	Resync();
}

void FPeopleSim::Resync()
{
	EndTalk();
	Grace = GraceSeconds;
	while (Live.Num() > 0)
	{
		Vanish(Live.Num() - 1);
	}
	Hiding.Reset();
	ReplanQueue.Reset();
	Cooldowns.Reset();
	Now = World->Now();
	LastNow = Now;
	const int32 Day = FMath::FloorToInt32(Now / PerDay);
	// the day before too: after midnight some are still out
	Planner.Start(Day - 1);
	Planner.BeginDay(Day - 1);
	Dangers.Reset();
	bStarting = true;
	if (FrameLimit <= 0)
	{
		ContinueStart();
	}
}

void FPeopleSim::ContinueStart()
{
	const double End = FPlatformTime::Seconds() + FrameLimit / 1000;
	const int32 Day = FMath::FloorToInt32(Now / PerDay);
	while (Planner.IsPlanning() || Planner.PlannedDay() < Day)
	{
		if (!Planner.IsPlanning())
		{
			Planner.BeginDay(Planner.PlannedDay() + 1);
		}
		Planner.Step();
		if (FrameLimit > 0 && FPlatformTime::Seconds() > End)
		{
			return;
		}
	}
	bStarting = false;
	Planner.Forget(int32(Now) - KeepMinutes);
	WeatherHour = INDEX_NONE;
	bWasBad = World->WeatherAt(int32(Now)).IsBad();
	NextRainCheck = 0;
	Grace = GraceSeconds;
	CheckRest = Data->Persons.Num();
}

bool FPeopleSim::CanBeMet(int32 Person) const
{
	if (bStarting || Data->Persons[Person].Home < 0 || Hiding.Contains(Person))
	{
		return false;
	}
	const TArray<FPeopleEntry>& Entries = Planner.Entries(Person);
	const FPeopleWhere Where = Planner.Where(Person, Now, *Movement);
	if (!Entries.IsValidIndex(Where.Entry))
	{
		return false;
	}
	const FPeopleEntry& E = Entries[Where.Entry];
	return Where.Way >= 0 || (E.Activity != Data->Sleep && (E.Spot < 0 || !Data->Spots[E.Spot].bHidden));
}

void FPeopleSim::PlanAhead()
{
	const int32 Day = FMath::FloorToInt32(Now / PerDay);
	const int32 Minute = int32(Now) % PerDay;
	if (Planner.IsPlanning())
	{
		const bool bHurry = Planner.PlannedDay() < Day || Minute >= PerDay - 5;
		for (int32 i = 0; (bHurry || i < Settings->PlanningStepsPerFrame) && Planner.Step(); ++i)
		{
		}
	}
	else if (Minute >= PlanningHour * 60 && Planner.PlannedDay() <= Day)
	{
		Planner.BeginDay(Day + 1);
	}
	if (Planner.PlannedDay() < Day && !Planner.IsPlanning())
	{
		Planner.PlanDay(Planner.PlannedDay() + 1);
	}
}

void FPeopleSim::WatchWeather()
{
	const int32 Hour = FMath::FloorToInt32(Now / 60);
	const bool bBad = World->WeatherAt(int32(Now)).IsBad();
	Planner.ExpectBadUntil(bBad ? int32(Now) + RainLasts : 0);
	const bool bNews = (bBad && !bWasBad) || Hour != WeatherHour;
	if (bNews || (bBad && Now >= NextRainCheck))
	{
		WeatherHour = Hour;
		NextRainCheck = Now + RainCheckEvery;
		for (int32 i = 0; i < Data->Persons.Num(); ++i)
		{
			if (Planner.IsInBadWeather(i, int32(Now), bNews ? RainOutlook : RainSoon))
			{
				ReplanQueue.AddUnique(i);
			}
		}
	}
	bWasBad = bBad;

	// not while tomorrow is planned, so that the result does not depend on the frame rate
	for (int32 i = 0; i < ReplansPerFrame && ReplanQueue.Num() > 0 && !Planner.IsPlanning(); ++i)
	{
		const int32 Person = ReplanQueue[0];
		ReplanQueue.RemoveAt(0, 1, EAllowShrinking::No);
		Planner.Replan(Person, int32(Now), Flat(PositionOf(Person)));
		if (FLive* L = FindLive(Person))
		{
			L->ThinkIn = 0;
			if (bBad && L->bNear)
			{
				Remark(Person, TEXT("rain"));
			}
		}
	}
}

void FPeopleSim::Tick(float Seconds, const FPeopleView& InView)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPeopleSim::Tick);
	const double Start = FPlatformTime::Seconds();
	View = InView;
	Now = World->Now();
	if (Now < LastNow - 1 || Now > LastNow + JumpMinutes)
	{
		Resync();
	}
	if (bStarting)
	{
		ContinueStart();
		Stats.Milliseconds = (FPlatformTime::Seconds() - Start) * 1000;
		Stats.LongestMilliseconds = FMath::Max(Stats.LongestMilliseconds, Stats.Milliseconds);
		return;
	}
	if (FMath::FloorToInt32(Now / PerDay) != FMath::FloorToInt32(LastNow / PerDay))
	{
		Mind.NextDay(int32(Now));
		Cooldowns.Reset();
	}
	if (FMath::FloorToInt32(Now / 60) != FMath::FloorToInt32(LastNow / 60) && !Planner.IsPlanning())
	{
		Planner.Forget(int32(Now) - KeepMinutes);
	}
	LastNow = Now;
	PlanAhead();
	WatchWeather();

	Grace -= Seconds;
	for (auto It = Hiding.CreateIterator(); It; ++It)
	{
		if ((It->Value -= Seconds) <= 0)
		{
			It.RemoveCurrent();
		}
	}
	for (int32 i = Dangers.Num() - 1; i >= 0; --i)
	{
		if ((Dangers[i].Value -= Seconds) <= 0)
		{
			Dangers.RemoveAtSwap(i);
		}
	}
	if (View.bInVehicle)
	{
		Vehicles.Add({ View.Player, View.Velocity, true });
	}
	Movement->Tick(Seconds);

	Stats.Near = 0;
	for (int32 i = 0; i < Live.Num(); ++i)
	{
		FLive& L = Live[i];
		L.bNear = FVector::DistSquared(L.Pos, View.Player) < FMath::Square(Settings->NearDistance * M);
		Stats.Near += L.bNear;
		L.SilentFor -= Seconds;
		if (L.LookLeft > 0 && (L.LookLeft -= Seconds) <= 0)
		{
			Bodies->LookAt(L.Person, nullptr);
		}
		if (L.React.Kind != EHoamatReaction::None)
		{
			UpdateReaction(L, Seconds);
		}
		if ((L.ThinkIn -= Seconds) <= 0)
		{
			// those further away think less often
			L.ThinkIn = Settings->ThinkInterval * (L.bNear ? 1 : 4);
			Think(L);
		}
		if (L.bNear)
		{
			Chat(L, Seconds);
		}
		Move(L, Seconds);
		WatchStuck(L, Seconds);
		Bodies->Place(L.Person, L.Pos, L.Yaw, L.Speed, L.bInVehicle, L.bNear);
	}
	Vehicles.Reset();
	CheckLevels(Seconds);
	const double Drawing = FPlatformTime::Seconds();
	Bodies->EndFrame();
	Stats.BodiesMilliseconds = (FPlatformTime::Seconds() - Drawing) * 1000;

	if (Talking.IsOpen())
	{
		const FLive* L = FindLive(Talking.Person);
		if (!L || L->React.Kind != EHoamatReaction::Talk)
		{
			EndTalk();
		}
		else if (FVector::Dist(L->Pos, View.Player) > Settings->TalkBreakDistance * M)
		{
			const int32 Person = Talking.Person;
			EndTalk();
			Remark(Person, TEXT("lost_patience"));
		}
	}

	Stats.Bodies = Live.Num();
	Stats.MostBodies = FMath::Max(Stats.MostBodies, Stats.Bodies);
	Stats.Milliseconds = (FPlatformTime::Seconds() - Start) * 1000;
	Stats.LongestMilliseconds = FMath::Max(Stats.LongestMilliseconds, Stats.Milliseconds);
}

// --- levels of detail

bool FPeopleSim::IsSeen(const FVector2D& Pos) const
{
	const FVector2D To = Pos - Flat(View.Eye);
	const FVector2D Direction = Flat(View.Direction).GetSafeNormal();
	return To.SizeSquared() < FMath::Square(Settings->AppearDistance * M) && (To.GetSafeNormal() | Direction) > View.Cosine;
}

void FPeopleSim::CheckLevels(float Seconds)
{
	const int32 Count = Data->Persons.Num();
	CheckRest += Count * Seconds / CheckEverySeconds;
	const int32 Checks = FMath::Min(Count, int32(CheckRest));
	CheckRest -= int32(CheckRest);
	const double End = FPlatformTime::Seconds() + FrameLimit / 2000;
	for (int32 i = 0; i < Checks; ++i)
	{
		if (FrameLimit > 0 && FPlatformTime::Seconds() > End)
		{
			// new bodies are expensive, the rest comes in the next frame
			CheckRest = FMath::Min(float(Count), CheckRest + Checks - i);
			break;
		}
		Checked = (Checked + 1) % Count;
		if (LiveIndex[Checked] < 0)
		{
			TryAppear(Checked);
			continue;
		}
		const FLive& L = Live[LiveIndex[Checked]];
		const float Distance = FVector2D::Distance(Flat(L.Pos), Flat(View.Player));
		const bool bInside = L.Doing == EDoing::AtSpot && Data->Spots[L.Spot].bIndoor;
		// indoors nobody sees it; the walls are the reason why the distance is short
		const bool bBehindDoor = bInside && Data->Spots[L.Spot].bHidden && L.React.Kind == EHoamatReaction::None;
		if (Hiding.Contains(L.Person) || bBehindDoor || (L.React.Kind != EHoamatReaction::Talk
			&& (Distance > Settings->VanishDistance * M || (bInside && L.React.Kind == EHoamatReaction::None && Distance > (Settings->IndoorDistance + 10) * M))))
		{
			Vanish(LiveIndex[Checked]);
		}
	}
}

void FPeopleSim::TryAppear(int32 Person)
{
	if (Data->Persons[Person].Home < 0 || Hiding.Contains(Person))
	{
		return;
	}
	const FPeopleWhere Where = Planner.Where(Person, Now, *Movement);
	const float Distance = FVector2D::Distance(Where.Pos, Flat(View.Player));
	if (Distance > (Where.bIndoor ? Settings->IndoorDistance : Settings->AppearDistance) * M)
	{
		return;
	}
	if (bOnlyAwaited && (!Offers || !Offers->IsAwaited(Data->Persons[Person].Id)))
	{
		return;
	}
	const TArray<FPeopleEntry>& Entries = Planner.Entries(Person);
	const FPeopleEntry* E = Entries.IsValidIndex(Where.Entry) ? &Entries[Where.Entry] : nullptr;
	const FPeopleEntry* Before = Entries.IsValidIndex(Where.Entry - 1) ? &Entries[Where.Entry - 1] : nullptr;
	if (!E || (E->Spot >= 0 && Data->Spots[E->Spot].bHidden && Now >= E->Arrive && Now < E->End))
	{
		return;
	}
	if (Dangers.Num() > 0 && !CanBeHurt(Person) && DangerNear(FVector(Where.Pos, 0)))
	{
		return;
	}
	const bool bSeen = IsSeen(Where.Pos);
	bool bFromDoor = false;
	if (!Where.bIndoor && Grace <= 0)
	{
		// coming out of a door is not appearing
		bFromDoor = Where.Way >= 0 && Before && Before->Spot >= 0 && Data->Spots[Before->Spot].bIndoor
			&& FVector2D::Distance(Where.Pos, Data->EntranceOf(Before->Place, Before->Spot)) < (Data->Places[Before->Place].Path.Num() > 0 ? 25 * M : Data->Places[Before->Place].Radius + 5 * M);
		const bool bFar = Distance > 0.85f * Settings->AppearDistance * M;
		if (!bFromDoor && !bFar && (bSeen || Distance < Settings->HiddenAppearDistance * M))
		{
			++Stats.HeldBack;
			return;
		}
	}
	if (Live.Num() >= Settings->MostBodies)
	{
		// the furthest one out of sight makes room
		int32 Furthest = INDEX_NONE;
		float Most = Distance + 10 * M;
		for (int32 i = 0; i < Live.Num(); ++i)
		{
			const float Other = FVector2D::Distance(Flat(Live[i].Pos), Flat(View.Player));
			if (Other > Most && !IsSeen(Flat(Live[i].Pos)) && Live[i].React.Kind == EHoamatReaction::None)
			{
				Most = Other;
				Furthest = i;
			}
		}
		if (Furthest < 0)
		{
			return;
		}
		Vanish(Furthest);
	}

	FLive L;
	L.Person = Person;
	L.Age = Data->Persons[Person].AgeOn(PeopleCalendar::DateOf(int32(Now) / PerDay));
	const TArray<FVector>* Path = bFromDoor ? &Data->Places[Before->Place].Path : nullptr;
	const FVector2D At = Path && Path->Num() > 0 ? FVector2D(Path->Last()) : Where.Pos;
	L.Pos = FVector(At, World->Ground(At, Path && Path->Num() > 0 ? Path->Last().Z : View.Player.Z));
	L.Ground = Path && Path->Num() > 0 ? Before->Place : INDEX_NONE;
	L.LastPos = L.Pos;
	L.ChatIn = Random.FRandRange(2, 10);
	L.ThinkIn = Random.FRandRange(0, Settings->ThinkInterval);
	LiveIndex[Person] = Live.Num();
	Live.Add(L);
	++Stats.Appeared;

	FLive& New = Live.Last();
	Bodies->Show(Person, Data->Persons[Person], New.Pos, New.Yaw);
	if (Now >= E->Arrive && E->Spot >= 0)
	{
		New.Spot = E->Spot;
		New.Place = E->Place;
		New.Activity = E->Activity;
		New.StayUntil = E->End;
		Arrive(New);
	}
	else if (Now >= E->Leave())
	{
		GoTo(New, *E);
	}
	else
	{
		New.Place = Before ? Before->Place : INDEX_NONE;
		StandAside(New);
	}
}

void FPeopleSim::Vanish(int32 Index)
{
	FLive& L = Live[Index];
	if (Talking.Person == L.Person)
	{
		EndTalk();
	}
	const bool bInside = L.Doing == EDoing::AtSpot && Data->Spots[L.Spot].bIndoor;
	Stats.SeenPops += !bInside && Grace <= 0 && LastNow == Now && !Hiding.Contains(L.Person) && IsSeen(Flat(L.Pos));
	LeaveSpot(L);
	Movement->Cancel(L.Person);
	Bodies->Hide(L.Person);
	LiveIndex[L.Person] = INDEX_NONE;
	Live.RemoveAtSwap(Index, 1, EAllowShrinking::No);
	if (Live.IsValidIndex(Index))
	{
		LiveIndex[Live[Index].Person] = Index;
	}
}

// --- following the plan

void FPeopleSim::SetGesture(FLive& L, FName Name, FName Prop)
{
	Name = Name.IsNone() ? FName(TEXT("idle")) : Name;
	L.Gesture = Name;
	Bodies->Seat(L.Person, L.Doing == EDoing::AtSpot ? Data->Spots[L.Spot].Seat : 0);
	Bodies->Gesture(L.Person, Name, Prop, L.Doing == EDoing::AtSpot ? PeopleWords::SpotWord(Data->Spots[L.Spot].Kind) : FName());
}

void FPeopleSim::ShowActivity(FLive& L)
{
	if (L.Doing == EDoing::AtSpot && L.Activity >= 0)
	{
		SetGesture(L, Data->Activities[L.Activity].Gesture, Data->Activities[L.Activity].Prop);
	}
	else
	{
		SetGesture(L, L.Doing == EDoing::Going && World->WeatherAt(int32(Now)).IsBad() ? TEXT("umbrella") : TEXT("idle"));
	}
}

void FPeopleSim::LeaveSpot(FLive& L)
{
	if (L.Doing == EDoing::AtSpot && Occupant[L.Spot] == L.Person)
	{
		Occupant[L.Spot] = INDEX_NONE;
	}
	L.Doing = EDoing::Loose;
	L.Activity = INDEX_NONE;
}

void FPeopleSim::Walk(FLive& L, const FVector& Goal, float Speed)
{
	L.Goal = Goal;
	L.LocalSpeed = Speed;
	L.bLocal = true;
	L.bGoalInside = false;
	L.Steps.Reset();
	L.Trip.Reset();
}

FVector FPeopleSim::PointOf(int32 Spot, float Near) const
{
	const FPeopleSpot& S = Data->Spots[Spot];
	// indoors, too: the ground is there even while the house is missing
	return FVector(S.Pos, World->Ground(S.Pos, S.Height.Get(Near)));
}

void FPeopleSim::StepsIn(int32 Spot, bool bFromDoor, TArray<FStep>& Out) const
{
	const FPeopleSpot& S = Data->Spots[Spot];
	const TArray<FVector>& Path = Data->Places[S.Place].Path;
	for (int32 i = bFromDoor ? Path.Num() - 1 : 0; i < Path.Num(); ++i)
	{
		Out.Add({ Path[i], false });
	}
	const float Height = S.Height.Get(Path.Num() > 0 ? Path.Last().Z : 0);
	for (const FVector2D& Corner : S.Via)
	{
		Out.Add({ FVector(Corner, World->Ground(Corner, Height)), S.bIndoor });
	}
	Out.Add({ PointOf(Spot, Height), S.bIndoor });
}

void FPeopleSim::StepsOut(const FLive& L, TArray<FStep>& Out) const
{
	if (L.Ground < 0)
	{
		return;
	}
	const TArray<FVector>& Path = Data->Places[L.Ground].Path;
	int32 From = Path.Num() - 1;
	if (L.Doing == EDoing::AtSpot)
	{
		const FPeopleSpot& S = Data->Spots[L.Spot];
		for (int32 i = S.Via.Num() - 1; i >= 0; --i)
		{
			Out.Add({ FVector(S.Via[i], L.Pos.Z), S.bIndoor });
		}
		if (S.bIndoor && Path.Num() > 0)
		{
			Out.Add({ Path.Last(), true });
			--From;
		}
	}
	else
	{
		// disturbed on the way: go on from the nearest corner
		double Best = MAX_dbl;
		for (int32 i = 0; i < Path.Num(); ++i)
		{
			const double Distance = FVector2D::DistSquared(FVector2D(Path[i]), FVector2D(L.Pos));
			if (Distance < Best)
			{
				Best = Distance;
				From = i;
			}
		}
	}
	for (int32 i = From; i >= 0; --i)
	{
		Out.Add({ Path[i], false });
	}
}

void FPeopleSim::NextStep(FLive& L)
{
	const FStep Step = L.Steps.Pop(EAllowShrinking::No);
	L.Goal = Step.At;
	L.bGoalInside = Step.bInside;
	L.LocalSpeed = Settings->WalkSpeed * (L.Age > 70 ? 0.8f : 1.f) * M;
	L.bLocal = true;
}

void FPeopleSim::StandAside(FLive& L)
{
	LeaveSpot(L);
	L.Doing = EDoing::Waiting;
	// everybody another way, so that they do not stand inside each other
	const float Angle = 2 * UE_PI * PeopleMath::Roll(Seed, Data->Persons[L.Person].Key);
	Walk(L, L.Pos + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * 1.5f * M, Settings->WalkSpeed * M * 0.6f);
	ShowActivity(L);
}

void FPeopleSim::GoTo(FLive& L, const FPeopleEntry& Entry)
{
	if (Entry.Spot < 0)
	{
		LeaveSpot(L);
		return;
	}
	if (L.Ground >= 0 && L.Doing != EDoing::AtSpot)
	{
		const TArray<FVector>& Old = Data->Places[L.Ground].Path;
		const bool bStillThere = Old.ContainsByPredicate([&L](const FVector& Corner) { return FVector2D::Distance(FVector2D(Corner), FVector2D(L.Pos)) < OwnGround * M; });
		L.Ground = bStillThere ? L.Ground : INDEX_NONE;
	}
	TArray<FStep> Steps;
	const TArray<FVector>& Path = Data->Places[Entry.Place].Path;
	const bool bSamePlace = L.Ground == Entry.Place;
	const bool bWasInside = L.Doing == EDoing::AtSpot && Data->Spots[L.Spot].bIndoor;
	if (bSamePlace && bWasInside && Data->Spots[Entry.Spot].bIndoor)
	{
		Steps.Add({ PointOf(Entry.Spot, L.Pos.Z), true });
	}
	else
	{
		StepsOut(L, Steps);
		if (bSamePlace && Path.Num() > 0)
		{
			// only as far as the door
			const int32 Door = Steps.IndexOfByPredicate([&Path](const FStep& Step) { return Step.At == Path.Last(); });
			Steps.SetNum(FMath::Max(0, Door));
			StepsIn(Entry.Spot, true, Steps);
		}
	}
	Movement->Cancel(L.Person);
	LeaveSpot(L);
	L.Doing = EDoing::Going;
	L.Spot = Entry.Spot;
	L.Place = Entry.Place;
	L.Activity = Entry.Activity;
	L.StayUntil = Entry.End;
	L.StuckFor = 0;
	L.bLocal = false;
	L.Trip.Reset();
	const bool bAtOnce = Steps.Num() == 0;
	if (!bSamePlace || Path.Num() == 0)
	{
		FPeopleTrip Trip;
		Trip.Person = L.Person;
		Trip.From = bAtOnce ? L.Pos : Steps.Last().At;
		Trip.To = Path.Num() > 0 ? Path[0] : PointOf(Entry.Spot, L.Pos.Z);
		const float Metres = FVector::Dist(Trip.From, Trip.To) / M;
		// after a detour on foot nobody has the car at hand
		Trip.Way = Metres < 100 ? EPeopleWay::Walk : Entry.Way;
		Trip.WalkSpeed = Settings->WalkSpeed * (L.Age > 70 ? 0.8f : 1.f);
		Trip.Vehicle = Data->Persons[L.Person].Vehicle;
		// the steps before and after the trip take their time, too
		float Local = 0;
		FVector Last = L.Pos;
		for (const FStep& Step : Steps)
		{
			Local += FVector::Dist2D(Last, Step.At);
			Last = Step.At;
		}
		for (int32 i = 1; i < Path.Num(); ++i)
		{
			Local += FVector::Dist2D(Path[i - 1], Path[i]);
		}
		Trip.ArriveIn = FMath::Max(0., (Entry.Arrive - Now) * 60 / FMath::Max(0.01f, World->ClockSpeed()) - Local / (Trip.WalkSpeed * M));
		if (Metres >= 8)
		{
			L.Trip = Trip;
		}
		else
		{
			StepsIn(Entry.Spot, false, Steps);
		}
	}
	Algo::Reverse(Steps);
	L.Steps = MoveTemp(Steps);
	if (L.Steps.Num() > 0)
	{
		NextStep(L);
	}
	else
	{
		Depart(L);
	}
	ShowActivity(L);
}

void FPeopleSim::Depart(FLive& L)
{
	const FPeopleTrip Trip = *L.Trip;
	L.Trip.Reset();
	L.Ground = INDEX_NONE;
	L.bLocal = false;
	L.Goal = Trip.To;
	if (!Movement->Start(Trip))
	{
		GoIn(L);
	}
}

void FPeopleSim::GoIn(FLive& L)
{
	L.Steps.Reset();
	L.Ground = L.Place;
	StepsIn(L.Spot, false, L.Steps);
	Algo::Reverse(L.Steps);
	NextStep(L);
}

void FPeopleSim::Arrive(FLive& L)
{
	Movement->Cancel(L.Person);
	L.bLocal = false;
	L.bInVehicle = false;
	L.Speed = 0;
	if (L.Spot < 0)
	{
		L.Doing = EDoing::Loose;
		return;
	}
	if (Occupant[L.Spot] >= 0 && Occupant[L.Spot] != L.Person)
	{
		// the one before is still getting up
		++Stats.SpotTaken;
		L.Doing = EDoing::Loose;
		L.ThinkIn = 2;
		return;
	}
	const FPeopleSpot& Spot = Data->Spots[L.Spot];
	Occupant[L.Spot] = L.Person;
	L.Doing = EDoing::AtSpot;
	L.Ground = Spot.Place;
	L.Steps.Reset();
	L.Trip.Reset();
	L.Tries = 0;
	L.Pos = PointOf(L.Spot, L.Pos.Z);
	L.Yaw = Spot.Yaw;
	ShowActivity(L);
}

void FPeopleSim::Think(FLive& L)
{
	if (Dangers.Num() > 0 && IsChild(L) && L.React.Kind != EHoamatReaction::Flee)
	{
		if (const FVector* At = DangerNear(L.Pos))
		{
			// also those who only come along now
			Flee(L, FVector(*At), false);
		}
	}
	if (L.bNear)
	{
		SenseVehicles(L);
		Sense(L);
	}
	if (L.React.Kind == EHoamatReaction::None || L.React.Kind == EHoamatReaction::Look || L.React.Kind == EHoamatReaction::Greet)
	{
		Follow(L);
	}
}

void FPeopleSim::Follow(FLive& L)
{
	const TArray<FPeopleEntry>& Entries = Planner.Entries(L.Person);
	const int32 Index = Planner.Find(L.Person, Now);
	if (!Entries.IsValidIndex(Index))
	{
		return;
	}
	const FPeopleEntry& E = Entries[Index];
	if (E.Spot < 0)
	{
		return;
	}
	if (L.Doing == EDoing::AtSpot && L.Spot == E.Spot && Now >= E.Leave())
	{
		// also when one thing follows the other on the same chair
		if (L.Activity != E.Activity)
		{
			L.Activity = E.Activity;
			ShowActivity(L);
		}
		L.StayUntil = E.End;
		return;
	}
	if (L.Doing == EDoing::AtSpot && Now < L.StayUntil && Planner.Version(L.Person) == PlanVersion[L.Person])
	{
		return;
	}
	PlanVersion[L.Person] = Planner.Version(L.Person);
	if (Now < E.Leave())
	{
		if (L.Doing != EDoing::Waiting)
		{
			StandAside(L);
		}
		return;
	}
	if (L.Doing != EDoing::Going || L.Spot != E.Spot || L.StayUntil != E.End)
	{
		GoTo(L, E);
	}
}

void FPeopleSim::Move(FLive& L, float Seconds)
{
	if (L.bLocal)
	{
		const FVector2D To = Flat(L.Goal) - Flat(L.Pos);
		const float Distance = To.Size();
		const float Step = L.LocalSpeed * Seconds;
		if (Distance <= FMath::Max(Step, 5.f))
		{
			L.Pos = FVector(Flat(L.Goal), L.bGoalInside ? L.Goal.Z : L.Pos.Z);
			if (L.Doing == EDoing::Going && L.Steps.Num() > 0)
			{
				NextStep(L);
				return;
			}
			L.bLocal = false;
			L.Speed = 0;
			if (L.Doing == EDoing::Going && L.Trip)
			{
				Depart(L);
			}
			else if (L.Doing == EDoing::Going && L.React.Kind == EHoamatReaction::None)
			{
				Arrive(L);
			}
			return;
		}
		const FVector2D New = Flat(L.Pos) + To / Distance * Step;
		// the height follows a little later than the ground, one search per thought is enough
		const float Z = L.bGoalInside ? FMath::Lerp(L.Pos.Z, L.Goal.Z, Step / Distance)
			: L.bNear || L.ThinkIn <= Seconds ? World->Ground(New, L.Pos.Z) : L.Pos.Z;
		L.Pos = FVector(New, Z);
		L.Speed = L.LocalSpeed;
		const float Turn = FMath::FindDeltaAngleDegrees(L.Yaw, float(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X))));
		L.Yaw = FRotator::NormalizeAxis(L.Yaw + FMath::Clamp(Turn, -TurnSpeed * Seconds, TurnSpeed * Seconds));
		return;
	}
	if (L.Doing != EDoing::Going || L.React.Kind > EHoamatReaction::Greet)
	{
		L.Speed = 0;
		return;
	}
	const FPeopleMove Trip = Movement->Get(L.Person);
	switch (Trip.State)
	{
	case EPeopleMove::Waiting:
	case EPeopleMove::Moving:
	case EPeopleMove::Blocked:
		L.Pos = Trip.Position;
		L.Yaw = Trip.Yaw;
		L.Speed = Trip.Speed;
		L.bInVehicle = Trip.bInVehicle;
		break;
	case EPeopleMove::Arrived:
		L.Pos = Trip.Position;
		L.bInVehicle = false;
		Movement->Cancel(L.Person);
		GoIn(L);
		break;
	default:
		// interrupted or no way: straight on
		L.bInVehicle = false;
		GoIn(L);
	}
}

void FPeopleSim::WatchStuck(FLive& L, float Seconds)
{
	if (L.Doing != EDoing::Going || L.React.Kind != EHoamatReaction::None)
	{
		L.StuckFor = 0;
		return;
	}
	if (FVector::DistSquared(L.Pos, L.LastPos) > FMath::Square(0.3f * M))
	{
		L.LastPos = L.Pos;
		L.StuckFor = 0;
		return;
	}
	if (!L.bLocal && Movement->Get(L.Person).State == EPeopleMove::Waiting)
	{
		return;
	}
	if ((L.StuckFor += Seconds) < StuckSeconds)
	{
		return;
	}
	L.StuckFor = 0;
	++Stats.Retries;
	if (++L.Tries == 1)
	{
		// ask for the way again
		L.Doing = EDoing::Loose;
	}
	else if (L.Tries == 2)
	{
		Movement->Cancel(L.Person);
		GoIn(L);
	}
	else if (!IsSeen(Flat(L.Pos)))
	{
		++Stats.Stuck;
		Arrive(L);
	}
}

// --- state

FVector FPeopleSim::PositionOf(int32 Person) const
{
	if (HasBody(Person))
	{
		return Live[LiveIndex[Person]].Pos;
	}
	const FVector2D Pos = Planner.Where(Person, Now, *Movement).Pos;
	return FVector(Pos, World->Ground(Pos, View.Player.Z));
}

EHoamatReaction FPeopleSim::ReactionOf(int32 Person) const
{
	return HasBody(Person) ? Live[LiveIndex[Person]].React.Kind : EHoamatReaction::None;
}

int32 FPeopleSim::ActivityOf(int32 Person) const
{
	if (HasBody(Person))
	{
		const FLive& L = Live[LiveIndex[Person]];
		return L.Doing == EDoing::AtSpot ? L.Activity : INDEX_NONE;
	}
	const FPeopleWhere Where = Planner.Where(Person, Now, *Movement);
	const TArray<FPeopleEntry>& Entries = Planner.Entries(Person);
	return Entries.IsValidIndex(Where.Entry) && Now >= Entries[Where.Entry].Arrive ? Entries[Where.Entry].Activity : INDEX_NONE;
}

int32 FPeopleSim::SpotOf(int32 Person) const
{
	return HasBody(Person) ? Live[LiveIndex[Person]].Spot : INDEX_NONE;
}

int32 FPeopleSim::PlaceOf(int32 Person) const
{
	if (HasBody(Person))
	{
		const FLive& L = Live[LiveIndex[Person]];
		return L.Doing == EDoing::AtSpot || L.Doing == EDoing::Waiting ? L.Place : INDEX_NONE;
	}
	const FPeopleWhere Where = Planner.Where(Person, Now, *Movement);
	const TArray<FPeopleEntry>& Entries = Planner.Entries(Person);
	return Entries.IsValidIndex(Where.Entry) && Now >= Entries[Where.Entry].Arrive ? Entries[Where.Entry].Place : INDEX_NONE;
}

int32 FPeopleSim::CountCrowdedSpots() const
{
	int32 Count = 0;
	TSet<int32> Taken;
	for (const FLive& L : Live)
	{
		if (L.Doing == EDoing::AtSpot)
		{
			bool bAlready;
			Taken.Add(L.Spot, &bAlready);
			Count += bAlready || Occupant[L.Spot] != L.Person;
		}
	}
	return Count;
}
