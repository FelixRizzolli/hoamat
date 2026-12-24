#include "HoamatCharacter.h"

#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "HoamatCharacterAnim.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/SkeletalMeshRenderData.h"

AHoamatCharacter::AHoamatCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Face = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Face"));
	Jacket = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Jacket"));
	Trousers = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Trousers"));
	for (USkeletalMeshComponent* Mesh : { Face.Get(), Jacket.Get(), Trousers.Get() })
	{
		Mesh->SetupAttachment(Body);
	}
	for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get(), Jacket.Get(), Trousers.Get() })
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		// the shape changes at runtime, so the bounds must not be tight
		Mesh->BoundsScale = 1.3f;
	}
	Hair = CreateDefaultSubobject<UGroomComponent>(TEXT("Hair"));
	Brows = CreateDefaultSubobject<UGroomComponent>(TEXT("Brows"));
	Hair->SetupAttachment(Face);
	Brows->SetupAttachment(Face);
}

void AHoamatCharacter::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

void AHoamatCharacter::Build()
{
	if (!Data || !Data->Body || !Data->Face)
	{
		UE_LOG(LogTemp, Error, TEXT("HoamatCharacter without data"));
		return;
	}
	Body->SetSkeletalMeshAsset(Data->Body);
	Face->SetSkeletalMeshAsset(Data->Face);
	Jacket->SetSkeletalMeshAsset(Data->Jacket);
	Trousers->SetSkeletalMeshAsset(Data->Trousers);
	Jacket->SetLeaderPoseComponent(Body);
	Trousers->SetLeaderPoseComponent(Body);

	for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get() })
	{
		Mesh->SetDisablePostProcessBlueprint(true);
		Mesh->SetAnimInstanceClass(UHoamatCharacterAnim::StaticClass());
	}
	Face->AddTickPrerequisiteComponent(Body);
	if (UHoamatCharacterAnim* Anim = AnimOf(Face))
	{
		Anim->Leader = Body;
	}

	HairMaterials.Reset();
	UGroomComponent* const Components[] = { Hair, Brows };
	UGroomAsset* const Assets[] = { Data->Hair, Data->Brows };
	UGroomBindingAsset* const Bindings[] = { Data->HairBinding, Data->BrowBinding };
	for (int32 Groom = 0; Groom < 2; ++Groom)
	{
		UGroomComponent* Component = Components[Groom];
		if (!Assets[Groom])
		{
			continue;
		}
		Component->SetGroomAsset(Assets[Groom], Bindings[Groom]);
		for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
		{
			HairMaterials.Add(Component->CreateDynamicMaterialInstance(Slot));
		}
	}

	SkinMaterials.Reset();
	for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get() })
	{
		for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
		{
			const UMaterialInterface* Material = Mesh->GetMaterial(Slot);
			FLinearColor Tone;
			if (Material && Material->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Tone")), Tone))
			{
				SkinMaterials.Add(Mesh->CreateDynamicMaterialInstance(Slot));
			}
		}
	}
	SetLook(Look);
}

UHoamatCharacterAnim* AHoamatCharacter::AnimOf(USkeletalMeshComponent* Component) const
{
	return Cast<UHoamatCharacterAnim>(Component->GetAnimInstance());
}

float AHoamatCharacter::GetSlider(FName Id) const
{
	if (const float* Value = Look.Sliders.Find(Id))
	{
		return *Value;
	}
	const FHoamatSlider* Slider = Data ? Data->Sliders.FindByPredicate([Id](const FHoamatSlider& S) { return S.Id == Id; }) : nullptr;
	return Slider ? Slider->Default : 0;
}

