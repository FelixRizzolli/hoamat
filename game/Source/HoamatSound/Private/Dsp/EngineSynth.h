#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	constexpr int32_t MaxCylinders = 12;

	/** One engine as data. Angles in degrees of crank rotation, times in milliseconds. */
	struct FEngineParams
	{
		float CycleDeg = 720;                    // 360 for a two-stroke
		float Firing[MaxCylinders] = { 0, 180, 360, 540 }; // ignition angles, rising
		float Cylinders = 4;
		float Bank[MaxCylinders] = {};           // 0 or 1: which exhaust pipe
		float HeaderMs[MaxCylinders] = {};       // extra travel time of each header
		float IdleRpm = 900, MaxRpm = 6000;
		float Diesel = 0;                        // 1: always a full charge of air
		float Spread = 0.05f;                    // lasting difference between the cylinders
		float JitterIdle = 0.12f, JitterLoad = 0.04f; // change from stroke to stroke
		float MissIdle = 0;                      // part of strokes that do not fire at idle
		float Hunt = 0.01f;                      // slow wandering of the idle speed

		float BlowMs = 1.1f;                     // first burst when the exhaust valve opens
		float Push = 0.35f;                      // slower flow while the piston pushes
		float FlowNoise = 0.25f;
		float PipeMs[2] = { 17, 17 };            // there and back in the pipe
		float PipeReturn = 0.5f;
		float BankGain[2] = { 1, 1 };
		float SilencerHz = 420, Open = 0.08f;    // Open: part that passes the silencer unchanged
		float RingHz[3] = { 90, 180, 300 }, RingQ[3] = { 2, 2, 2 }, RingGain[3] = {};
		float RadiateHz = 500;
		float Drive = 1;
		float Crackle = 0;                       // pops with a closed throttle
		float ExhaustLevel = 1;

		float Intake = 0.5f, IntakeHz[2] = { 180, 420 }, IntakeQ = 2, IntakeNoise = 0.3f;
		float Valve = 0.1f, ValveHz[3] = { 1800, 3300, 5600 };
		float Knock = 0, KnockHz[3] = { 900, 1700, 2900 }, KnockMs = 1.2f;
		float Fan = 0, FanBlades = 14, FanRatio = 1.6f; // air cooling blower
		float Gear = 0, GearTeeth[2] = { 23, 31 };      // whine, teeth on the output shaft
		float Turbo = 0, TurboHz = 2400, TurboLag = 0.6f, Whoosh = 0.3f, BlowOff = 0;
		float Starter = 0.4f, StarterHz = 520;
		float EngineLevel = 1;

		float Norm = 1;                          // makes full load at top speed equally strong for all
	};

	static const FParam EngineParamTable[] = {
		HOAMAT_PARAM(FEngineParams, "cycle", CycleDeg), HOAMAT_PARAM(FEngineParams, "firing", Firing), HOAMAT_PARAM(FEngineParams, "cylinders", Cylinders),
		HOAMAT_PARAM(FEngineParams, "bank", Bank), HOAMAT_PARAM(FEngineParams, "headerMs", HeaderMs), HOAMAT_PARAM(FEngineParams, "idleRpm", IdleRpm),
		HOAMAT_PARAM(FEngineParams, "maxRpm", MaxRpm), HOAMAT_PARAM(FEngineParams, "diesel", Diesel), HOAMAT_PARAM(FEngineParams, "spread", Spread),
		HOAMAT_PARAM(FEngineParams, "jitterIdle", JitterIdle), HOAMAT_PARAM(FEngineParams, "jitterLoad", JitterLoad), HOAMAT_PARAM(FEngineParams, "missIdle", MissIdle),
		HOAMAT_PARAM(FEngineParams, "hunt", Hunt), HOAMAT_PARAM(FEngineParams, "blowMs", BlowMs), HOAMAT_PARAM(FEngineParams, "push", Push),
		HOAMAT_PARAM(FEngineParams, "flowNoise", FlowNoise), HOAMAT_PARAM(FEngineParams, "pipeMs", PipeMs), HOAMAT_PARAM(FEngineParams, "pipeReturn", PipeReturn),
		HOAMAT_PARAM(FEngineParams, "bankGain", BankGain), HOAMAT_PARAM(FEngineParams, "silencerHz", SilencerHz), HOAMAT_PARAM(FEngineParams, "open", Open),
		HOAMAT_PARAM(FEngineParams, "ringHz", RingHz), HOAMAT_PARAM(FEngineParams, "ringQ", RingQ), HOAMAT_PARAM(FEngineParams, "ringGain", RingGain),
		HOAMAT_PARAM(FEngineParams, "radiateHz", RadiateHz), HOAMAT_PARAM(FEngineParams, "drive", Drive), HOAMAT_PARAM(FEngineParams, "crackle", Crackle),
		HOAMAT_PARAM(FEngineParams, "exhaustLevel", ExhaustLevel), HOAMAT_PARAM(FEngineParams, "intake", Intake), HOAMAT_PARAM(FEngineParams, "intakeHz", IntakeHz),
		HOAMAT_PARAM(FEngineParams, "intakeQ", IntakeQ), HOAMAT_PARAM(FEngineParams, "intakeNoise", IntakeNoise), HOAMAT_PARAM(FEngineParams, "valve", Valve),
		HOAMAT_PARAM(FEngineParams, "valveHz", ValveHz), HOAMAT_PARAM(FEngineParams, "knock", Knock), HOAMAT_PARAM(FEngineParams, "knockHz", KnockHz),
		HOAMAT_PARAM(FEngineParams, "knockMs", KnockMs), HOAMAT_PARAM(FEngineParams, "fan", Fan), HOAMAT_PARAM(FEngineParams, "fanBlades", FanBlades),
		HOAMAT_PARAM(FEngineParams, "fanRatio", FanRatio), HOAMAT_PARAM(FEngineParams, "gear", Gear), HOAMAT_PARAM(FEngineParams, "gearTeeth", GearTeeth),
		HOAMAT_PARAM(FEngineParams, "turbo", Turbo), HOAMAT_PARAM(FEngineParams, "turboHz", TurboHz), HOAMAT_PARAM(FEngineParams, "turboLag", TurboLag),
		HOAMAT_PARAM(FEngineParams, "whoosh", Whoosh), HOAMAT_PARAM(FEngineParams, "blowOff", BlowOff), HOAMAT_PARAM(FEngineParams, "starter", Starter),
		HOAMAT_PARAM(FEngineParams, "starterHz", StarterHz), HOAMAT_PARAM(FEngineParams, "engineLevel", EngineLevel), HOAMAT_PARAM(FEngineParams, "norm", Norm),
	};

	/** What the vehicle tells its engine sound, any number of times per second */
	struct FEngineInput
	{
		float Rpm = 0;
		float Load = 0;      // 0..1, how much fuel is burnt
		float ShaftRpm = 0;  // behind the gearbox, for the gear whine
		float Running = 1;   // 0: ignition off, the engine only turns
		float Starter = 0;   // 1: the starter motor turns the engine
		float Damage = 0;    // 0..1: misses, knocking bearing, steam
	};

	class FEngineSynth
	{
	public:
		FEngineSynth(const FEngineParams& InParams, float InRate, uint32_t Seed)
			: P(InParams), Rate(InRate), Random(Seed)
		{
			Num = static_cast<int32_t>(Clamp(P.Cylinders, 1, MaxCylinders));
			for (int32_t k = 0; k < Num; ++k) { Strength[k] = 1 + P.Spread * Random.Normal(); }
			for (int32_t b = 0; b < 2; ++b)
			{
				Banks[b].Blow.Shape(P.BlowMs * 0.00018f, P.BlowMs * 0.001f, Rate);
				Banks[b].Pipe.Resize(static_cast<size_t>(Rate * 0.06f));
				Banks[b].Wall.Lowpass(2200, Rate);
				Banks[b].Silencer[0].Lowpass(P.SilencerHz, 0.75f, Rate);
				Banks[b].Silencer[1].Lowpass(P.SilencerHz * 2.2f, 0.7f, Rate);
			}
			bTwoBanks = false;
			for (int32_t k = 0; k < Num; ++k) { bTwoBanks |= P.Bank[k] > 0.5f; }
			for (int32_t i = 0; i < 3; ++i)
			{
				Ring[i].Bandpass(P.RingHz[i], P.RingQ[i], Rate);
				ValveRing[i].Tune(P.ValveHz[i], 0.0012f, Rate);
				KnockRing[i].Tune(P.KnockHz[i], 0.0035f / (1 + 0.4f * static_cast<float>(i)), Rate);
			}
			Radiate.Lowpass(P.RadiateHz, Rate);
			FlowTone.Bandpass(1100, 0.5f, Rate);
			IntakeRing[0].Bandpass(P.IntakeHz[0], P.IntakeQ, Rate);
			IntakeRing[1].Bandpass(P.IntakeHz[1], P.IntakeQ, Rate);
			IntakeHiss.Bandpass(1600, 0.6f, Rate);
			ValveHit.Shape(0.00004f, 0.0005f, Rate);
			KnockHit.Shape(0.00005f, P.KnockMs * 0.001f, Rate);
			BearingRing.Tune(230, 0.012f, Rate);
			FanAir.Bandpass(900, 0.6f, Rate);
			Air.Bandpass(P.TurboHz * 1.3f, 1.2f, Rate);
			Steam.Highpass(2500, 0.7f, Rate);
			Rpm.Time(0.03f, Rate);
			Load.Time(0.025f, Rate);
			Shaft.Time(0.03f, Rate);
			Block();
		}

		void Set(const FEngineInput& Input)
		{
			const float NewLoad = Clamp(Input.Load, 0, 1);
			if (P.BlowOff > 0 && NewLoad < 0.15f && Load.Target > 0.5f && Spool > 0.4f) { Release = Spool; }
			Rpm.Target = Clamp(Input.Rpm, 0, P.MaxRpm * 1.25f);
			Load.Target = NewLoad;
			Shaft.Target = std::max(Input.ShaftRpm, 0.f);
			bRunning = Input.Running > 0.5f;
			bStarter = Input.Starter > 0.5f;
			Damage = Clamp(Input.Damage, 0, 1);
		}

		/** Exhaust and engine bay are separate, because they sit in different places. Either may be null. */
		void Render(float* Exhaust, float* Engine, int32_t Count)
		{
			for (int32_t i = 0; i < Count; ++i)
			{
				if (--BlockLeft <= 0) { Block(); }
				Turn();
				RunEvents();
				if (Exhaust) { Exhaust[i] = RunExhaust(); }
				if (Engine) { Engine[i] = RunEngine(); }
			}
		}

	private:
		enum class EEvent : uint8_t { Blow, Intake, Valve, Knock };
		struct FEvent { float Left; float Strength; EEvent Kind; uint8_t Bank; };
		struct FBank
		{
			FPulse Blow, Push;
			FDelay Pipe;
			FOnePole Wall;
			FBiquad Silencer[2];
		};

		/** Slowly changing values, every 32 samples */
		void Block()
		{
			BlockLeft = 32;
			const float Turns = std::max(Rpm.Value, 60.f) / 60;
			const float Stroke = 0.5f / Turns;
			for (FBank& Bank : Banks) { Bank.Push.Shape(Stroke * 0.12f, Stroke * 0.30f, Rate); }
			IntakeFlow.Shape(Stroke * 0.15f, Stroke * 0.32f, Rate);
			Wander += 0.02f * (Random.Normal() - Wander * 0.3f);
			const float Idle = 1 - Step01(Rpm.Value, P.IdleRpm * 1.15f, P.IdleRpm * 1.9f);
			IdlePart = Idle * (1 - Load.Value * 0.7f);
			Speed = (1 + P.Hunt * Wander * IdlePart * 4) / (60 * Rate) * 360 / P.CycleDeg;
			Overrun = Load.Value < 0.08f ? Step01(Rpm.Value, P.IdleRpm * 1.4f, P.IdleRpm * 2.2f) : 0;
			High = Clamp(Rpm.Value / P.MaxRpm, 0, 1.2f);
			const float SpoolTo = bRunning ? Clamp((0.12f + 0.95f * Load.Value) * std::sqrt(High) * 1.15f, 0, 1.1f) : 0;
			const float Lag = SpoolTo > Spool ? P.TurboLag : P.TurboLag * 1.4f;
			Spool += (SpoolTo - Spool) * (1 - std::exp(-32 / (Rate * std::max(Lag, 0.02f))));
			Release *= std::exp(-32 / (Rate * 0.16f));
			if (P.Turbo > 0) { Air.Bandpass(P.TurboHz * (0.5f + 0.9f * Spool), 1.1f, Rate); }
			if (P.Fan > 0) { FanAir.Bandpass(500 + 1500 * High, 0.6f, Rate); }
			// air per stroke: a diesel is never throttled, a petrol engine is
			Charge = P.Diesel > 0.5f ? 0.42f + 0.58f * Load.Value : 0.17f + 0.83f * Load.Value;
			if (!bRunning) { Charge = 0.05f; }
			Burn = bRunning ? 1.f : 0.f;
		}

		void Turn()
		{
			const float Now = Rpm.Run();
			Load.Run();
			Shaft.Run();
			const float Before = Phase;
			Phase += Now * Speed;
			CrankPhase += Now / (60 * Rate);
			if (CrankPhase >= 1)
			{
				CrankPhase -= 1;
				if (Damage > 0.35f) { BearingHit += (Damage - 0.3f) * (0.6f + 0.5f * Random.Unit()) * (0.4f + High); }
			}
			while (Next < Num && P.Firing[Next] / P.CycleDeg <= Phase)
			{
				const float Late = (Phase - P.Firing[Next] / P.CycleDeg) / std::max(Phase - Before, 1e-9f);
				Fire(Next, Clamp(Late, 0, 1), Now);
				++Next;
			}
			if (Phase >= 1) { Phase -= 1; Next = 0; }
		}

		void Fire(int32_t Cylinder, float Late, float Now)
		{
			const float PerDegree = Rate / std::max(Now * 6, 60.f);
			const bool bTwoStroke = P.CycleDeg < 500;
			const float Jitter = Mix(P.JitterLoad, P.JitterIdle, IdlePart);
			float Force = std::max(Strength[Cylinder] * (1 + Jitter * Random.Normal()), 0.f);
			bool bMiss = Random.Unit() < P.MissIdle * std::max(IdlePart, Overrun);
			if (Damage > 0.15f) { bMiss |= Cylinder == 0 ? Random.Unit() < Damage * 1.3f : Random.Unit() < Damage * 0.15f; }
			if (bMiss) { Force *= 0.12f; }
			float Out = Charge * Force * (1 - 0.45f * Overrun);
			if (Overrun > 0.3f && P.Crackle > 0 && Random.Unit() < P.Crackle * 0.35f * High * High * 2) { Out += Random.Between(0.35f, 1.1f) * P.Crackle; }
			const uint8_t Bank = P.Bank[Cylinder] > 0.5f ? 1 : 0;
			const float Header = P.HeaderMs[Cylinder] * 0.001f * Rate;
			Add(EEvent::Blow, PerDegree * (bTwoStroke ? 95 : 130) + Header - Late, Out, Bank);
			Add(EEvent::Intake, PerDegree * (bTwoStroke ? 190 : 385) - Late, Charge * (0.9f + 0.2f * Random.Unit()), Bank);
			if (!bTwoStroke && P.Valve > 0)
			{
				Add(EEvent::Valve, PerDegree * 215 - Late, Random.Between(0.7f, 1.1f), Bank);
				Add(EEvent::Valve, PerDegree * 580 - Late, Random.Between(0.7f, 1.1f), Bank);
			}
			if (P.Knock > 0 && Burn > 0 && !bMiss) { Add(EEvent::Knock, PerDegree * 6 - Late, Force * (1 + 0.25f * Random.Normal()) * (0.75f + 0.25f * Load.Value), Bank); }
		}

		void Add(EEvent Kind, float Delay, float Force, uint8_t Bank)
		{
			if (EventNum < MaxEvents) { Events[EventNum++] = { std::max(Delay, 0.f), Force, Kind, Bank }; }
		}

		void RunEvents()
		{
			for (int32_t i = 0; i < EventNum;)
			{
				FEvent& Event = Events[i];
				Event.Left -= 1;
				if (Event.Left > 0) { ++i; continue; }
				switch (Event.Kind)
				{
				case EEvent::Blow:
					Banks[Event.Bank].Blow.Hit(Event.Strength);
					Banks[Event.Bank].Push.Hit(Event.Strength * P.Push);
					break;
				case EEvent::Intake: IntakeFlow.Hit(Event.Strength); break;
				case EEvent::Valve: ValveHit.Hit(Event.Strength); break;
				case EEvent::Knock: KnockHit.Hit(Event.Strength); break;
				}
				Event = Events[--EventNum];
			}
		}

		float RunExhaust()
		{
			float Sum = 0;
			const float Hiss = FlowTone.Run(Random.Noise()) * P.FlowNoise * (0.35f + High);
			for (int32_t b = 0; b < (bTwoBanks ? 2 : 1); ++b)
			{
				FBank& Bank = Banks[b];
				const float Flow = Bank.Blow.Run() + Bank.Push.Run();
				// the open end sends the wave back upside down
				const float Back = Bank.Wall.Low(Bank.Pipe.Read(P.PipeMs[b] * 0.001f * Rate));
				const float Wave = Flow + Flow * Hiss * 3 - P.PipeReturn * Back;
				Bank.Pipe.Write(Wave);
				Sum += P.BankGain[b] * (Bank.Silencer[1].Run(Bank.Silencer[0].Run(Wave)) + P.Open * Wave);
			}
			float Tone = Sum;
			for (int32_t i = 0; i < 3; ++i) { if (P.RingGain[i] != 0) { Tone += P.RingGain[i] * Ring[i].Run(Sum); } }
			const float X = Radiate.High(Tone) * P.ExhaustLevel * P.Norm * 2;
			return P.Drive > 1.01f ? std::tanh(X * P.Drive) / P.Drive : X;
		}

		float RunEngine()
		{
			float Sum = 0;
			const float White = Random.Noise();
			const float Suck = IntakeFlow.Run();
			if (P.Intake > 0)
			{
				const float Breath = Suck * (1 + 2 * P.IntakeNoise * IntakeHiss.Run(White) * (0.5f + High));
				Sum += P.Intake * (IntakeRing[0].Run(Breath) + 0.7f * IntakeRing[1].Run(Breath) + 0.12f * P.IntakeNoise * (Breath - Suck));
			}
			if (P.Valve > 0)
			{
				const float X = 0.4f * ValveHit.Run() * White * P.Valve * (0.25f + High);
				Sum += ValveRing[0].Run(X) + 0.8f * ValveRing[1].Run(X) + 0.5f * ValveRing[2].Run(X);
			}
			if (P.Knock > 0)
			{
				const float X = KnockHit.Run() * (0.35f + 0.65f * White) * P.Knock * 0.26f;
				Sum += KnockRing[0].Run(X) + 0.7f * KnockRing[1].Run(X) + 0.45f * KnockRing[2].Run(X);
			}
			if (P.Fan > 0)
			{
				FanPhase += Rpm.Value * P.FanRatio * P.FanBlades / (60 * Rate);
				if (FanPhase >= 1) { FanPhase -= 1; }
				const float Strong = High * High;
				Sum += P.Fan * Strong * (0.25f * std::sin(2 * Pi * FanPhase) + 1.1f * FanAir.Run(White));
			}
			if (P.Gear > 0 && Shaft.Value > 5)
			{
				for (int32_t i = 0; i < 2; ++i)
				{
					GearPhase[i] += Shaft.Value * P.GearTeeth[i] / (60 * Rate);
					if (GearPhase[i] >= 1) { GearPhase[i] -= std::floor(GearPhase[i]); }
					const float Hz = Shaft.Value * P.GearTeeth[i] / 60;
					const float Fade = Step01(Hz, 60, 400) * (1 - Step01(Hz, 3500, 7000));
					const float W = std::sin(2 * Pi * GearPhase[i]);
					Sum += P.Gear * Fade * (0.05f + 0.12f * Load.Value) * (W + 0.35f * W * std::fabs(W));
				}
			}
			if (P.Turbo > 0)
			{
				TurboPhase += P.TurboHz * (0.35f + 0.9f * Spool) / Rate;
				if (TurboPhase >= 1) { TurboPhase -= 1; }
				const float Blown = Air.Run(White);
				Sum += P.Turbo * Spool * Spool * (0.10f * std::sin(2 * Pi * TurboPhase) + P.Whoosh * Blown);
				Sum += P.BlowOff * Release * 1.6f * Blown;
			}
			if (bStarter)
			{
				StarterPhase += P.StarterHz * (0.8f + 0.2f * std::sin(2 * Pi * Phase * static_cast<float>(Num))) / Rate;
				if (StarterPhase >= 1) { StarterPhase -= 1; }
				Sum += P.Starter * 0.35f * (StarterPhase - 0.5f + 0.25f * White);
			}
			if (Damage > 0)
			{
				const float Hit = BearingHit;
				BearingHit = 0;
				Sum += 0.9f * BearingRing.Run(Hit);
				if (Damage > 0.6f) { Sum += (Damage - 0.6f) * 0.35f * Steam.Run(White); }
			}
			return Sum * P.EngineLevel * P.Norm;
		}

		static constexpr int32_t MaxEvents = 96;
		FEngineParams P;
		float Rate;
		FRandom Random;
		int32_t Num = 1, Next = 0, EventNum = 0, BlockLeft = 0;
		bool bTwoBanks = false, bRunning = true, bStarter = false;
		float Strength[MaxCylinders] = {};
		FEvent Events[MaxEvents];
		FBank Banks[2];
		FGlide Rpm, Load, Shaft;
		float Phase = 0, CrankPhase = 0, Speed = 0, Wander = 0, IdlePart = 0, Overrun = 0, High = 0, Charge = 0, Burn = 1;
		float Spool = 0, Release = 0, Damage = 0, BearingHit = 0;
		float FanPhase = 0, TurboPhase = 0, StarterPhase = 0, GearPhase[2] = {};
		FPulse IntakeFlow, ValveHit, KnockHit;
		FBiquad Ring[3], FlowTone, IntakeRing[2], IntakeHiss, FanAir, Air, Steam;
		FRing ValveRing[3], KnockRing[3], BearingRing;
		FOnePole Radiate;
	};
}
