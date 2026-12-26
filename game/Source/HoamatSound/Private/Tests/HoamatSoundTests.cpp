#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio.h"
#include "AudioDevice.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include "GameFramework/PlayerController.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "HoamatRadioProgramme.h"
#include "HoamatRadioSubsystem.h"
#include "HoamatSoundSubsystem.h"
#include "HoamatSoundTestDrive.h"
#include "HoamatSynthComponent.h"
#include "HoamatVehicleSound.h"
#include "HoamatVoice.h"
#include "Internationalization/Regex.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundSubmix.h"

// Run by tools\test-sound.ps1. Every wav goes to build\sound-test, because numbers cannot say whether it sounds right.

using namespace HoamatDsp;

namespace
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;
	constexpr float TestRate = 48000;
	constexpr int32 TestBlock = 512;

	struct FLevels
	{
		float Peak = 0, Rms = 0, Jump = 0;
		bool bFinite = true;
	};

	FLevels Measure(TConstArrayView<float> X, int32 Channels = 1)
	{
		FLevels Out;
		double Sum = 0;
		for (int32 i = 0; i < X.Num(); ++i)
		{
			if (!FMath::IsFinite(X[i])) { Out.bFinite = false; return Out; }
			Out.Peak = FMath::Max(Out.Peak, FMath::Abs(X[i]));
			Sum += static_cast<double>(X[i]) * X[i];
			if (i >= Channels) { Out.Jump = FMath::Max(Out.Jump, FMath::Abs(X[i] - X[i - Channels])); }
		}
		Out.Rms = X.Num() > 0 ? static_cast<float>(FMath::Sqrt(Sum / X.Num())) : 0;
		return Out;
	}

	float Db(float X) { return 20 * FMath::LogX(10.f, FMath::Max(X, 1e-6f)); }

	void SaveWav(const FString& Name, TConstArrayView<float> X, int32 Channels, int32 Rate)
	{
		TArray<int16> Pcm;
		Pcm.Reserve(X.Num());
		for (const float One : X) { Pcm.Add(static_cast<int16>(FMath::Clamp(One, -1.f, 1.f) * 32767)); }
		TArray<uint8> File;
		SerializeWaveFile(File, reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16), Channels, Rate);
		FFileHelper::SaveArrayToFile(File, *(FPaths::ProjectDir() / TEXT("../build/sound-test") / Name + TEXT(".wav")));
	}

	/** Start, idle, two blips, full load to the limit, closed throttle, idle, off. */
	FEngineInput RevRun(const FEngineParams& P, float T)
	{
		const float Idle = P.IdleRpm, Top = P.MaxRpm;
		FEngineInput E;
		E.Load = 0.12f;
		if (T < 0.8f) { E.Rpm = 230; E.Running = 0; E.Starter = 1; E.Load = 0; }
		else if (T < 1.6f) { E.Rpm = 230 + (Idle * 1.45f - 230) * FMath::Min((T - 0.8f) / 0.35f, 1.f); E.Load = 0.4f; }
		else if (T < 4) { E.Rpm = Idle + Idle * 0.45f * FMath::Exp(-(T - 1.6f) / 0.35f); }
		else if (T < 6)
		{
			const float U = FMath::Frac(T - 4);
			E.Rpm = Idle + (Top * 0.55f - Idle) * FMath::Square(FMath::Sin(UE_PI * FMath::Min(U / 0.8f, 1.f)));
			E.Load = U < 0.32f ? 1 : (U < 0.75f ? 0 : 0.12f);
		}
		else if (T < 7) { E.Rpm = Idle; }
		else if (T < 14) { E.Rpm = Idle * 1.3f + (Top - Idle * 1.3f) * (T - 7) / 7; E.Load = 1; }
		else if (T < 14.7f) { const float S = FMath::Sin(2 * UE_PI * 11 * T); E.Rpm = Top * (1 - 0.012f * (1 + S)); E.Load = S > -0.2f ? 1 : 0; }
		else if (T < 19) { E.Rpm = Top + (Idle * 1.05f - Top) * (1 - FMath::Pow(1 - (T - 14.7f) / 4.3f, 1.6f)); E.Load = 0; }
		else if (T < 21) { E.Rpm = Idle; }
		else { E.Rpm = Idle * FMath::Max(1 - (T - 21) / 0.7f, 0.f); E.Running = 0; E.Load = 0; }
		return E;
	}

	/** Strength of one frequency */
	float ToneOf(TConstArrayView<float> X, float Hz)
	{
		double Re = 0, Im = 0;
		for (int32 i = 0; i < X.Num(); ++i)
		{
			const double Window = 0.5 - 0.5 * FMath::Cos(2 * UE_DOUBLE_PI * i / X.Num());
			const double A = 2 * UE_DOUBLE_PI * FMath::Fmod(static_cast<double>(Hz) * i / TestRate, 1.0);
			Re += X[i] * Window * FMath::Cos(A);
			Im += X[i] * Window * FMath::Sin(A);
		}
		return static_cast<float>(FMath::Sqrt(Re * Re + Im * Im) / X.Num());
	}

	/** Percent of one processor core of the last Render: the middle block, because other programs on the PC disturb some */
	float LastCost = 0;

	TArray<float> Render(FHoamatVoice& Voice, float Seconds, int32 Channels, TFunctionRef<void(float)> Before)
	{
		TArray<float> Out;
		const int32 Blocks = FMath::CeilToInt(Seconds * TestRate / TestBlock);
		Out.SetNumZeroed(Blocks * TestBlock * Channels);
		TArray<uint64> Cycles;
		for (int32 i = 0; i < Blocks; ++i)
		{
			Before(i * TestBlock / TestRate);
			const uint64 Start = FPlatformTime::Cycles64();
			Voice.OnGenerateAudio(Out.GetData() + i * TestBlock * Channels, TestBlock * Channels);
			Cycles.Add(FPlatformTime::Cycles64() - Start);
		}
		Cycles.Sort();
		LastCost = Cycles.IsEmpty() ? 0 : static_cast<float>(100 * FPlatformTime::ToSeconds64(Cycles[Cycles.Num() / 2]) * TestRate / TestBlock);
		return Out;
	}

	/** The same from a voice in the running game, a mean */
	float CostOf(const FHoamatVoiceLink& Link)
	{
		return static_cast<float>(100 * FPlatformTime::ToSeconds64(Link.Cycles) / (FMath::Max<uint64>(Link.Frames, 1) / TestRate));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundDataTest, "Hoamat.Sound.Data", TestFlags)
