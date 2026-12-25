#include "HoamatVoice.h"

#include "HAL/PlatformTime.h"
#include "HoamatSynthComponent.h"

using namespace HoamatDsp;

namespace
{
	/** How loud the parts are beside the engine, whose full load is about 0.18 */
	constexpr float TyreGain = 0.6f, WindGain = 0.45f, BodyGain = 0.9f, ExhaustInsideGain = 0.7f;
}

UHoamatSynthComponent::UHoamatSynthComponent(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	NumChannels = 1;
	PreferredBufferLength = 512;
	bAllowSpatialization = true;
	bOverrideAttenuation = true;
	// only the direction: strength, delay and loss of high tones come from the generator
	AttenuationOverrides.bAttenuate = false;
	AttenuationOverrides.bSpatialize = true;
	AttenuationOverrides.bAttenuateWithLPF = false;
	AttenuationOverrides.bEnableOcclusion = false;
	AttenuationOverrides.bEnableReverbSend = false;
	// close to the head a sound comes from all around instead of jumping from ear to ear
	AttenuationOverrides.NonSpatializedRadiusStart = 300;
	AttenuationOverrides.NonSpatializedRadiusEnd = 60;
	bAlwaysPlay = true;
}

ISoundGeneratorPtr UHoamatSynthComponent::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	return MakeVoice ? ISoundGeneratorPtr(MakeVoice(InParams.SampleRate)) : ISoundGeneratorPtr(MakeShared<FSoundGeneratorNull, ESPMode::ThreadSafe>());
}

FHoamatVoice::FHoamatVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, int32 InChannels, float GainSeconds)
	: Link(MoveTemp(InLink)), Rate(InRate), Channels(InChannels)
{
	Gain.Time(GainSeconds, Rate);
}

int32 FHoamatVoice::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	const uint64 Start = FPlatformTime::Cycles64();
	if (Link->Control.IsDirty() || bFirst)
	{
		Link->Control.SwapReadBuffers();
		const FHoamatControl& Control = Link->Control.Read();
		Gain.Target = Control.Gain;
		// short sounds and vehicles start at once, animals and wind fade in
		if (bFirst && Gain.K > 0.0004f) { Gain.Jump(Control.Gain); }
		Take(Control);
		bFirst = false;
	}
	const int32 Frames = NumSamples / Channels;
	Make(OutAudio, Frames);
	for (int32 i = 0; i < Frames; ++i)
	{
		const float Now = Gain.Run();
		for (int32 c = 0; c < Channels; ++c) { OutAudio[i * Channels + c] = SoftClip(OutAudio[i * Channels + c] * Now); }
	}
	Link->Cycles += FPlatformTime::Cycles64() - Start;
	Link->Frames += Frames;
	return NumSamples;
}

void FHoamatShotBank::Run(FHoamatVoiceLink& Link, float Rate)
{
	Counter = &Link.ShotsAlive;
	FHoamatShotStart Start;
	while (Link.Shots.Dequeue(Start))
	{
		int32 Free = INDEX_NONE;
		for (int32 i = 0; i < Num && Free == INDEX_NONE; ++i) { if (!Slots[i].IsSet()) { Free = i; } }
		if (Free == INDEX_NONE)
		{
			// all busy: the oldest has to go
			Free = Oldest;
			Oldest = (Oldest + 1) % Num;
			--Alive;
			--*Counter;
		}
		Slots[Free].Emplace(Start.Params, Start.Strength, Rate, Start.Seed);
		++Alive;
	}
}

float FHoamatShotBank::Next()
{
	float Sum = 0;
	if (Alive == 0) { return Sum; }
	for (TOptional<FShotSynth>& Slot : Slots)
	{
		if (!Slot.IsSet()) { continue; }
		Sum += Slot->Run();
		if (Slot->IsDone())
		{
			Slot.Reset();
			--Alive;
			--*Counter;
		}
	}
	return Sum;
}

FHoamatVehicleVoice::FHoamatVehicleVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const FHoamatVehicleSoundData& Data, EHoamatParts InParts, uint32 Seed)
	: FHoamatVoice(MoveTemp(InLink), InRate, 1, 0.04f)
	, Parts(InParts)
	, EngineGain(FromDb(Data.Loudness - 82))
	, Closed(Data.Closed)
	, Space(InRate, Data.Cabin)
{
	if (EnumHasAnyFlags(Parts, EHoamatParts::Exhaust | EHoamatParts::Engine)) { Engine = MakeUnique<FEngineSynth>(Data.Engine, InRate, Seed); }
	if (EnumHasAnyFlags(Parts, EHoamatParts::Tyres | EHoamatParts::Wind)) { Road = MakeUnique<FRoadSynth>(Data.Tyre, FHoamatSoundData::Get().Surfaces.FindRef(TEXT("Asphalt")).Params, InRate, Seed + 7); }
	for (TArray<float>* Buffer : { &A, &B, &C, &D }) { Buffer->SetNumZeroed(4096); }
}

void FHoamatVehicleVoice::Take(const FHoamatControl& Control)
{
	if (Engine) { Engine->Set(Control.Engine); }
	if (Road) { Road->Set(Control.Road); Road->SetSurface(Control.Surface); }
	Space.Set(Control.Space);
	Inside = Control.Space.Inside;
}

