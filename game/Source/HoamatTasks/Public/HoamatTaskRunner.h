#pragma once

#include "CoreMinimal.h"
#include "HoamatTaskData.h"

class FHoamatMoney;

/** Something that a task needs in the world */
struct HOAMATTASKS_API FTaskProp
{
	FName Task, What;
	/** spot: use it. visitor: comes nearer and has to be sent away. push, tow, herd: is moved by the player.
	 *  flee: runs or drives away from the player. lead: goes its own way along the course. */
	FName Behaviour = TEXT("spot");
	/** For the prompt and the gesture, for example load */
	FName Verb;
	FVector2D At = FVector2D::ZeroVector;
	/** Where it wants to go or has to go */
	FVector2D To = FVector2D::ZeroVector;
	FName Course;
	/** So long the use takes */
	float Seconds = 2;
	int32 Count = 1;
};

/** What the tasks need from the game. All places in metres. */
class HOAMATTASKS_API ITaskWorld
{
public:
	virtual ~ITaskWorld() = default;

	virtual FTaskMoment Moment() const = 0;
	virtual FVector2D Player() const = 0;
	/** None on foot. Names as in the content: fendt, ape50 ... */
	virtual FName Vehicle() const = 0;
	virtual bool IsSeenByPolice() const = 0;

	/** Puts something there and returns a number above 0 for it */
	virtual int32 Place(const FTaskProp& Prop) = 0;
	/** False if it is no longer there */
	virtual bool Where(int32 Handle, FVector2D& Out) const = 0;
	virtual void Remove(int32 Handle) = 0;

	/** A vehicle for the time of the task, near the place. Again for the same task: it was lost, bring another one. */
	virtual void LendVehicle(FName Task, FName Vehicle, const FVector2D& Near) = 0;
	virtual void TakeVehicleBack(FName Task) = 0;

	/** The player did something forbidden as part of a task */
	virtual void ReportCrime(const FTaskCrime& Crime, const FVector2D& At) = 0;
};

class HOAMATTASKS_API ITaskPeople : public ITaskFacts
{
public:
	virtual void SetHook(FName Hook, FName State) = 0;
	/** An empty value clears it */
	virtual void SetFlag(FName Name, const FString& Value) = 0;
	virtual void ChangeOpinion(FName Person, float Opinion, float TownOpinion) = 0;
	/** False if nobody knows */
	virtual bool WherePerson(FName Person, FVector2D& Out) const = 0;
};

enum class ETaskNews : uint8
{
	Started,
	/** The next step has begun */
	Step,
	Progress,
	/** The step went wrong and begins again; Reason says why */
	Again,
	/** The mischief on the side is possible now, or done */
	SideOpen,
	SideDone,
	/** Story: somebody wants to talk */
	Turn,
	Done,
	Failed,
	Cancelled
};

struct HOAMATTASKS_API FTaskNews
{
	ETaskNews Kind = ETaskNews::Started;
	FName Task;
	/** time damage left lost noticed away vehicle arrest hospital */
	FName Reason;
	/** kind or mischief */
	FName Path;
	int32 Cents = 0;
	FName Perk;
};

/** One step while it is played */
struct HOAMATTASKS_API FTaskStepRun
{
	int32 Done = 0, Needed = 1;
	/** Played seconds since it began */
	float Seconds = 0;
	/** Seconds that count: guarded, followed, hidden */
	float Held = 0;
	/** Seconds in which something is wrong: too far, too near, vanished */
	float Wrong = 0, Close = 0;
	float Damage = 0;
	TArray<FVector2D> Spots;
	TArray<int32> Handles;
	/** For visitors: when the running one came */
	int32 VisitorsCome = 0;
	float VisitorSince = 0;
	bool bBegun = false;
};

/** Something that has happened and is not over yet */
struct HOAMATTASKS_API FTaskHappening
{
	FName Event;
	/** The herd, vehicle, house ... */
	FName About;
	/** Whom it concerns */
	FName Person;
	FVector2D At = FVector2D::ZeroVector;
	int64 Minute = 0;
};

struct HOAMATTASKS_API FTaskRun
{
	const FTaskDef* Def = nullptr;
	/** Story between the two halves */
	bool bTurn = false;
	/** Second half of a story */
	bool bSecond = false;
	FName Path;
	int32 Index = 0;
	int32 TriesLeft = 0;
	int32 Seed = 0;
	FTaskStepRun Main, Side;
	bool bSideOpen = false, bSideDone = false;
	/** For jobs with an event: what began it */
	FTaskHappening Cause;
	/** Awaited events that came, also before their step */
	TArray<FName> Heard;
};

struct HOAMATTASKS_API FTaskHistory
{
	int32 Done = 0, Mischief = 0, Failed = 0;
	int64 LastMinute = 0;
	bool bLastFailed = false;
};

