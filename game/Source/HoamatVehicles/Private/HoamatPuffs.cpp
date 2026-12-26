#include "HoamatPuffs.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 MaxPuffs = 120;
	constexpr int32 NumData = 5;    // colour, opacity, glow
}

UHoamatPuffs::UHoamatPuffs()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	SetUsingAbsoluteLocation(true);
	SetUsingAbsoluteRotation(true);
	SetUsingAbsoluteScale(true);
	NumCustomDataFloats = NumData;
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (Plane.Succeeded())
	{
		SetStaticMesh(Plane.Get());
	}
}

void UHoamatPuffs::Emit(const FHoamatPuff& Kind, const FVector& Location, const FVector& Velocity)
{
	if (Living.Num() >= MaxPuffs)
	{
		Living.RemoveAt(0);
	}
	Living.Add({ Kind, Location, Velocity, 0, FMath::FRandRange(0.f, 360.f) });
	SetComponentTickEnabled(true);
}

void UHoamatPuffs::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	for (int32 i = Living.Num() - 1; i >= 0; --i)
	{
		FLiving& Puff = Living[i];
		Puff.Age += DeltaTime;
		Puff.Velocity *= FMath::Exp(-1.5f * DeltaTime);
		Puff.Location += (Puff.Velocity + FVector(0, 0, Puff.Kind.Rise)) * DeltaTime;
		if (Puff.Age > Puff.Kind.Life)
		{
			Living.RemoveAt(i);
		}
	}

	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector Eye = Camera ? Camera->GetCameraLocation() : FVector::ZeroVector;
	// far clouds first, because they are see-through
	Living.Sort([&Eye](const FLiving& A, const FLiving& B)
		{ return FVector::DistSquared(A.Location, Eye) > FVector::DistSquared(B.Location, Eye); });
	if (GetInstanceCount() != Living.Num())
	{
		ClearInstances();
		TArray<FTransform> Empty;
		Empty.Init(FTransform::Identity, Living.Num());
		AddInstances(Empty, false, true);
	}
	for (int32 i = 0; i < Living.Num(); ++i)
	{
		const FLiving& Puff = Living[i];
		const float T = Puff.Age / Puff.Kind.Life;
		const float Size = FMath::Lerp(Puff.Kind.SizeFrom, Puff.Kind.SizeTo, FMath::Sqrt(T));
		// the plane looks up, turn that to the camera
		const FQuat Facing = FRotationMatrix::MakeFromZ(Eye - Puff.Location).ToQuat() * FQuat(FVector::UpVector, FMath::DegreesToRadians(Puff.Turn + 20 * T));
		UpdateInstanceTransform(i, FTransform(Facing, Puff.Location, FVector(Size / 100)), true, false, true);
		const float Fade = FMath::Min(T * 8, 1.f) * FMath::Square(1 - T);
		const float Values[NumData] = { Puff.Kind.Colour.R, Puff.Kind.Colour.G, Puff.Kind.Colour.B, Puff.Kind.Colour.A * Fade, Puff.Kind.Glow * (1 - T) };
		SetCustomData(i, MakeArrayView(Values, NumData), false);
	}
	MarkRenderStateDirty();
	if (Living.Num() == 0)
	{
		SetComponentTickEnabled(false);
	}
}
