#include "HoamatAnimalModel.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatAnimalModel, Log, All);

namespace
{
	/** Keeps the time inside the motion */
	float Wrap(const FAnimalModel::FMotion& Motion, float Time)
	{
		return Motion.bLoop ? FMath::Fmod(Time, Motion.Seconds) : FMath::Min(Time, Motion.Seconds);
	}

	struct FAnimalProxy : public FAnimInstanceProxy
	{
		using FAnimInstanceProxy::FAnimInstanceProxy;

		const UAnimSequence* Now = nullptr;
		const UAnimSequence* Before = nullptr;
		float NowTime = 0, BeforeTime = 0, Share = 1;

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			const UHoamatAnimalAnim* From = CastChecked<UHoamatAnimalAnim>(Instance);
			Now = From->Now;
			Before = From->Before;
			NowTime = From->NowTime;
			BeforeTime = From->BeforeTime;
			Share = From->Share;
		}

		static void Read(const UAnimSequence& Clip, float Time, FPoseContext& Out)
		{
			FAnimationPoseData Data(Out);
			Clip.GetAnimationPose(Data, FAnimExtractContext(double(FMath::Clamp(Time, 0.f, Clip.GetPlayLength())), false));
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			if (!Now)
			{
				Output.ResetToRefPose();
				return true;
			}
			if (!Before || Share >= 1)
			{
				Read(*Now, NowTime, Output);
				return true;
			}
			FPoseContext New(Output), Old(Output);
			Read(*Now, NowTime, New);
			Read(*Before, BeforeTime, Old);
			FAnimationPoseData NewData(New), OldData(Old), Data(Output);
			FAnimationRuntime::BlendTwoPosesTogether(NewData, OldData, FMath::SmoothStep(0.f, 1.f, Share), Data);
			return true;
		}
	};

	TArray<FName> NamesOf(const FJsonObject& From, const TCHAR* Field)
	{
		TArray<FName> Out;
		TArray<FString> Strings;
		From.TryGetStringArrayField(Field, Strings);
		for (const FString& Name : Strings)
		{
			Out.Add(FName(*Name));
		}
		return Out;
	}

	template <typename T>
	T* LoadPart(const FString& Path)
	{
		T* Part = LoadObject<T>(nullptr, *Path);
		if (!Part)
		{
			UE_LOG(LogHoamatAnimalModel, Warning, TEXT("%s is missing"), *Path);
		}
		return Part;
	}
}

FAnimInstanceProxy* UHoamatAnimalAnim::CreateAnimInstanceProxy()
{
	return new FAnimalProxy(this);
}

