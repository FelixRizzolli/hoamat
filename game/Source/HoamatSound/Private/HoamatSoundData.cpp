#include "HoamatSoundData.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Dom/JsonObject.h"
#include "HoamatSoundTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY(LogHoamatSound);

namespace
{
	using FObject = TSharedPtr<FJsonObject>;

	FObject ReadFile(const TCHAR* Name, TArray<FString>& Problems)
	{
		const FString Path = FPaths::ProjectContentDir() / TEXT("Hoamat/Sound") / Name;
		FString Text;
		FObject Root;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			Problems.Add(FString::Printf(TEXT("cannot read %s"), *Path));
			return MakeShared<FJsonObject>();
		}
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Problems.Add(FString::Printf(TEXT("%s: %s"), Name, *Reader->GetErrorMessage()));
			return MakeShared<FJsonObject>();
		}
		return Root;
	}

	TArray<float> Numbers(const TSharedPtr<FJsonValue>& Value)
	{
		TArray<float> Out;
		if (Value->Type == EJson::Array)
		{
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray()) { Out.Add(static_cast<float>(Item->AsNumber())); }
		}
		else
		{
			Out.Add(static_cast<float>(Value->AsNumber()));
		}
		return Out;
	}

	/** All numbers of an object into a parameter struct. Fields in Other are read elsewhere. */
	template <typename ParamsType, size_t Num>
	void ReadParams(const FObject& From, ParamsType& Params, const HoamatDsp::FParam (&Table)[Num], const FString& Where, TArray<FString>& Problems, std::initializer_list<const TCHAR*> Other = {})
	{
		for (const auto& Pair : From->Values)
		{
			const FString Key(Pair.Key);
			if (Key == TEXT("_") || Algo::AnyOf(Other, [&Key](const TCHAR* Known) { return Key == Known; })) { continue; }
			const TArray<float> Values = Numbers(Pair.Value);
			if (!HoamatDsp::SetParam(Params, Table, TCHAR_TO_ANSI(*Key), Values.GetData(), Values.Num()))
			{
				Problems.Add(FString::Printf(TEXT("%s: unknown value or list too long: %s"), *Where, *Key));
			}
		}
	}

	FVector ReadVector(const FObject& From, const TCHAR* Key, const FVector& Default)
	{
		const TSharedPtr<FJsonValue> Value = From->TryGetField(Key);
		if (!Value) { return Default; }
		const TArray<float> N = Numbers(Value);
		return N.Num() == 3 ? FVector(N[0], N[1], N[2]) : Default;
	}

	FVector2D ReadPlace(const TSharedPtr<FJsonValue>& Value)
	{
		// metres in the file, centimetres in the game
		const TArray<float> N = Numbers(Value);
		return N.Num() >= 2 ? FVector2D(N[0], N[1]) * 100 : FVector2D::ZeroVector;
	}

	float ReadNumber(const FObject& From, const TCHAR* Key, float Default)
	{
		double Value = Default;
		From->TryGetNumberField(Key, Value);
		return static_cast<float>(Value);
	}

	FName ReadName(const FObject& From, const TCHAR* Key)
	{
		FString Text;
		From->TryGetStringField(Key, Text);
		return Text.IsEmpty() ? FName() : FName(*Text);
	}

	int32 ReadMinute(const FString& Text)
	{
		FString Hours, Minutes;
		return Text.Split(TEXT(":"), &Hours, &Minutes) ? FCString::Atoi(*Hours) * 60 + FCString::Atoi(*Minutes) : 0;
	}

	FHoamatWhen ReadWhen(const FObject& From)
	{
		FHoamatWhen When;
		const FObject* Found = nullptr;
		if (!From->TryGetObjectField(TEXT("when"), Found)) { return When; }
		const FObject& O = *Found;
		if (const TSharedPtr<FJsonValue> Months = O->TryGetField(TEXT("months")))
		{
			const TArray<float> N = Numbers(Months);
			When.FromMonth = FMath::RoundToInt(N[0]);
			When.ToMonth = FMath::RoundToInt(N.Last());
		}
		const TArray<TSharedPtr<FJsonValue>>* Light = nullptr;
		if (O->TryGetArrayField(TEXT("light"), Light))
		{
			When.bNight = When.bDay = When.bDawn = When.bDusk = false;
			for (const TSharedPtr<FJsonValue>& Item : *Light)
			{
				const FString Part = Item->AsString();
				When.bNight |= Part == TEXT("night");
				When.bDay |= Part == TEXT("day");
				When.bDawn |= Part == TEXT("dawn");
				When.bDusk |= Part == TEXT("dusk");
			}
		}
		if (const TSharedPtr<FJsonValue> Warm = O->TryGetField(TEXT("warm")))
		{
			const TArray<float> N = Numbers(Warm);
			When.ColdLimit = N[0];
			When.WarmEnough = N.Last();
		}
		When.MaxWind = ReadNumber(O, TEXT("wind"), 0);
		When.Rain = ReadNumber(O, TEXT("rain"), 0);
		return When;
	}

	/** A vehicle may start from another one: "base" */
	FObject WithBase(const FObject& All, const FString& Name, int32 Depth = 0)
	{
		const FObject* Own = nullptr;
		if (Depth > 4 || !All->TryGetObjectField(Name, Own)) { return nullptr; }
		FString Base;
		if (!(*Own)->TryGetStringField(TEXT("base"), Base)) { return *Own; }
		const FObject Under = WithBase(All, Base, Depth + 1);
		if (!Under) { return nullptr; }
		const FObject Out = MakeShared<FJsonObject>(*Under);
		for (const auto& Pair : (*Own)->Values)
		{
			const FString Key(Pair.Key);
			const FObject* Part = nullptr;
			if (Pair.Value->TryGetObject(Part) && Out->HasTypedField<EJson::Object>(Key))
			{
				const FObject Merged = MakeShared<FJsonObject>(*Out->GetObjectField(Key));
				for (const auto& Inner : (*Part)->Values) { Merged->Values.Add(Inner.Key, Inner.Value); }
				Out->SetObjectField(Key, Merged);
			}
			else
			{
				Out->SetField(Key, Pair.Value);
			}
		}
		return Out;
	}
}

