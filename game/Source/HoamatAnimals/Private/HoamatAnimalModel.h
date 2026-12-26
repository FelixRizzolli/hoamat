#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HoamatAnimalCore.h"
#include "UObject/StrongObjectPtr.h"
#include "HoamatAnimalModel.generated.h"

class FJsonObject;
class UAnimSequence;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class USkeletalMeshComponent;

/** Plays one motion and fades from the one before. No animation blueprint. */
UCLASS(Transient, NotBlueprintable)
class UHoamatAnimalAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	const UAnimSequence* Now = nullptr;
	const UAnimSequence* Before = nullptr;
	float NowTime = 0, BeforeTime = 0;
	/** Share of the new motion */
	float Share = 1;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};

/**
 * The real model of a species: skeletal meshes for the nearest animals, and for all others one instanced mesh
 * whose motion is in a texture. Described by "model" in models.json.
 */
class FAnimalModel
{
public:
	struct FMotion
	{
		TStrongObjectPtr<UAnimSequence> Clip;
		/** Rows of the motion texture */
		int32 First = 0, Frames = 1;
		float Seconds = 1;
		/** Way on the ground in one loop, metres; 0: stays */
		float Metres = 0;
		bool bLoop = true;
		/** The clip has a still picture before its beginning, seconds */
		float Start = 0;
	};
	struct FShown
	{
		int32 Id = 0;
		FTransform At;
		int32 Motion = 0, Before = INDEX_NONE;
		float Time = 0, BeforeTime = 0, Share = 1;
		int32 Variant = 0;
		bool bHorns = true, bBell = false;
		/** Centimetres to the viewer */
		float Distance = 0;
		/** Never with a skeleton */
		bool bFar = false;
	};

	/** Null if an asset is missing */
	static TSharedPtr<FAnimalModel> Load(const FJsonObject& From, AActor& Holder, float View);

	int32 Find(FName Motion) const { return Names.IndexOfByKey(Motion); }
	const FMotion& Get(int32 Motion) const { return Motions[Motion]; }
	int32 CountVariants() const { return Fars.Num(); }

	void Begin(float Seconds);
	/** Chooses and advances the motion of an animal of the core */
	void Add(const FAnimal& Animal, int32 Group, bool bFirst, const FVector& Ground, float Height, const FVector& Viewer);
	void End();
	int32 CountDrawn() const { return List.Num(); }
	int32 CountNear() const;
	int32 CountFar() const;
	const TArray<FShown>& GetShown() const { return List; }

	/** Shown in addition to the animals of the core, for tests and pictures */
	TArray<FShown> Extra;

	/** Metres up to which the skeletal version is drawn, and how many at most */
	float NearWithin = 45;
	/** From here on the skeletal version has fewer triangles, metres */
	float MiddleFrom = 12;
	int32 NearMost = 16;
	/** A calf: no horns, no bell */
	bool bYoung = false;

private:
	struct FState
	{
		int32 Motion = INDEX_NONE, Before = INDEX_NONE;
		float Time = 0, BeforeTime = 0, Fade = 1, FadeSeconds = 0.35f;
		uint32 Seen = 0;
	};
	struct FNear
	{
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		int32 Id = INDEX_NONE;
		bool bUsed = false;
	};
	struct FFar
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		TArray<FTransform> Places;
		TArray<FVector3f> Rows;
	};

	TWeakObjectPtr<AActor> Holder;
	TStrongObjectPtr<class USkeletalMesh> Skeletal;
	TArray<FName> Names;
	TArray<FMotion> Motions;
	TArray<FName> Slots;
	/** Per variant, in the order of Slots */
	TArray<TArray<TStrongObjectPtr<UMaterialInterface>>> Coats;
	TArray<FName> HornSlots, BellSlots;
	TArray<FFar> Fars;
	TArray<FNear> Nears;
	TMap<int32, FState> States;
	TArray<FShown> List;
	float Step = 0;
	float ModelHeight = 1;
	int32 TextureRows = 1;
	uint32 Frame = 0;

	void Change(FState& State, int32 Motion, float Start, float Fade) const;
	void Dress(FNear& Near, const FShown& One);
	FVector3f RowsOf(const FShown& One) const;
};
