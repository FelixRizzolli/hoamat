#pragma once

#include "CoreMinimal.h"
#include "HoamatTaskData.h"

class FHoamatMoney;

/** What the police hear about. Comes from HoamatPeople (somebody called) or from an officer who saw it himself. */
struct HOAMATTASKS_API FPoliceReport
{
	/** Id from police.json; the crimes of HoamatPeople have the same names: Damage, Theft ... */
	FName Offence;
	FVector2D At = FVector2D::ZeroVector;
	/** 0 to 10 */
	float Severity = 3;
	/** 0 to 1: how well the player was described */
	float Certainty = 1;
	/** Somebody finished a call to the police */
	bool bCalled = false;
	bool bOfficerSaw = false;
};

/** An order for HoamatTraffic */
struct HOAMATTASKS_API FUnitOrder
{
	/** Kind of traffic.json, or Officer for a policeman on foot */
	FName Kind;
	FVector2D To = FVector2D::ZeroVector;
	/** Follows the player instead */
	bool bFollow = false;
	bool bBlueLight = true;
	/** Where it starts */
	FVector2D From = FVector2D::ZeroVector;
};

struct HOAMATTASKS_API FUnitSeen
{
	FVector2D At = FVector2D::ZeroVector;
	bool bThere = false;
	/** No way there, stuck or wrecked */
	bool bLost = false;
	/** Has a free view of the player */
	bool bSeesPlayer = false;
	/** Fire engine and ambulance, if HoamatRescue drives them: the crew is busy, the desk waits for it; or it is done */
	bool bWorking = false;
	bool bFinished = false;
};

/** Vehicles and officers. Filled by HoamatTraffic. Metres. */
class HOAMATTASKS_API IPoliceUnits
{
public:
	virtual ~IPoliceUnits() = default;
	/** Number above 0, or 0 if it cannot be sent */
	virtual int32 Send(const FUnitOrder& Order) = 0;
	virtual void Change(int32 Unit, const FUnitOrder& Order) = 0;
	virtual FUnitSeen Get(int32 Unit) const = 0;
	/** Drives away and vanishes out of sight */
	virtual void Dismiss(int32 Unit) = 0;
	/** Width of the road at a place in metres, 0 if there is none within some metres */
	virtual float RoadWidth(const FVector2D& At) const = 0;
	/** A place on the road ahead of the player for a road block. False if there is none. */
	virtual bool FindBlock(const FVector2D& Player, const FVector2D& Velocity, float Near, float Far, FVector2D& Out) const = 0;
	/** What = Police or Tractor stands across the road there; bClosed false takes it away */
	virtual void SetBlock(const FVector2D& At, FName What, bool bClosed) = 0;
};

/** The player as the police see him */
struct HOAMATTASKS_API FPoliceView
{
	FVector2D Player = FVector2D::ZeroVector;
	/** m/s */
	FVector2D Velocity = FVector2D::ZeroVector;
	/** None on foot */
	FName Vehicle;
	int64 Minute = 0;
	bool bDark = false;
};

enum class EPolicePhase : uint8
{
	Calm,
	/** They come, but have not seen the player yet, or have lost him */
	Search,
	/** They see him */
	Chase,
	/** An officer talks to him; for the lower steps */
	Stop,
	/** Arrest, station, cell, release */
	Held
};

enum class EPoliceNews : uint8
{
	/** Attention rose or fell to Step */
	Step,
	Phase,
	/** A scene of police_hospital.json: Scene, Seconds */
	Scene,
	/** Take the player to Place */
	Move,
	/** Turn the clock by Minutes */
	Skip,
	/** Take away what is not allowed: Scene is the kind of things */
	Confiscate,
	/** The vehicle was towed to Place */
	Towed,
	/** Free again */
	Released,
	/** For the people and the radio: Scene is the deed, police or chase */
	Deed,
	/** A fire at At is out, a hurt person was picked up: Id */
	FireOut,
	PickedUp
};

