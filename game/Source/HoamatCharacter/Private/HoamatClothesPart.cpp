#include "HoamatClothesPart.h"

#include "Animation/MorphTarget.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "HoamatCharacter.h"
#include "HoamatCharacterAnim.h"
#include "Materials/MaterialInstanceDynamic.h"

#if __has_include("HoamatHairPart.h")
#include "HoamatHairPart.h"
#define HOAMAT_HAIR_PART 1
#else
#define HOAMAT_HAIR_PART 0
#endif

namespace
{
	const FName SlotNames[] = { TEXT("underwear"), TEXT("socks"), TEXT("shoes"), TEXT("legs"), TEXT("top"), TEXT("shirt"),
		TEXT("belt"), TEXT("jacket"), TEXT("apron"), TEXT("hat"), TEXT("glasses"), TEXT("gloves"), TEXT("watch") };

	const TCHAR* HidePrefix = TEXT("hide_");

	FName Entry(FName Slot, const TCHAR* Suffix = TEXT(""))
	{
		return FName(*(TEXT("clothes_") + Slot.ToString() + Suffix));
	}
}

void UHoamatClothesPart::Build(AHoamatCharacter& Character)
{
	USkeletalMesh* Body = Character.GetBody()->GetSkeletalMeshAsset();
	Data = Body ? Body->GetAssetUserData<UHoamatClothesData>() : nullptr;
	Worn.Reset();
	for (const TPair<FName, TObjectPtr<USkeletalMeshComponent>>& Pair : Slots)
	{
		Pair.Value->SetSkeletalMeshAsset(nullptr);
	}
}

const FHoamatGarment* UHoamatClothesPart::Wanted(const AHoamatCharacter& Character, const FHoamatLook& Look, FName Slot) const
{
	const bool bUpper = Slot == TEXT("top") || Slot == TEXT("shirt") || Slot == TEXT("jacket") || Slot == TEXT("apron");
	if ((bUpper && !Look.bTop) || (Slot == TEXT("legs") && !Look.bBottom))
	{
		return nullptr;
	}
	const FName Id = Character.GetChoice(Entry(Slot));
	return Data->Garments.FindByPredicate([&](const FHoamatGarment& Garment) { return Garment.Slot == Slot && Garment.Id == Id; });
}

/** Colours, pattern and wear of the look; what the look leaves open stays as the garment was made */
void UHoamatClothesPart::Colour(const AHoamatCharacter& Character, const FHoamatLook& Look, FName Slot, USkeletalMeshComponent* Mesh) const
{
	for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
	{
		UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Index));
		if (!Material)
		{
			Material = Mesh->CreateDynamicMaterialInstance(Index);
		}
		if (!Material)
		{
			continue;
		}
		const UMaterialInterface* Made = Material->Parent;
		// material slots "main" and "second" take the colours of the player, the others keep their own
		const FName Part = Mesh->GetMaterialSlotNames()[Index];
		const bool bMain = Part == TEXT("main");
		if (bMain || Part == TEXT("second"))
		{
			FLinearColor Value;
			const FName First = Entry(Slot, bMain ? TEXT("_colour") : TEXT("_colour2"));
			const FName Other = Entry(Slot, bMain ? TEXT("_colour2") : TEXT("_colour"));
			Made->GetVectorParameterValue(FName(TEXT("Colour")), Value);
			if (const FLinearColor* Chosen = Look.Colours.Find(First))
			{
				Value = *Chosen;
			}
			Material->SetVectorParameterValue(TEXT("Colour"), Value);
			Made->GetVectorParameterValue(FName(TEXT("PatternColour")), Value);
			if (const FLinearColor* Chosen = Look.Colours.Find(Other))
			{
				Value = *Chosen;
			}
			Material->SetVectorParameterValue(TEXT("PatternColour"), Value);

			float Pattern = 0;
			Made->GetScalarParameterValue(FName(TEXT("Pattern")), Pattern);
			const FName Choice = Character.GetChoice(Entry(Slot, TEXT("_pattern")));
			Pattern = Choice == TEXT("plain") ? 0 : Choice == TEXT("checked") ? 1 : Choice == TEXT("striped") ? 2 : Pattern;
			Material->SetScalarParameterValue(TEXT("Pattern"), Pattern);
		}
		Material->SetScalarParameterValue(TEXT("Wear"), Character.GetSlider(Entry(Slot, TEXT("_wear"))));
	}
}

