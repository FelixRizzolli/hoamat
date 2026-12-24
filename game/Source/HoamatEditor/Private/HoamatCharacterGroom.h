#pragma once

#include "CoreMinimal.h"
#include "MeshDescription.h"

class FJsonObject;
class UGroomAsset;

/** Strand hair grown on the face mesh, so that it can be bound to it */
namespace HoamatGroom
{
	UGroomAsset* Scalp(const FMeshDescription& Face, const FVector3f& Eyes, const FJsonObject& Settings, UPackage* Package, const TCHAR* Name, TArray<FString>& Log);
	UGroomAsset* Brows(const FMeshDescription& Face, const FVector3f& Eyes, const FJsonObject& Settings, UPackage* Package, const TCHAR* Name, TArray<FString>& Log);
}
