#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatTrafficBox.generated.h"

class UBoxComponent;

/**
 * Physics for a vehicle of the traffic that has no drivable model yet: an invisible box with its size and
 * mass. The traffic draws the simple model where the box is.
 */
UCLASS(Transient, NotPlaceable)
class AHoamatTrafficBox : public AActor
{
	GENERATED_BODY()

public:
	AHoamatTrafficBox();

	void SetUp(const FVector& Size);

	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;
};
