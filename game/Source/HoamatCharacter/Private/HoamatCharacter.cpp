#include "HoamatCharacter.h"

#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "HoamatCatalog.h"
#include "HoamatCharacterAnim.h"
#include "HoamatCharacterPart.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/UObjectIterator.h"

AHoamatCharacter::AHoamatCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Face = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Face"));
	Top = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Top"));
	Bottom = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Bottom"));
	for (USkeletalMeshComponent* Mesh : { Face.Get(), Top.Get(), Bottom.Get() })
	{
		Mesh->SetupAttachment(Body);
	}
	for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get(), Top.Get(), Bottom.Get() })
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		// the shape changes at runtime, so the bounds must not be tight
		Mesh->BoundsScale = 1.3f;
	}
	Hair = CreateDefaultSubobject<UGroomComponent>(TEXT("Hair"));
	Beard = CreateDefaultSubobject<UGroomComponent>(TEXT("Beard"));
	Brows = CreateDefaultSubobject<UGroomComponent>(TEXT("Brows"));
	Lashes = CreateDefaultSubobject<UGroomComponent>(TEXT("Lashes"));
	for (UGroomComponent* Groom : { Hair.Get(), Beard.Get(), Brows.Get(), Lashes.Get() })
	{
		Groom->SetupAttachment(Face);
	}
}

void AHoamatCharacter::BeginPlay()
{
	Super::BeginPlay();
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->IsChildOf<UHoamatCharacterPart>() && !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			Parts.Add(NewObject<UHoamatCharacterPart>(this, *It));
		}
	}
	Parts.Sort([](const UHoamatCharacterPart& A, const UHoamatCharacterPart& B)
	{
		return A.GetOrder() != B.GetOrder() ? A.GetOrder() < B.GetOrder() : A.GetClass()->GetName() < B.GetClass()->GetName();
	});
	Data = nullptr;
	SetLook(Look);
}

/** Puts on the meshes of the chosen base body */
void AHoamatCharacter::Build()
{
	if (!Data || !Data->Body || !Data->Face)
	{
		UE_LOG(LogTemp, Error, TEXT("HoamatCharacter without data"));
		return;
	}
	HairStyle = INDEX_NONE;
	Skin = INDEX_NONE;
	for (UGroomComponent* Groom : { Hair.Get(), Beard.Get(), Brows.Get(), Lashes.Get() })
	{
		Groom->SetGroomAsset(nullptr);
	}
	Body->SetSkeletalMeshAsset(Data->Body);
	Face->SetSkeletalMeshAsset(Data->Face);
	Top->SetSkeletalMeshAsset(Data->Top);
	Bottom->SetSkeletalMeshAsset(Data->Bottom);
	Top->SetLeaderPoseComponent(Body);
	Bottom->SetLeaderPoseComponent(Body);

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
	SetGroom(Beard, Data->Beard);
	SetGroom(Brows, Data->Brows);
	SetGroom(Lashes, Data->Lashes);
	for (UHoamatCharacterPart* Part : Parts)
	{
		Part->Build(*this);
	}
}

void AHoamatCharacter::SetGroom(UGroomComponent* Component, const FHoamatGroom& Groom)
{
	// without this the dynamic materials of the last groom would stay on the new one
	Component->EmptyOverrideMaterials();
	Component->SetGroomAsset(Groom.Groom, Groom.Binding);
	for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
	{
		Component->CreateDynamicMaterialInstance(Slot);
	}
}

void AHoamatCharacter::SetSkin(int32 Index)
{
	Skin = Index;
	const FHoamatSkin& Wanted = Data->Skins[Index];
	const TArray<FName> FaceSlots = Face->GetMaterialSlotNames();
	for (int32 Slot = 0; Slot < FaceSlots.Num(); ++Slot)
	{
		if (const TObjectPtr<UMaterialInterface>* Material = Wanted.Face.Find(FaceSlots[Slot]))
		{
			Face->SetMaterial(Slot, *Material);
		}
	}
	for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
	{
		Body->SetMaterial(Slot, Wanted.Body);
	}
}

float AHoamatCharacter::GetEyeHeight() const
{
	return Face->GetBoneLocation(TEXT("FACIAL_L_Eye")).Z - GetActorLocation().Z;
}

void AHoamatCharacter::SetHairLod(int32 Lod)
{
	for (UGroomComponent* Groom : { Hair.Get(), Beard.Get() })
	{
		Groom->SetForcedLOD(Lod);
	}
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
	if (Slider)
	{
		return Slider->Default;
	}
	const FHoamatEntry* Entry = FHoamatCatalog::Get().Find(Id);
	return Entry ? Entry->Default : 0;
}

