#include "HoamatTaskRunner.h"

#include "HoamatMoney.h"
#include "TaskJson.h"

using namespace TaskJson;

namespace
{
	/** Of a spot that is no longer needed */
	constexpr int32 Used = -1;

	constexpr float HookSeconds = 1;

	/** Slower than this the player stands, m/s */
	constexpr float StandSpeed = 1;

	/** So many happenings are kept */
	constexpr int32 MostHappenings = 64;

	/** None stands for anyone */
	bool SameThing(FName A, FName B) { return A.IsNone() || B.IsNone() || A == B; }

	/** The same numbers for the same task, so that a loaded game has the same homes and spots */
	struct FDice
	{
		uint32 State;
		explicit FDice(int32 Seed) : State(uint32(Seed) * 2654435761u + 97u) {}
		uint32 Next()
		{
			State ^= State << 13;
			State ^= State >> 17;
			State ^= State << 5;
			return State;
		}
		float Part() { return float(Next() % 10000u) / 10000.f; }
	};

	int32 SeedOf(FName Id, int32 Times)
	{
		uint32 Hash = 2166136261u;
		for (const TCHAR Letter : Id.ToString().ToLower())
		{
			if (Letter != 0)
			{
				Hash = (Hash ^ uint32(Letter)) * 16777619u;
			}
		}
		return int32((Hash + uint32(Times) * 7919u) & 0x7fffffffu) | 1;
	}

	FName FlagOf(FName Story) { return FName(*(Story.ToString() + TEXT("_path"))); }

	/** These begin to count when the player is at the place, the others at once */
	bool StartsThere(ETaskGoal Goal)
	{
		return Goal == ETaskGoal::Use || Goal == ETaskGoal::Bring || Goal == ETaskGoal::Stay || Goal == ETaskGoal::Course || Goal == ETaskGoal::Follow || Goal == ETaskGoal::Catch;
	}

	/** For these the time is how long it takes, not a limit */
	bool IsDuration(ETaskGoal Goal) { return Goal == ETaskGoal::Stay || Goal == ETaskGoal::Follow || Goal == ETaskGoal::Hide; }

	float DurationOf(const FTaskStep& Step) { return 60 * (Step.MaxMinutes > 0 ? Step.MaxMinutes : Step.Kind->Minutes); }
}

void FTaskRunner::Init(const FTaskData& InData, ITaskWorld& InWorld, ITaskPeople& InPeople, FHoamatMoney& InMoney)
{
	Data = &InData;
	World = &InWorld;
	People = &InPeople;
	Money = &InMoney;
	Runs.Reset();
	History.Reset();
	Happenings.Reset();
	News.Reset();
	Tracked = NAME_None;
	UntilHooks = 0;
}

// --- begin and end

const TCHAR* FTaskRunner::WhyNot(FName Id) const
{
	const FTaskDef* Def = Data->Find(Id);
	if (!Def || Def->bStory || FindRun(Id))
	{
		return TEXT("not_now");
	}
	if (!Def->On.Event.IsNone() && !CauseOf(*Def))
	{
		return TEXT("not_now");
	}
	int32 Jobs = 0;
	for (const FTaskRun& Run : Runs)
	{
		Jobs += Run.Def->bStory ? 0 : 1;
	}
	if (Jobs >= Data->Rules.MaxJobs)
	{
		return TEXT("too_many");
	}
	const FTaskMoment Moment = World->Moment();
	if (const FTaskHistory* Past = History.Find(Id); Past && (Def->AgainDays < 0 || Moment.Minute - Past->LastMinute < int64(Def->AgainDays * 1440)))
	{
		// after a failure there is a new chance soon
		if (Def->AgainDays >= 0 && !(Past->bLastFailed && Moment.Minute - Past->LastMinute >= 120))
		{
			return TEXT("later");
		}
		if (Def->AgainDays < 0 && !Past->bLastFailed)
		{
			return TEXT("later");
		}
	}
	return Def->When.IsTrue(Moment, People) ? nullptr : TEXT("wrong_time");
}

const FTaskHappening* FTaskRunner::CauseOf(const FTaskDef& Def) const
{
	if (Def.On.Event.IsNone())
	{
		return nullptr;
	}
	const int64 Now = World->Moment().Minute;
	for (const FTaskHappening& One : Happenings)
	{
		// somebody has to offer it
		if (One.Event == Def.On.Event && SameThing(One.About, Def.On.About) && !(Def.Giver.IsNone() && One.Person.IsNone())
			&& (Def.On.Hours <= 0 || Now - One.Minute <= int64(Def.On.Hours * 60)))
		{
			return &One;
		}
	}
	return nullptr;
}

FName FTaskRunner::GiverOf(FName Id) const
{
	const FTaskDef* Def = Data->Find(Id);
	if (!Def || !Def->Giver.IsNone())
	{
		return Def ? Def->Giver : FName();
	}
	if (const FTaskRun* Run = FindRun(Id))
	{
		return Run->Cause.Person;
	}
	const FTaskHappening* Cause = CauseOf(*Def);
	return Cause ? Cause->Person : FName();
}

void FTaskRunner::Happened(FName Event, FName About, const FVector2D& At, FName Person, bool bByPlayer)
{
	if (Event.IsNone())
	{
		return;
	}
	bool bBegins = false;
	for (const FTaskDef& Def : Data->Tasks)
	{
		bBegins |= Def.On.Event == Event && SameThing(About, Def.On.About);
		if (!Def.On.Event.IsNone() && Def.On.Ends == Event)
		{
			for (int32 i = Happenings.Num() - 1; i >= 0; --i)
			{
				if (Happenings[i].Event == Def.On.Event && SameThing(Happenings[i].About, About))
				{
					Happenings.RemoveAt(i);
				}
			}
		}
	}
	for (int32 i = Runs.Num() - 1; i >= 0; --i)
	{
		FTaskRun& Run = Runs[i];
		if (!SameThing(Run.Cause.About, About) || Run.Heard.Contains(Event))
		{
			continue;
		}
		if (!bByPlayer)
		{
			// it was settled without the player: no pay, no blame
			if (!Run.Cause.Event.IsNone() && Run.Def->On.Ends == Event)
			{
				Cancel(Run.Def->Id);
			}
			continue;
		}
		// Heard is only for events that a step of this run waits for
		for (const TArray<FTaskStep>* Steps : { &Run.Def->Steps, &Run.Def->Kind, &Run.Def->Mischief })
		{
			for (const FTaskStep& Step : *Steps)
			{
				if (Step.Event == Event && !Run.Heard.Contains(Event))
				{
					Run.Heard.Add(Event);
				}
			}
		}
	}
	if (!bBegins)
	{
		return;
	}
	for (int32 i = Happenings.Num() - 1; i >= 0; --i)
	{
		if (Happenings[i].Event == Event && Happenings[i].About == About)
		{
			Happenings.RemoveAt(i);
		}
	}
	if (Happenings.Num() >= MostHappenings)
	{
		Happenings.RemoveAt(0);
	}
	FTaskHappening& One = Happenings.AddDefaulted_GetRef();
	One.Event = Event;
	One.About = About;
	One.Person = Person;
	One.At = At;
	One.Minute = World->Moment().Minute;
}