void AHoamatCharacter::SetLook(const FHoamatLook& NewLook)
{
	Look = NewLook;
	if (!Data || !Body->GetSkeletalMeshAsset())
	{
		return;
	}

	TMap<FName, FTransform> FaceOffsets;
	TMap<FName, FTransform> BodyOffsets;
	const auto Accumulate = [](TMap<FName, FTransform>& Into, const TArray<FHoamatBoneOffset>& Offsets, float Weight)
	{
		for (const FHoamatBoneOffset& Offset : Offsets)
		{
			FTransform& Sum = Into.FindOrAdd(Offset.Bone, FTransform::Identity);
			Sum.SetTranslation(Sum.GetTranslation() + Offset.Translation * Weight);
			Sum.SetRotation((Sum.GetRotation() * FQuat::Slerp(FQuat::Identity, Offset.Rotation, Weight)).GetNormalized());
		}
	};

	for (const FHoamatSlider& Slider : Data->Sliders)
	{
		const float Value = FMath::Clamp(GetSlider(Slider.Id), Slider.Min, Slider.Max);
		if (Slider.Id == Data->SkinSlider)
		{
			if (Data->SkinTones.Num() > 1)
			{
				const float At = (Value - Slider.Min) / (Slider.Max - Slider.Min) * (Data->SkinTones.Num() - 1);
				const int32 First = FMath::Min(FMath::FloorToInt32(At), Data->SkinTones.Num() - 2);
				const FLinearColor Tone = FMath::Lerp(Data->SkinTones[First], Data->SkinTones[First + 1], At - First);
				for (UMaterialInstanceDynamic* Material : SkinMaterials)
				{
					Material->SetVectorParameterValue(TEXT("Tone"), Tone);
				}
			}
			continue;
		}
		const float Low = Value < 0 && Slider.Min < 0 ? Value / Slider.Min : 0;
		const float High = Value > 0 && Slider.Max > 0 ? Value / Slider.Max : 0;
		for (const TPair<const FHoamatSliderEnd*, float>& End : { TPair<const FHoamatSliderEnd*, float>(&Slider.Low, Low), TPair<const FHoamatSliderEnd*, float>(&Slider.High, High) })
		{
			for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get(), Jacket.Get(), Trousers.Get() })
			{
				Mesh->SetMorphTarget(End.Key->Morph, End.Value, false);
			}
			if (End.Value > 0)
			{
				Accumulate(FaceOffsets, End.Key->FaceOffsets, End.Value);
				Accumulate(BodyOffsets, End.Key->BodyOffsets, End.Value);
			}
		}
	}

	if (UHoamatCharacterAnim* Anim = AnimOf(Body))
	{
		Anim->Offsets = MoveTemp(BodyOffsets);
	}
	if (UHoamatCharacterAnim* Anim = AnimOf(Face))
	{
		Anim->Offsets = MoveTemp(FaceOffsets);
	}

	for (UMaterialInstanceDynamic* Material : HairMaterials)
	{
		Material->SetVectorParameterValue(TEXT("Colour"), Look.HairColour);
	}
	Hair->SetVisibility(Look.bHair);
	Jacket->SetVisibility(Look.bJacket);

	// the skin under worn clothes is not drawn at all, so it cannot poke through
	const TArray<FSkeletalMaterial>& Slots = Data->Body->GetMaterials();
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		const FString Name = Slots[Slot].MaterialSlotName.ToString();
		const bool bCovered = (Look.bJacket && Name.StartsWith(TEXT("under_jacket"))) || (Data->Trousers && Name.StartsWith(TEXT("under_trousers")));
		const FSkeletalMeshRenderData* RenderData = Data->Body->GetResourceForRendering();
		for (int32 Lod = 0; RenderData && Lod < RenderData->LODRenderData.Num(); ++Lod)
		{
			const TArray<FSkelMeshRenderSection>& Sections = RenderData->LODRenderData[Lod].RenderSections;
			for (int32 Section = 0; Section < Sections.Num(); ++Section)
			{
				if (Sections[Section].MaterialIndex == Slot)
				{
					Body->ShowMaterialSection(Slot, Section, !bCovered, Lod);
				}
			}
		}
	}
}

void AHoamatCharacter::SetFaceControls(const TMap<FName, float>& Controls)
{
	if (UHoamatCharacterAnim* Anim = AnimOf(Face))
	{
		Anim->Controls = Controls;
	}
}

void AHoamatCharacter::SetWalking(bool bWalking)
{
	bWalk = bWalking;
}

void AHoamatCharacter::HoldAnimation(float Seconds)
{
	Held = Seconds;
}

void AHoamatCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	UHoamatCharacterAnim* Anim = AnimOf(Body);
	if (Anim && Data)
	{
		Anim->Sequence = bWalk ? Data->Walk : Data->Idle;
		if (Anim->Sequence)
		{
			Anim->Time = FMath::Fmod(Held >= 0 ? Held : Time, Anim->Sequence->GetPlayLength());
		}
	}
}

TArray<UActorComponent*> AHoamatCharacter::GetCharacterComponents() const
{
	return { Body, Face, Jacket, Trousers, Hair, Brows };
}
