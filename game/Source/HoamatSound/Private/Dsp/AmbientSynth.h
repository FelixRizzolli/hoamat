#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	/** Animals: several of them around the listener, each repeating phrases of short whistles or chirps */
	struct FCallParams
	{
		// one phrase: up to 8 syllables from one pitch to another
		float From[8] = {}, To[8] = {}, Ms[8] = {}, GapMs[8] = {}, Gain[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
		float Repeat[2] = { 1, 1 };       // how often the syllables come in one phrase, at least and at most
		float Pause[2] = { 1, 4 };        // seconds between phrases
		float Voices = 3;
		float Vary = 0.04f;               // pitch differs from animal to animal
		float Second = 0.1f;              // strength of the octave
		float Rough = 0;                  // 0 whistle .. 1 rasping
		float Tremble = 0, TrembleHz = 40;
		float WarmRate = 0;               // songs get faster by this part per degree above 20
		float Level = 1;
	};

	static const FParam CallParamTable[] = {
		HOAMAT_PARAM(FCallParams, "from", From), HOAMAT_PARAM(FCallParams, "to", To), HOAMAT_PARAM(FCallParams, "ms", Ms),
		HOAMAT_PARAM(FCallParams, "gapMs", GapMs), HOAMAT_PARAM(FCallParams, "gain", Gain), HOAMAT_PARAM(FCallParams, "repeat", Repeat),
		HOAMAT_PARAM(FCallParams, "pause", Pause), HOAMAT_PARAM(FCallParams, "voices", Voices), HOAMAT_PARAM(FCallParams, "vary", Vary),
		HOAMAT_PARAM(FCallParams, "second", Second), HOAMAT_PARAM(FCallParams, "rough", Rough), HOAMAT_PARAM(FCallParams, "tremble", Tremble),
		HOAMAT_PARAM(FCallParams, "trembleHz", TrembleHz), HOAMAT_PARAM(FCallParams, "warmRate", WarmRate), HOAMAT_PARAM(FCallParams, "level", Level),
	};

	/** Water, leaves, rain, fire, distant traffic: bands of noise that swell, and single drops or crackles */
	struct FBedParams
	{
		float LowHz[4] = {}, HighHz[4] = {}, Gain[4] = {};
		float Swell[4] = {}, SwellHz[4] = { 0.3f, 0.3f, 0.3f, 0.3f };
		float Grains = 0, GrainHz[2] = { 800, 3000 }, GrainMs = 10, GrainGain = 0.1f, GrainRise = 0; // per second; bubbles rise in pitch
		float WindGain = 0;               // how much the strength follows the wind (0: not at all)
		float Level = 1;
	};

	static const FParam BedParamTable[] = {
		HOAMAT_PARAM(FBedParams, "lowHz", LowHz), HOAMAT_PARAM(FBedParams, "highHz", HighHz), HOAMAT_PARAM(FBedParams, "gain", Gain),
		HOAMAT_PARAM(FBedParams, "swell", Swell), HOAMAT_PARAM(FBedParams, "swellHz", SwellHz), HOAMAT_PARAM(FBedParams, "grains", Grains),
		HOAMAT_PARAM(FBedParams, "grainHz", GrainHz), HOAMAT_PARAM(FBedParams, "grainMs", GrainMs), HOAMAT_PARAM(FBedParams, "grainGain", GrainGain),
		HOAMAT_PARAM(FBedParams, "grainRise", GrainRise), HOAMAT_PARAM(FBedParams, "windGain", WindGain), HOAMAT_PARAM(FBedParams, "level", Level),
	};

	class FCallSynth
	{
	public:
		FCallSynth(const FCallParams& InParams, float InRate, uint32_t Seed) : P(InParams), Rate(InRate), Random(Seed)
		{
			Num = static_cast<int32_t>(Clamp(P.Voices, 1, MaxVoices));
			while (Syllables < 8 && P.Ms[Syllables] > 0) { ++Syllables; }
			for (int32_t i = 0; i < Num; ++i)
			{
				FVoice& Voice = All[i];
				Voice.Pitch = 1 + P.Vary * Random.Noise();
				Voice.Near = i == 0 ? 1.f : Random.Between(0.2f, 0.75f);
				const float Pan = Num == 1 ? 0.5f : Random.Unit();
				Voice.Left = std::cos(Pan * Pi / 2) * Voice.Near;
				Voice.Right = std::sin(Pan * Pi / 2) * Voice.Near;
				Voice.Wait = Random.Between(0.05f, P.Pause[1] * 0.8f) * Rate;
			}
		}
		void SetTemperature(float Celsius) { Tempo = Clamp(1 + P.WarmRate * (Celsius - 20), 0.35f, 1.8f); }

		void Run(float& Left, float& Right)
		{
			Left = Right = 0;
			if (Syllables == 0) { return; }
			for (int32_t i = 0; i < Num; ++i)
			{
				FVoice& V = All[i];
				if (V.Wait > 0) { V.Wait -= 1; continue; }
				if (V.RoundsLeft == 0) { V.RoundsLeft = static_cast<int32_t>(Random.Between(P.Repeat[0], P.Repeat[1]) + 0.5f); V.At = 0; V.Time = 0; }
				const float Length = P.Ms[V.At] * 0.001f * Rate / Tempo;
				const float Part = V.Time / Length;
				if (Part >= 1)
				{
					V.Time = 0;
					V.Wait = P.GapMs[V.At] * 0.001f * Rate / Tempo * Random.Between(0.94f, 1.06f);
					if (++V.At >= Syllables)
					{
						V.At = 0;
						if (--V.RoundsLeft <= 0) { V.RoundsLeft = 0; V.Wait += Random.Between(P.Pause[0], P.Pause[1]) * Rate / Tempo; }
					}
					continue;
				}
				V.Time += 1;
				float Hz = Mix(P.From[V.At], P.To[V.At], Part) * V.Pitch;
				if (P.Rough > 0) { V.Rasp += 0.2f * (Random.Noise() - V.Rasp); Hz *= 1 + P.Rough * 1.2f * V.Rasp; }
				V.Phase += Hz / Rate;
				V.Phase -= std::floor(V.Phase);
				float Env = std::sin(Pi * Part);
				Env = std::sqrt(Env);
				if (Part < 0.1f || Part > 0.9f) { Env *= Step01(std::min(Part, 1 - Part), 0, 0.1f); }
				if (P.Tremble > 0) { V.Shake += P.TrembleHz * Tempo / Rate; V.Shake -= std::floor(V.Shake); Env *= 1 - P.Tremble * (0.5f + 0.5f * std::sin(2 * Pi * V.Shake)); }
				const float A = 2 * Pi * V.Phase;
				const float Y = P.Level * P.Gain[V.At] * Env * (std::sin(A) + P.Second * std::sin(2 * A));
				Left += Y * V.Left;
				Right += Y * V.Right;
			}
		}

	private:
		static constexpr int32_t MaxVoices = 10;
		struct FVoice { float Pitch = 1, Near = 1, Left = 0, Right = 0, Wait = 0, Time = 0, Phase = 0, Shake = 0, Rasp = 0; int32_t At = 0, RoundsLeft = 0; };
		FCallParams P;
		float Rate, Tempo = 1;
		FRandom Random;
		FVoice All[MaxVoices];
		int32_t Num = 1, Syllables = 0;
	};

	class FBedSynth
	{
	public:
		FBedSynth(const FBedParams& InParams, float InRate, uint32_t Seed) : P(InParams), Rate(InRate), Random(Seed)
		{
			for (int32_t b = 0; b < 4; ++b)
			{
				bUsed[b] = P.Gain[b] != 0 && P.HighHz[b] > 0;
				if (!bUsed[b]) { continue; }
				for (int32_t c = 0; c < 2; ++c)
				{
					High[b][c].Highpass(std::max(P.LowHz[b], 10.f), 0.6f, Rate);
					Low[b][c].Lowpass(P.HighHz[b], 0.6f, Rate);
				}
				SwellNoise[b].Lowpass(P.SwellHz[b], Rate / 64);
				// equal loudness per band whatever its width
				Even[b] = std::sqrt(Rate * 0.5f / std::max(P.HighHz[b] - P.LowHz[b], 20.f));
				// a slow lowpass of noise is weak; bring it back to about 1
				SwellUp[b] = 1 / std::sqrt(std::max(SwellNoise[b].K / (2 - SwellNoise[b].K) / 3, 1e-9f));
			}
			WindStrength.Time(0.8f, Rate / 64);
			WindStrength.Jump(1);
			Strength.Time(0.4f, Rate / 64);
			Strength.Jump(1);
		}
		/** Wind in m/s; 4 m/s leaves the level as in the data */
		void SetWind(float Metres) { WindStrength.Target = Mix(1, Clamp(std::pow(Metres / 4, 1.5f), 0.03f, 5), P.WindGain); }
		/** Such as heavy or light rain */
		void SetStrength(float To) { Strength.Target = Clamp(To, 0, 2); }

		void Run(float& Left, float& Right)
		{
			if (--BlockLeft <= 0)
			{
				BlockLeft = 64;
				WindStrength.Run();
				Strength.Run();
				for (int32_t b = 0; b < 4; ++b)
				{
					if (bUsed[b]) { Goal[b] = P.Gain[b] * std::max(1 + P.Swell[b] * SwellUp[b] * SwellNoise[b].Low(Random.Noise()), 0.05f); }
				}
			}
			Left = Right = 0;
			for (int32_t b = 0; b < 4; ++b)
			{
				if (!bUsed[b]) { continue; }
				Now[b] += 0.002f * (Goal[b] - Now[b]);
				Left += Now[b] * Even[b] * Low[b][0].Run(High[b][0].Run(Random.Noise()));
				Right += Now[b] * Even[b] * Low[b][1].Run(High[b][1].Run(Random.Noise()));
			}
			if (P.Grains > 0)
			{
				if (Random.Unit() < P.Grains * WindStrength.Value * Strength.Value / Rate)
				{
					FGrain& G = All[Next];
					Next = (Next + 1) % MaxGrains;
					const float U = Random.Unit();
					G.Hz = Random.BetweenLog(P.GrainHz[0], P.GrainHz[1]);
					G.Level = P.GrainGain * (0.1f + 0.9f * U * U * U);
					G.Keep = Decay(P.GrainMs * 0.001f * Random.Between(0.5f, 1.8f), Rate);
					G.Rise = 1 + P.GrainRise / Rate;
					G.Attack = 0;
					G.Phase = 0;
					G.Pan = Random.Unit();
				}
				for (FGrain& G : All)
				{
					if (G.Level < 0.0001f) { continue; }
					G.Phase += G.Hz / Rate;
					G.Phase -= std::floor(G.Phase);
					G.Hz *= G.Rise;
					G.Level *= G.Keep;
					G.Attack += 0.05f * (1 - G.Attack);
					const float Y = G.Level * G.Attack * std::sin(2 * Pi * G.Phase);
					Left += Y * (1 - G.Pan);
					Right += Y * G.Pan;
				}
			}
			const float Gain = P.Level * WindStrength.Value * Strength.Value;
			Left *= Gain;
			Right *= Gain;
		}

	private:
		static constexpr int32_t MaxGrains = 24;
		struct FGrain { float Hz = 0, Level = 0, Keep = 0, Rise = 1, Phase = 0, Pan = 0.5f, Attack = 0; };
		FBedParams P;
		float Rate;
		FRandom Random;
		FBiquad High[4][2], Low[4][2];
		FOnePole SwellNoise[4];
		float Even[4] = {}, SwellUp[4] = {}, Now[4] = {}, Goal[4] = {};
		bool bUsed[4] = {};
		FGlide WindStrength, Strength;
		FGrain All[MaxGrains];
		int32_t Next = 0, BlockLeft = 0;
	};
}
