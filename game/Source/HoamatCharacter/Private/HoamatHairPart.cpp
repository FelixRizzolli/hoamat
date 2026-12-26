#include "HoamatHairPart.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#if WITH_EDITOR
#include "GroomBindingCompiler.h"
#endif
#include "GroomComponent.h"
#include "HoamatCharacter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/UObjectHash.h"

namespace
{
	enum ESlot { Hair, Beard, Moustache, Stubble, StubbleLip, Brows, Lashes, Fuzz, SlotCount };
	const TCHAR* SlotNames[SlotCount] = { TEXT("hair"), TEXT("beard"), TEXT("moustache"), TEXT("stubble"), TEXT("stubble_lip"), TEXT("brows"), TEXT("lashes"), TEXT("fuzz") };

	/** Catalog entry that chooses the groom of a slot. Both stubble slots hang on one entry. */
	const TCHAR* ChoiceNames[SlotCount] = { TEXT("hair_style"), TEXT("hair_beard"), TEXT("hair_moustache"), TEXT("hair_stubble"), TEXT("hair_stubble"), TEXT("hair_brows"), TEXT("hair_lashes"), TEXT("hair_fuzz") };

	const FName None(TEXT("none"));
	const FName Auto(TEXT("auto"));

	/** Makes the hairs of a groom thicker or thinner than the groom asks for */
	void SetWidth(UGroomComponent& Groom, const FHoamatHairAsset* Asset, float Scale)
	{
		const UGroomAsset* Shown = Groom.GroomAsset;
		if (!Shown)
		{
			return;
		}
		const TArray<FHairGroupsRendering>& Rendering = const_cast<UGroomAsset*>(Shown)->GetHairGroupsRendering();
		for (int32 Index = 0; Index < Groom.GroomGroupsDesc.Num() && Rendering.IsValidIndex(Index); ++Index)
		{
			FHairGroupDesc& Desc = Groom.GroomGroupsDesc[Index];
			Desc.HairWidth_Override = Scale != 1;
			Desc.HairWidth = Rendering[Index].GeometrySettings.HairWidth * Scale;
			Desc.HairLengthScale_Override = Asset && Asset->LengthScale < 1;
			Desc.HairLengthScale = Asset ? Asset->LengthScale : 1;
			Desc.HairShadowDensity_Override = Asset && Asset->ShadowDensity > 0;
			Desc.HairShadowDensity = Asset ? Asset->ShadowDensity : 0;
		}
		Groom.UpdateHairGroupsDescAndInvalidateRenderState();
	}

	/** A catalog value, or the older field of the look if only that one was changed */
	float Value(const AHoamatCharacter& Character, const FHoamatLook& Look, const TCHAR* Id, float Field, float FieldDefault)
	{
		return !Look.Sliders.Contains(Id) && Field != FieldDefault ? Field : Character.GetSlider(Id);
	}

	/** Point of the rest pose between the eyes, in the space of the head bone */
	FVector EyesOfHead(const USkeletalMeshComponent& Face, int32& Head)
	{
		Head = Face.GetBoneIndex(TEXT("head"));
		const FVector Eyes = (Face.GetSocketLocation(TEXT("FACIAL_L_Eye")) + Face.GetSocketLocation(TEXT("FACIAL_R_Eye"))) / 2;
		return Eyes;
	}
}

UHoamatHairPart* UHoamatHairPart::Of(const AHoamatCharacter& Character)
{
	TArray<UObject*> Objects;
	GetObjectsWithOuter(&Character, Objects, EGetObjectsFlags::None);
	for (UObject* Object : Objects)
	{
		if (UHoamatHairPart* Part = Cast<UHoamatHairPart>(Object))
		{
			return Part;
		}
	}
	return nullptr;
}