const FHoamatSoundData& FHoamatSoundData::Get()
{
	static const FHoamatSoundData Data;
	return Data;
}

FHoamatSoundData::FHoamatSoundData()
{
	const FObject VehicleFile = ReadFile(TEXT("vehicles.json"), Problems);
	for (const auto& Pair : VehicleFile->Values)
	{
		const FString Name(Pair.Key);
		if (Name == TEXT("_")) { continue; }
		const FObject O = WithBase(VehicleFile, Name);
		if (!O) { Problems.Add(FString::Printf(TEXT("vehicles.json: %s has an unknown base"), *Name)); continue; }
		const TSharedRef<FHoamatVehicleSoundData> V = MakeShared<FHoamatVehicleSoundData>();
		V->Name = FName(*Name);
		const FObject* Part = nullptr;
		if (O->TryGetObjectField(TEXT("engine"), Part)) { ReadParams(*Part, V->Engine, HoamatDsp::EngineParamTable, Name, Problems); }
		else { Problems.Add(FString::Printf(TEXT("vehicles.json: %s has no engine"), *Name)); }
		if (O->TryGetObjectField(TEXT("tyre"), Part)) { ReadParams(*Part, V->Tyre, HoamatDsp::TyreParamTable, Name, Problems); }
		if (const TSharedPtr<FJsonValue> Cabin = O->TryGetField(TEXT("cabin")))
		{
			const TArray<float> N = Numbers(Cabin);
			if (N.Num() == 4) { V->Cabin = { N[0], N[1], N[2], N[3] }; }
			else { Problems.Add(FString::Printf(TEXT("vehicles.json: %s: cabin needs four numbers"), *Name)); }
		}
		if (const TSharedPtr<FJsonValue> Radio = O->TryGetField(TEXT("radio")))
		{
			const TArray<float> N = Numbers(Radio);
			V->bRadio = N.Num() == 5;
			if (V->bRadio) { V->Speaker = { N[0], N[1], N[2], N[3], N[4] }; }
			else { Problems.Add(FString::Printf(TEXT("vehicles.json: %s: radio needs five numbers"), *Name)); }
		}
		V->Closed = ReadNumber(O, TEXT("closed"), 1);
		V->EngineAt = ReadVector(O, TEXT("engineAt"), V->EngineAt);
		V->ExhaustAt = ReadVector(O, TEXT("exhaustAt"), V->ExhaustAt);
		V->Loudness = ReadNumber(O, TEXT("loudness"), 80);
		V->Horn = ReadName(O, TEXT("horn"));
		V->Indicator = ReadName(O, TEXT("indicator"));
		V->Door = ReadName(O, TEXT("door"));
		Vehicles.Add(V->Name, V);
	}

	const FObject SurfaceFile = ReadFile(TEXT("surfaces.json"), Problems);
	for (const auto& Pair : SurfaceFile->Values)
	{
		const FString Name(Pair.Key);
		const FObject* O = nullptr;
		if (!Pair.Value->TryGetObject(O)) { continue; }
		FHoamatSurfaceSound& S = Surfaces.Add(FName(*Name));
		SurfaceOrder.Add(FName(*Name));
		ReadParams(*O, S.Params, HoamatDsp::SurfaceParamTable, Name, Problems, { TEXT("match"), TEXT("step") });
		(*O)->TryGetStringArrayField(TEXT("match"), S.Match);
		S.Step = ReadName(*O, TEXT("step"));
	}
	// other names for the same ground, as other modules call it
	for (const auto& Pair : SurfaceFile->Values)
	{
		FString Same;
		const FString Name(Pair.Key);
		if (Name == TEXT("_") || !Pair.Value->TryGetString(Same)) { continue; }
		if (Surfaces.Contains(FName(*Same))) { const FHoamatSurfaceSound Copy = Surfaces[FName(*Same)]; Surfaces.Add(FName(*Name), Copy); }
		else { Problems.Add(FString::Printf(TEXT("surfaces.json: %s: no ground %s"), *Name, *Same)); }
	}

	const FObject ShotFile = ReadFile(TEXT("shots.json"), Problems);
	for (const auto& Pair : ShotFile->Values)
	{
		const FString Name(Pair.Key);
		const FObject* O = nullptr;
		if (!Pair.Value->TryGetObject(O)) { continue; }
		if (Name == TEXT("BellPartials"))
		{
			ReadParams(*O, BellBase, HoamatDsp::ShotParamTable, Name, Problems, { TEXT("ratios") });
			if (const TSharedPtr<FJsonValue> Ratios = (*O)->TryGetField(TEXT("ratios"))) { BellRatios = Numbers(Ratios); }
			continue;
		}
		ReadParams(*O, Shots.Add(FName(*Name)), HoamatDsp::ShotParamTable, Name, Problems);
	}

	const FObject ToneFile = ReadFile(TEXT("tones.json"), Problems);
	for (const auto& Pair : ToneFile->Values)
	{
		const FString Name(Pair.Key);
		const FObject* O = nullptr;
		if (!Pair.Value->TryGetObject(O)) { continue; }
		ReadParams(*O, Tones.Add(FName(*Name)), HoamatDsp::ToneParamTable, Name, Problems);
	}

	const FObject World = ReadFile(TEXT("world.json"), Problems);
	const FObject* Part = nullptr;
	if (World->TryGetObjectField(TEXT("limits"), Part))
	{
		MaxVehicles = FMath::RoundToInt(ReadNumber(*Part, TEXT("vehicles"), 7));
		MaxBeds = FMath::RoundToInt(ReadNumber(*Part, TEXT("beds"), 6));
		MaxShots = FMath::RoundToInt(ReadNumber(*Part, TEXT("shots"), 24));
		MaxPoints = FMath::RoundToInt(ReadNumber(*Part, TEXT("points"), 6));
	}
	if (World->TryGetObjectField(TEXT("calls"), Part))
	{
		for (const auto& Pair : (*Part)->Values)
		{
			const FString Name(Pair.Key);
			const FObject O = Pair.Value->AsObject();
			FHoamatCall& Call = Calls.Add(FName(*Name));
			Call.When = ReadWhen(O);
			ReadParams(O, Call.Params, HoamatDsp::CallParamTable, Name, Problems, { TEXT("when") });
		}
	}
	if (World->TryGetObjectField(TEXT("beds"), Part))
	{
		for (const auto& Pair : (*Part)->Values)
		{
			const FString Name(Pair.Key);
			const FObject O = Pair.Value->AsObject();
			FHoamatBed& Bed = Beds.Add(FName(*Name));
			Bed.When = ReadWhen(O);
			Bed.When.Rain = 1;
			Bed.bRain = ReadNumber(O, TEXT("rainOnly"), 0) > 0;
			Bed.bTraffic = ReadNumber(O, TEXT("traffic"), 0) > 0;
			ReadParams(O, Bed.Params, HoamatDsp::BedParamTable, Name, Problems, { TEXT("when"), TEXT("rainOnly"), TEXT("traffic") });
		}
	}

	const auto CheckSound = [this](FName Sound, const FString& Where)
	{
		if (!Calls.Contains(Sound) && !Beds.Contains(Sound)) { Problems.Add(FString::Printf(TEXT("world.json: %s: unknown sound %s"), *Where, *Sound.ToString())); }
	};
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (World->TryGetArrayField(TEXT("zones"), List))
	{
		for (const TSharedPtr<FJsonValue>& Item : *List)
		{
			const FObject O = Item->AsObject();
			FHoamatZone& Zone = Zones.AddDefaulted_GetRef();
			Zone.Name = O->GetStringField(TEXT("name"));
			Zone.At = ReadPlace(O->TryGetField(TEXT("at")));
			Zone.Radius = ReadNumber(O, TEXT("radius"), 100) * 100;
			Zone.Fade = FMath::Max(ReadNumber(O, TEXT("fade"), 50) * 100, 1.f);
			if (const TSharedPtr<FJsonValue> Height = O->TryGetField(TEXT("height")))
			{
				const TArray<float> N = Numbers(Height);
				Zone.Low = N[0] * 100;
				Zone.High = N.Last() * 100;
			}
			Zone.HeightFade = ReadNumber(O, TEXT("fadeHeight"), 60) * 100;
			TArray<FString> Names;
			O->TryGetStringArrayField(TEXT("sounds"), Names);
			for (const FString& Name : Names) { Zone.Sounds.Add(FName(*Name)); CheckSound(FName(*Name), Zone.Name); }
		}
	}
	if (World->TryGetArrayField(TEXT("points"), List))
	{
		for (const TSharedPtr<FJsonValue>& Item : *List)
		{
			const FObject O = Item->AsObject();
			FHoamatSoundLine& Line = Lines.AddDefaulted_GetRef();
			Line.Name = O->GetStringField(TEXT("name"));
			Line.Sound = ReadName(O, TEXT("sound"));
			Line.Radius = ReadNumber(O, TEXT("radius"), 60) * 100;
			for (const TSharedPtr<FJsonValue>& Point : O->GetArrayField(TEXT("line"))) { Line.Line.Add(ReadPlace(Point)); }
			CheckSound(Line.Sound, Line.Name);
		}
	}
	if (World->TryGetArrayField(TEXT("churches"), List))
	{
		for (const TSharedPtr<FJsonValue>& Item : *List)
		{
			const FObject O = Item->AsObject();
			FHoamatChurch& Church = Churches.AddDefaulted_GetRef();
			Church.Name = O->GetStringField(TEXT("name"));
			Church.At = ReadPlace(O->TryGetField(TEXT("at")));
			Church.Ground = ReadNumber(O, TEXT("ground"), 0) * 100;
			Church.Tower = ReadNumber(O, TEXT("tower"), 30) * 100;
			Church.Metres = ReadNumber(O, TEXT("metres"), 1500);
			for (const TSharedPtr<FJsonValue>& Bell : O->GetArrayField(TEXT("bells"))) { Church.Bells.Add(ReadNumber(Bell->AsObject(), TEXT("hz"), 400)); }
			Church.QuarterBell = FMath::RoundToInt(ReadNumber(O, TEXT("quarterBell"), -1));
			Church.HourBell = FMath::RoundToInt(ReadNumber(O, TEXT("hourBell"), -1));
			Church.StrikeFrom = ReadNumber(O, TEXT("strikeFrom"), 0);
			Church.StrikeTo = ReadNumber(O, TEXT("strikeTo"), 24);
			const TArray<TSharedPtr<FJsonValue>>* Times = nullptr;
			if (O->TryGetArrayField(TEXT("ringing"), Times))
			{
				for (const TSharedPtr<FJsonValue>& Time : *Times)
				{
					const FObject R = Time->AsObject();
					FHoamatRinging& Ringing = Church.Ringing.AddDefaulted_GetRef();
					Ringing.Minute = ReadMinute(R->GetStringField(TEXT("at")));
					Ringing.Seconds = ReadNumber(R, TEXT("seconds"), 60);
					for (const float Bell : Numbers(R->TryGetField(TEXT("bells")))) { Ringing.Bells.Add(FMath::RoundToInt(Bell)); }
					if (const TSharedPtr<FJsonValue> Days = R->TryGetField(TEXT("days")))
					{
						for (const float Day : Numbers(Days)) { Ringing.Days.Add(FMath::RoundToInt(Day)); }
					}
				}
			}
			const auto Known = [&Church](int32 Bell) { return Bell < Church.Bells.Num(); };
			bool bGood = Known(Church.QuarterBell) && Known(Church.HourBell);
			for (const FHoamatRinging& Ringing : Church.Ringing) { bGood &= Algo::AllOf(Ringing.Bells, [&Church](int32 Bell) { return Church.Bells.IsValidIndex(Bell); }); }
			if (!bGood) { Problems.Add(FString::Printf(TEXT("world.json: %s: bell number too high"), *Church.Name)); Churches.Pop(); }
		}
	}
	if (World->TryGetArrayField(TEXT("sirens"), List))
	{
		for (const TSharedPtr<FJsonValue>& Item : *List)
		{
			const FObject O = Item->AsObject();
			FHoamatRoofSiren& Siren = Sirens.AddDefaulted_GetRef();
			Siren.Name = O->GetStringField(TEXT("name"));
			Siren.At = ReadPlace(O->TryGetField(TEXT("at")));
			Siren.Tower = ReadNumber(O, TEXT("tower"), 12) * 100;
			Siren.Metres = ReadNumber(O, TEXT("metres"), 2000);
		}
	}
	if (World->TryGetObjectField(TEXT("sirenTest"), Part))
	{
		SirenTestDay = FMath::RoundToInt(ReadNumber(*Part, TEXT("day"), -1));
		SirenTestMinute = ReadMinute((*Part)->GetStringField(TEXT("at")));
		SirenTestSound = ReadName(*Part, TEXT("sound"));
	}

	// names used in one file that must exist in another
	for (const auto& Pair : Surfaces)
	{
		if (!Shots.Contains(Pair.Value.Step)) { Problems.Add(FString::Printf(TEXT("surfaces.json: %s: unknown step"), *Pair.Key.ToString())); }
	}
	for (const auto& Pair : Vehicles)
	{
		const FHoamatVehicleSoundData& V = *Pair.Value;
		if (!Tones.Contains(V.Horn) || !Shots.Contains(V.Indicator) || (!V.Door.IsNone() && !Shots.Contains(V.Door)))
		{
			Problems.Add(FString::Printf(TEXT("vehicles.json: %s: unknown horn, indicator or door"), *Pair.Key.ToString()));
		}
	}
	for (const FString& Problem : Problems) { UE_LOG(LogHoamatSound, Error, TEXT("%s"), *Problem); }
}