void UHoamatClothesPart::Apply(AHoamatCharacter& Character, const FHoamatLook& Look)
{
	if (!Data)
	{
		return;
	}
	USkeletalMeshComponent* Body = Character.GetBody();
	USkeletalMeshComponent* Face = Character.GetFace();
	// the two garments of the base character are replaced by the ones here
	for (UActorComponent* Component : Character.GetCharacterComponents())
	{
		if (Component->GetFName() == TEXT("Top") || Component->GetFName() == TEXT("Bottom"))
		{
			CastChecked<USkeletalMeshComponent>(Component)->SetVisibility(false);
		}
	}

	TArray<const FHoamatGarment*> On;
	float Lift = 0;
	FName Hat;
	for (const FName Slot : SlotNames)
	{
		const FHoamatGarment* Garment = Wanted(Character, Look, Slot);
		TObjectPtr<USkeletalMeshComponent>& Mesh = Slots.FindOrAdd(Slot);
		if (!Garment)
		{
			if (Mesh && Worn.Remove(Slot))
			{
				Mesh->SetSkeletalMeshAsset(nullptr);
			}
			continue;
		}
		if (!Mesh)
		{
			Mesh = NewObject<USkeletalMeshComponent>(&Character, FName(*(TEXT("Clothes_") + Slot.ToString())));
			Mesh->SetupAttachment(Body);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->BoundsScale = 1.3f;
			Mesh->RegisterComponent();
		}
		if (Worn.FindRef(Slot) != Garment->Id)
		{
			Worn.Add(Slot, Garment->Id);
			Mesh->EmptyOverrideMaterials();
			Mesh->SetSkeletalMeshAsset(Garment->Mesh.LoadSynchronous());
			Mesh->SetLeaderPoseComponent(Body, true);
		}
		if (Mesh->GetSkeletalMeshAsset())
		{
			Colour(Character, Look, Slot, Mesh);
			On.Add(Garment);
			Lift = FMath::Max(Lift, Garment->Lift);
			Hat = Garment->Hat.IsNone() ? Hat : Garment->Hat;
		}
	}

	// shape: whatever morph target the body or the face has, the clothes take over
	const auto Follow = [&](USkeletalMeshComponent* Mesh)
	{
		const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
		if (!Asset)
		{
			return;
		}
		for (const UMorphTarget* Morph : Asset->GetMorphTargets())
		{
			const FName Name = Morph->GetFName();
			if (!Name.ToString().StartsWith(HidePrefix))
			{
				const float Value = Body->GetMorphTarget(Name);
				Mesh->SetMorphTarget(Name, Value != 0 ? Value : Face->GetMorphTarget(Name), false);
			}
		}
	};
	// skin and lower layers under a garment are drawn in, so that they cannot poke through
	const auto Hide = [&](USkeletalMeshComponent* Mesh, int32 Layer)
	{
		for (const FHoamatGarment& Garment : Data->Garments)
		{
			const bool bOver = Garment.Layer > Layer && On.Contains(&Garment);
			Mesh->SetMorphTarget(FName(*(HidePrefix + Garment.Slot.ToString() + TEXT("_") + Garment.Id.ToString())), bOver ? 1.0f : 0.0f, false);
		}
	};
	Hide(Body, -1);
	Hide(Face, -1);
	for (const FHoamatGarment* Garment : On)
	{
		USkeletalMeshComponent* Mesh = Slots[Garment->Slot];
		Follow(Mesh);
		Hide(Mesh, Garment->Layer);
	}

	// the character sets these offsets anew on every change of the look, so this adds up only once
	if (UHoamatCharacterAnim* Anim = Cast<UHoamatCharacterAnim>(Body->GetAnimInstance()))
	{
		FTransform& Root = Anim->Offsets.FindOrAdd(TEXT("root"), FTransform::Identity);
		FVector Place = Root.GetTranslation();
		Place.Z = Lift;
		Root.SetTranslation(Place);
	}

	const FName HairHat = Hat.IsNone() ? FName(TEXT("none")) : Hat;
	if (HairHat != HatShown)
	{
		HatShown = HairHat;
#if HOAMAT_HAIR_PART
		if (UHoamatHairPart* Hair = UHoamatHairPart::Of(Character))
		{
			Hair->SetHat(Character, HairHat);
		}
#endif
	}
}