/** For the list and the markers of the interface */
struct HOAMATTASKS_API FTaskShown
{
	FName Id;
	bool bStory = false, bTracked = false;
	FString Title, Step, Side;
	int32 Done = 0, Needed = 1;
	/** Below zero: no limit */
	float SecondsLeft = -1;
	/** Percent, below zero: no limit */
	float Damage = 0, MaxDamage = -1;
	FName Marker;
	TArray<FVector2D> Markers;
};

/** Plays the tasks. Tell it what the player does, call Tick, read News. */
class HOAMATTASKS_API FTaskRunner
{
public:
	void Init(const FTaskData& InData, ITaskWorld& InWorld, ITaskPeople& InPeople, FHoamatMoney& InMoney);

	// --- jobs. Stories begin by themselves when their hook becomes active.

	/** Jobs this person has now. None: of everybody. */
	TArray<FName> Offers(FName Person) const;
	/** Null if it can start, else a key of the words */
	const TCHAR* WhyNot(FName Id) const;
	bool Start(FName Id);
	void Cancel(FName Id);
	void Track(FName Id) { Tracked = Id; }
	/** Who offers and pays it; for jobs of an event perhaps the person of the event */
	FName GiverOf(FName Id) const;
	FName GetTracked() const { return Tracked; }

	// --- what happens

	void Tick(float Seconds);
	/** The player used something that Place made */
	void Use(int32 Handle);
	void Talked(FName Person);
	/** A knock of the vehicle or a fall on foot */
	void Bump(float KilometresPerHour);
	/** A vehicle is wrecked or gone */
	void VehicleLost(FName Vehicle);
	/** Something with a name happened. It may open or end the offer of jobs, and end the step of a running one.
	 * Not by the player: a job that ends with it is cancelled without pay or blame. The same again renews the offer. */
	void Happened(FName Event, FName About, const FVector2D& At, FName Person = NAME_None, bool bByPlayer = true);
	/** Arrest or hospital: what had to be quick is over */
	void Interrupted(FName Reason);

	TArray<FTaskNews> News;

	const TArray<FTaskRun>& Running() const { return Runs; }
	const FTaskRun* FindRun(FName Id) const;
	const FTaskStep* CurrentStep(const FTaskRun& Run) const;
	const FTaskHistory* GetHistory(FName Id) const { return History.Find(Id); }
	TArray<FTaskShown> Show(FName Language) const;

	void Save(FJsonObject& Out) const;
	/** Null starts from the beginning */
	void Load(const FJsonObject* In);

private:
	const FTaskData* Data = nullptr;
	ITaskWorld* World = nullptr;
	ITaskPeople* People = nullptr;
	FHoamatMoney* Money = nullptr;
	TArray<FTaskRun> Runs;
	TMap<FName, FTaskHistory> History;
	/** Only what some job waits for, oldest first */
	TArray<FTaskHappening> Happenings;
	FName Tracked;
	float UntilHooks = 0;
	/** The player in the last tick, and how fast he goes, m/s */
	FVector2D LastPlayer = FVector2D::ZeroVector;
	float PlayerSpeed = 0;

	enum class EResult : uint8 { Goes, Done, Failed };

	/** Null: nothing like that, or too long ago */
	const FTaskHappening* CauseOf(const FTaskDef& Def) const;
	const TArray<FTaskStep>& Part(const FTaskRun& Run) const;
	FTaskRun& Add(const FTaskDef& Def);
	void Say(ETaskNews Kind, const FTaskRun& Run, FName Reason = NAME_None);
	void Begin(FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On);
	void Clear(FTaskStepRun& On);

	EResult Advance(FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, float Seconds, FName& Reason);
	bool Watch(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, int32 Index, float Seconds, FVector2D& At);
	FVector2D Goal(const FTaskStep& Step) const;
	void OnStepDone(FTaskRun& Run, const FTaskStep& Step);
	/** False: the task is over */
	bool Next(FTaskRun& Run);
	bool Wrong(FTaskRun& Run, FName Reason);
	void OpenSide(FTaskRun& Run);
	void Finish(FTaskRun& Run);
	void Forget(FTaskRun& Run);
	void CheckHooks();
	/** Where the thing of a spot stands now */
	FVector2D SpotOf(const FTaskStepRun& On, int32 Index) const;
	FVector2D PlaceAt(FName Id) const;
	float RadiusOf(FName Id) const;
	bool UseIn(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On, int32 Handle);
	void ShowSpots(const FTaskRun& Run, const FTaskStep& Step, FTaskStepRun& On);
	FString Fill(const FTaskText& Text, const FTaskStep& Step, FName Language) const;
};
