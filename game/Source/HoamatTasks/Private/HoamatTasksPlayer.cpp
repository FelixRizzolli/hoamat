#include "HoamatTasksPlayer.h"

#include "TaskJson.h"

using namespace TaskJson;

namespace
{
	/** Where most of the checks begin: in the middle of Montan, wherever the people have it */
	FVector2D SquareOf(const FTaskData& Data)
	{
		const FTaskPlace* Place = Data.Place(TEXT("m_square"));
		return Place ? Place->At : FVector2D::ZeroVector;
	}

	constexpr float Frame = 0.25f;

	FString Digits(double Amount, int32 Places = 1)
	{
		const double Scale = Places == 0 ? 1 : Places == 1 ? 10 : 100;
		const int64 All = int64(Amount * Scale + (Amount < 0 ? -0.5 : 0.5));
		FString Out = LexToString(int64(All / int64(Scale)));
		if (Places > 0)
		{
			const int32 Rest = int32((All < 0 ? -All : All) % int64(Scale));
			Out += FString(TEXT(".")) + (Places == 2 && Rest < 10 ? TEXT("0") : TEXT("")) + FString::FromInt(Rest);
		}
		return Out;
	}

	FName SeasonOf(int32 DayOfYear)
	{
		return DayOfYear < 60 || DayOfYear >= 335 ? FName(TEXT("winter")) : DayOfYear < 152 ? FName(TEXT("spring")) : DayOfYear < 244 ? FName(TEXT("summer")) : FName(TEXT("autumn"));
	}

	/** Rough weather of the valley, only to see whether a time ever comes */
	FTaskMoment MomentAt(int32 Day, int32 Minute, int32 Weather)
	{
		static const TCHAR* Kinds[] = { TEXT("clear"), TEXT("cloudy"), TEXT("rain"), TEXT("snow"), TEXT("fog"), TEXT("storm") };
		static const float Months[] = { 1, 4, 10, 14, 18, 22, 24, 23, 19, 13, 6, 2 };
		FTaskMoment M;
		M.Minute = int64(Day) * 1440 + Minute;
		M.Season = SeasonOf(Day % 365);
		M.Weather = FName(Kinds[Weather]);
		M.Temperature = Months[(Day % 365) * 12 / 365] + 6 * FMath::Cos(2 * UE_PI * float(Minute - 900) / 1440) - (Weather == 0 && (Minute < 480 || Minute > 1260) ? 5 : 0);
		return M;
	}

	/** Moves the clock of the world to a time at which the condition is true */
	bool FindMoment(const FTaskCondition& When, const ITaskFacts& Facts, FTaskMoment& Out)
	{
		for (int32 Day = Out.Day(); Day < Out.Day() + 366; ++Day)
		{
			for (int32 Weather = 0; Weather < 6; ++Weather)
			{
				for (int32 Minute = 0; Minute < 1440; Minute += 30)
				{
					const FTaskMoment M = MomentAt(Day, Minute, Weather);
					if (M.Minute > Out.Minute && When.IsTrue(M, &Facts))
					{
						Out = M;
						return true;
					}
				}
			}
		}
		return false;
	}
}

// --- the small world

float FTestTaskWorld::SpeedOf(FName Vehicle)
{
	// average over village and mountain road, km/h
	static const TMap<FName, float> Speeds = {
		{ TEXT("fendt"), 28 }, { TEXT("ape50"), 32 }, { TEXT("haflinger"), 38 }, { TEXT("vespa"), 42 }, { TEXT("fiat126"), 44 }, { TEXT("fiat500"), 45 }, { TEXT("panda_4x4"), 46 },
		{ TEXT("suzuki_sj"), 46 }, { TEXT("vw_t3_syncro"), 42 }, { TEXT("golf2"), 50 }, { TEXT("golf_gti"), 54 }, { TEXT("puch_g"), 48 }, { TEXT("audi_rs6"), 58 }, { TEXT("delta_integrale"), 58 }, { TEXT("skyline_r33"), 58 } };
	const float* Found = Speeds.Find(Vehicle);
	return (Found ? *Found : 50) / 3.6f;
}

bool FTestTaskWorld::Go(const FVector2D& To, float MetresPerSecond, float Seconds, float Near)
{
	const double Straight = FVector2D::Distance(Me, To);
	if (Straight <= Near)
	{
		MyVelocity = FVector2D::ZeroVector;
		return true;
	}
	// straight on, but as slowly as the way by road takes
	const double Way = Straight > 80 && Road ? FMath::Max(double(Road(Me, To)), Straight) : Straight;
	const double Step = double(MetresPerSecond) * Seconds * Straight / Way;
	const FVector2D Direction = (To - Me) * (1 / Straight);
	MyVelocity = Direction * MetresPerSecond;
	Me = Step >= Straight ? To : Me + Direction * Step;
	return FVector2D::Distance(Me, To) <= Near;
}

void FTestTaskWorld::SkipMinutes(int32 Minutes)
{
	const FTaskMoment Next = MomentAt(int32((Clock.Minute + Minutes) / 1440), int32((Clock.Minute + Minutes) % 1440), 0);
	Clock = Next;
	PlayedMinutes = 0;
}

void FTestTaskWorld::Move(float Seconds)
{
	PlayedMinutes += double(Seconds) * ClockSpeed / 60;
	Clock.Minute += int64(PlayedMinutes);
	PlayedMinutes -= double(int64(PlayedMinutes));
	for (FThing& Thing : Things)
	{
		const FName How = Thing.Prop.Behaviour;
		if (How == TEXT("flee") || How == TEXT("lead"))
		{
			const FTaskCourse* Course = Data->Courses.Find(Thing.Prop.Course);
			const FVector2D To = Course ? Course->Points[Thing.CoursePoint % Course->Points.Num()] : Thing.Prop.At + FVector2D(400, 0);
			// who flees is a little slower than the player, who knows no speed limit
			const float Speed = How == TEXT("flee") ? 9.f : 7.f;
			const double Far = FVector2D::Distance(Thing.At, To);
			if (Far < 3)
			{
				Thing.CoursePoint += 1;
			}
			else if (How == TEXT("lead") || FVector2D::Distance(Me, Thing.At) < 80)
			{
				Thing.At = Thing.At + (To - Thing.At) * FMath::Min(1.0, double(Speed * Seconds) / Far);
			}
		}
	}
	for (FCar& Car : Cars)
	{
		const FVector2D To = Car.Order.bFollow ? Me : Car.Order.To;
		const double Far = FVector2D::Distance(Car.At, To);
		const float Speed = Car.Order.Kind == TEXT("Officer") ? 1.8f : 15;
		if (Far > (Car.Order.bFollow ? 2.0 : 0.5) && !bUnitsStuck)
		{
			Car.At = Car.At + (To - Car.At) * FMath::Min(1.0, double(Speed * Seconds) / Far);
		}
	}
}

int32 FTestTaskWorld::Place(const FTaskProp& Prop)
{
	FThing Thing;
	Thing.Id = ++LastId;
	Thing.Prop = Prop;
	Thing.At = Prop.At;
	Things.Add(Thing);
	return LastId;
}

bool FTestTaskWorld::Where(int32 Handle, FVector2D& Out) const
{
	for (const FThing& Thing : Things)
	{
		if (Thing.Id == Handle && !bThingsVanish)
		{
			Out = Thing.At;
			return true;
		}
	}
	return false;
}

void FTestTaskWorld::Remove(int32 Handle)
{
	for (int32 i = 0; i < Things.Num(); ++i)
	{
		if (Things[i].Id == Handle)
		{
			Things.RemoveAt(i);
			return;
		}
	}
}

void FTestTaskWorld::LendVehicle(FName Task, FName Vehicle, const FVector2D& Near)
{
	Lent += 1;
	Riding = Vehicle;
}

void FTestTaskWorld::ReportCrime(const FTaskCrime& Crime, const FVector2D& At)
{
	Crimes += 1;
	CrimeKinds.Add(Crime.Kind);
}

FName FTestTaskWorld::HookState(FName Hook) const
{
	const FName* State = Hooks.Find(Hook);
	return State ? *State : FName(TEXT("none"));
}

void FTestTaskWorld::ChangeOpinion(FName Person, float Opinion, float InTown)
{
	Opinions.FindOrAdd(Person) += Opinion;
	TownOpinion += InTown;
}

bool FTestTaskWorld::WherePerson(FName Person, FVector2D& Out) const
{
	if (const FVector2D* At = Persons.Find(Person); At && !bPeopleAway)
	{
		Out = *At;
		return true;
	}
	return false;
}

int32 FTestTaskWorld::Send(const FUnitOrder& Order)
{
	FCar Car;
	Car.Id = ++LastId;
	Car.Order = Order;
	Car.At = Order.From;
	Cars.Add(Car);
	SentKinds.Add(Order.Kind);
	return LastId;
}

void FTestTaskWorld::Change(int32 Unit, const FUnitOrder& Order)
{
	for (FCar& Car : Cars)
	{
		if (Car.Id == Unit)
		{
			const FName Kind = Car.Order.Kind;
			Car.Order = Order;
			Car.Order.Kind = Kind;
		}
	}
}

FUnitSeen FTestTaskWorld::Get(int32 Unit) const
{
	FUnitSeen Out;
	Out.bLost = true;
	for (const FCar& Car : Cars)
	{
		if (Car.Id == Unit)
		{
			Out.At = Car.At;
			Out.bLost = bUnitsStuck;
			Out.bThere = !bUnitsStuck && FVector2D::Distance(Car.At, Car.Order.bFollow ? Me : Car.Order.To) < 6;
			Out.bSeesPlayer = !bHidden;
		}
	}
	return Out;
}

void FTestTaskWorld::Dismiss(int32 Unit)
{
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		if (Cars[i].Id == Unit)
		{
			Cars.RemoveAt(i);
			return;
		}
	}
}

bool FTestTaskWorld::FindBlock(const FVector2D& From, const FVector2D& Velocity, float Near, float Far, FVector2D& Out) const
{
	const double Speed = Velocity.Size();
	Out = From + Velocity * (Speed > 1 ? double(Near + Far) / 2 / Speed : 0);
	return Speed > 1;
}

void FTestTaskWorld::SetBlock(const FVector2D& At, FName What, bool bClosed)
{
	Blocks += bClosed ? 1 : -1;
	MostBlocks = FMath::Max(MostBlocks, Blocks);
	if (bClosed)
	{
		BlockKinds.Add(What);
	}
}

