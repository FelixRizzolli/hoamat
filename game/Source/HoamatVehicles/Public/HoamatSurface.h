#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatSurface.generated.h"

struct FHitResult;
class UMaterialInterface;

/** What the ground is made of. New ones only at the end: the numbers are saved in assets. */
UENUM(BlueprintType)
enum class EHoamatSurface : uint8
{
	Asphalt, Concrete, Setts, Gravel, Dirt, Mud, Grass, Forest, Rock, Sand, Snow, Ice, Water, Wood, Metal, Count UMETA(Hidden)
};

/** How one surface feels to a tyre. From Content/Python/surfaces.json. */
USTRUCT(BlueprintType)
struct FHoamatSurfaceRow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	EHoamatSurface Surface = EHoamatSurface::Asphalt;

	/** Grip compared with dry asphalt */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	float Dry = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	float Wet = 0.75f;

	/** Grip of a sliding tyre as a part of the best grip */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	float Slide = 0.8f;

	/** How much more slip than on asphalt the best grip needs */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	float Slip = 1;

	/** Extra rolling resistance */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	float Rolling = 0;

	/** Tyres with coarse tread are better here */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	bool bLoose = false;

	/** A material with one of these words in its name is this surface */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	TArray<FString> Materials;
};

UCLASS(BlueprintType)
class HOAMATVEHICLES_API UHoamatSurfaceTable : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	TArray<FHoamatSurfaceRow> Rows;
};

/** Grip under one wheel, weather included */
struct FHoamatGrip
{
	EHoamatSurface Surface = EHoamatSurface::Asphalt;
	float Grip = 1;
	float Slide = 0.8f;
	float Slip = 1;
	float Rolling = 0;
	float Loose = 0;
};

/** River, lake or pool at a place */
struct FHoamatWater
{
	/** Of the surface, cm */
	float Height = 0;
	/** From the surface to the bed, cm */
	float Depth = 0;
	/** cm/s, world axes */
	FVector Flow = FVector::ZeroVector;
};

/**
 * Knows what the ground is made of and what the weather does to it. For tyres, footsteps and sounds.
 * The sky system calls SetWeather.
 */
UCLASS()
class HOAMATVEHICLES_API UHoamatGround : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintPure, Category = "Ground", meta = (WorldContext = "Context"))
	static UHoamatGround* Get(const UObject* Context);

	/**
	 * Surface at a hit. First the physical material (its SurfaceType minus 1 is the number in
	 * EHoamatSurface), then the name of the material of the hit triangle. Trace with bTraceComplex and
	 * bReturnFaceIndex for that.
	 */
	EHoamatSurface SurfaceAt(const FHitResult& Hit);

	/** Same with wetness, snow and ice on it */
	FHoamatGrip GripAt(const FHitResult& Hit);

	/** All 0..1: water on the roads, ground covered with snow, ground frozen */
	UFUNCTION(BlueprintCallable, Category = "Ground")
	void SetWeather(float InWetness, float InSnow, float InIce);

	/** Instead of SetWeather, when it differs from place to place: wetness, snow and ice as X, Y, Z. Called for every wheel. */
	TFunction<FVector(const FVector& Place)> WeatherAt;

	/** Rivers and lakes, filled by whoever builds them. False where there is no water. Called for every moving vehicle in every frame. */
	TFunction<bool(const FVector& Place, FHoamatWater& Water)> WaterAt;

	/** A pool without a function of its own: everything in the box up to its top is water */
	UFUNCTION(BlueprintCallable, Category = "Ground")
	void AddPool(FBox Area, FVector Flow);

	bool FindWater(const FVector& Place, FHoamatWater& Water) const;

	UFUNCTION(BlueprintPure, Category = "Ground")
	float GetWetness() const { return Wetness; }

	UFUNCTION(BlueprintPure, Category = "Ground")
	float GetSnow() const { return Snow; }

	UFUNCTION(BlueprintPure, Category = "Ground")
	float GetIce() const { return Ice; }

private:
	const FHoamatSurfaceRow& Row(EHoamatSurface Surface) const;
	EHoamatSurface FromName(const UMaterialInterface* Material);

	FHoamatSurfaceRow Table[static_cast<int32>(EHoamatSurface::Count)];
	TMap<TWeakObjectPtr<const UMaterialInterface>, EHoamatSurface> Known;
	TArray<TPair<FBox, FVector>> Pools;
	float Wetness = 0;
	float Snow = 0;
	float Ice = 0;
};
