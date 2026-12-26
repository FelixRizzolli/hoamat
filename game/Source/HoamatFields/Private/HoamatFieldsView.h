#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Actor.h"
#include "HoamatFieldsCore.h"
#include "HoamatFieldsGame.h"
#include "Tasks/Task.h"
#include "HoamatFieldsView.generated.h"

class FFieldsCardBuffers;
class UHoamatFieldsCards;
class UHoamatFieldsSubsystem;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialParameterCollection;
class UStaticMesh;
class UTexture2D;
class UTextureRenderTarget2D;
struct FHoamatFieldsCounts;

/** Reads the tiles in the background, builds what is drawn, and puts it into the world with a small piece of each frame */
UCLASS(NotPlaceable, Transient)
class AHoamatFieldsView : public AActor
{
	GENERATED_BODY()

public:
	AHoamatFieldsView();

	/** Reads fields.json and the lists of the packs. False: there are no fields. */
	bool Init(UHoamatFieldsSubsystem& InOwner);
	void Step(float DeltaSeconds, float Season);
	/** Waits for the jobs, before the world goes */
	void Finish();

	void Changed(const FVector& Place, const FFieldsWound& Wound);
	bool ChangedById(int64 Id, const FFieldsWound& Wound);
	void CompareAll();
	bool IsSettled() const;
	int32 GroundAt(const FVector& Place) const;
	void Count(FHoamatFieldsCounts& Out) const;

	/** For tests and pictures: looks from here instead of from the camera */
	TOptional<FVector> Eye;

	const FFieldsCatalog& GetCatalog() const { return *Catalog; }
	/** Highest error of the ground between its points against the terrain itself, in metres, for the tests */
	float CheckGround() const;
	/** Foot in cm of a section with this thing kind that can break now; false if there is none */
	bool FindThing(FName Kind, FVector& Foot, float& Yaw) const;

private:
	template <class T>
	using TShared = TSharedPtr<T, ESPMode::ThreadSafe>;

	/** A mesh, and how it is brought to the size of the type if it is only a stand-in */
	struct FMesh
	{
		UStaticMesh* Mesh = nullptr;
		FTransform Local;
		bool bStandIn = false;
	};
	/** What the jobs need to know about the meshes */
	struct FLocals
	{
		TArray<bool> bThere;
		TArray<FTransform> Local;
	};
	/** A season that is being made ready */
	struct FDressing
	{
		TShared<FFieldsCards> Cards;
		TShared<FLocals> Locals;
		TMap<int32, FMesh> Meshes;
		int32 Next = 0, Missing = 0;
	};
	struct FRef
	{
		int32 Batch = INDEX_NONE, Item = INDEX_NONE;
	};
	struct FBatch
	{
		int32 Key = 0;
		TArray<FTransform> At;
		TArray<float> Data;
	};
	struct FResult
	{
		bool bGood = false;
		TShared<FFieldsTile> Tile;
		TArray<uint8> PackedGround;
		TArray<FBatch> Batches;
		/** For every mesh of the groups of the cell, in their order */
		TArray<FRef> Refs;
		TMap<int32, int32> FirstRef;
		TShared<FFieldsCardBuffers> Cards;
		FVector Middle = FVector::ZeroVector;
		int32 Triangles = 0;
	};
	struct FJob
	{
		UE::Tasks::TTask<TShared<FResult>> Task;
		FFieldsOrder Order;
	};
	/** What is drawn of one cell or of a whole tile */
	struct FPart
	{
		TArray<UInstancedStaticMeshComponent*> Meshes;
		TArray<int32> Keys;
		TArray<FRef> Refs;
		TMap<int32, int32> FirstRef;
		UHoamatFieldsCards* Cards = nullptr;
		int32 Triangles = 0;
		uint32 Serial = 0;
	};
	struct FTile
	{
		int32 Place = 0;
		FFieldsPack::FEntry Entry;
		TShared<FFieldsTile> Data;
		TShared<FFieldsGround> Ground;
		TArray<uint8> PackedGround, Classes;
		TMap<int32, FPart> Parts;
		/** Things of each cell, by group; the cell is there as soon as it was asked for */
		TMap<int32, TMap<int32, int32>> Things;
	};
	struct FApply
	{
		TShared<FResult> Result;
		FFieldsOrder Order;
		FPart Part;
		int32 Next = 0;
	};
	struct FMoving
	{
		int32 Tile = 0, Part = 0, Group = 0;
		uint32 Serial = 0;
		FFieldsWound Wound;
		uint8 Old = 0;
		float Time = 0, Seconds = 1;
	};
	struct FPending
	{
		int32 Tile = 0, Group = 0;
	};

