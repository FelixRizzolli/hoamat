#pragma once

#include "CoreMinimal.h"
#include "HoamatSkyTypes.h"
#include "HoamatClimate.generated.h"

/** One kind of weather in weather.json */
USTRUCT()
struct FHoamatWeatherType
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;
	UPROPERTY()
	FHoamatWeatherLook Look;
	/** Share of the hours of each month, in percent */
	UPROPERTY()
	TArray<float> Months;
	/** Shortest and longest time in hours */
	UPROPERTY()
	TArray<float> Hours;
	/** Likelihood of a start at night, in the morning, in the afternoon and in the evening */
	UPROPERTY()
	TArray<float> DayTimes = { 1, 1, 1, 1 };
	/** Likelihood after another kind of weather; what is not listed counts 1 */
	UPROPERTY()
	TMap<FName, float> After;
};

/** climate.json: the place and how water, snow and wind behave */
USTRUCT()
struct FHoamatClimateData
{
	GENERATED_BODY()

	UPROPERTY()
	double Latitude = 46.33;
	UPROPERTY()
	double Longitude = 11.30;
	UPROPERTY()
	FString StartTime;
	UPROPERTY()
	float TimeScale = 10;
	/** Speeds of the clock that the settings offer */
	UPROPERTY()
	TArray<float> TimeScales;
	UPROPERTY()
	int32 Seed = 1;

	/** Mean lowest and highest temperature of each month on the valley floor */
	UPROPERTY()
	TArray<float> MonthLow;
	UPROPERTY()
	TArray<float> MonthHigh;
	UPROPERTY()
	float ValleyFloor = 230;
	/** Degrees colder per 1000 m */
	UPROPERTY()
	float Lapse = 6.2f;
	UPROPERTY()
	float InversionTop = 750;
	/** Day to day scatter in degrees */
	UPROPERTY()
	float Scatter = 2.5f;
	/** Rain turns to snow between these two temperatures */
	UPROPERTY()
	float SnowBelow = 0.2f;
	UPROPERTY()
	float RainAbove = 2.2f;

	UPROPERTY()
	float FilmFull = 0.5f;
	UPROPERTY()
	float PoolFull = 8;
	/** Share of the rain that runs into hollows */
	UPROPERTY()
	float PoolShare = 0.6f;
	/** mm per hour that dry at 20 degrees in still, half dry air without sun */
	UPROPERTY()
	float Drying = 0.12f;
	UPROPERTY()
	float DryingBySun = 0.75f;
	UPROPERTY()
	float DryingByWind = 0.08f;
	/** Hollows also drain, mm per hour */
	UPROPERTY()
	float Draining = 0.25f;
	/** Melted water per degree and hour, mm */
	UPROPERTY()
	float Melting = 0.17f;
	UPROPERTY()
	float MeltingBySun = 0.5f;
	/** cm of fresh snow per mm of water */
	UPROPERTY()
	float FreshSnow = 1.0f;
	/** Share of its extra height that snow loses per hour */
	UPROPERTY()
	float Settling = 0.012f;

	/** Ora: strongest wind in m/s in each month, and the hours of its start, peak and end */
	UPROPERTY()
	TArray<float> OraByMonth;
	UPROPERTY()
	TArray<float> OraHours;
	/** Direction the Ora and the weather wind blow to, degrees from north */
	UPROPERTY()
	float OraTo = 5;
	UPROPERTY()
	float WindTo = 150;
	/** Breeze down the valley at night, m/s */
	UPROPERTY()
	float NightBreeze = 1.2f;

	/** Tyre grip: factor when wet, per mm of standing water, on snow, on ice; shoes the same */
	UPROPERTY()
	TArray<float> TyreGrip;
	UPROPERTY()
	TArray<float> ShoeGrip;

	/** Strength a fire loses per second for each mm of rain per hour */
	UPROPERTY()
	float FireLossByRain = 0.004f;
	/** How much more easily things burn per m/s of wind */
	UPROPERTY()
	float FireSpreadByWind = 0.12f;
};

/** A stretch of the weather. Times are hours since the start of the timeline */
struct FHoamatSpell
{
	double Start = 0;
	double End = 0;
	int32 Type = 0;
	/** 0 to 1, varies the strength */
	float Chance = 0.5f;
};

/** Weather at one moment */
struct FHoamatWeatherNow
{
	int32 Type = 0;
	FHoamatWeatherLook Look;
	/** Valley floor, degrees Celsius */
	float Temperature = 10;
};

/**
 * The climate of the place. The weather is the same for the same seed and time, so the forecast is always right and
 * a saved game needs no list of weather.
 */
/**
 * How fast clouds pass, against their real speed. They belong to what the player sees, as rain and wind do, so they keep one speed
 * at every clock of the settings. Only a time lapse hurries them.
 */
inline float HoamatCloudPace(float TimeScale)
{
	return TimeScale > 0 ? FMath::Clamp(TimeScale / 20, 1.f, 6.f) : 0;
}

class FHoamatClimate
{
public:
	bool Load(const FString& Folder);

	const FHoamatClimateData& Data() const { return Climate; }
	const TArray<FHoamatWeatherType>& Types() const { return Weathers; }
	int32 FindType(FName Name) const;

	/** Weather by the timeline */
	FHoamatWeatherNow At(const FDateTime& Utc, int32 Seed);
	/** The spell at a time, with its limits in UTC */
	FHoamatSpell SpellAt(const FDateTime& Utc, int32 Seed, FDateTime& From, FDateTime& Until);

	/** Air temperature on the valley floor for a look */
	float ValleyTemperature(const FDateTime& Utc, int32 Seed, const FHoamatWeatherLook& Look) const;
	float TemperatureAt(double Height, float ValleyFloor, float Inversion) const;
	/** Share of the precipitation that falls as snow */
	float SnowShare(float Temperature) const;
	/** Lowest height with snowfall, in metres */
	float SnowLine(float ValleyFloor, float Inversion) const;

	/** Horizontal wind in m/s, world axes */
	FVector2D MeanWind(const FDateTime& Utc, const FHoamatWeatherLook& Look) const;

	/** Rain, drying, snowfall and melting for a time */
	void StepGround(FHoamatSkyGround& Ground, float Hours, const FHoamatWeatherLook& Look, float ValleyFloor, double SunElevation) const;
	/** The ground as the last weeks have left it */
	FHoamatSkyGround GroundFor(const FDateTime& Utc, int32 Seed);

	/** Fills wetness, ice, snow and grip */
	void Surface(const FHoamatSkyGround& Ground, double Height, float Temperature, FHoamatSurfaceState& Out) const;

private:
	FHoamatClimateData Climate;
	TArray<FHoamatWeatherType> Weathers;

	/** The timeline runs from 1 October to the end of the next year */
	TArray<FHoamatSpell> Spells;
	FDateTime SpellsStart;
	int32 SpellsSeed = 0;
	bool bSpells = false;

	void MakeSpells(const FDateTime& Utc, int32 Seed);
	int32 SpellIndex(double Hour) const;
	FHoamatWeatherLook LookOf(const FHoamatSpell& Spell) const;
};