void UHoamatHairPart::Build(AHoamatCharacter& Character)
{
	if (Grooms.IsEmpty())
	{
		Slots.SetNum(SlotCount);
		for (int32 Slot = 0; Slot < SlotCount; ++Slot)
		{
			UGroomComponent* Groom = NewObject<UGroomComponent>(&Character, FName(*FString::Printf(TEXT("Groom_%s"), SlotNames[Slot])));
			Groom->SetupAttachment(Character.GetFace());
			Groom->RegisterComponent();
			Grooms.Add(Groom);
		}
	}
	// another face: every groom needs its other binding
	TakeOffHat();
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		Slots[Slot] = FSlot();
		Grooms[Slot]->EmptyOverrideMaterials();
		Grooms[Slot]->SetGroomAsset(nullptr);
	}
	bFirst = true;
	Data = Cast<UHoamatHairData>(Character.GetData()->Hair);
}

void UHoamatHairPart::Apply(AHoamatCharacter& Character, const FHoamatLook& Look)
{
	if (!Data)
	{
		return;
	}
	Hat = !HatOverride.IsNone() ? HatOverride : Look.Choices.FindRef(TEXT("hair_hat"));
	if (Hat.IsNone())
	{
		Hat = Character.GetChoice(TEXT("clothes_hat"));
	}
	const bool bHat = !Hat.IsNone() && Hat != None;
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		FName Id = Character.GetChoice(ChoiceNames[Slot]);
		if (!Look.Choices.Contains(ChoiceNames[Slot]))
		{
			if (Slot == Hair && Look.HairStyle != 0)
			{
				Id = Data->FirstStyles.IsValidIndex(Look.HairStyle) ? Data->FirstStyles[Look.HairStyle] : None;
			}
			if (Slot == Beard && Look.bBeard)
			{
				Id = Data->Defaults.FindRef(TEXT("old_beard"));
			}
		}
		Id = Id == Auto ? Data->Defaults.FindRef(SlotNames[Slot]) : Id;
		if (Slot == Hair && bHat && Data->UnderHat.Contains(Id))
		{
			Id = Data->UnderHat.FindRef(Id);
		}
		Choose(Slot, Id);
	}
	// a person must not appear bald: the first hair of a face is loaded before anything is drawn
	if (bFirst)
	{
		bFirst = false;
		for (int32 Slot = 0; Slot < SlotCount; ++Slot)
		{
			if (Slots[Slot].Wanted != Slots[Slot].Shown)
			{
				Finish(Slot);
				Show(Character, Slot);
			}
		}
	}

	// the head jumps when its shape changes, simulated hair would be flung about by that
	TMap<FName, float> NewShape = Look.Sliders;
	for (auto Entry = NewShape.CreateIterator(); Entry; ++Entry)
	{
		if (Entry.Key().ToString().StartsWith(TEXT("hair_")))
		{
			Entry.RemoveCurrent();
		}
	}
	if (!NewShape.OrderIndependentCompareEqual(Shape))
	{
		Shape = MoveTemp(NewShape);
		ResetFrames = 3;
	}

	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		if (Slots[Slot].Shown == Slots[Slot].Wanted)
		{
			Colour(Character, Look, Slot);
		}
	}
	WearHat(Character);
}

/** Starts loading what is wanted. The old groom stays until the new one is there. */
void UHoamatHairPart::Choose(int32 Slot, FName Id)
{
	FSlot& State = Slots[Slot];
	// a stubble id that only has one of the two grooms is fine, the other stays empty
	const FHoamatHairAsset* Asset = Data->Find(SlotNames[Slot], Id);
	const FName Wanted = Asset ? Id : NAME_None;
	if (Wanted == State.Wanted)
	{
		return;
	}
	State.Wanted = Wanted;
	if (State.Loading)
	{
		State.Loading->CancelHandle();
		State.Loading.Reset();
	}
	if (Asset)
	{
		TArray<FSoftObjectPath> Paths = { Asset->Groom.ToSoftObjectPath(), Asset->Binding.ToSoftObjectPath() };
		if (!Asset->HighlightMask.IsNull())
		{
			Paths.Add(Asset->HighlightMask.ToSoftObjectPath());
		}
		State.Loading = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths), FStreamableDelegate(),
			FStreamableManager::AsyncLoadHighPriority);
	}
}

