#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HoamatCharacterClothesBaker.generated.h"

class UHoamatCharacterData;
class UHoamatClothesData;
class USkeletalMesh;

/**
 * The way between the baked people and the garments modelled outside the engine (tools/clothes).
 * ExportBody writes the skin with its bones; Import turns the modelled garments into skeletal meshes that
 * follow every morph target of body and face, whoever made it.
 */
UCLASS()
class UHoamatCharacterClothesBaker : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Body and the skin of the head as one surface: points, triangles, skin weights, bones */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static bool ExportBody(UHoamatCharacterData* Data, const FString& File);

	/**
	 * Makes one skeletal mesh per garment of the file in the folder, adds the morph targets that draw in what
	 * lies under a garment, and returns the list that hangs on the body. The caller fills and saves it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static UHoamatClothesData* Import(UHoamatCharacterData* Data, const FString& File, const FString& Folder, TMap<FName, USkeletalMesh*>& Meshes);
};
