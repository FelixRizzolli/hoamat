#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatCharacterData.h"
#include "HoamatCharacter.generated.h"

class UGroomComponent;
class UHoamatCharacterAnim;
class UMaterialInstanceDynamic;

/** A character whose look can be changed while the game runs */
UCLASS()
class HOAMATCHARACTER_API AHoamatCharacter : public AActor
{
	GENERATED_BODY()

public:
	AHoamatCharacter();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	TObjectPtr<UHoamatCharacterData> Data;

	UFUNCTION(BlueprintCallable, Category = "Character")
	void SetLook(const FHoamatLook& NewLook);

	UFUNCTION(BlueprintPure, Category = "Character")
	const FHoamatLook& GetLook() const { return Look; }

	float GetSlider(FName Id) const;

	/** Facial rig controls, for example CTRL_expressions_jawOpen */
	void SetFaceControls(const TMap<FName, float>& Controls);

	void SetWalking(bool bWalking);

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
	TObjectPtr<USkeletalMeshComponent> Jacket;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<USkeletalMeshComponent> Trousers;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Hair;

	UPROPERTY(VisibleAnywhere, Category = "Character")
	TObjectPtr<UGroomComponent> Brows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SkinMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> HairMaterials;

	FHoamatLook Look;
	float Time = 0;
	float Held = -1;
	bool bWalk = false;

	void Build();
	UHoamatCharacterAnim* AnimOf(USkeletalMeshComponent* Component) const;
};
