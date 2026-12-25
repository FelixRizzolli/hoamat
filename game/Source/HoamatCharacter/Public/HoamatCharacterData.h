#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HoamatCharacterData.generated.h"

class UAnimSequence;
class UGroomAsset;
class UGroomBindingAsset;
class UHoamatSkinData;
class UMaterialInterface;
class USkeletalMesh;

/**
 * How joints move when a slider is at one of its ends, in the space of their parents. Parallel arrays,
 * as there are many ends and many joints, and only the joints that really move are listed.
 */
USTRUCT()
struct FHoamatJoints
{
	GENERATED_BODY()

	/** Index in the skeleton of the mesh */
	UPROPERTY()
	TArray<uint16> Bones;

	UPROPERTY()
	TArray<FVector3f> Moves;

	/** Rotation vector, radians. Small, so that several can be added. */
	UPROPERTY()
	TArray<FVector3f> Turns;
};

/** One end of a slider: a morph target on every mesh it changes, plus the joints that go with it */
USTRUCT()
struct FHoamatSliderEnd
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FName Morph;

	UPROPERTY()
	FHoamatJoints Face;

	UPROPERTY()
	FHoamatJoints Body;
};

USTRUCT()
struct FHoamatSlider
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Character")
	FName Id;

	UPROPERTY(EditAnywhere, Category = "Character")
	FString Label;

	UPROPERTY(EditAnywhere, Category = "Character")
	float Min = -1;

	UPROPERTY(EditAnywhere, Category = "Character")
	float Max = 1;

	UPROPERTY(EditAnywhere, Category = "Character")
	float Default = 0;

	/** Sliders with the same name here pull at the same place. Their weights are scaled so that the sum stays below the limit. */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FName Shared;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	float SharedLimit = 0;

	/** Used fully at Min */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd Low;

	/** Used fully at Max */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd High;

	/**
	 * Only for sliders whose two sides can differ: Low and High then hold the left half of the person,
	 * these the right half. With the same value on both they add up to the whole.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd LowRight;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd HighRight;

	bool HasSides() const { return !LowRight.Morph.IsNone() || !HighRight.Morph.IsNone(); }
};

/** How one morph target moves the points of a pick mesh */
USTRUCT()
struct FHoamatPickMorph
{
	GENERATED_BODY()

	UPROPERTY()
	FName Morph;

	UPROPERTY()
	TArray<uint16> Points;

	/** The delta of the morph target, without what the joints do */
	UPROPERTY()
	TArray<FVector3f> Moves;

	/** How far the point of the skin really goes, joints included */
	UPROPERTY()
	TArray<FVector3f> Full;
};

/**
 * A coarse copy of a mesh that stays readable in the game, so that the mouse can be matched with the skin
 * as it is shaped: the game throws the points of the drawn mesh away once they are on the graphics card.
 */
USTRUCT()
struct FHoamatPickMesh
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FVector3f> Points;

	UPROPERTY()
	TArray<uint16> Triangles;

	/** Four per point, indices in the skeleton of the mesh, and their share of 255 */
	UPROPERTY()
	TArray<uint16> Bones;

	UPROPERTY()
	TArray<uint8> Weights;

	UPROPERTY()
	TArray<FHoamatPickMorph> Morphs;
};

/** A groom with its binding to one face */
USTRUCT(BlueprintType)
struct FHoamatGroom
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character")
	TObjectPtr<UGroomAsset> Groom;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character")
	TObjectPtr<UGroomBindingAsset> Binding;
};

/** The materials of one skin tone */
USTRUCT(BlueprintType)
struct FHoamatSkin
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character")
	TObjectPtr<UMaterialInterface> Body;

	/** Face material slot name to material: skin per LOD, eyes, teeth */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character")
	TMap<FName, TObjectPtr<UMaterialInterface>> Face;
};

/** Everything a player has chosen. Small on purpose, so that it can go into a save game. */
USTRUCT(BlueprintType)
struct FHoamatLook
{
	GENERATED_BODY()

	/** Which base body, an index into the people of the character */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	int32 Person = 0;

	/** Slider id to value. A missing slider has its default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	TMap<FName, float> Sliders;

	/** Catalog entry to the id of the chosen option */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	TMap<FName, FName> Choices;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	TMap<FName, FLinearColor> Colours;

	/** Index into the hair styles, -1 for none */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	int32 HairStyle = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	bool bBeard = false;

	/** 0 is white or grey, 1 black */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	float HairMelanin = 0.55f;

	/** 0 ash, 1 ginger */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	float HairRedness = 0.3f;

	/** Colour laid over the natural one, white leaves it alone */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	FLinearColor HairDye = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	bool bTop = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	bool bBottom = true;
};

/** Assets and slider ranges of one base character, written by the bake */
UCLASS(BlueprintType)
class HOAMATCHARACTER_API UHoamatCharacterData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Man or Woman, as the catalog names them */
	UPROPERTY(EditAnywhere, Category = "Character")
	FName Id;

	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Face;

	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Body;

	/** Follows the body pose. Body sections whose slot name starts with "under_top" are hidden while it is worn */
	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Top;

	/** The same for "under_bottom" */
	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Bottom;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TArray<FHoamatGroom> HairStyles;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FHoamatGroom Beard;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FHoamatGroom Brows;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	FHoamatGroom Lashes;

	/** A UHoamatHairData with every hair of the catalog, written by bake_hair.py */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair")
	TObjectPtr<UDataAsset> Hair;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TObjectPtr<UAnimSequence> Idle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TObjectPtr<UAnimSequence> Walk;

	UPROPERTY(EditAnywhere, Category = "Sliders")
	TArray<FHoamatSlider> Sliders;

	/** For picking with the mouse, one for the head and one for the body */
	UPROPERTY()
	FHoamatPickMesh PickFace;

	UPROPERTY()
	FHoamatPickMesh PickBody;

	/** The slider with this id steps through Skins instead of moving the shape */
	UPROPERTY(EditAnywhere, Category = "Sliders")
	FName SkinSlider = TEXT("skin");

	/** Skin, eyes, make-up and tattoos, written by bake_skin.py */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TObjectPtr<UHoamatSkinData> SkinData;

	/** Light to dark */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skin")
	TArray<FHoamatSkin> Skins;
};
