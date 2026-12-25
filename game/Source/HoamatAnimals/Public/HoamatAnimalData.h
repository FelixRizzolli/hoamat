#pragma once

#include "CoreMinimal.h"

// Which animals there are and where, from Content/Hoamat/Animals. The core works in metres, seconds and degrees;
// X east, Y south, as in the game data (Unreal cm / 100). It uses only Core and Json, so that it also runs without
// the engine (see the simulation in the progress folder).

enum class EAnimalKind : uint8
{
	/** Walks: cows, sheep, goats, horses, deer, hens, foxes */
	Walker,
	Dog,
	Cat,
	/** Sits together on the ground or a roof and flies up together */
	Flock,
	/** Always in the air: swallows, buzzards */
	Glider,
	Bees,
	/** Sits still in the sun and is gone in a moment */
	Lizard,
	Fish,
};

/** Numbers of one species, animals.json */
struct HOAMATANIMALS_API FAnimalSpecies
{
	FName Id;
	EAnimalKind Kind = EAnimalKind::Walker;

	/** Length, width and height in metres */
	float Length = 1, Width = 0.4f, Height = 1;
	float Kilograms = 30;

	/** m/s */
	float Walk = 1, Run = 5;
	/** Fastest jump to the side when a vehicle comes, m/s */
	float Dodge = 5;

	/** From how many metres it runs from a fast vehicle, a person, a running person and a bang */
	float FearVehicle = 12, FearPerson = 3, FearRunner = 6, FearBang = 80;
	/** Seconds it keeps running after the last fright */
	float Panic = 6;

	/** Share of the time spent eating and lying down; the rest is walking about */
	float Graze = 0.6f, Rest = 0.25f;
	/** Metres to the next of the herd */
	float Spread = 4;

	/** Stands like a wall below this speed in km/h and jumps aside above it. 0: never in the way. */
	float WallBelow = 0;
	/** How often somebody has to hoot until it leaves the road: from, to */
	int32 HootsFrom = 2, HootsTo = 5;

	/** Metres from which it notices a person it wants to ram. 0: never. */
	float RamFrom = 0;
	float RamSpeed = 5;
	/** Runs after vehicles with one of these words in their name, from ChaseFrom metres. "any": after all slow ones. */
	TArray<FName> Chases;
	float ChaseFrom = 0, ChaseFar = 100;

	/** Wing height in metres for flocks and gliders: from, to */
	float FlyLow = 3, FlyHigh = 10;

	/** Hours of the day in which it is out; From > To goes over midnight */
	float HourFrom = 0, HourTo = 24;
	/** Lizards, bees and swallows need warmth */
	float WarmFrom = -40;
	bool bNeedsDry = false;

	/** Metres from which it exists at all, and from which it is drawn in detail */
	float View = 300, Detail = 60;

	/** Names for HoamatSound: now and then, when frightened, when hit or landing */
	FName Call, Alarm, Bump;
	/** Seconds between two calls */
	float CallEvery = 40;

	bool IsOut(float Hour) const;
};

/** Animals that belong together, groups.json */
struct HOAMATANIMALS_API FAnimalGroupData
{
	FName Id;
	int32 Species = INDEX_NONE;
	/** Some of another species in the same herd: calves, one cockerel */
	int32 Young = INDEX_NONE;
	int32 Count = 1, YoungCount = 0;

	FVector2D At = FVector2D::ZeroVector;
	float Radius = 10;
	/** Fenced pasture. Empty: free within Radius around At. */
	TArray<FVector2D> Area;
	/** Where they go when it is not their time. */
	FVector2D Home = FVector2D::ZeroVector;
	bool bHome = false;
	/** A place on the road where some like to stand */
	FVector2D Road = FVector2D::ZeroVector;
	bool bRoad = false;

	/** The first one wears a bell and the others follow it */
	bool bBell = false;
	/** Person who minds. None: the nearest farm, found by whoever asks. */
	FName Owner;
	int32 MonthFrom = 1, MonthTo = 12;
	/** Direction of the stream, degrees */
	float Flow = 0;

	bool IsInside(const FVector2D& Place, float Margin = 0) const;
	/** Distance to the fence, always positive */
	float ToFence(const FVector2D& Place, FVector2D* Nearest = nullptr) const;
	/** The nearest place inside, at least Margin from the fence where possible */
	FVector2D PullInside(const FVector2D& Place, float Margin) const;
	bool IsMonth(int32 Month) const { return MonthFrom <= MonthTo ? Month >= MonthFrom && Month <= MonthTo : Month >= MonthFrom || Month <= MonthTo; }
};

/** Numbers for all of them, animals.json "rules" */
struct HOAMATANIMALS_API FAnimalRules
{
	/** Seconds a vehicle needs until it arrives at which an animal jumps aside */
	float DodgeAhead = 1.3f;
	/** Free space it wants beside the vehicle, metres */
	float DodgeRoom = 0.5f;
	/** A hit throws it clear: share of the speed of the vehicle, fastest, and upwards, m/s */
	float ThrowShare = 0.6f, ThrowMost = 9, ThrowUp = 3.5f;
	/** Seconds on the ground until it is up and shakes itself */
	float GetUp = 1.6f;
	/** Metres outside the fence, and seconds, until it counts as escaped */
	float EscapeMetres = 6, EscapeSeconds = 3;
	/** Free animals do not go further from their pasture than this */
	float RoamFar = 160;
	/** Metres of the hole in a fence */
	float GapWidth = 3;
	/** Animals nearer than this are moved in every frame, up to MidMetres ten times a second, then twice */
	float NearMetres = 50, MidMetres = 160;
	float MidStep = 0.1f, FarStep = 0.5f;
	/** Push of a ramming goat, m/s, and seconds until it wants to again */
	float RamPush = 4.5f, RamPause = 18;
	/** Seconds angry bees follow */
	float BeesAngry = 22;
	/** Most animals that exist at the same time */
	int32 Most = 700;
};

struct HOAMATANIMALS_API FAnimalData
{
	FAnimalRules Rules;
	TArray<FAnimalSpecies> Species;
	TArray<FAnimalGroupData> Groups;
	/** What is wrong with the files */
	TArray<FString> Problems;

	int32 Find(FName Id) const;
	void AddSpecies(const FString& Json);
	void AddGroups(const FString& Json);
};