// --- a game and somebody who plays it

/** What the player does wrong on purpose, once, at one step */
enum class EMistake : uint8
{
	None,
	/** Stands still until the time is over */
	Idle,
	/** Drives into everything */
	Wreck,
	/** Leaves what he guards, lets go whom he follows */
	Leave,
	/** Drives up to the bumper */
	Close,
	/** Loses the vehicle */
	Vehicle,
	Arrested,
	Hospital,
	/** The thing he needs falls out of the world */
	Vanish,
	/** Saves and loads into another game in the middle of every step */
	SaveLoad
};

struct FTaskChecks::FGame
{
	FTestTaskWorld World;
	FHoamatMoney Money;
	TUniquePtr<FTaskRunner> Runner;
	const FTaskData& Data;

	/** At which step and which half the mistake happens; below zero: everywhere */
	EMistake Mistake = EMistake::None;
	int32 MistakeAt = -1;
	bool bMistakeSecond = false;
	bool bAgainAndAgain = false;
	bool bMistakeDone = false;
	bool bSide = false;
	/** The fullest a limit became, 1 is the limit, and where */
	float Tightest = 0;
	FString TightestAt;
	float Played = 0;
	float Dwell = 0;
	int32 DwellAt = 0;
	int32 SavedAt = -1;
	TArray<FTaskNews> AllNews;
	FString Stuck;

	FGame(const FTaskData& InData, const FString& Economy, FTaskRoad InRoad) : Data(InData)
	{
		TArray<FString> Problems;
		World.Data = &InData;
		World.Road = InRoad;
		World.Clock = MomentAt(9500, 600, 0);
		Money.Read(Economy, Problems);
		Runner = MakeUnique<FTaskRunner>();
		Runner->Init(Data, World, World, Money);
	}

	bool Heard(ETaskNews Kind) const
	{
		for (const FTaskNews& News : AllNews)
		{
			if (News.Kind == Kind)
			{
				return true;
			}
		}
		return false;
	}

	FName ReasonOf(ETaskNews Kind) const
	{
		for (const FTaskNews& News : AllNews)
		{
			if (News.Kind == Kind)
			{
				return News.Reason;
			}
		}
		return FName();
	}

	const FTaskPlace* PlaceOf(const FTaskStep& Step) const { return Data.Place(Step.At); }

	float Speed(double Far) const
	{
		return Far < 60 ? 2.5f : FTestTaskWorld::SpeedOf(World.Riding.IsNone() ? FName(TEXT("golf2")) : World.Riding);
	}

	bool GoTo(const FVector2D& To, float Near) { return World.Go(To, Speed(FVector2D::Distance(World.Me, To)), Frame, Near); }

	/** Goes to something and uses it */
	void UseNearest(const FTaskStepRun& On)
	{
		int32 Best = 0;
		FVector2D BestAt;
		float Seconds = 2;
		for (const FTestTaskWorld::FThing& Thing : World.Things)
		{
			if (On.Handles.Contains(Thing.Id) && (Best == 0 || FVector2D::Distance(Thing.At, World.Me) < FVector2D::Distance(BestAt, World.Me)))
			{
				Best = Thing.Id;
				BestAt = Thing.At;
				Seconds = Thing.Prop.Seconds;
			}
		}
		if (Best == 0 || !GoTo(BestAt, 1.5f))
		{
			return;
		}
		if (DwellAt != Best)
		{
			DwellAt = Best;
			// getting out and walking up to it
			Dwell = Seconds + 1.5f;
		}
		Dwell -= Frame;
		if (Dwell <= 0)
		{
			Runner->Use(Best);
			DwellAt = 0;
		}
	}

	void Act(const FTaskStep& Step, const FTaskStepRun& On)
	{
		const FTaskPlace* Place = PlaceOf(Step);
		switch (Step.Kind->Goal)
		{
		case ETaskGoal::Reach:
			World.Riding = Step.Vehicle.IsNone() ? World.Riding : Step.Vehicle;
			GoTo(Place->At, 2);
			break;
		case ETaskGoal::Use:
			UseNearest(On);
			break;
		case ETaskGoal::Carry:
			if (const FName Needed = Data.Thing(Step.What).Vehicle; !Needed.IsNone())
			{
				World.Riding = Needed;
				GoTo(Place->At, 2);
			}
			else
			{
				UseNearest(On);
			}
			break;
		case ETaskGoal::Bring:
			for (FTestTaskWorld::FThing& Thing : World.Things)
			{
				if (On.Handles.Contains(Thing.Id))
				{
					const bool bTow = Thing.Prop.Behaviour == TEXT("tow");
					if (!bTow && FVector2D::Distance(World.Me, Thing.At) > 25)
					{
						GoTo(Thing.At, 2);
						return;
					}
					if (bTow && FVector2D::Distance(World.Me, Thing.At) > 6 && !World.Go(Thing.At, 12, Frame, 6))
					{
						return;
					}
					// goats go together, cars one after the other
					World.Go(Thing.Prop.To, bTow ? 7.f : Thing.Prop.Behaviour == TEXT("push") ? 0.8f : 1.1f, Frame, 1);
					if (bTow)
					{
						Thing.At = World.Me;
						return;
					}
					for (FTestTaskWorld::FThing& Other : World.Things)
					{
						if (On.Handles.Contains(Other.Id))
						{
							const double Far = FVector2D::Distance(Other.At, World.Me);
							Other.At = Far < 1.5 ? World.Me : Other.At + (World.Me - Other.At) * FMath::Min(1.0, 1.4 * Frame / Far);
						}
					}
					return;
				}
			}
			break;
		case ETaskGoal::Stay:
			if (On.Handles.Num() > 0)
			{
				UseNearest(On);
			}
			else
			{
				GoTo(Place->At, 3);
			}
			break;
		case ETaskGoal::Follow:
		case ETaskGoal::Catch:
			if (!On.bBegun)
			{
				GoTo(Place->At, 5);
				return;
			}
			for (const FTestTaskWorld::FThing& Thing : World.Things)
			{
				if (On.Handles.Contains(Thing.Id))
				{
					const bool bFollow = Step.Kind->Goal == ETaskGoal::Follow;
					const double Far = FVector2D::Distance(World.Me, Thing.At);
					if (!bFollow || Far > 45)
					{
						World.Go(Thing.At, 12, Frame, bFollow ? 40 : 2);
					}
				}
			}
			break;
		case ETaskGoal::Course:
			World.Riding = Step.Vehicle.IsNone() ? World.Riding : Step.Vehicle;
			{
				// the points of a course lie on the road, only the first one may be far away
				const FVector2D To = On.Spots[FMath::Min(On.Done, On.Spots.Num() - 1)];
				const FTaskRoad Normal = World.Road;
				if (On.Done > 0)
				{
					World.Road = nullptr;
				}
				World.Go(To, FTestTaskWorld::SpeedOf(World.Riding) / (On.Done > 0 ? 1.2f : 1.f), Frame, 2);
				World.Road = Normal;
			}
			break;
		case ETaskGoal::Talk:
			if (Step.bHomes)
			{
				UseNearest(On);
			}
			else
			{
				World.Persons.Add(Step.Person, Place->At + FVector2D(3, 0));
				if (GoTo(Place->At, 3) && !World.bPeopleAway)
				{
					Runner->Talked(Step.Person);
				}
			}
			break;
		case ETaskGoal::Wait:
			if (!Place || GoTo(Place->At, 3))
			{
				// lies down until then
				World.SkipMinutes((Step.Until - World.Clock.MinuteOfDay() + 1440) % 1440);
			}
			break;
		case ETaskGoal::Event:
			// somebody else does it, after a while
			if (On.Seconds > 5)
			{
				Runner->Happened(Step.Event, Runner->Running()[0].Cause.About, World.Me);
			}
			break;
		case ETaskGoal::Hide:
			if (Place)
			{
				GoTo(Place->At, 3);
			}
			break;
		}
	}

	/** False: he does nothing sensible this frame */
	bool Blunder(const FTaskRun& Run, const FTaskStep& Step)
	{
		const bool bHere = MistakeAt < 0 || (Run.Index == MistakeAt && Run.bSecond == bMistakeSecond);
		if (Mistake == EMistake::None || !bHere || (bMistakeDone && !bAgainAndAgain))
		{
			return true;
		}
		const FTaskStepRun& On = Run.Main;
		const ETaskGoal Goal = Step.Kind->Goal;
		const bool bLimit = Step.MaxMinutes > 0 && Goal != ETaskGoal::Stay && Goal != ETaskGoal::Follow && Goal != ETaskGoal::Hide;
		if ((Mistake == EMistake::Arrested && Step.MaxMinutes <= 0 && Goal != ETaskGoal::Follow && Goal != ETaskGoal::Catch && Goal != ETaskGoal::Stay) || (Mistake == EMistake::Idle && !bLimit) || (Mistake == EMistake::Leave && Goal != ETaskGoal::Stay && Goal != ETaskGoal::Follow && Goal != ETaskGoal::Catch))
		{
			return true;
		}
		switch (Mistake)
		{
		case EMistake::Idle:
			bMistakeDone |= On.Seconds < 1 && Heard(ETaskNews::Again);
			// once is enough: then he drives on
			return bMistakeDone || !On.bBegun;
		case EMistake::Wreck:
			if (On.bBegun)
			{
				Runner->Bump(150);
				Runner->Bump(150);
				bMistakeDone = true;
			}
			return true;
		case EMistake::Leave:
			if (On.bBegun)
			{
				World.Me = PlaceOf(Step)->At + FVector2D(900, 0);
				bMistakeDone |= Heard(ETaskNews::Again);
				return bMistakeDone;
			}
			return true;
		case EMistake::Close:
			if (On.bBegun && On.Handles.Num() > 0)
			{
				FVector2D At;
				if (World.Where(On.Handles[0], At))
				{
					World.Me = At;
				}
				bMistakeDone |= Heard(ETaskNews::Again);
				return bMistakeDone;
			}
			return true;
		case EMistake::Vehicle:
			bMistakeDone = true;
			Runner->VehicleLost(Data.Thing(Step.What).Vehicle.IsNone() ? Run.Def->Vehicle : Data.Thing(Step.What).Vehicle);
			return false;
		case EMistake::Arrested:
		case EMistake::Hospital:
			if (On.bBegun)
			{
				bMistakeDone = true;
				Runner->Interrupted(Mistake == EMistake::Arrested ? TEXT("arrest") : TEXT("hospital"));
				return false;
			}
			return true;
		case EMistake::Vanish:
			World.bThingsVanish = On.bBegun && Played < 40;
			if (On.bBegun && Played >= 40)
			{
				bMistakeDone = true;
				World.bThingsVanish = false;
			}
			return true;
		case EMistake::SaveLoad:
		{
			const int32 Now = Run.Index * 100 + (Run.bSecond ? 10000 : 0) + Run.Main.Done;
			if (Now != SavedAt)
			{
				SavedAt = Now;
				const auto Saved = MakeShared<FJsonObject>();
				Runner->Save(*Saved);
				const FString Saying = Write(Saved);
				const int32 Things = World.Things.Num();
				TUniquePtr<FTaskRunner> Other = MakeUnique<FTaskRunner>();
				Other->Init(Data, World, World, Money);
				for (const FTaskRun& Each : Runner->Running())
				{
					for (const TArray<int32>* Handles : { &Each.Main.Handles, &Each.Side.Handles })
					{
						for (const int32 Handle : *Handles)
						{
							World.Remove(Handle);
						}
					}
				}
				Other->Load(Parse(Saying).Get());
				const auto Again = MakeShared<FJsonObject>();
				Other->Save(*Again);
				if (Write(Again) != Saying)
				{
					Stuck = TEXT("the saved text is different after loading");
				}
				if (World.Things.Num() != Things)
				{
					Stuck = TEXT("other things in the world after loading: ") + FString::FromInt(World.Things.Num()) + TEXT(" instead of ") + FString::FromInt(Things);
				}
				Runner = MoveTemp(Other);
				DwellAt = 0;
				return false;
			}
			return true;
		}
		default:
			return true;
		}
	}

