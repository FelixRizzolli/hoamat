#pragma once

#include "CoreMinimal.h"
#include "Dsp/AmbientSynth.h"
#include "Dsp/EngineSynth.h"
#include "Dsp/MusicSynth.h"
#include "Dsp/RoadSynth.h"
#include "Dsp/ShotSynth.h"
#include "Dsp/Space.h"
#include "Dsp/ToneSynth.h"

DECLARE_LOG_CATEGORY_EXTERN(LogHoamatSound, Log, All);

struct FHoamatVehicleSoundData
{
	FName Name;
	HoamatDsp::FEngineParams Engine;
	HoamatDsp::FTyreParams Tyre;
	HoamatDsp::FCabin Cabin;
	/** 1: a closed cabin, 0: open */
	float Closed = 1;
	FVector EngineAt = FVector(140, 0, 60);
	FVector ExhaustAt = FVector(-180, 0, 30);
	float Loudness = 80;
	FName Horn, Indicator, Door;
	/** Loudspeakers of the radio */
	HoamatDsp::FSpeakerParams Speaker;
	bool bRadio = false;
};

struct FHoamatSurfaceSound
{
	HoamatDsp::FSurfaceParams Params;
	TArray<FString> Match;
	FName Step;
};

/** When something in the world is heard */
struct FHoamatWhen
{
	int32 FromMonth = 1, ToMonth = 12;
	bool bNight = true, bDay = true, bDawn = true, bDusk = true;
	/** Degrees Celsius: silent below the first, full from the second */
	float ColdLimit = -100, WarmEnough = -99;
	float MaxWind = 0;
	/** How much is left in the rain */
	float Rain = 1;

	/** 0..1 */
	float Weight(const struct FHoamatSoundConditions& Now, float SunHeight) const;
};

struct FHoamatCall { FHoamatWhen When; HoamatDsp::FCallParams Params; };
struct FHoamatBed { FHoamatWhen When; HoamatDsp::FBedParams Params; bool bRain = false, bTraffic = false; };
struct FHoamatZone { FString Name; FVector2D At; float Radius = 0, Fade = 1; float Low = -1e9f, High = 1e9f, HeightFade = 60; TArray<FName> Sounds; };
struct FHoamatSoundLine { FString Name; FName Sound; TArray<FVector2D> Line; float Radius = 60; };
struct FHoamatRinging { int32 Minute = 0; TArray<int32> Days, Bells; float Seconds = 60; };
struct FHoamatChurch
{
	FString Name;
	FVector2D At;
	float Ground = 0, Tower = 30, Metres = 1500;
	TArray<float> Bells;
	int32 QuarterBell = -1, HourBell = -1;
	float StrikeFrom = 0, StrikeTo = 24;
	TArray<FHoamatRinging> Ringing;
};
struct FHoamatRoofSiren { FString Name; FVector2D At; float Tower = 12, Metres = 2000; };

struct FHoamatBellHit { int32 Bell = 0; float After = 0; float Strength = 0.7f; };

/** The JSON files of Content/Hoamat/Sound, read once */
class FHoamatSoundData
{
public:
	static const FHoamatSoundData& Get();

	TMap<FName, TSharedPtr<const FHoamatVehicleSoundData>> Vehicles;
	TMap<FName, FHoamatSurfaceSound> Surfaces;
	TArray<FName> SurfaceOrder;
	TMap<FName, HoamatDsp::FShotParams> Shots;
	TMap<FName, HoamatDsp::FToneParams> Tones;
	TMap<FName, FHoamatCall> Calls;
	TMap<FName, FHoamatBed> Beds;
	TArray<FHoamatZone> Zones;
	TArray<FHoamatSoundLine> Lines;
	TArray<FHoamatChurch> Churches;
	TArray<FHoamatRoofSiren> Sirens;
	int32 SirenTestDay = -1, SirenTestMinute = 0;
	FName SirenTestSound;
	int32 MaxVehicles = 7, MaxBeds = 6, MaxShots = 24, MaxPoints = 6;

	/** Mistakes found while reading; empty when all is well */
	TArray<FString> Problems;

	/** One bell: a strike note with the usual partials of a church bell */
	HoamatDsp::FShotParams Bell(float Hz) const;

	/** Clock strokes and ringing that begin in this minute. Shorter: part of the ringing that is left with a fast clock. */
	static void BellsAt(const FHoamatChurch& Church, const FDateTime& Minute, float Shorter, TArray<FHoamatBellHit>& Out);

	/** Rough height of the sun in degrees at 46.3 N 11.3 E, Central European time with summer time */
	static float SunHeight(const FDateTime& Local);

private:
	FHoamatSoundData();
	TArray<float> BellRatios, BellMs, BellGain;
	HoamatDsp::FShotParams BellBase;
};
