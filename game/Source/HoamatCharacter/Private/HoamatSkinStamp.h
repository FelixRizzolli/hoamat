#pragma once

#include "CoreMinimal.h"
#include "Engine/Canvas.h"

class UMaterialInterface;
class UTextureRenderTarget2D;
class USkeletalMesh;
struct FHoamatSkinSurface;
class FJsonObject;

/** Points of the rest pose that marks are placed by */
struct FHoamatSkinAnchors
{
	/** Bone name to place, body and face together */
	TMap<FName, FVector> Bones;
	/** Between the eyes, and the distance of the eyes */
	FVector Face = FVector::ZeroVector;
	float EyeDistance = 6.3f;

	void Read(const USkeletalMesh* Body, const USkeletalMesh* Face);
};

/** Where a picture sits on the skin: flat like a slide projector, or wrapped round a tube such as an arm */
struct FHoamatProjection
{
	bool bTube = false;
	/** Flat: the middle of the picture. Tube: a point of the axis where angle and height count from. */
	FVector Origin = FVector::ZeroVector;
	/** Down in the picture, which for a tube is its axis */
	FVector Down = FVector(0, 0, -1);
	/** Flat: towards the viewer. Tube: where angle 0 looks. */
	FVector Front = FVector(0, 1, 0);
	/** Size of the picture in cm */
	FVector2D Size = FVector2D(10, 10);
	/** Turn of the picture in its plane, radians */
	float Turn = 0;
	/** Flat: how far skin may be off the plane. Tube: how far from the axis. */
	float Reach = 8;
	/** Tube: radius that turns angle into cm */
	float Radius = 5;
	/** Tube: angle of the middle of the picture */
	float Angle = 0;
	/** Tube: the picture goes all the way round, this many times */
	int32 Repeat = 0;
	/** Flat: how much the skin has to face the viewer, -1 to 1 */
	float Facing = 0.15f;

	static FHoamatProjection Flat(const FVector& Origin, const FVector& Front, const FVector2D& Size, float Turn, float Reach);
};

namespace HoamatSkinStamp
{
	/** The triangles of the skin the picture covers, in the texture space of the mesh. Safe on any thread. */
	TArray<FCanvasUVTri> Project(const FHoamatSkinSurface& Surface, const FHoamatProjection& Projection, const FVector2D& Pixels);

	/** Draws such triangles into a texture */
	void Draw(UObject* World, UTextureRenderTarget2D* Target, UMaterialInterface* Material, const TArray<FCanvasUVTri>& Triangles);

	/** The option of a catalog entry as it stands in the file, for the values the interface does not need */
	TSharedPtr<FJsonObject> Option(const TCHAR* File, FName Entry, FName Id);
}
