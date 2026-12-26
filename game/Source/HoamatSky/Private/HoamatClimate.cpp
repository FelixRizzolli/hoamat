#include "HoamatClimate.h"

#include "HoamatAstronomy.h"
#include "HoamatSkyLog.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** Hours of change at the start of a spell */
	constexpr double ChangeHours = 0.75;

	/** A steady number from 0 to 1 for a seed and a counter */
	float Chance(uint32 Seed, uint32 Counter)
	{
		const uint32 Hash = MurmurFinalize32(HashCombineFast(MurmurFinalize32(Seed + 0x9E3779B9u), MurmurFinalize32(Counter * 0x85EBCA6Bu + 1)));
		return (Hash >> 8) / 16777216.f;
	}

	/** Monthly values, exact in the middle of each month */
	float Monthly(const TArray<float>& Values, const FDateTime& Time)
	{
		const double Month = Time.GetMonth() - 1 + (Time.GetDay() - 1 + Time.GetTimeOfDay().GetTotalHours() / 24) / FDateTime::DaysInMonth(Time.GetYear(), Time.GetMonth()) - 0.5;
		const int32 First = FMath::FloorToInt32(Month);
		return FMath::Lerp(Values[(First + 12) % 12], Values[(First + 13) % 12], static_cast<float>(Month - First));
	}

	template <typename StructType>
	bool Read(const TSharedPtr<FJsonObject>& Json, StructType& Out, const FString& What)
	{
		FText Reason;
		if (!FJsonObjectConverter::JsonObjectToUStruct(Json.ToSharedRef(), &Out, 0, 0, false, &Reason))
		{
			UE_LOG(LogHoamatSky, Error, TEXT("%s: %s"), *What, *Reason.ToString());
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> ReadFile(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json)
		{
			UE_LOG(LogHoamatSky, Error, TEXT("Cannot read %s"), *Path);
			return nullptr;
		}
		return Json;
	}
}

FHoamatWeatherLook FHoamatWeatherLook::Mix(const FHoamatWeatherLook& A, const FHoamatWeatherLook& B, float Alpha)
{
	FHoamatWeatherLook Out;
	for (TFieldIterator<FFloatProperty> It(StaticStruct()); It; ++It)
	{
		const float From = It->GetPropertyValue_InContainer(&A);
		const float To = It->GetPropertyValue_InContainer(&B);
		It->SetPropertyValue_InContainer(&Out, FMath::Lerp(From, To, Alpha));
	}
	Out.HazeSight = FMath::Exp(FMath::Lerp(FMath::Loge(A.HazeSight), FMath::Loge(B.HazeSight), Alpha));
	Out.FogSight = FMath::Exp(FMath::Lerp(FMath::Loge(A.FogSight), FMath::Loge(B.FogSight), Alpha));
	return Out;
}

float FHoamatSkyGround::At(const float (&Values)[Bands], double Height) const
{
	const float Band = FMath::Clamp(static_cast<float>((Height - Lowest) / Step), 0.f, Bands - 1.f);
	const int32 First = FMath::Min(FMath::FloorToInt32(Band), Bands - 2);
	return FMath::Lerp(Values[First], Values[First + 1], Band - First);
}

bool FHoamatClimate::Load(const FString& Folder)
{
	Weathers.Reset();
	bSpells = false;
	Climate = FHoamatClimateData();
	const TSharedPtr<FJsonObject> Place = ReadFile(Folder / TEXT("climate.json"));
	const TSharedPtr<FJsonObject> Kinds = ReadFile(Folder / TEXT("weather.json"));
	if (!Place || !Kinds || !Read(Place, Climate, TEXT("climate.json")))
	{
		return false;
	}
	for (const TArray<float>* Values : { &Climate.MonthLow, &Climate.MonthHigh, &Climate.OraByMonth })
	{
		if (Values->Num() != 12)
		{
			UE_LOG(LogHoamatSky, Error, TEXT("climate.json: monthly lists need 12 values"));
			return false;
		}
	}
	if (Climate.OraHours.Num() != 3 || Climate.TyreGrip.Num() != 4 || Climate.ShoeGrip.Num() != 4)
	{
		UE_LOG(LogHoamatSky, Error, TEXT("climate.json: OraHours needs 3 values, TyreGrip and ShoeGrip need 4"));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Kinds->GetArrayField(TEXT("weather")))
	{
		FHoamatWeatherType Type;
		if (!Read(Value->AsObject(), Type, TEXT("weather.json")))
		{
			return false;
		}
		if (Type.Name.IsNone() || Type.Months.Num() != 12 || Type.Hours.Num() != 2 || Type.DayTimes.Num() != 4 || Type.Hours[0] <= 0 || Type.Hours[1] < Type.Hours[0])
		{
			UE_LOG(LogHoamatSky, Error, TEXT("weather.json: %s needs 12 Months, 2 Hours and 4 DayTimes"), *Type.Name.ToString());
			return false;
		}
		Weathers.Add(MoveTemp(Type));
	}
	return Weathers.Num() > 0;
}

