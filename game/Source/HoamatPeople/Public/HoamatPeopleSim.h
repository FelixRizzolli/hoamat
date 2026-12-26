#pragma once

#include "CoreMinimal.h"
#include "HoamatPeopleMind.h"
#include "HoamatPeoplePlanner.h"
#include "HoamatPeopleSim.generated.h"

UENUM(BlueprintType, meta = (ScriptName = "HoamatCrimeKind"))
enum class EHoamatCrime : uint8
{
	RecklessDriving,
	Damage,
	Theft,
	Threat,
	Robbery,
	Assault,
	HitAndRun,
	Explosion,
	/** Noise and silly tricks */
	Nuisance,
	/** Arson, or with bByPlayer = false a fire that is nobody's fault: whoever sees it calls for help */
	Fire
};

/** Something forbidden that happened. Any system may report one. */
USTRUCT(BlueprintType)
struct HOAMATPEOPLE_API FHoamatCrime
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	EHoamatCrime Kind = EHoamatCrime::Damage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	FVector Location = FVector::ZeroVector;

	/** 1 = a flower pot, 4 = a car door, 7 = a fight, 10 = an explosion */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	float Severity = 3;

	/** Person it was done to, if any */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	FName Victim;

	/** What exactly it was, for example ape_stolen or bench_broken: victim and witnesses remember it, texts and radio ask for it. Empty: a general word for the kind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	FName What;

	/** False for crimes of others: nobody is angry with the player then */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People")
	bool bByPlayer = true;
};

/** For the police system */
USTRUCT(BlueprintType)
struct HOAMATPEOPLE_API FHoamatCrimeSeen
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "People")
	FHoamatCrime Crime;

	UPROPERTY(BlueprintReadOnly, Category = "People")
	FName Witness;

	/** False: somebody saw it. True: the same person has now finished a call to the police. */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	bool bCalledPolice = false;

	/** 0 to 1: how well the witness can describe the player */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	float Certainty = 0;

	/** Only heard, not seen: Certainty is low and nobody knows who it was */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	bool bHeard = false;

	/** The witness is from the police: no call is needed */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	bool bOfficer = false;
};

/** What a person does instead of the plan */
UENUM(BlueprintType)
enum class EHoamatReaction : uint8
{
	None,
	Look,
	Greet,
	Angry,
	Film,
	Help,
	Lead,
	Talk,
	StepAside,
	CallPolice,
	FightBack,
	GiveIn,
	Flee,
	Fallen
};

/** The player as the persons see him, and the camera */
struct FPeopleView
{
	FVector Player = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	FVector Eye = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	/** Cosine of half the view angle, with some margin */
	float Cosine = 0.5f;
	bool bInVehicle = false;
};

/** Something said, ready to be shown and heard */
struct FPeopleLine
{
	int32 Person = INDEX_NONE;
	/** In the language of the game */
	FText Text;
	/** In the language of the person, for the voice */
	FString Spoken;
	FName Language;
	FName Voice;
	FName Gesture;
	FName Mood;
	/** Time to read it */
	float Seconds = 2;
	/** Part of a talk with the player: its window shows the words already */
	bool bInTalk = false;
};

enum class EPeopleAnswer : uint8 { Choice, AskOffer, Accept, Leave };

struct FPeopleOption
{
	FText Text;
	int32 Choice = INDEX_NONE;
	EPeopleAnswer Kind = EPeopleAnswer::Choice;
	FPeopleOffer Offer;
};

/** The talk with the player */
struct FPeopleTalk
{
	int32 Person = INDEX_NONE;
	int32 Dialogue = INDEX_NONE;
	int32 Node = INDEX_NONE;
	FPeopleLine Line;
	/** Empty: go on with Continue */
	TArray<FPeopleOption> Options;

	bool IsOpen() const { return Person >= 0; }
};

