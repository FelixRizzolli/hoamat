#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HoamatCharacterBaker.generated.h"

class UMaterialInterface;
class UHoamatCharacterData;
class UMetaHumanCharacter;
class USkeletalMesh;
struct FMeshDescription;

/**
 * Turns a sculptable character into assets that can change shape in the game. See docs/character.md.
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
	 * Stores a slider end without sculpting: what hangs on these bones of the body grows by the factor,
	 * for hands and feet, which no body measurement changes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Grow(FName Name, const TArray<FName>& Bones, float Factor);

	/**
	 * Presses a groove into the skin of the face of a captured end, or raises a ridge with a negative depth:
	 * for folds no handle of the face model can make. The line is followed as seen from the front, in cm,
	 * and is repeated on the other side of the face.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Crease(FName Name, const TArray<FVector>& Line, float Depth, float Width);

	/**
	 * Pushes the front of the body of a captured end out around a bone, as a soft bump: for a belly, which
	 * the body measurements can only make wider all around. Offset is from the bone, in cm.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Swell(FName Name, FName Bone, FVector Offset, float RadiusX, float RadiusZ, float Depth);

	/**
	 * Waits for the meshes being built, throws away what nothing uses any more and logs how much memory
	 * the process takes. A bake does not return to the editor, so nothing of this happens by itself.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static void Tidy(const FString& Stage);

	/** The ends of these sliders become two morph targets each, one for either half of the person */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	void Split(const TArray<FName>& Sliders);

	/**
	 * Adds morph targets, moves the garments onto the body and writes the data asset.
	 * The settings are the text of character.json for one person.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	UHoamatCharacterData* Build(const FString& SettingsJson);

	/**
	 * Writes what Follow needs to a file: the skin and the joints at every slider end. With LoadEnds, clothes
	 * can be made again for a person that is there already, without sculpting it for ten minutes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool SaveEnds(const FString& File);

	/** Instead of Start and Capture. Afterwards only Follow, GetEnds and GetSkin work. */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool LoadEnds(UHoamatCharacterData* Data, const FString& File);

	/** Names of the captured slider ends, "<slider>_low" or "<slider>_high". These are the morph target names. */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	TArray<FName> GetEnds() const;

	/**
	 * Lets any skeletal mesh follow the sliders, for example hair cards, a hat or a jacket. It has to be
	 * modelled to fit the base shape of this person and to be skinned to bones with the names of the body's.
	 * Each point is tied to the nearest skin of body or head, and gets one morph target per slider end.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	bool Follow(USkeletalMesh* Mesh);

	/**
	 * The skin of one captured shape as one surface, body and head together, NAME_None for the base.
	 * The vertex ids are the same in all shapes, so a point tied to one triangle stays on it.
	 */
	bool GetSkin(FName End, FMeshDescription& Out) const;

	/** Where the handles of the face model are and how far each may go, and the face landmarks, as text */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static FString DescribeFace(UMetaHumanCharacter* InCharacter);

	/**
	 * Changes the face of the edited character. A list of
	 * {"gizmo": 3, "move": [x,y,z], "turn": [x,y,z], "scale": 0.1, "symmetric": true} and
	 * {"landmarks": [1,2], "move": [x,y,z], "widen": 0.5, "symmetric": false}.
	 * Positions are in cm. "widen" is away from the middle of the face, "scale" is added to the current scale.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static bool SculptFace(UMetaHumanCharacter* InCharacter, const FString& OperationsJson);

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
