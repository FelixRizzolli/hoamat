#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatGameMode.generated.h"

class AHoamatVehicle;
class UHoamatVehicleCatalog;

/** Puts the player into a vehicle on the road at the PlayerStart and switches between vehicles. */
UCLASS()
class HOAMAT_API AHoamatGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatGameMode();

	virtual void RestartPlayer(AController* Player) override;

	/** Replaces the player's vehicle with another one of the catalog, at the same place */
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void UseVehicle(AController* Player, int32 Index);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void NextVehicle(AController* Player);

private:
	UPROPERTY()
	TObjectPtr<UHoamatVehicleCatalog> Catalog;

	int32 Current = 0;

	AHoamatVehicle* SpawnVehicle(int32 Index, const FVector& Ground, const FRotator& Facing);
};
