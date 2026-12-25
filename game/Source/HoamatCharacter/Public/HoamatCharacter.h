#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatCharacterData.h"
#include "HoamatCharacter.generated.h"

class UGroomComponent;
class UHoamatCharacterAnim;
class UHoamatCharacterPart;
class UMaterialInstanceDynamic;

/** A character whose look can be changed while the game runs */
UCLASS()
class HOAMATCHARACTER_API AHoamatCharacter : public AActor
{
	GENERATED_BODY()

public:
	AHoamatCharacter();

	/** The base bodies the player can pick from */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	TArray<TObjectPtr<UHoamatCharacterData>> People;

	UFUNCTION(BlueprintCallable, Category = "Character")
	void SetLook(const FHoamatLook& NewLook);

	UFUNCTION(BlueprintPure, Category = "Character")
	const FHoamatLook& GetLook() const { return Look; }

	/** The value from the look, or the default of the slider or the catalog */
	float GetSlider(FName Id) const;
	FName GetChoice(FName Id) const;
	FLinearColor GetColour(FName Id) const;

	/**
	 * Gives a mesh the morph weights of all sliders. A part calls this in Apply for every mesh of its own,
	 * which must have been made to follow the sliders by the bake (UHoamatCharacterBaker::Follow).
	 */
	void ApplyShape(USkeletalMeshComponent* Mesh) const;

	/** Morph name to weight of the current look, and a number that changes with it */
	const TMap<FName, float>& GetShape() const { return Shape; }
	int32 GetShapeRevision() const { return ShapeRevision; }

	USkeletalMeshComponent* GetBody() const { return Body; }
	USkeletalMeshComponent* GetFace() const { return Face; }

	/** The base body in use */
	UHoamatCharacterData* GetData() const { return Data; }

	/** Height of the eyes above the ground, for framing the face */
	float GetEyeHeight() const;

	/** Forces a level of detail of hair and beard, for comparing strands and cards. Negative chooses by distance. */
	void SetHairLod(int32 Lod);

	/** Facial rig controls, for example CTRL_expressions_jawOpen */
	void SetFaceControls(const TMap<FName, float>& Controls);

	void SetWalking(bool bWalking);

	/** Stands in the rest pose of the skeleton, square to the front, for portraits */
	void SetStill(bool bStill);

	/** Holds the body animation at one time, for comparable pictures. Negative plays it. */
	void HoldAnimation(float Seconds);

	TArray<UActorComponent*> GetCharacterComponents() const;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<USkeletalMeshComponent> Face;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<USkeletalMeshComponent> Top;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<USkeletalMeshComponent> Bottom;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Hair;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Beard;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Brows;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Lashes;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatCharacterData> Data;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHoamatCharacterPart>> Parts;

	FHoamatLook Look;
	float Time = 0;
	float Held = -1;
	bool bWalk = false;
	bool bRest = false;

	int32 HairStyle = INDEX_NONE;
	int32 ResetFrames = 0;
	int32 Skin = INDEX_NONE;

	/** Morph name to weight, of the current look */
	TMap<FName, float> Shape;
	int32 ShapeRevision = 0;

	void Build();
	/** The value of a slider for the shape, for the right half if asked for */
	float ShapeValue(const struct FHoamatSlider& Slider, bool bRight) const;
	void SetGroom(UGroomComponent* Component, const FHoamatGroom& Groom);
	void SetSkin(int32 Index);
	UHoamatCharacterAnim* AnimOf(USkeletalMeshComponent* Component) const;
};