/** Waits for the groom of a slot */
void UHoamatHairPart::Finish(int32 Slot)
{
	FSlot& State = Slots[Slot];
	if (State.Loading)
	{
		State.Loading->WaitUntilComplete();
	}
#if WITH_EDITOR
	const FHoamatHairAsset* Asset = Data->Find(SlotNames[Slot], State.Wanted);
	if (UGroomBindingAsset* Binding = Asset ? Asset->Binding.Get() : nullptr)
	{
		FGroomBindingCompilingManager::Get().FinishCompilation({ Binding });
	}
#endif
}

bool UHoamatHairPart::IsReady(int32 Slot) const
{
	const FSlot& State = Slots[Slot];
	if (State.Loading && !State.Loading->HasLoadCompleted())
	{
		return false;
	}
	// uncooked, a binding is still being built after it has been loaded, and its groom draws nothing until then
	const FHoamatHairAsset* Asset = Data->Find(SlotNames[Slot], State.Wanted);
	const UGroomBindingAsset* Binding = Asset ? Asset->Binding.Get() : nullptr;
	return !Binding || !Binding->IsCompiling();
}

bool UHoamatHairPart::IsLoading() const
{
	return Slots.ContainsByPredicate([](const FSlot& Slot) { return Slot.Wanted != Slot.Shown; });
}

void UHoamatHairPart::Show(AHoamatCharacter& Character, int32 Slot)
{
	FSlot& State = Slots[Slot];
	UGroomComponent* Groom = Grooms[Slot];
	const FHoamatHairAsset* Asset = Data->Find(SlotNames[Slot], State.Wanted);
	if (Slot == Hair)
	{
		TakeOffHat();
	}
	// the shadow of very short or thinned face hair draws a dark line along the jaw
	Groom->SetCastShadow(Slot != Stubble && Slot != StubbleLip && !(Asset && Asset->WidthScale < 1));
	// without this the dynamic materials of the last groom would stay on the new one
	Groom->EmptyOverrideMaterials();
	Groom->SetGroomAsset(Asset ? Asset->Groom.Get() : nullptr, Asset ? Asset->Binding.Get() : nullptr);
	// the overrides of the last groom would stay, so they are set every time
	SetWidth(*Groom, Asset, Asset ? Asset->WidthScale : 1);
	for (int32 Index = 0; Index < Groom->GetNumMaterials(); ++Index)
	{
		Groom->CreateDynamicMaterialInstance(Index);
	}
	// releasing the last handle lets the old groom leave memory
	State.Loaded = State.Loading;
	State.Loading.Reset();
	State.Shown = State.Wanted;
	Colour(Character, Character.GetLook(), Slot);
	ResetFrames = 3;
}

