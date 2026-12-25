#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	/** How a ground sounds under tyres. Levels at 80 km/h. */
	struct FSurfaceParams
	{
		float Roll = 0.25f, RollHz = 900, RollQ = 0.6f; // tread on the surface
		float Rumble = 0.2f, RumbleHz = 110;            // through the suspension
		float Hiss = 0;                                  // spray, dry leaves
		float Stones = 0, StoneHz[2] = { 1200, 4500 }, StoneMs = 3, StonePerMetre = 0; // single grains thrown and pressed
		float JointMetres = 0, Joint = 0, JointHz = 140; // paving stones, bridge joints
		float Squeal = 1;                                // whether tyres can squeal here
		float Skid = 0.3f, SkidHz = 700;                 // sliding without a squeal
		float WetHiss = 0.5f;                            // extra when wet
	};

	static const FParam SurfaceParamTable[] = {
		HOAMAT_PARAM(FSurfaceParams, "roll", Roll), HOAMAT_PARAM(FSurfaceParams, "rollHz", RollHz), HOAMAT_PARAM(FSurfaceParams, "rollQ", RollQ),
		HOAMAT_PARAM(FSurfaceParams, "rumble", Rumble), HOAMAT_PARAM(FSurfaceParams, "rumbleHz", RumbleHz), HOAMAT_PARAM(FSurfaceParams, "hiss", Hiss),
		HOAMAT_PARAM(FSurfaceParams, "stones", Stones), HOAMAT_PARAM(FSurfaceParams, "stoneHz", StoneHz), HOAMAT_PARAM(FSurfaceParams, "stoneMs", StoneMs),
		HOAMAT_PARAM(FSurfaceParams, "stonePerMetre", StonePerMetre), HOAMAT_PARAM(FSurfaceParams, "jointMetres", JointMetres), HOAMAT_PARAM(FSurfaceParams, "joint", Joint),
		HOAMAT_PARAM(FSurfaceParams, "jointHz", JointHz), HOAMAT_PARAM(FSurfaceParams, "squeal", Squeal), HOAMAT_PARAM(FSurfaceParams, "skid", Skid),
		HOAMAT_PARAM(FSurfaceParams, "skidHz", SkidHz), HOAMAT_PARAM(FSurfaceParams, "wetHiss", WetHiss),
	};

	/** What is special about the running gear of one vehicle */
	struct FTyreParams
	{
		float Level = 1;
		float LugsPerMetre = 0, Lug = 0; // tractor tyres hum
		float Wheelbase = 2.5f;
		float SquealHz = 820;
		float Wind = 1;                  // open vehicles catch more
	};

	static const FParam TyreParamTable[] = {
		HOAMAT_PARAM(FTyreParams, "level", Level), HOAMAT_PARAM(FTyreParams, "lugsPerMetre", LugsPerMetre), HOAMAT_PARAM(FTyreParams, "lug", Lug),
		HOAMAT_PARAM(FTyreParams, "wheelbase", Wheelbase), HOAMAT_PARAM(FTyreParams, "squealHz", SquealHz), HOAMAT_PARAM(FTyreParams, "wind", Wind),
	};

	struct FRoadInput
	{
		float Speed = 0;    // m/s
		float AirSpeed = 0; // m/s against the air, with the wind of the weather
		float Slip = 0;     // m/s of the tyre over the ground
		float Contact = 1;  // part of the wheels on the ground
		float Wet = 0;      // 0..1
		float Flat = 0;     // 0..1 burst tyre
	};

	class FRoadSynth
	{
	public:
		FRoadSynth(const FTyreParams& InTyre, const FSurfaceParams& InSurface, float InRate, uint32_t Seed)
			: T(InTyre), To(InSurface), S(InSurface), Rate(InRate), Random(Seed)
		{
			for (FGlide* Glide : { &Speed, &Air, &Slip, &Contact, &Wet }) { Glide->Time(0.05f, Rate); }
			Spray.Bandpass(4200, 0.45f, Rate);
			Rush.Bandpass(1500, 0.5f, Rate);
			SquealBody.Bandpass(T.SquealHz * 1.6f, 0.5f, Rate);
			SquealNoise.Lowpass(38, Rate);
			GustNoise.Lowpass(0.7f, Rate);
			Thump.Tune(48, 0.05f, Rate);
			JointRing.Tune(140, 0.018f, Rate);
			Block();
		}

		void Set(const FRoadInput& Input)
		{
			Speed.Target = Clamp(std::fabs(Input.Speed), 0, 120);
			Air.Target = Clamp(Input.AirSpeed, 0, 120);
			Slip.Target = Clamp(Input.Slip, 0, 40);
			Contact.Target = Clamp(Input.Contact, 0, 1);
			Wet.Target = Clamp(Input.Wet, 0, 1);
			Flat = Clamp(Input.Flat, 0, 1);
		}
		void SetSurface(const FSurfaceParams& Surface) { To = Surface; }

		/** Tyres and wind are separate: inside the car they are dampened differently. Either may be null. */
		void Render(float* Tyres, float* Wind, int32_t Count)
		{
			for (int32_t i = 0; i < Count; ++i)
			{
				if (--BlockLeft <= 0) { Block(); }
				for (FGlide* Glide : { &Speed, &Air, &Slip, &Contact, &Wet }) { Glide->Run(); }
				const float White = Random.Noise();
				if (Tyres) { Tyres[i] = RunTyres(White); }
				if (Wind) { Wind[i] = RunWind(White); }
			}
		}

	private:
		static constexpr int32_t MaxGrains = 14;
		struct FGrain { FRing Ring; float Left = 0; };

		void Block()
		{
			BlockLeft = 64;
			// glide from one surface to the next: about 60 ms
			const float Part = 1 - std::exp(-64 / (Rate * 0.06f));
			float* const Now = reinterpret_cast<float*>(&S);
			const float* const Goal = reinterpret_cast<const float*>(&To);
			for (size_t i = 0; i < sizeof(FSurfaceParams) / sizeof(float); ++i) { Now[i] += (Goal[i] - Now[i]) * Part; }

			const float V = Speed.Value;
			// tyre noise grows by about 32 dB for ten times the speed, wind by about 55 dB
			RollGain = std::pow(V / 22.2f, 1.6f) * T.Level * Contact.Value;
			RumbleGain = std::pow(V / 22.2f, 1.2f) * T.Level * Contact.Value;
			WetGain = Wet.Value * S.WetHiss * std::pow(V / 22.2f, 1.5f) * Contact.Value;
			Tread.Bandpass(S.RollHz * (0.75f + 0.25f * V / 22.2f), S.RollQ, Rate);
			Deep.Bandpass(S.RumbleHz, 0.8f, Rate);
			SkidTone.Bandpass(S.SkidHz, 0.7f, Rate);
			WindGain = std::pow(Air.Value / 33.f, 2.75f) * T.Wind;
			Rough.Lowpass(180 + Air.Value * 14, 0.6f, Rate);

			const float Hard = S.Squeal * (1 - 0.8f * Wet.Value);
			const float Grip = Step01(Slip.Value, 1.2f, 4.5f) * Step01(V + Slip.Value, 1.5f, 5);
			SquealGain = Hard * Grip * Contact.Value * 0.24f;
			SkidGain = (S.Skid * Step01(Slip.Value, 0.6f, 6) * (1 - 0.7f * SquealGain)) * Contact.Value;
			SquealHz = T.SquealHz * (0.86f + 0.22f * Step01(Slip.Value, 1, 14)) / Rate;
			GrainRate = S.StonePerMetre * (V + 2.5f * Slip.Value) * Contact.Value / Rate;
		}

		float RunTyres(float White)
		{
			float Sum = RollGain * (S.Roll * 2.2f * Tread.Run(White) + S.Hiss * 0.8f * Rush.Run(White));
			Sum += RumbleGain * S.Rumble * 4 * Deep.Run(White);
			if (WetGain > 0.0005f) { Sum += WetGain * 1.3f * Spray.Run(White); }

			const float Step = Speed.Value / Rate;
			if (S.Joint > 0.01f && S.JointMetres > 0.02f)
			{
				// both axles pass every joint
				for (int32_t Axle = 0; Axle < 2; ++Axle)
				{
					JointWay[Axle] += Step * JointJitter[Axle];
					if (JointWay[Axle] >= S.JointMetres)
					{
						JointWay[Axle] -= S.JointMetres;
						JointJitter[Axle] = Random.Between(0.88f, 1.14f);
						JointHit += S.Joint * Contact.Value * Random.Between(0.5f, 1.1f) * Clamp(Speed.Value / 12, 0.1f, 1.3f);
					}
				}
			}
			if (Flat > 0)
			{
				FlatWay += Step;
				if (FlatWay >= 1.9f) { FlatWay -= 1.9f; ThumpHit += Flat * Clamp(Speed.Value / 8, 0, 1.4f); }
			}
			Sum += 0.55f * JointRing.Run(JointHit);
			Sum += 0.8f * Thump.Run(ThumpHit + JointHit * 0.7f);
			JointHit = ThumpHit = 0;

			if (T.Lug > 0)
			{
				LugPhase += Step * T.LugsPerMetre;
				LugPhase -= std::floor(LugPhase);
				const float W = std::sin(2 * Pi * LugPhase);
				Sum += T.Lug * RumbleGain * 0.5f * (W + 0.5f * W * std::fabs(W)) * (0.4f + 0.6f * S.Squeal);
			}

			if (SquealGain > 0.0008f)
			{
				// rubber sticking and slipping: an unsteady tone with sharp teeth, two tyres slightly apart
				const float Shake = SquealNoise.Low(White) * 5;
				float Tone = 0;
				for (int32_t k = 0; k < 2; ++k)
				{
					SquealPhase[k] += SquealHz * (k == 0 ? 1.f : 1.073f) * (1 + 0.10f * Shake);
					SquealPhase[k] -= std::floor(SquealPhase[k]);
					const float A = 2 * Pi * SquealPhase[k];
					Tone += std::sin(A) + 0.45f * std::sin(2 * A + 0.6f) + 0.28f * std::sin(3 * A);
				}
				Sum += SquealGain * (0.5f * Tone * (1 + 0.8f * Shake) + 0.7f * SquealBody.Run(White));
			}
			if (SkidGain > 0.0008f) { Sum += SkidGain * 1.8f * SkidTone.Run(White); }

			if (GrainRate > 0 && S.Stones > 0.01f && Random.Unit() < GrainRate)
			{
				FGrain& Grain = Grains[NextGrain];
				NextGrain = (NextGrain + 1) % MaxGrains;
				Grain.Ring.Tune(Random.BetweenLog(S.StoneHz[0], S.StoneHz[1]), S.StoneMs * 0.001f * Random.Between(0.5f, 1.5f), Rate);
				Grain.Left = S.StoneMs * 0.007f * Rate;
				const float U = Random.Unit();
				GrainHit[NextGrain == 0 ? MaxGrains - 1 : NextGrain - 1] = S.Stones * (0.12f + 0.88f * U * U * U) * Clamp((Speed.Value + Slip.Value) / 9, 0.12f, 1.4f);
			}
			for (int32_t i = 0; i < MaxGrains; ++i)
			{
				if (Grains[i].Left > 0)
				{
					Sum += Grains[i].Ring.Run(GrainHit[i]);
					GrainHit[i] = 0;
					Grains[i].Left -= 1;
				}
			}
			return Sum;
		}

		float RunWind(float White)
		{
			if (WindGain < 0.0003f) { return 0; }
			const float Gust = 1 + 9 * GustNoise.Low(White) * 4;
			return WindGain * Clamp(Gust, 0.5f, 1.7f) * 0.9f * Rough.Run(White);
		}

		FTyreParams T;
		FSurfaceParams To, S;
		float Rate;
		FRandom Random;
		FGlide Speed, Air, Slip, Contact, Wet;
		FBiquad Tread, Deep, Spray, Rush, SkidTone, SquealBody, Rough;
		FOnePole SquealNoise, GustNoise;
		FRing Thump, JointRing;
		FGrain Grains[MaxGrains];
		float GrainHit[MaxGrains] = {};
		int32_t NextGrain = 0, BlockLeft = 0;
		float Flat = 0, RollGain = 0, RumbleGain = 0, WetGain = 0, WindGain = 0, SquealGain = 0, SkidGain = 0, SquealHz = 0, GrainRate = 0;
		float JointWay[2] = { 0, 0.4f }, JointJitter[2] = { 1, 1 }, JointHit = 0, ThumpHit = 0, FlatWay = 0, LugPhase = 0;
		float SquealPhase[2] = {};
	};
}
