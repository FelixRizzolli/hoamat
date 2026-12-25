#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "HoamatClothesData.generated.h"

class USkeletalMesh;

/** One piece of clothing made for one person */
USTRUCT(BlueprintType)
struct FHoamatGarment
{
	GENERATED_BODY()

	/** Option id of the catalog entry clothes_<slot> */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	FName Id;

	/** legs, top, shoes ... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	FName Slot;

	/** What has a higher number is worn over the rest */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	int32 Layer = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	TSoftObjectPtr<USkeletalMesh> Mesh;

	/** How far the soles lift the person, in cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	float Lift = 0;

	/** For hats: cap or brim, for the hair below it */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	FName Hat;
};

/** All clothes of one person. Hangs on the body mesh, so that it is cooked with it. */
UCLASS(BlueprintType)
class HOAMATCHARACTER_API UHoamatClothesData : public UAssetUserData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothes")
	TArray<FHoamatGarment> Garments;
};
