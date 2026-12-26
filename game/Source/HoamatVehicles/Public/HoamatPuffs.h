#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "HoamatPuffs.generated.h"

/** One kind of cloud: how big, how long, how it moves */
struct FHoamatPuff
{
	FLinearColor Colour = FLinearColor(.5f, .5f, .5f, .5f);
	/** Light of its own, for flames */
	float Glow = 0;
	float Life = 2;
	/** cm, at the beginning and at the end */
	float SizeFrom = 20;
	float SizeTo = 120;
	/** cm/s upwards, on top of the given velocity that air slows down */
	float Rise = 80;
};

/** Smoke, steam, fire and dust out of simple pictures that face the camera. Costs nothing while empty. */
UCLASS()
class HOAMATVEHICLES_API UHoamatPuffs : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UHoamatPuffs();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

	/** World position in cm, velocity in cm/s. Old ones make room when there are too many. */
	void Emit(const FHoamatPuff& Kind, const FVector& Location, const FVector& Velocity);

private:
	struct FLiving
	{
		FHoamatPuff Kind;
		FVector Location;
		FVector Velocity;
		float Age;
		float Turn;
	};
	TArray<FLiving> Living;
};