HoamatDsp::FShotParams FHoamatSoundData::Bell(float Hz) const
{
	HoamatDsp::FShotParams P = BellBase;
	// large bells ring longer
	const float Longer = FMath::Pow(300 / Hz, 0.6f);
	for (int32 i = 0; i < HoamatDsp::MaxModes; ++i)
	{
		P.Hz[i] = BellRatios.IsValidIndex(i) ? BellRatios[i] * Hz : 0;
		P.Ms[i] *= Longer;
	}
	return P;
}

void FHoamatSoundData::BellsAt(const FHoamatChurch& Church, const FDateTime& Minute, float Shorter, TArray<FHoamatBellHit>& Out)
{
	const float Hour = Minute.GetHour() + Minute.GetMinute() / 60.f;
	if (Minute.GetMinute() % 15 == 0 && Hour >= Church.StrikeFrom && Hour <= Church.StrikeTo)
	{
		const int32 Quarters = Minute.GetMinute() == 0 ? 4 : Minute.GetMinute() / 15;
		float After = 0;
		if (Church.QuarterBell >= 0)
		{
			for (int32 i = 0; i < Quarters; ++i) { Out.Add({ Church.QuarterBell, After, 0.6f }); After += 1.6f; }
			After += 2;
		}
		if (Quarters == 4 && Church.HourBell >= 0)
		{
			const int32 Hours = Minute.GetHour() % 12 == 0 ? 12 : Minute.GetHour() % 12;
			for (int32 i = 0; i < Hours; ++i) { Out.Add({ Church.HourBell, After, 0.8f }); After += 2.6f; }
		}
	}
	const int32 Now = Minute.GetHour() * 60 + Minute.GetMinute();
	const int32 Day = (static_cast<int32>(Minute.GetDayOfWeek()) + 1) % 7; // 0 is Sunday
	for (const FHoamatRinging& Ringing : Church.Ringing)
	{
		if (Ringing.Minute != Now || (Ringing.Days.Num() > 0 && !Ringing.Days.Contains(Day))) { continue; }
		// the clock has struck before the ringing starts
		const float Start = Out.Num() > 0 ? Out.Last().After + 6 : 0;
		const float Seconds = FMath::Max(Ringing.Seconds * Shorter, 20.f);
		for (int32 i = 0; i < Ringing.Bells.Num(); ++i)
		{
			// a swinging bell is a pendulum: large ones are slow; the smallest begins
			const int32 Bell = Ringing.Bells[Ringing.Bells.Num() - 1 - i];
			const float Period = 2.0f * FMath::Pow(280 / Church.Bells[Bell], 0.4f);
			for (float After = i * 3.f; After < Seconds; After += Period) { Out.Add({ Bell, Start + After, FMath::Min(0.25f + (After - i * 3.f) * 0.1f, 0.7f) }); }
		}
	}
}

