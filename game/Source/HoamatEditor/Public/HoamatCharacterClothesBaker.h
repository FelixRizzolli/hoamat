#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HoamatCharacterClothesBaker.generated.h"

class UHoamatCharacterData;
class UHoamatClothesData;
class USkeletalMesh;

/**
 * The way between the baked people and the garments modelled outside the engine (tools/clothes).
 * ExportBody writes the skin with its bones; Import turns the modelled garments into skeletal meshes.
 * UHoamatCharacterBaker::Follow then lets them follow the sliders.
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

	/**
	 * After Follow, for loose cloth: each point moves towards the smooth average of the offsets around it, taken
	 * from Source (the mesh itself or the garment below), by its share in Loose. So stripes stay straight and hems
	 * clean. Loose is per point of the finest level of detail, Sigma the radius of the average in cm.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static bool Calm(USkeletalMesh* Mesh, USkeletalMesh* Source, const TArray<float>& Loose, float Sigma);

	/**
	 * After Follow, for hard things like glasses: the points of one group only move, grow and turn together, as
	 * fitted to their offsets; Weights says which points must stay in place. Group -1 is left alone.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static bool Stiffen(USkeletalMesh* Mesh, const TArray<int32>& Groups, const TArray<float>& Weights);
};
