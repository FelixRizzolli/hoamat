#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	constexpr int32_t MaxNotes = 12;

	/** Horns and sirens: notes one after the other, in a loop while the sound is held */
	struct FToneParams
	{
		float Hz[MaxNotes] = { 420 }, Ms[MaxNotes] = {}; // 0 Hz is a pause; Ms 0 holds the note
		float Harmonics[10] = { 1, 0.6f, 0.4f, 0.25f, 0.15f };
		float Second = 0;                 // a second horn sounds together with the first: ratio of its pitch
		float GlideMs = 4, FadeMs = 8;
		float SpinUp = 0, SpinDown = 0;   // seconds; a motor siren changes pitch and strength together
		float RingHz = 1800, RingGain = 0.3f, Rough = 0.02f;
		float Repeats = 0;                // 0: until it is released
		float Level = 1;
	};

	static const FParam ToneParamTable[] = {
		HOAMAT_PARAM(FToneParams, "hz", Hz), HOAMAT_PARAM(FToneParams, "ms", Ms), HOAMAT_PARAM(FToneParams, "harmonics", Harmonics),
		HOAMAT_PARAM(FToneParams, "second", Second), HOAMAT_PARAM(FToneParams, "glideMs", GlideMs), HOAMAT_PARAM(FToneParams, "fadeMs", FadeMs),
		HOAMAT_PARAM(FToneParams, "spinUp", SpinUp), HOAMAT_PARAM(FToneParams, "spinDown", SpinDown), HOAMAT_PARAM(FToneParams, "ringHz", RingHz),
		HOAMAT_PARAM(FToneParams, "ringGain", RingGain), HOAMAT_PARAM(FToneParams, "rough", Rough), HOAMAT_PARAM(FToneParams, "repeats", Repeats),
		HOAMAT_PARAM(FToneParams, "level", Level),
	};

	class FToneSynth
	{
	public:
		FToneSynth(const FToneParams& InParams, float InRate, uint32_t Seed) : P(InParams), Rate(InRate), Random(Seed)
		{
			Level.Time(P.FadeMs * 0.001f, Rate);
			Pitch.Time(P.GlideMs * 0.001f, Rate);
			Pitch.Jump(P.Hz[0]);
			Ring.Bandpass(P.RingHz, 1.2f, Rate);
			for (int32_t i = 0; i < MaxNotes; ++i) { if (P.Hz[i] > 0 || P.Ms[i] > 0) { Num = i + 1; } }
			for (float H : P.Harmonics) { Sum += std::fabs(H); }
			Sum = std::max(Sum, 0.01f);
		}

		void Hold(bool bOn) { bHeld = bOn; if (bOn && bOver) { bOver = false; Note = 0; Time = 0; Round = 0; } }
		bool IsDone() const { return (!bHeld || bOver) && Level.Value < 0.0004f && Spin < 0.02f; }

		float Run()
		{
			const float NoteHz = P.Hz[Note];
			const bool bSound = bHeld && !bOver && NoteHz > 0;
			if (bHeld && !bOver && P.Ms[Note] > 0)
			{
				Time += 1000 / Rate;
				if (Time >= P.Ms[Note])
				{
					Time -= P.Ms[Note];
					if (++Note >= Num) { Note = 0; if (P.Repeats > 0 && ++Round >= static_cast<int32_t>(P.Repeats)) { bOver = true; } }
				}
			}
			float Strong, Hz;
			if (P.SpinUp > 0)
			{
				// a rotor needs time; it is quiet and low while slow
				const float Aim = bSound ? 1.f : 0.f;
				Spin += (Aim - Spin) / (Rate * (bSound ? P.SpinUp : P.SpinDown));
				if (bSound) { Pitch.Target = NoteHz; }
				Hz = Pitch.Run() * Spin;
				Strong = Spin * Spin * Spin;
				Level.Value = Strong;
			}
			else
			{
				if (bSound) { Pitch.Target = NoteHz; }
				Level.Target = bSound ? 1.f : 0.f;
				Strong = Level.Run();
				Hz = Pitch.Run();
			}
			if (Strong < 0.0002f) { return 0; }
			const float White = Random.Noise();
			float Y = Voice(Phase[0], Hz, White);
			if (P.Second > 0) { Y = 0.55f * (Y + Voice(Phase[1], Hz * P.Second, White)); }
			Y += P.RingGain * 3 * Ring.Run(Y);
			return P.Level * Strong * Y;
		}

	private:
		float Voice(float& At, float Hz, float White)
		{
			At += Hz * (1 + P.Rough * White) / Rate;
			At -= std::floor(At);
			float Y = 0;
			for (int32_t k = 0; k < 10; ++k)
			{
				if (P.Harmonics[k] != 0 && Hz * static_cast<float>(k + 1) < Rate * 0.42f) { Y += P.Harmonics[k] * std::sin(2 * Pi * At * static_cast<float>(k + 1)); }
			}
			return Y / Sum;
		}

		FToneParams P;
		float Rate;
		FRandom Random;
		FGlide Level, Pitch;
		FBiquad Ring;
		float Phase[2] = { 0, 0.31f }, Time = 0, Spin = 0, Sum = 0;
		int32_t Note = 0, Num = 1, Round = 0;
		bool bHeld = true, bOver = false;
	};
}