float FHoamatSoundData::SunHeight(const FDateTime& Local)
{
	const float Day = Local.GetDayOfYear();
	const float Tilt = FMath::DegreesToRadians(-23.44f * FMath::Cos(2 * UE_PI * (Day + 10) / 365));
	// summer time from the end of March to the end of October; the sun is 15 minutes behind at 11.3 E
	const bool bSummer = Day > 87 && Day < 299;
	const float Hour = Local.GetHour() + Local.GetMinute() / 60.f - (bSummer ? 1 : 0) - 0.25f;
	const float Turn = FMath::DegreesToRadians((Hour - 12) * 15);
	const float Place = FMath::DegreesToRadians(46.33f);
	return FMath::RadiansToDegrees(FMath::Asin(FMath::Sin(Place) * FMath::Sin(Tilt) + FMath::Cos(Place) * FMath::Cos(Tilt) * FMath::Cos(Turn)));
}

float FHoamatWhen::Weight(const FHoamatSoundConditions& Now, float SunHeight) const
{
	const int32 Month = Now.Time.GetMonth();
	const bool bMonth = FromMonth <= ToMonth ? Month >= FromMonth && Month <= ToMonth : Month >= FromMonth || Month <= ToMonth;
	if (!bMonth) { return 0; }

	// parts of the day run into each other
	const float Day = FMath::SmoothStep(4.f, 10.f, SunHeight);
	const float Night = 1 - FMath::SmoothStep(-10.f, -5.f, SunHeight);
	const float Between = FMath::Clamp(1 - Day - Night, 0.f, 1.f);
	const bool bMorning = Now.Time.GetHour() < 13;
	float Light = 0;
	Light += bDay ? Day : 0;
	Light += bNight ? Night : 0;
	Light += (bMorning ? bDawn : bDusk) ? Between : 0;

	const float Warm = FMath::SmoothStep(ColdLimit, WarmEnough, Now.Celsius);
	const float Calm = MaxWind > 0 ? 1 - FMath::SmoothStep(MaxWind * 0.6f, MaxWind * 1.3f, static_cast<float>(Now.Wind.Size())) : 1;
	const float Dry = FMath::Lerp(1.f, Rain, FMath::Clamp(Now.Rain * 3, 0.f, 1.f));
	return FMath::Min(Light, 1.f) * Warm * Calm * Dry;
}
