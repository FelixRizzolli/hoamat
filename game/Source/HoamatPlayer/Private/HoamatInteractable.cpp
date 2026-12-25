#include "HoamatInteractable.h"

#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "HoamatInteractor.h"
#include "HoamatPerson.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPlayerWorld.h"
#include "HoamatUseBook.h"

const FHoamatUseBook& FHoamatUseBook::Get()
{
	static const FHoamatUseBook Book = []
	{
		FHoamatUseBook New;
		FHoamatPlayerSettings::Read(TEXT("interactions.json"), StaticStruct(), &New);
		return New;
	}();
	return Book;
}

UHoamatInteractable::UHoamatInteractable()
{
	PrimaryComponentTick.bCanEverTick = true;
	// only moving doors work every frame
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

const FHoamatUseKind& UHoamatInteractable::GetKind() const
{
	static const FHoamatUseKind None;
	const FHoamatUseKind* Found = FHoamatUseBook::Get().Kinds.Find(Kind);
	return Found ? *Found : None;
}

FText UHoamatInteractable::GetVerb() const
{
	if (!Verb.IsEmpty())
	{
		return Verb;
	}
	const FHoamatUseKind& Data = GetKind();
	return HoamatPlayerText(IsOpen() && !Data.VerbBack.IsEmpty() ? Data.VerbBack : Data.Verb);
}

void UHoamatInteractable::BeginPlay()
{
	Super::BeginPlay();
	Closed = GetRelativeTransform();
	if (UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
	{
		World->Add(this);
	}
}

void UHoamatInteractable::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UHoamatPlayerWorld* World = GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
	{
		World->Remove(this);
	}
	Super::EndPlay(Reason);
}

void UHoamatInteractable::Use(AHoamatPerson& By)
{
	const FHoamatUseKind& Data = GetKind();
	switch (Data.Use)
	{
	case EHoamatUse::Door:
	{
		User = &By;
		// a positive turn moves the leaf, which lies along Y, towards -X
		const double Side = GetComponentTransform().InverseTransformPosition(By.GetActorLocation()).X;
		SetOpen(IsOpen() ? 0 : Data.bBothWays && Side < 0 ? -1 : 1, false);
		break;
	}
	case EHoamatUse::Sit:
		By.GetInteractor()->SitOn(this);
		break;
	case EHoamatUse::Read:
		By.GetInteractor()->OnRead.Broadcast(Subject, Reading);
		break;
	case EHoamatUse::Take:
		By.GetInteractor()->Items.FindOrAdd(Item) += Count;
		bEnabled = false;
		break;
	default:
		break;
	}
	OnUsed.Broadcast(*this, By);
	if (Data.Use == EHoamatUse::Take)
	{
		GetOwner()->Destroy();
	}
}

void UHoamatInteractable::SetOpen(float Wanted, bool bAtOnce)
{
	Target = FMath::Clamp(Wanted, -1.f, 1.f);
	OpenTime = 0;
	if (bAtOnce)
	{
		MoveDoor(Target);
	}
	SetComponentTickEnabled(true);
}

void UHoamatInteractable::MoveDoor(float To)
{
	const FHoamatUseKind& Data = GetKind();
	Open = To;
	const FQuat Turn = FRotator(0, Data.OpenTurn * Open, 0).Quaternion();
	SetRelativeLocationAndRotation(Closed.GetLocation() + Closed.TransformVectorNoScale(FVector(Data.OpenSlide * FMath::Abs(Open), 0, 0)), Closed.GetRotation() * Turn);
}

void UHoamatInteractable::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function)
{
	Super::TickComponent(DeltaTime, TickType, Function);
	const FHoamatUseKind& Data = GetKind();
	if (Open != Target)
	{
		const float Before = Open;
		const float Rest = FMath::Abs(Target - Open);
		// starts and stops softly
		const float Speed = FMath::Clamp(FMath::Min(1 - Rest, Rest) * 5, 0.35f, 1.4f) / FMath::Max(0.05f, Data.Seconds);
		MoveDoor(FMath::FInterpConstantTo(Open, Target, DeltaTime, Speed));

		// a door does not push through the person that stands in its way, it waits
		if (const AHoamatPerson* Near = User.Get())
		{
			TArray<USceneComponent*> Leaf;
			GetChildrenComponents(true, Leaf);
			const UCapsuleComponent* Capsule = Near->GetCapsuleComponent();
			for (USceneComponent* Part : Leaf)
			{
				UPrimitiveComponent* Solid = Cast<UPrimitiveComponent>(Part);
				if (Solid && Solid->IsQueryCollisionEnabled() && Solid->OverlapComponent(Capsule->GetComponentLocation(), Capsule->GetComponentQuat(), Capsule->GetCollisionShape(-2)))
				{
					MoveDoor(Before);
					break;
				}
			}
		}
		return;
	}
	if (Open != 0 && Data.CloseAfter > 0)
	{
		OpenTime += DeltaTime;
		if (OpenTime > Data.CloseAfter)
		{
			SetOpen(0, false);
		}
		return;
	}
	SetComponentTickEnabled(false);
}
