#pragma once

#include "CoreMinimal.h"

/** Numbers and lists from Content/Hoamat/UI/ui.json */
struct FHoamatUiConfig
{
	FString Catalog;
	FString TitleMap;
	/** The level of the character creator, only used when it is switched on */
	FString CreatorMap;
	bool bCreator = false;
	/** car, tractor or scooter by the asset name of the vehicle. Missing ones are cars. */
	TMap<FName, FString> Kinds;
	TArray<FName> StartPlaces;
	float MessageSeconds = 6;
	int32 RememberedMessages = 40;
	/** The police have lost the player when they have not seen him for so long */
	float HiddenAfterSeconds = 3;
	float ArrivalMetres = 40;
	float LostRouteMetres = 80;
	float HoldSeconds = 0.9f;
	float DamageShownFrom = 0.15f;
	float SteepPercent = 12;
	float MinimapScale = 1.9f;
	float PhotoRadiusMetres = 30;
	float PhotoSpeedMetres = 6;

	static const FHoamatUiConfig& Get();
	FString KindOf(FName Vehicle) const;
};
