#pragma once

#include "CoreMinimal.h"
#include "HoamatFieldsGame.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatFieldsSubsystem.generated.h"

class AHoamatFieldsView;

/** For the performance line and the tests */
USTRUCT(BlueprintType)
struct FHoamatFieldsCounts
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 Tiles = 0;
	/** Real meshes near the viewer */
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 Meshes = 0;
	/** Components with real meshes, and those with cards */
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 MeshGroups = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 CardGroups = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 CardTriangles = 0;
	/** Sections that can break now */
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 Things = 0;
	/** Damaged or broken, in the whole world */
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	int32 Broken = 0;
	/** The last frame on the game thread, and the worst one since the last question */
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	float Milliseconds = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fields")
	float Worst = 0;
};

/**
 * Vineyards, orchards, trees and shrubs from Content/Hoamat/Fields around the viewer. The files say what stands where;
 * this module reads, places and draws it, and shows what is broken. Breaking itself is done by HoamatDestruction.
 */
UCLASS()
class HOAMATFIELDS_API UHoamatFieldsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UHoamatFieldsSubsystem* Get(const UObject* WorldContext);

	/** The neighbours; the caller keeps it alive. Null: alone. */
	void SetGame(IHoamatFieldsGame* InGame);
	IHoamatFieldsGame& Neighbour() { return Game ? *Game : Alone; }

	/**
	 * A section, tree or gate has a new stage: 1 damaged, 2 broken, 0 whole again. Place is the foot that AddThing got.
	 * For OnBroke of HoamatDestruction and OnChanged of the damage list; twice the same does no harm.
	 */
	UFUNCTION(BlueprintCallable, Category = "Fields")
	void ThingChanged(FVector Place, int32 Stage, float Yaw);

	/** The same, by the number of AddThing. False: it is not near. */
	UFUNCTION(BlueprintCallable, Category = "Fields")
	bool ThingChangedById(int64 Id, int32 Stage, float Yaw);

	/** Asks for everything again, after a saved game was loaded */
	UFUNCTION(BlueprintCallable, Category = "Fields")
	void CompareAll();

	/** Everything around the viewer is there: for the end of a loading screen */
	UFUNCTION(BlueprintPure, Category = "Fields")
	bool IsSettled() const;

	/** Ground class at a place, for tyres, steps and grass: 0 no field, 1 soil under the plants, 2 grass lane, 3 headland, 4 field without rows, 5 wheel tracks */
	UFUNCTION(BlueprintPure, Category = "Fields")
	int32 GroundAt(FVector Place) const;

	UFUNCTION(BlueprintCallable, Category = "Fields")
	FHoamatFieldsCounts GetCounts();

	/** -1: as the neighbours say */
	UFUNCTION(BlueprintCallable, Category = "Fields")
	void ForceSeason(float Season);

	AHoamatFieldsView* GetView() const { return View; }

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override;

private:
	IHoamatFieldsGame Alone;
	IHoamatFieldsGame* Game = nullptr;

	UPROPERTY()
	TObjectPtr<AHoamatFieldsView> View;

	float Forced = -1, Last = 0, Worst = 0;
};
