#pragma once

#include "CoreMinimal.h"
#include "HoamatCharacterPart.h"
#include "HoamatSkinStamp.h"
#include "Tasks/Task.h"
#include "HoamatSkinPart.generated.h"

class UHoamatSkinData;
class UMaterialInstanceDynamic;
class UTexture;
class UTexture2D;
class UTextureRenderTarget2D;
struct FHoamatSkinTone;

/** Something that is drawn into the skin */
struct FHoamatSkinMark
{
	FName Picture;
	FName Mask;
	FLinearColor Ink = FLinearColor::Black;
	float Strength = 1;
	float Blur = 0;
	float Cut = 0;
	/** Raises a faint picture to full cover, 0 takes what fits the kind of picture */
	float Boost = 0;
	FVector2D Tiles = FVector2D(1, 1);
	bool bRelief = false;
	/** Changes the colour of the skin itself: Ink says which way, one channel each */
	bool bPigment = false;
	bool bHead = true;
	bool bBody = false;
	FHoamatProjection Where;
};

/**
 * Skin, eyes, make-up and tattoos. Almost everything is a value of the MetaHuman materials. What those
 * cannot do is drawn once into textures of this character and drawn again only when it changes:
 * the blend of two skin tones, tattoos, scars, moles, stubble and face paint.
 *
 * Sliders are pulled with the mouse, so no change may hold up a frame: what is drawn into the skin is drawn
 * a piece per frame into a second set of textures, which then takes the place of the first.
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
	virtual void Tick(AHoamatCharacter& Character, float DeltaSeconds) override;
	virtual void BeginDestroy() override;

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

	/** Textures asked for and not here yet, and whether a group of work is waiting for one */
	TMap<FName, TSharedPtr<struct FStreamableHandle>> Loading;
	bool bTextureWaits = false;

	/** What each group of work was last done with, to do it again only after a change */
	TMap<FName, uint32> Done;

	FHoamatSkinAnchors Anchors;

	/** The marks to draw next, those being drawn, and how far that is */
	TArray<FHoamatSkinMark> Next, Drawing;
	float NextLiner = 0, DrawingLiner = 0;
	FLinearColor NextLinerColour, DrawingLinerColour;
	bool bNext = false;
	bool bDrawing = false;
	int32 Step = 0;
	/** Triangles of each step of the drawing that have been drawn */
	int32 Sent = 0;
	/** The projection of the marks onto the meshes, worked out beside the game: one list per step */
	UE::Tasks::TTask<TArray<TArray<FCanvasUVTri>>> Projected;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Stamp;

	/** The textures drawn into, by name: ink, relief and pigment of head and body */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTextureRenderTarget2D>> Used;

	/** Which of the two sets of textures the materials show, -1 before the first */
	int32 Shown = -1;
	float Idle = 0;

	/** The textures of the chosen face, held while it is chosen */
	TSharedPtr<struct FStreamableHandle> Faces;

	/** A tone whose textures are still on their way */
	bool bToneWaits = false;

	void Tone(AHoamatCharacter& Character, bool bCheap);
	/** Which of the face textures is chosen */
	int32 FaceVariant(const AHoamatCharacter& Character) const;
	void Surface(AHoamatCharacter& Character);
	void Eyes(AHoamatCharacter& Character);
	void Makeup(AHoamatCharacter& Character, bool bCheap);
	void Layers(AHoamatCharacter& Character, const FHoamatLook& Look, bool bCheap);
	/** Hair on chest, belly, arms and legs, drawn as how much grows where */
	void BodyHair(AHoamatCharacter& Character, const FHoamatLook& Look, TArray<FHoamatSkinMark>& Marks);
	/** The other colour of the skin over knuckles, elbows and knees */
	void Joints(AHoamatCharacter& Character, TArray<FHoamatSkinMark>& Marks);
	/** Vitiligo and birthmarks as marks to draw */
	void Pigment(AHoamatCharacter& Character, TArray<FHoamatSkinMark>& Marks);
	/** Draws for about this many milliseconds, then shows the textures if all is drawn */
	void Draw(AHoamatCharacter& Character, double Budget);
	/** True if the texture can be drawn from; asks for it if not */
	bool Arrived(UTexture* Texture);

	bool Changed(FName Group, uint32 Value);
	/** An own or plugin texture by name. Nothing while it is still on its way, except on a new body. */
	UTexture2D* Texture(FName Name);
	/** True once the texture is here or known to be missing */
	bool Have(FName Name);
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
