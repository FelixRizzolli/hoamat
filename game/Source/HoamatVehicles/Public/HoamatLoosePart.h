#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatLoosePart.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

/** A door or bumper that lies around after a crash. Goes away after a while when nobody looks. */
UCLASS()
class HOAMATVEHICLES_API AHoamatLoosePart : public AActor
{
	GENERATED_BODY()

public:
	AHoamatLoosePart();

	/** Takes over the look of these meshes (the first one gives the size) and flies on with this velocity */
	void SetUp(const TArray<UStaticMeshComponent*>& Meshes, float Mass, const FVector& Velocity, const FVector& Spin);

private:
	UFUNCTION()
	void TryToVanish();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> Box;

	FTimerHandle Timer;
};
