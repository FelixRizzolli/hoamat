#pragma once

#include "CoreMinimal.h"

class FJsonObject;

// The core of this module (data, runner, money, police, repair) uses only Core and Json, so that it also builds and
// is tested without the engine. Positions are metres on the map, x east and y south, as in the people data.

/** A text of the data in the languages of the game */
struct HOAMATTASKS_API FTaskText
{
	FString De, It, En, Dialect;

	/** Language de, it or en. Never empty as long as one language is there. */
	const FString& In(FName Language) const;
	bool IsEmpty() const { return De.IsEmpty() && It.IsEmpty() && En.IsEmpty(); }
};

/** What the clock and the sky say */
struct HOAMATTASKS_API FTaskMoment
{
	/** Of the game, since 1 January 2000 as in HoamatPeople */
	int64 Minute = 0;
	FName Season = TEXT("summer");
	/** clear cloudy fog rain storm snow */
	FName Weather = TEXT("clear");
	float Temperature = 20;
	bool bHoliday = false;

	int32 MinuteOfDay() const { return int32(Minute % 1440); }
	int32 Day() const { return int32(Minute / 1440); }
	/** 0 is Monday; 1 January 2000 was a Saturday */
	int32 Weekday() const { return int32((Minute / 1440 + 5) % 7); }
	bool IsWorkday() const { return Weekday() < 5 && !bHoliday; }
};

/** Hooks and flags of the people, as far as conditions ask for them */
class HOAMATTASKS_API ITaskFacts
{
public:
	virtual ~ITaskFacts() = default;
	virtual FName HookState(FName Hook) const = 0;
	virtual FString Flag(FName Name) const = 0;
	/** How often something was remembered in the last days */
	virtual int32 Remembers(FName What, float Days) const { return 0; }
};

/** The conditions of the people data that make sense for a task: weekday season weather temperature time holiday hook flag remembers any not */
struct HOAMATTASKS_API FTaskCondition
{
	TArray<FName> Weekdays, Seasons, Weathers;
	bool bTemperature = false, bTime = false;
	float Coldest = 0, Warmest = 0;
	int32 From = 0, To = 0;
	/** -1 no matter, 0 no, 1 yes */
	int32 Holiday = -1;
	TArray<TPair<FName, TArray<FName>>> Hooks;
	/** An empty value: only set */
	TArray<TPair<FName, FString>> Flags;
	FName Remembered;
	float RememberedDays = 7;
	int32 RememberedTimes = 1;
	TArray<FTaskCondition> Any, Not;

	bool IsTrue(const FTaskMoment& Moment, const ITaskFacts* Facts) const;
	void Read(const FJsonObject& From, const FString& Where, TArray<FString>& Problems);
};

struct HOAMATTASKS_API FTaskPlace
{
	FName Id, Kind, Town;
	FTaskText Name;
	/** In front of the door when the place is a house */
	FVector2D At = FVector2D::ZeroVector;
	/** Middle of the house, or At without one. The order of a round goes by it, so that a saved round goes on with the same homes. */
	FVector2D Middle = FVector2D::ZeroVector;
	/** From the house to the street, zero for a place without a house */
	FVector2D Out = FVector2D::ZeroVector;
	float Radius = 15;
};

/** How a step is played. Every "do" of the data is one of these with other words and numbers, see steps.json. */
enum class ETaskGoal : uint8
{
	/** Be there */
	Reach,
	/** Use a number of spots: load, pick, find, fix, paint, put out, destroy, photograph */
	Use,
	/** Bring what was loaded to one place or to several homes */
	Carry,
	/** Move something that is not in the vehicle: push, tow, herd */
	Bring,
	/** Stay near for some time and chase visitors away */
	Stay,
	/** Keep behind somebody without being noticed */
	Follow,
	/** Get hold of somebody who flees */
	Catch,
	/** Points in their order */
	Course,
	Talk,
	/** Until a time of day */
	Wait,
	/** Not be seen by the police for some time */
	Hide,
	/** Until something named happens, see FTaskStep::Event */
	Event
};

struct HOAMATTASKS_API FTaskStepKind
{
	FName Id;
	ETaskGoal Goal = ETaskGoal::Reach;
	/** With {what} {place} {count} {person} {time} */
	FTaskText Text;
	/** The same when the thing is the vehicle itself, which has to stand at the goal */
	FTaskText VehicleText;
	/** Of the world, for the prompt and the gesture: load, dig, photograph ... */
	FName Verb;
	/** Seconds that one use takes */
	float Seconds = 2;
	/** Spots lie this far around the place */
	float Spread = 0;
	/** Played minutes for Stay and Follow, if the step has none */
	float Minutes = 0;
	/** Marker of the map */
	FName Marker;
};

/** Something that is carried, looked for or chased */
struct HOAMATTASKS_API FTaskThing
{
	FName Id;
	FTaskText Name;
	/** So many with one use */
	int32 Batch = 1;
	/** Percent of damage per km/h of a knock above Soft */
	float Fragile = 0.5f;
	float Soft = 8;
	/** It is this vehicle and has to be driven there itself */
	FName Vehicle;
	/** Points of courses.json, for steps that move along the road */
	FName Course;
};

struct HOAMATTASKS_API FTaskCourse
{
	TArray<FVector2D> Points;
	float Length = 0;
	float Radius = 12;
};

struct HOAMATTASKS_API FTaskCrime
{
	/** As in HoamatPeople: Damage, Theft, Assault ... */
	FName Kind;
	/** Exact id that people and radio remember, for example ape_stolen */
	FName What;
	float Severity = 0;
};

