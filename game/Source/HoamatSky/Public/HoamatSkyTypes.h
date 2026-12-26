#pragma once

#include "CoreMinimal.h"
#include "HoamatSkyTypes.generated.h"

UENUM(BlueprintType)
enum class EHoamatSeason : uint8
{
	Winter,
	Spring,
	Summer,
	Autumn
};

/**
 * How one kind of weather looks and behaves. Every number is mixed when the weather changes, so only numbers belong
 * in here. The values come from Content/Hoamat/Sky/Data/weather.json.
 */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatWeatherLook
{
	GENERATED_BODY()

	/** Share of the sky that the clouds cover, 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudCover = 0;
	/** How dense the clouds are, as light lost per metre */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudDensity = 0.05f;
	/** Lower side of the clouds in metres above the sea */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudBase = 2400;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudThickness = 1500;
	/** 0 flat layer, 1 heaped clouds */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudHeap = 1;
	/** How much the clouds prefer the mountain ridges over the valley */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float CloudOnRidges = 0;
	/** Thin ice clouds high up, 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clouds")
	float HighClouds = 0;

	/** How far one can see through the haze over the valley floor, in km */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air")
	float HazeSight = 40;
	/** Metres of height after which the haze is half as dense */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air")
	float HazeHalfHeight = 600;
	/** The same for the fog layer on the valley floor, in km. Large means no fog */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air")
	float FogSight = 1000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air")
	float FogHalfHeight = 60;
	/** Dust and droplets in the whole atmosphere, 1 is clean alpine air */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Air")
	float Dust = 1;

	/** Rain, or snow as melted water, in mm per hour */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Precipitation = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float LightningPerMinute = 0;
	/** Mean wind in m/s, without the valley winds */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Wind = 1.5f;
	/** Gusts on top of the mean wind, as a share of it */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Gusts = 0.3f;
	/** How strongly the winds of the valley blow, 0 to 1: the Ora from the south on fine afternoons */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float ValleyWind = 0;
	/** Degrees warmer or colder than usual for the month */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Warmer = 0;
	/** Difference between day and night compared with a clear day */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float DayNight = 1;
	/** Degrees that the air at the top of an inversion is warmer than without one */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Inversion = 0;
	/** Relative humidity on the valley floor, 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Humidity = 0.6f;
	/** Share of the sunlight that reaches the ground on average */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weather")
	float Sunshine = 1;

	/** Mixes all numbers; distances of sight by their logarithm */
	static FHoamatWeatherLook Mix(const FHoamatWeatherLook& A, const FHoamatWeatherLook& B, float Alpha);
};

/** One entry of the forecast */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatForecast
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	FName Weather;
	/** Name to show to the player */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	FText Title;
	/** Local time */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	FDateTime From;
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	FDateTime Until;
	/** Valley floor in the middle of this time, in degrees Celsius */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	float Temperature = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	float Precipitation = 0;
};

/** The state of the ground at one point: for tyres, steps, fire and anything that has to know whether it is wet */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatSurfaceState
{
	GENERATED_BODY()

	/** 0 dry, 1 wet all over */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float Wetness = 0;
	/** 0 none, 1 every hollow is full */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float Puddles = 0;
	/** Water standing in the hollows, mm */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float WaterDepth = 0;
	/** Snow on open, untouched ground, cm */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float SnowDepth = 0;
	/** 0 none, 1 frozen all over */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float Ice = 0;
	/** Of the air, degrees Celsius */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float Temperature = 15;
	/** Rain or snow that falls on this point now, mm per hour */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float Precipitation = 0;
	/** Under a roof, a bridge or a tree; only known if asked for */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	bool bSheltered = false;
	/** Grip of a road tyre on asphalt compared with dry asphalt. Multiply by the friction of the ground itself */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float TyreGrip = 1;
	/** The same for shoes */
	UPROPERTY(BlueprintReadOnly, Category = "Surface")
	float ShoeGrip = 1;
};

/** What weather does to a fire at one point */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatFireWeather
{
	GENERATED_BODY()

	/** Multiply the strength of a fire by exp(-Damping * seconds). 0 in dry weather */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	float Damping = 0;
	/** How easily things catch fire, 0 soaked to about 1.5 after dry, windy weather */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	float Ignition = 1;
	/** How fast it spreads downwind, 1 without wind */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	float Spread = 1;
	/** Drives smoke and sparks, cm per second */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	FVector Wind = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	float Wetness = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	bool bSheltered = false;
};

/** Water and snow on the ground by height above the sea. Band i lies at FHoamatSkyGround::Lowest + i * Step metres */
USTRUCT()
struct HOAMATSKY_API FHoamatSkyGround
{
	GENERATED_BODY()

	static constexpr int32 Bands = 8;
	static constexpr float Lowest = 200;
	static constexpr float Step = 300;

	/** Water film, mm */
	UPROPERTY()
	float Film[Bands] = {};
	/** Water in hollows, mm */
	UPROPERTY()
	float Pool[Bands] = {};
	/** Snow as melted water, mm */
	UPROPERTY()
	float SnowWater[Bands] = {};
	/** Snow, cm */
	UPROPERTY()
	float SnowDepth[Bands] = {};

	float At(const float (&Values)[Bands], double Height) const;
};

/** Everything of this module that belongs into a saved game */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatSkySave
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Version = 1;
	UPROPERTY()
	FDateTime Utc;
	UPROPERTY()
	int32 Seed = 0;
	/** Weather that a mission or the player has chosen; none follows the climate */
	UPROPERTY()
	FName Forced;
	UPROPERTY()
	FHoamatSkyGround Ground;
};