struct FPeopleStats
{
	int32 Known = 0;
	int32 Bodies = 0;
	int32 Near = 0;
	int32 MostBodies = 0;
	int32 Appeared = 0;
	/** Times somebody had to wait out of sight, because the player would have seen them appear */
	int32 HeldBack = 0;
	/** Appeared or vanished in view of the player. Must be 0. */
	int32 SeenPops = 0;
	/** A spot was still taken on arrival */
	int32 SpotTaken = 0;
	int32 Retries = 0;
	int32 Stuck = 0;
	int32 Reactions = 0;
	/** Searches for a way on foot */
	int32 Ways = 0;
	/** Last and longest frame in milliseconds */
	float Milliseconds = 0;
	float LongestMilliseconds = 0;
	/** Longest time in one frame for looking whether a wall hides somebody */
	float LongestSightMilliseconds = 0;
	/** Part of Milliseconds that the bodies needed at the end of the frame */
	float BodiesMilliseconds = 0;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FPeopleSaid, const FPeopleLine&);
DECLARE_MULTICAST_DELEGATE_OneParam(FPeopleTalkChanged, const FPeopleTalk&);
DECLARE_MULTICAST_DELEGATE_OneParam(FPeopleCrimeSeen, const FHoamatCrimeSeen&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FPeopleReacted, int32 /*Person*/, EHoamatReaction);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FPeopleEvent, int32 /*Person*/, FName /*Name*/, const FString& /*Value*/);

/**
 * The living people: who has a body, what they do, how they react and talk. Without a world, so that a week can
 * be simulated in a test. Persons far away cost nothing, their place follows from the plan and the clock.
 */
class HOAMATPEOPLE_API FPeopleSim
{
public:
	FPeopleMind Mind;
	FPeoplePlanner Planner;
	FPeopleStats Stats;

	/** Remarks in passing */
	FPeopleSaid OnSaid;
	FPeopleTalkChanged OnTalk;
	FPeopleCrimeSeen OnCrimeSeen;
	FPeopleReacted OnReaction;
	/** The effect "event" of a dialogue */
	FPeopleEvent OnEvent;

	/** Everything passed in must live longer than this */
	void Init(const FPeopleData& InData, const UHoamatPeopleSettings& InSettings, IPeopleWorld& InWorld, IPeopleMovement& InMovement, IPeopleBodies& InBodies, uint32 InSeed);
	void Tick(float Seconds, const FPeopleView& InView);
	/** After loading, travelling or skipping time: everybody goes where the plan says, also in view */
	void Resync();
	/** Changes one of the neighbours while running. All bodies are made again. */
	void Connect(IPeopleWorld& InWorld, IPeopleMovement& InMovement, IPeopleBodies& InBodies);
	/** Jobs in talks, null for none */
	void ConnectOffers(IPeopleOffers* InOffers) { Offers = InOffers; AskAgainAt.Reset(); }

	// --- what happens around them

	void Horn(const FVector& At, bool bByPlayer);
	/** Every frame for every moving vehicle near persons. The player's own is known from the view. */
	void Vehicle(const FVector& At, const FVector& Velocity, bool bByPlayer);
	void Hit(int32 Person, const FVector& Velocity, bool bByPlayer, bool bByVehicle);
	/** Fire, explosion, falling rocks: everybody runs */
	void Danger(const FVector& At, float Radius);
	void Crime(const FHoamatCrime& Crime);
	/** Something the player did that only needs to be known and remembered */
	void Deed(FName What, const FVector& At, int32 Person);
	/** Somebody may need help here */
	void Crash(const FVector& At, float Strength, bool bByPlayer);
	bool Remark(int32 Person, FName Event, FName Partner = NAME_None);

	/** Children cannot be hurt; other systems must ask before they hurt somebody */
	bool CanBeHurt(int32 Person) const;

	// --- talking

	/** The person the player could talk to from here, below 0 if none */
	int32 FindPartner(const FVector& From, const FVector& Direction) const;
	bool StartTalk(int32 Person);
	void Choose(int32 Option);
	void Continue();
	void EndTalk();
	const FPeopleTalk& Talk() const { return Talking; }

	// --- state

	bool HasBody(int32 Person) const { return LiveIndex.IsValidIndex(Person) && LiveIndex[Person] >= 0; }
	/** Only those get a body whom the player has a reason to meet, see IPeopleOffers::IsAwaited */
	bool bOnlyAwaited = false;
	/** True if something solid is between two points. Without it everything in view counts as seen. */
	TFunction<bool(const FVector& /*From*/, const FVector& /*To*/)> IsBlocked;
	/** Milliseconds per frame for planning the first days and for new bodies. 0 does everything at once, as in tests. */
	float FrameLimit = 0;
	/** The first days are not planned yet, so everybody is still at home and has no body */
	bool IsStarting() const { return bStarting; }
	/** Somebody whom the player can find now: not asleep and not behind a closed door. Who has a job for the player waits in front of the door. */
	bool CanBeMet(int32 Person) const;