	FVector Viewer() const;
	void Follow(TArray<FFieldsOrder>& Orders);
	void LaunchRead(const FFieldsOrder& Order);
	void LaunchBuild(const FFieldsOrder& Order);
	void Collect();
	bool ApplyOne();
	void Show(const FFieldsOrder& Order, FPart& New);
	void Discard(FPart& Part);
	UInstancedStaticMeshComponent* MakeMeshes(int32 Key, const TArray<FTransform>& At, const TArray<float>& Values);

	void ReadGround(double Until);
	float HeightOf(const FVector& Metres) const;
	void FindTerrain();

	void MindThings();
	void AddThings(int32 Number);
	/** Something of the group has a mesh. What nobody sees must not break. */
	bool IsDrawn(const FFieldsTile& Data, const FFieldsGroup& Group) const;
	void Animate(float DeltaSeconds);
	/** False: that part is not drawn with real meshes */
	bool Place(FTile& Tile, int32 Part, int32 Group, const FFieldsWound& Wound, uint8 Old, float Progress);

	void LookUp();
	void Dress(int32 NewDress);
	void DressOn(double Until);
	void DressType(int32 i);
	void Dressed();
	void Tint(float Season);
	void PaintGround();
	void StartPaint(const TArray<int32>& Here, const FIntPoint& Where);
	const TArray<uint8>& ClassesOf(FTile& Tile);

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Kept;
	UPROPERTY()
	TObjectPtr<UStaticMesh> Cube;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> PlantValues;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> GroundValues;
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> GroundPicture;

	/** Far material of the plants to ours */
	UPROPERTY()
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> CardMaterials;

	UHoamatFieldsSubsystem* Owner = nullptr;
	TShared<FFieldsCatalog> Catalog;
	TShared<FFieldsCards> CardsOf;
	TShared<FLocals> Locals;
	int32 StripMaterial = INDEX_NONE;
	TArray<FString> Files;
	TArray<FTile> Tiles;
	TMultiMap<FIntPoint, int32> At;
	FFieldsPlan Plan;
	FFieldsWounds Wounds;

	TArray<FJob> Jobs;
	TArray<FApply> Applies;
	TArray<UPrimitiveComponent*> Garbage;
	TArray<int32> GroundQueue;
	int32 GroundNext = 0;
	TArray<FMoving> Moving;
	TArray<FPending> ToAdd;
	TArray<int32> ToRemove;
	TMap<int64, FPending> ById;
	/** Where something broken stood, for repairs that only know the number */
	TMap<int64, FVector> BrokenAt;

	/** By key: type * 8 + broken mesh + 1 */
	TMap<int32, FMesh> Meshes;
	TMap<FName, FString> Found;
	/** Files for winter, spring and in leaf */
	TArray<FSoftObjectPath> Wanted[3];
	/** Of each type */
	TArray<FName> Families;
	TArray<TSharedPtr<FStreamableHandle>> Loading;
	TUniquePtr<FDressing> Dressing;
	int32 LoadNext = 0;
	bool bLoads = false;
	FStreamableManager Streamer;
	/** 0 winter, 1 spring, 2 in leaf */
	int32 DressIs = INDEX_NONE;
	bool bDressed = false;
	/** The far rows have their material */
	bool bStrips = false;

	TWeakObjectPtr<class ALandscapeProxy> Terrain;
	FVector TerrainOrigin = FVector::ZeroVector;
	double TerrainStep = 3.3;

	/** Tile in each of the 4 x 4 fields of the ground picture */
	FIntPoint Painted[16];
	/** Colours of the next field of the picture; they come from another thread */
	UE::Tasks::TTask<TSharedPtr<TArray<FColor>>> Paint;
	FIntPoint PaintsAt = FIntPoint(MAX_int32, MAX_int32);
	/** m/s, mean of about 20 s */
	FVector2D Wind = FVector2D::ZeroVector;
	bool bWind = false;
	FVector LastEye = FVector::ZeroVector, Speed = FVector::ZeroVector;
	float SincePlan = 1, SinceTint = 1, SinceThings = 0;
	uint32 NextSerial = 1;
	int32 NumThings = 0;
};
