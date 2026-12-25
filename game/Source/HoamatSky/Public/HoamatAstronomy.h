#pragma once

#include "CoreMinimal.h"

/** A body in the sky as seen from one place. Directions point from the ground to the body, in world axes (X east, Y south, Z up). */
struct FHoamatSkyBody
{
	FVector Direction = FVector::UpVector;
	/** Degrees over the horizon, with refraction */
	double Elevation = 90;
	/** Degrees from north, clockwise */
	double Azimuth = 0;
	/** Degrees as seen from the centre of the earth, for the date */
	double RightAscension = 0;
	double Declination = 0;
	/** Sun: astronomical units. Moon: km */
	double Distance = 1;
};

/** Everything in the sky at one moment. */
struct FHoamatSkyBodies
{
	FHoamatSkyBody Sun;
	FHoamatSkyBody Moon;
	/** Lit part of the moon, 0 new moon, 1 full moon */
	double MoonLit = 0;
	/** Days since new moon, 0 to 29.5 */
	double MoonAge = 0;
	/** Turn a world direction into star map coordinates (equator and equinox of 2000): dot product with each row */
	FVector StarRows[3];
};

/**
 * Sun, moon and stars after Meeus, "Astronomical Algorithms", shortened. Sun within about 0.01 degrees, moon
 * within about 0.1 degrees between 1950 and 2050.
 */
namespace HoamatAstronomy
{
	HOAMATSKY_API double JulianDay(const FDateTime& Utc);

	/** Latitude and longitude in degrees, north and east positive */
	HOAMATSKY_API FHoamatSkyBodies Compute(const FDateTime& Utc, double Latitude, double Longitude);

	/** Central European summer time: last Sunday in March to last Sunday in October, both at 01:00 UTC */
	HOAMATSKY_API bool IsSummerTime(const FDateTime& Utc);
	HOAMATSKY_API FDateTime ToLocal(const FDateTime& Utc);
	/** A time that exists twice in autumn is taken as summer time */
	HOAMATSKY_API FDateTime ToUtc(const FDateTime& Local);

	/** Reads 2026-10-17T18:05, with or without seconds */
	HOAMATSKY_API bool ReadTime(const FString& Text, FDateTime& Out);

	/** Clear sky light on level ground without mountains in lux, from the sun's elevation in degrees, down to deep night */
	HOAMATSKY_API double DaylightLux(double SunElevation);
	/** The same for the moon */
	HOAMATSKY_API double MoonlightLux(double MoonElevation, double MoonLit);
}
