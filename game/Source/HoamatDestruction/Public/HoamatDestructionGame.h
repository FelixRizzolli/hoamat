#pragma once

#include "CoreMinimal.h"
#include "HoamatFireCore.h"

class AActor;

/**
 * What the destruction needs from its neighbours. The module Hoamat fills it and calls
 * UHoamatDestructionSubsystem::SetGame. As it is here it works alone: it remembers in memory and makes no sound.
 * Places are in centimetres.
 */
class HOAMATDESTRUCTION_API IHoamatDestructionGame
{
public:
	virtual ~IHoamatDestructionGame() = default;

	// HoamatSave, UHoamatDamageSubsystem
	/** MakeId */
	virtual int64 MakeId(FName Kind, const FVector& BuiltAt) const;
	/** Break. Stage 1 is damaged, 2 broken, 3 burnt. bCrew: a repair crew takes care of it, so it must not mend by itself. */
	virtual void Remember(int64 Id, const FVector& Place, uint8 Stage, float Yaw, bool bCrew);
	/** Find; false when it is whole */
	virtual bool Recall(int64 Id, uint8& Stage, float& Yaw) const;
	/** Repair */
	virtual void Forget(int64 Id);

	/** HoamatTasks, ReportBroken: crews, money, and the deed for police and people. Repair is a kind of repair.json. */
	virtual void Broken(FName Repair, int64 Id, const FVector& Place, bool bPlayer) {}

	// HoamatSound
	/** PlayImpact(Metal|Glass|Wood|Stone|Vines|Crates, place, strength) */
	virtual void PlayImpact(FName Material, const FVector& Place, float Strength) {}
	/** PlayExplosion: only for things that explode by themselves; who calls Explode makes his own sound */
	virtual void PlayExplosion(const FVector& Place, float Strength) {}
	/** SetLasting / EndLasting with a bed of world.json: Fountain for a broken hydrant */
	virtual void PlayLasting(FName Key, FName Sound, const FVector& Place, bool bOn) {}

	/** HoamatPlayer OnDanger and HoamatTraffic Frighten: people look, run, brake */
	virtual void Danger(const FVector& Place, float Radius, AActor* By) {}

	/**
	 * HoamatVehicles, AHoamatVehicle::Damage: the vehicle broke something and lost so much speed. There is no
	 * OnImpact for it, because the thing gives way before they touch. What holds is a normal crash with OnImpact.
	 */
	virtual void VehicleHit(AActor* Vehicle, const FVector& Place, const FVector& Direction, float Kmh) {}

	/**
	 * Throttle of a vehicle, -1 (backwards) to 1. Asked only when it nearly stands: with it a tractor that leans
	 * against a fence can push it down.
	 */
	virtual float Throttle(const AActor* Vehicle) const { return 0; }

	/** Light of a lamp: broken, or its street is dark. Mesh and light belong to the roads. */
	virtual void LampChanged(int64 Id, const FVector& Place, bool bLit) {}

	// fire
	/** HoamatSky, GetFireWeather. Wind in m/s here. */
	virtual FFireWeather FireWeather(const FVector& Place) const { return FFireWeather(); }
	/** How well the ground burns there: 0 street, wet or green meadow .. 1 stubble, dry grass */
	virtual float DryGrass(const FVector& Place) const { return 0; }
	/** HoamatTasks, ReportFire, once for a whole fire; and when it is out, whoever did it */
	virtual void FireBegan(int32 Fire, const FVector& Place, bool bPlayer) {}
	virtual void FireOut(int32 Fire, const FVector& Place) {}
	/** HoamatVehicles, Ignite: it stood beside a fire for too long */
	virtual void VehicleBurns(AActor* Vehicle) {}
	/** The player stands in the heat, every half second, 0..1. He is the only one: all others get away in time. */
	virtual void PlayerHeat(float Heat) {}

private:
	struct FKnown
	{
		uint8 Stage = 0;
		float Yaw = 0;
	};
	TMap<int64, FKnown> Known;
};
