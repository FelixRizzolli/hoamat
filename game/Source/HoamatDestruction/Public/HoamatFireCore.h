#pragma once

#include "CoreMinimal.h"
#include "HoamatBreakCore.h"

/** What the sky does to a fire. Filled from GetFireWeather of HoamatSky; as it is here: dry and calm. */
struct FFireWeather
{
	/** The rain takes this share each second */
	float Damping = 0;
	/** How easily things catch fire, 0 soaked to about 1.5 */
	float Ignition = 1;
	/** m/s */
	FVector Wind = FVector(0, 0, 0);
};

struct FFireLimits
{
	/** Smoking and burning things and squares of grass at the same time */
	int32 Most = 48;
	/** Metres from where a fire began */
	float Range = 60;
	/** Then it takes nothing new and dies */
	float Seconds = 1500;
	/** At least so long there is only smoke: time for everybody to get away */
	float Warning = 4;
};

enum class EFireNews : uint8
{
	/** It smokes and will burn soon */
	Smoke,
	Flames,
	/** The thing is burnt down, the grass is black */
	Burnt,
	/** Put out before that */
	Saved,
	/** The whole fire began or is over */
	Began,
	Out
};

struct FFireNews
{
	EFireNews What = EFireNews::Smoke;
	/** Of the whole fire */
	int32 Fire = 0;
	/** INDEX_NONE for grass */
	int32 Thing = INDEX_NONE;
	FVector At = FVector(0, 0, 0);
	bool bPlayer = false;
};

/** A thing or a square of grass that smokes or burns */
struct FFireSpot
{
	int32 Fire = 0;
	int32 Thing = INDEX_NONE;
	int64 Id = 0;
	/** Foot, metres */
	FVector At = FVector(0, 0, 0);
	/** Of what burns */
	FVector Size = FVector(1, 1, 1);
	float Yaw = 0;
	/** 0..1, how high the flames are. Below 0.02 it is out. */
	float Power = 0.05f;
	/** Seconds it can still burn, and could in the beginning */
	float Left = 0, Whole = 1;
	float Age = 0;
	/** Seconds since it warmed the others */
	float Due = 0;
	bool bFlames = false;
};

/** One fire with everything that caught it */
struct FFireBlaze
{
	int32 Id = 0;
	FVector At = FVector(0, 0, 0);
	float Age = 0;
	bool bPlayer = false;
	/** Of its spots, now */
	int32 Num = 0;
	float Power = 0;
};

/**
 * Fire that goes from thing to thing and over dry grass. It never touches what is protected, knows no people at all, and
 * is small on purpose: a scene, not the end of the valley. Metres and seconds.
 */
class HOAMATDESTRUCTION_API FFireCore
{
public:
	void Init(FBreakCore& InThings, const FBreakData& InData, const FFireLimits& InLimits = FFireLimits());
	void Reset();

	/** 0 bare or wet .. 1 dry grass or stubble. Nobody set it: only things burn. */
	TFunction<float(const FVector&)> Grass;

	/** Strength 0..1: match to petrol. Number of the fire, 0 if nothing there burns. */
	int32 Ignite(const FVector& At, float Strength, const FFireWeather& Weather, bool bPlayer);
	void Tick(float Seconds, const FFireWeather& Weather);
	/** Also keeps things from catching fire for a while */
	void Water(const FVector& At, float Radius, float Litres);

	/** About 1 beside a burning fence */
	float HeatAt(const FVector& At) const;
	const TArray<FFireSpot>& GetSpots() const { return Spots; }
	const TArray<FFireBlaze>& GetBlazes() const { return Blazes; }
	const FFireBlaze* FindBlaze(int32 Id) const;

	/** Seconds this kind burns, 0: it does not */
	static float BurnSeconds(const FBreakKind& Kind);

	FString Save() const;
	/** After the things of the damage list are restored. Things that are not loaded are left out. */
	void Load(const FString& Text);

	/** To be taken away by whoever shows it */
	TArray<FFireNews> News;

private:
	bool Add(int32 Fire, int32 Thing, const FVector& At);
	bool AddGrass(int32 Fire, const FVector& At);
	void Say(EFireNews What, const FFireSpot& Spot);
	void Warm(const FFireSpot& From, float Seconds, const FFireWeather& Weather);
	FFireBlaze* Find(int32 Id);
	static FIntPoint SquareOf(const FVector& At);

	FBreakCore* Things = nullptr;
	const FBreakData* Data = nullptr;
	FFireLimits Limits;
	TArray<FFireSpot> Spots;
	TArray<FFireBlaze> Blazes;
	/** By the id of the thing: what it has taken up, below 0 is wet */
	TMap<int64, float> Heat;
	TMap<FIntPoint, float> GrassHeat;
	TSet<int64> Burning;
	TSet<FIntPoint> Black;
	float Since = 0;
	int32 LastFire = 0, Turn = 0;
};
