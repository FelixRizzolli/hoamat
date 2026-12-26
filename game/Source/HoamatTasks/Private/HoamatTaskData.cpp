#include "HoamatTaskData.h"

#include "TaskJson.h"

using namespace TaskJson;

const FString& FTaskText::In(FName Language) const
{
	const FString& Wanted = Language == TEXT("de") ? De : Language == TEXT("it") ? It : En;
	return !Wanted.IsEmpty() ? Wanted : !En.IsEmpty() ? En : !De.IsEmpty() ? De : It;
}

namespace
{
	/** In the range, which may go over midnight */
	bool IsBetween(int32 Minute, int32 From, int32 To)
	{
		return From <= To ? Minute >= From && Minute <= To : Minute >= From || Minute <= To;
	}

	const TCHAR* DayNames[] = { TEXT("mon"), TEXT("tue"), TEXT("wed"), TEXT("thu"), TEXT("fri"), TEXT("sat"), TEXT("sun") };
}

bool FTaskCondition::IsTrue(const FTaskMoment& Moment, const ITaskFacts* Facts) const
{
	if (Weekdays.Num() > 0)
	{
		const FName Kind = Moment.IsWorkday() ? TEXT("workday") : TEXT("weekend");
		const bool bKind = Weekdays.Contains(Kind) && (Moment.IsWorkday() || Moment.Weekday() >= 5);
		if (!bKind && !Weekdays.Contains(FName(DayNames[Moment.Weekday()])))
		{
			return false;
		}
	}
	if ((Seasons.Num() > 0 && !Seasons.Contains(Moment.Season)) || (Weathers.Num() > 0 && !Weathers.Contains(Moment.Weather))
		|| (bTemperature && (Moment.Temperature < Coldest || Moment.Temperature > Warmest))
		|| (bTime && !IsBetween(Moment.MinuteOfDay(), From, To))
		|| (Holiday >= 0 && (Holiday == 1) != Moment.bHoliday))
	{
		return false;
	}
	for (const TPair<FName, TArray<FName>>& Hook : Hooks)
	{
		if (!Facts || !Hook.Value.Contains(Facts->HookState(Hook.Key)))
		{
			return false;
		}
	}
	for (const TPair<FName, FString>& Flag : Flags)
	{
		const FString Now = Facts ? Facts->Flag(Flag.Key) : FString();
		if (Now.IsEmpty() || (!Flag.Value.IsEmpty() && Now != Flag.Value))
		{
			return false;
		}
	}
	if (!Remembered.IsNone() && (!Facts || Facts->Remembers(Remembered, RememberedDays) < RememberedTimes))
	{
		return false;
	}
	bool bAny = Any.Num() == 0;
	for (const FTaskCondition& One : Any)
	{
		bAny = bAny || One.IsTrue(Moment, Facts);
	}
	for (const FTaskCondition& One : Not)
	{
		if (One.IsTrue(Moment, Facts))
		{
			return false;
		}
	}
	return bAny;
}

