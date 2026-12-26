#pragma once

#include "CoreMinimal.h"
#include "SceneView.h"
#include "Widgets/SLeafWidget.h"

class AHoamatCharacter;
class FHoamatCreatorModel;
class USkeletalMeshComponent;
struct FHoamatEntry;
struct FHoamatPickMesh;

/**
 * Sculpting on the person: which part is under the mouse, and which slider values make it follow a drag.
 * The mapping of parts to sliders is Catalog/Creator/sculpt.json. All screen places are viewport pixels.
 */
class FHoamatSculptor
{
public:
	struct FRegion
	{
		FName Id;
		float Radius = 1;
		/** Pipes between two places, a ball when they are the same: bone and offset in cm */
		struct FPoint { FName Bone; FVector3f Offset = FVector3f::ZeroVector; };
		TArray<TPair<FPoint, FPoint>> At;
		FName Across;
		FName Up;
		FName Depth;
	};

	struct FHit
	{
		/** 0 the head, 1 the body */
		int32 Mesh = 0;
		int32 Triangle = INDEX_NONE;
		FVector3f Share = FVector3f::ZeroVector;
		float Distance = 0;
		int32 Region = INDEX_NONE;
		/** On the right half of the person */
		bool bRight = false;
		/** Sign that triangles turned to the viewer have, in the space of the mesh */
		float Facing = 1;
		FVector3f Place = FVector3f::ZeroVector;

		bool IsValid() const { return Triangle != INDEX_NONE; }
	};

	explicit FHoamatSculptor(TSharedRef<FHoamatCreatorModel> InModel);

	/** The part of the person at a pixel. Takes well under a millisecond. */
	FHit Pick(const FVector2D& Pixel);
	/** Name of the part, none for skin that belongs to no part */
	FName RegionOf(const FHit& Hit) const { return Hit.Region == INDEX_NONE ? NAME_None : Regions[Hit.Region].Id; }
	/** Where the point of the shaped skin next to a hit is on the screen now */
	bool ScreenOf(const FHit& Hit, FVector2D& Out);
	/** Where a bone is on the screen, false behind the camera */
	bool ScreenOfBone(FName Bone, FVector2D& Out) const;

	/** Triangles of the part under the hit, as pixels with the strength of the tint from 0 to 1 */
	void Highlight(const FHit& Hit, bool bBothSides, TArray<FVector2D>& Points, TArray<float>& Strength, TArray<uint32>& Triangles);

	bool BeginDrag(const FHit& Hit, const FVector2D& Pixel);
	/** Sets the sliders so that the grabbed point follows the mouse as closely as their limits allow */
	void Drag(const FVector2D& Pixel);
	void EndDrag();
	bool IsDragging() const { return Sliders.Num() > 0; }
	/** The sliders of the drag, the one changed most first */
	TArray<const FHoamatEntry*> Dragged() const;
	float ValueOf(const FHoamatEntry& Entry) const;

	/** How much the longest edge of the pick meshes grew by the pose, in cm. Much means that a bone is in a wrong place. */
	float Stretch();

	double LastPickMs = 0;

private:
	/** A pick mesh as it is shaped and posed now */
	struct FShaped
	{
		const FHoamatPickMesh* Source = nullptr;
		const USkeletalMeshComponent* Component = nullptr;
		/** Points with the morph targets, redone when the shape changes */
		TArray<FVector3f> Morphed;
		int32 Revision = -1;
		TArray<FVector3f> Posed;
		TArray<FMatrix44f> Bones;
		uint64 Frame = 0;
		/** Strongest part of each point and how strong, and every part's strength */
		TArray<int16> Region;
		TArray<TArray<float>> Strength;
	};

	struct FSlider
	{
		const FHoamatEntry* Entry = nullptr;
		/** How far the grabbed point goes on the screen for a value of 1 above and below the middle */
		FVector2D High = FVector2D::ZeroVector;
		FVector2D Low = FVector2D::ZeroVector;
		float Start = 0;
		float Value = 0;
		/** Bits: across, up, depth */
		int32 Roles = 0;
		bool bSolved = false;
	};

	TSharedRef<FHoamatCreatorModel> Model;
	TArray<FRegion> Regions;
	FShaped Meshes[2];

	TArray<FSlider> Sliders;
	FVector2D DragFrom = FVector2D::ZeroVector;
	bool bDragRight = false;
	float DragOutward = 1;
	/** Smallest way in pixels that a slider of this drag has to move the point to be followed */
	double Least = 4;
	bool bFromSide = false;
	/** Role bit of the way the drag goes, 0 as long as it is too short to tell */
	int32 Meant = 0;

	AHoamatCharacter* Character() const;
	bool Update();
	void Weigh(FShaped& Mesh) const;
	bool Projection(FMatrix& Matrix, FIntRect& Rect) const;
};

DECLARE_DELEGATE_OneParam(FHoamatSculptDrag, float);
DECLARE_DELEGATE_OneParam(FHoamatSculptShow, const FHoamatEntry*);

/**
 * Everything beside the menus: the part under the mouse lights up and can be dragged, and beside the person,
 * or with the right button, the person is turned and tilted.
 */
class SHoamatSculptArea : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatSculptArea) {}
		SLATE_EVENT(FHoamatSculptDrag, OnTurn)
		SLATE_EVENT(FHoamatSculptDrag, OnTilt)
		SLATE_EVENT(FHoamatSculptDrag, OnZoom)
		/** A slider was changed here */
		SLATE_EVENT(FHoamatSculptShow, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FHoamatCreatorModel> InModel);

	bool IsOn() const { return bOn; }
	void SetOn(bool bNew);
	FHoamatSculptor& GetSculptor() { return Sculptor.GetValue(); }
	const FHoamatSculptor::FHit& GetHover() const { return Hover; }
	/** Between viewport pixels and Slate screen places */
	FVector2D ToScreen(const FVector2D& Pixel) const;

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual void Tick(const FGeometry& Geometry, const double Time, const float DeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;

private:
	TSharedPtr<FHoamatCreatorModel> Model;
	TOptional<FHoamatSculptor> Sculptor;
	FHoamatSculptDrag OnTurn;
	FHoamatSculptDrag OnTilt;
	FHoamatSculptDrag OnZoom;
	FHoamatSculptShow OnChanged;

	bool bOn = true;
	/** Turning the person with a button held */
	bool bTurning = false;
	bool bOver = false;
	FVector2D Last = FVector2D::ZeroVector;
	FVector2D Mouse = FVector2D::ZeroVector;
	FHoamatSculptor::FHit Hover;
	/** The hit the drag began with, its part stays lit */
	FHoamatSculptor::FHit Grabbed;

	// the highlight of this frame
	TArray<FVector2D> Points;
	TArray<float> Strength;
	TArray<uint32> Triangles;

	FVector2D PixelOf(const FVector2D& ScreenPlace) const;
	void StopDrag();
};