	/** Plays until the task ends or waits for a talk. False: nothing went on for too long. */
	bool Play(FName Id, float MostSeconds = 10800)
	{
		const float Begin = Played;
		while (Played - Begin < MostSeconds && Stuck.IsEmpty())
		{
			const FTaskRun* Run = Runner->FindRun(Id);
			if (!Run || Run->bTurn)
			{
				return true;
			}
			const FTaskStep* Step = Runner->CurrentStep(*Run);
			const FString Label = Id.ToString() + (Run->bSecond ? TEXT(" ") + Run->Path.ToString() : FString()) + TEXT(" step ") + FString::FromInt(Run->Index) + TEXT(" ") + Step->Do.ToString();
			if (Blunder(*Run, *Step))
			{
				if (bSide && Run->bSideOpen)
				{
					Act(Run->Def->Side, Run->Side);
				}
				else
				{
					Act(*Step, Run->Main);
				}
			}
			World.Move(Frame);
			Runner->Tick(Frame);
			Played += Frame;
			if (const FTaskRun* Now = Runner->FindRun(Id); Now && !Now->bTurn)
			{
				const FTaskStep* Then = Runner->CurrentStep(*Now);
				const bool bLimit = Then == Step && Step->MaxMinutes > 0 && Step->Kind->Goal != ETaskGoal::Stay && Step->Kind->Goal != ETaskGoal::Follow;
				const float Full = bLimit ? Now->Main.Seconds / (60 * Step->MaxMinutes) : 0;
				if (Full > Tightest)
				{
					Tightest = Full;
					TightestAt = Label;
				}
				Stuck = Stuck.IsEmpty() && Played - Begin >= MostSeconds ? TEXT("nothing goes on at ") + Label : Stuck;
			}
			for (const FTaskNews& News : Runner->News)
			{
				AllNews.Add(News);
			}
			Runner->News.Reset();
		}
		return false;
	}
};

const FString& FTaskChecks::File(const TCHAR* Label) const
{
	static const FString None;
	for (const TPair<FString, FString>& One : Files)
	{
		if (One.Key == Label)
		{
			return One.Value;
		}
	}
	return None;
}

void FTaskChecks::Fail(const FString& What) { Failures.Add(What); }

void FTaskChecks::Check(bool bGood, const FString& What)
{
	if (!bGood)
	{
		Failures.Add(What);
	}
}

void FTaskChecks::Run(const FTaskFiles& InFiles, FTaskRoad InRoad)
{
	Files = InFiles;
	Road = InRoad;
	for (const TPair<FString, FString>& One : Files)
	{
		Data.AddFile(One.Key, One.Value);
	}
	Data.Finish();
	for (const FString& Problem : Data.Problems)
	{
		Fail(TEXT("data: ") + Problem);
	}
	if (Data.Problems.Num() > 0)
	{
		return;
	}
	CheckData();
	CheckTimes();
	CheckJobs();
	CheckEvents();
	CheckStories();
	CheckMoney();
	CheckPolice();
	CheckRepair();
	CheckSpeed();
}

void FTaskChecks::CheckData()
{
	int32 Jobs = 0, Stories = 0;
	FHoamatMoney Money;
	TArray<FString> Problems;
	Money.Read(File(TEXT("economy.json")), Problems);
	for (const FTaskDef& Task : Data.Tasks)
	{
		const FString Id = Task.Id.ToString();
		(Task.bStory ? Stories : Jobs) += 1;
		Check(!Task.Title.De.IsEmpty() && !Task.Title.It.IsEmpty() && !Task.Title.En.IsEmpty(), Id + TEXT(": the title is not in three languages"));
		for (const FName& Perk : { Task.Reward.Perk, Task.MischiefPerk })
		{
			Check(Perk.IsNone() || Money.PerkInfo(Perk), Id + TEXT(": unknown perk ") + Perk.ToString());
		}
		Check(Task.Reward.Extra.IsEmpty() || !Task.Reward.Perk.IsNone(), Id + TEXT(": the extra reward \"") + Task.Reward.Extra + TEXT("\" has no perk"));
		Check(Task.bStory || Task.MischiefTownOpinion == 0 || Task.bHasSide, Id + TEXT(": the mischief cannot be played"));
		if (Task.bHasSide)
		{
			Check(!Task.SideText.De.IsEmpty() && !Task.SideText.It.IsEmpty(), Id + TEXT(": the mischief has no German or Italian text"));
		}
	}
	for (const TPair<FName, FTaskStepKind>& Kind : Data.Kinds)
	{
		Check(!Kind.Value.Text.De.IsEmpty() && !Kind.Value.Text.It.IsEmpty() && !Kind.Value.Text.En.IsEmpty(), Kind.Key.ToString() + TEXT(": text missing"));
	}
	for (const TCHAR* Reason : { TEXT("time"), TEXT("damage"), TEXT("away"), TEXT("lost"), TEXT("noticed"), TEXT("vehicle"), TEXT("arrest"), TEXT("hospital") })
	{
		Check(Data.Word(FName(*(FString(TEXT("fail_")) + Reason))) != nullptr, FString(TEXT("no text for failing by ")) + Reason);
	}
	Report.Add(FString::FromInt(Jobs) + TEXT(" jobs, ") + FString::FromInt(Stories) + TEXT(" stories, ") + FString::FromInt(Data.Kinds.Num()) + TEXT(" kinds of steps, ")
		+ FString::FromInt(Data.Things.Num()) + TEXT(" things, ") + FString::FromInt(Data.Places.Num()) + TEXT(" places"));
}

void FTaskChecks::CheckTimes()
{
	// a year in half hours, each with the weather that is usual then
	FTestTaskWorld Facts;
	for (const FTaskDef& Task : Data.Tasks)
	{
		if (Task.bStory)
		{
			continue;
		}
		int32 HalfHours = 0;
		for (int32 Day = 9500; Day < 9865; ++Day)
		{
			const FName Season = SeasonOf(Day % 365);
			const int32 Weather = Day % 10 < 6 ? 0 : Day % 10 < 8 ? 1 : Season == TEXT("winter") ? 3 : 2;
			for (int32 Minute = 0; Minute < 1440; Minute += 30)
			{
				HalfHours += Task.When.IsTrue(MomentAt(Day, Minute, Weather), &Facts) ? 1 : 0;
			}
		}
		if (HalfHours == 0)
		{
			Fail(Task.Id.ToString() + TEXT(": its time never comes"));
		}
		else if (HalfHours < 200)
		{
			Remarks.Add(Task.Id.ToString() + TEXT(": possible in only ") + FString::FromInt(HalfHours / 2) + TEXT(" hours of a year"));
		}
	}
}

