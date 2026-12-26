#include "HoamatVehicleSolver.h"

namespace HoamatDrive
{
namespace
{
	constexpr double ToRpm = 30 / UE_DOUBLE_PI;
	constexpr double AirDensity = 1.2;
	/** Damps the tyre spring of a nearly standing wheel, seconds */
	constexpr double TyreDamping = 0.005;
	/** Bump stop, as a multiple of the spring */
	constexpr double StopRate = 9;

	double Smooth(double A, double B, double X)
	{
		const double T = FMath::Clamp((X - A) / (B - A), 0.0, 1.0);
		return T * T * (3 - 2 * T);
	}

	double Mix(double A, double B, double T)
	{
		return A + (B - A) * T;
	}

	double Toward(double From, double To, double Most)
	{
		return From + FMath::Clamp(To - From, -Most, Most);
	}

	/** Friction that takes at most Impulse from a turning part and never turns it round */
	void Drag(double& Omega, double Impulse)
	{
		Omega -= FMath::Clamp(Omega, -Impulse, Impulse);
	}

	/** Force of a tyre between 0 and 1 over its slip, where 1 is the slip with the best grip */
	double TyreCurve(double Slip, double Slide)
	{
		const double Shape = 2 - 2 / UE_DOUBLE_PI * FMath::Asin(FMath::Clamp(Slide, 0.3, 0.97));
		const double Stiffness = FMath::Tan(UE_DOUBLE_PI / (2 * Shape));
		return FMath::Sin(Shape * FMath::Atan(Stiffness * Slip));
	}
}

int32 FSetup::NumWheels() const
{
	int32 Count = 0;
	for (const FAxle& Axle : Axles)
	{
		Count += Axle.NumWheels();
	}
	return Count;
}

void FSolver::Reset()
{
	State = FState();
	State.EngineOmega = Setup.IdleRpm / ToRpm;
}

void FSolver::Roll(double Speed)
{
	State.ForwardSpeed = Speed;
	State.bHolding = FMath::Abs(Speed) < 0.25;
	for (int32 i = 0; i < Setup.NumWheels(); ++i)
	{
		State.Wheels[i].Omega = Speed / Radius(i);
	}
	const double Driven = DrivenRadius();
	if (Speed < 1 || Driven <= 0 || Setup.Gears.Num() == 0)
	{
		return;
	}
	const double Shaft = Speed / Driven;
	int32 Gear = 1;
	while (Setup.Gearbox != EGearbox::Stepless && Gear < Setup.Gears.Num() && Shaft * Setup.Gears[Gear - 1] * ToRpm > 0.75 * Setup.ShiftUpRpm)
	{
		++Gear;
	}
	State.Gear = Gear;
	State.EngineOmega = FMath::Clamp(Shaft * Setup.Gears[Gear - 1], Setup.IdleRpm / ToRpm, Setup.ShiftUpRpm / ToRpm);
}

int32 FSolver::AxleOf(int32 Wheel, bool& bRight) const
{
	int32 First = 0;
	for (int32 i = 0; i < Setup.Axles.Num(); ++i)
	{
		const int32 Count = Setup.Axles[i].NumWheels();
		if (Wheel < First + Count)
		{
			bRight = Wheel > First;
			return i;
		}
		First += Count;
	}
	bRight = false;
	return 0;
}

FVector FSolver::Hub(int32 Wheel) const
{
	bool bRight = false;
	const FAxle& Axle = Setup.Axles[AxleOf(Wheel, bRight)];
	return FVector(Axle.X, bRight ? Axle.HalfTrack : -Axle.HalfTrack, Axle.HubZ);
}

double FSolver::Radius(int32 Wheel) const
{
	bool bRight = false;
	return Setup.Axles[AxleOf(Wheel, bRight)].Radius * Mix(0.82, 1.0, Damage[Wheel].Air);
}

double FSolver::FullTorque(double AtRpm) const
{
	const TArray<FVector2D>& Curve = Setup.Torque;
	if (Curve.Num() == 0)
	{
		return 0;
	}
	if (AtRpm <= Curve[0].X)
	{
		return Curve[0].Y * FMath::Clamp(AtRpm / FMath::Max(double(Curve[0].X), 1.0), 0.3, 1.0);
	}
	for (int32 i = 1; i < Curve.Num(); ++i)
	{
		if (AtRpm <= Curve[i].X)
		{
			return Mix(Curve[i - 1].Y, Curve[i].Y, (AtRpm - Curve[i - 1].X) / FMath::Max(double(Curve[i].X - Curve[i - 1].X), 1.0));
		}
	}
	return Curve[Curve.Num() - 1].Y;
}

double FSolver::WheelBase() const
{
	return Setup.Axles.Num() > 1 ? Setup.Axles[0].X - Setup.Axles[Setup.Axles.Num() - 1].X : 1;
}

double FSolver::RatioOf(int32 Gear) const
{
	if (Gear < 0)
	{
		return -Setup.Reverse;
	}
	return Gear > 0 && Gear <= Setup.Gears.Num() ? Setup.Gears[Gear - 1] : 0;
}

int32 FSolver::LowestGear(double Pedal) const
{
	if (Towed <= 0 || Setup.Gearbox == EGearbox::Stepless || DrivenRadius() <= 0)
	{
		return 1;
	}
	double Most = 0;
	for (const FVector2D& Point : Setup.Torque)
	{
		Most = FMath::Max(Most, double(Point.Y));
	}
	double Hold = 0;
	int32 Wheel = 0;
	for (const FAxle& Axle : Setup.Axles)
	{
		for (int32 w = 0; w < Axle.NumWheels(); ++w, ++Wheel)
		{
			Hold += Axle.DriveShare > 0 ? Axle.Grip * State.Wheels[Wheel].Load : 0;
		}
	}
	const double Uphill = (Setup.Mass + Towed) * Gravity * (FMath::Sin(FMath::Max(State.Pitch, 0.0)) + 0.015);
	int32 Gear = 1;
	const double Start = FullTorque(Mix(Setup.IdleRpm, Setup.LaunchRpm, Pedal));   // while the clutch still slips
	const auto Pull = [&](int32 Which, double Torque) { return Power * Pedal * Torque * RatioOf(Which) * Setup.Efficiency / DrivenRadius(); };
	while (Gear < Setup.Gears.Num() && Pull(Gear, Most) > Hold && Pull(Gear + 1, Start) > 1.15 * Uphill)
	{
		++Gear;
	}
	return Gear;
}

double FSolver::DrivenRadius() const
{
	double Radius = 0;
	for (const FAxle& Axle : Setup.Axles)
	{
		Radius += Axle.DriveShare * Axle.Radius / Axle.DriveRatio;
	}
	return Radius;
}

double FSolver::Share(int32 Axle, const FControls& Controls) const
{
	const int32 Off = Setup.SwitchedAxle;
	if (Controls.bFrontDrive || Setup.Axles.Num() < 2 || !Setup.Axles.IsValidIndex(Off) || Setup.Axles[Off].DriveShare > 0.99)
	{
		return Setup.Axles[Axle].DriveShare;
	}
	return Axle == Off ? 0 : Setup.Axles[Axle].DriveShare / (1 - Setup.Axles[Off].DriveShare);
}

double FSolver::TipLimit() const
{
	double Weight = 0, Width = 0, Height = 0;
	for (const FAxle& Axle : Setup.Axles)
	{
		const double Load = Axle.Load * Axle.NumWheels();
		Weight += Load;
		Width += Load * Axle.HalfTrack;
		Height += Load * (Axle.Radius - Axle.HubZ);
	}
	if (Setup.MaxLean > 0)
	{
		return 10;
	}
	// room for the swing of the springs. A single front wheel does not help to hold the body.
	const double Part = Setup.Axles[0].HalfTrack > 0 ? 0.58 : 0.5;
	return Part * Width / FMath::Max(Height, 0.01 * Weight);
}

double FSolver::SteerLimit(double Speed, double Friction) const
{
	const FAxle& Front = Setup.Axles[0];
	if (Front.MaxSteer <= 0)
	{
		return 0;
	}
	// MaxSteer is the inner wheel, this is the middle of the axle
	const double Base = WheelBase();
	const double Lock = FMath::Atan(Base / (Base / FMath::Tan(Front.MaxSteer) + Front.HalfTrack));
	const double Usable = FMath::Min(Friction, TipLimit());
	// at the limit of grip the front tyres run at their best slip angle, a high vehicle tips long before
	const double Slip = FMath::Atan(Front.PeakAngle) * FMath::Max(1 - 4 * (1 - Usable / FMath::Max(Friction, 0.01)), 0.1);
	const double Needed = FMath::Atan(Base * Usable * Gravity / FMath::Max(Speed * Speed, 0.01)) + Slip;
	return FMath::Min(Lock, Needed);
}

void FSolver::UpdateSteering(const FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double Delta)
{
	const FVector Forward = Body.Rotation.RotateVector(FVector(1, 0, 0));
	const FVector Right = Body.Rotation.RotateVector(FVector(0, 1, 0));
	const double Speed = FMath::Abs(State.ForwardSpeed);
	const FAxle& Front = Setup.Axles[0];
	const int32 Count = Setup.NumWheels();
	double Friction = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		Friction += (Contacts[i].bHit ? Contacts[i].Ground.Grip : 1.0) * Front.Grip * Front.SideGrip / Count;
	}