TArray<FName> FTaskRunner::Offers(FName Person) const
{
	TArray<FName> Out;
	for (const FTaskDef& Def : Data->Tasks)
	{
		if (!Def.bStory && (Person.IsNone() || GiverOf(Def.Id) == Person) && !WhyNot(Def.Id))
		{
			Out.Add(Def.Id);
		}
	}
	return Out;
}

FTaskRun& FTaskRunner::Add(const FTaskDef& Def)
{
	const FTaskHistory* Past = History.Find(Def.Id);
	Runs.AddDefaulted();
	FTaskRun& Run = Runs.Last();
	Run.Def = &Def;
	Run.TriesLeft = Def.Tries;
	Run.Seed = SeedOf(Def.Id, Past ? Past->Done + Past->Failed : 0);
	if (Tracked.IsNone())
	{
		Tracked = Def.Id;
	}
	return Run;
}

bool FTaskRunner::Start(FName Id)
{
	if (WhyNot(Id))
	{
		return false;
	}
	const FTaskHappening* Cause = CauseOf(*Data->Find(Id));
	FTaskRun& Run = Add(*Data->Find(Id));
	if (Cause)
	{
		Run.Cause = *Cause;
	}
	Say(ETaskNews::Started, Run);
	if (!Run.Def->Vehicle.IsNone())
	{
		World->LendVehicle(Id, Run.Def->Vehicle, World->Player());
	}
	Begin(Run, Run.Def->Steps[0], Run.Main);
	OpenSide(Run);
	return true;
}

void FTaskRunner::Cancel(FName Id)
{
	for (int32 i = 0; i < Runs.Num(); ++i)
	{
		if (Runs[i].Def->Id == Id)
		{
			Say(ETaskNews::Cancelled, Runs[i]);
			if (Runs[i].Def->bStory)
			{
				// it can be taken up again in the talk with the giver
				People->SetFlag(FlagOf(Id), FString());
				People->SetHook(Id, TEXT("offered"));
			}
			Forget(Runs[i]);
			Runs.RemoveAt(i);
			return;
		}
	}
}

void FTaskRunner::CheckHooks()
{
	const FTaskMoment Moment = World->Moment();
	for (const FTaskDef& Def : Data->Tasks)
	{
		if (!Def.bStory)
		{
			continue;
		}
		const FName State = People->HookState(Def.Id);
		if (FindRun(Def.Id))
		{
			continue;
		}
		if (State == TEXT("active") || State == TEXT("turn"))
		{
			FTaskRun& Run = Add(Def);
			if (State == TEXT("active"))
			{
				// an answer from an earlier try would close the talk in the middle
				People->SetFlag(FlagOf(Def.Id), FString());
				if (!Def.Vehicle.IsNone())
				{
					World->LendVehicle(Def.Id, Def.Vehicle, World->Player());
				}
				Say(ETaskNews::Started, Run);
				Begin(Run, Def.Steps[0], Run.Main);
			}
			else
			{
				Run.bTurn = true;
				Say(ETaskNews::Turn, Run);
			}
		}
		else if (State == TEXT("failed"))
		{
			const FTaskHistory* Past = History.Find(Def.Id);
			// the people ask for a new try only from the state none
			if (Def.AgainDays >= 0 && (!Past || Moment.Minute - Past->LastMinute >= int64(Def.AgainDays * 1440)))
			{
				People->SetFlag(FlagOf(Def.Id), FString());
				People->SetHook(Def.Id, TEXT("none"));
			}
		}
	}
}

void FTaskRunner::Say(ETaskNews Kind, const FTaskRun& Run, FName Reason)
{
	FTaskNews& One = News.AddDefaulted_GetRef();
	One.Kind = Kind;
	One.Task = Run.Def->Id;
	One.Reason = Reason;
	One.Path = Run.Path;
}

void FTaskRunner::Finish(FTaskRun& Run)
{
	const FTaskDef& Def = *Run.Def;
	const bool bMischief = Run.Path == TEXT("mischief");
	FTaskHistory& Past = History.FindOrAdd(Def.Id);
	Past.Done += 1;
	Past.Mischief += bMischief ? 1 : 0;
	Past.LastMinute = World->Moment().Minute;
	Past.bLastFailed = false;

	const int32 Cents = FMath::RoundToInt32(Def.Reward.Euro * 100 * (bMischief ? Def.MischiefFactor : 1));
	const FName Perk = bMischief && !Def.MischiefPerk.IsNone() ? Def.MischiefPerk : Def.Reward.Perk;
	if (Cents > 0)
	{
		Money->Earn(Def.Id, Cents);
	}
	if (!Perk.IsNone())
	{
		Money->AddPerk(Perk);
	}
	People->ChangeOpinion(Def.Giver.IsNone() ? Run.Cause.Person : Def.Giver, Def.Reward.Opinion, bMischief ? Def.MischiefTownOpinion : Def.Reward.TownOpinion);
	Say(ETaskNews::Done, Run);
	News.Last().Cents = Cents;
	News.Last().Perk = Perk;
	if (Def.bStory)
	{
		People->SetHook(Def.Id, TEXT("done"));
	}
	Forget(Run);
}

