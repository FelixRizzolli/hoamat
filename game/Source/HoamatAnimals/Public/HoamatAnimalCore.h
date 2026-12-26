#pragma once

#include "CoreMinimal.h"
#include "HoamatAnimalData.h"

// How the animals behave. No engine in here: the world outside gives the ground and the moving things, and gets
// back poses, sounds and news. Metres, seconds, degrees; Up is the height above sea level.
//
// Rule of the game: animals are never hurt. There is no state for it. Whoever drives into one throws it clear at
// most; it gets up, shakes itself and runs away.

enum class EAnimalPose : uint8
{
	Stand, Graze, Lie, Walk, Run,
	/** Head up, looks at something */
	Alert,
	/** To the side, away from a vehicle */
	Jump,
	/** Through the air after a bump */
	Tumble,
	/** On its feet again and shakes itself */
	GetUp,
	Bark,
	/** Lowered head before and while ramming */
	Charge,
	Fly, Glide, Swim,
	Hidden,
};

/** A person or a vehicle that animals notice */
struct FAnimalMover
{
	int64 Id = 0;
	FVector2D At = FVector2D::ZeroVector;
	FVector2D Velocity = FVector2D::ZeroVector;
	float Up = 0;
	/** Half length and half width; persons have only Width */
	float Length = 0.3f, Width = 0.3f;
	/** Direction of the front, needed while it stands */
	FVector2D Front = FVector2D(1, 0);
	/** Word for the dogs, for example "ape"; empty for persons */
	FName Kind;
	bool bVehicle = false;
	bool bPlayer = false;
	/** Children and everybody else who may not be touched: no goat rams them */
	bool bProtected = false;
	/** Ducked and slow: may come closer */
	bool bQuiet = false;
};

struct FAnimalConditions
{
	float Hour = 12;
	int32 Month = 6;
	float Celsius = 20;
	/** 0..1 */
	float Rain = 0;
};

enum class EAnimalNews : uint8
{
	/** Herd left its pasture through a hole or gate; Count are outside */
	Escaped,
	/** All are inside again. bByPlayer: with the help of the player. */
	Returned,
	/** Runs away in panic from Mover; once per fright of a group */
	Frightened,
	/** Was thrown clear by Mover */
	Bumped,
	/** Mover (a person) was rammed. Push gives direction and m/s. */
	Rammed,
	/** Stands on the road and does not want to move */
	OnRoad,
	/** Leaves the road after hooting */
	OffRoad,
	/** A dog runs after Mover */
	Chase,
	ChaseEnd,
	/** Bees follow Mover, and stop */
	BeesAngry,
	BeesCalm,
};

struct FAnimalNews
{
	EAnimalNews What = EAnimalNews::Frightened;
	int32 Group = INDEX_NONE;
	int32 Animal = INDEX_NONE;
	FVector2D At = FVector2D::ZeroVector;
	float Up = 0;
	int64 Mover = 0;
	bool bByPlayer = false;
	int32 Count = 0;
	FVector2D Push = FVector2D::ZeroVector;
};

struct FAnimalSound
{
	/** Name of the sound for HoamatSound, None for steps */
	FName Name;
	FVector2D At = FVector2D::ZeroVector;
	float Up = 0;
	/** 0..1 */
	float Strength = 0.6f;
};

/** The ground, given by the engine or by the simulation */
class HOAMATANIMALS_API IAnimalGround
{
public:
	virtual ~IAnimalGround() = default;
	/** Height of the ground near Up. False: not loaded, the animal keeps its height. */
	virtual bool Height(const FVector2D& At, float Near, float& Up) const = 0;
	/** Something solid between the two places, such as a house */
	virtual bool IsBlocked(const FVector2D& From, const FVector2D& To, float Up) const { return false; }
};

