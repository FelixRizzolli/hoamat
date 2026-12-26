#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HoamatHairData.generated.h"

class UGroomAsset;
class UGroomBindingAsset;
class UMaterialInterface;
class UTexture;

/** One groom of the catalog on one face. Only soft references, so that just the chosen ones are in memory. */
USTRUCT(BlueprintType)
struct FHoamatHairAsset
{
	GENERATED_BODY()

	/** hair, beard, moustache, stubble, stubble_lip, brows, lashes or fuzz */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FName Slot;

	/** Option id of the catalog */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TSoftObjectPtr<UGroomAsset> Groom;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TSoftObjectPtr<UGroomBindingAsset> Binding;

	/** Which strands become highlights */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TSoftObjectPtr<UTexture> HighlightMask;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float HighlightRootDistance = 0;

	/** Width of the strands as a factor of what the groom has, for grooms that look too heavy or too faint */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float WidthScale = 1;

	/** Share of each strand that is drawn, from the root. Shorter strands stand off the skin less. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float LengthScale = 1;

	/** Self shadowing of the strands, 0 leaves it as it is */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float ShadowDensity = 0;
};

/** Where a hat ends, measured at the head in the rest pose: centimetres from the point between the eyes */
USTRUCT(BlueprintType)
struct FHoamatHatShape
{
	GENERATED_BODY()

	/** none, cap or brim */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FName Id;

	/** Height of the rim at the forehead */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float Front = 7;

	/** Height of the rim at the back of the head */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	float Back = 2;
};

/** Everything the hair of one person needs, written by bake_hair.py */
UCLASS(BlueprintType)
class HOAMATCHARACTER_API UHoamatHairData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TArray<FHoamatHairAsset> Assets;

	/** Slot to the id that "auto" stands for */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, FName> Defaults;

	/** Ids for FHoamatLook::HairStyle 0, 1, 2 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TArray<FName> FirstStyles;

	/** Material parameters laid over every groom of a slot, "" for all slots */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, float> Look;

	/** Values for light hair, blended in as the melanin goes down. Each one needs a value in Look too. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, float> LightLook;

	/** Single numbers of the colour rules, see "tune" in hair.json */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, float> Tune;

	/** Material of cards to the same material that cuts off what is above a hat */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, TObjectPtr<UMaterialInterface>> HatMaterials;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TArray<FHoamatHatShape> Hats;

	/** Hairstyle to the short one shown instead under a hat. A style that names itself fits under any hat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TMap<FName, FName> UnderHat;

	const FHoamatHairAsset* Find(FName Slot, FName Id) const
	{
		return Assets.FindByPredicate([&](const FHoamatHairAsset& Asset) { return Asset.Slot == Slot && Asset.Id == Id; });
	}
};
