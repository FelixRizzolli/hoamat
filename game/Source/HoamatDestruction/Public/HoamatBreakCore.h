#pragma once

#include "CoreMinimal.h"
#include "HoamatBreakData.h"

/** One thing that stands somewhere and can break */
struct FBreakThing
{
	/** The same in every session; the damage list and the repair crews use it */
	int64 Id = 0;
	int32 Kind = INDEX_NONE;
	/** Middle of the foot, in metres */
	FVector At = FVector(0, 0, 0);
	float Yaw = 0;
	/** Along x, to close a row */
	float Stretch = 1;
	/** 0 whole .. 1 broken */
	float Wear = 0;
	/** Where the blow went to, in degrees */
	float BlowYaw = 0;
	/** Degrees of the tilt when broken, less on rising ground; below zero: as in the kind */
	float Lies = -1;
	uint8 Stage = 0;
	bool bLive = false, bProtected = false;
	/** Broken by fire, or burnt after it broke: black, and stage 3 in the damage list */
	bool bBurnt = false;
	/** As the damage list has it */
	uint8 Saved() const { return bBurnt ? 3 : Stage; }
	/** Neighbours in a row */
	int32 Prev = INDEX_NONE, Next = INDEX_NONE;
	/** Stands or hangs on this one */
	int32 Parent = INDEX_NONE, Child = INDEX_NONE, Sibling = INDEX_NONE;
	/** Lamps and boxes with the same number hang on the same cable; 0: none */
	int32 Circuit = 0;
	uint32 Seen = 0;
	double NextKnock = 0;
};

/** What somebody or something does to a thing */
struct FBreakBlow
{
	FVector At = FVector(0, 0, 0);
	/** Unit length */
	FVector Dir = FVector(1, 0, 0);
	/** m/s, for the pieces */
	float Speed = 3;
	/** kN */
	float Force = 0;
	/** kJ */
	float Energy = 0;
	/** Vehicle, Blow, Thrown, Explosion, Fall, Pull, Fire */
	FName Cause;
	/** The player is to blame */
	bool bPlayer = false;
};

/** A vehicle or a flying thing. It breaks what it can before physics makes it stop there. */
struct FBreakMover
{
	int32 Key = 0;
	FVector At = FVector(0, 0, 0);
	FVector Half = FVector(1, 1, 1);
	float Yaw = 0;
	FVector Velocity = FVector(0, 0, 0);
	float Mass = 1000;
	/** Force with which it can go on pushing (kN) */
	float Push = 0;
	/** Force at which its own front gives way (kN) */
	float Crush = 220;
	/** Stiffness of its front (kN/m) */
	float Stiff = 900;
	FName Cause;
	bool bPlayer = false;
};

struct FBreakContact
{
	int32 Thing = INDEX_NONE;
	FVector At = FVector(0, 0, 0);
	FVector Dir = FVector(0, 0, 0);
	/** Loss of speed in km/h, as the impacts of HoamatVehicles count */
	float Lost = 0;
	/** The thing held: physics makes the crash */
	bool bHeld = false;
};

enum class EBreakNews : uint8
{
	/** Stage changed: pieces, dust, sound, damage list */
	Stage,
	/** A blow that only knocked */
	Knock,
	/** Whole again */
	Repaired,
	Dark,
	Light,
	/** The top of a tree or a pole reached the ground */
	Thud,
	WaterOn,
	WaterOff,
	/** Burnt down. Comes after Stage if it was still standing. */
	Burnt
};

struct FBreakNews
{
	EBreakNews What = EBreakNews::Stage;
	int32 Thing = INDEX_NONE;
	uint8 Old = 0, Stage = 0;
	FVector At = FVector(0, 0, 0);
	FVector Dir = FVector(1, 0, 0);
	float Speed = 0;
	/** 0..1 for sounds */
	float Strength = 0;
	FName Cause;
	bool bPlayer = false;
};

struct FBreakPose
{
	FVector At = FVector(0, 0, 0);
	FQuat Turn = FQuat::Identity;
};

struct FBreakPiece
{
	EBreakShape Shape = EBreakShape::Box;
	EBreakLook Look = EBreakLook::Solid;
	FVector Size = FVector(1, 1, 1);
	FVector At = FVector(0, 0, 0);
	FQuat Turn = FQuat::Identity;
	FVector Velocity = FVector(0, 0, 0);
	/** Own mesh, or empty */
	FString Mesh;
	/** Radians per second */
	FVector Spin = FVector(0, 0, 0);
	FVector Colour = FVector(0.5, 0.5, 0.5);
	float Mass = 1;
};

/**
 * All breakable things of the loaded world: who stands where, what a blow does, what falls after it. Knows
 * nothing of Unreal's world; the subsystem shows it and passes on the news.
 */
class HOAMATDESTRUCTION_API FBreakCore
{
public:
	void Init(const FBreakData& InData);

	// Building
	int32 Add(FName Kind, int64 Id, const FVector& At, float Yaw, float Stretch = 1);
	/** Neighbours in a row; each thing has one before and one after it */
	void Link(int32 Before, int32 After);
	/** This one stands or hangs on that one */
	void PutOn(int32 Thing, int32 On);
	void SetCircuit(int32 Thing, int32 Circuit);
	/** Streamed out. The number is used again later. */
	void Remove(int32 Thing);