	/** The real position of a visible person, otherwise the one from the plan */
	FVector PositionOf(int32 Person) const;
	EHoamatReaction ReactionOf(int32 Person) const;
	/** What somebody is doing, below 0 while on the way */
	int32 ActivityOf(int32 Person) const;
	int32 PlaceOf(int32 Person) const;
	/** Index of the spot of a person with a body, else below 0 */
	int32 SpotOf(int32 Person) const;
	/** Spots with two persons. Must be 0. */
	int32 CountCrowdedSpots() const;

private:
	enum class EDoing : uint8 { Loose, AtSpot, Waiting, Going };

	struct FReacting
	{
		EHoamatReaction Kind = EHoamatReaction::None;
		float Left = 0;
		FVector Point = FVector::ZeroVector;
		int32 Other = INDEX_NONE;
		bool bByPlayer = false;
		bool bDone = false;
	};

	/** One corner of a way that the persons walk without the movement system */
	struct FStep
	{
		FVector At = FVector::ZeroVector;
		/** Between walls the height comes from the data and not from the ground */
		bool bInside = false;
	};

	/** A person with a body */
	struct FLive
	{
		int32 Person = INDEX_NONE;
		int32 Age = 30;
		bool bNear = false;
		bool bInVehicle = false;
		FVector Pos = FVector::ZeroVector;
		float Yaw = 0;
		float Speed = 0;
		EDoing Doing = EDoing::Loose;
		/** Where the person is or goes to */
		int32 Spot = INDEX_NONE;
		int32 Place = INDEX_NONE;
		int32 Activity = INDEX_NONE;
		int32 StayUntil = 0;
		FVector Goal = FVector::ZeroVector;
		/** Walking without the movement system: some steps aside, running away */
		bool bLocal = false;
		float LocalSpeed = 0;
		/** What follows after Goal, the next one last */
		TArray<FStep> Steps;
		bool bGoalInside = false;
		/** Begins when the steps out of the last place are done */
		TOptional<FPeopleTrip> Trip;
		/** The place on whose own ground the person is, between door and common way */
		int32 Ground = INDEX_NONE;
		FReacting React;
		/** On a spot of a house that nobody can enter, but standing in front of its door for the player */
		bool bAtDoor = false;
		/** Went through a closed door: the body goes at the end of the frame */
		bool bGone = false;
		TOptional<FHoamatCrime> Saw;
		float ThinkIn = 0;
		float LookLeft = 0;
		float ChatIn = 5;
		int32 ReplyTo = INDEX_NONE;
		float SilentFor = 0;
		/** Minute of the last noise that was reported */
		double HeardAt = -1000;
		float StuckFor = 0;
		int32 Tries = 0;
		FVector LastPos = FVector::ZeroVector;
		FName Gesture;
	};

	struct FVehicleNow
	{
		FVector At;
		FVector Velocity;
		bool bByPlayer;
	};

	const FPeopleData* Data = nullptr;
	const UHoamatPeopleSettings* Settings = nullptr;
	IPeopleWorld* World = nullptr;
	IPeopleMovement* Movement = nullptr;
	IPeopleBodies* Bodies = nullptr;
	IPeopleOffers* Offers = nullptr;
	uint32 Seed = 0;
	FRandomStream Random;

	FPeopleView View;
	TArray<FLive> Live;
	TArray<int32> LiveIndex;
	/** Person on a spot, only those with a body */
	TArray<int32> Occupant;
	TArray<int32> PlanVersion;
	/** Real seconds in which somebody stays inside after running away */
	TMap<int32, float> Hiding;
	TArray<FVehicleNow> Vehicles;
	TMap<FName, TArray<int32>> RemarksByEvent;
	/** Person and remark, minute until which it is not said again */
	TMap<uint64, double> Cooldowns;
	TArray<double> GreetedAt;
	TArray<double> RecklessAt;

