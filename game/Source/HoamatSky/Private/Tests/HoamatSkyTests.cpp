#include "CoreMinimal.h"
#include "HoamatAstronomy.h"
#include "HoamatClimate.h"
#include "HoamatSkyData.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr double Latitude = 46.33;
	constexpr double Longitude = 11.30;
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	/** Local time at which the sun crosses an elevation, searched from an hour on */
	FDateTime Crossing(FDateTime Local, double Elevation, bool bRising)
	{
		for (int32 i = 0; i < 24 * 60; i++, Local += FTimespan::FromMinutes(1))
		{
			const double Now = HoamatAstronomy::Compute(HoamatAstronomy::ToUtc(Local), Latitude, Longitude).Sun.Elevation;
			if (bRising ? Now > Elevation : Now < Elevation)
			{
				break;
			}
		}
		return Local;
	}

	FString DataFolder() { return FPaths::ProjectContentDir() / TEXT("Hoamat/Sky/Data"); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSunTest, "Hoamat.Sky.Sun", Flags)
bool FHoamatSunTest::RunTest(const FString&)
{
	// Meeus, example 25.a: 1992 October 13, 0h TD
	const FHoamatSkyBodies Known = HoamatAstronomy::Compute(FDateTime(1992, 10, 13), Latitude, Longitude);
	TestNearlyEqual(TEXT("right ascension"), Known.Sun.RightAscension, 198.38083, 0.01);
	TestNearlyEqual(TEXT("declination"), Known.Sun.Declination, -7.78507, 0.01);
	TestNearlyEqual(TEXT("distance"), Known.Sun.Distance, 0.99766, 0.0001);

	// highest sun on the longest and shortest day: 90 - latitude +- 23.44
	for (const auto& [Month, Highest] : { TPair<int32, double>(6, 67.11), TPair<int32, double>(12, 20.23) })
	{
		double Top = -90;
		for (int32 Minute = 0; Minute < 1440; Minute++)
		{
			Top = FMath::Max(Top, HoamatAstronomy::Compute(FDateTime(2026, Month, 21) + FTimespan::FromMinutes(Minute), Latitude, Longitude).Sun.Elevation);
		}
		TestNearlyEqual(TEXT("height at noon"), Top, Highest, 0.06);
	}
	// upper edge of the sun on a level horizon
	AddInfo(FString::Printf(TEXT("21 June: sunrise %s, sunset %s"), *Crossing(FDateTime(2026, 6, 21, 2), -0.27, true).ToString(TEXT("%H:%M")), *Crossing(FDateTime(2026, 6, 21, 14), -0.27, false).ToString(TEXT("%H:%M"))));
	AddInfo(FString::Printf(TEXT("21 December: sunrise %s, sunset %s"), *Crossing(FDateTime(2026, 12, 21, 2), -0.27, true).ToString(TEXT("%H:%M")), *Crossing(FDateTime(2026, 12, 21, 14), -0.27, false).ToString(TEXT("%H:%M"))));
	const FHoamatSkyBodies Morning = HoamatAstronomy::Compute(FDateTime(2026, 6, 21, 4), Latitude, Longitude);
	const FHoamatSkyBodies Evening = HoamatAstronomy::Compute(FDateTime(2026, 6, 21, 18), Latitude, Longitude);
	TestTrue(TEXT("sun in the east in the morning"), Morning.Sun.Direction.X > 0.5);
	TestTrue(TEXT("sun in the west in the evening"), Evening.Sun.Direction.X < -0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatMoonTest, "Hoamat.Sky.Moon", Flags)
bool FHoamatMoonTest::RunTest(const FString&)
{
	// Meeus, example 47.a: 1992 April 12, 0h TD
	const FHoamatSkyBodies Known = HoamatAstronomy::Compute(FDateTime(1992, 4, 12), Latitude, Longitude);
	TestNearlyEqual(TEXT("right ascension"), Known.Moon.RightAscension, 134.68847, 0.1);
	TestNearlyEqual(TEXT("declination"), Known.Moon.Declination, 13.76837, 0.1);
	TestNearlyEqual(TEXT("distance"), Known.Moon.Distance, 368409.7, 400.0);
	TestNearlyEqual(TEXT("lit part (example 48.a)"), Known.MoonLit, 0.6786, 0.005);

	// solar eclipse of 12 August 2026, 17:46 UTC: new moon. Partial lunar eclipse of 28 August 2026, 4:13 UTC: full moon
	TestTrue(TEXT("new moon"), HoamatAstronomy::Compute(FDateTime(2026, 8, 12, 17, 46), Latitude, Longitude).MoonLit < 0.002);
	TestTrue(TEXT("full moon"), HoamatAstronomy::Compute(FDateTime(2026, 8, 28, 4, 13), Latitude, Longitude).MoonLit > 0.998);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatStarsTest, "Hoamat.Sky.Stars", Flags)
bool FHoamatStarsTest::RunTest(const FString&)
{
	// the pole star stands in the north at the height of the latitude, at any time
	for (int32 Hour = 0; Hour < 24; Hour += 5)
	{
		const FHoamatSkyBodies Sky = HoamatAstronomy::Compute(FDateTime(2026, 3, 1, Hour), Latitude, Longitude);
		const FVector North(0, -FMath::Cos(FMath::DegreesToRadians(Latitude)), FMath::Sin(FMath::DegreesToRadians(Latitude)));
		TestTrue(TEXT("pole"), North.Dot(Sky.StarRows[2]) > 0.9999);
		// the sun's own place in the star map must point back to the sun (without refraction high up)
		const FVector Sun = Sky.Sun.Direction;
		const FVector Mapped(Sun.Dot(Sky.StarRows[0]), Sun.Dot(Sky.StarRows[1]), Sun.Dot(Sky.StarRows[2]));
		if (Sky.Sun.Elevation > 10 || Sky.Sun.Elevation < -10)
		{
			const double Ascension = FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(Mapped.Y, Mapped.X)));
			TestNearlyEqual(TEXT("sun among the stars"), FMath::Abs(FMath::FindDeltaAngleDegrees(Ascension, Sky.Sun.RightAscension)), 0.34, 0.2);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatClockTest, "Hoamat.Sky.Clock", Flags)
bool FHoamatClockTest::RunTest(const FString&)
{
	// 2026: 29 March and 25 October
	TestEqual(TEXT("before spring"), HoamatAstronomy::ToLocal(FDateTime(2026, 3, 29, 0, 59)), FDateTime(2026, 3, 29, 1, 59));
	TestEqual(TEXT("after spring"), HoamatAstronomy::ToLocal(FDateTime(2026, 3, 29, 1)), FDateTime(2026, 3, 29, 3));
	TestEqual(TEXT("before autumn"), HoamatAstronomy::ToLocal(FDateTime(2026, 10, 25, 0, 59)), FDateTime(2026, 10, 25, 2, 59));
	TestEqual(TEXT("after autumn"), HoamatAstronomy::ToLocal(FDateTime(2026, 10, 25, 1)), FDateTime(2026, 10, 25, 2));
	for (int32 Day = 0; Day < 365; Day++)
	{
		const FDateTime Utc = FDateTime(2026, 1, 1, 12) + FTimespan::FromDays(Day);
		TestEqual(TEXT("there and back"), HoamatAstronomy::ToUtc(HoamatAstronomy::ToLocal(Utc)), Utc);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatClimateTest, "Hoamat.Sky.Climate", Flags)
bool FHoamatClimateTest::RunTest(const FString&)
{
	FHoamatClimate Climate;
	if (!TestTrue(TEXT("climate.json and weather.json"), Climate.Load(DataFolder())))
	{
		return false;
	}
	const int32 Kinds = Climate.Types().Num();
	TArray<TArray<float>> Hours;
	Hours.Init(TArray<float>(), 12);
	TArray<float> Totals, Rain, Warmth;
	Totals.Init(0, 12);
	Rain.Init(0, 12);
	Warmth.Init(0, 12);
	for (TArray<float>& Month : Hours)
	{
		Month.Init(0, Kinds);
	}
	constexpr int32 Years = 30;
	for (int32 Year = 0; Year < Years; Year++)
	{
		for (FDateTime Time(2000 + Year, 1, 1); Time.GetYear() == 2000 + Year; Time += FTimespan::FromHours(1))
		{
			const FHoamatWeatherNow Now = Climate.At(Time, 7);
			const int32 Month = Time.GetMonth() - 1;
			Hours[Month][Now.Type]++;
			Totals[Month]++;
			Rain[Month] += Now.Look.Precipitation;
			Warmth[Month] += Now.Temperature;
		}
	}
	float Year = 0;
	for (int32 Month = 0; Month < 12; Month++)
	{
		FString Line = FString::Printf(TEXT("month %d: %.0f mm, %.1f degrees;"), Month + 1, Rain[Month] / Years, Warmth[Month] / Totals[Month]);
		Year += Rain[Month] / Years;
		float Wanted = 0;
		for (const FHoamatWeatherType& Type : Climate.Types())
		{
			Wanted += Type.Months[Month];
		}
		for (int32 Kind = 0; Kind < Kinds; Kind++)
		{
			const float Share = Hours[Month][Kind] / Totals[Month] * 100;
			const float Goal = Climate.Types()[Kind].Months[Month] / Wanted * 100;
			Line += FString::Printf(TEXT(" %s %.0f/%.0f"), *Climate.Types()[Kind].Name.ToString(), Share, Goal);
			TestTrue(FString::Printf(TEXT("%s in month %d: %.1f instead of %.1f percent"), *Climate.Types()[Kind].Name.ToString(), Month + 1, Share, Goal), FMath::Abs(Share - Goal) < 6 + Goal * 0.35f);
		}
		const float Mean = (Climate.Data().MonthLow[Month] + Climate.Data().MonthHigh[Month]) / 2;
		TestNearlyEqual(TEXT("mean temperature"), Warmth[Month] / Totals[Month], Mean, 2.0f);
		AddInfo(Line);
	}
	AddInfo(FString::Printf(TEXT("%.0f mm in a year"), Year));
	TestTrue(TEXT("yearly rain between 600 and 1100 mm"), Year > 600 && Year < 1100);

	// the same seed gives the same weather, also when the years are asked in another order
	const FDateTime Some(2026, 11, 3, 14);
	const FHoamatWeatherNow First = Climate.At(Some, 5);
	Climate.At(FDateTime(2031, 5, 5), 9);
	const FHoamatWeatherNow Second = Climate.At(Some, 5);
	TestEqual(TEXT("same weather"), First.Type, Second.Type);
	TestEqual(TEXT("same temperature"), First.Temperature, Second.Temperature);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatGroundTest, "Hoamat.Sky.Ground", Flags)
bool FHoamatGroundTest::RunTest(const FString&)
{
	FHoamatClimate Climate;
	if (!TestTrue(TEXT("data"), Climate.Load(DataFolder())))
	{
		return false;
	}
	const FHoamatWeatherLook Rain = Climate.Types()[Climate.FindType(TEXT("Rain"))].Look;
	const FHoamatWeatherLook Clear = Climate.Types()[Climate.FindType(TEXT("Clear"))].Look;
	const FHoamatWeatherLook Snow = Climate.Types()[Climate.FindType(TEXT("Snow"))].Look;

	FHoamatSkyGround Ground;
	FHoamatSurfaceState State;
	Climate.StepGround(Ground, 0.5f, Rain, 18, 30);
	Climate.Surface(Ground, 500, 16, State);
	TestTrue(TEXT("wet after half an hour of rain"), State.Wetness > 0.95f);
	AddInfo(FString::Printf(TEXT("wet: tyre grip %.2f, puddles %.2f"), State.TyreGrip, State.Puddles));
	auto HoursToDry = [&Climate](FHoamatSkyGround Wet, const FHoamatWeatherLook& Look, float Temperature, float Sun)
	{
		float Hours = 0;
		while (Wet.Film[1] > 0.02f && Hours < 100)
		{
			Climate.StepGround(Wet, 0.05f, Look, Temperature, Sun);
			Hours += 0.05f;
		}
		return Hours;
	};
	const float Summer = HoursToDry(Ground, Clear, 28, 60);
	const float Night = HoursToDry(Ground, Clear, 5, -20);
	AddInfo(FString::Printf(TEXT("dry after %.1f h in the summer sun, %.1f h in a cool night"), Summer, Night));
	TestTrue(TEXT("dries fast in the sun"), Summer < 1.5f);
	TestTrue(TEXT("dries slowly at night"), Night > 3);

	FHoamatSkyGround Winter;
	for (int32 i = 0; i < 10; i++)
	{
		Climate.StepGround(Winter, 1, Snow, 3, 0);
	}
	AddInfo(FString::Printf(TEXT("10 h of snowfall at 3 degrees in the valley: %.1f cm at 200 m, %.1f cm at 500 m, %.1f cm at 1400 m"), Winter.SnowDepth[0], Winter.SnowDepth[1], Winter.SnowDepth[4]));
	TestTrue(TEXT("more snow higher up"), Winter.SnowDepth[0] < Winter.SnowDepth[4] && Winter.SnowDepth[4] > 5);
	Climate.Surface(Winter, 1400, -4, State);
	TestTrue(TEXT("snow is slippery"), State.TyreGrip < 0.45f);

	Climate.Surface(Ground, 500, -4, State);
	TestTrue(TEXT("wet and frozen is ice"), State.Ice > 0.9f && State.TyreGrip < 0.2f);

	// typical winters: how long does snow lie?
	int32 Village = 0, Mountain = 0;
	for (int32 Year = 2015; Year < 2025; Year++)
	{
		for (int32 Day = 0; Day < 120; Day += 5)
		{
			const FHoamatSkyGround Then = Climate.GroundFor(FDateTime(Year, 12, 1, 11) + FTimespan::FromDays(Day), 3);
			Village += Then.At(Then.SnowDepth, 500) > 1;
			Mountain += Then.At(Then.SnowDepth, 1700) > 1;
		}
	}
	AddInfo(FString::Printf(TEXT("December to March, snow on the ground: %d percent of days at 500 m, %d percent at 1700 m"), Village * 100 / 240, Mountain * 100 / 240));
	TestTrue(TEXT("snow lies longer on the mountain"), Mountain > Village * 2);
	const FHoamatSkyGround August = Climate.GroundFor(FDateTime(2026, 8, 15), 3);
	TestEqual(TEXT("no snow in August"), August.SnowDepth[7], 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSkyDataTest, "Hoamat.Sky.Data", Flags)
bool FHoamatSkyDataTest::RunTest(const FString&)
{
	FHoamatClimate Climate;
	FHoamatSkyData Data;
	if (!TestTrue(TEXT("climate"), Climate.Load(DataFolder())) || !TestTrue(TEXT("look, presets and quality"), Data.Load(DataFolder())))
	{
		return false;
	}
	for (const FHoamatSkyPreset& Preset : Data.Presets)
	{
		FDateTime Time;
		TestTrue(Preset.Name.ToString() + TEXT(" has a time"), HoamatAstronomy::ReadTime(Preset.Time, Time));
		TestTrue(Preset.Name.ToString() + TEXT(" has a known weather"), Preset.Weather.IsNone() || Climate.FindType(Preset.Weather) != INDEX_NONE);
	}
	TestEqual(TEXT("speed of the clock"), Climate.Data().TimeScale, 10.f);
	TestTrue(TEXT("speeds for the settings"), Climate.Data().TimeScales == TArray<float>({ 4, 10, 20 }));
	for (const float Speed : Climate.Data().TimeScales)
	{
		TestEqual(TEXT("clouds do not follow the clock"), HoamatCloudPace(Speed), 1.f);
	}
	TestEqual(TEXT("clouds stand still with the time"), HoamatCloudPace(0), 0.f);
	TestEqual(TEXT("time lapse"), HoamatCloudPace(600), 6.f);
	TestEqual(TEXT("quality levels"), Data.Qualities.Num(), 4);
	TestTrue(TEXT("horizon.json"), Data.Horizon.Num() >= 36);

	// when does the sun reach Montan over the mountains?
	for (const FDateTime& Day : { FDateTime(2026, 6, 21), FDateTime(2026, 9, 22), FDateTime(2026, 12, 21) })
	{
		FDateTime First, Last;
		for (int32 Minute = 0; Minute < 1440; Minute++)
		{
			const FDateTime Local = Day + FTimespan::FromMinutes(Minute);
			const FHoamatSkyBody Sun = HoamatAstronomy::Compute(HoamatAstronomy::ToUtc(Local), Latitude, Longitude).Sun;
			if (Sun.Elevation > FMath::Max(0.f, Data.HorizonAt(Sun.Azimuth)))
			{
				First = First.GetTicks() ? First : Local;
				Last = Local;
			}
		}
		AddInfo(FString::Printf(TEXT("%s: sun in Montan from %s to %s"), *Day.ToString(TEXT("%d.%m.")), *First.ToString(TEXT("%H:%M")), *Last.ToString(TEXT("%H:%M"))));
	}
	return true;
}

#endif