struct HOAMATTASKS_API FTaskStep
{
	FName Do, What, At, To, Person, Vehicle;
	int32 Count = 1;
	/** Played minutes, because the clock of the game runs faster. 0 is no limit. */
	float MaxMinutes = 0;
	/** Percent. 0 is no limit. */
	float MaxDamage = 0;
	/** Time of day for Wait */
	int32 Until = -1;
	/** People or animals who come while the player guards */
	int32 Visitors = 0;
	/** Tells the police system what it was, when done */
	FTaskCrime Crime;
	/** The step is also done when this happens (FTaskRunner::Happened) for what the job is about */
	FName Event;
	/** Own text instead of that of the kind */
	FTaskText Text;
	FName HomesTown;
	bool bHomes = false;

	const FTaskStepKind* Kind = nullptr;
};

struct HOAMATTASKS_API FTaskReward
{
	float Euro = 0, Opinion = 0, TownOpinion = 0;
	/** In words, from the content */
	FString Extra;
	/** What it means, from economy.json */
	FName Perk;
};

/** A job that exists only because something has happened */
struct HOAMATTASKS_API FTaskCause
{
	/** For example herd_escaped. None: an ordinary job */
	FName Event;
	/** Only if it happened to this one. None: to anyone */
	FName About;
	/** Takes the offer back */
	FName Ends;
	/** Hours of the game after which nobody offers it any more. 0: as long as it lasts */
	float Hours = 0;
};

struct HOAMATTASKS_API FTaskDef
{
	FName Id;
	/** Stories hang on a hook of the people and are offered in their talks */
	bool bStory = false;
	FName Giver;
	FTaskText Title, Offer, Done, DoneMischief;
	/** What the giver says when time or damage ended it. Empty: the general words of steps.json */
	FTaskText Failed;
	FString Goal;
	FTaskCondition When;
	/** With an event the giver may be missing: then it is the person of the event */
	FTaskCause On;
	FName Vehicle;

	/** For stories: until the turn */
	TArray<FTaskStep> Steps;
	/** For stories: after the turn, by the answer in the middle talk */
	TArray<FTaskStep> Kind, Mischief;
	/** For stories: who speaks in the middle */
	FName TurnPerson;

	/** For jobs: may be done on the side from step SideFrom on, and turns the job into mischief */
	bool bHasSide = false;
	FTaskStep Side;
	FTaskText SideText;
	int32 SideFrom = 0;
	/** The job is over with it, the other steps are left out */
	bool bSideEnds = false;

	FTaskReward Reward;
	float MischiefFactor = 1;
	float MischiefTownOpinion = 0;
	FName MischiefPerk;

	/** How often a step may be tried again before the task has failed */
	int32 Tries = 0;
	/** Days until it can be done again; below zero never */
	float AgainDays = 1;
};

/** Numbers of the steps, from steps.json */
struct HOAMATTASKS_API FTaskRules
{
	/** Seconds one may leave a place that has to be guarded */
	float AwaySeconds = 25;
	/** Metres to somebody who is followed: nearer is noticed, further is lost */
	float FollowNear = 12, FollowFar = 130;
	float NoticedSeconds = 5, LostSeconds = 20;
	float CatchNear = 9, CatchSeconds = 4, CatchFar = 450;
	float VisitorSeconds = 40, VisitorDamage = 25;
	/** Without the person this long at the place, a message is left there */
	float NoteSeconds = 20;
	/** Seconds after which something that has vanished is put there again */
	float MissingSeconds = 8;
	int32 MaxJobs = 3;
	/** So many spots stand there at once */
	int32 SpotsAtOnce = 8;
};

/** One line of police, hospital or radio */
struct HOAMATTASKS_API FTaskScene
{
	FName Phase, Speaker;
	int32 Attention = 0, Times = 0;
	TArray<FTaskText> Texts;
};

/** Everything the tasks read. Unchanged content: hooks, places, small_jobs, police_hospital. Own: steps, things, courses, stories, jobs_play. */
class HOAMATTASKS_API FTaskData
{
public:
	TArray<FTaskDef> Tasks;
	TMap<FName, FTaskPlace> Places;
	TMap<FName, FTaskStepKind> Kinds;
	TMap<FName, FTaskThing> Things;
	TMap<FName, FTaskCourse> Courses;
	TArray<FTaskScene> Scenes;
	FTaskRules Rules;
	/** Words of the interface by key: reasons for failing and so on */
	TMap<FName, FTaskText> Words;

	/** Any number of files in any order, then Finish. False if the text is no JSON. */
	bool AddFile(const FString& Name, const FString& Json);
	/** Joins jobs and stories with what this module adds and checks everything. True if nothing is wrong. */
	bool Finish();
	TArray<FString> Problems;

	const FTaskDef* Find(FName Id) const;
	const FTaskPlace* Place(FName Id) const { return Places.Find(Id); }
	const FTaskThing& Thing(FName Id) const;
	/** All homes of a town, in a fixed order */
	TArray<FName> Homes(FName Town) const;
	const FTaskText* Word(FName Key) const { return Words.Find(Key); }
	/** A line for a scene, null if there is none. Pick chooses one of several. */
	const FTaskText* Line(FName Phase, int32 Attention, int32 Times, uint32 Pick) const;

private:
	TMap<FName, TSharedPtr<FJsonObject>> StoryPlay, JobPlay;
	FTaskThing Unknown;

	void ReadStep(const FJsonObject& From, FTaskStep& Out, const FString& Where);
	void ReadSteps(const FJsonObject& From, const TCHAR* Field, TArray<FTaskStep>& Out, const FString& Where);
	void ReadJob(const FJsonObject& From);
	void ReadHook(const FJsonObject& From);
	void AddPlay(FTaskDef& Task, const FJsonObject& Play);
	void Check(FTaskStep& Step, const FString& Where);
};