FName AHoamatCharacter::GetChoice(FName Id) const
{
	if (const FName* Value = Look.Choices.Find(Id))
	{
		return *Value;
	}
	const FHoamatEntry* Entry = FHoamatCatalog::Get().Find(Id);
	return Entry ? Entry->DefaultOption : NAME_None;
}

FLinearColor AHoamatCharacter::GetColour(FName Id) const
{
	if (const FLinearColor* Value = Look.Colours.Find(Id))
	{
		return *Value;
	}
	const FHoamatEntry* Entry = FHoamatCatalog::Get().Find(Id);
	return Entry ? Entry->DefaultColour : FLinearColor::White;
}

void AHoamatCharacter::SetLook(const FHoamatLook& NewLook)
{
	Look = NewLook;
	UHoamatCharacterData* Wanted = People.IsValidIndex(Look.Person) ? People[Look.Person].Get() : nullptr;
	if (Wanted != Data)
	{
		Data = Wanted;
		Build();
	}
	if (!Data || !Body->GetSkeletalMeshAsset())
	{
		return;
	}

	const int32 FaceBones = Face->GetSkeletalMeshAsset() ? Face->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum() : 0;
	const int32 BodyBones = Body->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum();
	FHoamatPose FacePose;
	FHoamatPose BodyPose;
	const auto Accumulate = [](FHoamatPose& Into, int32 Num, const FHoamatJoints& Joints, float Weight)
	{
		if (!Into.Moves.Num())
		{
			Into.Moves.SetNumZeroed(Num);
			Into.Turns.SetNumZeroed(Num);
		}
		for (int32 Index = 0; Index < Joints.Bones.Num(); ++Index)
		{
			const int32 Bone = Joints.Bones[Index];
			if (Bone < Num)
			{
				Into.Moves[Bone] += Joints.Moves[Index] * Weight;
				Into.Turns[Bone] += Joints.Turns[Index] * Weight;
			}
		}
	};

	Shape.Reset();
	++ShapeRevision;
	const auto WeightOf = [](const FHoamatSlider& Slider, float Value, bool bHigh)
	{
		const float Limit = bHigh ? Slider.Max : Slider.Min;
		return (bHigh ? Value > 0 : Value < 0) && (bHigh ? Limit > 0 : Limit < 0) ? Value / Limit : 0.0f;
	};
	TMap<FName, float> Sum;
	for (const FHoamatSlider& Slider : Data->Sliders)
	{
		if (!Slider.Shared.IsNone())
		{
			const float Value = ShapeValue(Slider, false);
			Sum.FindOrAdd(Slider.Shared) += WeightOf(Slider, Value, false) + WeightOf(Slider, Value, true);
		}
	}
	for (const FHoamatSlider& Slider : Data->Sliders)
	{
		if (Slider.Id == Data->SkinSlider)
		{
			if (Data->Skins.Num())
			{
				const float At = (FMath::Clamp(GetSlider(Slider.Id), Slider.Min, Slider.Max) - Slider.Min) / (Slider.Max - Slider.Min);
				const int32 Index = FMath::RoundToInt32(At * (Data->Skins.Num() - 1));
				if (Index != Skin)
				{
					SetSkin(Index);
				}
			}
			continue;
		}
		for (int32 Side = 0; Side < (Slider.HasSides() ? 2 : 1); ++Side)
		{
			const float Value = ShapeValue(Slider, Side == 1);
			for (const bool bHigh : { false, true })
			{
				const FHoamatSliderEnd& End = Side ? (bHigh ? Slider.HighRight : Slider.LowRight) : (bHigh ? Slider.High : Slider.Low);
				if (End.Morph.IsNone())
				{
					continue;
				}
				float Weight = WeightOf(Slider, Value, bHigh);
				if (const float* Total = Sum.Find(Slider.Shared))
				{
					Weight *= FMath::Min(1.0f, Slider.SharedLimit / FMath::Max(*Total, UE_SMALL_NUMBER));
				}
				Shape.Add(End.Morph, Weight);
				// a mesh that was not split into halves takes the mean of the two
				if (Slider.HasSides())
				{
					Shape.FindOrAdd(FName(*(Slider.Id.ToString() + (bHigh ? TEXT("_high") : TEXT("_low"))))) += Weight * 0.5f;
				}
				if (Weight > 0)
				{
					Accumulate(FacePose, FaceBones, End.Face, Weight);
					Accumulate(BodyPose, BodyBones, End.Body, Weight);
				}
			}
		}
	}
	for (USkeletalMeshComponent* Mesh : { Body.Get(), Face.Get(), Top.Get(), Bottom.Get() })
	{
		ApplyShape(Mesh);
	}

	if (UHoamatCharacterAnim* Anim = AnimOf(Body))
	{
		Anim->Offsets = MoveTemp(BodyPose);
	}
	if (UHoamatCharacterAnim* Anim = AnimOf(Face))
	{
		Anim->Offsets = MoveTemp(FacePose);
	}

	const int32 Style = Data->HairStyles.IsValidIndex(Look.HairStyle) ? Look.HairStyle : INDEX_NONE;
	if (Style != HairStyle)
	{
		HairStyle = Style;
		SetGroom(Hair, Style == INDEX_NONE ? FHoamatGroom() : Data->HairStyles[Style]);
	}
	for (UGroomComponent* Groom : { Hair.Get(), Beard.Get(), Brows.Get(), Lashes.Get() })
	{
		for (int32 Slot = 0; Slot < Groom->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Groom->GetMaterial(Slot)))
			{
				Material->SetScalarParameterValue(TEXT("hairMelanin"), Look.HairMelanin);
				Material->SetScalarParameterValue(TEXT("hairRedness"), Look.HairRedness);
				Material->SetVectorParameterValue(TEXT("hairDye"), Look.HairDye);
			}
		}
	}
	Beard->SetVisibility(Look.bBeard);
	ResetFrames = 3;
	Top->SetVisibility(Look.bTop);
	Bottom->SetVisibility(Look.bBottom);

	// the skin under worn clothes is not drawn at all, so it cannot poke through
	const TArray<FSkeletalMaterial>& Slots = Data->Body->GetMaterials();
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		const FString Name = Slots[Slot].MaterialSlotName.ToString();
		const bool bCovered = (Look.bTop && Name.StartsWith(TEXT("under_top"))) || (Look.bBottom && Name.StartsWith(TEXT("under_bottom")));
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

	for (UHoamatCharacterPart* Part : Parts)
	{
		Part->Apply(*this, Look);
	}
}

