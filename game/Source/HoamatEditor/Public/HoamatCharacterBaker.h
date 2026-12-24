#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HoamatCharacterBaker.generated.h"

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
	 * Adds morph targets, moves the garments onto the body and writes the data asset.
	 * The settings are the text of character.json for one person.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	UHoamatCharacterData* Build(const FString& SettingsJson);

	/** Puts the MetaHuman skin, eye and teeth materials with their textures on the edited character */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void ShowSkin(UMetaHumanCharacter* InCharacter);

	/**
	 * Saves the materials the edited character wears now, with the textures made for it, as assets.
	 * Returns them by slot name; the body material is under "body".
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static TMap<FName, UMaterialInterface*> SaveSkin(UMetaHumanCharacter* InCharacter, const FString& Folder, const FString& Suffix);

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