void FTaskRunner::Forget(FTaskRun& Run)
{
	Clear(Run.Main);
	Clear(Run.Side);
	World->TakeVehicleBack(Run.Def->Id);
	if (Tracked == Run.Def->Id)
	{
		Tracked = NAME_None;
		for (const FTaskRun& Other : Runs)
		{
			if (Other.Def != Run.Def)
			{
				Tracked = Other.Def->Id;
			}
		}
	}
}

// --- steps

const TArray<FTaskStep>& FTaskRunner::Part(const FTaskRun& Run) const
{
	return !Run.bSecond ? Run.Def->Steps : Run.Path == TEXT("mischief") ? Run.Def->Mischief : Run.Def->Kind;
}

const FTaskStep* FTaskRunner::CurrentStep(const FTaskRun& Run) const
{
	const TArray<FTaskStep>& Steps = Part(Run);
	return !Run.bTurn && Steps.IsValidIndex(Run.Index) ? &Steps[Run.Index] : nullptr;
}

const FTaskRun* FTaskRunner::FindRun(FName Id) const
{
	for (const FTaskRun& Run : Runs)
	{
		if (Run.Def->Id == Id)
		{
			return &Run;
		}
	}
	return nullptr;
}

FVector2D FTaskRunner::PlaceAt(FName Id) const
{
	const FTaskPlace* Place = Data->Place(Id);
	return Place ? Place->At : FVector2D::ZeroVector;
}

float FTaskRunner::RadiusOf(FName Id) const
{
	const FTaskPlace* Place = Data->Place(Id);
	// the real places are often only a door; with a vehicle nobody gets nearer than this
	return Place ? FMath::Max(Place->Radius, 15.f) : 15;
}

FVector2D FTaskRunner::Goal(const FTaskStep& Step) const
{
	return !Step.To.IsNone() ? PlaceAt(Step.To) : PlaceAt(Step.At) + FVector2D(35, 0);
}

void FTaskRunner::Clear(FTaskStepRun& On)
{
	for (const int32 Handle : On.Handles)
	{
		if (Handle > 0)
		{
			World->Remove(Handle);
		}
	}
	On = FTaskStepRun();
}

void FTaskRunner::Begin(FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On)
{
	Clear(On);
	FDice Dice(Run.Seed + Run.Index * 31 + (Run.bSecond ? 1000 : 0));
	const FTaskThing& Thing = Data->Thing(Step.What);
	const FVector2D At = PlaceAt(Step.At);
	const FTaskPlace* Place = Data->Place(Step.At);
	const FVector2D Out = Place ? Place->Out : FVector2D::ZeroVector;
	const ETaskGoal Goal = Step.Kind->Goal;

	const auto Around = [&](int32 Many)
	{
		for (int32 i = 0; i < Many; ++i)
		{
			const float Angle = 2 * UE_PI * (float(i) + 0.6f * Dice.Part()) / float(FMath::Max(1, Many));
			const float Far = Step.Kind->Spread * (0.4f + 0.6f * Dice.Part());
			FVector2D Off = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Far;
			// before the house, never inside or behind it
			Off += Out * FMath::Max(0., -2 * (Off | Out));
			On.Spots.Add(At + Off);
		}
	};
	if (Step.bHomes)
	{
		const auto Middle = [this](FName Home) { return Data->Place(Home)->Middle; };
		// one home by chance, then always the nearest one, as a round
		TArray<FName> Homes = Data->Homes(Step.HomesTown);
		FVector2D Last = FVector2D::ZeroVector;
		for (int32 i = 0; i < Step.Count && Homes.Num() > 0; ++i)
		{
			int32 Best = int32(Dice.Next() % uint32(Homes.Num()));
			if (i > 0)
			{
				for (int32 h = 0; h < Homes.Num(); ++h)
				{
					if (FVector2D::Distance(Middle(Homes[h]), Last) < FVector2D::Distance(Middle(Homes[Best]), Last))
					{
						Best = h;
					}
				}
			}
			Last = Middle(Homes[Best]);
			On.Spots.Add(PlaceAt(Homes[Best]));
			Homes.RemoveAt(Best);
		}
		On.Needed = On.Spots.Num();
	}
	else
	{
		switch (Goal)
		{
		case ETaskGoal::Use:
			On.Needed = Step.Count;
			Around(FMath::DivideAndRoundUp(Step.Count, Thing.Batch));
			break;
		case ETaskGoal::Carry:
			On.Needed = 1;
			if (Thing.Vehicle.IsNone())
			{
				On.Spots.Add(At);
			}
			else if (Run.Def->Vehicle != Thing.Vehicle)
			{
				World->LendVehicle(Run.Def->Id, Thing.Vehicle, World->Player());
			}
			break;
		case ETaskGoal::Bring:
			On.Needed = Step.Count;
			Around(Step.Count);
			break;
		case ETaskGoal::Course:
			On.Spots = Data->Courses.Find(Thing.Course)->Points;
			On.Needed = On.Spots.Num();
			break;
		case ETaskGoal::Follow:
		case ETaskGoal::Catch:
			On.Spots.Add(At);
			break;
		default:
			break;
		}
	}
	ShowSpots(Run, Step, On);
}

void FTaskRunner::ShowSpots(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On)
{
	const ETaskGoal Goal = Step.Kind->Goal;
	if (Goal == ETaskGoal::Stay)
	{
		return;
	}
	On.Handles.SetNumZeroed(On.Spots.Num());
	if (Goal == ETaskGoal::Course)
	{
		return;
	}
	const FTaskThing& Thing = Data->Thing(Step.What);
	int32 There = 0;
	for (int32 i = 0; i < On.Spots.Num(); ++i)
	{
		if (On.Handles[i] == 0 && (There < Data->Rules.SpotsAtOnce || Goal == ETaskGoal::Bring))
		{
			FTaskProp Prop;
			Prop.Task = Run.Def->Id;
			Prop.What = Step.What;
			Prop.Verb = Step.Kind->Verb;
			Prop.At = On.Spots[i];
			Prop.Seconds = Step.Kind->Seconds;
			Prop.Count = Goal == ETaskGoal::Use ? FMath::Min(Thing.Batch, Step.Count) : 1;
			if (Goal == ETaskGoal::Bring)
			{
				Prop.Behaviour = Step.Kind->Verb;
				Prop.To = this->Goal(Step);
			}
			else if (Goal == ETaskGoal::Follow || Goal == ETaskGoal::Catch)
			{
				Prop.Behaviour = Goal == ETaskGoal::Follow ? TEXT("lead") : TEXT("flee");
				Prop.Course = Thing.Course;
			}
			On.Handles[i] = World->Place(Prop);
		}
		There += On.Handles[i] > 0 ? 1 : 0;
	}
}