struct HOAMATTASKS_API FPoliceNews
{
	EPoliceNews Kind = EPoliceNews::Step;
	int32 Step = 0, OldStep = 0;
	EPolicePhase Phase = EPolicePhase::Calm;
	FName Scene, Place;
	float Seconds = 0;
	int32 Minutes = 0;
	int32 Cents = 0;
	int32 Id = 0;
	FVector2D At = FVector2D::ZeroVector;
};

struct HOAMATTASKS_API FOffence
{
	FName Id;
	FTaskText Name;
	/** How much attention one brings, at severity 5 */
	float Points = 0.5f;
	/** This kind alone never brings more than this step */
	float Most = 5;
	int32 Fine = 0;
};

/** What the police do at a step */
struct HOAMATTASKS_API FPoliceStep
{
	int32 Officers = 0, Cars = 0, City = 0, Blocks = 0;
	bool bTractor = false;
	/** Follow at speed. Without it they come, look and wait. */
	bool bChase = false;
	/** Arrest instead of a talk */
	bool bArrest = false;
	/** Hidden for so long, one step is gone */
	float FadeSeconds = 40;
	/** Metres around the place where he was last seen */
	float Search = 150;
	int32 CellMinutes = 0;
	/** Of a talk without arrest: only a warning the first time */
	bool bWarnFirst = false;
};

/**
 * The attention of the police in five steps, and the desk that sends fire brigade and ambulance.
 * It only knows what somebody reported or an officer saw. Children are left out of everything: nothing is
 * reported about them as victims, nobody is chased or stopped beside schools and playgrounds with a road block.
 */
class HOAMATTASKS_API FHoamatPolice
{
public:
	bool Read(const FString& Json, const FTaskData& InData, TArray<FString>& Problems);
	void Init(IPoliceUnits& InUnits, FHoamatMoney& InMoney);
	void Reset();

	// --- what happens

	/** True if the police now know of it */
	bool Report(const FPoliceReport& In, int64 Minute);
	/** Hands up, or stopping at the roadside */
	void Surrender();
	/** Other clothes, other vehicle, while nobody looks */
	void ChangeLooks();
	/** The player was knocked out: ambulance, hospital, bill */
	void KnockedOut(const FVector2D& At);
	/** 0 to 1; guilt of the town from the repairs: they know him already */
	void SetReputation(float Guilt) { Known = FMath::Clamp(Guilt, 0.f, 1.f); }

	/** Id is chosen by the caller. Not noticed: it takes longer until somebody sees the smoke. */
	void ReportFire(int32 Id, const FVector2D& At, float Size, bool bNoticed);
	/** False for children: nobody may have been hurt then */
	bool ReportHurt(int32 Id, const FVector2D& At, bool bChild, bool bNoticed);

	void Tick(float Seconds, const FPoliceView& View);

	TArray<FPoliceNews> News;

	// --- to show

	int32 Step() const { return FMath::Clamp(FMath::FloorToInt32(Attention + 0.001f), 0, 5); }
	float GetAttention() const { return Attention; }
	EPolicePhase GetPhase() const { return Phase; }
	bool SeesPlayer() const { return Phase != EPolicePhase::Calm && HiddenFor <= 0; }
	const FVector2D& LastSeen() const { return Seen; }
	float SearchRadius() const;
	/** 0 to 1: how much of the time to the next lower step has passed */
	float Fading() const;
	int32 Arrests() const { return ArrestCount; }
	int32 HospitalVisits() const { return HospitalCount; }
	/** What an arrest would cost now */
	int32 FineNow() const;
	int32 OpenIncidents() const { return Incidents.Num(); }
	int32 UnitsOut() const { return Out.Num(); }
	/** Not in the middle of an arrest */
	bool CanSave() const { return Phase != EPolicePhase::Held; }