	double Now = 0;
	double LastNow = -1;
	int32 Checked = 0;
	float CheckRest = 0;
	int32 NextWay = 0;
	bool bStarting = false;
	/** Real seconds of all frames */
	double Clock = 0;
	mutable TMap<int32, TPair<double, bool>> AskAgainAt;
	/** Spent in this frame on lines of sight */
	double SightMilliseconds = 0;
	/** Seconds in which persons may appear in view, after a start or a jump */
	float Grace = 0;
	int32 WeatherHour = INDEX_NONE;
	bool bWasBad = false;
	double NextRainCheck = 0;
	/** Places that children keep away from, and the real seconds left */
	TArray<TPair<FVector, float>> Dangers;
	TArray<int32> ReplanQueue;
	FPeopleTalk Talking;
	int32 LeadPlace = INDEX_NONE;
	/** Node of the talk in which jobs are offered */
	int32 OfferNode = INDEX_NONE;
	int32 TalkCount = 0;

	// levels of detail
	void ContinueStart();
	void PlanAhead();
	void FindWays();
	void WatchWeather();
	void CheckLevels(float Seconds);
	/** In the picture and near enough, walls not considered */
	bool IsSeen(const FVector2D& Pos, float Margin = 0) const;
	/** The same with walls. When the time for this frame is used up the answer is yes, and the caller tries again later. */
	bool CouldNotice(const FVector& Feet);
	bool IsBehindWall(const FVector& Feet) const;
	/** The answer of the job system, kept for half a second */
	bool IsAwaited(int32 Person) const;
	/** Place behind whose closed door somebody is now, below 0 if none */
	int32 HiddenIn(int32 Person, const FPeopleWhere& Where) const;
	/** One step behind the door of a closed house */
	FVector BehindDoor(int32 Place) const;
	/** Where somebody waits for the player in front of a house, beside those who are there already */
	FVector DoorstepOf(int32 Place, int32 Person) const;
	bool IsInside(const FLive& L) const { return L.Doing == EDoing::AtSpot && !L.bAtDoor && Data->Spots[L.Spot].bIndoor; }
	void TryAppear(int32 Person);
	void Vanish(int32 Index);

	// following the plan
	void Think(FLive& L);
	void Follow(FLive& L);
	void Move(FLive& L, float Seconds);
	void GoTo(FLive& L, const FPeopleEntry& Entry);
	void Arrive(FLive& L);
	/** Way out of the own ground, way in, and what is between door and spot */
	void StepsOut(const FLive& L, TArray<FStep>& Out) const;
	void StepsIn(const FLive& L, int32 Spot, bool bFromDoor, bool bAtDoor, TArray<FStep>& Out) const;
	void NextStep(FLive& L);
	void Depart(FLive& L);
	void GoIn(FLive& L);
	FVector PointOf(int32 Spot, float Near) const;
	void LeaveSpot(FLive& L);
	void StandAside(FLive& L);
	void WatchStuck(FLive& L, float Seconds);
	void SetGesture(FLive& L, FName Name, FName Prop = NAME_None);
	void ShowActivity(FLive& L);
	void Walk(FLive& L, const FVector& Goal, float Speed);

	// senses and reactions
	bool Begin(FLive& L, EHoamatReaction Kind, float Seconds, const FVector& Point, bool bByPlayer = false);
	void End(FLive& L);
	void UpdateReaction(FLive& L, float Seconds);
	void Sense(FLive& L);
	void SenseVehicles(FLive& L);
	void Chat(FLive& L, float Seconds);
	void Flee(FLive& L, const FVector& From, bool bByPlayer);
	void RunFrom(FLive& L);
	void Witness(FLive& L, const FHoamatCrime& Crime);
	void Suffer(FLive& L, const FHoamatCrime& Crime);
	bool CanSee(const FLive& L, const FVector& Point) const;
	bool IsChild(const FLive& L) const;
	const FVector* DangerNear(const FVector& Point) const;
	void NoteDanger(const FVector& At);
	float Trait(const FLive& L, PeopleWords::ETrait Kind) const { return Data->Persons[L.Person].Traits[Kind]; }

	// talking
	FPeopleContext ContextOf(int32 Person, FName Partner = NAME_None) const;
	FPeopleLine MakeLine(int32 Person, const FPeopleText& Text) const;
	void ShowNode(int32 Node);
	void Apply(const TArray<FPeopleEffect>& Effects);
	FLive* FindLive(int32 Person) { return HasBody(Person) ? &Live[LiveIndex[Person]] : nullptr; }
};