bool FTaskRunner::Watch(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, int32 Index, float Seconds, FVector2D& At)
{
	if (World->Where(On.Handles[Index], At))
	{
		On.Spots[Index] = At;
		return true;
	}
	// fell out of the world, was blown up or streamed out: there is another one soon, so that no task gets stuck
	On.Wrong += Seconds;
	if (On.Wrong > Data->Rules.MissingSeconds)
	{
		On.Wrong = 0;
		World->Remove(On.Handles[Index]);
		On.Spots[Index] = PlaceAt(Step.At);
		On.Handles[Index] = 0;
		ShowSpots(Run, Step, On);
	}
	return false;
}

FTaskRunner::EResult FTaskRunner::Advance(FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, float Seconds, FName& Reason)
{
	const FTaskRules& Rules = Data->Rules;
	if (&On == &Run.Main && !Step.Event.IsNone() && Run.Heard.Contains(Step.Event))
	{
		Run.Heard.RemoveAt(Run.Heard.Find(Step.Event));
		return EResult::Done;
	}
	const FTaskThing& Thing = Data->Thing(Step.What);
	const ETaskGoal Goal = Step.Kind->Goal;
	const FVector2D Player = World->Player();
	const bool bNear = !Step.At.IsNone() && FVector2D::Distance(Player, PlaceAt(Step.At)) <= RadiusOf(Step.At) + Step.Kind->Spread;
	// whoever starts to push from outside has begun, too
	const bool bBesides = !Step.At.IsNone() && FVector2D::Distance(Player, PlaceAt(Step.At)) <= FMath::Max(RadiusOf(Step.At), 30.f) + Step.Kind->Spread;

	if (!On.bBegun)
	{
		const bool bThere = Goal == ETaskGoal::Course ? On.Done > 0 : bBesides;
		On.bBegun = !StartsThere(Goal) || bThere;
	}
	if (On.bBegun)
	{
		On.Seconds += Seconds;
	}
	if (Step.MaxDamage > 0 && On.Damage > Step.MaxDamage)
	{
		Reason = TEXT("damage");
		return EResult::Failed;
	}
	if (Step.MaxMinutes > 0 && !IsDuration(Goal) && On.Seconds > Step.MaxMinutes * 60)
	{
		Reason = TEXT("time");
		return EResult::Failed;
	}

	switch (Goal)
	{
	case ETaskGoal::Reach:
		return bNear && (Step.Vehicle.IsNone() || World->Vehicle() == Step.Vehicle) ? EResult::Done : EResult::Goes;

	case ETaskGoal::Use:
		return On.Done >= On.Needed ? EResult::Done : EResult::Goes;

	case ETaskGoal::Carry:
		if (!Thing.Vehicle.IsNone() && !Step.bHomes)
		{
			// who only drives past has not delivered it
			On.Held = bNear && World->Vehicle() == Thing.Vehicle && PlayerSpeed < StandSpeed ? On.Held + Seconds : 0;
			return On.Held >= Step.Kind->Seconds && On.Held > 0 ? EResult::Done : EResult::Goes;
		}
		return On.Done >= On.Needed ? EResult::Done : EResult::Goes;

	case ETaskGoal::Bring:
	{
		const FVector2D To = this->Goal(Step);
		const float Reach = Step.To.IsNone() ? 12 : RadiusOf(Step.To) + 5;
		for (int32 i = 0; i < On.Handles.Num(); ++i)
		{
			FVector2D At;
			if (On.Handles[i] > 0 && Watch(Run, Step, On, i, Seconds, At) && FVector2D::Distance(At, To) < Reach)
			{
				World->Remove(On.Handles[i]);
				On.Handles[i] = Used;
				On.Done += 1;
				Say(ETaskNews::Progress, Run);
			}
		}
		return On.Done >= On.Needed ? EResult::Done : EResult::Goes;
	}

	case ETaskGoal::Stay:
	{
		if (!On.bBegun)
		{
			return EResult::Goes;
		}
		const float Duration = DurationOf(Step);
		if (!bNear)
		{
			On.Wrong += Seconds;
			if (On.Wrong > Rules.AwaySeconds)
			{
				Reason = TEXT("away");
				return EResult::Failed;
			}
			return EResult::Goes;
		}
		On.Wrong = 0;
		On.Held += Seconds;
		if (On.Handles.Num() > 0)
		{
			On.VisitorSince += Seconds;
			if (On.VisitorSince > Rules.VisitorSeconds)
			{
				World->Remove(On.Handles[0]);
				On.Handles.Reset();
				On.Spots.Reset();
				On.Damage += Rules.VisitorDamage;
				if (On.Damage > (Step.MaxDamage > 0 ? Step.MaxDamage : 60))
				{
					Reason = TEXT("damage");
					return EResult::Failed;
				}
			}
		}
		else if (On.VisitorsCome < Step.Visitors && On.Held > Duration * float(On.VisitorsCome + 1) / float(Step.Visitors + 2))
		{
			FDice Dice(Run.Seed + On.VisitorsCome * 17);
			const float Angle = 2 * UE_PI * Dice.Part();
			FTaskProp Prop;
			Prop.Task = Run.Def->Id;
			Prop.What = Step.What;
			Prop.Verb = Step.Kind->Verb;
			Prop.Behaviour = TEXT("visitor");
			Prop.To = PlaceAt(Step.At);
			Prop.At = Prop.To + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Max(12.f, RadiusOf(Step.At) * 0.6f);
			Prop.Seconds = Step.Kind->Seconds;
			On.Spots.Add(Prop.At);
			On.Handles.Add(World->Place(Prop));
			On.VisitorsCome += 1;
			On.VisitorSince = 0;
			Say(ETaskNews::Progress, Run);
		}
		return On.Held >= Duration && On.Handles.Num() == 0 ? EResult::Done : EResult::Goes;
	}

	case ETaskGoal::Follow:
	case ETaskGoal::Catch:
	{
		FVector2D At;
		if (On.Done >= On.Needed)
		{
			return EResult::Done;
		}
		if (!On.bBegun || !Watch(Run, Step, On, 0, Seconds, At))
		{
			return EResult::Goes;
		}
		const float Far = FVector2D::Distance(At, Player);
		const bool bFollow = Goal == ETaskGoal::Follow;
		if (Far > (bFollow ? Rules.FollowFar : Rules.CatchFar))
		{
			On.Wrong += Seconds;
			if (On.Wrong > Rules.LostSeconds)
			{
				Reason = TEXT("lost");
				return EResult::Failed;
			}
			return EResult::Goes;
		}
		On.Wrong = 0;
		if (bFollow)
		{
			On.Close = Far < Rules.FollowNear ? On.Close + Seconds : FMath::Max(0.f, On.Close - Seconds);
			if (On.Close > Rules.NoticedSeconds)
			{
				Reason = TEXT("noticed");
				return EResult::Failed;
			}
			On.Held += Seconds;
			return On.Held >= DurationOf(Step) ? EResult::Done : EResult::Goes;
		}
		On.Held = Far < Rules.CatchNear ? On.Held + Seconds : FMath::Max(0.f, On.Held - 0.3f * Seconds);
		return On.Held >= Rules.CatchSeconds ? EResult::Done : EResult::Goes;
	}

	case ETaskGoal::Course:
		if (On.Done < On.Spots.Num() && FVector2D::Distance(Player, On.Spots[On.Done]) <= Data->Courses.Find(Thing.Course)->Radius
			&& (Step.Vehicle.IsNone() || World->Vehicle() == Step.Vehicle))
		{
			On.Done += 1;
			Say(ETaskNews::Progress, Run);
		}
		return On.Done >= On.Needed ? EResult::Done : EResult::Goes;

	case ETaskGoal::Talk:
	{
		if (On.Done >= On.Needed)
		{
			return EResult::Done;
		}
		FVector2D Person;
		if (!Step.bHomes && bNear)
		{
			const bool bPersonNear = People->WherePerson(Step.Person, Person) && FVector2D::Distance(Person, Player) < 40;
			On.Held = bPersonNear ? 0 : On.Held + Seconds;
			if (On.Held > Rules.NoteSeconds)
			{
				Reason = TEXT("note");
				return EResult::Done;
			}
		}
		return EResult::Goes;
	}

	case ETaskGoal::Wait:
	{
		const int32 Since = (World->Moment().MinuteOfDay() - Step.Until + 1440) % 1440;
		return Since < 360 && (Step.At.IsNone() || bNear) ? EResult::Done : EResult::Goes;
	}

	case ETaskGoal::Hide:
		On.Held = World->IsSeenByPolice() ? 0 : On.Held + (Step.At.IsNone() || bNear ? Seconds : 0);
		return On.Held >= DurationOf(Step) ? EResult::Done : EResult::Goes;

	case ETaskGoal::Event:
		// see above
		return EResult::Goes;
	}
	return EResult::Goes;
}

