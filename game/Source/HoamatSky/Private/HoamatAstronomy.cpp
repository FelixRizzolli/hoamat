#include "HoamatAstronomy.h"

namespace
{
	constexpr double Rad = UE_DOUBLE_PI / 180;

	double Turn(double Degrees)
	{
		const double Rest = FMath::Fmod(Degrees, 360.0);
		return Rest < 0 ? Rest + 360 : Rest;
	}

	double SinD(double Degrees) { return FMath::Sin(Degrees * Rad); }
	double CosD(double Degrees) { return FMath::Cos(Degrees * Rad); }

	/** How much the air lifts a body at this true elevation, in degrees */
	double Refraction(double Elevation)
	{
		if (Elevation < -2)
		{
			return 0;
		}
		return FMath::Max(0.0, 1.02 / FMath::Tan((Elevation + 10.3 / (Elevation + 5.11)) * Rad) / 60);
	}

	void FromEcliptic(double Longitude, double Latitude, double Obliquity, FHoamatSkyBody& Body)
	{
		Body.RightAscension = Turn(FMath::Atan2(SinD(Longitude) * CosD(Obliquity) - FMath::Tan(Latitude * Rad) * SinD(Obliquity), CosD(Longitude)) / Rad);
		Body.Declination = FMath::Asin(SinD(Latitude) * CosD(Obliquity) + CosD(Latitude) * SinD(Obliquity) * SinD(Longitude)) / Rad;
	}

	void Place(FHoamatSkyBody& Body, double SiderealTime, double Latitude, double Parallax)
	{
		const double Hour = SiderealTime - Body.RightAscension;
		const double East = -CosD(Body.Declination) * SinD(Hour);
		const double South = CosD(Body.Declination) * CosD(Hour) * SinD(Latitude) - SinD(Body.Declination) * CosD(Latitude);
		const double Up = CosD(Body.Declination) * CosD(Hour) * CosD(Latitude) + SinD(Body.Declination) * SinD(Latitude);

		double Elevation = FMath::Asin(FMath::Clamp(Up, -1.0, 1.0)) / Rad;
		Elevation -= FMath::Asin(CosD(Elevation) * SinD(Parallax)) / Rad;
		Elevation += Refraction(Elevation);
		Body.Elevation = Elevation;
		Body.Azimuth = Turn(FMath::Atan2(East, -South) / Rad);
		Body.Direction = FVector(SinD(Body.Azimuth) * CosD(Elevation), -CosD(Body.Azimuth) * CosD(Elevation), SinD(Elevation));
	}

	/** Last Sunday of a month at 01:00 UTC; the month must have 31 days */
	FDateTime LastSunday(int32 Year, int32 Month)
	{
		const FDateTime Last(Year, Month, 31, 1);
		return Last - FTimespan::FromDays((static_cast<int32>(Last.GetDayOfWeek()) + 1) % 7);
	}
}

double HoamatAstronomy::JulianDay(const FDateTime& Utc)
{
	return Utc.GetJulianDay();
}

