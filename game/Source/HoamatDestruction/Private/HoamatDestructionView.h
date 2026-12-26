#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatBreakCore.h"
#include "HoamatDestructionView.generated.h"

class UBoxComponent;
class UHoamatDestructionSubsystem;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Shows the things and their pieces. Everything drawn is an instance; physics moves a fixed number of invisible
 * boxes, and other invisible boxes give collision to the things near players and vehicles.
 */
UCLASS(NotPlaceable, Transient)
class AHoamatDestructionView : public AActor
{
	GENERATED_BODY()

public:
	AHoamatDestructionView();

	void Init(UHoamatDestructionSubsystem& InBreak);
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float Damage, const FDamageEvent& Event, AController* By, AActor* Causer) override;

	/** Draws the thing as it is now */
	void Show(int32 Thing);
	void Drop(int32 Thing);
	/** Meshes of the map that stand for this thing while it is whole. Instance -1: not instanced. */
	void SetOutside(int32 Thing, UStaticMeshComponent* Mesh, int32 Instance);
	/** The thing that a collision box or a mesh of the map stands for, or -1 */
	int32 ThingOf(const UPrimitiveComponent* Component, int32 Item) const;

	void SpawnPieces(int32 Thing, const FBreakNews& News, float Distance);
	void ThrowSmall(int32 Thing, const FBreakNews& News, float Share, float Distance);
	void Blast(const FVector& At, float Strength);
	void SetWater(int32 Thing, bool bOn);
	/** Where water comes out of broken hydrants, metres */
	const TArray<TPair<int32, FVector>>& GetWater() const { return Water; }
	/** Collision boxes for the things around these circles (metres) */
	void MakeSolid(const TArray<TPair<FVector, float>>& Around);
	void NoLongerSolid(int32 Thing);
	void Animate(float DeltaSeconds);
	void Sweep();

	int32 NumActive() const;
	int32 NumResting() const { return Resting.Num(); }
	int32 NumSolid() const { return SolidOf.Num(); }
	int32 NumSmall() const { return Small.Num(); }
	int32 NumInstances() const;
	/** Lying pieces with nothing below them. Slow, for tests. */
	int32 NumHanging() const;

private:
	struct FPlace
	{
		int32 Bucket = INDEX_NONE;
		int32 Instance = INDEX_NONE;
		/** Of the kind; -1 is the mesh for the whole thing */
		int32 Part = INDEX_NONE;
		/** Of a mesh that was built elsewhere, to the foot of the thing */
		FTransform Own;
		bool bStays = false;
	};
	struct FOutside
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		int32 Instance = INDEX_NONE;
		FTransform Built;
	};
	struct FSeen
	{
		TArray<FPlace, TInlineAllocator<4>> Places;
		TArray<FOutside> Outside;
		bool bOutsideHidden = false;
	};
	/** Instances of one mesh and material in one square of the world */
	struct FBucket
	{
		TArray<int32> Free;
		int32 Used = 0;
		bool bDirty = false;
	};
	struct FActive
	{
		FBreakPiece Piece;
		FPlace Place;
		float Age = 0;
		bool bUsed = false;
	};
	struct FResting
	{
		FPlace Place;
		double Until = 0;
		FTransform Last;
		/** Metres */
		FVector Size = FVector(1, 1, 1);
	};

	int32 BucketFor(const FVector& At, int32 Look, UStaticMesh* Mesh, UMaterialInterface* Material);
	/** bMoves: pieces in motion have instances of their own, so that what stands is not sent to the graphics card again */
	int32 PartBucket(const FVector& At, EBreakShape Shape, EBreakLook Look, bool bMoves = false);
	FPlace Draw(int32 Bucket, const FTransform& Transform, const FVector& Colour, float Glow = 0);
	void Move(const FPlace& Place, const FTransform& Transform);
	void Erase(FPlace& Place);
	void Flush();
	/** Metres from the middle to the lowest point */
	static double HalfHeight(const FQuat& Turn, const FVector& Size);
	static FQuat FlatTurn(const FVector& Size, double Yaw);
	/** What lies there after a fire */
	void DrawRemains(const FBreakThing& One, const FBreakKind& Kind, FSeen& Look);
	FTransform PartTransform(int32 Thing, const FBreakPart& Part, float Progress) const;
	FTransform MeshTransform(int32 Thing, float Progress) const;
	void HideOutside(FSeen& Seen, bool bHide);
	/** Draws every kind of piece once at the start, else the first crash waits for it */
	void WarmUp();
	void Rest(int32 Slot);
	/** A part or a piece: its own mesh if that is there, else the simple body. Transform has the size as scale. */
	FPlace DrawBody(const FTransform& Transform, EBreakShape Shape, EBreakLook Look, const FString& Mesh, const FVector& Colour, bool bMoves);
	/** For the transform of such a body */
	FVector ScaleOf(const FVector& Size, const FString& Mesh) const;
	void BlastNow(const FVector& At, float Strength);
	int32 FreeSlot();
	void MoveSmall();
	/** Height in metres of what is below; Else if there is nothing */
	float GroundBelow(const FVector& At, float Else) const;

	UPROPERTY()
	TObjectPtr<UHoamatDestructionSubsystem> Break;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Instances;
	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> Bodies;
	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> Solids;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Shapes;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> Looks;
	/** Meshes of the kinds, by their path */
	UPROPERTY()
	TMap<FString, TObjectPtr<UStaticMesh>> KindMeshes;
	/** Chips, leaves, dust */
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> SmallLooks;

	TArray<FBucket> Buckets;
	TMap<uint64, int32> BucketByKey;
	TMap<int32, FSeen> Seen;
	TMap<TObjectKey<UPrimitiveComponent>, TMap<int32, int32>> OutsideOf;
	TArray<FActive> Active;
	TArray<FPlace> Warm;
	int32 WarmFrames = 0;
	TArray<FResting> Resting;
	TArray<int32> FreeSolids;
	TMap<int32, int32> SolidOf;
	TMap<TObjectKey<UPrimitiveComponent>, int32> ThingOfSolid;
	TArray<TPair<int32, FVector>> Water;
	/** Explosions whose dust comes after all that they broke, or it would be overwritten at once */
	TArray<TPair<FVector, float>> Blasts;
	FBreakSmall Small;
	/** Which small thing is drawn where, to hide it when it is over */
	TArray<int8> SmallShown;
	int32 NextSlot = 0, ThisFrame = 0;
	float SinceWater = 0;
};
