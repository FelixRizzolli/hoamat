#pragma once

#include "HoamatVehicleSolver.h"

class UHoamatVehicleData;

namespace HoamatDrive
{
	/** Turns the numbers of the data asset (cm, km/h, degrees) into those of the solver */
	FSetup MakeSetup(const UHoamatVehicleData& Data);
}
