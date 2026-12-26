#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	constexpr int32_t MaxModes = 12;
	constexpr int32_t MaxCries = 8;

	/** One short sound: something is struck, rings, breaks and falls. Used for steps, doors, crashes, bells. */
	struct FShotParams
	{
		float Hz[MaxModes] = {}, Ms[MaxModes] = {}, Gain[MaxModes] = {}; // what rings after the hit
		float Detune = 0.03f;                        // no two hits are equal
		float NoiseHz = 1000, NoiseQ = 0.6f, NoiseMs = 20, NoiseGain = 0.5f, AttackMs = 0.4f;
		float Hits = 1, HitGapMs = 60, HitFade = 0.6f; // a door closes with two or three hits
		float BoomHz = 60, BoomMs = 0, BoomGain = 0;   // falling low tone of heavy things and explosions
		float Bits = 0, BitSeconds = 0.6f, BitHz[2] = { 2500, 9000 }, BitMs = 12, BitGain = 0.2f, BitDelayMs = 40; // glass, stones, splinters
		float CrunchMs = 0, CrunchGain = 0, CrunchHz = 1200; // folding metal, breaking wood
		// the voice of an animal: a tone with a pitch curve goes through three formants
		float Cries = 0, CryMs = 400, CryGapMs = 100;  // so many syllables, their length and the pauses
		float CryLong[MaxCries] = {}, CryStep[MaxCries] = {}; // length and pitch of each syllable as a factor, 0: like the first
		float CryHz[5] = {};                         // pitch along one syllable
		float CryFormants[3] = {}, CryQ = 5;
		float CryRough = 0.1f, CryBreath = 0.1f;     // hoarse 0..1, air instead of tone 0..1
		float CryPure = 0;                           // 1: whistle, as of small birds
		float CryShake[2] = {};                      // bleating: per second, depth 0..1
		float CryAttackMs = 30, CryGain = 1;
		float Bright = 0.5f;                         // hard hits sound brighter
		float Level = 1;
	};

	static const FParam ShotParamTable[] = {
		HOAMAT_PARAM(FShotParams, "hz", Hz), HOAMAT_PARAM(FShotParams, "ms", Ms), HOAMAT_PARAM(FShotParams, "gain", Gain),
		HOAMAT_PARAM(FShotParams, "detune", Detune), HOAMAT_PARAM(FShotParams, "noiseHz", NoiseHz), HOAMAT_PARAM(FShotParams, "noiseQ", NoiseQ),
		HOAMAT_PARAM(FShotParams, "noiseMs", NoiseMs), HOAMAT_PARAM(FShotParams, "noiseGain", NoiseGain), HOAMAT_PARAM(FShotParams, "attackMs", AttackMs),
		HOAMAT_PARAM(FShotParams, "hits", Hits), HOAMAT_PARAM(FShotParams, "hitGapMs", HitGapMs), HOAMAT_PARAM(FShotParams, "hitFade", HitFade),
		HOAMAT_PARAM(FShotParams, "boomHz", BoomHz), HOAMAT_PARAM(FShotParams, "boomMs", BoomMs), HOAMAT_PARAM(FShotParams, "boomGain", BoomGain),
		HOAMAT_PARAM(FShotParams, "bits", Bits), HOAMAT_PARAM(FShotParams, "bitSeconds", BitSeconds), HOAMAT_PARAM(FShotParams, "bitHz", BitHz),
		HOAMAT_PARAM(FShotParams, "bitMs", BitMs), HOAMAT_PARAM(FShotParams, "bitGain", BitGain), HOAMAT_PARAM(FShotParams, "bitDelayMs", BitDelayMs),
		HOAMAT_PARAM(FShotParams, "crunchMs", CrunchMs), HOAMAT_PARAM(FShotParams, "crunchGain", CrunchGain), HOAMAT_PARAM(FShotParams, "crunchHz", CrunchHz),
		HOAMAT_PARAM(FShotParams, "cries", Cries), HOAMAT_PARAM(FShotParams, "cryMs", CryMs), HOAMAT_PARAM(FShotParams, "cryGapMs", CryGapMs),
		HOAMAT_PARAM(FShotParams, "cryLong", CryLong), HOAMAT_PARAM(FShotParams, "cryStep", CryStep), HOAMAT_PARAM(FShotParams, "cryHz", CryHz),
		HOAMAT_PARAM(FShotParams, "cryFormants", CryFormants), HOAMAT_PARAM(FShotParams, "cryQ", CryQ), HOAMAT_PARAM(FShotParams, "cryRough", CryRough),
		HOAMAT_PARAM(FShotParams, "cryBreath", CryBreath), HOAMAT_PARAM(FShotParams, "cryPure", CryPure), HOAMAT_PARAM(FShotParams, "cryShake", CryShake),
		HOAMAT_PARAM(FShotParams, "cryAttackMs", CryAttackMs), HOAMAT_PARAM(FShotParams, "cryGain", CryGain),
		HOAMAT_PARAM(FShotParams, "bright", Bright), HOAMAT_PARAM(FShotParams, "level", Level),
	};

	class FShotSynth
	{
	public:
		/** Strength 0..1 */
		FShotSynth(const FShotParams& InParams, float Strength, float InRate, uint32_t Seed)
			: P(InParams), Rate(InRate), Random(Seed)
		{
			Force = Clamp(Strength, 0.02f, 1);
			Loud = P.Level * std::pow(Force, 1.3f);
			const float Tint = Mix(1, 0.55f + 0.75f * Force, P.Bright);
			float Longest = std::max(P.NoiseMs * 5, P.CrunchMs * 1.4f);
			for (int32_t i = 0; i < MaxModes; ++i)
			{
				if (P.Hz[i] <= 0 || P.Gain[i] == 0) { continue; }
				Rings[Num].Tune(P.Hz[i] * (1 + P.Detune * Random.Noise()), P.Ms[i] * 0.001f, Rate);
				// weak hits leave the high modes silent
				RingGain[Num] = P.Gain[i] * (P.Hz[i] > 800 ? std::pow(Tint, 1 + P.Hz[i] / 3000) : 1.f) * Random.Between(1 - P.Detune * 4, 1 + P.Detune * 4);
				Longest = std::max(Longest, P.Ms[i] * 7);
				++Num;
			}
			Body.Bandpass(P.NoiseHz * Tint * Random.Between(0.92f, 1.08f), P.NoiseQ, Rate);
			Burst.Shape(P.AttackMs * 0.001f, P.NoiseMs * 0.001f, Rate);
			Crunch.Bandpass(P.CrunchHz * Tint, 0.7f, Rate);
			BoomKeep = Decay(std::max(P.BoomMs, 1.f) * 0.001f, Rate);
			BoomFall = Decay(std::max(P.BoomMs, 1.f) * 0.0006f, Rate);
			if (P.BoomGain > 0) { Longest = std::max(Longest, P.BoomMs * 6); }
			HitsLeft = std::max(static_cast<int32_t>(P.Hits), 1);
			BitsLeft = static_cast<int32_t>(P.Bits * (0.3f + 0.7f * Force));
			BitChance = P.Bits > 0 ? static_cast<float>(BitsLeft) / (P.BitSeconds * 0.38f * Rate) : 0;
			BitFade = Decay(P.BitSeconds * 0.4f, Rate);
			BitWait = P.BitDelayMs * 0.001f * Rate;
			CrunchLeft = P.CrunchMs * 0.001f * (0.5f + 0.5f * Force) * Rate;
			CrunchAll = std::max(CrunchLeft, 1.f);
			if (P.Cries > 0)
			{
				for (int32_t i = 0; i < 3; ++i) { Formant[i].Bandpass(P.CryFormants[i], P.CryQ, Rate); }
				CriesLeft = static_cast<int32_t>(P.Cries);
				// every animal has its own voice, and a frightened one is higher
				CryTone = (1 + P.Detune * Random.Noise()) * (0.95f + 0.1f * Force);
				float All = 0;
				for (int32_t i = 0; i < CriesLeft; ++i) { All += 1.15f * P.CryMs * Of(P.CryLong, i) + 1.3f * P.CryGapMs; }
				Longest = std::max(Longest, All + 60);
			}
			Length = (Longest * 0.001f + (P.Hits - 1) * P.HitGapMs * 0.0013f + (P.Bits > 0 ? P.BitSeconds * 1.6f + P.BitMs * 0.007f : 0)) * Rate + 256;
		}

		bool IsDone() const { return Time >= Length; }
		float Seconds() const { return Length / Rate; }

		float Run()
		{
			if (IsDone()) { return 0; }
			Time += 1;
			const float White = Random.Noise();
			float Kick = 0;
			if (HitsLeft > 0 && --Wait <= 0)
			{
				Kick = Now;
				Burst.Hit(Now);
				BoomLevel += Now * P.BoomGain;
				BoomRise = 1;
				Now *= P.HitFade * Random.Between(0.85f, 1.15f);
				Wait = P.HitGapMs * 0.001f * Rate * Random.Between(0.85f, 1.2f);
				--HitsLeft;
			}
			float Sum = P.NoiseGain * 1.6f * Body.Run(White * Burst.Run());
			float Excite = Kick;
			if (CrunchLeft > 0)
			{
				// folding: many small breaks one after the other, getting rarer
				CrunchLeft -= 1;
				const float Rest = CrunchLeft / CrunchAll;
				if (Random.Unit() < 420 * (0.25f + Rest) / Rate) { CrunchEnv += Random.Between(0.2f, 1) * (0.3f + 0.7f * Rest); }
				CrunchEnv *= 1 - 160 / Rate;
				Sum += P.CrunchGain * 1.6f * Crunch.Run(White) * CrunchEnv;
				Excite += 0.12f * P.CrunchGain * CrunchEnv * White;
			}
			for (int32_t i = 0; i < Num; ++i) { Sum += RingGain[i] * Rings[i].Run(Excite); }
			if (P.Cries > 0) { Sum += P.CryGain * Cry(White); }
			if (BoomLevel > 0.0002f)
			{
				BoomPhase += P.BoomHz * (0.55f + 1.6f * BoomRise) / Rate;
				BoomPhase -= std::floor(BoomPhase);
				BoomRise *= BoomFall;
				BoomLevel *= BoomKeep;
				Sum += BoomLevel * std::sin(2 * Pi * BoomPhase);
			}
			if (BitsLeft > 0)
			{
				if (BitWait > 0) { BitWait -= 1; }
				else
				{
					BitChance *= BitFade;
					BitWeight *= BitFade;
					if (Random.Unit() < BitChance)
					{
						--BitsLeft;
						FRing& Bit = BitRing[NextBit];
						Bit.Tune(Random.BetweenLog(P.BitHz[0], P.BitHz[1]), P.BitMs * 0.001f * Random.Between(0.4f, 1.7f), Rate);
						const float U = Random.Unit();
						BitHit[NextBit] = P.BitGain * (0.15f + 0.85f * U * U) * (0.35f + 0.65f * BitWeight);
						NextBit = (NextBit + 1) % MaxBits;
					}
				}
			}
			if (P.Bits > 0)
			{
				for (int32_t i = 0; i < MaxBits; ++i) { Sum += BitRing[i].Run(BitHit[i]); BitHit[i] = 0; }
			}
			// no click at the very end
			return Loud * Sum * Clamp((Length - Time) / 200, 0, 1);
		}

	private:
		static constexpr int32_t MaxBits = 10;

		static float Of(const float (&List)[MaxCries], int32_t Index)
		{
			const float Value = List[Index % MaxCries];
			return Value > 0 ? Value : (List[0] > 0 ? List[0] : 1);
		}

		float Cry(float White)
		{
			float Source = 0;
			if (CryPause > 0) { CryPause -= 1; }
			else if (CriesLeft > 0)
			{
				if (CryAt == 0)
				{
					CryAll = P.CryMs * 0.001f * Of(P.CryLong, CryIndex) * Random.Between(0.88f, 1.12f) * Rate;
					CryPitch = CryTone * Of(P.CryStep, CryIndex) * (1 + 0.5f * P.Detune * Random.Noise());
				}
				CryAt += 1;
				const float Part = Clamp(CryAt / CryAll, 0, 1);
				const float Place = Part * 4;
				const int32_t From = std::min(static_cast<int32_t>(Place), 3);
				const float Shake = P.CryShake[1] * std::sin(2 * Pi * P.CryShake[0] * CryAt / Rate);
				const float Hz = Mix(P.CryHz[From], P.CryHz[From + 1], Place - From) * CryPitch * (1 + 0.06f * Shake) * CryJitter;
				const float Add = Clamp(Hz / Rate, 0, 0.45f);
				CryPhase += Add;
				if (CryPhase >= 1)
				{
					// a hoarse voice: no two swings are equal
					CryPhase -= 1;
					CryJitter = 1 + 0.09f * P.CryRough * Random.Noise();
					CrySwing = 1 - 0.75f * P.CryRough * Random.Unit();
				}
				// a saw without its corners, so that it does not alias
				float Tone = 2 * CryPhase - 1;
				if (CryPhase < Add) { const float T = CryPhase / Add; Tone -= T + T - T * T - 1; }
				else if (CryPhase > 1 - Add) { const float T = (CryPhase - 1) / Add; Tone -= T * T + T + T + 1; }
				Tone = Mix(Tone, std::sin(2 * Pi * CryPhase), P.CryPure) * CrySwing;
				const float Rise = std::max(P.CryAttackMs * 0.001f * Rate, 1.f);
				const float Fall = std::max(0.22f * CryAll, 0.012f * Rate);
				const float Height = Step01(CryAt, 0, Rise) * Step01(CryAll - CryAt, 0, Fall) * (1 - 0.5f * P.CryShake[1] + 0.5f * Shake);
				Source = Height * Mix(Tone, White * 1.4f, P.CryBreath);
				if (CryAt >= CryAll)
				{
					--CriesLeft;
					++CryIndex;
					CryAt = 0;
					CryPause = P.CryGapMs * 0.001f * Random.Between(0.8f, 1.2f) * Rate;
				}
			}
			const float Mouth = 1.5f * Formant[0].Run(Source) + 1.1f * Formant[1].Run(Source) + 0.7f * Formant[2].Run(Source);
			return Mix(Mouth + 0.12f * Source, Source, P.CryPure * 0.8f);
		}

		FShotParams P;
		float Rate;
		FRandom Random;
		float Force = 1, Loud = 1, Length = 0, Time = 0;
		int32_t Num = 0, HitsLeft = 1, BitsLeft = 0, NextBit = 0;
		float Now = 1, Wait = 0;
		FRing Rings[MaxModes];
		float RingGain[MaxModes] = {};
		FBiquad Body, Crunch;
		FPulse Burst;
		float BoomLevel = 0, BoomRise = 0, BoomPhase = 0, BoomKeep = 0, BoomFall = 0;
		float CrunchLeft = 0, CrunchAll = 1, CrunchEnv = 0;
		float BitChance = 0, BitFade = 0, BitWait = 0, BitWeight = 1;
		FRing BitRing[MaxBits];
		float BitHit[MaxBits] = {};
		FBiquad Formant[3];
		int32_t CriesLeft = 0, CryIndex = 0;
		float CryTone = 1, CryPitch = 1, CryAt = 0, CryAll = 1, CryPause = 0, CryPhase = 0, CryJitter = 1, CrySwing = 1;
	};
}
