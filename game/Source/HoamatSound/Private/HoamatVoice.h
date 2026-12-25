#pragma once

#include "Containers/SpscQueue.h"
#include "Containers/TripleBuffer.h"
#include "CoreMinimal.h"
#include "HoamatSoundData.h"
#include "Sound/SoundGenerator.h"
#include <atomic>

/** Everything the game may change while a sound plays. The newest one wins. */
struct FHoamatControl
{
	HoamatDsp::FSpaceInput Space;
	float Gain = 0;
	HoamatDsp::FEngineInput Engine;
	HoamatDsp::FRoadInput Road;
	HoamatDsp::FSurfaceParams Surface;
	/** Sirens and horns: sound is held */
	bool bHold = true;
	/** Animals: temperature; beds: wind in m/s and strength */
	float Celsius = 20, Wind = 2, Strength = 1;
	/** Radio: 1 clear, 0 only noise */
	float Reception = 1;
};

struct FHoamatShotStart
{
	HoamatDsp::FShotParams Params;
	float Strength = 0.7f;
	uint32 Seed = 1;
};

/** Between the game thread and the sound threads */
struct FHoamatVoiceLink
{
	TTripleBuffer<FHoamatControl> Control;
	TSpscQueue<FHoamatShotStart> Shots;
	/** Shots that have been sent and are not over yet */
	std::atomic<int32> ShotsAlive{ 0 };
	/** Held tones: over by themselves */
	std::atomic<bool> bDone{ false };
	/** Cost: processor time and sound time made */
	std::atomic<uint64> Cycles{ 0 }, Frames{ 0 };

	void Send(const FHoamatControl& To) { Control.WriteAndSwap(To); }
};

enum class EHoamatParts : uint8
{
	Exhaust = 1,
	Engine = 2,
	Tyres = 4,
	Wind = 8,
	Body = 16,
	All = 31
};
ENUM_CLASS_FLAGS(EHoamatParts)

/** Turns the synth core into an Unreal sound generator */
class FHoamatVoice : public ISoundGenerator
{
public:
	FHoamatVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, int32 InChannels, float GainSeconds);

	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;
	virtual int32 GetDesiredNumSamplesToRenderPerCallback() const override { return 512 * Channels; }
	virtual int32 GetNumChannels() const override { return Channels; }

protected:
	virtual void Take(const FHoamatControl& Control) = 0;
	/** Without gain, that comes afterwards */
	virtual void Make(float* Out, int32 Frames) = 0;

	TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link;
	float Rate;
	int32 Channels;

private:
	HoamatDsp::FGlide Gain;
	bool bFirst = true;
};

/** Several short sounds at the same time */
class FHoamatShotBank
{
public:
	void Run(FHoamatVoiceLink& Link, float Rate);
	bool IsQuiet() const { return Alive == 0; }
	float Next();

private:
	static constexpr int32 Num = 10;
	TOptional<HoamatDsp::FShotSynth> Slots[Num];
	int32 Alive = 0, Oldest = 0;
	std::atomic<int32>* Counter = nullptr;
};

class FHoamatVehicleVoice : public FHoamatVoice
{
public:
	FHoamatVehicleVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const FHoamatVehicleSoundData& Data, EHoamatParts InParts, uint32 Seed);

protected:
	virtual void Take(const FHoamatControl& Control) override;
	virtual void Make(float* Out, int32 Frames) override;

private:
	EHoamatParts Parts;
	float EngineGain, Closed, Inside = 0;
	TUniquePtr<HoamatDsp::FEngineSynth> Engine;
	TUniquePtr<HoamatDsp::FRoadSynth> Road;
	HoamatDsp::FSpace Space;
	FHoamatShotBank Bank;
	TArray<float> A, B, C, D;
};

class FHoamatShotVoice : public FHoamatVoice
{
public:
	FHoamatShotVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, float Metres);

protected:
	virtual void Take(const FHoamatControl& Control) override { Space.Set(Control.Space); }
	virtual void Make(float* Out, int32 Frames) override;

private:
	HoamatDsp::FSpace Space;
	FHoamatShotBank Bank;
};

class FHoamatToneVoice : public FHoamatVoice
{
public:
	FHoamatToneVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const HoamatDsp::FToneParams& Params, const HoamatDsp::FCabin& Cabin, float Metres, uint32 Seed);

protected:
	virtual void Take(const FHoamatControl& Control) override;
	virtual void Make(float* Out, int32 Frames) override;

private:
	HoamatDsp::FToneSynth Tone;
	HoamatDsp::FSpace Space;
	float Tail;
};

class FHoamatCallVoice : public FHoamatVoice
{
public:
	FHoamatCallVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const HoamatDsp::FCallParams& Params, uint32 Seed);

protected:
	virtual void Take(const FHoamatControl& Control) override { Calls.SetTemperature(Control.Celsius); }
	virtual void Make(float* Out, int32 Frames) override;

private:
	HoamatDsp::FCallSynth Calls;
};

/** Two channels around the listener, or one at a place */
class FHoamatBedVoice : public FHoamatVoice
{
public:
	FHoamatBedVoice(TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> InLink, float InRate, const HoamatDsp::FBedParams& Params, int32 InChannels, uint32 Seed);

protected:
	virtual void Take(const FHoamatControl& Control) override;
	virtual void Make(float* Out, int32 Frames) override;

private:
	HoamatDsp::FBedSynth Bed;
	HoamatDsp::FSpace Space;
};

struct FHoamatRadioLink : FHoamatVoiceLink
{
	/** Made on the game thread, because it needs memory. The newest one replaces the playing one. */
	TSpscQueue<TUniquePtr<HoamatDsp::FMusicSynth>> Pieces;
};

/** Music and noise from the loudspeakers of a vehicle */
class FHoamatRadioVoice : public FHoamatVoice
{
public:
	FHoamatRadioVoice(TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> InLink, float InRate, const HoamatDsp::FSpeakerParams& Speaker, const HoamatDsp::FCabin& Cabin);

protected:
	virtual void Take(const FHoamatControl& Control) override;
	virtual void Make(float* Out, int32 Frames) override;

private:
	TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> Radio;
	TUniquePtr<HoamatDsp::FMusicSynth> Piece, Coming;
	HoamatDsp::FSpeaker Speakers[2];
	HoamatDsp::FSpace Space[2];
	HoamatDsp::FGlide Fade;
};
