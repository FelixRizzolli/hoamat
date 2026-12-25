#pragma once

#include "CoreMinimal.h"
#include "HoamatUiPaint.h"

class UHoamatVehicleData;

/** Damage of the vehicle as the HUD shows it, each from 0 to 1 */
struct FHoamatDamageView
{
	float Front = 0;
	float Rear = 0;
	float Left = 0;
	float Right = 0;
	float Engine = 0;
};

/** Things that the interface draws itself */
namespace HoamatPictures
{
	/** Schlern, Rosengarten and Latemar from the terrain of the game, seen from above Bozen. Dusk 0 is before, 1 is alpenglow. */
	void Sky(FHoamatPainter& P, float Dusk, bool bPeakNames, float MenuRight, float MenuTop);

	/** The line of the peaks, drawn up to a part of it: progress of loading and saving */
	void Ridge(FHoamatPainter& P, float Part, float Width);

	/** A light that runs along that line. Way 0 is before the left end, 1 behind the right one. */
	void RidgeLight(FHoamatPainter& P, float Way, float Width);

	/** Police attention: fires on a ridge, lit one after the other. Small ones while the player is out of sight. */
	void Fires(FHoamatPainter& P, FVector2f At, FVector2f Size, int32 Step, bool bHidden);

	/** The vehicle from above */
	void Damage(FHoamatPainter& P, FVector2f At, FVector2f Size, const FHoamatDamageView& Damage);

	/** The torque curve of the engine as a ridge that fills up to the engine speed */
	void Engine(FHoamatPainter& P, FVector2f At, FVector2f Size, const UHoamatVehicleData& Vehicle, float Rpm, bool bScale);

	double PowerKw(const UHoamatVehicleData& Vehicle);
	double TorqueNm(const UHoamatVehicleData& Vehicle);
}