TSharedPtr<FAnimalModel> FAnimalModel::Load(const FJsonObject& From, AActor& InHolder, float View)
{
	TSharedPtr<FAnimalModel> Out = MakeShared<FAnimalModel>();
	const FString Folder = From.GetStringField(TEXT("folder")), Name = From.GetStringField(TEXT("name"));
	Out->Holder = &InHolder;
	USkeletalMesh* Skeletal = LoadPart<USkeletalMesh>(Folder / TEXT("SK_") + Name);
	UStaticMesh* Far = LoadPart<UStaticMesh>(Folder / TEXT("SM_") + Name + TEXT("Far"));
	const TSharedPtr<FJsonObject>* Rows = nullptr;
	if (!Skeletal || !Far || !From.TryGetObjectField(TEXT("motions"), Rows))
	{
		return nullptr;
	}
	Out->Skeletal.Reset(Skeletal);
	double Number = 0;
	const auto Read = [&Number](const FJsonObject& Object, const TCHAR* Field, float Default)
	{
		return Object.TryGetNumberField(Field, Number) ? float(Number) : Default;
	};
	Out->ModelHeight = Read(From, TEXT("height"), 1);
	Out->NearWithin = Read(From, TEXT("near_within"), 45);
	Out->MiddleFrom = Read(From, TEXT("middle_from"), 12);
	Out->NearMost = int32(Read(From, TEXT("near_most"), 16));
	Out->TextureRows = int32(Read(From, TEXT("rows"), 1));
	From.TryGetBoolField(TEXT("young"), Out->bYoung);
	for (const auto& Item : (*Rows)->Values)
	{
		const FJsonObject& J = *Item.Value->AsObject();
		FMotion& Motion = Out->Motions.AddDefaulted_GetRef();
		Out->Names.Add(FName(*Item.Key));
		Motion.Clip.Reset(LoadPart<UAnimSequence>(Folder / TEXT("A_") + Name + TEXT("_") + FString(*Item.Key)));
		Motion.First = int32(Read(J, TEXT("first"), 0));
		Motion.Frames = int32(Read(J, TEXT("frames"), 1));
		Motion.Seconds = Read(J, TEXT("seconds"), 1);
		Motion.Metres = Read(J, TEXT("metres"), 0);
		J.TryGetBoolField(TEXT("loop"), Motion.bLoop);
		if (!Motion.Clip.IsValid())
		{
			return nullptr;
		}
		Motion.Start = FMath::Max(0.f, Motion.Clip->GetPlayLength() - Motion.Seconds);
	}
	if (Out->Find(TEXT("Stand")) == INDEX_NONE)
	{
		return nullptr;
	}
	Out->Slots = NamesOf(From, TEXT("variant_slots"));
	Out->HornSlots = NamesOf(From, TEXT("horn_slots"));
	Out->BellSlots = NamesOf(From, TEXT("bell_slots"));
	for (const FName& Variant : NamesOf(From, TEXT("variants")))
	{
		TArray<TStrongObjectPtr<UMaterialInterface>>& Coat = Out->Coats.AddDefaulted_GetRef();
		for (const FName& Slot : Out->Slots)
		{
			Coat.Emplace(LoadPart<UMaterialInterface>(FString::Printf(TEXT("%s/MI_%s_%s_%s"), *Folder, *Name, *Variant.ToString(), *Slot.ToString())));
		}
		UInstancedStaticMeshComponent* Part = NewObject<UInstancedStaticMeshComponent>(&InHolder);
		Part->SetStaticMesh(Far);
		Part->SetMaterial(0, LoadPart<UMaterialInterface>(FString::Printf(TEXT("%s/MI_%s_%s_Far"), *Folder, *Name, *Variant.ToString())));
		Part->SetNumCustomDataFloats(3);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetupAttachment(InHolder.GetRootComponent());
		Part->RegisterComponent();
		Part->SetCullDistances(0, int32(View * 120));
		Out->Fars.AddDefaulted_GetRef().Mesh = Part;
	}
	return Out->Fars.Num() ? Out : nullptr;
}

int32 FAnimalModel::CountNear() const
{
	int32 Number = 0;
	for (const FNear& Near : Nears)
	{
		Number += Near.Id != INDEX_NONE;
	}
	return Number;
}

int32 FAnimalModel::CountFar() const
{
	int32 Number = 0;
	for (const FFar& Far : Fars)
	{
		Number += Far.Mesh.IsValid() ? Far.Mesh->GetInstanceCount() : 0;
	}
	return Number;
}

void FAnimalModel::Begin(float Seconds)
{
	List.Reset();
	Step = Seconds;
	++Frame;
}

void FAnimalModel::Change(FState& State, int32 Motion, float Start, float Fade) const
{
	State.Before = State.Motion;
	State.BeforeTime = State.Time;
	State.Motion = Motion;
	State.Time = Start;
	State.Fade = State.Before == INDEX_NONE ? 1 : 0;
	State.FadeSeconds = Fade;
}