void FTaskCondition::Read(const FJsonObject& In, const FString& Where, TArray<FString>& Problems)
{
	Weekdays = Names(In, TEXT("weekday"));
	Seasons = Names(In, TEXT("season"));
	Weathers = Names(In, TEXT("weather"));
	const FValues& Degrees = Array(In, TEXT("temperature"));
	if (Degrees.Num() == 2)
	{
		bTemperature = true;
		Coldest = float(Degrees[0]->AsNumber());
		Warmest = float(Degrees[1]->AsNumber());
	}
	const FValues& Times = Array(In, TEXT("time"));
	if (Times.Num() == 2)
	{
		From = Time(Times[0]->AsString());
		To = Time(Times[1]->AsString());
		bTime = From >= 0 && To >= 0;
		if (!bTime)
		{
			Problems.Add(Where + TEXT(": time is not HH:MM"));
		}
	}
	bool bHoliday = false;
	if (In.TryGetBoolField(TEXT("holiday"), bHoliday))
	{
		Holiday = bHoliday ? 1 : 0;
	}
	if (const FObject Found = Object(In, TEXT("hook")); Found.IsValid())
	{
		for (const auto& Hook : Found->Values)
		{
			TArray<FName> States = Names(*Found, *Hook.Key);
			if (States.Num() == 0)
			{
				States.Add(FName(*String(*Found, *Hook.Key)));
			}
			Hooks.Emplace(FName(*Hook.Key), States);
		}
	}
	FString Set;
	if (In.TryGetStringField(TEXT("flag"), Set))
	{
		Flags.Emplace(FName(*Set), FString());
	}
	else if (const FObject Found = Object(In, TEXT("flag")); Found.IsValid())
	{
		for (const auto& Flag : Found->Values)
		{
			Flags.Emplace(FName(*Flag.Key), String(*Found, *Flag.Key));
		}
	}
	if (const FObject Found = Object(In, TEXT("remembers")); Found.IsValid())
	{
		Remembered = Name(*Found, TEXT("what"));
		RememberedDays = Number(*Found, TEXT("days"), 7);
		RememberedTimes = Int(*Found, TEXT("min"), 1);
	}
	for (const TSharedPtr<FJsonValue>& One : Array(In, TEXT("any")))
	{
		Any.AddDefaulted();
		Any.Last().Read(*One->AsObject(), Where, Problems);
	}
	if (const FObject Found = Object(In, TEXT("not")); Found.IsValid())
	{
		Not.AddDefaulted();
		Not.Last().Read(*Found, Where, Problems);
	}
}

const FTaskDef* FTaskData::Find(FName Id) const
{
	for (const FTaskDef& Task : Tasks)
	{
		if (Task.Id == Id)
		{
			return &Task;
		}
	}
	return nullptr;
}

const FTaskThing& FTaskData::Thing(FName Id) const
{
	const FTaskThing* Found = Things.Find(Id);
	return Found ? *Found : Unknown;
}

TArray<FName> FTaskData::Homes(FName Town) const
{
	TArray<FName> Out;
	for (const TPair<FName, FTaskPlace>& Place : Places)
	{
		if (Place.Value.Kind == TEXT("home") && Place.Value.Town == Town)
		{
			Out.Add(Place.Key);
		}
	}
	Out.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });
	return Out;
}

const FTaskText* FTaskData::Line(FName Phase, int32 Attention, int32 Times, uint32 Pick) const
{
	const FTaskScene* Best = nullptr;
	for (const FTaskScene& Scene : Scenes)
	{
		// the one that asks for the most and still fits
		if (Scene.Phase == Phase && Scene.Texts.Num() > 0 && Scene.Attention <= Attention && Scene.Times <= Times
			&& (!Best || Scene.Attention + Scene.Times > Best->Attention + Best->Times))
		{
			Best = &Scene;
		}
	}
	return Best ? &Best->Texts[int32(Pick % uint32(Best->Texts.Num()))] : nullptr;
}