void FTaskRunner::OnStepDone(FTaskRun& Run, const FTaskStep& Step)
{
	if (!Step.Crime.Kind.IsNone())
	{
		World->ReportCrime(Step.Crime, World->Player());
	}
}

void FTaskRunner::OpenSide(FTaskRun& Run)
{
	const FTaskDef& Def = *Run.Def;
	if (Def.bHasSide && !Run.bSideOpen && !Run.bSideDone && Run.Index >= Def.SideFrom)
	{
		Run.bSideOpen = true;
		Begin(Run, Def.Side, Run.Side);
		Say(ETaskNews::SideOpen, Run);
	}
}

bool FTaskRunner::Next(FTaskRun& Run)
{
	const TArray<FTaskStep>& Steps = Part(Run);
	Clear(Run.Main);
	Run.Index += 1;
	if (Steps.IsValidIndex(Run.Index))
	{
		Say(ETaskNews::Step, Run);
		Begin(Run, Steps[Run.Index], Run.Main);
		OpenSide(Run);
		return true;
	}
	if (Run.Def->bStory && !Run.bSecond)
	{
		Run.bTurn = true;
		Run.Index = 0;
		People->SetHook(Run.Def->Id, TEXT("turn"));
		Say(ETaskNews::Turn, Run);
		return true;
	}
	Finish(Run);
	return false;
}

bool FTaskRunner::Wrong(FTaskRun& Run, FName Reason)
{
	const TArray<FTaskStep>& Steps = Part(Run);
	if (Run.TriesLeft > 0)
	{
		Run.TriesLeft -= 1;
		// what was broken on the way has to be loaded again
		if (Run.Index > 0 && Steps[Run.Index].Kind->Goal == ETaskGoal::Carry && Steps[Run.Index - 1].Kind->Goal == ETaskGoal::Use)
		{
			Run.Index -= 1;
		}
		Begin(Run, Steps[Run.Index], Run.Main);
		Say(ETaskNews::Again, Run, Reason);
		return true;
	}
	FTaskHistory& Past = History.FindOrAdd(Run.Def->Id);
	Past.Failed += 1;
	Past.LastMinute = World->Moment().Minute;
	Past.bLastFailed = true;
	Say(ETaskNews::Failed, Run, Reason);
	if (Run.Def->bStory)
	{
		People->SetHook(Run.Def->Id, TEXT("failed"));
	}
	Forget(Run);
	return false;
}