int32 FHoamatClimate::FindType(FName Name) const
{
	return Weathers.IndexOfByPredicate([Name](const FHoamatWeatherType& Type) { return Type.Name == Name; });
}

void FHoamatClimate::MakeSpells(const FDateTime& Utc, int32 Seed)
{
	const int32 Year = Utc.GetMonth() >= 10 ? Utc.GetYear() : Utc.GetYear() - 1;
	const FDateTime Start(Year, 10, 1);
	if (bSpells && SpellsStart == Start && SpellsSeed == Seed)
	{
		return;
	}
	bSpells = true;
	SpellsStart = Start;
	SpellsSeed = Seed;
	Spells.Reset();

	// two weeks longer than a year, so that a forecast does not end on 30 September
	const double Length = (FDateTime(Year + 1, 10, 15) - Start).GetTotalHours();
	const uint32 Key = HashCombineFast(static_cast<uint32>(Seed), static_cast<uint32>(Year));
	uint32 Counter = 0;
	double Hour = 0;
	TArray<float> Weights;
	while (Hour < Length)
	{
		const FDateTime Local = HoamatAstronomy::ToLocal(Start + FTimespan::FromHours(Hour));
		const int32 DayTime = Local.GetHour() / 6;
		const FName Before = Spells.Num() ? Weathers[Spells.Last().Type].Name : NAME_None;
		Weights.Reset();
		float Total = 0;
		for (const FHoamatWeatherType& Type : Weathers)
		{
			// the months give shares of time, so long spells have to start less often
			float Weight = FMath::Max(0.f, Monthly(Type.Months, Local)) / ((Type.Hours[0] + Type.Hours[1]) / 2) * Type.DayTimes[DayTime];
			if (const float* Factor = Type.After.Find(Before))
			{
				Weight *= *Factor;
			}
			Total += Weight;
			Weights.Add(Weight);
		}
		FHoamatSpell Spell;
		float Pick = Chance(Key, Counter++) * Total;
		for (int32 i = 0; i < Weights.Num(); i++)
		{
			if (Weights[i] > 0)
			{
				Spell.Type = i;
				if (Pick < Weights[i])
				{
					break;
				}
			}
			Pick -= Weights[i];
		}
		const TArray<float>& Hours = Weathers[Spell.Type].Hours;
		Spell.Start = Hour;
		Spell.End = Hour + FMath::Lerp(Hours[0], Hours[1], Chance(Key, Counter++));
		Spell.Chance = Chance(Key, Counter++);
		Spells.Add(Spell);
		Hour = Spell.End;
	}
}

int32 FHoamatClimate::SpellIndex(double Hour) const
{
	const int32 After = Algo::UpperBoundBy(Spells, Hour, &FHoamatSpell::Start);
	return FMath::Clamp(After - 1, 0, Spells.Num() - 1);
}

FHoamatWeatherLook FHoamatClimate::LookOf(const FHoamatSpell& Spell) const
{
	FHoamatWeatherLook Look = Weathers[Spell.Type].Look;
	const float Strength = FMath::Lerp(0.5f, 1.6f, Spell.Chance);
	Look.Precipitation *= Strength;
	Look.LightningPerMinute *= Strength;
	Look.HighClouds *= Strength;
	Look.CloudCover = FMath::Clamp(Look.CloudCover * FMath::Lerp(0.85f, 1.15f, Spell.Chance), 0.f, 1.f);
	Look.HazeSight *= FMath::Lerp(1.3f, 0.75f, Spell.Chance);
	return Look;
}

FHoamatSpell FHoamatClimate::SpellAt(const FDateTime& Utc, int32 Seed, FDateTime& From, FDateTime& Until)
{
	MakeSpells(Utc, Seed);
	const FHoamatSpell Spell = Spells[SpellIndex((Utc - SpellsStart).GetTotalHours())];
	From = SpellsStart + FTimespan::FromHours(Spell.Start);
	Until = SpellsStart + FTimespan::FromHours(Spell.End);
	return Spell;
}

FHoamatWeatherNow FHoamatClimate::At(const FDateTime& Utc, int32 Seed)
{
	MakeSpells(Utc, Seed);
	const double Hour = (Utc - SpellsStart).GetTotalHours();
	const int32 Index = SpellIndex(Hour);
	const FHoamatSpell& Spell = Spells[Index];
	FHoamatWeatherNow Out;
	Out.Type = Spell.Type;
	Out.Look = LookOf(Spell);
	const float Alpha = FMath::SmoothStep(0.0, ChangeHours, Hour - Spell.Start);
	if (Index > 0 && Alpha < 1)
	{
		Out.Look = FHoamatWeatherLook::Mix(LookOf(Spells[Index - 1]), Out.Look, Alpha);
	}
	Out.Temperature = ValleyTemperature(Utc, Seed, Out.Look);
	return Out;
}

