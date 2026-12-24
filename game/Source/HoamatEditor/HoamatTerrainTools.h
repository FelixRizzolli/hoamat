#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "HoamatTerrainTools.generated.h"

class ALandscape;

/** Terrain functions for the import scripts that the engine does not offer to Python. */
UCLASS()
class UHoamatTerrainTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Cuts holes into the terrain: white pixels of an 8 bit image with one pixel per terrain point.
	 * Replaces all earlier holes of that edit layer. Returns the number of points cut, or -1 on errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hoamat")
	static int32 ImportHoles(ALandscape* Landscape, FName EditLayer, const FString& File);
};