	const double Lock = SteerLimit(0, Friction);
	double Target = 0;
	if (Controls.bSteerAngle)
	{
		Target = Controls.Steer;
	}
	else if (Setup.MaxLean <= 0)
	{
		Target = Controls.Steer * SteerLimit(Speed, Friction);
		if (State.ForwardSpeed > 5)
		{
			// caster: when the tail slides, the front wheels turn into the slide by themselves
			const FAxle& Rear = Setup.Axles[Setup.Axles.Num() - 1];
			const FVector AtRear = Body.Velocity + FVector::CrossProduct(Body.Spin, Forward * Rear.X);
			const double Drift = FMath::Atan2(double(FVector::DotProduct(AtRear, Right)), State.ForwardSpeed);
			const double Most = 1.2 * FMath::Atan(Rear.PeakAngle);
			Target += 0.7 * (Drift - FMath::Clamp(Drift, -Most, Most));
		}
	}
	if (Setup.MaxLean > 0)
	{
		// the handlebar follows the lean, only at walking speed it steers like a car
		const double Turning = FMath::Atan(WheelBase() * Gravity * FMath::Tan(FMath::Clamp(State.Lean, -1.0, 1.0)) / FMath::Max(Speed * Speed, 1.0));
		const double Direct = Controls.bSteerAngle ? Controls.Steer : Controls.Steer * SteerLimit(Speed, 0.25);
		Target = Mix(Direct, Turning, Smooth(2, 5, Speed));
	}
	Target = FMath::Clamp(Target, -Lock, Lock);
	// hands turn the wheel from the middle to the lock in about half a second
	State.SteerAngle = Toward(State.SteerAngle, Target, FMath::Max(Lock, 0.1) * 2 * Delta);