struct FAnimal
{
	int32 Id = 0;
	int32 Species = INDEX_NONE;
	FVector2D At = FVector2D::ZeroVector;
	FVector2D Velocity = FVector2D::ZeroVector;
	float Up = 0;
	/** Above the ground or the water */
	float Lift = 0;
	float Rise = 0;
	/** Degrees, and what it turns to */
	float Yaw = 0;
	/** Degrees while tumbling */
	float Spin = 0;
	EAnimalPose Pose = EAnimalPose::Stand;
	/** Seconds in this pose, for the animation */
	float PoseTime = 0;
	/** 0.9 to 1.1, and 0..1 for the colour */
	float Size = 1, Tint = 0;
	/** False while the ground below is not loaded; do not draw it then */
	bool bGrounded = false;

private:
	friend class FAnimalCore;
	enum class EDoing : uint8 { Idle, Go, Flee, Jump, Tumble, GetUp, Aim, Charge, Chase, HomeWards, Hide, Fly };
	EDoing Doing = EDoing::Idle;
	float Left = 0;
	FVector2D Goal = FVector2D::ZeroVector;
	/** What it runs from, chases or follows */
	int64 Mover = 0;
	int64 Leader = 0;
	float Pause = 0;
	float CallLeft = 0;
	int32 Hoots = 0;
	float Phase = 0;
	bool bOut = false;
	bool bOnRoad = false;
	bool bChasing = false;
	float Offence = 0;
	float StuckFor = 0;
	bool bPlayers = false;
};

/** A herd or flock that exists right now */
struct FAnimalHerd
{
	int32 Group = INDEX_NONE;
	TArray<FAnimal> Animals;
	/** Hole in the fence */
	FVector2D Gap = FVector2D::ZeroVector;
	bool bGap = false;
	bool bEscaped = false;
	/** Some of them stand on the road */
	bool bOnRoad = false;
	/** Metres from the viewer to the nearest of them */
	float Distance = 0;

private:
	friend class FAnimalCore;
	float Waiting = 0;
	float OutFor = 0;
	float LastPlayer = 1000;
	float FrightPause = 0;
	float RamPause = 0;
	float Angry = 0;
	float Flight = 0;
	FVector2D Centre = FVector2D::ZeroVector;
	FVector2D FlyTo = FVector2D::ZeroVector;
	bool bAway = false;
	bool bAsleep = false;
};

/** What has to be kept of a herd: only those with a hole, or that are out or on the road */
struct FAnimalHerdSave
{
	FName Group;
	bool bGap = false;
	FVector2D Gap = FVector2D::ZeroVector;
	bool bEscaped = false;
	bool bOnRoad = false;
	/** Places of those outside, in the order of the animals; inside is a place of zero */
	TArray<FVector2D> Outside;
};

class HOAMATANIMALS_API FAnimalCore
{
public:
	FAnimalData Data;
	FAnimalConditions Conditions;

	/** After loading Data */
	void Start(uint32 Seed);

	/** One frame. Viewer decides which animals exist and how carefully they are moved. */
	void Tick(float Seconds, const FVector2D& Viewer, const TArray<FAnimalMover>& Movers, const IAnimalGround& Ground);

	const TArray<FAnimalHerd>& GetHerds() const { return Herds; }
	const FAnimalSpecies& SpeciesOf(const FAnimal& Animal) const { return Data.Species[Animal.Species]; }
	int32 Count() const;
	/** Place between two steps, for animals far away that are moved less often */
	FVector2D Shown(const FAnimalHerd& Herd, const FAnimal& Animal) const;

	/** Animal by id, or null */
	const FAnimal* Find(int32 Id, const FAnimalHerd** Herd = nullptr) const;
	/** Is this animal in the way like a wall for a vehicle of this speed in km/h? */
	bool IsWall(const FAnimal& Animal, float Kmh) const;

