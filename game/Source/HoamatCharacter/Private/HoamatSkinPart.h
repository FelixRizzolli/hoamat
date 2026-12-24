#pragma once

#include "CoreMinimal.h"
#include "HoamatCharacterPart.h"
#include "HoamatSkinStamp.h"
#include "HoamatSkinPart.generated.h"

class UHoamatSkinData;
class UMaterialInstanceDynamic;
class UTexture;
class UTexture2D;
class UTextureRenderTarget2D;
struct FHoamatSkinTone;

/**
 * Skin, eyes, make-up and tattoos. Almost everything is a value of the MetaHuman materials. What those
 * cannot do is drawn once into textures of this character and drawn again only when it changes:
 * the blend of two skin tones, tattoos, scars, moles, stubble and face paint.
 *
 * A look with the choice skin_detail = npc takes the cheap way: nearest skin tone, no own textures.
 */
UCLASS()
class UHoamatSkinPart : public UHoamatCharacterPart
{
	GENERATED_BODY()

public:
	virtual void Build(AHoamatCharacter& Character) override;
	virtual void Apply(AHoamatCharacter& Character, const FHoamatLook& Look) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UHoamatSkinData> Data;

	/** Head skin, one per level of detail */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Head;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Body;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EyeLeft;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EyeRight;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Teeth;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTextureRenderTarget2D>> Targets;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTexture2D>> Loaded;

	/** What each group of work was last done with, to do it again only after a change */
	TMap<FName, uint32> Done;

	FHoamatSkinAnchors Anchors;

	void Tone(AHoamatCharacter& Character, bool bCheap);
	void Surface(AHoamatCharacter& Character);
	void Eyes(AHoamatCharacter& Character);
	void Makeup(AHoamatCharacter& Character, bool bCheap);
	void Layers(AHoamatCharacter& Character, bool bCheap);

	bool Changed(FName Group, uint32 Value);
	UTexture2D* Texture(FName Name);
	UTexture2D* Load(const TSoftObjectPtr<UTexture2D>& Soft);
	UTextureRenderTarget2D* Target(UObject* World, FName Name, int32 Size, bool bColour);
	/** Blends two textures into a target of this character, or returns the one that is meant alone */
	UTexture* Blend(UObject* World, FName Name, UTexture* A, UTexture* B, float Alpha);

	/** The two tones around the slider and how much of the second */
	void Around(const AHoamatCharacter& Character, int32& A, int32& B, float& Alpha) const;
	/** Average colour of the chosen skin */
	FLinearColor SkinColour(const AHoamatCharacter& Character) const;

	void Scalar(FName Parameter, float Value);
	void Vector(FName Parameter, const FLinearColor& Value);
	void Map(FName Parameter, UTexture* Value);
};