	const double Base = WheelBase();
	int32 Wheel = 0;
	for (int32 a = 0; a < Setup.Axles.Num(); ++a)
	{
		const FAxle& Axle = Setup.Axles[a];
		double Angle = 0;
		if (a == 0)
		{
			Angle = State.SteerAngle;
		}
		else if (Axle.MaxSteer != 0 && Lock > 0)
		{
			// rear axle steering: against the front wheels when slow, a little with them when fast
			Angle = Axle.MaxSteer * State.SteerAngle / Lock * Mix(1, -0.3, Smooth(8, 25, Speed));
		}
		for (int32 w = 0; w < Axle.NumWheels(); ++w, ++Wheel)
		{
			double Own = Angle;
			if (a == 0 && FMath::Abs(Angle) > 1e-4)
			{
				// Ackermann: the inner wheel turns more
				Own = FMath::Atan(Base / (Base / FMath::Tan(Angle) - (w == 1 ? Axle.HalfTrack : -Axle.HalfTrack)));
			}
			State.Wheels[Wheel].Steer = Own + Damage[Wheel].Toe;
		}
	}
}

void FSolver::UpdateHold(const FControls& Controls)
{
	const double Speed = FMath::Abs(State.ForwardSpeed);
	if (!Controls.bHold)
	{
		State.bHolding = false;
	}
	else if (Controls.Throttle < 0.02)
	{
		State.bHolding = Speed < 0.25 || (State.bHolding && Speed < 1);
	}
	else if (State.bHolding)
	{
		// start on a hill: keep the brake until the clutch carries the vehicle
		const int32 Way = Controls.bAutoShift ? Controls.Direction : (Controls.Gear > 0) - (Controls.Gear < 0);
		const double Uphill = Way * (Setup.Mass + Towed) * Gravity * FMath::Sin(State.Pitch);
		const bool bCarries = Way * State.DriveTorque / FMath::Max(DrivenRadius(), 0.05) > Uphill;
		const bool bByFoot = Setup.Reverse == 0 && Way < 0;
		State.bHolding = Uphill > 0 && !bCarries && !bByFoot && Speed < 0.5;
	}
}

void FSolver::UpdateGear(const FControls& Controls, double Delta)
{
	State.SinceShift += Delta;
	State.SpinGear = FMath::Max(State.SpinGear - Delta, 0.0);
	if (State.ShiftTimer > 0)
	{
		State.ShiftTimer -= Delta;
		if (State.ShiftTimer > 0)
		{
			return;
		}
		State.Gear = State.NextGear;
		State.SinceShift = 0;
	}

	const double Radius = DrivenRadius();
	if (Radius <= 0 || Setup.Gears.Num() == 0)
	{
		State.Gear = 0;
		return;
	}
	int32 Wanted = State.Gear;
	// from the speed over ground, so that a spinning wheel does not shift
	const double ShaftSpeed = State.ForwardSpeed / Radius;
	if (!Controls.bAutoShift)
	{
		Wanted = FMath::Clamp(Controls.Gear, Setup.Reverse > 0 ? -1 : 0, Setup.Gearbox == EGearbox::Stepless ? 1 : Setup.Gears.Num());
	}
	else if (Controls.Direction <= 0)
	{
		Wanted = Controls.Direction < 0 && Setup.Reverse > 0 ? -1 : 0;
	}
	else if (State.Gear <= 0 || Setup.Gearbox == EGearbox::Stepless)
	{
		Wanted = 1;
	}
	else if (Towed > 0 && FMath::Abs(State.ForwardSpeed) < 0.5 && State.Gear < LowestGear(Controls.Throttle))
	{
		Wanted = LowestGear(Controls.Throttle);
	}
	else if (State.SinceShift > 0.4)
	{
		const double Ground = ShaftSpeed * Setup.Gears[State.Gear - 1] * ToRpm;
		const double Push = Smooth(0.1, 0.9, Controls.Throttle);
		const double Up = Mix(Setup.IdleRpm + 0.42 * (Setup.ShiftUpRpm - Setup.IdleRpm), Setup.ShiftUpRpm, Push);
		const double Resistance = (Setup.Mass + Towed) * Gravity * (FMath::Sin(State.Pitch) + 0.015)
			+ 0.5 * AirDensity * Setup.DragArea * State.ForwardSpeed * State.ForwardSpeed;
		// with a trailer it counts how far the pedal is down, else it would shift to and fro on a hill
		const double Pedal = Towed > 0 ? Controls.Throttle : 1;
		const auto Pull = [this, ShaftSpeed, Radius, Pedal](double Ratio)
		{
			return Power * Pedal * FullTorque(ShaftSpeed * Ratio * ToRpm) * Ratio * Setup.Efficiency / Radius;
		};
		const bool bDownhill = Controls.Throttle < 0.05 && State.Pitch < -0.03;
		// nobody stays at the limiter with a spinning wheel: the next gear calms it
		State.LimiterTime = State.EngineOmega * ToRpm > FMath::Max(0.95 * Setup.MaxRpm, 1.35 * Ground) ? State.LimiterTime + Delta : 0;
		if (State.LimiterTime > 1.6 && State.Gear < Setup.Gears.Num() && ShaftSpeed * Setup.Gears[State.Gear] * ToRpm > 1.3 * Setup.IdleRpm
			&& Pull(Setup.Gears[State.Gear]) > 1.3 * Resistance)
		{
			Wanted = State.Gear + 1;
			State.LimiterTime = 0;
			State.SpinGear = 2;
		}
		else if (Ground > Up && State.Gear < Setup.Gears.Num())
		{
			// a gear that cannot carry the vehicle up the hill would only be shifted back. Downhill
			// with closed throttle the engine shall brake.
			if (Pull(Setup.Gears[State.Gear]) > 1.02 * Resistance && !(bDownhill && Ground < 0.85 * Setup.MaxRpm))
			{
				Wanted = State.Gear + 1;
			}
		}
		else if (State.Gear > LowestGear(Controls.Throttle))
		{
			double Down = Mix(Setup.IdleRpm + 0.35 * (Setup.ShiftDownRpm - Setup.IdleRpm), Setup.ShiftDownRpm, Push);
			if (bDownhill || Controls.Brake > 0.3)
			{
				Down = FMath::Max(Down, 0.42 * Setup.MaxRpm);
			}
			const double After = ShaftSpeed * Setup.Gears[State.Gear - 2] * ToRpm;
			// too weak for this hill, or the driver wants all of it
			const bool bWeak = Controls.Throttle > 0.9 && Pull(Setup.Gears[State.Gear - 1]) < Resistance && After < 0.95 * Setup.ShiftUpRpm;
			const bool bKick = Controls.Throttle > 0.95 && After < 0.82 * Setup.ShiftUpRpm;
			if (State.SpinGear <= 0 && ((Ground < Down && After < 0.85 * Setup.ShiftUpRpm) || bWeak || bKick))
			{
				Wanted = State.Gear - 1;
			}
		}
	}
	if (Wanted != State.Gear)
	{
		State.NextGear = Wanted;
		const bool bAtOnce = Setup.Gearbox != EGearbox::Manual || State.Gear == 0 || Wanted == 0 || FMath::Abs(State.ForwardSpeed) < 0.5;
		if (bAtOnce)
		{
			State.Gear = Wanted;
			State.SinceShift = 0;
		}
		else
		{
			State.ShiftTimer = Setup.ShiftTime;
		}
	}
}