bool FTaskData::AddFile(const FString& FileName, const FString& Json)
{
	const FObject Root = Parse(Json);
	if (!Root.IsValid())
	{
		Problems.Add(FileName + TEXT(": not readable as JSON"));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("places")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FTaskPlace Place;
		Place.Id = Name(From, TEXT("id"));
		Place.Kind = Name(From, TEXT("kind"));
		Place.Town = Name(From, TEXT("town"));
		Place.Name = Text(From, TEXT("name"));
		Place.At = Place.Middle = Point(Array(From, TEXT("pos")));
		Place.Radius = Number(From, TEXT("radius"), 15);
		// the middle of a house is no place for goods or goats; the way of the people ends at its door
		if (const TArray<TSharedPtr<FJsonValue>>& Way = Array(From, TEXT("path")); Way.Num() > 0 && !Name(From, TEXT("building")).IsNone())
		{
			const FVector2D Door = Point(Way.Last()->AsArray());
			Place.Out = (Door - Place.At).GetSafeNormal();
			Place.At = Door;
		}
		Places.Add(Place.Id, Place);
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("hooks")))
	{
		ReadHook(*Entry->AsObject());
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("small_jobs")))
	{
		ReadJob(*Entry->AsObject());
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("scenes")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FTaskScene Scene;
		Scene.Phase = Name(From, TEXT("phase"));
		Scene.Speaker = Name(From, TEXT("speaker"));
		Scene.Attention = Int(From, TEXT("attention"));
		Scene.Times = Int(From, TEXT("times"));
		for (const TSharedPtr<FJsonValue>& Line : Array(From, TEXT("texts")))
		{
			Scene.Texts.Add(Text(*Line->AsObject()));
		}
		Scenes.Add(Scene);
	}
	if (const FObject Found = Object(*Root, TEXT("step_kinds")); Found.IsValid())
	{
		static const TMap<FName, ETaskGoal> Goals = {
			{ TEXT("reach"), ETaskGoal::Reach }, { TEXT("use"), ETaskGoal::Use }, { TEXT("carry"), ETaskGoal::Carry }, { TEXT("bring"), ETaskGoal::Bring },
			{ TEXT("stay"), ETaskGoal::Stay }, { TEXT("follow"), ETaskGoal::Follow }, { TEXT("catch"), ETaskGoal::Catch }, { TEXT("course"), ETaskGoal::Course },
			{ TEXT("talk"), ETaskGoal::Talk }, { TEXT("wait"), ETaskGoal::Wait }, { TEXT("hide"), ETaskGoal::Hide }, { TEXT("event"), ETaskGoal::Event } };
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FTaskStepKind Kind;
			Kind.Id = FName(*Entry.Key);
			if (const ETaskGoal* Goal = Goals.Find(Name(From, TEXT("goal"))))
			{
				Kind.Goal = *Goal;
			}
			else
			{
				Problems.Add(FileName + TEXT(": unknown goal of ") + Kind.Id.ToString());
			}
			Kind.Text = Text(From, TEXT("text"));
			Kind.VehicleText = Text(From, TEXT("text_vehicle"));
			Kind.Verb = Name(From, TEXT("verb"));
			Kind.Seconds = Number(From, TEXT("seconds"), 2);
			Kind.Spread = Number(From, TEXT("spread"));
			Kind.Minutes = Number(From, TEXT("minutes"));
			Kind.Marker = Name(From, TEXT("marker"));
			Kinds.Add(Kind.Id, Kind);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("rules")); Found.IsValid())
	{
		Rules.AwaySeconds = Number(*Found, TEXT("away_seconds"), Rules.AwaySeconds);
		Rules.FollowNear = Number(*Found, TEXT("follow_near"), Rules.FollowNear);
		Rules.FollowFar = Number(*Found, TEXT("follow_far"), Rules.FollowFar);
		Rules.NoticedSeconds = Number(*Found, TEXT("noticed_seconds"), Rules.NoticedSeconds);
		Rules.LostSeconds = Number(*Found, TEXT("lost_seconds"), Rules.LostSeconds);
		Rules.CatchNear = Number(*Found, TEXT("catch_near"), Rules.CatchNear);
		Rules.CatchSeconds = Number(*Found, TEXT("catch_seconds"), Rules.CatchSeconds);
		Rules.CatchFar = Number(*Found, TEXT("catch_far"), Rules.CatchFar);
		Rules.VisitorSeconds = Number(*Found, TEXT("visitor_seconds"), Rules.VisitorSeconds);
		Rules.VisitorDamage = Number(*Found, TEXT("visitor_damage"), Rules.VisitorDamage);
		Rules.NoteSeconds = Number(*Found, TEXT("note_seconds"), Rules.NoteSeconds);
		Rules.MissingSeconds = Number(*Found, TEXT("missing_seconds"), Rules.MissingSeconds);
		Rules.MaxJobs = Int(*Found, TEXT("max_jobs"), Rules.MaxJobs);
		Rules.SpotsAtOnce = Int(*Found, TEXT("spots_at_once"), Rules.SpotsAtOnce);
	}
	if (const FObject Found = Object(*Root, TEXT("things")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FTaskThing Thing;
			Thing.Id = FName(*Entry.Key);
			Thing.Name = Text(From);
			Thing.Batch = FMath::Max(1, Int(From, TEXT("batch"), 1));
			Thing.Fragile = Number(From, TEXT("fragile"), Thing.Fragile);
			Thing.Soft = Number(From, TEXT("soft"), Thing.Soft);
			Thing.Vehicle = Name(From, TEXT("vehicle"));
			Thing.Course = Name(From, TEXT("course"));
			Things.Add(Thing.Id, Thing);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("courses")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FTaskCourse Course;
			Course.Length = Number(From, TEXT("length"));
			Course.Radius = Number(From, TEXT("radius"), 12);
			for (const TSharedPtr<FJsonValue>& At : Array(From, TEXT("points")))
			{
				Course.Points.Add(Point(At->AsArray()));
			}
			Courses.Add(FName(*Entry.Key), Course);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("words")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			Words.Add(FName(*Entry.Key), Text(*Entry.Value->AsObject()));
		}
	}
	if (const FObject Found = Object(*Root, TEXT("story_play")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			StoryPlay.Add(FName(*Entry.Key), Entry.Value->AsObject());
		}
	}
	if (const FObject Found = Object(*Root, TEXT("job_play")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			JobPlay.Add(FName(*Entry.Key), Entry.Value->AsObject());
		}
	}
	return true;
}

