#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HoamatCharacterBaker.generated.h"

class UGroomAsset;
class UMaterialInterface;
class UHoamatCharacterData;
class UMetaHumanCharacter;
class USkeletalMesh;

/**
 * Turns a sculptable character into assets that can change shape in the game.
 * A script sculpts the character to each slider end and calls Capture; Build then stores the differences
 * as morph targets and joint offsets. The character must be added for editing while this is used.
 */
UCLASS(BlueprintType)
class UHoamatCharacterBaker : public UObject
{
	GENERATED_BODY()

public:
	/** Remembers the current shape as the base and copies its meshes into the folder */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Start(UMetaHumanCharacter* InCharacter, const FString& Folder);

	/** Returns to the base shape */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	void Reset();

	/** Stores the current shape under a name, for example "weight_low" */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Capture(FName Name);

	/**
	 * Adds morph targets, builds garments and hair, and writes the data asset.
	 * The settings are the text of character.json.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	UHoamatCharacterData* Build(const FString& SettingsJson);

	/** Writes the triangles of the base face and body with their UVs, for painting textures */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool ExportUvs(const FString& File);

	/** The slot of a groom material cannot be set from a script */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void SetGroomMaterial(UGroomAsset* Groom, UMaterialInterface* Material);

	/** Problems and measures of the last calls */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	TArray<FString> GetLog() const { return Log; }

	struct FShape;
	struct FState;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> Face;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> Body;

	TSharedPtr<FState> State;
	TArray<FString> Log;
	FString OutFolder;

	bool Read(FShape& Shape);
};