void FTaskRunner::Tick(float Seconds)
{
	const FVector2D Player = World->Player();
	PlayerSpeed = Seconds > 0 ? float(FVector2D::Distance(Player, LastPlayer)) / Seconds : PlayerSpeed;
	LastPlayer = Player;
	UntilHooks -= Seconds;
	if (UntilHooks <= 0)
	{
		UntilHooks = HookSeconds;
		CheckHooks();
	}
	for (int32 i = Runs.Num() - 1; i >= 0; --i)
	{
		FTaskRun& Run = Runs[i];
		if (Run.bTurn)
		{
			const FString Answer = People->Flag(FlagOf(Run.Def->Id));
			if (Answer == TEXT("kind") || Answer == TEXT("mischief"))
			{
				Run.bTurn = false;
				Run.bSecond = true;
				Run.Path = FName(*Answer);
				Run.Index = 0;
				Say(ETaskNews::Step, Run);
				Begin(Run, Part(Run)[0], Run.Main);
			}
			continue;
		}
		FName Reason;
		bool bStays = true;
		if (Run.bSideOpen)
		{
			const EResult Side = Advance(Run, Run.Def->Side, Run.Side, Seconds, Reason);
			if (Side == EResult::Done)
			{
				Clear(Run.Side);
				Run.bSideOpen = false;
				Run.bSideDone = true;
				Run.Path = TEXT("mischief");
				OnStepDone(Run, Run.Def->Side);
				Say(ETaskNews::SideDone, Run);
				if (Run.Def->bSideEnds)
				{
					Finish(Run);
					Runs.RemoveAt(i);
					continue;
				}
			}
			else if (Side == EResult::Failed)
			{
				Begin(Run, Run.Def->Side, Run.Side);
			}
		}
		Reason = NAME_None;
		const FTaskStep& Step = Part(Run)[Run.Index];
		switch (Advance(Run, Step, Run.Main, Seconds, Reason))
		{
		case EResult::Done:
			OnStepDone(Run, Step);
			bStays = Next(Run);
			break;
		case EResult::Failed:
			if (Reason == TEXT("lost") && ((Run.bSideOpen && Run.Side.Done > 0) || Run.bSideDone))
			{
				// who chose the mischief instead did not lose him by mistake
				Begin(Run, Step, Run.Main);
				break;
			}
			bStays = Wrong(Run, Reason);
			break;
		default:
			break;
		}
		if (!bStays)
		{
			Runs.RemoveAt(i);
		}
	}
}

// --- what the player does

bool FTaskRunner::UseIn(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, int32 Handle)
{
	const int32 Index = On.Handles.Find(Handle);
	if (Handle <= 0 || Index < 0)
	{
		return false;
	}
	World->Remove(Handle);
	switch (Step.Kind->Goal)
	{
	case ETaskGoal::Stay:
		On.Handles.Reset();
		On.Spots.Reset();
		break;
	case ETaskGoal::Use:
		On.Handles[Index] = Used;
		On.Done = FMath::Min(On.Needed, On.Done + (Step.bHomes ? 1 : Data->Thing(Step.What).Batch));
		ShowSpots(Run, Step, On);
		break;
	default:
		On.Handles[Index] = Used;
		On.Done += 1;
		ShowSpots(Run, Step, On);
		break;
	}
	Say(ETaskNews::Progress, Run);
	return true;
}

void FTaskRunner::Use(int32 Handle)
{
	for (FTaskRun& Run : Runs)
	{
		const FTaskStep* Step = CurrentStep(Run);
		if ((Step && UseIn(Run, *Step, Run.Main, Handle)) || (Run.bSideOpen && UseIn(Run, Run.Def->Side, Run.Side, Handle)))
		{
			return;
		}
	}
}

void FTaskRunner::Talked(FName Person)
{
	for (FTaskRun& Run : Runs)
	{
		const FTaskStep* Step = CurrentStep(Run);
		if (Step && Step->Kind->Goal == ETaskGoal::Talk && !Step->bHomes && Step->Person == Person)
		{
			Run.Main.Done += 1;
		}
		if (Run.bSideOpen && Run.Def->Side.Kind->Goal == ETaskGoal::Talk && Run.Def->Side.Person == Person)
		{
			Run.Side.Done += 1;
		}
	}
}

void FTaskRunner::Bump(float KilometresPerHour)
{
	for (FTaskRun& Run : Runs)
	{
		const FTaskStep* Step = CurrentStep(Run);
		if (Step && Step->MaxDamage > 0 && Run.Main.bBegun)
		{
			const FTaskThing& Thing = Data->Thing(Step->What);
			Run.Main.Damage += FMath::Max(0.f, KilometresPerHour - Thing.Soft) * Thing.Fragile;
		}
	}
}

void FTaskRunner::VehicleLost(FName Vehicle)
{
	for (int32 i = Runs.Num() - 1; i >= 0; --i)
	{
		FTaskRun& Run = Runs[i];
		const FTaskStep* Step = CurrentStep(Run);
		if (!Step)
		{
			continue;
		}
		const FName Needed = Data->Thing(Step->What).Vehicle;
		if (Vehicle == Needed && Step->Kind->Goal == ETaskGoal::Carry)
		{
			if (!Wrong(Run, TEXT("vehicle")))
			{
				Runs.RemoveAt(i);
				continue;
			}
			World->LendVehicle(Run.Def->Id, Vehicle, World->Player());
		}
		else if (Vehicle == Run.Def->Vehicle)
		{
			World->LendVehicle(Run.Def->Id, Vehicle, World->Player());
		}
	}
}

void FTaskRunner::Interrupted(FName Reason)
{
	for (int32 i = Runs.Num() - 1; i >= 0; --i)
	{
		FTaskRun& Run = Runs[i];
		const FTaskStep* Step = CurrentStep(Run);
		if (!Step)
		{
			continue;
		}
		const ETaskGoal Goal = Step->Kind->Goal;
		const bool bQuick = Run.Main.bBegun && (Step->MaxMinutes > 0 || Goal == ETaskGoal::Follow || Goal == ETaskGoal::Catch || Goal == ETaskGoal::Stay);
		if (bQuick && !Wrong(Run, Reason))
		{
			Runs.RemoveAt(i);
		}
	}
}

// --- show

FString FTaskRunner::Fill(const FTaskText& Words, const FTaskStep& Step, FName Language) const
{
	FString Out = Words.In(Language);
	const FTaskPlace* Place = Data->Place(Step.At);
	const FTaskPlace* To = Data->Place(Step.To);
	const FTaskText* Homes = Data->Word(TEXT("homes"));
	const int32 Until = FMath::Max(0, Step.Until);
	const auto Two = [](int32 Digits) { return (Digits < 10 ? FString(TEXT("0")) : FString()) + FString::FromInt(Digits); };
	Out = Out.Replace(TEXT("{what}"), *Data->Thing(Step.What).Name.In(Language));
	Out = Out.Replace(TEXT("{place}"), Place ? *Place->Name.In(Language) : Step.bHomes && Homes ? *Homes->In(Language) : TEXT(""));
	Out = Out.Replace(TEXT("{to}"), To ? *To->Name.In(Language) : TEXT(""));
	Out = Out.Replace(TEXT("{count}"), *FString::FromInt(Step.Count));
	Out = Out.Replace(TEXT("{time}"), *(Two(Until / 60) + TEXT(":") + Two(Until % 60)));
	return Out;
}