bool FHoamatSoundDataTest::RunTest(const FString&)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	for (const FString& Problem : Data.Problems) { AddError(Problem); }
	TestTrue(TEXT("at least 17 vehicles"), Data.Vehicles.Num() >= 17);
	TestTrue(TEXT("11 grounds"), Data.Surfaces.Num() >= 11);
	TestTrue(TEXT("churches"), Data.Churches.Num() >= 3);
	for (const TCHAR* Name : { TEXT("Golf"), TEXT("Audi"), TEXT("Fendt"), TEXT("CityCar") }) { TestTrue(Name, Data.Vehicles.Contains(Name)); }
	// what the animals ask for, if they are there
	FString Animals;
	if (FFileHelper::LoadFileToString(Animals, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Animals/animals.json"))))
	{
		FRegexMatcher Asked(FRegexPattern(TEXT("\"(?:call|alarm|bump)\": \"([A-Za-z]+)\"")), Animals);
		int32 Names = 0;
		while (Asked.FindNext())
		{
			++Names;
			TestTrue(TEXT("shots.json has the animal sound ") + Asked.GetCaptureGroup(1), Data.Shots.Contains(FName(*Asked.GetCaptureGroup(1))));
		}
		TestTrue(TEXT("the animals ask for sounds"), Names > 10);
	}
	AddInfo(FString::Printf(TEXT("%d vehicles, %d grounds, %d shots, %d tones, %d calls, %d beds, %d zones, %d streams, %d churches"),
		Data.Vehicles.Num(), Data.Surfaces.Num(), Data.Shots.Num(), Data.Tones.Num(), Data.Calls.Num(), Data.Beds.Num(), Data.Zones.Num(), Data.Lines.Num(), Data.Churches.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundEngineTest, "Hoamat.Sound.Engines", TestFlags)
bool FHoamatSoundEngineTest::RunTest(const FString&)
{
	for (const auto& Pair : FHoamatSoundData::Get().Vehicles)
	{
		const FHoamatVehicleSoundData& Vehicle = *Pair.Value;
		const FString Name = Pair.Key.ToString();
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatVehicleVoice Voice(Link, TestRate, Vehicle, EHoamatParts::All, 3);
		// one test in the way the game does it: new values 60 times per second at most
		const TArray<float> Run = Render(Voice, 22, 1, [&](float T)
		{
			FHoamatControl Control;
			Control.Gain = 0.9f;
			Control.Space.Distance = 5;
			Control.Engine = RevRun(Vehicle.Engine, T);
			Link->Send(Control);
		});
		const FLevels All = Measure(Run);
		const FLevels Idle = Measure(MakeArrayView(Run).Slice(static_cast<int32>(2.8f * TestRate), static_cast<int32>(1.0f * TestRate)));
		const FLevels Full = Measure(MakeArrayView(Run).Slice(static_cast<int32>(12.0f * TestRate), static_cast<int32>(1.5f * TestRate)));
		const FLevels End = Measure(MakeArrayView(Run).Right(static_cast<int32>(0.05f * TestRate)));
		const float Cost = LastCost;
		SaveWav(TEXT("revs_") + Name, Run, 1, static_cast<int32>(TestRate));

		TestTrue(Name + TEXT(": all numbers finite"), All.bFinite);
		TestTrue(Name + TEXT(": does not clip"), All.Peak < 0.98f);
		TestTrue(Name + TEXT(": no clicks"), All.Jump < 0.5f);
		TestTrue(Name + TEXT(": idle is heard"), Db(Idle.Rms) > -50);
		TestTrue(Name + TEXT(": full load louder than idle"), Full.Rms > 1.5f * Idle.Rms);
		TestTrue(Name + TEXT(": full load between -26 and -8 dB"), Db(Full.Rms) > -26 && Db(Full.Rms) < -8);
		TestTrue(Name + TEXT(": silent at the end"), Db(End.Rms) < -45);
		TestTrue(Name + TEXT(": costs less than 2 % of a core"), Cost < 2);

		// constant speed: the firing order must be among the strongest tones
		FEngineSynth Engine(Vehicle.Engine, TestRate, 5);
		const float Rpm = Vehicle.Engine.MaxRpm * 0.55f;
		TArray<float> Steady;
		Steady.SetNumZeroed(static_cast<int32>(4 * TestRate));
		FEngineInput Input;
		Input.Rpm = Rpm;
		Input.Load = 1;
		for (int32 i = 0; i + TestBlock <= Steady.Num(); i += TestBlock) { Engine.Set(Input); Engine.Render(Steady.GetData() + i, nullptr, TestBlock); }
		const TConstArrayView<float> Later = MakeArrayView(Steady).Right(static_cast<int32>(3 * TestRate) / TestBlock * TestBlock);
		const float FiringOrder = Vehicle.Engine.Cylinders * 360 / Vehicle.Engine.CycleDeg;
		float Best = 0, BestOrder = 0, Firing = 0;
		for (float Order = 0.5f; Order <= 12; Order += 0.5f)
		{
			// the engine speed wanders a little, so take the strongest of the neighbourhood
			float Strength = 0;
			for (float Near = 0.985f; Near < 1.016f; Near += 0.0025f) { Strength = FMath::Max(Strength, ToneOf(Later, Order * Rpm / 60 * Near)); }
			if (Strength > Best) { Best = Strength; BestOrder = Order; }
			if (FMath::IsNearlyZero(FMath::Fmod(Order, FiringOrder))) { Firing = FMath::Max(Firing, Strength); }
		}
		TestTrue(FString::Printf(TEXT("%s: firing order %.1f or a multiple is strong (strongest: %.1f)"), *Name, FiringOrder, BestOrder), Firing > Best * 0.35f);

		AddInfo(FString::Printf(TEXT("%-10s idle %5.1f dB  full %5.1f dB  peak %4.2f  jump %4.2f  firing order %.1f, strongest %.1f  cost %.2f %% of a core"),
			*Name, Db(Idle.Rms), Db(Full.Rms), All.Peak, All.Jump, FiringOrder, BestOrder, Cost));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundRoadTest, "Hoamat.Sound.Road", TestFlags)
bool FHoamatSoundRoadTest::RunTest(const FString&)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const TSharedPtr<const FHoamatVehicleSoundData> Golf = Data.Vehicles.FindRef(TEXT("Golf"));
	if (!TestTrue(TEXT("Golf"), Golf.IsValid())) { return false; }
	for (const FName& Ground : Data.SurfaceOrder)
	{
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatVehicleVoice Voice(Link, TestRate, *Golf, EHoamatParts::Tyres | EHoamatParts::Wind, 3);
		const TArray<float> Run = Render(Voice, 8, 1, [&](float T)
		{
			FHoamatControl Control;
			Control.Gain = 0.9f;
			Control.Surface = Data.Surfaces[Ground].Params;
			Control.Road.Speed = T < 5 ? T * 5 : FMath::Max(25 - (T - 5) * 12, 0.f);
			Control.Road.AirSpeed = Control.Road.Speed;
			Control.Road.Slip = T > 5 && Control.Road.Speed > 0 ? 8 : 0;
			Link->Send(Control);
		});
		const FLevels Roll = Measure(MakeArrayView(Run).Slice(static_cast<int32>(3 * TestRate), static_cast<int32>(1.5f * TestRate)));
		const FLevels Slide = Measure(MakeArrayView(Run).Slice(static_cast<int32>(5.3f * TestRate), static_cast<int32>(1 * TestRate)));
		const FLevels Stand = Measure(MakeArrayView(Run).Right(static_cast<int32>(0.2f * TestRate)));
		const FLevels All = Measure(Run);
		const FString Name = Ground.ToString();
		SaveWav(TEXT("road_") + Name, Run, 1, static_cast<int32>(TestRate));
		TestTrue(Name + TEXT(": finite and below 1"), All.bFinite && All.Peak <= 1);
		TestTrue(Name + TEXT(": rolling is heard"), Db(Roll.Rms) > -50);
		TestTrue(Name + TEXT(": silent when standing"), Db(Stand.Rms) < -50);
		AddInfo(FString::Printf(TEXT("%-9s roll %5.1f dB  slide %5.1f dB  peak %4.2f  cost %.2f %%"), *Name, Db(Roll.Rms), Db(Slide.Rms), All.Peak, LastCost));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundShortTest, "Hoamat.Sound.Short", TestFlags)
bool FHoamatSoundShortTest::RunTest(const FString&)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	TMap<FName, FShotParams> All = Data.Shots;
	All.Add(TEXT("Bell_294"), Data.Bell(294));
	All.Add(TEXT("Bell_587"), Data.Bell(587));
	for (const auto& Pair : All)
	{
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatShotVoice Voice(Link, TestRate, 100);
		const float Seconds = FShotSynth(Pair.Value, 0.8f, TestRate, 1).Seconds();
		FHoamatControl Control;
		Control.Gain = 1;
		Link->Send(Control);
		++Link->ShotsAlive;
		Link->Shots.Enqueue(FHoamatShotStart{ Pair.Value, 0.8f, 1 });
		const TArray<float> Run = Render(Voice, Seconds + 0.1f, 1, [](float) {});
		const FLevels Whole = Measure(Run);
		const FLevels End = Measure(MakeArrayView(Run).Right(static_cast<int32>(0.02f * TestRate)));
		const FString Name = Pair.Key.ToString();
		SaveWav(TEXT("short_") + Name, Run, 1, static_cast<int32>(TestRate));
		TestTrue(Name + TEXT(": finite and below 1"), Whole.bFinite && Whole.Peak <= 1);
		TestTrue(Name + TEXT(": is heard"), Whole.Peak > 0.01f);
		TestTrue(Name + TEXT(": ends in silence"), End.Peak < 0.01f);
		TestEqual(Name + TEXT(": is over"), Link->ShotsAlive.load(), 0);
		AddInfo(FString::Printf(TEXT("%-16s %5.2f s  peak %4.2f  cost %.2f %%"), *Name, Seconds, Whole.Peak, LastCost));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundLongTest, "Hoamat.Sound.Lasting", TestFlags)
bool FHoamatSoundLongTest::RunTest(const FString&)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const auto Check = [this](const FString& Name, const TArray<float>& Run, int32 Channels)
	{
		const FLevels All = Measure(Run, Channels);
		TestTrue(Name + TEXT(": finite and below 1"), All.bFinite && All.Peak <= 1);
		TestTrue(Name + TEXT(": is heard"), All.Peak > 0.002f);
		SaveWav(TEXT("lasting_") + Name, Run, Channels, static_cast<int32>(TestRate));
		AddInfo(FString::Printf(TEXT("%-16s %5.1f dB  peak %4.2f  cost %.2f %%"), *Name, Db(All.Rms), All.Peak, LastCost));
	};
	FHoamatControl Control;
	Control.Gain = 1;
	Control.Wind = 5;
	for (const auto& Pair : Data.Calls)
	{
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatCallVoice Voice(Link, TestRate, Pair.Value.Params, 4);
		Link->Send(Control);
		Check(Pair.Key.ToString(), Render(Voice, 12, 2, [](float) {}), 2);
	}
	for (const auto& Pair : Data.Beds)
	{
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatBedVoice Voice(Link, TestRate, Pair.Value.Params, 2, 4);
		Link->Send(Control);
		Check(Pair.Key.ToString(), Render(Voice, 8, 2, [](float) {}), 2);
	}
	for (const auto& Pair : Data.Tones)
	{
		const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		FHoamatToneVoice Voice(Link, TestRate, Pair.Value, FCabin(), 100, 4);
		Check(Pair.Key.ToString(), Render(Voice, 14, 1, [&](float T)
		{
			Control.bHold = T < 10;
			Link->Send(Control);
		}), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundRulesTest, "Hoamat.Sound.Rules", TestFlags)
bool FHoamatSoundRulesTest::RunTest(const FString&)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const FHoamatChurch* Montan = Data.Churches.FindByPredicate([](const FHoamatChurch& Church) { return Church.Name.Contains(TEXT("Montan")); });
	if (!TestNotNull(TEXT("church of Montan"), Montan)) { return false; }

	const auto Count = [&](const FDateTime& Time, int32 Bell)
	{
		TArray<FHoamatBellHit> Hits;
		FHoamatSoundData::BellsAt(*Montan, Time, 1, Hits);
		return Hits.FilterByPredicate([Bell](const FHoamatBellHit& Hit) { return Hit.Bell == Bell; }).Num();
	};
	TestEqual(TEXT("3 o'clock: four quarters"), Count(FDateTime(2026, 6, 15, 3, 0), Montan->QuarterBell), 4);
	TestEqual(TEXT("3 o'clock: three hours"), Count(FDateTime(2026, 6, 15, 3, 0), Montan->HourBell), 3);
	TestEqual(TEXT("15:30: two quarters"), Count(FDateTime(2026, 6, 15, 15, 30), Montan->QuarterBell), 2);
	TestEqual(TEXT("15:30: no hour"), Count(FDateTime(2026, 6, 15, 15, 30), Montan->HourBell), 0);
	TestEqual(TEXT("midnight: twelve"), Count(FDateTime(2026, 6, 15, 0, 0), Montan->HourBell), 12);
	TestEqual(TEXT("15:31: nothing"), Count(FDateTime(2026, 6, 15, 15, 31), Montan->QuarterBell), 0);
	TestTrue(TEXT("Sunday mass rings"), Count(FDateTime(2026, 6, 14, 9, 45), Montan->HourBell) > 20);
	TestEqual(TEXT("no mass on Monday"), Count(FDateTime(2026, 6, 15, 9, 45), Montan->HourBell), 0);

	const auto Heard = [&](const TCHAR* Call, const FDateTime& Time, float Celsius, float Wind = 1, float Rain = 0)
	{
		FHoamatSoundConditions Now;
		Now.Time = Time;
		Now.Celsius = Celsius;
		Now.Wind = FVector(Wind, 0, 0);
		Now.Rain = Rain;
		const FHoamatCall* Found = Data.Calls.Find(Call);
		return Found ? Found->When.Weight(Now, FHoamatSoundData::SunHeight(Time)) : -1;
	};
	TestTrue(TEXT("tree crickets on a warm August night"), Heard(TEXT("TreeCricket"), FDateTime(2026, 8, 10, 23, 0), 22) > 0.9f);
	TestTrue(TEXT("none in January"), Heard(TEXT("TreeCricket"), FDateTime(2026, 1, 10, 23, 0), -2) == 0);
	TestTrue(TEXT("none at noon"), Heard(TEXT("TreeCricket"), FDateTime(2026, 8, 10, 12, 0), 28) == 0);
	TestTrue(TEXT("none in a cold night"), Heard(TEXT("TreeCricket"), FDateTime(2026, 8, 10, 23, 0), 9) < 0.05f);
	TestTrue(TEXT("none in heavy rain"), Heard(TEXT("TreeCricket"), FDateTime(2026, 8, 10, 23, 0), 20, 1, 1) < 0.1f);
	TestTrue(TEXT("blackbird at dawn in May"), Heard(TEXT("Blackbird"), FDateTime(2026, 5, 10, 5, 30), 10) > 0.3f);

	// 21 June in Montan: the noon sun stands at 67 degrees, on 21 December at 20
	TestTrue(TEXT("height of the summer sun"), FMath::IsNearlyEqual(FHoamatSoundData::SunHeight(FDateTime(2026, 6, 21, 13, 15)), 67.f, 1.f));
	TestTrue(TEXT("height of the winter sun"), FMath::IsNearlyEqual(FHoamatSoundData::SunHeight(FDateTime(2026, 12, 21, 12, 15)), 20.2f, 1.f));
	TestTrue(TEXT("night"), FHoamatSoundData::SunHeight(FDateTime(2026, 6, 21, 1, 0)) < -15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundRadioRulesTest, "Hoamat.Sound.RadioRules", TestFlags)
bool FHoamatSoundRadioRulesTest::RunTest(const FString&)
{
	const double LoadStart = FPlatformTime::Seconds();
	FHoamatRadioProgramme Radio(5);
	const double LoadMs = (FPlatformTime::Seconds() - LoadStart) * 1000;
	for (const FString& Problem : Radio.Problems) { AddError(Problem); }
	if (!TestEqual(TEXT("five stations"), Radio.Stations.Num(), 5)) { return false; }
	int32 Songs = 0;
	TSet<FName> Items;
	for (const FHoamatRadioStation& Station : Radio.Stations)
	{
		Songs += Station.Songs.Num();
		for (const FHoamatRadioItem& Item : Station.Items) { Items.Add(Item.Id); }
		TestTrue(Station.Name + TEXT(": jingle and bed"), Station.Jingle && Station.Bed);
	}
	TestEqual(TEXT("20 pieces"), Songs, 20);
	TestTrue(TEXT("over 100 items"), Items.Num() > 100);
	AddInfo(FString::Printf(TEXT("%d items, loaded in %.0f ms"), Items.Num(), LoadMs));

	const int32 Cellar = Radio.Find(TEXT("kellerassel")), Night = Radio.Find(TEXT("nachtkastl"));
	TestTrue(TEXT("the night station at 2"), Radio.IsOnAir(Night, FDateTime(2026, 6, 15, 2, 0)));
	TestFalse(TEXT("not at noon"), Radio.IsOnAir(Night, FDateTime(2026, 6, 15, 12, 0)));
	TestFalse(TEXT("the village radio sleeps at 2"), Radio.IsOnAir(Cellar, FDateTime(2026, 6, 15, 2, 0)));

	// news about a deed: not at once, then first, then not again and after some days not at all
	FHoamatRadioWorld World;
	FHoamatRadioState State;
	TMap<FName, FDateTime> Heard;
	const FDateTime Deed(2026, 6, 15, 10, 0);
	State.Events.Add({ TEXT("ape_stolen"), Deed });
	const FName News(TEXT("kellerassel_news_01"));
	const auto Chosen = [&](const FTimespan& After)
	{
		const FHoamatRadioNow Now{ Deed + After, 22, &World, &State };
		const int32 Item = Radio.ChooseItem(Cellar, Now, Heard);
		return Item == INDEX_NONE ? FName() : Radio.Stations[Cellar].Items[Item].Id;
	};
	TestTrue(TEXT("not one minute after it"), Chosen(FTimespan::FromMinutes(1)) != News);
	TestEqual(TEXT("one hour later"), Chosen(FTimespan::FromHours(1)), News);
	Heard.Add(News, Deed + FTimespan::FromHours(1));
	TestTrue(TEXT("not twice"), Chosen(FTimespan::FromHours(3)) != News);
	Heard.Reset();
	TestTrue(TEXT("forgotten after five days"), Chosen(FTimespan::FromDays(5)) != News);

	FHoamatRadioWhen When;
	When.Hooks.Add(TEXT("bell"), { TEXT("done") });
	const FHoamatRadioNow Now{ Deed, 22, &World, &State };
	TestFalse(TEXT("story not done"), FHoamatRadioProgramme::Fits(When, Now));
	World.Hooks.Add(TEXT("bell"), TEXT("done"));
	TestTrue(TEXT("story done"), FHoamatRadioProgramme::Fits(When, Now));

	// three hours in front of every station
	for (int32 i = 0; i < Radio.Stations.Num(); ++i)
	{
		TMap<FName, FDateTime> Said;
		double At = 0, Talk = 0;
		int32 Songs3 = 0, Talks = 0, Last = -1, Twice = 0, Gaps = 0;
		double End = -1;
		while (At < 3 * 3600)
		{
			const FHoamatRadioNow Then{ FDateTime(2026, 6, 15, 19, 0) + FTimespan::FromSeconds(At * 20), 22, &World, &State };
			const FHoamatRadioEntry Entry = Radio.At(i, At, Then, Said);
			if (End >= 0 && !FMath::IsNearlyEqual(Entry.Start, End, 0.01)) { ++Gaps; }
			End = Entry.Start + Entry.Seconds;
			if (Entry.Kind == FHoamatRadioEntry::EKind::Song) { ++Songs3; Twice += Entry.Index == Last; Last = Entry.Index; }
			else { Talk += Entry.Seconds; Talks += Entry.Kind == FHoamatRadioEntry::EKind::Item; }
			TestTrue(TEXT("has a score"), Radio.ScoreOf(i, Entry) != nullptr);
			At = End + 0.01;
		}
		const FString Name = Radio.Stations[i].Name;
		TestEqual(Name + TEXT(": no gaps"), Gaps, 0);
		TestEqual(Name + TEXT(": no song twice in a row"), Twice, 0);
		TestTrue(Name + TEXT(": speaks, but mostly plays music"), Talks > 3 && Talk < 0.4 * At);
		AddInfo(FString::Printf(TEXT("%s: %d songs, %d items, %.0f %% talk in three hours"), *Name, Songs3, Talks, 100 * Talk / At));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundRadioMusicTest, "Hoamat.Sound.RadioMusic", TestFlags)
bool FHoamatSoundRadioMusicTest::RunTest(const FString&)
{
	const FHoamatRadioProgramme Radio(5);
	const TSharedPtr<const FHoamatVehicleSoundData> Golf = FHoamatSoundData::Get().Vehicles.FindRef(TEXT("Golf"));
	if (!TestTrue(TEXT("Golf with a radio"), Golf.IsValid() && Golf->bRadio)) { return false; }
	const auto Play = [&](const std::shared_ptr<const FSong>& Song, float From, float Seconds, float Reception, bool bOutside, FHoamatRadioLink& Link, const TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe>& Shared)
	{
		FHoamatRadioVoice Voice(Shared, TestRate, Golf->Speaker, Golf->Cabin);
		Link.Pieces.Enqueue(MakeUnique<FMusicSynth>(Song, TestRate, From, 1));
		FHoamatControl Control;
		Control.Gain = 1;
		Control.Reception = Reception;
		Control.Space.Distance = bOutside ? 5 : 1;
		Control.Space.Inside = bOutside ? Golf->Closed : 0;
		return Render(Voice, Seconds, 2, [&](float) { Link.Send(Control); });
	};
	const auto Check = [&](const FString& Name, const std::shared_ptr<const FSong>& Song)
	{
		const TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> Link = MakeShared<FHoamatRadioLink, ESPMode::ThreadSafe>();
		const float Seconds = FMath::Min(Song->Seconds(), 40.f);
		// the best of three: a single one may be interrupted by another program
		double StartMs = MAX_dbl;
		for (int32 i = 0; i < 3; ++i)
		{
			const double Start = FPlatformTime::Seconds();
			{ FMusicSynth Late(Song, TestRate, Song->Seconds() * 0.7f, 1); }
			StartMs = FMath::Min(StartMs, (FPlatformTime::Seconds() - Start) * 1000);
		}
		const TArray<float> Run = Play(Song, 0, Seconds, 1, false, *Link, Link);
		const FLevels All = Measure(Run, 2);
		SaveWav(TEXT("radio_") + Name, Run, 2, static_cast<int32>(TestRate));
		TestTrue(Name + TEXT(": finite and below 1"), All.bFinite && All.Peak <= 1);
		TestTrue(Name + TEXT(": is heard"), Db(All.Rms) > -45);
		TestTrue(Name + TEXT(": costs less than 3 % of a core"), LastCost < 3);
		TestTrue(Name + TEXT(": starts in the middle within 5 ms"), StartMs < 5);
		AddInfo(FString::Printf(TEXT("%-24s %4.0f s  %5.1f dB  peak %4.2f  cost %.2f %%  start %.2f ms"), *Name, Song->Seconds(), Db(All.Rms), All.Peak, LastCost, StartMs));
	};
	for (const FHoamatRadioStation& Station : Radio.Stations)
	{
		for (const FHoamatRadioSong& Song : Station.Songs) { Check(Song.Id.ToString(), Song.Score); }
		Check(TEXT("jingle_") + Station.Id.ToString(), Station.Jingle);
		Check(TEXT("bed_") + Station.Id.ToString(), Station.Bed);
	}
	// shut in: the bass comes through the doors, the rest hardly; and noise without reception
	const std::shared_ptr<const FSong> Song = Radio.Stations[Radio.Find(TEXT("pergola"))].Songs[0].Score;
	const TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> A = MakeShared<FHoamatRadioLink, ESPMode::ThreadSafe>(), B = MakeShared<FHoamatRadioLink, ESPMode::ThreadSafe>(), C = MakeShared<FHoamatRadioLink, ESPMode::ThreadSafe>();
	const TArray<float> In = Play(Song, 20, 8, 1, false, *A, A), Out = Play(Song, 20, 8, 1, true, *B, B), Lost = Play(Song, 20, 8, 0, false, *C, C);
	SaveWav(TEXT("radio_outside"), Out, 2, static_cast<int32>(TestRate));
	SaveWav(TEXT("radio_no_reception"), Lost, 2, static_cast<int32>(TestRate));
	const FLevels LevelsIn = Measure(In, 2), LevelsOut = Measure(Out, 2);
	TestTrue(TEXT("duller outside"), LevelsOut.Jump / LevelsOut.Rms < 0.6f * LevelsIn.Jump / LevelsIn.Rms);
	TestTrue(TEXT("quieter outside"), LevelsOut.Rms < 0.7f * LevelsIn.Rms);
	TestTrue(TEXT("noise without reception"), Db(Measure(Lost, 2).Rms) > -60);
	return true;
}

// ---- in a running world, through the mixer of the engine ----

namespace
{
	UWorld* PlayWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && Context.World()->IsGameWorld() && Context.World()->HasBegunPlay()) { return Context.World(); }
		}
		return nullptr;
	}

	struct FSoundScene
	{
		FString Name;
		float Seconds = 5;
		TFunction<void(UWorld&)> Start;
		TFunction<void(UWorld&, const TArray<float>&, int32 Channels, int32 Rate)> End;
	};

	struct FLiveTest
	{
		FAutomationTestBase* Test = nullptr;
		TArray<FSoundScene> Scenes;
		int32 At = -1;
		double Until = 0;
		TArray<TWeakObjectPtr<AActor>> Actors;

		void CleanUp()
		{
			for (const TWeakObjectPtr<AActor>& Actor : Actors) { if (Actor.IsValid()) { Actor->Destroy(); } }
			Actors.Reset();
		}
	};

	const FVector Montan(-344000, 1880500, 50000);

	AHoamatSoundTestDrive* Drive(FLiveTest& Live, UWorld& World, const TCHAR* Sound, const FVector& From, const FVector& Velocity, float Rpm)
	{
		AHoamatSoundTestDrive* Car = World.SpawnActorDeferred<AHoamatSoundTestDrive>(AHoamatSoundTestDrive::StaticClass(), FTransform(Velocity.Rotation(), From));
		Car->State.Sound = Sound;
		Car->State.Velocity = Velocity;
		Car->State.Rpm = Rpm;
		Car->State.Load = 0.6f;
		Car->FinishSpawning(FTransform(Velocity.Rotation(), From));
		Live.Actors.Add(Car);
		return Car;
	}

	/** Strength of a single pitch */
	float Pitch(const TArray<float>& X, int32 Channels, int32 Rate, float From, float Seconds, float Hz)
	{
		const int32 First = static_cast<int32>(From * Rate), Num = FMath::Min(static_cast<int32>(Seconds * Rate), X.Num() / FMath::Max(Channels, 1) - First);
		double Re = 0, Im = 0;
		for (int32 i = 0; i < Num; ++i)
		{
			const double Window = 1 - FMath::Cos(2 * UE_DOUBLE_PI * i / Num), Turn = 2 * UE_DOUBLE_PI * Hz * i / Rate;
			Re += X[(First + i) * Channels] * Window * FMath::Cos(Turn);
			Im += X[(First + i) * Channels] * Window * FMath::Sin(Turn);
		}
		return Num > 0 ? static_cast<float>(2 * FMath::Sqrt(Re * Re + Im * Im) / Num) : 0.f;
	}

	float Part(const TArray<float>& X, int32 Channels, int32 Rate, float From, float Seconds)
	{
		const int32 A = FMath::Clamp(static_cast<int32>(From * Rate) * Channels, 0, X.Num());
		return Measure(MakeArrayView(X).Slice(A, FMath::Min(static_cast<int32>(Seconds * Rate) * Channels, X.Num() - A))).Rms;
	}
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FHoamatSoundLiveCommand, TSharedPtr<FLiveTest>, Live);
bool FHoamatSoundLiveCommand::Update()
{
	UWorld* World = PlayWorld();
	FAudioDevice* Device = World ? World->GetAudioDeviceRaw() : nullptr;
	UHoamatSoundSubsystem* Sound = World ? World->GetSubsystem<UHoamatSoundSubsystem>() : nullptr;
	if (!Device || !Sound || !Sound->GetGroup(EHoamatSoundGroup::Master)) { return true; }
	USoundSubmix* Master = Sound->GetGroup(EHoamatSoundGroup::Master);
	const double Now = World->GetTimeSeconds();
	// without a window nobody tells the sound device where the listener is
	Device->SetListener(World, 0, FTransform(Montan), World->GetDeltaSeconds());
	if (Live->At >= 0 && Now < Live->Until) { return false; }

	if (Live->At >= 0)
	{
		float Channels = 0, Rate = 0;
		const Audio::FAlignedFloatBuffer& Recorded = Device->StopRecording(Master, Channels, Rate);
		const TArray<float> Copy(Recorded.GetData(), Recorded.Num());
		const FSoundScene& Scene = Live->Scenes[Live->At];
		const FLevels Levels = Measure(Copy, FMath::Max(1, static_cast<int32>(Channels)));
		SaveWav(TEXT("live_") + Scene.Name, Copy, static_cast<int32>(Channels), static_cast<int32>(Rate));
		Live->Test->AddInfo(FString::Printf(TEXT("%s: %.1f s, %.0f channels, %.0f Hz, %.1f dB, peak %.2f, frame %.2f ms"), *Scene.Name,
			Channels > 0 ? Copy.Num() / Channels / Rate : 0.f, Channels, Rate, Db(Levels.Rms), Levels.Peak, FApp::GetDeltaTime() * 1000));
		Live->Test->AddInfo(Sound->Describe());
		Live->Test->TestTrue(Scene.Name + TEXT(": recorded"), Copy.Num() > Channels * Rate * Scene.Seconds * 0.8f && Channels > 0);
		Live->Test->TestTrue(Scene.Name + TEXT(": finite"), Levels.bFinite);
		Live->Test->TestTrue(Scene.Name + TEXT(": does not clip"), Levels.Peak <= 1);
		if (Channels > 0) { Scene.End(*World, Copy, static_cast<int32>(Channels), static_cast<int32>(Rate)); }
		Live->CleanUp();
	}
	if (++Live->At >= Live->Scenes.Num()) { return true; }
	Live->Scenes[Live->At].Start(*World);
	Live->Until = Now + Live->Scenes[Live->At].Seconds;
	Device->StartRecording(Master, Live->Scenes[Live->At].Seconds + 1);
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatSoundLiveTest, "Hoamat.Sound.Live", TestFlags)
bool FHoamatSoundLiveTest::RunTest(const FString&)
{
	UWorld* World = PlayWorld();
	if (!World || !World->GetAudioDeviceRaw()) { AddWarning(TEXT("Needs a running game with a sound device, see tools\\test-sound.ps1")); return true; }
	const TSharedPtr<FLiveTest> Live = MakeShared<FLiveTest>();
	Live->Test = this;
	FLiveTest* L = Live.Get();

	if (APlayerController* Player = World->GetFirstPlayerController()) { Player->SetAudioListenerOverride(nullptr, Montan, FRotator::ZeroRotator); }

	L->Scenes.Add({ TEXT("pass"), 8, [L](UWorld& W)
	{
		FHoamatSoundConditions Day;
		Day.Time = FDateTime(2026, 5, 12, 10, 5);
		FHoamatSoundSettings NoBirds;
		NoBirds.World = 0;
		W.GetSubsystem<UHoamatSoundSubsystem>()->ApplySettings(NoBirds);
		W.GetSubsystem<UHoamatSoundSubsystem>()->SetConditions(Day);
		// 25 m/s, 5 m beside the listener after 4 s
		Drive(*L, W, TEXT("Golf"), Montan + FVector(-10000, 500, -120), FVector(2500, 0, 0), 4200);
	}, [this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		const float Far = Part(X, C, R, 1, 0.5f), Close = Part(X, C, R, 3.8f, 0.5f), Gone = Part(X, C, R, 7, 0.5f);
		AddInfo(FString::Printf(TEXT("passing car: %.1f dB, %.1f dB, %.1f dB"), Db(Far), Db(Close), Db(Gone)));
		TestTrue(TEXT("loudest beside the listener"), Close > 3 * Far && Close > 2 * Gone);
	} });

	L->Scenes.Add({ TEXT("left"), 4, [L](UWorld& W) { Drive(*L, W, TEXT("Skyline"), Montan + FVector(100, -600, -120), FVector::ZeroVector, 3000); },
		[this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		TArray<float> Side[2];
		for (int32 i = 0; i + 1 < X.Num() && C == 2; i += 2) { Side[0].Add(X[i]); Side[1].Add(X[i + 1]); }
		AddInfo(FString::Printf(TEXT("car on the left: left %.1f dB, right %.1f dB"), Db(Measure(Side[0]).Rms), Db(Measure(Side[1]).Rms)));
		TestTrue(TEXT("a car on the left is heard on the left"), Measure(Side[0]).Rms > 1.6f * Measure(Side[1]).Rms);
	} });

	L->Scenes.Add({ TEXT("engine_slider_off"), 4, [L](UWorld& W)
	{
		FHoamatSoundSettings Settings;
		Settings.Engine = 0;
		Settings.World = 0;
		W.GetSubsystem<UHoamatSoundSubsystem>()->ApplySettings(Settings);
		Drive(*L, W, TEXT("Audi"), Montan + FVector(500, 300, -120), FVector::ZeroVector, 3000);
	}, [this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		TestTrue(TEXT("silent with the sliders at 0"), Db(Part(X, C, R, 1, 2.5f)) < -70);
		W.GetSubsystem<UHoamatSoundSubsystem>()->ApplySettings(FHoamatSoundSettings());
	} });

	L->Scenes.Add({ TEXT("radio"), 20, [L](UWorld& W)
	{
		FHoamatSoundConditions Evening;
		Evening.Time = FDateTime(2026, 7, 3, 18, 34);
		W.GetSubsystem<UHoamatSoundSubsystem>()->SetConditions(Evening);
		FHoamatSoundSettings NoCrickets;
		NoCrickets.World = 0;
		W.GetSubsystem<UHoamatSoundSubsystem>()->ApplySettings(NoCrickets);
		AHoamatSoundTestDrive* Car = Drive(*L, W, TEXT("Golf"), Montan - FVector(0, 0, 50), FVector::ZeroVector, 850);
		Car->State.Inside = 1;
		TWeakObjectPtr<UHoamatRadioSubsystem> Radio = W.GetSubsystem<UHoamatRadioSubsystem>();
		FTimerHandle On, Next, Outside;
		W.GetTimerManager().SetTimer(On, FTimerDelegate::CreateWeakLambda(Car, [Car, Radio] { Radio->SetStation(TEXT("pergola")); Radio->TurnOn(Car); }), 1, false);
		W.GetTimerManager().SetTimer(Next, FTimerDelegate::CreateWeakLambda(Car, [Radio] { Radio->NextStation(); }), 8, false);
		W.GetTimerManager().SetTimer(Outside, FTimerDelegate::CreateWeakLambda(Car, [Car] { Car->State.Inside = 0; Car->SetActorLocation(Montan + FVector(500, 0, -100)); }), 14, false);
	}, [this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		UHoamatRadioSubsystem* Radio = W.GetSubsystem<UHoamatRadioSubsystem>();
		AddInfo(FString::Printf(TEXT("%s; before %.1f dB, inside %.1f dB, outside %.1f dB"), *Radio->Describe(), Db(Part(X, C, R, 0.3f, 0.5f)), Db(Part(X, C, R, 3, 4)), Db(Part(X, C, R, 16, 3))));
		TestTrue(TEXT("radio plays"), Radio->IsPlaying());
		TestTrue(TEXT("another station"), Radio->GetStation() != FName(TEXT("pergola")));
		TestTrue(TEXT("music is heard"), Part(X, C, R, 3, 4) > 1.3f * Part(X, C, R, 0.3f, 0.5f));
		Radio->TurnOff();
		W.GetSubsystem<UHoamatSoundSubsystem>()->ApplySettings(FHoamatSoundSettings());
	} });

	// a real vehicle of the vehicle module, if its files are there
	L->Scenes.Add({ TEXT("real_golf"), 9, [this, L](UWorld& W)
	{
		UClass* Class = LoadClass<APawn>(nullptr, TEXT("/Script/HoamatVehicles.HoamatVehicle"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UObject* Asset = LoadObject<UObject>(nullptr, TEXT("/Game/Hoamat/Vehicles/Golf/DA_Golf.DA_Golf"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const FObjectPropertyBase* Data = Class ? FindFProperty<FObjectPropertyBase>(Class, TEXT("Data")) : nullptr;
		if (!Asset || !Data) { AddWarning(TEXT("No DA_Golf here (fetch it with git lfs pull), the real vehicle is not tested")); return; }
		AStaticMeshActor* Floor = W.SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, Montan - FVector(0, 0, 210), FVector(400, 400, 1)));
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->FinishSpawning(Floor->GetActorTransform());
		L->Actors.Add(Floor);
		const FTransform Place(Montan + FVector(-1000, 400, -60));
		APawn* Car = W.SpawnActorDeferred<APawn>(Class, Place);
		Data->SetObjectPropertyValue_InContainer(Car, Asset);
		Car->FinishSpawning(Place);
		L->Actors.Add(Car);
		FTimerHandle Handle;
		W.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Car, [Car]
		{
			if (UChaosWheeledVehicleMovementComponent* Movement = Car->FindComponentByClass<UChaosWheeledVehicleMovementComponent>()) { Movement->SetRequiresControllerForInputs(false); }
			if (UFunction* Throttle = Car->FindFunction(TEXT("SetThrottle"))) { float Full = 1; Car->ProcessEvent(Throttle, &Full); }
		}), 2, false);
	}, [this, L](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		if (L->Actors.Num() < 2) { return; }
		const UHoamatVehicleSound* Sound = L->Actors[1].IsValid() ? L->Actors[1]->FindComponentByClass<UHoamatVehicleSound>() : nullptr;
		if (!Sound && L->Actors[1].IsValid() && !L->Actors[1]->FindComponentByClass<UChaosWheeledVehicleMovementComponent>())
		{
			AddWarning(TEXT("The vehicle has no Chaos wheeled movement: the module Hoamat has to add UHoamatVehicleSound with a Reader"));
			return;
		}
		if (!TestNotNull(TEXT("the real vehicle got its sound by itself"), Sound)) { return; }
		const FHoamatVehicleSoundState& State = Sound->GetState();
		AddInfo(FString::Printf(TEXT("real Golf after 7 s of throttle: %.0f rpm, gear %d, load %.2f, %.0f km/h, contact %.2f"), State.Rpm, State.Gear, State.Load, State.Velocity.Size() * 0.036, State.Contact));
		TestTrue(TEXT("engine speed is read"), State.Rpm > 1000);
		TestTrue(TEXT("it drives"), State.Velocity.Size() > 300);
		TestTrue(TEXT("it is heard"), Db(Part(X, C, R, 3, 2)) > -45);
	} });

	// somebody else hoots 15 m away for a second. Measured at the pitch of the horn, because birds and crickets go on
	L->Scenes.Add({ TEXT("horn"), 4, [](UWorld& W)
	{
		UHoamatSoundSubsystem* Sound = W.GetSubsystem<UHoamatSoundSubsystem>();
		Sound->PlayHorn(TEXT("HornSingle"), Montan + FVector(1500, 0, 0), 1);
		Sound->PlayHorn(TEXT("NoSuchHorn"), Montan + FVector(1500, 0, 0), 1);
		Sound->PlayHorn(TEXT("HornTwin"), Montan + FVector(60000, 0, 0), 4);
	}, [this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		// third overtones: 415 Hz for the near one, the higher one of the pair of 420 and 504 Hz for the far one
		const float Hoot = Pitch(X, C, R, 0.4f, 0.5f, 3 * 415), After = Pitch(X, C, R, 2, 1, 3 * 415), Far = Pitch(X, C, R, 2, 1, 3 * 504);
		AddInfo(FString::Printf(TEXT("horn at 15 m: %.1f dB, afterwards %.1f dB, another one at 600 m: %.1f dB"), Db(Hoot), Db(After), Db(Far)));
		TestTrue(TEXT("the horn is heard"), Db(Hoot) > -50);
		TestTrue(TEXT("and stops"), Hoot > 20 * After);
		TestTrue(TEXT("the one 600 m away is not played"), Hoot > 20 * Far);
	} });

	L->Scenes.Add({ TEXT("chaos"), 14, [L](UWorld& W)
	{
		UHoamatSoundSubsystem* Sound = W.GetSubsystem<UHoamatSoundSubsystem>();
		const TCHAR* Names[] = { TEXT("Golf"), TEXT("Audi"), TEXT("Fendt"), TEXT("Vespa"), TEXT("Ape50"), TEXT("Delta"), TEXT("T3"), TEXT("Skyline"), TEXT("Panda"), TEXT("Haflinger") };
		for (int32 i = 0; i < 20; ++i)
		{
			const FVector From = Montan + FRotator(0, i * 18, 0).Vector() * (800 + 300 * i) - FVector(0, 0, 120);
			AHoamatSoundTestDrive* Car = Drive(*L, W, Names[i % 10], From, FRotator(0, i * 50, 0).Vector() * 400, 1200);
			Car->RevUpTo = 3500;
			Car->State.bHorn = i == 3;
			if (i == 5) { Car->State.Siren = TEXT("RescueSiren"); }
			if (i == 1) { Car->State.Fire = 1; Car->State.Damage = 0.8f; }
		}
		for (int32 i = 0; i < 60; ++i)
		{
			FTimerHandle Handle;
			W.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Sound, [Sound, i]
			{
				const FName Materials[] = { TEXT("Metal"), TEXT("Glass"), TEXT("Wood"), TEXT("Stone"), TEXT("Vines"), TEXT("Crates"), TEXT("Body") };
				Sound->PlayImpact(Materials[i % 7], Montan + FRotator(0, i * 37, 0).Vector() * (500 + 60 * i), 0.4f + 0.1f * (i % 6));
				if (i % 20 == 10) { Sound->PlayExplosion(Montan + FVector(6000, 3000, 0)); }
				Sound->PlayStep(TEXT("Cobbles"), Montan + FVector(100, 0, -160), 400);
			}), 0.5f + i * 0.2f, false);
		}
		Sound->SetLasting(TEXT("TestFire"), TEXT("Fire"), Montan + FVector(1500, -800, -150));
		Sound->CallFireBrigade(TEXT("Montan"));
	}, [this, L](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		int32 Heard = 0;
		double Cost = 0;
		for (const TWeakObjectPtr<AActor>& Actor : L->Actors)
		{
			const UHoamatVehicleSound* Sound = Actor.IsValid() ? Actor->FindComponentByClass<UHoamatVehicleSound>() : nullptr;
			if (!TestNotNull(TEXT("vehicle has its sound"), Sound) || Sound->GetDetail() == 0) { continue; }
			++Heard;
			for (const UHoamatSynthComponent* One : Sound->GetParts()) { Cost += CostOf(*One->Link); }
		}
		AddInfo(FString::Printf(TEXT("%d of %d vehicles are heard, their engines cost %.1f %% of a core together"), Heard, L->Actors.Num(), Cost));
		int32 Active = 0;
		for (TObjectIterator<UHoamatSynthComponent> It; It; ++It) { Active += It->GetWorld() == &W && It->IsActive(); }
		AddInfo(FString::Printf(TEXT("%d sources at once, the mixer has %d"), Active, W.GetAudioDeviceRaw()->GetMaxChannels()));
		TestTrue(TEXT("enough sources in the mixer"), Active <= W.GetAudioDeviceRaw()->GetMaxChannels());
		TestEqual(TEXT("as many vehicles as the limit"), Heard, FHoamatSoundData::Get().MaxVehicles);
		TestTrue(TEXT("loud"), Db(Measure(X).Rms) > -30);
		W.GetSubsystem<UHoamatSoundSubsystem>()->EndLasting(TEXT("TestFire"));
	} });

	L->Scenes.Add({ TEXT("night"), 20, [](UWorld& W)
	{
		FHoamatSoundConditions Night;
		Night.Time = FDateTime(2026, 8, 12, 2, 59, 56);
		Night.Celsius = 21;
		Night.Wind = FVector(1.5, 0, 0);
		W.GetSubsystem<UHoamatSoundSubsystem>()->SetConditions(Night);
	}, [this](UWorld& W, const TArray<float>& X, int32 C, int32 R)
	{
		TestTrue(TEXT("crickets and bells are heard"), Db(Measure(X).Rms) > -60);
		TestTrue(TEXT("tree crickets"), W.GetSubsystem<UHoamatSoundSubsystem>()->Describe().Contains(TEXT("TreeCricket")));
		TestTrue(TEXT("bells"), !W.GetSubsystem<UHoamatSoundSubsystem>()->Describe().Contains(TEXT("bells 0")));
	} });

	ADD_LATENT_AUTOMATION_COMMAND(FHoamatSoundLiveCommand(Live));
	return true;
}

#endif