void FTaskData::ReadStep(const FJsonObject& From, FTaskStep& Out, const FString& Where)
{
	// only what is there, so that it also changes a step that was read before
	const auto Set = [&From](const TCHAR* Field, FName& To)
	{
		FString Found;
		if (From.TryGetStringField(Field, Found))
		{
			To = FName(*Found);
		}
	};
	Set(TEXT("do"), Out.Do);
	Set(TEXT("what"), Out.What);
	Set(TEXT("at"), Out.At);
	Set(TEXT("to"), Out.To);
	Set(TEXT("person"), Out.Person);
	Set(TEXT("vehicle"), Out.Vehicle);
	Set(TEXT("event"), Out.Event);
	Set(TEXT("homes_town"), Out.HomesTown);
	Out.Count = Int(From, TEXT("count"), Out.Count);
	Out.MaxMinutes = Number(From, TEXT("max_minutes"), Out.MaxMinutes);
	Out.MaxDamage = Number(From, TEXT("max_damage"), Out.MaxDamage);
	Out.Visitors = Int(From, TEXT("visitors"), Out.Visitors);
	FString Until;
	if (From.TryGetStringField(TEXT("until"), Until))
	{
		Out.Until = Time(Until);
	}
	if (const FObject Crime = Object(From, TEXT("crime")); Crime.IsValid())
	{
		Out.Crime.Kind = Name(*Crime, TEXT("kind"));
		Out.Crime.What = Name(*Crime, TEXT("what"));
		Out.Crime.Severity = Number(*Crime, TEXT("severity"));
	}
	if (const FTaskText Own = Text(From, TEXT("text")); !Own.IsEmpty())
	{
		Out.Text = Own;
	}
	if (Out.At == TEXT("homes"))
	{
		Out.bHomes = true;
		Out.At = NAME_None;
	}
	else if (!Out.At.IsNone())
	{
		Out.bHomes = false;
	}
	if (Out.Count < 1)
	{
		Problems.Add(Where + TEXT(": count below 1"));
		Out.Count = 1;
	}
}

void FTaskData::ReadSteps(const FJsonObject& From, const TCHAR* Field, TArray<FTaskStep>& Out, const FString& Where)
{
	Out.Reset();
	for (const TSharedPtr<FJsonValue>& Entry : Array(From, Field))
	{
		Out.AddDefaulted();
		ReadStep(*Entry->AsObject(), Out.Last(), Where);
	}
}

