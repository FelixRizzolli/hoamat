#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatSaveWorld.h"
#include "HoamatUiGame.h"
#include "HoamatGameMode.generated.h"

class AHoamatVehicle;
class UHoamatVehicleCatalog;

/** Puts the player into a vehicle on the road at the PlayerStart and switches between vehicles. */
UCLASS()
class HOAMAT_API AHoamatGameMode : public AGameModeBase, public IHoamatSaveWorld, public IHoamatUiGame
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

	// IHoamatSaveWorld
	virtual bool CaptureWorld(FHoamatWorldState& Out) const override;
	virtual bool RestoreWorld(const FHoamatWorldState& State) override;
	virtual bool StartAt(FName Vehicle, const FVector2D* Place) override;
	virtual bool IsOnGround() const override;

	// IHoamatUiGame
	virtual void ChooseVehicle(int32 Index) override;

private:
	UPROPERTY()
	TObjectPtr<UHoamatVehicleCatalog> Catalog;

	int32 Current = 0;

	AHoamatVehicle* SpawnVehicle(int32 Index, const FVector& Ground, const FRotator& Facing);
	void Drive(AController* Player, AHoamatVehicle* Vehicle, const FRotator& View);
};