void FTaskChecks::CheckJobs()
{
	struct FTight
	{
		FString Saying;
		float Full = 0;
	};
	TArray<FTight> Tight;
	int32 NoFail = 0;
	FString NoFailNames;
	float Sum = 0;
	int32 Count = 0;

	const auto Happen = [](FGame& Game, const FTaskDef& Task)
	{
		if (!Task.On.Event.IsNone())
		{
			Game.Runner->Happened(Task.On.Event, Task.On.About.IsNone() ? FName(TEXT("something")) : Task.On.About, FVector2D(-1700, 17500), TEXT("somebody"));
		}
	};
	const auto Begin = [&](FGame& Game, const FTaskDef& Task)
	{
		if (!FindMoment(Task.When, Game.World, Game.World.Clock))
		{
			return false;
		}
		// the giver is where the first step is, or at home
		const FTaskPlace* First = Data.Place(Task.Steps[0].At);
		Game.World.Me = First ? First->At + FVector2D(20, 0) : SquareOf(Data);
		Game.World.Riding = NAME_None;
		Played += 1;
		Happen(Game, Task);
		return Game.Runner->Offers(Game.Runner->GiverOf(Task.Id)).Contains(Task.Id) && Game.Runner->Start(Task.Id);
	};

	for (const FTaskDef& Task : Data.Tasks)
	{
		if (Task.bStory)
		{
			continue;
		}
		const FString Id = Task.Id.ToString();
		// 1. as it is meant, 2. with the mischief, 3. saved and loaded at every step, 4. nobody there, 5. things vanish
		for (int32 Way = 0; Way < 5; ++Way)
		{
			FGame Game(Data, File(TEXT("economy.json")), Road);
			Game.bSide = Way == 1;
			Game.Mistake = Way == 2 ? EMistake::SaveLoad : Way == 4 ? EMistake::Vanish : EMistake::None;
			Game.bAgainAndAgain = Way == 2;
			Game.World.bPeopleAway = Way == 3;
			if (Way == 1 && !Task.bHasSide)
			{
				continue;
			}
			static const TCHAR* Labels[] = { TEXT(" (good)"), TEXT(" (mischief)"), TEXT(" (saved and loaded)"), TEXT(" (nobody there)"), TEXT(" (things vanish)") };
			if (!Begin(Game, Task))
			{
				Fail(Id + Labels[Way] + TEXT(": does not start"));
				break;
			}
			const int64 Before = Game.Money.Balance();
			Game.Play(Task.Id);
			const FString Why = !Game.Stuck.IsEmpty() ? Game.Stuck : Game.Heard(ETaskNews::Failed) ? TEXT("failed by ") + Game.ReasonOf(ETaskNews::Failed).ToString() + TEXT(", fullest limit ") + Game.TightestAt + TEXT(" ") + Digits(Game.Tightest * 100, 0) + TEXT(" %") : TEXT("no end");
			Check(Game.Heard(ETaskNews::Done), Id + Labels[Way] + TEXT(": ") + Why);
			Check(Game.World.Things.Num() == 0, Id + Labels[Way] + TEXT(": leaves things behind"));
			if (!Game.Heard(ETaskNews::Done))
			{
				continue;
			}
			const float Euro = Task.Reward.Euro * (Way == 1 ? Task.MischiefFactor : 1);
			Check(Game.Money.Balance() - Before == FMath::RoundToInt32(Euro * 100), Id + Labels[Way] + TEXT(": wrong pay"));
			Check(!Game.Runner->Start(Task.Id), Id + TEXT(": can be done twice at once"));
			if (Way == 0)
			{
				Sum += Game.Played;
				Count += 1;
				if (Game.Tightest > 0.8f)
				{
					Tight.Add({ Game.TightestAt + TEXT(": ") + Digits(Game.Tightest * 100, 0) + TEXT(" % of the time at an average speed"), Game.Tightest });
				}
			}
			if (Way == 1)
			{
				Check(Game.World.TownOpinion == Task.MischiefTownOpinion, Id + TEXT(" (mischief): the village does not notice"));
				Check(Task.Side.Crime.Kind.IsNone() || Game.World.Crimes > 0, Id + TEXT(" (mischief): no crime reported"));
			}
		}
		// every way to fail, at every step that has it
		bool bCanFail = false;
		for (int32 i = 0; i < Task.Steps.Num(); ++i)
		{
			const FTaskStep& Step = Task.Steps[i];
			const ETaskGoal Goal = Step.Kind->Goal;
			TArray<TPair<EMistake, FName>> Ways;
			const bool bWhile = Goal == ETaskGoal::Stay || Goal == ETaskGoal::Follow;
			if (Step.MaxMinutes > 0 && !bWhile) { Ways.Add({ EMistake::Idle, TEXT("time") }); }
			if (Step.MaxDamage > 0) { Ways.Add({ EMistake::Wreck, TEXT("damage") }); }
			if (Goal == ETaskGoal::Stay) { Ways.Add({ EMistake::Leave, TEXT("away") }); }
			if (Goal == ETaskGoal::Follow) { Ways.Add({ EMistake::Leave, TEXT("lost") }); Ways.Add({ EMistake::Close, TEXT("noticed") }); }
			if (Goal == ETaskGoal::Catch) { Ways.Add({ EMistake::Leave, TEXT("lost") }); }
			if (Goal == ETaskGoal::Carry && !Data.Thing(Step.What).Vehicle.IsNone()) { Ways.Add({ EMistake::Vehicle, TEXT("vehicle") }); }
			if (Step.MaxMinutes > 0 || bWhile || Goal == ETaskGoal::Catch) { Ways.Add({ EMistake::Arrested, TEXT("arrest") }); Ways.Add({ EMistake::Hospital, TEXT("hospital") }); }
			for (const TPair<EMistake, FName>& Way : Ways)
			{
				bCanFail = true;
				FGame Game(Data, File(TEXT("economy.json")), Road);
				Game.Mistake = Way.Key;
				Game.MistakeAt = i;
				if (!Begin(Game, Task))
				{
					continue;
				}
				Game.Play(Task.Id);
				const FString Label = Id + TEXT(" step ") + FString::FromInt(i) + TEXT(", should fail by ") + Way.Value.ToString();
				if (!Game.Heard(ETaskNews::Failed))
				{
					Fail(Label + TEXT(": ") + (Game.Stuck.IsEmpty() ? FString(TEXT("does not fail")) : Game.Stuck));
					continue;
				}
				Check(Game.ReasonOf(ETaskNews::Failed) == Way.Value, Label + TEXT(": fails by ") + Game.ReasonOf(ETaskNews::Failed).ToString());
				Check(Game.World.Things.Num() == 0, Label + TEXT(": leaves things behind"));
				// and it can be tried again
				Game.World.Clock.Minute += 1440;
				Happen(Game, Task);
				Check(FindMoment(Task.When, Game.World, Game.World.Clock) && !Game.Runner->WhyNot(Task.Id), Label + TEXT(": no second chance"));
			}
		}
		Check(Task.Failed.IsEmpty() || (!Task.Failed.De.IsEmpty() && !Task.Failed.It.IsEmpty() && !Task.Failed.Dialect.IsEmpty()), Id + TEXT(": the text for failing misses a language"));
		if (!bCanFail)
		{
			NoFail += 1;
			NoFailNames += (NoFailNames.IsEmpty() ? TEXT("") : TEXT(", ")) + Id;
		}
	}
	Tight.Sort([](const FTight& A, const FTight& B) { return A.Full > B.Full; });
	for (const FTight& One : Tight)
	{
		Remarks.Add(TEXT("tight: ") + One.Saying);
	}
	if (NoFail > 0)
	{
		Remarks.Add(FString::FromInt(NoFail) + TEXT(" jobs cannot fail, although fails_when says so (it is only words): ") + NoFailNames);
	}
	Report.Add(TEXT("a job takes ") + Digits(Sum / 60 / float(FMath::Max(1, Count))) + TEXT(" played minutes on average"));
}

// --- stories with their talks

namespace
{
	struct FTestTalk
	{
		FName Id, Person, Story;
		FTaskCondition When;
		int32 Priority = 0;
		FName Repeat = TEXT("always");
		FObject Nodes;
		FString Start;
	};

	/** The talks as HoamatPeople plays them, as far as the stories need it */
	struct FTestTalks
	{
		TArray<FTestTalk> All;
		TMap<FName, int32> Last;
		TMap<FName, int32> Times;
		TArray<FString> Problems;

		void Read(const FString& Json)
		{
			const FObject Root = Parse(Json);
			if (!Root.IsValid())
			{
				Problems.Add(TEXT("dialogues not readable"));
				return;
			}
			for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("dialogues")))
			{
				const FJsonObject& From = *Entry->AsObject();
				FTestTalk Talk;
				Talk.Id = Name(From, TEXT("id"));
				Talk.Story = Name(From, TEXT("_story"));
				const TArray<FName> Who = Names(*Object(From, TEXT("who")), TEXT("person"));
				Talk.Person = Who.Num() > 0 ? Who[0] : FName();
				if (const FObject When = Object(From, TEXT("when")); When.IsValid())
				{
					Talk.When.Read(*When, Talk.Id.ToString(), Problems);
				}
				Talk.Priority = Int(From, TEXT("priority"));
				Talk.Repeat = Name(From, TEXT("repeat"));
				Talk.Nodes = Object(From, TEXT("nodes"));
				Talk.Start = String(From, TEXT("start"));
				All.Add(Talk);
			}
		}

		const FTestTalk* Find(const FString& Id) const
		{
			for (const FTestTalk& Talk : All)
			{
				if (Talk.Id == FName(*Id))
				{
					return &Talk;
				}
			}
			return nullptr;
		}

		/** Talks to a person. Wish: the text of an effect that the answers should lead to, for example active. Returns the id. */
		FName Talk(FTestTaskWorld& World, FName Person, const FString& Wish)
		{
			const FTestTalk* Best = nullptr;
			for (const FTestTalk& One : All)
			{
				const int32* Day = Last.Find(One.Id);
				const bool bAgain = !Day || One.Repeat == TEXT("always") || One.Repeat.IsNone() || (One.Repeat == TEXT("daily") && *Day != World.Clock.Day());
				if (One.Person == Person && bAgain && One.When.IsTrue(World.Clock, &World) && (!Best || One.Priority > Best->Priority))
				{
					Best = &One;
				}
			}
			if (!Best)
			{
				return FName();
			}
			Last.Add(Best->Id, World.Clock.Day());
			Times.FindOrAdd(Best->Id) += 1;
			FString Node = Best->Start;
			for (int32 Steps = 0; !Node.IsEmpty(); ++Steps)
			{
				const FObject At = Object(*Best->Nodes, *Node);
				if (!At.IsValid() || Steps > 30)
				{
					Problems.Add(Best->Id.ToString() + TEXT(": no way on from ") + Node);
					break;
				}
				Effects(World, *At);
				const FValues& Choices = Array(*At, TEXT("choices"));
				if (Choices.Num() == 0)
				{
					Node = String(*At, TEXT("next"));
					continue;
				}
				FObject Chosen;
				for (const TSharedPtr<FJsonValue>& Choice : Choices)
				{
					const FObject One = Choice->AsObject();
					FTaskCondition When;
					if (const FObject Condition = Object(*One, TEXT("when")); Condition.IsValid())
					{
						When.Read(*Condition, Best->Id.ToString(), Problems);
					}
					if (When.IsTrue(World.Clock, &World) && (!Chosen.IsValid() || Write(One.ToSharedRef()).Contains(*(TEXT(":\"") + Wish + TEXT("\"")))))
					{
						Chosen = One;
					}
				}
				if (!Chosen.IsValid())
				{
					Problems.Add(Best->Id.ToString() + TEXT(": no answer possible at ") + Node);
					break;
				}
				Effects(World, *Chosen);
				Node = String(*Chosen, TEXT("next"));
			}
			return Best->Id;
		}

		static void Effects(FTestTaskWorld& World, const FJsonObject& From)
		{
			for (const TSharedPtr<FJsonValue>& Effect : Array(From, TEXT("effects")))
			{
				for (const TCHAR* Kind : { TEXT("hook"), TEXT("flag") })
				{
					if (const FObject Found = Object(*Effect->AsObject(), Kind); Found.IsValid())
					{
						for (const auto& Entry : Found->Values)
						{
							if (FString(Kind) == TEXT("hook"))
							{
								World.SetHook(FName(*Entry.Key), FName(*Entry.Value->AsString()));
							}
							else
							{
								World.SetFlag(FName(*Entry.Key), Entry.Value->AsString());
							}
						}
					}
				}
			}
		}
	};
}