void FSolver::Step(FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double Delta)
{
	if (Setup.Axles.Num() == 0 || Setup.NumWheels() > MaxWheels || Contacts.Num() < Setup.NumWheels() || Delta <= 0)
	{
		return;
	}
	const FVector Forward = Body.Rotation.RotateVector(FVector(1, 0, 0));
	const FVector Right = Body.Rotation.RotateVector(FVector(0, 1, 0));
	State.ForwardSpeed = FVector::DotProduct(Body.Velocity, Forward);
	State.Pitch = FMath::Asin(FMath::Clamp(double(Forward.Z), -1.0, 1.0));
	State.Lean = FMath::Asin(FMath::Clamp(double(-Right.Z), -1.0, 1.0));

	UpdateSteering(Body, Contacts, Controls, Delta);
	UpdateGear(Controls, Delta);

	const int32 Count = FMath::Clamp(FMath::CeilToInt32(Delta / Setup.Substep), 1, 64);
	for (int32 i = 0; i < Count; ++i)
	{
		UpdateHold(Controls);
		Substep(Body, Contacts, Controls, Delta / Count);
	}
}

void FSolver::UpdateDrive(const FControls& Controls, double H)
{
	const int32 NumAxles = Setup.Axles.Num();
	const double Now = State.EngineOmega * ToRpm;

	// speed of the shaft behind the gearbox: the differentials mix the wheels by their torque share
	double Shaft = 0;
	double Ease = 0;   // how easily the shaft turns
	double Shares[MaxWheels] = {};
	int32 First[MaxWheels] = {};
	int32 Wheel = 0;
	for (int32 a = 0; a < NumAxles; ++a)
	{
		const FAxle& Axle = Setup.Axles[a];
		First[a] = Wheel;
		const double Part = Share(a, Controls) * Axle.DriveRatio / Axle.NumWheels();
		for (int32 w = 0; w < Axle.NumWheels(); ++w, ++Wheel)
		{
			Shares[Wheel] = Part;
			Shaft += Part * State.Wheels[Wheel].Omega;
			Ease += Part * Part / Axle.Inertia;
		}
	}

	// throttle
	const bool bManual = Setup.Gearbox == EGearbox::Manual;
	const double Limit = State.ForwardSpeed < 0 ? Setup.ReverseLimit : Setup.SpeedLimit;
	double Throttle = Controls.Throttle * State.TractionScale;
	if (Limit > 0)
	{
		Throttle *= FMath::Clamp((Limit - FMath::Abs(State.ForwardSpeed)) / 0.3, 0.0, 1.0);
	}
	State.bLimiter = Now > Setup.MaxRpm || (State.bLimiter && Now > 0.97 * Setup.MaxRpm);
	if (State.bLimiter || (State.ShiftTimer > 0 && bManual))
	{
		Throttle = 0;
	}

	// engine
	const double Own = Mix(Setup.DragIdle, Setup.DragMax,
		FMath::Clamp((Now - Setup.IdleRpm) / FMath::Max(Setup.MaxRpm - Setup.IdleRpm, 1.0), 0.0, 1.2));
	double Full = FullTorque(Now) * Power;
	if (Setup.TurboLag > 0)
	{
		State.Boost += (Throttle - State.Boost) * FMath::Min(H / (Throttle > State.Boost ? Setup.TurboLag : 0.15), 1.0);
		Full *= Mix(0.5, 1, State.Boost);
	}
	double Torque = -Own;
	State.Load = 0;
	if (Controls.bEngine && State.bRunning && Setup.Torque.Num() > 0)
	{
		const double Idle = FMath::Clamp(Own / (Full + Own) + 5 * (Setup.IdleRpm - Now) / Setup.IdleRpm, 0.0, 0.7);
		Torque = FMath::Max(Throttle, Idle) * (Full + Own) - Own;
		State.Load = Throttle;
	}
	State.EngineTorque = Torque;
	State.EngineOmega += Torque * H / Setup.EngineInertia;

	// gear ratio, and the engine speed the driver aims at while the clutch slips
	const int32 Gear = State.ShiftTimer > 0 ? 0 : State.Gear;
	const double IdleOmega = Setup.IdleRpm / ToRpm;
	double Ratio = RatioOf(Gear);
	double Wish = Mix(IdleOmega, Setup.LaunchRpm / ToRpm, Throttle);
	if (Setup.Gearbox == EGearbox::Stepless && Gear != 0)
	{
		// engine speed follows the pedal, the gearbox finds the ratio for it. Without throttle it keeps
		// the engine fast enough to brake.
		const double Rated = Setup.ShiftUpRpm / ToRpm;
		const double Target = Throttle > 0.02 ? Mix(IdleOmega, Rated, FMath::Sqrt(Throttle)) : 0.8 * Rated;
		const double Way = Gear > 0 ? 1 : -1;
		const double Short = Setup.Gears[0];
		const double Long = Gear > 0 ? Setup.Gears[Setup.Gears.Num() - 1] : FMath::Min(Setup.Reverse, Short);
		const double Ideal = FMath::Clamp(Target / FMath::Max(FMath::Abs(Shaft), 0.05), Long, Short);
		Ratio = Way * Ideal;
		if (State.Ratio * Way > 0)
		{
			const double Old = FMath::Clamp(FMath::Abs(State.Ratio), Long, Short);
			Ratio = Way * FMath::Clamp(Ideal, Old * (1 - 3 * H), Old * (1 + 3 * H));
		}
		Wish = Throttle > 0.02 ? Mix(IdleOmega, Target, 0.8) : IdleOmega;
	}
	State.Ratio = Ratio;

	// clutch or converter: brings both sides to the same speed, but carries only so much torque
	double Passed = 0;
	State.ClutchTorque = 0;
	if (Ratio != 0 && Setup.Torque.Num() > 0)
	{
		const double Inner = Ratio * Shaft;
		double Capacity;
		double Gain = 1;
		if (Controls.Clutch >= 0 && bManual)
		{
			Capacity = Setup.ClutchTorque * Smooth(0, 1, 1 - Controls.Clutch);
		}
		else if (Setup.Gearbox == EGearbox::Automatic)
		{
			const double Speeds = FMath::Clamp(Inner / FMath::Max(State.EngineOmega, 1.0), 0.0, 1.2);
			const double Stall = FullTorque(Setup.LaunchRpm);
			if (Inner > 1.2 * IdleOmega && Speeds > 0.8 && State.SinceShift > Setup.ShiftTime)
			{
				Capacity = Setup.ClutchTorque;
			}
			else if (Inner > 1.2 * IdleOmega && State.SinceShift <= Setup.ShiftTime)
			{
				// the new clutch takes over while the old one lets go
				Capacity = FMath::Max(Torque, 0.0) + 0.5 * Setup.ClutchTorque * State.SinceShift / FMath::Max(Setup.ShiftTime, 0.01);
			}
			else
			{
				Capacity = Stall * FMath::Square(Now / Setup.LaunchRpm) * FMath::Max(1 - Speeds * Speeds * Speeds, 0.05);
				Gain = 1 + 0.8 * FMath::Max(1 - Speeds / 0.85, 0.0);
				if (Throttle < 0.02)
				{
					Capacity = FMath::Min(Capacity, (State.bHolding ? 0.005 : 0.04) * Stall);
				}
			}
		}
		else
		{
			// the left foot: engine at its launch speed until the wheels are as fast
			Capacity = FMath::Max(Torque, 0.0) + (State.EngineOmega - Wish) * Setup.ClutchTorque / 40;
			if (Throttle < 0.02 && Inner < 1.05 * IdleOmega)
			{
				Capacity = 0;
			}
		}
		if (!State.bRunning && Controls.Clutch < 0)
		{
			Capacity = 0;
		}
		Capacity = FMath::Clamp(Capacity, 0.0, Setup.ClutchTorque);
		if (Setup.Gearbox == EGearbox::Stepless && Setup.MaxPull > 0)
		{
			Capacity = FMath::Min(Capacity, Setup.MaxPull / FMath::Abs(Ratio));
		}
		const double Needed = (State.EngineOmega - Inner) / (1 / Setup.EngineInertia + Ratio * Ratio * Ease);
		const double Impulse = FMath::Clamp(Needed, -Capacity * H, Capacity * H);
		State.EngineOmega -= Impulse / Setup.EngineInertia;
		State.ClutchTorque = Impulse / H;
		Passed = Impulse * Gain * Ratio * (Impulse > 0 ? Setup.Efficiency : 1);
	}
	State.EngineOmega = FMath::Max(State.EngineOmega, 0.0);
	if (Controls.Clutch >= 0 && Now < 0.45 * Setup.IdleRpm)
	{
		State.bRunning = false;   // stalled
	}
	State.DriveTorque = Passed / H;
	for (int32 a = 0; a < NumAxles; ++a)
	{
		for (int32 w = 0; w < Setup.Axles[a].NumWheels(); ++w)
		{
			State.Wheels[First[a] + w].Omega += Shares[First[a] + w] * Passed / Setup.Axles[a].Inertia;
		}
	}

	// centre differential, between the first two axles
	if (NumAxles > 1 && Shares[0] > 0 && Shares[First[1]] > 0)
	{
		const double Capacity = Controls.bLockCentre ? 1e6 : Setup.CentrePreload + Setup.CentreSlipLimit * FMath::Abs(State.DriveTorque);
		double Mean[2] = {};
		double Both = 0;
		for (int32 a = 0; a < 2; ++a)
		{
			const FAxle& Axle = Setup.Axles[a];
			const int32 Num = Axle.NumWheels();
			for (int32 w = 0; w < Num; ++w)
			{
				Mean[a] += State.Wheels[First[a] + w].Omega * Axle.DriveRatio / Num;
			}
			Both += Axle.DriveRatio * Axle.DriveRatio / (Num * Axle.Inertia);
		}
		const double Impulse = FMath::Clamp((Mean[0] - Mean[1]) / Both, -Capacity * H, Capacity * H);
		for (int32 a = 0; a < 2; ++a)
		{
			const FAxle& Axle = Setup.Axles[a];
			const int32 Num = Axle.NumWheels();
			for (int32 w = 0; w < Num; ++w)
			{
				State.Wheels[First[a] + w].Omega += (a == 0 ? -1 : 1) * Impulse * Axle.DriveRatio / (Num * Axle.Inertia);
			}
		}
	}
	// differentials of the axles
	for (int32 a = 0; a < NumAxles; ++a)
	{
		const FAxle& Axle = Setup.Axles[a];
		if (Axle.NumWheels() < 2 || Shares[First[a]] <= 0)
		{
			continue;
		}
		const bool bLocked = a == 0 ? Controls.bLockFront : Controls.bLockRear;
		const double Capacity = bLocked ? 1e6 : Axle.SlipPreload + Axle.SlipLimit * FMath::Abs(State.DriveTorque) * Share(a, Controls);
		FWheel& Left = State.Wheels[First[a]];
		FWheel& Right = State.Wheels[First[a] + 1];
		const double Impulse = FMath::Clamp((Left.Omega - Right.Omega) * Axle.Inertia / 2, -Capacity * H, Capacity * H);
		Left.Omega -= Impulse / Axle.Inertia;
		Right.Omega += Impulse / Axle.Inertia;
	}
}

