#pragma once

#include "CoreMinimal.h"

/**
 * The driving physics as plain maths, without actors or assets: springs, tyres, engine, clutch, gearbox,
 * differentials, brakes and the balance of a two-wheeler. Metres, kilograms, newtons, radians, seconds.
 * Axes as in Unreal: X forward, Y right, Z up.
 *
 * One Step() advances the vehicle by a whole frame in many small substeps, so the result hardly depends
 * on the frame rate. It works on its own copy of the body and returns the change of velocity; what the
 * chassis hits is left to the physics engine.
 */
namespace HoamatDrive
{
	constexpr int32 MaxWheels = 8;
	constexpr double Gravity = 9.81;

	enum class EGearbox : uint8 { Manual, Automatic, Stepless };

	/** What the tyre feels on one kind of ground */
	struct FGround
	{
		double Grip = 1;       // part of the grip on dry asphalt
		double Slide = 0.8;    // grip of a sliding tyre, part of the best grip
		double Slip = 1;       // how much more slip the best grip needs than on asphalt
		double Rolling = 0;    // extra rolling resistance
	};

	struct FContact
	{
		bool bHit = false;
		FVector Point = FVector(0, 0, 0);
		FVector Normal = FVector(0, 0, 1);
		FGround Ground;
	};

	struct FAxle
	{
		double X = 0;              // from the centre of mass
		double HalfTrack = 0;      // 0: one wheel in the middle
		double HubZ = 0;           // hub height from the centre of mass, standing
		double Radius = 0.3;
		double Inertia = 1;        // of one wheel
		double Load = 3000;        // on one wheel, standing
		double Spring = 20000;     // N/m at the wheel
		double Damping = 1500;     // N s/m, mean of both ways
		double Bump = 0.09;        // travel up to the stop
		double RollBar = 0;        // N per m of difference between left and right
		double RollCentre = 0;     // height above the ground
		double Grip = 1;           // friction on dry asphalt with the standing load
		double SideGrip = 1;       // sideways part of it
		double LoadLoss = 0.12;    // grip lost when the load doubles
		double Rated = 3000;       // load on one wheel with exactly this grip
		double PeakSlip = 0.11;    // slip with the best grip
		double PeakAngle = 0.14;   // tangent of the slip angle with the best grip
		double Relaxation = 0.12;  // metres to roll until the tyre force has built up
		double Rolling = 0.013;
		double Brake = 0;          // Nm for one wheel
		double Handbrake = 0;
		double MaxSteer = 0;       // inner wheel. Negative: a rear axle steering the other way at low speed
		double DriveShare = 0;     // part of the drive torque, all axles together 1
		double DriveRatio = 1;     // of its own differential, for axles with other wheel sizes
		double SlipLimit = 0;      // limited slip differential: locking torque per drive torque
		double SlipPreload = 0;    // Nm it always holds

		int32 NumWheels() const { return HalfTrack > 0 ? 2 : 1; }
	};

	struct FSetup
	{
		double Mass = 1000;
		FVector Inertia = FVector(300, 1100, 1200);
		double DragArea = 0.7;     // drag coefficient times frontal area
		TArray<FAxle> Axles;
		int32 SwitchedAxle = 0;    // of a part time four-wheel drive

		// engine
		TArray<FVector2D> Torque;  // rpm, Nm at full throttle
		double IdleRpm = 850;
		double MaxRpm = 6000;
		double EngineInertia = 0.15;
		double DragIdle = 12;      // Nm the closed throttle brakes with at idle and at MaxRpm
		double DragMax = 40;
		double BrakeDelay = 0;     // seconds until air brakes have full pressure
		double TurboLag = 0;       // seconds until the boost is there

		// gearbox
		EGearbox Gearbox = EGearbox::Manual;
		TArray<double> Gears;      // with the final drive. Stepless: shortest and longest
		double Reverse = 0;        // with the final drive. 0: no reverse gear, pushed back by foot
		double Efficiency = 0.92;
		double ShiftTime = 0.35;
		double ShiftUpRpm = 5500;
		double ShiftDownRpm = 2000;
		double ClutchTorque = 250;
		double LaunchRpm = 2500;
		double MaxPull = 0;        // stepless: most torque on the driven wheels together
		double SpeedLimit = 0;     // m/s
		double ReverseLimit = 0;   // m/s

		double CentreSlipLimit = 0;  // centre differential, as for the axles
		double CentrePreload = 0;

		// two-wheeler
		double MaxLean = 0;        // radians. More than 0: balanced by the rider
		double StandLean = 0;      // on the side stand

		double Substep = 1.0 / 600;
		int32 NumWheels() const;
	};

	/** What is broken on one wheel */
	struct FWheelDamage
	{
		double Air = 1;            // 0: flat
		double Toe = 0;            // bent steering or axle, radians
		bool bLost = false;
	};

