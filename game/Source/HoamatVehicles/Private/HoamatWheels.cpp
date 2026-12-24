#include "HoamatWheels.h"

UHoamatFrontWheel::UHoamatFrontWheel()
{
	AxleType = EAxleType::Front;
	bAffectedBySteering = true;
	bAffectedByHandbrake = false;
	MaxSteerAngle = 36;
	// roads and terrain collide with their own triangles
	SweepType = ESweepType::ComplexSweep;
}

UHoamatRearWheel::UHoamatRearWheel()
{
	AxleType = EAxleType::Rear;
	bAffectedBySteering = false;
	bAffectedByHandbrake = true;
	MaxSteerAngle = 0;
	SweepType = ESweepType::ComplexSweep;
}