void FTaskData::ReadJob(const FJsonObject& From)
{
	FTaskDef Task;
	Task.Id = Name(From, TEXT("id"));
	Task.Giver = Name(From, TEXT("giver"));
	Task.Title = Text(From, TEXT("title"));
	Task.Goal = String(From, TEXT("goal"));
	Task.Vehicle = Name(From, TEXT("vehicle"));
	if (const FObject When = Object(From, TEXT("when")); When.IsValid())
	{
		Task.When.Read(*When, Task.Id.ToString(), Problems);
	}
	if (const FObject On = Object(From, TEXT("on")); On.IsValid())
	{
		Task.On.Event = Name(*On, TEXT("event"));
		Task.On.About = Name(*On, TEXT("about"));
		Task.On.Ends = Name(*On, TEXT("ends"));
		Task.On.Hours = Number(*On, TEXT("hours"));
		if (Task.On.Event.IsNone())
		{
			Problems.Add(Task.Id.ToString() + TEXT(": \"on\" without an event"));
		}
	}
	ReadSteps(From, TEXT("steps"), Task.Steps, Task.Id.ToString());
	if (const FObject Reward = Object(From, TEXT("reward")); Reward.IsValid())
	{
		Task.Reward.Euro = Number(*Reward, TEXT("euro"));
		Task.Reward.Opinion = Number(*Reward, TEXT("rep"));
		Task.Reward.TownOpinion = Number(*Reward, TEXT("town_rep"));
		Task.Reward.Extra = String(*Reward, TEXT("extra"));
	}
	if (const FObject Mischief = Object(From, TEXT("mischief")); Mischief.IsValid())
	{
		Task.MischiefFactor = Number(*Mischief, TEXT("euro_factor"), 1);
		Task.MischiefTownOpinion = Number(*Mischief, TEXT("town_rep"));
		Task.SideText.En = String(*Mischief, TEXT("option"));
	}
	if (const FObject Texts = Object(From, TEXT("texts")); Texts.IsValid())
	{
		Task.Offer = Text(*Texts, TEXT("offer"));
		Task.Done = Text(*Texts, TEXT("done"));
		Task.DoneMischief = Text(*Texts, TEXT("done_mischief"));
	}
	Tasks.Add(Task);
}

void FTaskData::ReadHook(const FJsonObject& From)
{
	FTaskDef Task;
	Task.Id = Name(From, TEXT("id"));
	Task.bStory = true;
	Task.Giver = Name(From, TEXT("giver"));
	Task.Title = Text(From, TEXT("title"));
	Task.Tries = 2;
	Task.AgainDays = -1;
	const TArray<FName> States = Names(From, TEXT("states"));
	for (const TCHAR* Needed : { TEXT("none"), TEXT("active"), TEXT("turn"), TEXT("done"), TEXT("failed") })
	{
		if (!States.Contains(FName(Needed)))
		{
			Problems.Add(Task.Id.ToString() + TEXT(": the hook has no state ") + Needed);
		}
	}
	Tasks.Add(Task);
}

void FTaskData::AddPlay(FTaskDef& Task, const FJsonObject& Play)
{
	const FString Where = Task.Id.ToString();
	Task.Tries = Int(Play, TEXT("tries"), Task.Tries);
	Task.AgainDays = Number(Play, TEXT("again_days"), Task.AgainDays);
	Task.Reward.Perk = Name(Play, TEXT("perk"));
	Task.MischiefPerk = Name(Play, TEXT("mischief_perk"));
	Task.Failed = Text(Play, TEXT("fail"));
	if (Task.bStory)
	{
		Task.Vehicle = Name(Play, TEXT("vehicle"));
		Task.TurnPerson = Name(Play, TEXT("turn_person"));
		ReadSteps(Play, TEXT("steps"), Task.Steps, Where);
		ReadSteps(Play, TEXT("kind"), Task.Kind, Where + TEXT(" kind"));
		ReadSteps(Play, TEXT("mischief"), Task.Mischief, Where + TEXT(" mischief"));
		Task.Reward.Euro = Number(Play, TEXT("euro"));
		Task.Reward.TownOpinion = Number(Play, TEXT("town_rep"));
		Task.MischiefFactor = Number(Play, TEXT("mischief_factor"), 1);
		Task.MischiefTownOpinion = Number(Play, TEXT("mischief_town_rep"));
		return;
	}
	if (const FObject Change = Object(Play, TEXT("change")); Change.IsValid())
	{
		for (const auto& Entry : Change->Values)
		{
			const int32 Index = FCString::Atoi(*Entry.Key);
			if (Task.Steps.IsValidIndex(Index))
			{
				ReadStep(*Entry.Value->AsObject(), Task.Steps[Index], Where);
			}
			else
			{
				Problems.Add(Where + TEXT(": change of a step that is not there"));
			}
		}
	}
	if (const FObject Side = Object(Play, TEXT("side")); Side.IsValid())
	{
		Task.bHasSide = true;
		ReadStep(*Side, Task.Side, Where + TEXT(" side"));
		Task.SideFrom = Int(*Side, TEXT("from"));
		Task.bSideEnds = Bool(*Side, TEXT("ends"));
		if (!Task.Side.Text.IsEmpty())
		{
			Task.SideText = Task.Side.Text;
		}
	}
}

