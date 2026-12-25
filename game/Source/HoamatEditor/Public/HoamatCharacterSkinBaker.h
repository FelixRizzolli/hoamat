#pragma once

#include "CoreMinimal.h"
#include "HoamatSkinData.h"
#include "UObject/Object.h"
#include "HoamatCharacterSkinBaker.generated.h"

class UMetaHumanCharacter;
class USkeletalMesh;

/** The skin part of the bake, driven by bake_skin.py. Implemented in HoamatCharacterSkin.cpp. */
UCLASS()
class UHoamatSkinBaker : public UObject
{
	GENERATED_BODY()

public:
	/** Writes the skin tones of a grid and the attributes of the face textures into the log */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void Describe(UMetaHumanCharacter* Character);

	/** The skin tone the character has been committed with: colour adjustments and body maps */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static FHoamatSkinTone ReadTone(UMetaHumanCharacter* Character, float At, float U);

	/** Saves the face textures of the committed skin: the colour alone, or the normal, cavity and wrinkle maps */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static TMap<FName, UTexture2D*> SaveFaceMaps(UMetaHumanCharacter* Character, const FString& Folder, bool bColour);

	/** Gives a saved skin material its own parents, whose base material draws the ink and relief textures on top */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void AddOverlay(UMaterialInstanceConstant* Material, const FString& Folder);

	/** Gives the teeth material nodes that move single teeth and put gold or braces on them */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void AddTeeth(UMaterialInstanceConstant* Material, const USkeletalMesh* Face, const FString& Folder);

	/** Keeps the rest shape of the skin in the data, to place tattoos and marks by */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void SaveSurfaces(UHoamatSkinData* Data, USkeletalMesh* Face, USkeletalMesh* Body);
};