	struct FControls
	{
		double Throttle = 0;
		double Brake = 0;
		double Handbrake = 0;
		double Steer = 0;          // -1..1 of what makes sense at this speed
		bool bSteerAngle = false;  // Steer is the angle of the road wheels in radians
		int32 Direction = 1;       // automatic shifting: 1 forward, -1 back, 0 neutral
		bool bAutoShift = true;
		int32 Gear = 0;            // wanted gear without automatic shifting, -1 reverse
		double Clutch = -1;        // pedal 0..1, less than 0: automatic
		bool bABS = false;
		bool bTraction = false;
		bool bHold = true;         // stands still by itself, also when starting uphill
		bool bLockFront = false;   // differentials
		bool bLockRear = false;
		bool bLockCentre = false;
		bool bFrontDrive = true;   // false: the switched axle of a part time four-wheel drive is off
		bool bRider = true;        // false: a two-wheeler goes on its stand
		bool bEngine = true;
	};

	struct FBody
	{
		FVector Position = FVector(0, 0, 0);      // of the centre of mass
		FQuat Rotation = FQuat(0, 0, 0, 1);
		FVector Velocity = FVector(0, 0, 0);
		FVector Spin = FVector(0, 0, 0);          // world, rad/s
	};

	struct FWheel
	{
		double Omega = 0;          // rad/s, forward positive
		double Angle = 0;
		double Steer = 0;
		double Travel = 0;         // spring, metres up from standing
		double Load = 0;           // N on the ground
		double Slip = 0;           // along: 0 rolling, 1 spinning, -1 locked
		double SlipAngle = 0;      // tangent
		double Sliding = 0;        // 1: at the limit of grip, more: sliding
		double SlideSpeed = 0;     // m/s of rubber over ground
		bool bContact = false;
		bool bABS = false;

		// tyre deflection and controllers
		double DeflectionX = 0, DeflectionY = 0;
		double ForceX = 0, ForceY = 0;
		double BrakeScale = 1;
	};

	struct FState
	{
		FWheel Wheels[MaxWheels];
		double EngineOmega = 90;
		double EngineTorque = 0;   // at the crankshaft, after its own drag
		double Load = 0;           // throttle that reaches the engine
		double LimiterTime = 0;    // how long a spinning wheel keeps the engine at its limit
		double SpinGear = 0;       // seconds left in which the higher gear stays in after that
		double BrakePressure = 0;  // 0..1, follows the pedal
		double Boost = 0;
		double ClutchTorque = 0;
		double DriveTorque = 0;    // on all driven wheels
		double Ratio = 0;          // now in use, with final drive and sign
		int32 Gear = 0;
		int32 NextGear = 0;
		double ShiftTimer = 0;
		double SinceShift = 10;
		double SteerAngle = 0;     // middle of the front axle
		double TractionScale = 1;
		double Lean = 0;
		double Pitch = 0;
		double ForwardSpeed = 0;
		bool bHolding = true;
		bool bAnchored = false;       // stands at Anchor, as on dry friction
		FVector Anchor = FVector::ZeroVector;
		bool bRunning = true;      // the engine
		bool bLimiter = false;
		bool bDown = false;        // a two-wheeler lies on its side
	};

	class FSolver
	{
	public:
		FSetup Setup;
		FState State;
		FWheelDamage Damage[MaxWheels];
		double Power = 1;          // less with a broken engine
		double Towed = 0;          // kg of the trailer, for the choice of the gear and for starting on a hill

		void Reset();
		/** Wheels, engine and gear as if it already drove forward at this speed */
		void Roll(double Speed);

		/** Hub of a wheel from the centre of mass in the vehicle's axes, standing */
		FVector Hub(int32 Wheel) const;
		int32 AxleOf(int32 Wheel, bool& bRight) const;
		double Radius(int32 Wheel) const;

		/** Advances the body by Delta seconds. Contacts has one entry for every wheel. */
		void Step(FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double Delta);

		double Rpm() const { return State.EngineOmega * 30 / UE_DOUBLE_PI; }
		double FullTorque(double AtRpm) const;
		double WheelBase() const;
		/** Sideways acceleration that lifts the inner wheels, in g, with a little room */
		double TipLimit() const;
		/** Largest useful angle of the road wheels at this speed */
		double SteerLimit(double Speed, double Friction) const;

	private:
		void UpdateSteering(const FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double Delta);
		void UpdateGear(const FControls& Controls, double Delta);
		void UpdateHold(const FControls& Controls);
		void Substep(FBody& Body, const TArray<FContact>& Contacts, const FControls& Controls, double H);
		void UpdateDrive(const FControls& Controls, double H);
		double Share(int32 Axle, const FControls& Controls) const;
		double DrivenRadius() const;
		double RatioOf(int32 Gear) const;
		/** With a trailer: the first gear that does not only spin the wheels. Else 1 */
		int32 LowestGear(double Pedal) const;
	};
}