void FAnimalModel::Add(const FAnimal& Animal, int32 Group, bool bFirst, const FVector& Ground, float Height, const FVector& Viewer)
{
	static const FName Stand(TEXT("Stand")), Graze(TEXT("Graze")), Lie(TEXT("Lie")), LieDown(TEXT("LieDown")), GetUp(TEXT("GetUp")), Walk(TEXT("Walk")), Run(TEXT("Run")), Alert(TEXT("Alert")), Jump(TEXT("Jump")), Tumble(TEXT("Tumble"));
	FName Want = Stand;
	switch (Animal.Pose)
	{
	case EAnimalPose::Graze: Want = Graze; break;
	case EAnimalPose::Lie: Want = Lie; break;
	case EAnimalPose::Walk: Want = Walk; break;
	case EAnimalPose::Run: case EAnimalPose::Charge: Want = Run; break;
	case EAnimalPose::Alert: Want = Alert; break;
	case EAnimalPose::Jump: Want = Jump; break;
	case EAnimalPose::Tumble: Want = Tumble; break;
	case EAnimalPose::GetUp: Want = GetUp; break;
	default: break;
	}
	FState& State = States.FindOrAdd(Animal.Id);
	State.Seen = Frame;
	const FName Has = State.Motion == INDEX_NONE ? NAME_None : Names[State.Motion];
	const bool bEnded = State.Motion != INDEX_NONE && !Motions[State.Motion].bLoop && State.Time >= Motions[State.Motion].Seconds;
	const bool bCalm = Want == Stand || Want == Graze || Want == Alert;
	float Fade = 0.35f;
	if (Want == Lie && !Has.IsNone() && Has != Lie && !(Has == LieDown && bEnded))
	{
		Want = LieDown;
	}
	else if (bCalm && (Has == Lie || Has == LieDown || (Has == GetUp && !bEnded)))
	{
		// the core lets it stand at once, the body needs a moment
		Want = GetUp;
	}
	if ((Has == LieDown && Want == Lie) || (Has == Lie && Want == GetUp))
	{
		Fade = 0.15f;
	}
	int32 Index = Find(Want);
	if (Index == INDEX_NONE)
	{
		Index = Find(Stand);
	}
	if (State.Motion != Index)
	{
		const FMotion& New = Motions[Index];
		Change(State, Index, New.bLoop && Has != LieDown ? Animal.Tint * New.Seconds : 0, Fade);
	}
	const FMotion& Motion = Motions[State.Motion];
	const float Size = Animal.Size * Height / ModelHeight;
	// the feet stay where they are on the ground
	const float Rate = Motion.Metres > 0 ? FMath::Clamp(float(Animal.Velocity.Size()) * Motion.Seconds / (Motion.Metres * Size), 0.3f, 2.5f) : 1;
	State.Time = Wrap(Motion, State.Time + Step * Rate);
	State.Fade = FMath::Min(1.f, State.Fade + Step / State.FadeSeconds);

	FShown One;
	One.Id = Animal.Id;
	One.Motion = State.Motion;
	One.Time = State.Time;
	One.Before = State.Fade < 1 ? State.Before : INDEX_NONE;
	One.BeforeTime = State.BeforeTime;
	One.Share = State.Fade;
	// a farm has one breed and now and then another cow
	const int32 Breed = (Group * 7 + 3) % 10;
	One.Variant = ((Breed < 5 ? 0 : Breed < 8 ? 1 : 2) + (Animal.Tint > 0.85f ? 1 : 0)) % Fars.Num();
	One.bHorns = !bYoung && Animal.Id % 5 < 3;
	One.bBell = !bYoung && bFirst;
	const FRotator Turn(Animal.Pose == EAnimalPose::Tumble ? Animal.Spin : 0, Animal.Yaw, 0);
	// it turns around its middle, not around its feet
	const FVector Middle(0, 0, Height * 55 * Animal.Size);
	One.At = FTransform(Turn, Ground + Middle - Turn.RotateVector(Middle), FVector(Size));
	One.Distance = float(FVector::Dist(Ground, Viewer));
	List.Add(One);
}

FVector3f FAnimalModel::RowsOf(const FShown& One) const
{
	const FMotion& Motion = Motions[One.Motion];
	const float At = FMath::Clamp(One.Time / Motion.Seconds, 0.f, 1.f) * (Motion.bLoop ? Motion.Frames : Motion.Frames - 1);
	const int32 Row = FMath::FloorToInt32(At);
	const auto Place = [&](int32 Number)
	{
		Number = Motion.bLoop ? Number % Motion.Frames : FMath::Min(Number, Motion.Frames - 1);
		return (Motion.First + Number + 0.5f) / TextureRows;
	};
	return FVector3f(Place(Row), Place(Row + 1), At - Row);
}

void FAnimalModel::Dress(FNear& Near, const FShown& One)
{
	USkeletalMeshComponent* Mesh = Near.Mesh.Get();
	Near.Id = One.Id;
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		Mesh->SetMaterialByName(Slots[i], Coats[One.Variant][i].Get());
	}
	const auto Show = [&](const TArray<FName>& Which, bool bShow)
	{
		for (const FName& Slot : Which)
		{
			const int32 Index = Mesh->GetMaterialIndex(Slot);
			for (int32 Lod = 0; Index != INDEX_NONE && Lod < Mesh->GetNumLODs(); ++Lod)
			{
				// no section: with one the middle version would take the material of that section instead
				Mesh->ShowMaterialSection(Index, INDEX_NONE, bShow, Lod);
			}
		}
	};
	Show(HornSlots, One.bHorns);
	Show(BellSlots, One.bBell);
}