float AHoamatCharacter::ShapeValue(const FHoamatSlider& Slider, bool bRight) const
{
	float Value = GetSlider(Slider.Id);
	if (bRight)
	{
		if (const float* Own = Look.Sliders.Find(FHoamatCatalog::RightOf(Slider.Id)))
		{
			Value = *Own;
		}
	}
	Value = FMath::Clamp(Value, Slider.Min, Slider.Max);
	// age is one slider for the player, the one of the skin: folds and slacker shapes come with it
	if (Slider.Id == TEXT("face_age") || Slider.Id == TEXT("body_age"))
	{
		Value = FMath::Clamp(GetSlider(TEXT("skin_age")), 0.0f, 1.0f);
	}
	// a face preset is no slider of its own: the two chosen ones share it by the mix
	const FString Id = Slider.Id.ToString();
	if (Id.StartsWith(TEXT("face_preset_")))
	{
		const FName Preset(*Id.RightChop(12));
		const float Mix = FMath::Clamp(GetSlider(TEXT("face_mix")), 0.0f, 1.0f);
		Value = (GetChoice(TEXT("face_shape")) == Preset ? 1 - Mix : 0) + (GetChoice(TEXT("face_shape_b")) == Preset ? Mix : 0);
	}
	return Value;
}

void AHoamatCharacter::ApplyShape(USkeletalMeshComponent* Mesh) const
{
	for (const TPair<FName, float>& Weight : Shape)
	{
		Mesh->SetMorphTarget(Weight.Key, Weight.Value, true);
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

void AHoamatCharacter::SetStill(bool bStill)
{
	bRest = bStill;
}

void AHoamatCharacter::HoldAnimation(float Seconds)
{
	Held = Seconds;
}

void AHoamatCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	// the head jumps when the look changes; simulated hair would be flung about by that
	if (ResetFrames > 0)
	{
		--ResetFrames;
		Hair->ResetSimulation();
		Beard->ResetSimulation();
	}
	for (UHoamatCharacterPart* Part : Parts)
	{
		Part->Tick(*this, DeltaSeconds);
	}
	UHoamatCharacterAnim* Anim = AnimOf(Body);
	if (Anim && Data)
	{
		Anim->Sequence = bRest ? nullptr : bWalk ? Data->Walk : Data->Idle;
		if (Anim->Sequence)
		{
			Anim->Time = FMath::Fmod(Held >= 0 ? Held : Time, Anim->Sequence->GetPlayLength());
		}
	}
}

TArray<UActorComponent*> AHoamatCharacter::GetCharacterComponents() const
{
	return { Body, Face, Top, Bottom, Hair, Beard, Brows, Lashes };
}