void FTaskData::Check(FTaskStep& Step, const FString& Where)
{
	Step.Kind = Kinds.Find(Step.Do);
	if (!Step.Kind)
	{
		Problems.Add(Where + TEXT(": unknown step \"") + Step.Do.ToString() + TEXT("\""));
		return;
	}
	for (const FName& Id : { Step.At, Step.To })
	{
		if (!Id.IsNone() && !Places.Contains(Id))
		{
			Problems.Add(Where + TEXT(": unknown place ") + Id.ToString());
		}
	}
	if (!Step.What.IsNone() && !Things.Contains(Step.What))
	{
		Problems.Add(Where + TEXT(": unknown thing ") + Step.What.ToString());
	}
	const ETaskGoal Goal = Step.Kind->Goal;
	if (Step.At.IsNone() && !Step.bHomes && Goal != ETaskGoal::Wait && Goal != ETaskGoal::Hide && Goal != ETaskGoal::Course && Goal != ETaskGoal::Event)
	{
		Problems.Add(Where + TEXT(": no place"));
	}
	if (Goal == ETaskGoal::Course && (!Courses.Contains(Thing(Step.What).Course) || Courses.Find(Thing(Step.What).Course)->Points.Num() < 2))
	{
		Problems.Add(Where + TEXT(": no course for ") + Step.What.ToString());
	}
	if (Goal == ETaskGoal::Event && Step.Event.IsNone())
	{
		Problems.Add(Where + TEXT(": no event to wait for"));
	}
	if (Goal == ETaskGoal::Wait && Step.Until < 0)
	{
		Problems.Add(Where + TEXT(": wait without until"));
	}
	if (Goal == ETaskGoal::Talk && Step.Person.IsNone() && !Step.bHomes)
	{
		Problems.Add(Where + TEXT(": talk with nobody"));
	}
	if (Step.bHomes && Step.HomesTown.IsNone())
	{
		Step.HomesTown = TEXT("montan");
	}
	if (Step.bHomes && Homes(Step.HomesTown).Num() < Step.Count)
	{
		Problems.Add(Where + TEXT(": not enough homes in ") + Step.HomesTown.ToString());
	}
}

bool FTaskData::Finish()
{
	for (FTaskDef& Task : Tasks)
	{
		const FString Where = Task.Id.ToString();
		const TSharedPtr<FJsonObject>* Play = (Task.bStory ? StoryPlay : JobPlay).Find(Task.Id);
		if (Play)
		{
			AddPlay(Task, **Play);
		}
		else if (Task.bStory)
		{
			Problems.Add(Where + TEXT(": the story has no steps"));
		}
		if (!Task.bStory && Task.Giver.IsNone() && Task.On.Event.IsNone())
		{
			Problems.Add(Where + TEXT(": nobody gives it"));
		}
		if (Task.Steps.Num() == 0 || (Task.bStory && (Task.Kind.Num() == 0 || Task.Mischief.Num() == 0 || Task.TurnPerson.IsNone())))
		{
			Problems.Add(Where + TEXT(": a part is missing"));
		}
		for (TArray<FTaskStep>* Part : { &Task.Steps, &Task.Kind, &Task.Mischief })
		{
			for (int32 i = 0; i < Part->Num(); ++i)
			{
				FTaskStep& Step = (*Part)[i];
				// "deliver to homes" without a number means everything that was loaded
				if (i > 0 && Step.bHomes && Step.Count == 1)
				{
					Step.Count = (*Part)[i - 1].Count;
				}
				Check(Step, Where + TEXT(" step ") + FString::FromInt(i));
			}
		}
		if (Task.bHasSide)
		{
			Check(Task.Side, Where + TEXT(" side"));
		}
	}
	return Problems.Num() == 0;
}