FVector2D FTaskRunner::SpotOf(const FTaskStepRun& On, int32 Index) const
{
	// the world may have put it a few metres away, off the road or where one can stand
	FVector2D At;
	return On.Handles.IsValidIndex(Index) && On.Handles[Index] > 0 && World->Where(On.Handles[Index], At) ? At : On.Spots[Index];
}

TArray<FTaskShown> FTaskRunner::Show(FName Language) const
{
	TArray<FTaskShown> Out;
	for (const FTaskRun& Run : Runs)
	{
		FTaskShown& One = Out.AddDefaulted_GetRef();
		One.Id = Run.Def->Id;
		One.bStory = Run.Def->bStory;
		One.bTracked = Tracked == One.Id;
		One.Title = Run.Def->Title.In(Language);
		if (Run.bTurn)
		{
			// the name of the person is filled in by the game: {person:id}
			const FTaskText* Word = Data->Word(TEXT("turn"));
			One.Step = (Word ? Word->In(Language) : FString(TEXT("{person}"))).Replace(TEXT("{person}"), *(TEXT("{person:") + Run.Def->TurnPerson.ToString() + TEXT("}")));
			One.Marker = TEXT("talk");
			FVector2D At;
			if (People->WherePerson(Run.Def->TurnPerson, At))
			{
				One.Markers.Add(At);
			}
			continue;
		}
		const FTaskStep& Step = *CurrentStep(Run);
		const ETaskGoal Goal = Step.Kind->Goal;
		const bool bVehicle = Goal == ETaskGoal::Carry && !Step.bHomes && !Data->Thing(Step.What).Vehicle.IsNone();
		const FTaskText& Usual = bVehicle && !Step.Kind->VehicleText.IsEmpty() ? Step.Kind->VehicleText : Step.Kind->Text;
		One.Step = Fill(Step.Text.IsEmpty() ? Usual : Step.Text, Step, Language)
			.Replace(TEXT("{person}"), *(TEXT("{person:") + Step.Person.ToString() + TEXT("}")));
		One.Side = Run.bSideOpen ? Fill(Run.Def->SideText, Run.Def->Side, Language) : FString();
		One.Done = Run.Main.Done;
		One.Needed = Run.Main.Needed;
		One.Marker = Step.Kind->Marker;
		if (IsDuration(Goal))
		{
			One.SecondsLeft = FMath::Max(0.f, DurationOf(Step) - Run.Main.Held);
		}
		else if (Step.MaxMinutes > 0)
		{
			One.SecondsLeft = FMath::Max(0.f, Step.MaxMinutes * 60 - Run.Main.Seconds);
		}
		if (Step.MaxDamage > 0)
		{
			One.Damage = Run.Main.Damage;
			One.MaxDamage = Step.MaxDamage;
		}
		if (Goal == ETaskGoal::Course)
		{
			for (int32 i = Run.Main.Done; i < FMath::Min(Run.Main.Spots.Num(), Run.Main.Done + 2); ++i)
			{
				One.Markers.Add(SpotOf(Run.Main, i));
			}
			continue;
		}
		for (int32 i = 0; i < Run.Main.Handles.Num(); ++i)
		{
			if (Run.Main.Handles[i] > 0)
			{
				One.Markers.Add(SpotOf(Run.Main, i));
			}
		}
		FVector2D Person;
		if (Goal == ETaskGoal::Talk && !Step.bHomes && People->WherePerson(Step.Person, Person))
		{
			One.Markers.Add(Person);
		}
		if (One.Markers.Num() == 0 && !Step.At.IsNone())
		{
			One.Markers.Add(PlaceAt(Step.At));
		}
		if (Goal == ETaskGoal::Event && One.Markers.Num() == 0 && !Run.Cause.Event.IsNone())
		{
			One.Markers.Add(Run.Cause.At);
		}
		if (Goal == ETaskGoal::Bring)
		{
			One.Markers.Add(this->Goal(Step));
		}
	}
	return Out;
}

// --- save

namespace
{
	FObject SaveStep(const FTaskStepRun& On)
	{
		const FObject Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("done"), On.Done);
		Out->SetNumberField(TEXT("seconds"), On.Seconds);
		Out->SetNumberField(TEXT("held"), On.Held);
		Out->SetNumberField(TEXT("damage"), On.Damage);
		Out->SetNumberField(TEXT("visitors"), On.VisitorsCome);
		Out->SetBoolField(TEXT("begun"), On.bBegun);
		FString Marks;
		for (const int32 Handle : On.Handles)
		{
			Marks += Handle == Used ? TEXT("x") : TEXT("o");
		}
		Out->SetStringField(TEXT("spots"), Marks);
		return Out;
	}
}

namespace
{
	FObject SaveHappening(const FTaskHappening& In)
	{
		const FObject Out = MakeShared<FJsonObject>();
		SetName(*Out, TEXT("event"), In.Event);
		SetName(*Out, TEXT("about"), In.About);
		SetName(*Out, TEXT("person"), In.Person);
		Out->SetNumberField(TEXT("x"), In.At.X);
		Out->SetNumberField(TEXT("y"), In.At.Y);
		Out->SetNumberField(TEXT("minute"), double(In.Minute));
		return Out;
	}

	FTaskHappening LoadHappening(const FJsonObject& From)
	{
		FTaskHappening Out;
		Out.Event = Name(From, TEXT("event"));
		Out.About = Name(From, TEXT("about"));
		Out.Person = Name(From, TEXT("person"));
		Out.At = FVector2D(Double(From, TEXT("x")), Double(From, TEXT("y")));
		Out.Minute = int64(Double(From, TEXT("minute")));
		return Out;
	}
}