float FHoamatClimate::ValleyTemperature(const FDateTime& Utc, int32 Seed, const FHoamatWeatherLook& Look) const
{
	// sun time, so that summer time does not move the warmest hour
	const FDateTime SunTime = Utc + FTimespan::FromHours(Climate.Longitude / 15);
	const float Low = Monthly(Climate.MonthLow, SunTime);
	const float High = Monthly(Climate.MonthHigh, SunTime);
	const double Hour = SunTime.GetTimeOfDay().GetTotalHours();
	// coldest at about 5:30, warmest at 15
	const double Warm = Hour > 5.5 && Hour < 15 ? (Hour - 5.5) / 9.5 : 1 - FMath::Fmod(Hour - 15 + 24, 24.0) / 14.5;
	const float Day = 0.5 - 0.5 * FMath::Cos(UE_DOUBLE_PI * FMath::Clamp(Warm, 0.0, 1.0));

	// each day is a little warmer or colder than usual, without a jump at midnight
	const double Days = HoamatAstronomy::JulianDay(SunTime);
	const uint32 Today = static_cast<uint32>(FMath::FloorToDouble(Days));
	const float Scatter = FMath::Lerp(Chance(Seed, Today), Chance(Seed, Today + 1), FMath::SmoothStep(0.f, 1.f, static_cast<float>(FMath::Frac(Days)))) * 2 - 1;
	return (Low + High) / 2 + (High - Low) * (Day - 0.5f) * Look.DayNight + Look.Warmer + Scatter * Climate.Scatter;
}

float FHoamatClimate::TemperatureAt(double Height, float ValleyFloor, float Inversion) const
{
	const float Up = static_cast<float>(Height) - Climate.ValleyFloor;
	const float Top = Climate.InversionTop - Climate.ValleyFloor;
	const float Lid = Up < Top ? FMath::SmoothStep(0.f, Top, Up) : 1 - FMath::SmoothStep(0.f, 1500.f, Up - Top) * 0.7f;
	return ValleyFloor - Climate.Lapse * Up / 1000 + Inversion * Lid;
}

float FHoamatClimate::SnowShare(float Temperature) const
{
	return 1 - FMath::SmoothStep(Climate.SnowBelow, Climate.RainAbove, Temperature);
}

float FHoamatClimate::SnowLine(float ValleyFloor, float Inversion) const
{
	const float Limit = (Climate.SnowBelow + Climate.RainAbove) / 2;
	float Height = 0;
	while (Height < 5000 && TemperatureAt(Height, ValleyFloor, Inversion) > Limit)
	{
		Height += 25;
	}
	return Height;
}

FVector2D FHoamatClimate::MeanWind(const FDateTime& Utc, const FHoamatWeatherLook& Look) const
{
	auto Towards = [](float Degrees) { return FVector2D(FMath::Sin(FMath::DegreesToRadians(Degrees)), -FMath::Cos(FMath::DegreesToRadians(Degrees))); };
	const FDateTime SunTime = Utc + FTimespan::FromHours(Climate.Longitude / 15);
	const float Hour = SunTime.GetTimeOfDay().GetTotalHours();
	const TArray<float>& H = Climate.OraHours;
	const float Ora = Monthly(Climate.OraByMonth, SunTime) * FMath::SmoothStep(H[0], H[1], Hour) * (1 - FMath::SmoothStep(H[1], H[2], Hour));
	const float Night = Climate.NightBreeze * (1 - FMath::SmoothStep(7.f, 10.f, Hour) + FMath::SmoothStep(20.f, 23.f, Hour));
	return Towards(Climate.WindTo) * Look.Wind + Towards(Climate.OraTo) * (Ora - Night) * Look.ValleyWind;
}