/** Jobs that something begins or ends */
void FTaskChecks::CheckEvents()
{
	int32 Count = 0;
	for (const FTaskDef& Task : Data.Tasks)
	{
		if (Task.On.Event.IsNone())
		{
			continue;
		}
		Count += 1;
		const FString Id = Task.Id.ToString();
		const FName About = Task.On.About.IsNone() ? FName(TEXT("first")) : Task.On.About, Other(TEXT("second"));
		const FName Giver = Task.Giver.IsNone() ? FName(TEXT("owner")) : Task.Giver;
		const FVector2D At(-1700, 17500);
		FGame Game(Data, File(TEXT("economy.json")), Road);
		FTaskRunner& Runner = *Game.Runner;
		Check(FindMoment(Task.When, Game.World, Game.World.Clock), Id + TEXT(": no time for it"));

		Check(!Runner.Offers(FName()).Contains(Task.Id) && !Runner.Start(Task.Id), Id + TEXT(": is offered although nothing happened"));
		Runner.Happened(TEXT("something_else"), About, At, TEXT("owner"));
		Check(!Runner.Offers(FName()).Contains(Task.Id), Id + TEXT(": is offered after another event"));
		Runner.Happened(Task.On.Event, About, At, TEXT("owner"));
		Check(Runner.GiverOf(Task.Id) == Giver && Runner.Offers(Giver).Contains(Task.Id), Id + TEXT(": is not offered by the right person"));
		Check(!Runner.Offers(TEXT("a_stranger")).Contains(Task.Id), Id + TEXT(": a stranger offers it"));
		if (!Task.On.Ends.IsNone())
		{
			Runner.Happened(Task.On.Ends, Other, At);
			Check(!Runner.WhyNot(Task.Id), Id + TEXT(": the offer ends by something that concerns another one"));
			Runner.Happened(Task.On.Ends, About, At);
			Check(Runner.WhyNot(Task.Id) != nullptr, Id + TEXT(": is offered although it is over"));
		}
		if (Task.On.Hours > 0)
		{
			Runner.Happened(Task.On.Event, About, At, TEXT("owner"));
			const int64 Now = Game.World.Clock.Minute;
			Game.World.Clock.Minute = Now + int64(Task.On.Hours * 60) + 1;
			Check(Runner.WhyNot(Task.Id) != nullptr, Id + TEXT(": is offered for ever"));
			Game.World.Clock.Minute = Now;
		}

		// the offer and the running job survive saving; the end counts only for the right one
		const auto SaveAndLoad = [&]
		{
			const auto Saved = MakeShared<FJsonObject>();
			Runner.Save(*Saved);
			Runner.Load(Parse(Write(Saved)).Get());
		};
		Runner.Happened(Task.On.Event, About, At, TEXT("owner"));
		SaveAndLoad();
		Check(Runner.GiverOf(Task.Id) == Giver && Runner.Start(Task.Id), Id + TEXT(": the offer is lost by saving"));
		SaveAndLoad();
		const FTaskStep* Step = Runner.FindRun(Task.Id) ? Runner.CurrentStep(*Runner.FindRun(Task.Id)) : nullptr;
		if (!Step)
		{
			Fail(Id + TEXT(": the running job is lost by saving"));
			continue;
		}
		if (Step->Kind->Goal == ETaskGoal::Event)
		{
			const TArray<FTaskShown> Shown = Runner.Show(TEXT("de"));
			Check(Shown.Num() == 1 && Shown[0].Markers.Num() == 1 && FVector2D::Distance(Shown[0].Markers[0], Step->At.IsNone() ? At : Data.Place(Step->At)->At) < 1, Id + TEXT(": no marker where it happened"));
			Runner.Happened(Step->Event, Other, At);
			Runner.Tick(0.1f);
			Check(Runner.FindRun(Task.Id) != nullptr, Id + TEXT(": ends by something that concerns another one"));
			Runner.Happened(Step->Event, About, At);
			// just before the next frame somebody saves
			SaveAndLoad();
			const int64 Before = Game.Money.Balance();
			Runner.Tick(0.1f);
			if (Task.Steps.Num() == 1)
			{
				Check(!Runner.FindRun(Task.Id) && Game.Money.Balance() - Before == FMath::RoundToInt32(Task.Reward.Euro * 100), Id + TEXT(": is not paid when it is over"));
				Check(Task.Reward.Opinion == 0 || Game.World.Opinions.Contains(Giver), Id + TEXT(": the wrong person is grateful"));
			}
		}
	}
	for (const FTaskDef& Task : Data.Tasks)
	{
		if (Task.On.Event.IsNone() || Task.On.Ends.IsNone())
		{
			continue;
		}
		// it is settled by itself, and what happens again is offered again, once
		const FName About = Task.On.About.IsNone() ? FName(TEXT("first")) : Task.On.About;
		FGame Game(Data, File(TEXT("economy.json")), Road);
		FTaskRunner& Runner = *Game.Runner;
		FindMoment(Task.When, Game.World, Game.World.Clock);
		Runner.Happened(Task.On.Event, About, FVector2D(0, 0), TEXT("owner"));
		Runner.Happened(Task.On.Event, About, FVector2D(9, 0), TEXT("owner"));
		const int64 Before = Game.Money.Balance();
		Check(Runner.Start(Task.Id) && Runner.FindRun(Task.Id)->Cause.At.X == 9, Task.Id.ToString() + TEXT(": the second time does not renew the first"));
		Runner.Happened(Task.On.Ends, About, FVector2D(0, 0), FName(), false);
		Check(!Runner.FindRun(Task.Id) && Runner.News.Last().Kind == ETaskNews::Cancelled && Game.Money.Balance() == Before && !Runner.GetHistory(Task.Id), Task.Id.ToString() + TEXT(": is not simply over when it settles itself"));
		Check(Runner.WhyNot(Task.Id) != nullptr, Task.Id.ToString() + TEXT(": is still offered after it settled itself"));
	}
	Report.Add(FString::FromInt(Count) + TEXT(" jobs begin by an event"));
}