void FTaskRunner::Save(FJsonObject& Out) const
{
	FValues Running, Past;
	for (const FTaskRun& Run : Runs)
	{
		const FObject One = MakeShared<FJsonObject>();
		SetName(*One, TEXT("id"), Run.Def->Id);
		SetName(*One, TEXT("path"), Run.Path);
		One->SetBoolField(TEXT("turn"), Run.bTurn);
		One->SetBoolField(TEXT("second"), Run.bSecond);
		One->SetBoolField(TEXT("side_open"), Run.bSideOpen);
		One->SetBoolField(TEXT("side_done"), Run.bSideDone);
		One->SetNumberField(TEXT("index"), Run.Index);
		One->SetNumberField(TEXT("tries"), Run.TriesLeft);
		One->SetNumberField(TEXT("seed"), Run.Seed);
		One->SetObjectField(TEXT("main"), SaveStep(Run.Main));
		One->SetObjectField(TEXT("side"), SaveStep(Run.Side));
		if (!Run.Cause.Event.IsNone())
		{
			One->SetObjectField(TEXT("cause"), SaveHappening(Run.Cause));
		}
		if (Run.Heard.Num() > 0)
		{
			FValues Heard;
			for (const FName& Event : Run.Heard)
			{
				const FObject Item = MakeShared<FJsonObject>();
				SetName(*Item, TEXT("event"), Event);
				Heard.Add(Value(Item));
			}
			One->SetArrayField(TEXT("heard"), Heard);
		}
		Running.Add(Value(One));
	}
	for (const TPair<FName, FTaskHistory>& Entry : History)
	{
		const FObject One = MakeShared<FJsonObject>();
		SetName(*One, TEXT("id"), Entry.Key);
		One->SetNumberField(TEXT("done"), Entry.Value.Done);
		One->SetNumberField(TEXT("mischief"), Entry.Value.Mischief);
		One->SetNumberField(TEXT("failed"), Entry.Value.Failed);
		One->SetNumberField(TEXT("minute"), double(Entry.Value.LastMinute));
		One->SetBoolField(TEXT("last_failed"), Entry.Value.bLastFailed);
		Past.Add(Value(One));
	}
	Out.SetArrayField(TEXT("running"), Running);
	Out.SetArrayField(TEXT("past"), Past);
	SetName(Out, TEXT("tracked"), Tracked);
	if (Happenings.Num() > 0)
	{
		FValues Open;
		for (const FTaskHappening& Happening : Happenings)
		{
			Open.Add(Value(SaveHappening(Happening)));
		}
		Out.SetArrayField(TEXT("happenings"), Open);
	}
}

void FTaskRunner::Load(const FJsonObject* In)
{
	for (FTaskRun& Run : Runs)
	{
		Clear(Run.Main);
		Clear(Run.Side);
		World->TakeVehicleBack(Run.Def->Id);
	}
	Runs.Reset();
	History.Reset();
	Happenings.Reset();
	News.Reset();
	Tracked = NAME_None;
	UntilHooks = 0;
	if (!In)
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("past")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FTaskHistory& Past = History.FindOrAdd(Name(From, TEXT("id")));
		Past.Done = Int(From, TEXT("done"));
		Past.Mischief = Int(From, TEXT("mischief"));
		Past.Failed = Int(From, TEXT("failed"));
		Past.LastMinute = int64(Double(From, TEXT("minute")));
		Past.bLastFailed = Bool(From, TEXT("last_failed"));
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("happenings")))
	{
		Happenings.Add(LoadHappening(*Entry->AsObject()));
	}
	const auto LoadStep = [this](FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, const FObject& From)
	{
		if (!From.IsValid())
		{
			return;
		}
		On.Done = FMath::Min(Int(*From, TEXT("done")), On.Needed);
		On.Seconds = Number(*From, TEXT("seconds"));
		On.Held = Number(*From, TEXT("held"));
		On.Damage = Number(*From, TEXT("damage"));
		On.VisitorsCome = Int(*From, TEXT("visitors"));
		On.bBegun = Bool(*From, TEXT("begun"));
		const FString Marks = String(*From, TEXT("spots"));
		for (int32 i = 0; i < FMath::Min(Marks.Len(), On.Handles.Num()); ++i)
		{
			if (Marks[i] == TEXT('x') && On.Handles[i] != Used)
			{
				if (On.Handles[i] > 0)
				{
					World->Remove(On.Handles[i]);
				}
				On.Handles[i] = Used;
			}
		}
		ShowSpots(Run, Step, On);
	};
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("running")))
	{
		const FJsonObject& From = *Entry->AsObject();
		const FTaskDef* Def = Data->Find(Name(From, TEXT("id")));
		if (!Def || FindRun(Def->Id))
		{
			continue;
		}
		FTaskRun& Run = Add(*Def);
		Run.Path = Name(From, TEXT("path"));
		Run.bTurn = Bool(From, TEXT("turn"));
		Run.bSecond = Bool(From, TEXT("second"));
		Run.bSideOpen = Bool(From, TEXT("side_open")) && Def->bHasSide;
		Run.bSideDone = Bool(From, TEXT("side_done"));
		// the data may have become shorter since then
		Run.Index = FMath::Clamp(Int(From, TEXT("index")), 0, FMath::Max(0, Part(Run).Num() - 1));
		Run.TriesLeft = Int(From, TEXT("tries"));
		Run.Seed = Int(From, TEXT("seed"));
		if (const FObject Cause = Object(From, TEXT("cause")); Cause.IsValid())
		{
			Run.Cause = LoadHappening(*Cause);
		}
		for (const TSharedPtr<FJsonValue>& Item : Array(From, TEXT("heard")))
		{
			Run.Heard.Add(Name(*Item->AsObject(), TEXT("event")));
		}
		if (!Def->Vehicle.IsNone())
		{
			World->LendVehicle(Def->Id, Def->Vehicle, World->Player());
		}
		if (const FTaskStep* Step = CurrentStep(Run))
		{
			Begin(Run, *Step, Run.Main);
			LoadStep(Run, *Step, Run.Main, Object(From, TEXT("main")));
		}
		if (Run.bSideOpen)
		{
			Begin(Run, Def->Side, Run.Side);
			LoadStep(Run, Def->Side, Run.Side, Object(From, TEXT("side")));
		}
	}
	Tracked = Name(*In, TEXT("tracked"));
	if (!FindRun(Tracked))
	{
		Tracked = Runs.Num() > 0 ? Runs[0].Def->Id : FName();
	}
}