void FAnimalModel::End()
{
	AActor* Actor = Holder.Get();
	if (!Actor || !Skeletal.IsValid())
	{
		return;
	}
	List.Append(Extra);
	for (FFar& Far : Fars)
	{
		Far.Places.Reset();
		Far.Rows.Reset();
	}
	for (FNear& Near : Nears)
	{
		Near.bUsed = false;
	}
	// the nearest get a skeleton; who has one keeps it a little longer
	TArray<TPair<float, int32>> Order;
	for (int32 i = 0; i < List.Num(); ++i)
	{
		const bool bHas = Nears.ContainsByPredicate([&](const FNear& Near) { return Near.Id == List[i].Id; });
		const float Distance = List[i].Distance * (bHas ? 0.9f : 1.f);
		if (Distance < NearWithin * 100 && !List[i].bFar)
		{
			Order.Emplace(Distance, i);
		}
	}
	Order.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
	Order.SetNum(FMath::Min(Order.Num(), NearMost));
	TBitArray<> bNear(false, List.Num());
	TArray<int32> Homeless;
	const auto Place = [&](FNear& Near, const FShown& One)
	{
		USkeletalMeshComponent* Mesh = Near.Mesh.Get();
		Near.bUsed = true;
		if (!Mesh)
		{
			return;
		}
		Mesh->SetVisibility(true);
		Mesh->SetWorldTransform(One.At);
		Mesh->SetForcedLOD(One.Distance < MiddleFrom * 100 || Mesh->GetNumLODs() < 2 ? 1 : 2);
		if (UHoamatAnimalAnim* Anim = Cast<UHoamatAnimalAnim>(Mesh->GetAnimInstance()))
		{
			Anim->Now = Motions[One.Motion].Clip.Get();
			Anim->NowTime = One.Time + Motions[One.Motion].Start;
			Anim->Before = One.Before == INDEX_NONE ? nullptr : Motions[One.Before].Clip.Get();
			Anim->BeforeTime = One.BeforeTime + (One.Before == INDEX_NONE ? 0 : Motions[One.Before].Start);
			Anim->Share = One.Share;
		}
	};
	for (const TPair<float, int32>& Item : Order)
	{
		bNear[Item.Value] = true;
		const FShown& One = List[Item.Value];
		if (FNear* Near = Nears.FindByPredicate([&](const FNear& Try) { return Try.Id == One.Id; }))
		{
			Place(*Near, One);
		}
		else
		{
			Homeless.Add(Item.Value);
		}
	}
	for (const int32 Index : Homeless)
	{
		FNear* Near = Nears.FindByPredicate([](const FNear& Try) { return !Try.bUsed; });
		if (!Near)
		{
			USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor);
			Mesh->SetSkeletalMesh(Skeletal.Get());
			Mesh->SetAnimInstanceClass(UHoamatAnimalAnim::StaticClass());
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetGenerateOverlapEvents(false);
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			// lying and jumping go beyond the standing shape
			Mesh->SetBoundsScale(1.4f);
			Mesh->SetupAttachment(Actor->GetRootComponent());
			Mesh->RegisterComponent();
			Near = &Nears.AddDefaulted_GetRef();
			Near->Mesh = Mesh;
		}
		if (Near->Mesh.IsValid())
		{
			Dress(*Near, List[Index]);
		}
		Place(*Near, List[Index]);
	}
	for (FNear& Near : Nears)
	{
		if (!Near.bUsed && Near.Id != INDEX_NONE)
		{
			Near.Id = INDEX_NONE;
			if (USkeletalMeshComponent* Mesh = Near.Mesh.Get())
			{
				Mesh->SetVisibility(false);
			}
		}
	}

	for (int32 i = 0; i < List.Num(); ++i)
	{
		if (!bNear[i])
		{
			FFar& Far = Fars[List[i].Variant];
			Far.Places.Add(List[i].At);
			Far.Rows.Add(RowsOf(List[i]));
		}
	}
	for (FFar& Far : Fars)
	{
		UInstancedStaticMeshComponent* Mesh = Far.Mesh.Get();
		if (!Mesh)
		{
			continue;
		}
		const int32 Old = Mesh->GetInstanceCount(), Want = Far.Places.Num();
		if (Want == 0)
		{
			if (Old > 0)
			{
				Mesh->ClearInstances();
			}
			continue;
		}
		if (Old > Want)
		{
			TArray<int32> Surplus;
			for (int32 i = Old - 1; i >= Want; --i)
			{
				Surplus.Add(i);
			}
			Mesh->RemoveInstances(Surplus, true);
		}
		else if (Old < Want)
		{
			Mesh->AddInstances(TArray<FTransform>(Far.Places.GetData() + Old, Want - Old), false, true);
		}
		for (int32 i = 0; i < Want; ++i)
		{
			Mesh->SetCustomData(i, MakeArrayView(&Far.Rows[i].X, 3), false);
		}
		Mesh->BatchUpdateInstancesTransforms(0, Far.Places, true, true, true);
	}
	for (auto It = States.CreateIterator(); It; ++It)
	{
		if (It->Value.Seen != Frame)
		{
			It.RemoveCurrent();
		}
	}
}