void FTaskChecks::CheckStories()
{
	FTestTalks Talks;
	Talks.Read(File(TEXT("dialogues_stories.json")));
	for (const FString& Problem : Talks.Problems)
	{
		Fail(TEXT("talks: ") + Problem);
	}
	float Longest = 0;
	TMap<FName, int32> Heard;

	for (const FTaskDef& Task : Data.Tasks)
	{
		if (!Task.bStory)
		{
			continue;
		}
		const FString Id = Task.Id.ToString();
		const FString Prefix = TEXT("story_") + Id;
		const FTestTalk* Open = Talks.Find(Prefix + TEXT("_open"));
		const FTestTalk* Middle = Talks.Find(Prefix + TEXT("_mid"));
		if (!Open || !Middle)
		{
			Fail(Id + TEXT(": opening or middle talk missing"));
			continue;
		}
		if (Open->Person != Task.Giver)
		{
			Remarks.Add(Id + TEXT(": the hook names ") + Task.Giver.ToString() + TEXT(" as giver, but the opening talk belongs to ") + Open->Person.ToString() + TEXT(" (marker and opinion go to the wrong person)"));
		}
		Check(Middle->Person == Task.TurnPerson, Id + TEXT(": the middle talk belongs to ") + Middle->Person.ToString());

		TArray<TPair<EMistake, FString>> Ways = { { EMistake::None, TEXT("kind") }, { EMistake::None, TEXT("mischief") }, { EMistake::SaveLoad, TEXT("kind") }, { EMistake::SaveLoad, TEXT("mischief") },
			{ EMistake::Vanish, TEXT("kind") }, { EMistake::Vanish, TEXT("mischief") }, { EMistake::Idle, TEXT("kind") }, { EMistake::Wreck, TEXT("kind") }, { EMistake::Leave, TEXT("kind") }, { EMistake::Arrested, TEXT("kind") } };
		bool bFailed = false;
		for (const TPair<EMistake, FString>& Way : Ways)
		{
			const bool bShouldFail = Way.Key == EMistake::Idle || Way.Key == EMistake::Leave || Way.Key == EMistake::Wreck || Way.Key == EMistake::Arrested;
			Talks.Last.Reset();
			FGame Game(Data, File(TEXT("economy.json")), Road);
			Game.World.Me = SquareOf(Data);
			const FString Label = Id + TEXT(" (") + Way.Value + (Way.Key == EMistake::SaveLoad ? TEXT(", saved and loaded)") : Way.Key == EMistake::Vanish ? TEXT(", things vanish)") : bShouldFail ? TEXT(", mistakes)") : TEXT(")"));
			Played += 1;
			if (!FindMoment(Open->When, Game.World, Game.World.Clock))
			{
				Fail(Label + TEXT(": the opening talk never comes"));
				break;
			}
			// first no, and the next day yes
			if (Way.Key == EMistake::None)
			{
				Talks.Talk(Game.World, Open->Person, TEXT("offered"));
				Check(Game.World.HookState(Task.Id) == TEXT("offered"), Label + TEXT(": saying no does not lead to offered"));
				Game.World.Clock.Minute += 1440;
			}
			if (Way.Value == TEXT("mischief") && Talks.Find(Prefix + TEXT("_mem")))
			{
				// the talk for somebody who has broken something before
				Game.World.Memories.Add(Talks.Find(Prefix + TEXT("_mem"))->When.Remembered, 1);
			}
			const FName First = Talks.Talk(Game.World, Open->Person, TEXT("active"));
			Heard.FindOrAdd(First) += 1;
			if (Game.World.HookState(Task.Id) != TEXT("active"))
			{
				Fail(Label + TEXT(": the opening talk does not lead to active"));
				break;
			}
			Game.Runner->Tick(1.1f);
			Check(Game.Runner->FindRun(Task.Id) != nullptr, Label + TEXT(": does not start with the hook"));
			if (const FTestTalk* Hint = Talks.Find(Prefix + TEXT("_hint")))
			{
				Heard.FindOrAdd(Talks.Talk(Game.World, Hint->Person, FString())) += 1;
			}

			const auto PlayOn = [&]() -> bool
			{
				Game.Play(Task.Id);
				if (Game.Heard(ETaskNews::Failed))
				{
					return false;
				}
				if (Game.World.HookState(Task.Id) != TEXT("turn"))
				{
					Fail(Label + TEXT(": does not reach the turn, ") + (Game.Stuck.IsEmpty() ? FString(TEXT("no reason")) : Game.Stuck));
					return false;
				}
				const FName Mid = Talks.Talk(Game.World, Middle->Person, Way.Value);
				Heard.FindOrAdd(Mid) += 1;
				if (Mid != Middle->Id)
				{
					Fail(Label + TEXT(": the middle talk does not come, but ") + Mid.ToString());
					return false;
				}
				Game.Runner->Tick(Frame);
				Game.Play(Task.Id);
				return Game.Heard(ETaskNews::Done);
			};

			Game.Mistake = Way.Key;
			Game.bAgainAndAgain = Way.Key == EMistake::SaveLoad || bShouldFail;
			const bool bDone = PlayOn();
			if (!bShouldFail)
			{
				Check(bDone, Label + TEXT(": no good end, ") + (Game.Stuck.IsEmpty() ? TEXT("failed by ") + Game.ReasonOf(ETaskNews::Failed).ToString() + TEXT(" at ") + Game.TightestAt : Game.Stuck));
				Check(Game.World.HookState(Task.Id) == TEXT("done"), Label + TEXT(": hook is not done"));
				Check(Game.World.Things.Num() == 0, Label + TEXT(": leaves things behind"));
				if (bDone)
				{
					const FName End = Talks.Talk(Game.World, Open->Person, FString());
					const FTestTalk* Wanted = Talks.Find(Prefix + (Way.Value == TEXT("kind") ? TEXT("_good") : TEXT("_mischief")));
					// the end may belong to another person than the opening
					const FName Said = Wanted && Wanted->Person != Open->Person ? Talks.Talk(Game.World, Wanted->Person, FString()) : End;
					Heard.FindOrAdd(Said) += 1;
					Check(Wanted && Said == Wanted->Id, Label + TEXT(": the end talk does not come, but ") + Said.ToString());
					if (const FTestTalk* Echo = Talks.Find(Prefix + TEXT("_echo")))
					{
						FName Second = Talks.Talk(Game.World, Echo->Person, FString());
						// the neighbour may have an end talk first
						Second = Second == Echo->Id ? Second : Talks.Talk(Game.World, Echo->Person, FString());
						Heard.FindOrAdd(Second) += 1;
						Check(Second == Echo->Id, Label + TEXT(": the neighbour says nothing about it"));
					}
				}
				Longest = FMath::Max(Longest, Game.Played);
				if (Way.Key == EMistake::None && Game.Tightest > 0.8f)
				{
					Remarks.Add(TEXT("tight: ") + Game.TightestAt + TEXT(": ") + Digits(Game.Tightest * 100, 0) + TEXT(" % of the time at an average speed"));
				}
				continue;
			}
			if (!Game.Heard(ETaskNews::Failed))
			{
				// this mistake is not possible in this story
				continue;
			}
			bFailed = true;
			Check(Game.World.HookState(Task.Id) == TEXT("failed"), Label + TEXT(": hook is not failed"));
			const FTestTalk* Sad = Talks.Find(Prefix + TEXT("_fail"));
			const FName Said = Sad ? Talks.Talk(Game.World, Sad->Person, FString()) : FName();
			Heard.FindOrAdd(Said) += 1;
			Check(Sad && Said == Sad->Id, Label + TEXT(": the talk about failing does not come"));
			// a second try after some days, also when he had answered in the middle before
			Game.World.SetFlag(FName(*(Id + TEXT("_path"))), TEXT("kind"));
			Game.World.Clock.Minute += int64(Task.AgainDays * 1440) + 1440;
			Game.Runner->Tick(1.1f);
			Check(Game.World.HookState(Task.Id) == TEXT("none"), Label + TEXT(": cannot be tried again"));
			if (FindMoment(Open->When, Game.World, Game.World.Clock))
			{
				Talks.Talk(Game.World, Open->Person, TEXT("active"));
				Game.Mistake = EMistake::None;
				Game.AllNews.Reset();
				Game.Runner->Tick(1.1f);
				Check(PlayOn(), Label + TEXT(": the second try does not work"));
			}
			else
			{
				Fail(Label + TEXT(": no second opening"));
			}
		}
		Check(bFailed, Id + TEXT(": cannot fail, its talk about failing is never heard"));
	}
	for (const FTestTalk& Talk : Talks.All)
	{
		if (!Heard.Contains(Talk.Id))
		{
			Fail(TEXT("talk never heard: ") + Talk.Id.ToString());
		}
	}
	for (const FString& Problem : Talks.Problems)
	{
		Fail(TEXT("talks: ") + Problem);
	}
	Report.Add(FString::FromInt(Talks.All.Num()) + TEXT(" story talks, longest story ") + Digits(Longest / 60) + TEXT(" played minutes without the talks"));
}

// --- money, police, repair

void FTaskChecks::CheckMoney()
{
	TArray<FString> Problems;
	FHoamatMoney Money;
	Check(Money.Read(File(TEXT("economy.json")), Problems) && Problems.Num() == 0, TEXT("economy: not good"));
	const int64 Start = Money.Balance();
	Check(Start > 0, TEXT("economy: a new game begins without money"));
	Check(!Money.Spend(TEXT("test"), int32(Start) + 1) && Money.Balance() == Start, TEXT("economy: more spent than there was"));
	Money.Charge(TEXT("fine"), int32(Start) + 10000);
	Check(Money.Balance() == 0 && Money.Debt() == 10000, TEXT("economy: debt is wrong"));
	Money.Earn(TEXT("job"), 8000);
	Check(Money.Balance() == 4000 && Money.Debt() == 6000, TEXT("economy: half of the pay should go to the debt"));
	Money.Earn(TEXT("job"), 100000);
	Check(Money.Debt() == 0, TEXT("economy: debt not paid"));
	const int32 Pizza = Money.PriceNow(TEXT("pizza"));
	const int64 Before = Money.Balance();
	Money.AddPerk(TEXT("free_pizza"));
	Check(Money.PriceNow(TEXT("pizza")) == 0 && Money.Buy(TEXT("pizza")) && Money.Balance() == Before && Money.PriceNow(TEXT("pizza")) == Pizza, TEXT("economy: free pizza"));
	Money.SetTime(1000);
	Money.AddPerk(TEXT("free_bread"));
	Money.SetTime(1000 + 8 * 1440);
	Check(Money.PriceNow(TEXT("bread")) > 0, TEXT("economy: the free bread never ends"));
	const auto Saved = MakeShared<FJsonObject>();
	Money.Save(*Saved);
	FHoamatMoney Other;
	Other.Read(File(TEXT("economy.json")), Problems);
	Other.Load(Parse(Write(Saved)).Get());
	Check(Other.Balance() == Money.Balance() && Other.Debt() == Money.Debt() && Other.Entries().Num() == Money.Entries().Num(), TEXT("economy: saved is not loaded"));

	double Pay = 0;
	int32 Jobs = 0;
	for (const FTaskDef& Task : Data.Tasks)
	{
		if (!Task.bStory)
		{
			Pay += Task.Reward.Euro;
			Jobs += 1;
		}
	}
	const double Mean = Pay / FMath::Max(1, Jobs);
	Report.Add(TEXT("average pay ") + Digits(Mean) + TEXT(" euro; a wrecked Panda costs ") + Digits(Money.RepairCost(TEXT("panda_4x4"), 100) / 100.0 / Mean) + TEXT(" jobs, an own Ape ")
		+ Digits(Money.Price(TEXT("buy_ape50"))->Cents / 100.0 / Mean) + TEXT(", an own Golf GTI ") + Digits(Money.Price(TEXT("buy_golf_gti"))->Cents / 100.0 / Mean));
}