	// Breaking
	/** What the blow used up, in kJ */
	float Hit(int32 Thing, const FBreakBlow& Blow);
	/** Changes the velocity of the mover by what breaking costs it */
	void Drive(FBreakMover& Mover, float Seconds, TArray<FBreakContact>& Contacts);
	/** Strength 0..1: gas bottle to tank lorry */
	void Explode(const FVector& At, float Strength, bool bPlayer);
	/** A fire has eaten it up */
	void Burn(int32 Thing, bool bPlayer);
	void Tick(float Seconds);

	// Over time
	/** From the damage list, without noise and pieces. Stage 3 is burnt. */
	void Restore(int32 Thing, uint8 Stage, float BlowYaw);
	void Repair(int32 Thing);

	// Looking
	int32 Num() const { return Live; }
	int32 NumSlots() const { return Things.Num(); }
	bool IsLive(int32 Thing) const { return Things.IsValidIndex(Thing) && Things[Thing].bLive; }
	const FBreakThing& Get(int32 Thing) const { return Things[Thing]; }
	const FBreakKind& KindOf(int32 Thing) const { return Data->Kinds[Things[Thing].Kind]; }
	int32 FindById(int64 Id) const;
	/** Things whose box touches the circle */
	void Near(const FVector& At, float Radius, TArray<int32>& Out);
	bool IsLit(int32 Thing) const;
	/** 0..1 on the way into its new pose */
	float Progress(int32 Thing) const;
	/** Things on the way into a new pose */
	const TArray<int32>& GetMoving() const { return Moving; }
	/** Where a part is now, or would be at a progress of its pose */
	FBreakPose PoseOf(int32 Thing, const FBreakPart& Part, float Progress) const;
	/** For broken things that lie on a slope: how far they can tilt */
	void SetLies(int32 Thing, float Degrees);
	/** Pieces for a change of stage, the biggest first when there are too many */
	void Shatter(int32 Thing, uint8 Old, uint8 New, const FVector& Dir, float Speed, int32 Most, TArray<FBreakPiece>& Out) const;

	/** To be taken away by whoever shows it */
	TArray<FBreakNews> News;
	double Now = 0;

private:
	struct FLater
	{
		double At = 0;
		int32 Thing = INDEX_NONE;
		int64 Id = 0;
		/** 1 and 2 are stages, 3 is the top coming down, 4 the end of the water */
		uint8 What = 0;
		/** How many more it may pull down */
		int32 Left = 0;
		FBreakBlow Blow;
	};
	struct FMovingSince
	{
		double Since = 0;
		uint8 Old = 0;
	};
	struct FWound
	{
		float Drag = 0;
		double At = 0;
	};

	uint64 CellOf(double X, double Y) const;
	void Cells(const FBreakThing& Thing, TArray<uint64>& Out) const;
	void SetStage(int32 Thing, uint8 Stage, const FBreakBlow& Blow, int32 Left);
	void Say(EBreakNews What, int32 Thing, const FBreakBlow& Blow, uint8 Old = 0, float Strength = 0);
	void Come(double After, int32 Thing, uint8 What, const FBreakBlow& Blow, int32 Left = 0);
	void ComeDown(int32 Thing, const FBreakBlow& Blow);
	void Switch(int32 Circuit, int32 Change);
	void Heal(int32 Thing);

	const FBreakData* Data = nullptr;
	TArray<FBreakThing> Things;
	TArray<int32> Free;
	int32 Live = 0;
	uint32 Stamp = 0;
	TMap<uint64, TArray<int32>> Grid;
	TMap<int64, int32> ById;
	/** Things on each cable, and how many boxes on it are broken */
	TMap<int32, TArray<int32>> Circuits;
	TMap<int32, int32> Broken;
	TArray<FLater> Later;
	TArray<int32> Moving;
	TMap<int32, FMovingSince> Since;
	TMap<int32, FWound> Wound;
};

/** Chips, leaves, dust and drops: they fly, fall, and lie for a moment. A ring, so there are never more. */
class HOAMATDESTRUCTION_API FBreakSmall
{
public:
	enum class EKind : uint8 { Chip, Leaf, Glass, Dust, Water, Spark, Paper };
	struct FOne
	{
		FVector At = FVector(0, 0, 0);
		FVector Velocity = FVector(0, 0, 0);
		FVector Colour = FVector(1, 1, 1);
		float Age = 0, Life = 0, Size = 0.02f, Turn = 0, Ground = 0;
		EKind Kind = EKind::Chip;
	};

	void Init(int32 Most) { All.Reset(); All.SetNum(Most); First = 0; }
	/** Scale makes dust bigger and lets it stay longer */
	void Throw(FName Kind, int32 Count, const FVector& At, const FVector& Extent, const FVector& Dir, float Speed, float Ground, const FVector& Colour, float Scale = 1);
	void Tick(float Seconds);
	/** Takes all away at once */
	void Clear();
	int32 Num() const { return Alive; }

	TArray<FOne> All;

private:
	int32 First = 0, Alive = 0;
	uint32 Seed = 1;
};
