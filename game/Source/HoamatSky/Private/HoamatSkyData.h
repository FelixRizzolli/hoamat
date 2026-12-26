#pragma once

#include "CoreMinimal.h"
#include "HoamatSkyData.generated.h"

/** One entry of presets.json */
USTRUCT()
struct FHoamatSkyPreset
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;
	/** Local time, 2026-10-17T18:05 */
	UPROPERTY()
	FString Time;
	/** Empty takes the weather of the climate */
	UPROPERTY()
	FName Weather;
	/** Ground to start with; less than 0 takes what the weather before has left */
	UPROPERTY()
	float SnowDepth = -1;
	/** Snow lies only above this height in metres */
	UPROPERTY()
	float SnowAbove = 0;
	UPROPERTY()
	float Wetness = -1;
	UPROPERTY()
	float Puddles = -1;
};

/** One entry of quality.json */
USTRUCT()
struct FHoamatSkyQuality
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;
	UPROPERTY()
	TMap<FString, FString> Console;
	UPROPERTY()
	float CloudSamples = 1;
	UPROPERTY()
	float CloudShadowSamples = 1;
	UPROPERTY()
	float CloudReflectionSamples = 0.3f;
	/** Resolution of the shadow that clouds cast */
	UPROPERTY()
	float CloudShadowMap = 1;
	UPROPERTY()
	bool bVolumetricFog = true;
	/** Reach of the fine fog, metres */
	UPROPERTY()
	float FogReach = 400;
	/** Rain and snow meshes in use, 1 to 4 */
	UPROPERTY()
	int32 DropLayers = 3;
	UPROPERTY()
	bool bSplashes = true;
	/** r.VolumetricRenderTarget.Mode while fog lies in the valley: 1 has clean edges at the slopes, 0 is cheaper */
	UPROPERTY()
	int32 LowCloudMode = 1;
	/** Pictures of the roofs per second at most */
	UPROPERTY()
	float RoofRate = 8;
};

/** look.json: light and camera */
USTRUCT()
struct FHoamatSkyLight
{
	GENERATED_BODY()

	/** Light of the sun outside the atmosphere at its mean distance */
	UPROPERTY()
	float SunLux = 128000;
	UPROPERTY()
	FLinearColor SunColour = FLinearColor(1, 0.96f, 0.91f);
	UPROPERTY()
	float MoonLux = 0.32f;
	UPROPERTY()
	FLinearColor MoonColour = FLinearColor(1, 0.95f, 0.86f);
	/** The camera sees more at night than it should; moon and stars are this much brighter */
	UPROPERTY()
	float MoonBoost = 1;
	UPROPERTY()
	float StarBoost = 1;
	/** Light of the night sky and of the towns in the valley, cd/m2 */
	UPROPERTY()
	FLinearColor NightGlow = FLinearColor(0.0006f, 0.0007f, 0.001f);
	/** The camera follows the light on the ground: how many steps it may go below and above */
	UPROPERTY()
	float ExposureBelow = 3;
	UPROPERTY()
	float ExposureAbove = 1;
	/** Darkest exposure in EV100 */
	UPROPERTY()
	float ExposureDarkest = -1.5f;
	/** Darkest exposure in EV100 with the camera in a room */
	UPROPERTY()
	float ExposureRoom = 3;
	/** Darker picture under a full moon, or it would look like day */
	UPROPERTY()
	float MoonDim = 1.1f;
	/** Share of their own light that street lamps give */
	UPROPERTY()
	float LampShare = 0.4f;
	/** Tint of the light from a closed sky; the tint of the air alone makes snow cream */
	UPROPERTY()
	FLinearColor ClosedLight = FLinearColor(0.88f, 1, 1.12f);
	/** Brighter picture on a snowy day, or snow would be grey */
	UPROPERTY()
	float SnowBias = 0.8f;
	/** Turns the blue of the clear sky into the grey under closed clouds */
	UPROPERTY()
	FLinearColor ClosedSky = FLinearColor(1.25f, 0.98f, 0.78f);
	/** Colour of the sky after sunset; the engine alone makes it purple */
	UPROPERTY()
	FLinearColor Twilight = FLinearColor(0.6f, 0.95f, 1.1f);
	/** Share of the light that the thickest clouds take away */
	UPROPERTY()
	float StormDark = 0.55f;
	/** Nights stay dark: correction at full night and by day */
	UPROPERTY()
	float NightBias = -1;
	UPROPERTY()
	float DayBias = 0;
	UPROPERTY()
	float LocalHighlights = 0.7f;
	UPROPERTY()
	float LocalShadows = 0.8f;
	UPROPERTY()
	float Bloom = 0.35f;
	/** Haze density in the atmosphere for clean air */
	UPROPERTY()
	float Mie = 0.0025f;
	/** Clouds drift this many times faster than the real wind at the usual time scale */
	UPROPERTY()
	float CloudHurry = 5;
	/** Street lamps switch on and off at this light on the ground */
	UPROPERTY()
	float LampsOnLux = 20;
	UPROPERTY()
	float LampsOffLux = 40;
	/** Seconds until a lamp has its full light */
	UPROPERTY()
	float LampWarmUp = 25;
};

struct FHoamatSkyData
{
	FHoamatSkyLight Light;
	TArray<FHoamatSkyPreset> Presets;
	TArray<FHoamatSkyQuality> Qualities;
	/** Height of the mountains over the horizon in degrees as seen from Montan, equal steps from north, clockwise */
	TArray<float> Horizon;

	bool Load(const FString& Folder);
	float HorizonAt(float Azimuth) const;
};