FHoamatSkyBodies HoamatAstronomy::Compute(const FDateTime& Utc, double Latitude, double Longitude)
{
	FHoamatSkyBodies Out;
	// earth's rotation has slowed down by about 69 s, the planets follow uniform time
	const double Days = JulianDay(Utc) - 2451545.0;
	const double T = (Days + 69.2 / 86400) / 36525;
	const double Obliquity = 23.439291 - 0.0130042 * T;

	// sun
	const double SunAnomaly = Turn(357.52911 + 35999.05029 * T - 0.0001537 * T * T);
	const double SunMean = Turn(280.46646 + 36000.76983 * T + 0.0003032 * T * T);
	const double Eccentricity = 0.016708634 - 0.000042037 * T;
	const double Centre = (1.914602 - 0.004817 * T) * SinD(SunAnomaly) + (0.019993 - 0.000101 * T) * SinD(2 * SunAnomaly) + 0.000289 * SinD(3 * SunAnomaly);
	const double Node = Turn(125.04452 - 1934.136261 * T);
	const double Nutation = -0.00478 * SinD(Node);
	const double SunLongitude = SunMean + Centre - 0.00569 + Nutation;
	Out.Sun.Distance = 1.000001018 * (1 - Eccentricity * Eccentricity) / (1 + Eccentricity * CosD(SunAnomaly + Centre));
	const double TrueObliquity = Obliquity + 0.00256 * CosD(Node);
	FromEcliptic(SunLongitude, 0, TrueObliquity, Out.Sun);

	// moon: the largest periodic terms
	const double L = Turn(218.3164477 + 481267.88123421 * T);
	const double D = Turn(297.8501921 + 445267.1114034 * T);
	const double M = SunAnomaly;
	const double A = Turn(134.9633964 + 477198.8675055 * T);
	const double F = Turn(93.2720950 + 483202.0175233 * T);
	const double MoonLongitude = L + Nutation
		+ 6.288774 * SinD(A) + 1.274027 * SinD(2 * D - A) + 0.658314 * SinD(2 * D) + 0.213618 * SinD(2 * A)
		- 0.185116 * SinD(M) - 0.114332 * SinD(2 * F) + 0.058793 * SinD(2 * D - 2 * A) + 0.057066 * SinD(2 * D - M - A)
		+ 0.053322 * SinD(2 * D + A) + 0.045758 * SinD(2 * D - M) - 0.040923 * SinD(M - A) - 0.034720 * SinD(D)
		- 0.030383 * SinD(M + A) + 0.015327 * SinD(2 * D - 2 * F) - 0.012528 * SinD(A + 2 * F) + 0.010980 * SinD(A - 2 * F)
		+ 0.010675 * SinD(4 * D - A) + 0.010034 * SinD(3 * A) + 0.008548 * SinD(4 * D - 2 * A);
	const double MoonLatitude = 5.128122 * SinD(F) + 0.280602 * SinD(A + F) + 0.277693 * SinD(A - F) + 0.173237 * SinD(2 * D - F)
		+ 0.055413 * SinD(2 * D - A + F) + 0.046271 * SinD(2 * D - A - F) + 0.032573 * SinD(2 * D + F) + 0.017198 * SinD(2 * A + F)
		+ 0.009266 * SinD(2 * D + A - F) + 0.008822 * SinD(2 * A - F);
	Out.Moon.Distance = 385000.56 - 20905.355 * CosD(A) - 3699.111 * CosD(2 * D - A) - 2955.968 * CosD(2 * D) - 569.925 * CosD(2 * A)
		+ 48.888 * CosD(M) + 246.158 * CosD(2 * D - 2 * A) - 152.138 * CosD(2 * D - M - A) - 170.733 * CosD(2 * D + A);
	FromEcliptic(MoonLongitude, MoonLatitude, TrueObliquity, Out.Moon);

	const double Sidereal = Turn(280.46061837 + 360.98564736629 * Days + 0.000387933 * T * T + Longitude + Nutation * CosD(Obliquity));
	Place(Out.Sun, Sidereal, Latitude, 0.00244 / Out.Sun.Distance);
	Place(Out.Moon, Sidereal, Latitude, FMath::Asin(6378.14 / Out.Moon.Distance) / Rad);

	// phase: the angle between sun and earth as seen from the moon
	const double Elongation = FMath::Acos(FMath::Clamp(CosD(MoonLatitude) * CosD(MoonLongitude - SunLongitude), -1.0, 1.0));
	const double SunKm = Out.Sun.Distance * 149597870.7;
	const double Phase = FMath::Atan2(SunKm * FMath::Sin(Elongation), Out.Moon.Distance - SunKm * FMath::Cos(Elongation));
	Out.MoonLit = (1 + FMath::Cos(Phase)) / 2;
	Out.MoonAge = Turn(MoonLongitude - SunLongitude) / 360 * 29.530589;

	// stars: turn of the sky, less the precession since 2000
	const double Stars = Sidereal - 0.0128 * Days / 365.25;
	Out.StarRows[0] = FVector(-SinD(Stars), SinD(Latitude) * CosD(Stars), CosD(Latitude) * CosD(Stars));
	Out.StarRows[1] = FVector(CosD(Stars), SinD(Latitude) * SinD(Stars), CosD(Latitude) * SinD(Stars));
	Out.StarRows[2] = FVector(0, -CosD(Latitude), SinD(Latitude));
	return Out;
}

bool HoamatAstronomy::IsSummerTime(const FDateTime& Utc)
{
	return Utc >= LastSunday(Utc.GetYear(), 3) && Utc < LastSunday(Utc.GetYear(), 10);
}

FDateTime HoamatAstronomy::ToLocal(const FDateTime& Utc)
{
	return Utc + FTimespan::FromHours(IsSummerTime(Utc) ? 2 : 1);
}

FDateTime HoamatAstronomy::ToUtc(const FDateTime& Local)
{
	const FDateTime Summer = Local - FTimespan::FromHours(2);
	return IsSummerTime(Summer) ? Summer : Local - FTimespan::FromHours(1);
}

double HoamatAstronomy::DaylightLux(double SunElevation)
{
	// log10 of the light on level ground under a clear sky; usual values for day and the three twilights
	static const double Table[][2] = {
		{ -18, -3.2 }, { -15, -2.8 }, { -12, -2.1 }, { -9, -0.9 }, { -6, 0.53 }, { -4, 1.55 }, { -2, 2.25 }, { 0, 2.75 }, { 2, 3.2 },
		{ 5, 3.75 }, { 10, 4.13 }, { 15, 4.36 }, { 20, 4.51 }, { 30, 4.72 }, { 45, 4.89 }, { 60, 4.99 }, { 90, 5.05 } };
	constexpr int32 Count = UE_ARRAY_COUNT(Table);
	if (SunElevation <= Table[0][0])
	{
		return FMath::Pow(10, Table[0][1]);
	}
	for (int32 i = 1; i < Count; i++)
	{
		if (SunElevation <= Table[i][0])
		{
			const double Along = (SunElevation - Table[i - 1][0]) / (Table[i][0] - Table[i - 1][0]);
			return FMath::Pow(10, FMath::Lerp(Table[i - 1][1], Table[i][1], Along));
		}
	}
	return FMath::Pow(10, Table[Count - 1][1]);
}

double HoamatAstronomy::MoonlightLux(double MoonElevation, double MoonLit)
{
	if (MoonElevation <= 0)
	{
		return 0;
	}
	// a half moon gives only about a tenth of a full moon's light
	const double PhaseAngle = FMath::Acos(FMath::Clamp(2 * MoonLit - 1, -1.0, 1.0)) / Rad;
	const double Magnitudes = 0.026 * PhaseAngle + 4e-9 * FMath::Pow(PhaseAngle, 4);
	const double Air = FMath::Exp(-0.2 / (SinD(MoonElevation) + 0.04));
	return 0.32 * FMath::Pow(10, -0.4 * Magnitudes) * SinD(MoonElevation) * Air;
}

bool HoamatAstronomy::ReadTime(const FString& Text, FDateTime& Out)
{
	return FDateTime::ParseIso8601(Text.Len() == 16 ? *(Text + TEXT(":00")) : *Text, Out);
}