void FHoamatClimate::StepGround(FHoamatSkyGround& Ground, float Hours, const FHoamatWeatherLook& Look, float ValleyFloor, double SunElevation) const
{
	const float Sun = Look.Sunshine * FMath::Max(0.f, static_cast<float>(FMath::Sin(FMath::DegreesToRadians(SunElevation))));
	const float DryAir = FMath::Clamp((1.05f - Look.Humidity) * 2, 0.05f, 1.6f);
	for (int32 i = 0; i < FHoamatSkyGround::Bands; i++)
	{
		const float Temperature = TemperatureAt(FHoamatSkyGround::Lowest + i * FHoamatSkyGround::Step, ValleyFloor, Look.Inversion);
		const float Snowing = SnowShare(Temperature);
		float Water = Look.Precipitation * (1 - Snowing) * Hours;

		float& Snow = Ground.SnowWater[i];
		float& Depth = Ground.SnowDepth[i];
		// snow does not stay on warm ground, it melts as it falls
		const float Fresh = Look.Precipitation * Snowing * Hours;
		Snow += Fresh;
		Depth += Fresh * Climate.FreshSnow;
		const float Melt = FMath::Min(Snow, (FMath::Max(0.f, Temperature) * (Climate.Melting + 0.0125f * Water / FMath::Max(Hours, 0.001f)) + (Temperature > -3 ? Sun * Climate.MeltingBySun : 0)) * Hours);
		if (Snow > 0)
		{
			Depth *= 1 - Melt / Snow;
			Snow -= Melt;
			// old snow has about 0.3 g/cm3
			const float Old = Snow / 3;
			Depth = Old + (Depth - Old) * FMath::Exp(-Climate.Settling * Hours);
		}
		if (Snow < 0.02f)
		{
			Snow = Depth = 0;
		}
		Water += Melt;

		const float Warmth = FMath::Clamp(FMath::Pow(2.f, (Temperature - 20) / 11), 0.1f, 2.f);
		float Dry = (Climate.Drying * Warmth + Climate.DryingBySun * Sun * FMath::Clamp((Temperature + 8) / 20, 0.1f, 1.f)) * DryAir * (1 + Climate.DryingByWind * (Look.Wind + 3 * Look.ValleyWind)) * Hours;
		if (Snow > 0.5f)
		{
			Dry *= 0.15f;
		}
		float& Film = Ground.Film[i];
		float& Pool = Ground.Pool[i];
		Film = FMath::Clamp(Film + Water - Dry, 0.f, Climate.FilmFull);
		Pool = FMath::Clamp(Pool + Water * Climate.PoolShare - (Dry + (Temperature > 0 && Water <= 0 ? Climate.Draining * Hours : 0)), 0.f, Climate.PoolFull);
	}
}

FHoamatSkyGround FHoamatClimate::GroundFor(const FDateTime& Utc, int32 Seed)
{
	FHoamatSkyGround Ground;
	MakeSpells(Utc, Seed);
	// the sun's height changes little within an hour
	for (FDateTime Time = SpellsStart; Time < Utc; Time += FTimespan::FromHours(1))
	{
		const float Hours = FMath::Min(1.0, (Utc - Time).GetTotalHours());
		const FHoamatWeatherNow Now = At(Time, Seed);
		const double Angle = (Time.GetTimeOfDay().GetTotalHours() + Climate.Longitude / 15 - 12) * UE_DOUBLE_PI / 12;
		const double Declination = FMath::DegreesToRadians(-23.44 * FMath::Cos(UE_DOUBLE_PI * 2 * (Time.GetDayOfYear() + 10) / 365.25));
		const double Latitude = FMath::DegreesToRadians(Climate.Latitude);
		const double Elevation = FMath::Asin(FMath::Sin(Latitude) * FMath::Sin(Declination) + FMath::Cos(Latitude) * FMath::Cos(Declination) * FMath::Cos(Angle));
		StepGround(Ground, Hours, Now.Look, Now.Temperature, FMath::RadiansToDegrees(Elevation));
	}
	return Ground;
}

void FHoamatClimate::Surface(const FHoamatSkyGround& Ground, double Height, float Temperature, FHoamatSurfaceState& Out) const
{
	Out.Temperature = Temperature;
	Out.Wetness = FMath::Clamp(Ground.At(Ground.Film, Height) / Climate.FilmFull, 0.f, 1.f);
	Out.WaterDepth = Ground.At(Ground.Pool, Height);
	Out.Puddles = FMath::Clamp(Out.WaterDepth / Climate.PoolFull, 0.f, 1.f);
	Out.SnowDepth = Ground.At(Ground.SnowDepth, Height);
	Out.Ice = Out.Wetness * (1 - FMath::SmoothStep(-2.5f, -0.5f, Temperature));

	auto Grip = [&Out](const TArray<float>& Factors)
	{
		float Value = FMath::Lerp(1.f, Factors[0], Out.Wetness) - Factors[1] * Out.WaterDepth;
		Value = FMath::Lerp(Value, Factors[2], FMath::Clamp(Out.SnowDepth / 1.5f, 0.f, 1.f));
		return FMath::Max(0.05f, FMath::Lerp(Value, Factors[3], Out.Ice * (1 - FMath::Clamp(Out.SnowDepth / 3, 0.f, 0.8f))));
	};
	Out.TyreGrip = Grip(Climate.TyreGrip);
	Out.ShoeGrip = Grip(Climate.ShoeGrip);
}