void FTaskChecks::CheckPolice()
{
	struct FTown
	{
		FTestTaskWorld World;
		FHoamatMoney Money;
		FHoamatPolice Police;
		TArray<FPoliceNews> All;
		int32 Highest = 0;
		float Clocked = 0;

		FTown(const FTaskData& Data, const FString& Economy, const FString& Rules, TArray<FString>& Problems)
		{
			World.Data = &Data;
			World.Me = SquareOf(Data);
			World.Clock = MomentAt(9500, 600, 0);
			Money.Read(Economy, Problems);
			Police.Read(Rules, Data, Problems);
			Police.Init(World, Money);
		}
		bool Do(const TCHAR* Offence, float Severity, bool bCalled = true, float Certainty = 1)
		{
			FPoliceReport In;
			In.Offence = FName(Offence);
			In.At = World.Me;
			In.Severity = Severity;
			In.Certainty = Certainty;
			In.bCalled = bCalled;
			return Police.Report(In, World.Clock.Minute);
		}
		/** Speed in m/s towards the east */
		void Run(float Seconds, float Speed = 0)
		{
			for (float T = 0; T < Seconds; T += Frame)
			{
				World.MyVelocity = FVector2D(Speed, 0);
				World.Me = World.Me + World.MyVelocity * Frame;
				World.Move(Frame);
				FPoliceView View;
				View.Player = World.Me;
				View.Velocity = World.MyVelocity;
				View.Vehicle = World.Riding;
				View.Minute = World.Clock.Minute;
				Police.Tick(Frame, View);
				Clocked += Frame;
				Highest = FMath::Max(Highest, Police.Step());
				for (const FPoliceNews& News : Police.News)
				{
					if (News.Kind == EPoliceNews::Skip)
					{
						World.SkipMinutes(News.Minutes);
					}
					if (News.Kind == EPoliceNews::Move)
					{
						World.Me = World.Data->Place(News.Place)->At;
					}
					All.Add(News);
				}
				Police.News.Reset();
			}
		}
		bool Scene(const TCHAR* Label) const
		{
			for (const FPoliceNews& News : All)
			{
				if (News.Kind == EPoliceNews::Scene && News.Scene == Label)
				{
					return true;
				}
			}
			return false;
		}
		bool Was(EPoliceNews Kind) const
		{
			for (const FPoliceNews& News : All)
			{
				if (News.Kind == Kind)
				{
					return true;
				}
			}
			return false;
		}
	};
	const FString& Economy = File(TEXT("economy.json"));
	const FString& Rules = File(TEXT("police.json"));
	TArray<FString> Problems;
	const auto Make = [&]() { return MakeUnique<FTown>(Data, Economy, Rules, Problems); };

	{
		const auto T = Make();
		Check(!T->Do(TEXT("Explosion"), 10, false) && T->Police.Step() == 0, TEXT("police: they know of something that nobody reported"));
	}
	{
		// small nonsense: the village policeman comes and warns, the second time it costs
		const auto T = Make();
		T->Do(TEXT("Nuisance"), 2);
		Check(T->Police.Step() == 1, TEXT("police: nonsense should be step 1"));
		T->Run(180);
		Check(T->Scene(TEXT("warn")) && T->Police.Step() == 0 && T->Money.Balance() == 25000, TEXT("police: no friendly warning the first time"));
		Check(T->World.SentKinds.Contains(TEXT("Officer")) && !T->World.SentKinds.Contains(TEXT("Police")), TEXT("police: the first one should come on foot"));
		T->Do(TEXT("Nuisance"), 2);
		T->Run(180);
		Check(T->Money.Balance() < 25000, TEXT("police: the second time should cost"));
	}
	{
		// ten people call about the same thing
		const auto T = Make();
		T->Do(TEXT("Damage"), 5);
		const float One = T->Police.GetAttention();
		for (int32 i = 0; i < 9; ++i)
		{
			T->Do(TEXT("Damage"), 5);
		}
		Check(T->Police.GetAttention() < One + 0.01f, TEXT("police: ten callers count ten times"));
		Check(T->Police.FineNow() == T->Police.Offence(TEXT("Damage"))->Fine, TEXT("police: ten callers cost ten fines"));
	}
	{
		// each kind alone, again and again, stays below its limit for the first times
		const auto T = Make();
		for (int32 i = 0; i < 6; ++i)
		{
			T->Do(TEXT("Parking"), 5);
			T->World.Me = T->World.Me + FVector2D(100, 0);
		}
		Check(T->Police.Step() <= 1, TEXT("police: parking leads to a chase"));
	}
	{
		// robbery and a chase, then hidden
		const auto T = Make();
		T->World.Riding = TEXT("golf_gti");
		T->Do(TEXT("Robbery"), 8);
		T->Do(TEXT("Assault"), 8);
		const int32 Step = T->Police.Step();
		Check(Step >= 3, TEXT("police: robbery and assault should be step 3 at least"));
		T->Run(60, 8);
		Check(T->Police.GetPhase() == EPolicePhase::Chase, TEXT("police: no chase"));
		T->World.bHidden = true;
		const float Begin = T->Clocked;
		float Last = -1;
		int32 LastStep = T->Police.Step();
		bool bStepwise = true;
		while (T->Police.Step() > 0 && T->Clocked - Begin < 900)
		{
			T->Run(1);
			bStepwise &= T->Police.Step() >= LastStep - 1;
			LastStep = T->Police.Step();
			Last = T->Clocked - Begin;
		}
		Check(T->Police.Step() == 0 && bStepwise, TEXT("police: attention does not fall step by step"));
		Check(T->Scene(TEXT("lost_sight")), TEXT("police: nobody says that he is gone"));
		Check(T->World.Cars.Num() == 0 && T->World.Blocks == 0, TEXT("police: cars or road blocks stay for ever"));
		Report.Add(TEXT("from step ") + FString::FromInt(Step) + TEXT(" to nothing when hidden: ") + Digits(Last, 0) + TEXT(" s"));
	}
	{
		// other clothes
		float Took[2] = { 0, 0 };
		for (int32 i = 0; i < 2; ++i)
		{
			const auto T = Make();
			T->Do(TEXT("Theft"), 9);
			T->Do(TEXT("Threat"), 9);
			T->World.bHidden = true;
			T->Run(3);
			if (i == 1)
			{
				T->Police.ChangeLooks();
			}
			while (T->Police.Step() > 0 && T->Clocked < 900)
			{
				T->Run(1);
			}
			Took[i] = T->Clocked;
		}
		Check(Took[1] < 0.7f * Took[0], TEXT("police: other clothes do not help"));
	}
	{
		// step 5 in a car: road blocks, the city, a tractor in the narrow lane
		const auto T = Make();
		T->World.Riding = TEXT("audi_rs6");
		T->World.LaneWidth = 4;
		T->Do(TEXT("Explosion"), 10);
		T->World.Me = T->World.Me + FVector2D(60, 0);
		T->Do(TEXT("Explosion"), 10);
		T->Run(5, 3);
		T->Do(TEXT("AttackOnPolice"), 10);
		T->Run(150, 9);
		Check(T->Highest == 5, TEXT("police: step 5 is never reached"));
		Check(T->World.MostBlocks > 0 && T->World.MostBlocks <= 2, TEXT("police: road blocks: ") + FString::FromInt(T->World.MostBlocks));
		Check(T->World.BlockKinds.Contains(TEXT("Tractor")), TEXT("police: no farmer helps"));
		Check(T->World.SentKinds.Contains(TEXT("PoliceCity")), TEXT("police: the city sends nobody"));
		// and then he stops: arrest, cell, fine, free
		const int32 Day = T->World.Clock.Day() * 1440 + T->World.Clock.MinuteOfDay();
		T->Run(120);
		for (const TCHAR* Label : { TEXT("arrest"), TEXT("search"), TEXT("station"), TEXT("cell"), TEXT("fine"), TEXT("car_back"), TEXT("release"), TEXT("roadblock"), TEXT("pursuit"), TEXT("radio_after") })
		{
			Check(T->Scene(Label), FString(TEXT("police: scene missing: ")) + Label);
		}
		Check(T->Was(EPoliceNews::Confiscate) && T->Was(EPoliceNews::Towed) && T->Was(EPoliceNews::Released), TEXT("police: an arrest is not complete"));
		Check(T->Police.Step() == 0 && T->Police.GetPhase() == EPolicePhase::Calm && T->World.Cars.Num() == 0, TEXT("police: not free after the release"));
		Check(T->World.Clock.Day() * 1440 + T->World.Clock.MinuteOfDay() - Day >= 720, TEXT("police: no time in the cell"));
		Check(T->Money.Debt() > 0, TEXT("police: two explosions should cost more than the start money"));
		Report.Add(TEXT("two explosions and an attack: fine and towing ") + Digits((25000 - T->Money.Balance() + T->Money.Debt()) / 100.0, 0) + TEXT(" euro"));
	}
	{
		// surrender is cheaper; the third arrest has other words
		int32 Cost[2] = { 0, 0 };
		for (int32 i = 0; i < 2; ++i)
		{
			const auto T = Make();
			T->Money.Earn(TEXT("test"), 1000000);
			const int64 Before = T->Money.Balance();
			T->Do(TEXT("Robbery"), 8);
			T->Do(TEXT("Assault"), 8);
			if (i == 1)
			{
				T->Police.Surrender();
			}
			T->Run(200);
			Cost[i] = int32(Before - T->Money.Balance());
			Check(T->Police.Arrests() == 1, TEXT("police: no arrest when standing still"));
			for (int32 k = 0; k < 2; ++k)
			{
				T->World.Me = SquareOf(Data);
				T->Do(TEXT("Robbery"), 8);
				T->Do(TEXT("Assault"), 8);
				T->Run(200);
			}
			Check(T->Police.Arrests() == 3 && T->Scene(TEXT("release_again")), TEXT("police: he does not know the player after three arrests"));
		}
		Check(Cost[1] < Cost[0], TEXT("police: giving up is not cheaper"));
	}
	{
		// running away while the officer talks
		const auto T = Make();
		T->Do(TEXT("Speeding"), 9);
		T->Do(TEXT("RecklessDriving"), 9);
		while (T->Police.GetPhase() != EPolicePhase::Stop && T->Clocked < 300)
		{
			T->Run(Frame);
		}
		const int32 Step = T->Police.Step();
		T->Run(1, 6);
		Check(T->Scene(TEXT("resist")) && T->Police.Step() > Step, TEXT("police: running away changes nothing"));
	}
	{
		// no road block beside a school
		const auto T = Make();
		for (const TPair<FName, FTaskPlace>& Place : Data.Places)
		{
			if (Place.Value.Kind == TEXT("school") && Place.Value.Town == TEXT("montan"))
			{
				T->World.Me = Place.Value.At + FVector2D(-300, 0);
			}
		}
		T->World.Riding = TEXT("golf2");
		T->Do(TEXT("Explosion"), 10);
		T->Do(TEXT("Robbery"), 10);
		T->Do(TEXT("Assault"), 10);
		T->Run(2, 0.1f);
		T->World.Cars[0].At = T->World.Me;
		const int32 Before = T->World.BlockKinds.Num();
		T->Run(2, 2);
		Check(T->World.BlockKinds.Num() == Before, TEXT("police: a road block beside the school"));
	}
	{
		// everything stuck: other cars are sent, nothing piles up
		const auto T = Make();
		T->World.bUnitsStuck = true;
		T->Do(TEXT("Robbery"), 9);
		T->Police.ReportFire(1, T->World.Me, 1, true);
		Check(T->Police.ReportHurt(2, T->World.Me, false, true), TEXT("police: no ambulance for a grown-up"));
		Check(!T->Police.ReportHurt(3, T->World.Me, true, true), TEXT("police: a child is counted as hurt"));
		T->Run(600);
		Check(T->World.Cars.Num() < 8 && T->Police.OpenIncidents() == 0, TEXT("police: stuck cars or open fires for ever"));
		Check(T->Was(EPoliceNews::FireOut) && T->Was(EPoliceNews::PickedUp), TEXT("police: a fire burns for ever when the engine is stuck"));
	}
	{
		const auto T = Make();
		T->Police.ReportFire(1, T->World.Me, 1, true);
		T->Police.ReportFire(2, T->World.Me + FVector2D(10, 0), 2, true);
		T->Run(200);
		int32 Engines = 0;
		for (const FName& Kind : T->World.SentKinds)
		{
			Engines += Kind == TEXT("FireEngine") ? 1 : 0;
		}
		Check(Engines == 1 && T->Was(EPoliceNews::FireOut) && T->World.Cars.Num() == 0, TEXT("police: one fire, engines: ") + FString::FromInt(Engines));
	}
	{
		// hospital
		const auto T = Make();
		T->Do(TEXT("Theft"), 6);
		T->Police.KnockedOut(T->World.Me);
		T->Run(60);
		Check(T->Scene(TEXT("ambulance")) && T->Scene(TEXT("hospital_wake")) && T->Scene(TEXT("hospital_release")) && T->Police.Step() == 0 && T->Money.Balance() == 22500, TEXT("police: hospital"));
	}
	{
		// saved in the middle of a search
		const auto T = Make();
		T->Do(TEXT("Robbery"), 9);
		T->Do(TEXT("Theft"), 9);
		T->Run(10, 12);
		const auto Saved = MakeShared<FJsonObject>();
		T->Police.Save(*Saved);
		const FString Saying = Write(Saved);
		const auto Other = Make();
		Other->Police.Load(Parse(Saying).Get());
		const auto Again = MakeShared<FJsonObject>();
		Other->Police.Save(*Again);
		Check(Write(Again) == Saying && Other->Police.Step() == T->Police.Step() && Other->Police.FineNow() == T->Police.FineNow(), TEXT("police: saved is not loaded"));
	}
	{
		// all lines of police and hospital can be heard
		for (const FTaskScene& Scene : Data.Scenes)
		{
			Check(Data.Line(Scene.Phase, Scene.Attention, Scene.Times, 3) != nullptr, TEXT("police: no line for ") + Scene.Phase.ToString());
		}
		for (const TCHAR* Label : { TEXT("warn"), TEXT("stop"), TEXT("lost_sight"), TEXT("roadblock"), TEXT("arrest"), TEXT("resist"), TEXT("surrender"), TEXT("search"), TEXT("station"), TEXT("cell"), TEXT("fine"),
			TEXT("release"), TEXT("pursuit"), TEXT("radio_after"), TEXT("release_again"), TEXT("car_back"), TEXT("ambulance"), TEXT("hospital_wake"), TEXT("hospital_doctor"), TEXT("hospital_again"), TEXT("hospital_bill"), TEXT("hospital_release") })
		{
			Check(Data.Line(FName(Label), 5, 5, 0) != nullptr, FString(TEXT("police: no text for the scene ")) + Label);
		}
	}
	for (const FString& Problem : Problems)
	{
		Fail(Problem);
	}
}