void UHoamatHairPart::Colour(const AHoamatCharacter& Character, const FHoamatLook& Look, int32 Slot)
{
	UGroomComponent* Groom = Grooms[Slot];
	const FHoamatHairAsset* Asset = Data->Find(SlotNames[Slot], Slots[Slot].Shown);
	if (!Asset)
	{
		return;
	}
	const FHoamatLook Default;
	float Melanin = Value(Character, Look, TEXT("hair_melanin"), Look.HairMelanin, Default.HairMelanin);
	float Redness = Value(Character, Look, TEXT("hair_redness"), Look.HairRedness, Default.HairRedness);
	float Grey = Character.GetSlider(TEXT("hair_grey"));
	FLinearColor Dye = !Look.Colours.Contains(TEXT("hair_dye")) && Look.HairDye != Default.HairDye ? Look.HairDye : Character.GetColour(TEXT("hair_dye"));

	// beard and brows follow the hair unless they are unlinked
	const bool bBeard = Slot == Beard || Slot == Moustache || Slot == Stubble || Slot == StubbleLip;
	const bool bBrows = Slot == Brows || Slot == Lashes;
	const TCHAR* Own = bBeard ? TEXT("hair_beard") : bBrows ? TEXT("hair_brows") : nullptr;
	bool bLinked = true;
	if (Own && Character.GetChoice(*FString::Printf(TEXT("%s_link"), Own)) == TEXT("own"))
	{
		bLinked = false;
		Melanin = Character.GetSlider(*FString::Printf(TEXT("%s_melanin"), Own));
		Redness = Character.GetSlider(*FString::Printf(TEXT("%s_redness"), Own));
		Grey = Character.GetSlider(*FString::Printf(TEXT("%s_grey"), Own));
		Dye = Character.GetColour(*FString::Printf(TEXT("%s_dye"), Own));
	}
	// dye only tints. For a bright colour the hair is bleached first, the more so the stronger the colour is.
	const float Strongest = Dye.GetMax();
	if (Strongest > 0)
	{
		Melanin = FMath::Lerp(Melanin, FMath::Min(Melanin, 0.15f), (Strongest - Dye.GetMin()) / Strongest);
	}
	// brows are darker than the hair of the same head and never pale on dark skin, lashes are much darker
	if (Slot == Brows && bLinked)
	{
		const float DarkSkin = FMath::Clamp((Character.GetSlider(TEXT("skin_tone")) - 0.25f) / 0.45f, 0.f, 1.f);
		const float Floor = FMath::Lerp(Data->Tune.FindRef(TEXT("browMin")), Data->Tune.FindRef(TEXT("browDarkSkin")), DarkSkin);
		Melanin = FMath::Max(FMath::Lerp(Melanin, 1.f, Data->Tune.FindRef(TEXT("browDarker"))), Floor);
		Grey *= Data->Tune.FindRef(TEXT("browGrey"));
	}
	if (Slot == Lashes)
	{
		const float Mascara = Character.GetSlider(TEXT("makeup_lashes"));
		Melanin = FMath::Lerp(Melanin, 1.f, FMath::Max(0.6f, Mascara));
		Redness *= 1 - Mascara;
		Dye = FMath::Lerp(Dye, FLinearColor(0.08f, 0.08f, 0.08f), Mascara);
		Grey = 0;
	}
	if (Slot == Fuzz)
	{
		Grey = 0;
		Dye = FLinearColor::White;
	}

	// tips and highlights are for the head alone
	const bool bHead = Slot == Hair && bLinked;
	const float Tips = bHead ? Character.GetSlider(TEXT("hair_tips")) : 0;
	float Highlights = bHead ? Character.GetSlider(TEXT("hair_highlights")) : 0;
	float HighlightsMelanin = Character.GetSlider(TEXT("hair_highlights_melanin"));
	FLinearColor HighlightsDye = Character.GetColour(TEXT("hair_highlights_dye"));
	// blond without some warmth looks greenish
	if (Grey < 1 && Strongest > 0 && Dye.GetMin() == Strongest)
	{
		const float Pale = FMath::Clamp((0.55f - Melanin) / 0.3f, 0.f, 1.f);
		Redness = FMath::Lerp(Redness, 1.f, Data->Tune.FindRef(TEXT("lightWarmth")) * Pale * (1 - Grey));
	}
	// blond hair is darker at the roots; this uses the tips colouring the other way round
	const float Blond = bHead && Tips == 0 ? FMath::Clamp((0.45f - Melanin) / 0.2f, 0.f, 1.f) * (1 - Grey) : 0;
	const float RootsDarker = Data->Tune.FindRef(TEXT("rootsDarker")) * Blond;
	// very light hair of one tone looks like plastic, so without own highlights it gets some darker strands
	const float Platinum = bHead ? FMath::Clamp((0.3f - Melanin) / 0.25f, 0.f, 1.f) * (1 - Grey) : 0;
	if (Highlights == 0 && Platinum > 0)
	{
		Highlights = Platinum * Data->Tune.FindRef(TEXT("lowlights"));
		HighlightsMelanin = Melanin + Data->Tune.FindRef(TEXT("lowlightsDarker"));
		HighlightsDye = Dye;
	}
	// light and grey hair shines like a wig with the values that suit dark hair
	const float Light = FMath::Max(FMath::Clamp((0.6f - Melanin) / 0.35f, 0.f, 1.f), Grey);

	// light hair shows every strand, so it needs finer ones
	if (Slot == Hair)
	{
		const float* LightWidth = Data->Tune.Find(TEXT("lightWidth"));
		SetWidth(*Groom, Asset, Asset->WidthScale * FMath::Lerp(1.f, LightWidth ? *LightWidth : 1.f, Light));
	}

	for (int32 Index = 0; Index < Groom->GetNumMaterials(); ++Index)
	{
		UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Groom->GetMaterial(Index));
		if (!Material)
		{
			continue;
		}
		for (const TPair<FName, float>& Fixed : Data->Look)
		{
			const float* ForLight = Data->LightLook.Find(Fixed.Key);
			Material->SetScalarParameterValue(Fixed.Key, ForLight ? FMath::Lerp(Fixed.Value, *ForLight, Light) : Fixed.Value);
		}
		const auto Set = [Material](const TCHAR* Name, float Scalar) { Material->SetScalarParameterValue(Name, Scalar); };
		Set(TEXT("hairMelanin"), FMath::Min(Melanin + RootsDarker, 1.f));
		Set(TEXT("hairRedness"), Redness);
		Set(TEXT("WhiteAmount"), Grey);
		Material->SetVectorParameterValue(TEXT("hairDye"), Dye);

		Set(TEXT("Ombre"), Tips > 0 || Blond > 0 ? 1 : 0);
		Set(TEXT("OmbreIntensity"), Tips > 0 ? Tips : Blond);
		Set(TEXT("OmbreMelanin"), Tips > 0 ? Character.GetSlider(TEXT("hair_tips_melanin")) : Melanin);
		Set(TEXT("OmbreRedness"), Redness);
		Set(TEXT("OmbreShift"), Tips > 0 ? Character.GetSlider(TEXT("hair_tips_length")) : Data->Tune.FindRef(TEXT("rootsShift")));
		Material->SetVectorParameterValue(TEXT("OmbreHairDye"), Tips > 0 ? Character.GetColour(TEXT("hair_tips_dye")) : Dye);

		Set(TEXT("Highlights"), Highlights > 0 ? 1 : 0);
		Set(TEXT("HighlightsIntensity"), Highlights);
		Set(TEXT("HighlightsMelanin"), HighlightsMelanin);
		Set(TEXT("HighlightsRedness"), Redness);
		Material->SetVectorParameterValue(TEXT("HighlightsHairDye"), HighlightsDye);
		if (UTexture* Mask = Asset->HighlightMask.Get())
		{
			Set(TEXT("HighlightsRootDistance"), Asset->HighlightRootDistance);
			Material->SetTextureParameterValue(TEXT("HighlightsMask"), Mask);
		}
	}
}