void FSolver::Substep(FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double H)
{
	const FVector Forward = Body.Rotation.RotateVector(FVector(1, 0, 0));
	const FVector Right = Body.Rotation.RotateVector(FVector(0, 1, 0));
	const FVector Up = Body.Rotation.RotateVector(FVector(0, 0, 1));
	State.ForwardSpeed = FVector::DotProduct(Body.Velocity, Forward);

	FVector Force(0, 0, -Setup.Mass * Gravity);
	FVector Moment(0, 0, 0);
	Force -= Body.Velocity * (0.5 * AirDensity * Setup.DragArea * Body.Velocity.Size());

	double WorstSpin = 0;
	bool bGrounded = false;
	int32 Wheel = 0;
	for (int32 a = 0; a < Setup.Axles.Num(); ++a)
	{
		const FAxle& Axle = Setup.Axles[a];
		const int32 Num = Axle.NumWheels();
		const double Droop = Axle.Load / Axle.Spring;
		double Spring[2] = {};
		double Upright[2] = { 1, 1 };
		FVector Hubs[2];

		// springs
		for (int32 w = 0; w < Num; ++w)
		{
			FWheel& Tyre = State.Wheels[Wheel + w];
			const FContact& Contact = Contacts[Wheel + w];
			const FVector Mount = Body.Rotation.RotateVector(Hub(Wheel + w));
			Upright[w] = FVector::DotProduct(Up, Contact.Normal);
			double Travel = -Droop;
			Tyre.bContact = false;
			if (Contact.bHit && Upright[w] > 0.2 && !Damage[Wheel + w].bLost)
			{
				// a leaning wheel touches with its edge
				const double Side = FVector::DotProduct(Right, Contact.Normal);
				const double Reach = Radius(Wheel + w) * FMath::Sqrt(FMath::Max(1 - Side * Side, 0.0));
				Travel = (Reach - FVector::DotProduct(Body.Position + Mount - Contact.Point, Contact.Normal)) / Upright[w];
				Tyre.bContact = Travel > -Droop;
			}
			Travel = FMath::Clamp(Travel, -Droop, Axle.Bump + 0.1);
			if (Tyre.bContact)
			{
				const FVector Velocity = Body.Velocity + FVector::CrossProduct(Body.Spin, Mount);
				const double Rate = -FVector::DotProduct(Velocity, Contact.Normal) / Upright[w];
				// rebound is damped more than bump, as in real dampers
				const double Damping = Axle.Damping * (Rate > 0 ? 0.75 : 1.25);
				const double Stop = FMath::Max(Travel - 0.75 * Axle.Bump, 0.0);
				Spring[w] = Axle.Load + Axle.Spring * Travel + Damping * Rate + StopRate * Axle.Spring * Stop;
				bGrounded = true;
			}
			Tyre.Travel = Travel;
			Hubs[w] = Mount + Up * Travel;
		}
		if (Num == 2)
		{
			// roll bar, and the load that goes through the links and not through the springs
			const double Bar = Axle.RollBar * (State.Wheels[Wheel].Travel - State.Wheels[Wheel + 1].Travel);
			const double Links = (State.Wheels[Wheel].ForceY + State.Wheels[Wheel + 1].ForceY) * Axle.RollCentre / (2 * Axle.HalfTrack);
			Spring[0] += Bar + Links;
			Spring[1] -= Bar + Links;
		}

		// tyres
		for (int32 w = 0; w < Num; ++w)
		{
			FWheel& Tyre = State.Wheels[Wheel + w];
			const FContact& Contact = Contacts[Wheel + w];
			if (!Tyre.bContact)
			{
				Tyre.Load = Tyre.ForceX = Tyre.ForceY = Tyre.DeflectionX = Tyre.DeflectionY = 0;
				Tyre.Slip = Tyre.SlipAngle = Tyre.Sliding = Tyre.SlideSpeed = 0;
				continue;
			}
			const FVector& Normal = Contact.Normal;
			const FVector Rolls = Forward * FMath::Cos(Tyre.Steer) + Right * FMath::Sin(Tyre.Steer);
			const FVector Across = FVector::CrossProduct(Normal, Rolls).GetSafeNormal();
			const FVector Ahead = FVector::CrossProduct(Across, Normal);
			const double Air = Damage[Wheel + w].Air;
			const double Size = Radius(Wheel + w);

			// a leaning two-wheeler: a part of the side force also presses on the spring
			const double Pressed = Setup.MaxLean > 0 ? Tyre.ForceY * FVector::DotProduct(Across, Up) : 0;
			const double Load = FMath::Clamp((Spring[w] - Pressed) / Upright[w], 0.0, 8 * Axle.Load);
			Tyre.Load = Load;

			const FVector Down = (Normal - Right * FVector::DotProduct(Normal, Right)).GetSafeNormal();
			const FVector Patch = Hubs[w] - Down * Size;
			const FVector Velocity = Body.Velocity + FVector::CrossProduct(Body.Spin, Patch);
			const double SpeedX = FVector::DotProduct(Velocity, Ahead);
			const double SpeedY = FVector::DotProduct(Velocity, Across);
			const double Rolling = Tyre.Omega * Size;
			const double SlideX = Rolling - SpeedX;
			const double Transport = FMath::Max(FMath::Abs(SpeedX), FMath::Abs(Rolling));

			// the tyre is a spring that keeps rolling out of its deflection
			const double PeakX = Axle.PeakSlip * Contact.Ground.Slip;
			const double PeakY = Axle.PeakAngle * Contact.Ground.Slip * Mix(2.5, 1, Air);
			const double Relax = Axle.Relaxation;
			const double Decay = 1 / (1 + Transport * H / Relax);
			const double MostX = FMath::Max(1.0, 3 * PeakX) * Relax;
			Tyre.DeflectionX = FMath::Clamp((Tyre.DeflectionX + SlideX * H) * Decay, -MostX, MostX);
			Tyre.DeflectionY = FMath::Clamp((Tyre.DeflectionY - SpeedY * H) * Decay, -3 * Relax, 3 * Relax);
			const double Quiet = TyreDamping * FMath::Clamp(1 - Transport / 3, 0.0, 1.0);
			const double PartX = (Tyre.DeflectionX + Quiet * SlideX) / (Relax * PeakX);
			const double PartY = (Tyre.DeflectionY - Quiet * SpeedY) / (Relax * PeakY);
			const double Combined = FMath::Sqrt(PartX * PartX + PartY * PartY);

			const double Sensitivity = FMath::Clamp(1 - Axle.LoadLoss * (Load / Axle.Rated - 1), 0.6, 1 + Axle.LoadLoss);
			const double Most = Axle.Grip * Contact.Ground.Grip * Sensitivity * Load * Mix(0.55, 1, Air);
			const double Shared = Combined > 1e-6 ? Most * TyreCurve(Combined, Contact.Ground.Slide) / Combined : 0;
			Tyre.ForceX = Shared * PartX;
			Tyre.ForceY = Shared * PartY * Axle.SideGrip;
			Tyre.Slip = Tyre.DeflectionX / Relax;
			Tyre.SlipAngle = Tyre.DeflectionY / Relax;
			Tyre.Sliding = Combined;
			Tyre.SlideSpeed = Combined > 1 ? FMath::Sqrt(SlideX * SlideX + SpeedY * SpeedY) : 0;
			if (Axle.DriveShare > 0)
			{
				WorstSpin = FMath::Max(WorstSpin, PartX * (State.Ratio < 0 ? -1 : 1));
			}

			const FVector Total = Normal * Load + Ahead * Tyre.ForceX + Across * Tyre.ForceY;
			Force += Total;
			Moment += FVector::CrossProduct(Patch, Total);
			Tyre.Omega -= Tyre.ForceX * Size * H / Axle.Inertia;
		}
		Wheel += Num;
	}

	// traction control closes the throttle
	State.TractionScale = Controls.bTraction && WorstSpin > 1.2
		? FMath::Max(State.TractionScale - 12 * H, 0.05) : FMath::Min(State.TractionScale + 4 * H, 1.0);

	UpdateDrive(Controls, H);

	// air brakes need time to fill, and less to empty
	const double Fill = Setup.BrakeDelay > 0 ? H / Setup.BrakeDelay : 1;
	State.BrakePressure = FMath::Clamp(Controls.Brake, State.BrakePressure - 1.5 * Fill, State.BrakePressure + Fill);

	// brakes and rolling resistance
	Wheel = 0;
	for (int32 a = 0; a < Setup.Axles.Num(); ++a)
	{
		const FAxle& Axle = Setup.Axles[a];
		for (int32 w = 0; w < Axle.NumWheels(); ++w, ++Wheel)
		{
			FWheel& Tyre = State.Wheels[Wheel];
			Tyre.bABS = false;
			if (Controls.bABS && Tyre.bContact && FMath::Abs(State.ForwardSpeed) > 1.5)
			{
				const double Locking = (State.ForwardSpeed > 0 ? -Tyre.Slip : Tyre.Slip) / (Axle.PeakSlip * Contacts[Wheel].Ground.Slip);
				Tyre.BrakeScale = FMath::Clamp(Tyre.BrakeScale + (Locking > 1.15 ? -18.0 : 7.0) * H, 0.02, 1.0);
				Tyre.bABS = Tyre.BrakeScale < 0.98 && Controls.Brake > 0.1;
			}
			else
			{
				Tyre.BrakeScale = 1;
			}
			const double Foot = State.bHolding ? 1.0 : State.BrakePressure * Tyre.BrakeScale;
			const double Rolling = (Axle.Rolling + Contacts[Wheel].Ground.Rolling + 0.08 * (1 - Damage[Wheel].Air)) * Tyre.Load * Axle.Radius;
			Drag(Tyre.Omega, (Foot * Axle.Brake + Controls.Handbrake * Axle.Handbrake + Rolling) * H / Axle.Inertia);
			Tyre.Angle = FMath::Fmod(Tyre.Angle + Tyre.Omega * H, 2 * UE_DOUBLE_PI);
		}
	}

	if (Setup.MaxLean > 0 && !State.bDown)
	{
		// the rider leans into the bend and keeps the balance. Turning around X the way of Unreal's
		// axes leans to the left, so a lean to the right is a negative turn.
		const double Lean = FMath::Asin(FMath::Clamp(double(-Right.Z), -1.0, 1.0));
		State.Lean = Lean;
		const double LeanRate = -FVector::DotProduct(Body.Spin, Forward);
		double Grip = 1;
		for (int32 i = 0; i < Setup.NumWheels(); ++i)
		{
			Grip = Contacts[i].bHit ? FMath::Min(Grip, Contacts[i].Ground.Grip * Setup.Axles[0].Grip) : Grip;
		}
		const double Speed = FMath::Abs(State.ForwardSpeed);
		const double Most = FMath::Min(Setup.MaxLean, FMath::Atan(0.8 * Grip));
		double Wanted = Controls.bSteerAngle
			? FMath::Atan(Speed * Speed * FMath::Tan(Controls.Steer) / (WheelBase() * Gravity))
			: Controls.Steer * Most * Smooth(1, 6, Speed);
		Wanted = !Controls.bRider && Speed < 1 ? Setup.StandLean : FMath::Clamp(Wanted, -Most, Most);
		const double Pace = 6;
		const double Turning = Pace * Pace * (Wanted - Lean) - 1.8 * Pace * LeanRate;
		const double Outer = -FVector::DotProduct(Moment, Forward);
		const double Strongest = Setup.Mass * Gravity * (bGrounded ? 0.45 : 0.05);
		Moment -= Forward * FMath::Clamp(Setup.Inertia.X * Turning - Outer, -Strongest, Strongest);
		if (bGrounded && Speed > 0.5)
		{
			// under hard braking the slightest turn would grow to a spin: the rider holds the line
			const double Drift = FMath::Asin(FMath::Clamp(FVector::DotProduct(Body.Velocity, Right) / FMath::Max(double(Body.Velocity.Size()), 0.1), -1.0, 1.0));
			const double Bend = Gravity * FMath::Tan(FMath::Clamp(Lean, -0.8, 0.8)) / FMath::Max(Speed, 5.0);
			const double Back = 64 * Drift + 11 * (Bend - FVector::DotProduct(Body.Spin, Up));
			const double Firm = State.BrakePressure * 0.35 * Setup.Mass * Gravity * WheelBase();
			Moment += Up * FMath::Clamp(Setup.Inertia.Z * Back, -Firm, Firm);
		}
	}
	if (Setup.Reverse == 0 && Controls.bAutoShift && Controls.Direction < 0 && Setup.Torque.Num() > 0 && bGrounded && !State.bDown)
	{
		// no reverse gear: the rider pushes it back with the feet
		Force -= Forward * (Setup.Mass * FMath::Clamp(3 * (State.ForwardSpeed + 0.9 * Controls.Throttle), 0.0, 0.8));
	}

	// a parked vehicle stays where it is. The tyres alone would let it creep a little on a steep slope.
	if (!State.bHolding || State.bDown || !bGrounded || Controls.Throttle > 0.01 || Body.Velocity.Size() > 0.15 || Body.Spin.Size() > 0.1)
	{
		State.bAnchored = false;
	}
	else
	{
		FVector Way = State.Anchor - Body.Position;
		if (!State.bAnchored || Way.Size() > 0.05)
		{
			State.bAnchored = true;
			State.Anchor = Body.Position;
			Way = FVector::ZeroVector;
		}
		FVector Normal = FVector::ZeroVector;
		double Grip = 0;
		for (int32 i = 0; i < Setup.NumWheels(); ++i)
		{
			if (Contacts[i].bHit)
			{
				Normal += Contacts[i].Normal;
				Grip += 0.5 * Contacts[i].Ground.Grip * State.Wheels[i].Load;
			}
		}
		Normal = Normal.GetSafeNormal();
		FVector Pull = (Way * 100 - Body.Velocity * 20) * Setup.Mass;
		Pull -= Normal * FVector::DotProduct(Pull, Normal);
		Force += Pull * FMath::Min(1.0, Grip / FMath::Max(double(Pull.Size()), 1.0));
	}

	Body.Velocity += Force * (H / Setup.Mass);
	const FVector Turn = Body.Rotation.UnrotateVector(Moment);
	Body.Spin += Body.Rotation.RotateVector(FVector(Turn.X / Setup.Inertia.X, Turn.Y / Setup.Inertia.Y, Turn.Z / Setup.Inertia.Z)) * H;
	Body.Position += Body.Velocity * H;
	const FVector Half = Body.Spin * (H / 2);
	Body.Rotation = FQuat(Half.X, Half.Y, Half.Z, 1) * Body.Rotation;
	Body.Rotation.Normalize();
}
}