	// what happens around them
	void Hoot(const FVector2D& At, bool bByPlayer = true);
	/** Bang, crash, shot, thunder. Loud 1 = the full distance of the species. */
	void Bang(const FVector2D& At, float Loud, bool bByPlayer);
	/** A fence or gate near this place is open. True if there is a pasture. */
	bool OpenFence(const FVector2D& At, float Within = 12);
	/** Mended. Those outside stay outside. */
	void CloseFence(const FVector2D& At, float Within = 12);
	/** The hive was hit or shaken */
	bool DisturbBees(const FVector2D& At, float Within, int64 Mover);
	/** Large tame animals follow a person on a rope: cows, horses, donkeys, goats. False if it does not want to. */
	bool Lead(int32 Animal, int64 Mover);
	void LetGo(int32 Animal);
	/** For the end of a job, or when the owner fetches them himself */
	void BringHome(int32 Group);

	/** Taken by the caller, who empties them */
	TArray<FAnimalNews> News;
	TArray<FAnimalSound> Sounds;

	TArray<FAnimalHerdSave> Save() const;
	void Load(const TArray<FAnimalHerdSave>& From);

private:
	TArray<FAnimalHerd> Herds;
	/** Group -> what differs from the usual state, also for herds that do not exist right now */
	TMap<int32, FAnimalHerdSave> Kept;
	TArray<FAnimalMover> Around;
	const TArray<FAnimalMover>* Movers = nullptr;
	const IAnimalGround* Ground = nullptr;
	FVector2D Viewer = FVector2D::ZeroVector;
	uint32 Random = 1;
	double Time = 0;
	float ScanLeft = 0;

	float Rand();
	float Rand(float From, float To) { return From + (To - From) * Rand(); }
	bool IsTime(const FAnimalGroupData& Group, const FAnimalSpecies& Species) const;
	void Scan();
	void Make(int32 Group);
	void Keep(const FAnimalHerd& Herd);
	const FAnimalMover* FindMover(int64 Id) const;

	void TickHerd(FAnimalHerd& Herd, float Seconds);
	void TickWalker(FAnimalHerd& Herd, int32 Index, float Seconds);
	void TickFlock(FAnimalHerd& Herd, float Seconds);
	void TickGliders(FAnimalHerd& Herd, float Seconds);
	void TickBees(FAnimalHerd& Herd, float Seconds);
	void TickSmall(FAnimalHerd& Herd, float Seconds);

	/** Vehicles: jump aside, or be thrown clear. True if it is busy with that. */
	bool Traffic(FAnimalHerd& Herd, FAnimal& Animal, float Seconds);
	void Throw(FAnimalHerd& Herd, FAnimal& Animal, const FAnimalMover& Mover, float Side);
	void Falling(FAnimalHerd& Herd, FAnimal& Animal, float Seconds);
	void Fright(FAnimalHerd& Herd, FAnimal& Animal, const FVector2D& From, bool bByPlayer, int64 Mover, float Seconds);
	void Next(FAnimalHerd& Herd, int32 Index);
	void Walk(FAnimalHerd& Herd, FAnimal& Animal, const FVector2D& To, float Speed, float Seconds, float Stop = 0.4f);
	void Move(FAnimalHerd& Herd, FAnimal& Animal, float Seconds);
	void Bell(FAnimalHerd& Herd, const FAnimal& Animal, float Seconds);
	void Escapes(FAnimalHerd& Herd, float Seconds);
	void Set(FAnimal& Animal, EAnimalPose Pose);
	void Tell(EAnimalNews What, const FAnimalHerd& Herd, const FAnimal& Animal, int64 Mover, bool bByPlayer, int32 Count = 1, const FVector2D& Push = FVector2D::ZeroVector);
	void Say(FName Name, const FAnimal& Animal, float Strength);
	void FindGround(FAnimal& Animal);
	FVector2D Somewhere(const FAnimalHerd& Herd, const FAnimal& Animal);
	/** Somewhere, if possible where nobody stands and nobody goes to */
	FVector2D SomewhereFree(const FAnimalHerd& Herd, const FAnimal& Animal);
	bool IsFree(const FAnimalHerd& Herd, const FAnimal& Animal, const FVector2D& At) const;
};