void UHoamatHairPart::SetHat(AHoamatCharacter& Character, FName NewHat)
{
	HatOverride = NewHat;
	Apply(Character, Character.GetLook());
}

/**
 * Strands cannot be cut by a material. So under a hat the head hair is drawn as cards, whose material leaves
 * out everything above the rim. Very short styles stay as they are, and styles that have cards only for a part
 * of the head are replaced by a short one (UnderHat).
 */
void UHoamatHairPart::WearHat(AHoamatCharacter& Character)
{
	UGroomComponent* Groom = Grooms[Hair];
	const UGroomAsset* Asset = Groom->GroomAsset;
	const FName Shown = Slots[Hair].Shown;
	const bool bWanted = !Hat.IsNone() && Hat != None && Asset && Data->UnderHat.FindRef(Shown) != Shown;
	int32 Cards = INDEX_NONE;
	if (bWanted)
	{
		for (const FHairGroupsCardsSourceDescription& Source : Asset->GetHairGroupsCards())
		{
			Cards = Cards == INDEX_NONE ? Source.LODIndex : FMath::Min(Cards, Source.LODIndex);
		}
	}
	if (Cards == INDEX_NONE)
	{
		if (bHatOn)
		{
			TakeOffHat();
			Groom->EmptyOverrideMaterials();
			for (int32 Index = 0; Index < Groom->GetNumMaterials(); ++Index)
			{
				Groom->CreateDynamicMaterialInstance(Index);
			}
			Colour(Character, Character.GetLook(), Hair);
		}
		return;
	}
	if (!bHatOn)
	{
		Groom->SetUseCards(true);
		Groom->SetForcedLOD(FMath::Max(Cards, Groom->GetForcedLOD()));
		for (int32 Index = 0; Index < Groom->GetNumMaterials(); ++Index)
		{
			UMaterialInterface* Current = Groom->GetMaterial(Index, EHairGeometryType::Cards, true);
			const UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Current);
			const UMaterialInterface* Parent = Dynamic ? Dynamic->Parent.Get() : Current;
			if (const TObjectPtr<UMaterialInterface>* Cut = Parent ? Data->HatMaterials.Find(Parent->GetFName()) : nullptr)
			{
				Groom->SetMaterial(Index, *Cut);
				Groom->CreateDynamicMaterialInstance(Index);
			}
		}
		bHatOn = true;
		Colour(Character, Character.GetLook(), Hair);
	}
	PlaceHat(Character);
}

