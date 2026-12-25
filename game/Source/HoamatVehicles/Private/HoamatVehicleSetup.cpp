#include "HoamatVehicleSetup.h"

#include "HoamatVehicleData.h"

namespace HoamatDrive
{
FSetup MakeSetup(const UHoamatVehicleData& Data)
{
	FSetup Setup;
	Setup.SwitchedAxle = Data.SwitchedAxle;
	Setup.Mass = Data.Mass;
	Setup.Inertia = FVector(FMath::Square(Data.Gyration.X), FMath::Square(Data.Gyration.Y), FMath::Square(Data.Gyration.Z)) * (Data.Mass * 1e-4);
	Setup.DragArea = Data.DragCoefficient * Data.FrontalArea;

	// load on the axles. More than two share it like springs of equal stiffness.
	const int32 Num = Data.Axles.Num();
	double Mean = 0, Spread = 0;
	for (const FHoamatAxle& Axle : Data.Axles)
	{
		Mean += Axle.Position.X / Num;
	}
	for (const FHoamatAxle& Axle : Data.Axles)
	{
		Spread += FMath::Square(Axle.Position.X - Mean);
	}
	// a trailer with several axles rests on its coupling, too, and the axles share the rest equally
	const double Lever = Data.Drawbar.X - Mean;
	const bool bOnCoupling = Data.bHasDrawbar && Num > 1 && Lever > 1;
	const double OnAxles = bOnCoupling ? FMath::Clamp((Data.Drawbar.X - Data.CentreOfMass.X) / Lever, 0.05, 1.0) : 1;
	// differentials of axles with smaller wheels turn faster, so that all roll at the same speed
	double DrivenRadius = 0;
	for (const FHoamatAxle& Axle : Data.Axles)
	{
		DrivenRadius = Axle.DriveShare > 0 ? FMath::Max(DrivenRadius, double(Axle.Radius)) : DrivenRadius;
	}

	for (const FHoamatAxle& In : Data.Axles)
	{
		const bool bPair = In.Position.Y > 0;
		const double Part = bOnCoupling ? OnAxles / Num : Spread > 0 ? 1.0 / Num + (Data.CentreOfMass.X - Mean) * (In.Position.X - Mean) / Spread : 1;
		FAxle Axle;
		Axle.X = (In.Position.X - Data.CentreOfMass.X) / 100;
		Axle.HalfTrack = bPair ? In.Position.Y / 100 : 0;
		Axle.HubZ = (In.Position.Z - Data.CentreOfMass.Z) / 100;
		Axle.Radius = In.Radius / 100;
		const double Carried = Data.Mass * Part / (bPair ? 2 : 1);
		Axle.Load = Carried * Gravity;
		const double Omega = 2 * UE_DOUBLE_PI * In.Frequency;
		Axle.Spring = Carried * Omega * Omega;
		Axle.Damping = 2 * In.Damping * Carried * Omega;
		Axle.Bump = In.Bump / 100;
		Axle.RollBar = In.RollBar * Axle.Spring;
		Axle.RollCentre = In.RollCentre / 100;
		Axle.Inertia = In.Inertia;
		if (Axle.Inertia <= 0)
		{
			// a tyre with rim weighs about this much, most of it far outside
			const double Weight = 260 * UE_DOUBLE_PI * Axle.Radius * Axle.Radius * In.Width / 100;
			Axle.Inertia = 0.65 * Weight * Axle.Radius * Axle.Radius;
		}
		Axle.Grip = In.Grip;
		Axle.SideGrip = In.SideGrip;
		Axle.LoadLoss = In.LoadLoss;
		Axle.Rated = In.RatedLoad > 0 ? In.RatedLoad * Gravity : Axle.Load;
		Axle.PeakSlip = In.PeakSlip;
		Axle.PeakAngle = FMath::Tan(FMath::DegreesToRadians(double(In.PeakAngle)));
		Axle.Relaxation = In.Relaxation / 100;
		Axle.Rolling = In.Rolling;
		Axle.Brake = In.Brake;
		Axle.Handbrake = In.Handbrake;
		Axle.MaxSteer = FMath::DegreesToRadians(double(In.Steer));
		Axle.DriveShare = In.DriveShare;
		Axle.DriveRatio = In.DriveShare > 0 ? In.Radius / DrivenRadius : 1;
		Axle.SlipLimit = In.SlipLimit;
		Axle.SlipPreload = In.SlipPreload;
		Setup.Axles.Add(Axle);
	}

	Setup.Torque = Data.TorqueCurve;
	Setup.IdleRpm = Data.IdleRPM;
	Setup.MaxRpm = Data.MaxRPM;
	Setup.EngineInertia = Data.EngineInertia;
	Setup.DragIdle = Data.EngineBrake.X;
	Setup.DragMax = Data.EngineBrake.Y;
	Setup.BrakeDelay = Data.BrakeDelay;
	Setup.TurboLag = Data.TurboLag;
	Setup.Gearbox = static_cast<EGearbox>(Data.Gearbox);
	for (const float Ratio : Data.GearRatios)
	{
		Setup.Gears.Add(double(Ratio) * Data.FinalRatio);
	}
	Setup.Reverse = Data.ReverseRatio * Data.FinalRatio;
	Setup.Efficiency = Data.Efficiency;
	Setup.ShiftTime = Data.ShiftTime;
	Setup.ShiftUpRpm = Data.ShiftUpRPM;
	Setup.ShiftDownRpm = Data.ShiftDownRPM;
	Setup.ClutchTorque = Data.ClutchTorque;
	Setup.LaunchRpm = Data.LaunchRPM;
	Setup.MaxPull = Data.MaxPull;
	Setup.SpeedLimit = Data.SpeedLimitKmh / 3.6;
	Setup.ReverseLimit = Data.ReverseLimitKmh / 3.6;
	Setup.CentreSlipLimit = Data.CentreSlipLimit;
	Setup.CentrePreload = Data.CentrePreload;
	Setup.MaxLean = FMath::DegreesToRadians(double(Data.MaxLean));
	Setup.StandLean = FMath::DegreesToRadians(double(Data.StandLean));
	return Setup;
}
}
