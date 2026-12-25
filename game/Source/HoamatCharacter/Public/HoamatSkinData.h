#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HoamatSkinData.generated.h"

class UMaterialInterface;
class UTexture2D;

/** One step from very light to very dark. The game blends between two neighbours. */
USTRUCT(BlueprintType)
struct FHoamatSkinTone
{
	GENERATED_BODY()

	/** Place on the slider, 0 light to 1 dark */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	float At = 0;

	/** Colour adjustment of the body and chest maps */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	FVector Bias = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	FVector Gain = FVector::ZeroVector;

	/** Average colour of this skin, linear */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	FLinearColor Colour = FLinearColor::White;

	/** Multipliers that make this tone warmer or cooler */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	FLinearColor Warm = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	FLinearColor Cool = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TObjectPtr<UTexture2D> BodyColour;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TObjectPtr<UTexture2D> ChestColour;
};

/** One face texture to choose, loaded only while it is worn */
USTRUCT(BlueprintType)
struct FHoamatFaceVariant
{
	GENERATED_BODY()

	/** Colour, one per tone */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TArray<TSoftObjectPtr<UTexture2D>> Colours;

	/** Material parameter to texture: normal, cavity and wrinkle maps */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TMap<FName, TSoftObjectPtr<UTexture2D>> Maps;

	/** Depth of the normal map, below 1 calms a face with hard ridges */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	float Relief = 1;
};

/** The skin surface of one mesh in its rest shape, to draw tattoos and marks into its texture space */
USTRUCT()
struct FHoamatSkinSurface
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FVector3f> Positions;

	UPROPERTY()
	TArray<FVector3f> Normals;

	UPROPERTY()
	TArray<FVector2f> Uvs;

	UPROPERTY()
	TArray<int32> Triangles;
};

/** Skin, eyes, make-up and tattoos of one base character, written by bake_skin.py */
UCLASS(BlueprintType)
class HOAMATCHARACTER_API UHoamatSkinData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Light to dark */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TArray<FHoamatSkinTone> Tones;

	/** In the order of the options of skin_face */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TArray<FHoamatFaceVariant> Faces;

	/** Face material slot to material: skin per level of detail, eyes, teeth */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TMap<FName, TObjectPtr<UMaterialInterface>> FaceMaterials;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TObjectPtr<UMaterialInterface> BodyMaterial;

	/** The materials that draw into the textures of one character: blend, eyemask, stamp, relief, liner */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TMap<FName, TObjectPtr<UMaterialInterface>> Tools;

	/** Tattoo designs, marks, make-up shapes and iris patterns by name */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TMap<FName, TSoftObjectPtr<UTexture2D>> Textures;

	UPROPERTY()
	FHoamatSkinSurface Head;

	UPROPERTY()
	FHoamatSkinSurface Body;
};