void FHoamatVehicleVoice::Make(float* Out, int32 Frames)
{
	Bank.Run(*Link, Rate);
	const bool bExhaust = EnumHasAnyFlags(Parts, EHoamatParts::Exhaust);
	const bool bEngine = EnumHasAnyFlags(Parts, EHoamatParts::Engine);
	const bool bTyres = EnumHasAnyFlags(Parts, EHoamatParts::Tyres);
	const bool bWind = EnumHasAnyFlags(Parts, EHoamatParts::Wind);
	// the wind rushes at the body itself, so the cabin helps less against it
	const float Rush = WindGain * (1 + 0.6f * Inside * Closed);
	const float Pipe = FMath::Lerp(1.f, ExhaustInsideGain, Inside);
	for (int32 Done = 0; Done < Frames;)
	{
		const int32 Part = FMath::Min(Frames - Done, A.Num());
		if (Engine) { Engine->Render(bExhaust ? A.GetData() : nullptr, bEngine ? B.GetData() : nullptr, Part); }
		if (Road) { Road->Render(bTyres ? C.GetData() : nullptr, bWind ? D.GetData() : nullptr, Part); }
		for (int32 i = 0; i < Part; ++i)
		{
			const float Dry = EngineGain * (A[i] * Pipe + B[i]) + TyreGain * C[i] + Rush * D[i] + BodyGain * Bank.Next();
			Out[Done + i] = Space.Run(Dry);
		}
		Done += Part;
	}
}

FHoamatShotVoice::FHoamatShotVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, float Metres)
	: FHoamatVoice(MoveTemp(InLink), InRate, 1, 0.01f), Space(InRate, FCabin(), Metres)
{
}

void FHoamatShotVoice::Make(float* Out, int32 Frames)
{
	Bank.Run(*Link, Rate);
	for (int32 i = 0; i < Frames; ++i) { Out[i] = Space.Run(Bank.Next()); }
}

FHoamatToneVoice::FHoamatToneVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const FToneParams& Params, const FCabin& Cabin, float Metres, uint32 Seed)
	: FHoamatVoice(MoveTemp(InLink), InRate, 1, 0.05f), Tone(Params, InRate, Seed), Space(InRate, Cabin, Metres), Tail((Metres / SoundSpeed + 0.5f) * InRate)
{
}

void FHoamatToneVoice::Take(const FHoamatControl& Control)
{
	Tone.Hold(Control.bHold);
	Space.Set(Control.Space);
}

void FHoamatToneVoice::Make(float* Out, int32 Frames)
{
	for (int32 i = 0; i < Frames; ++i) { Out[i] = Space.Run(Tone.Run()); }
	// the last sound is still on its way
	Tail = Tone.IsDone() ? Tail - Frames : FMath::Max(Tail, Rate * 0.5f);
	if (Tail < 0) { Link->bDone = true; }
}

FHoamatCallVoice::FHoamatCallVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const FCallParams& Params, uint32 Seed)
	: FHoamatVoice(MoveTemp(InLink), InRate, 2, 1.2f), Calls(Params, InRate, Seed)
{
}

void FHoamatCallVoice::Make(float* Out, int32 Frames)
{
	for (int32 i = 0; i < Frames; ++i) { Calls.Run(Out[2 * i], Out[2 * i + 1]); }
}

FHoamatBedVoice::FHoamatBedVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const FBedParams& Params, int32 InChannels, uint32 Seed)
	: FHoamatVoice(MoveTemp(InLink), InRate, InChannels, InChannels == 2 ? 1.2f : 0.25f), Bed(Params, InRate, Seed), Space(InRate, FCabin(), 250)
{
}

void FHoamatBedVoice::Take(const FHoamatControl& Control)
{
	Bed.SetWind(Control.Wind);
	Bed.SetStrength(Control.Strength);
	Space.Set(Control.Space);
}

void FHoamatBedVoice::Make(float* Out, int32 Frames)
{
	for (int32 i = 0; i < Frames; ++i)
	{
		float Left, Right;
		Bed.Run(Left, Right);
		if (Channels == 2) { Out[2 * i] = Left; Out[2 * i + 1] = Right; }
		else { Out[i] = Space.Run(0.7f * (Left + Right)); }
	}
}

FHoamatRadioVoice::FHoamatRadioVoice(TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> InLink, float InRate, const FSpeakerParams& Speaker, const FCabin& Cabin)
	: FHoamatVoice(InLink, InRate, 2, 0.06f)
	, Radio(InLink)
	, Speakers{ FSpeaker(Speaker, InRate, 11), FSpeaker(Speaker, InRate, 12) }
	, Space{ FSpace(InRate, Cabin, 120), FSpace(InRate, Cabin, 120) }
{
	Fade.Time(0.02f, Rate);
	Fade.Jump(1);
}

void FHoamatRadioVoice::Take(const FHoamatControl& Control)
{
	for (int32 i = 0; i < 2; ++i)
	{
		Speakers[i].SetReception(Control.Reception);
		Space[i].Set(Control.Space);
	}
}

void FHoamatRadioVoice::Make(float* Out, int32 Frames)
{
	TUniquePtr<FMusicSynth> Newest;
	while (Radio->Pieces.Dequeue(Newest)) { Coming = MoveTemp(Newest); Fade.Target = 0; }
	for (int32 i = 0; i < Frames; ++i)
	{
		const float Level = Fade.Run();
		if (Coming && Level < 0.01f) { Piece = MoveTemp(Coming); Fade.Target = 1; }
		float Side[2] = {};
		if (Piece) { Piece->Run(Side[0], Side[1]); }
		for (int32 c = 0; c < 2; ++c) { Out[2 * i + c] = Space[c].Run(Speakers[c].Run(Side[c] * Level)); }
	}
}
