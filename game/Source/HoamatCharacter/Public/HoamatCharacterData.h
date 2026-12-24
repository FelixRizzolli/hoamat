#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HoamatCharacterData.generated.h"

class UAnimSequence;
class UGroomAsset;
class UGroomBindingAsset;
class UMaterialInterface;
class USkeletalMesh;

/** How one bone moves when a slider is at one of its ends, in the space of its parent */
USTRUCT()
struct FHoamatBoneOffset
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FName Bone;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FVector Translation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FQuat Rotation = FQuat::Identity;
};

/** One end of a slider: morph target on every mesh, plus the joints that go with it */
USTRUCT()
struct FHoamatSliderEnd
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Character")
	FName Morph;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TArray<FHoamatBoneOffset> FaceOffsets;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TArray<FHoamatBoneOffset> BodyOffsets;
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

	/** Used fully at Min */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd Low;

	/** Used fully at Max */
	UPROPERTY(VisibleAnywhere, Category = "Character")
	FHoamatSliderEnd High;
};

/** Everything a player has chosen. Small on purpose, so that it can go into a save game. */
USTRUCT(BlueprintType)
struct FHoamatLook
{
	GENERATED_BODY()

	/** Slider id to value. A missing slider has its default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	TMap<FName, float> Sliders;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	FLinearColor HairColour = FLinearColor(0.055f, 0.03f, 0.017f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	bool bHair = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Character")
	bool bJacket = true;
};

/** Assets and slider ranges of one base character, written by the bake */
UCLASS()
class HOAMATCHARACTER_API UHoamatCharacterData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Face;

	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Body;

	/** Follows the body pose. Body sections whose slot name starts with "under_jacket" are hidden while it is worn */
	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Jacket;

	UPROPERTY(EditAnywhere, Category = "Meshes")
	TObjectPtr<USkeletalMesh> Trousers;

	UPROPERTY(EditAnywhere, Category = "Hair")
	TObjectPtr<UGroomAsset> Hair;

	UPROPERTY(EditAnywhere, Category = "Hair")
	TObjectPtr<UGroomBindingAsset> HairBinding;

	UPROPERTY(EditAnywhere, Category = "Hair")
	TObjectPtr<UGroomAsset> Brows;

	UPROPERTY(EditAnywhere, Category = "Hair")
	TObjectPtr<UGroomBindingAsset> BrowBinding;

	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimSequence> Idle;

	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimSequence> Walk;

	UPROPERTY(EditAnywhere, Category = "Sliders")
	TArray<FHoamatSlider> Sliders;

	/** The slider with this id picks a colour along SkinTones instead of moving the shape */
	UPROPERTY(EditAnywhere, Category = "Sliders")
	FName SkinSlider = TEXT("skin");

	/** Light to dark, used as the "Tone" parameter of the skin materials */
	UPROPERTY(EditAnywhere, Category = "Sliders")
	TArray<FLinearColor> SkinTones;
};