void FTaskChecks::CheckRepair()
{
	TArray<FString> Problems;
	const auto Make = [&](FHoamatRepair& Repair, int64 Minute)
	{
		Repair.Read(File(TEXT("repair.json")), Data, Problems);
		Repair.Reset(Minute);
	};
	// Friday, 20 o'clock
	FTaskMoment Now = MomentAt(9500, 1200, 0);
	while (Now.Weekday() != 4)
	{
		Now.Minute += 1440;
	}
	const FVector2D Square = SquareOf(Data);
	{
		// each kind alone becomes whole again
		FHoamatRepair First;
		Make(First, Now.Minute);
		const FObject Root = Parse(File(TEXT("repair.json")));
		const FObject Kinds = Object(*Root, TEXT("kinds"));
		FString Line = TEXT("days until whole, broken on a Friday evening:");
		for (const auto& Entry : Kinds->Values)
		{
			FHoamatRepair One;
			Make(One, Now.Minute);
			const FName Kind(*Entry.Key);
			One.Broke(Kind, 77, Square, Now.Minute, true);
			FTaskMoment Then = Now;
			int32 Seen = 0;
			while (One.All().Num() > 0 && Then.Minute < Now.Minute + 40 * 1440)
			{
				Then.Minute += 30;
				One.Advance(Then);
				for (const FRepairNews& News : One.News)
				{
					Seen |= 1 << int32(News.Stage);
					Check(News.Stage != ERepairStage::Whole || (News.Things.Num() == 1 && News.Things[0] == 77), Kind.ToString() + TEXT(": the thing is not named"));
				}
				One.News.Reset();
			}
			Check(One.All().Num() == 0, Kind.ToString() + TEXT(": never repaired"));
			Check((Seen & 4) != 0 && (Seen & 8) != 0, Kind.ToString() + TEXT(": nobody was seen working"));
			Line += TEXT(" ") + Kind.ToString() + TEXT(" ") + Digits(double(Then.Minute - Now.Minute) / 1440);
		}
		Report.Add(Line);
	}
	{
		// the whole village in pieces; also slept through in one go, with the same result
		FHoamatRepair Slow, Quick;
		Make(Slow, Now.Minute);
		Make(Quick, Now.Minute);
		static const TCHAR* Some[] = { TEXT("sign"), TEXT("fence"), TEXT("window"), TEXT("lamp"), TEXT("bench"), TEXT("wall"), TEXT("car"), TEXT("vines") };
		for (int32 i = 0; i < 160; ++i)
		{
			const FVector2D At = Square + FVector2D((i % 16) * 25, (i / 16) * 25);
			Slow.Broke(FName(Some[i % 8]), i + 1, At, Now.Minute, true);
			Quick.Broke(FName(Some[i % 8]), i + 1, At, Now.Minute, true);
		}
		const int32 Sites = Slow.All().Num();
		Check(Slow.GuiltOf(TEXT("montan")) == 100, TEXT("repair: guilt goes above 100 or is missing"));
		FTaskMoment Then = Now;
		int32 Days = 0;
		while (Slow.All().Num() > 0 && Days < 120)
		{
			for (int32 k = 0; k < 144; ++k)
			{
				Then.Minute += 10;
				Slow.Advance(Then);
			}
			Days += 1;
			if (Days == 5)
			{
				Quick.Advance(Then);
				Check(Quick.All().Num() == Slow.All().Num(), TEXT("repair: sleeping five days gives another result than waiting"));
			}
		}
		Check(Slow.All().Num() == 0, TEXT("repair: the village is never whole again"));
		Report.Add(TEXT("a wrecked village (") + FString::FromInt(Sites) + TEXT(" places) is whole again after ") + FString::FromInt(Days) + TEXT(" days"));
		int32 Forgiven = 0;
		FHoamatRepair Guilt;
		Make(Guilt, Now.Minute);
		for (int32 i = 0; i < 40; ++i)
		{
			Guilt.Broke(TEXT("house_front"), 0, Square, Now.Minute, true);
			Guilt.Broke(TEXT("vines"), 0, Square, Now.Minute, true);
		}
		Then = Now;
		while (Guilt.GuiltOf(TEXT("montan")) > 0 && Forgiven < 100)
		{
			Then.Minute += 1440;
			Guilt.Advance(Then);
			Forgiven += 1;
		}
		Report.Add(TEXT("the greatest guilt is forgotten after ") + FString::FromInt(Forgiven) + TEXT(" days"));
		Check(Forgiven < 30, TEXT("repair: the village never forgives"));
	}
	{
		// paying
		FHoamatRepair Repair;
		Make(Repair, Now.Minute);
		const int32 Site = Repair.Broke(TEXT("wall"), 5, Square, Now.Minute, true);
		const float Before = Repair.GuiltOf(TEXT("montan"));
		Check(Repair.CostOf(Site) > 0 && Before > 0, TEXT("repair: a wall costs nothing"));
		Repair.SetPaid(Site);
		Check(Repair.CostOf(Site) == 0 && Repair.GuiltOf(TEXT("montan")) < Before, TEXT("repair: paying does not help"));
		{
			// nobody saw it: no guilt, until a witness comes or somebody finds it
			FHoamatRepair Seen, Found;
			for (FHoamatRepair* One : { &Seen, &Found })
			{
				One->Read(File(TEXT("repair.json")), Data, Problems);
				One->Reset(Now.Minute);
				One->Broke(TEXT("wall"), 9, Square, Now.Minute, false, true);
				Check(One->GuiltOf(TEXT("montan")) == 0, TEXT("repair: guilt without a witness"));
			}
			Check(Seen.Witnessed(Square + FVector2D(500, 0), 60, Now.Minute, 30, 1).Num() == 0 && Seen.GuiltOf(TEXT("montan")) == 0, TEXT("repair: a witness far away counts"));
			Check(Seen.Witnessed(Square, 60, Now.Minute + 5, 30, 1).Num() == 1 && Seen.Witnessed(Square, 60, Now.Minute + 5, 30, 1).Num() == 0, TEXT("repair: a witness counts once"));
			FTaskMoment Later = Now;
			Later.Minute += 300;
			Found.News.Reset();
			Found.Advance(Later);
			const float Weak = Found.GuiltOf(TEXT("montan"));
			bool bComplaint = false;
			for (const FRepairNews& One : Found.News)
			{
				bComplaint |= One.bComplaint;
			}
			Check(bComplaint && Weak > 0 && Weak < 0.5f * Seen.GuiltOf(TEXT("montan")), TEXT("repair: the complaint is missing or as strong as a witness"));
		}
		Check(Repair.Broke(TEXT("spaceship"), 6, Square, Now.Minute, true) == 0, TEXT("repair: unknown kind"));
		// long numbers survive the save
		Repair.Broke(TEXT("sign"), 9007199254740993ll, Square, Now.Minute, false);
		const auto Saved = MakeShared<FJsonObject>();
		Repair.Save(*Saved);
		const FString Saying = Write(Saved);
		FHoamatRepair Other;
		Make(Other, 0);
		Other.Load(Parse(Saying).Get(), Now.Minute);
		const auto Again = MakeShared<FJsonObject>();
		Other.Save(*Again);
		Check(Write(Again) == Saying && Saying.Contains(TEXT("9007199254740993")), TEXT("repair: saved is not loaded"));
	}
	for (const FString& Problem : Problems)
	{
		Fail(Problem);
	}
}

void FTaskChecks::CheckSpeed()
{
	// several at once: they do not disturb each other
	FGame Game(Data, File(TEXT("economy.json")), Road);
	Game.World.Me = SquareOf(Data);
	int32 Started = 0;
	for (const FTaskDef& Task : Data.Tasks)
	{
		if (Task.bStory)
		{
			Game.World.SetHook(Task.Id, TEXT("active"));
		}
		else if (Started < 6 && Game.Runner->Start(Task.Id))
		{
			Started += 1;
		}
	}
	Check(Started == Data.Rules.MaxJobs, TEXT("jobs at once: ") + FString::FromInt(Started));
	Game.Runner->Tick(1.1f);
	const int32 Many = Game.Runner->Running().Num();
	Check(Many == Started + 12, TEXT("stories and jobs at once: ") + FString::FromInt(Many));
	Check(Game.Runner->Show(TEXT("de")).Num() == Many, TEXT("the list does not show all tasks"));
	for (const FTaskShown& One : Game.Runner->Show(TEXT("it")))
	{
		Check(!One.Title.IsEmpty() && !One.Step.IsEmpty() && !One.Step.Contains(TEXT("{what}")) && !One.Step.Contains(TEXT("{place}")), TEXT("text with a gap: ") + One.Step);
	}
	const TArray<FTaskRun> Copy = Game.Runner->Running();
	for (const FTaskRun& Run : Copy)
	{
		Game.Runner->Cancel(Run.Def->Id);
	}
	Check(Game.Runner->Running().Num() == 0 && Game.World.Things.Num() == 0, TEXT("cancelled tasks leave something behind"));
}