void UHoamatHairPart::TakeOffHat()
{
	if (bHatOn)
	{
		bHatOn = false;
		Grooms[Hair]->SetUseCards(false);
		Grooms[Hair]->SetForcedLOD(INDEX_NONE);
	}
}

/** The rim of the hat as a plane in the world, following the head */
void UHoamatHairPart::PlaceHat(AHoamatCharacter& Character)
{
	const FHoamatHatShape* Rim = Data->Hats.FindByPredicate([this](const FHoamatHatShape& Shape) { return Shape.Id == Hat; });
	const USkeletalMeshComponent* Face = Character.GetFace();
	int32 Head;
	const FVector Eyes = EyesOfHead(*Face, Head);
	if (!Rim || Head == INDEX_NONE)
	{
		return;
	}
	const FQuat Turn = Face->GetBoneTransform(Head).GetRotation();
	// how far the head has turned from the rest pose, in which the character faces its own Y axis
	FQuat HeadRest = FQuat::Identity;
	const FReferenceSkeleton& Skeleton = Face->GetSkeletalMeshAsset()->GetRefSkeleton();
	for (int32 Bone = Head; Bone != INDEX_NONE; Bone = Skeleton.GetParentIndex(Bone))
	{
		HeadRest = Skeleton.GetRefBonePose()[Bone].GetRotation() * HeadRest;
	}
	const FQuat Motion = Turn * (Face->GetComponentQuat() * HeadRest).Inverse();
	const FVector Forward = Motion.RotateVector(Face->GetComponentQuat().RotateVector(FVector::YAxisVector));
	const FVector Up = Motion.RotateVector(FVector::UpVector);

	// the eyes are about 9 cm in front of the middle of the head, which is some 18 cm long
	const FVector Front = Eyes + Up * Rim->Front;
	const FVector Back = Eyes - Forward * 18 + Up * Rim->Back;
	const FVector Along = (Front - Back).GetSafeNormal();
	const FVector Normal = (Up - Along * (Up | Along)).GetSafeNormal();
	for (int32 Index = 0; Index < Grooms[Hair]->GetNumMaterials(); ++Index)
	{
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Grooms[Hair]->GetMaterial(Index)))
		{
			Material->SetVectorParameterValue(TEXT("HatPoint"), FLinearColor(Front));
			Material->SetVectorParameterValue(TEXT("HatUp"), FLinearColor(Normal));
		}
	}
}

void UHoamatHairPart::Tick(AHoamatCharacter& Character, float DeltaSeconds)
{
	if (!Data)
	{
		return;
	}
	bool bShown = false;
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		FSlot& State = Slots[Slot];
		// the old groom stays until the new one can be drawn
		if (State.Wanted != State.Shown && IsReady(Slot))
		{
			Show(Character, Slot);
			bShown = true;
		}
	}
	if (bShown)
	{
		WearHat(Character);
	}
	else if (bHatOn)
	{
		PlaceHat(Character);
	}
	if (ResetFrames > 0)
	{
		--ResetFrames;
		for (UGroomComponent* Groom : Grooms)
		{
			Groom->ResetSimulation();
		}
	}
}