	const FOffence* Offence(FName Id) const { return Offences.Find(Id); }
	const FPoliceStep& StepRule(int32 Step) const { return Steps[FMath::Clamp(Step, 0, 5)]; }

	void Save(FJsonObject& Out) const;
	void Load(const FJsonObject* In);

private:
	struct FUnit
	{
		int32 Id = 0;
		FName Kind;
		float Age = 0, Lost = 0, SinceOrder = 0;
		bool bFollows = false;
	};
	struct FCharge
	{
		FName Offence;
		int32 Count = 0;
		int64 Minute = 0;
	};
	struct FRecent
	{
		FName Offence;
		FVector2D At = FVector2D::ZeroVector;
		float Age = 0, Certainty = 0, Given = 0;
	};
	struct FBlock
	{
		FVector2D At = FVector2D::ZeroVector;
		FName What;
		float Age = 0;
	};
	struct FIncident
	{
		int32 Id = 0;
		bool bFire = false;
		FVector2D At = FVector2D::ZeroVector;
		float Wait = 0, Work = 0;
		int32 Unit = 0, Sent = 0;
		float Lost = 0;
	};

	const FTaskData* Data = nullptr;
	IPoliceUnits* Units = nullptr;
	FHoamatMoney* Money = nullptr;

	// from police.json
	TMap<FName, FOffence> Offences;
	TArray<FPoliceStep> Steps;
	TArray<FName> CarBases, CityBases, FireBases, AmbulanceBases, QuietKinds;
	FName Station, Hospital;
	float SightDay = 80, SightNight = 45, StopSpeed = 1.5f, StopSeconds = 2.5f, CarReach = 9, OfficerReach = 3.5f;
	float Narrow = 3.2f, SearchGrowth = 3, SearchMost = 700, OutsideFactor = 2, LooksFactor = 0.5f;
	float QuietRadius = 120, SurrenderPart = 0.7f, ForgetDays = 14, UnitPatience = 25;
	int32 MostFine = 150000, TowFee = 12000, HospitalFee = 2500, HospitalMinutes = 480;
	float FireDelay = 25, HurtDelay = 20, UnnoticedFactor = 3, FireWork = 25, HurtWork = 20;
	float SinceCall = 1000;
	float SceneDefault = 5;

	// state
	float Attention = 0, Known = 0;
	EPolicePhase Phase = EPolicePhase::Calm;
	FVector2D Seen = FVector2D::ZeroVector;
	FVector2D Player = FVector2D::ZeroVector;
	FName Vehicle;
	int64 Now = 0;
	float HiddenFor = 0, FadeTime = 0, StopTime = 0, Clock = 0;
	bool bSurrendered = false, bLooksChanged = false, bResisted = false, bWarned = false;
	int32 ArrestCount = 0, HospitalCount = 0;
	uint32 Dice = 12345;
	TArray<FUnit> Out;
	TArray<FBlock> Blocks;
	TArray<FCharge> Charges;
	TArray<FRecent> Recent;
	TArray<FIncident> Incidents;
	TArray<FPoliceNews> Scenes;
	float SceneLeft = 0;

	float Random();
	void SetAttention(float Value);
	void SetPhase(EPolicePhase Value);
	void SayDeed(const TCHAR* What);
	void PlayScene(const TCHAR* Name);
	FPoliceNews& Queue(EPoliceNews Kind, const TCHAR* Scene = nullptr);
	void ArrangeUnits(const FPoliceView& View);
	void WatchUnits(float Seconds, const FPoliceView& View);
	void ArrangeBlocks(const FPoliceView& View);
	void RemoveBlocks();
	void DismissAll();
	void Talk();
	void Arrest(const FPoliceView& View);
	void TickScenes(float Seconds);
	void TickIncidents(float Seconds);
	void ForgetOld();
	void Charge(FName Offence);
	bool IsQuiet(const FVector2D& At) const;
	FVector2D Nearest(const TArray<FName>& Bases, const FVector2D& To) const;
};
