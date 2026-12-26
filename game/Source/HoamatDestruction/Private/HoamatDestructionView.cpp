#include "HoamatDestructionView.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "HoamatDestructionSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr double Cm = 100;
	/** Side of the squares in metres that share their instances */
	constexpr double Square = 64;
	constexpr int32 NumData = 4;
	const FVector Nothing = FVector::ZeroVector;
	/** To which side of the row the broken plants lie in their meshes: -1 is -y. Measured on the field gate; the rows have the same axes. */
	constexpr double FallenSide = -1;
	/** What is left of a colour after a fire */
	constexpr double Char = 0.09;

	uint32 Hash(uint32 X)
	{
		X ^= X >> 16;
		X *= 0x45d9f3bU;
		return X ^ (X >> 16);
	}
}

AHoamatDestructionView::AHoamatDestructionView()
{
	PrimaryActorTick.bCanEverTick = true;
	// vehicles have to lose their speed, and things their collision, before physics
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(true);
}

void AHoamatDestructionView::Init(UHoamatDestructionSubsystem& InBreak)
{
	Break = &InBreak;
	for (const TCHAR* Path : { TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Plane.Plane") })
	{
		Shapes.Add(LoadObject<UStaticMesh>(nullptr, Path));
	}
	UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	for (const TCHAR* Name : { TEXT("M_BreakSolid"), TEXT("M_BreakGlass"), TEXT("M_BreakLeaves"), TEXT("M_BreakDust") })
	{
		const FString Path = FString::Printf(TEXT("/Game/Hoamat/Destruction/Materials/%s"), Name);
		UMaterialInterface* Found = FPackageName::DoesPackageExist(Path) ? LoadObject<UMaterialInterface>(nullptr, *(Path + TEXT(".") + Name)) : nullptr;
		Looks.Add(Found ? Found : Plain);
	}
	for (const FBreakKind& Kind : Break->GetData().Kinds)
	{
		const FString Second = Kind.MeshBroken.EndsWith(TEXT("_A")) ? Kind.MeshBroken.LeftChop(1) + TEXT("B") : FString();
		for (const FString& Path : { Kind.Mesh, Kind.MeshLean, Kind.MeshBroken, Second })
		{
			if (!Path.IsEmpty() && !KindMeshes.Contains(Path) && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)))
			{
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path))
				{
					KindMeshes.Add(Path, Mesh);
				}
			}
		}
		for (const FBreakPart& Part : Kind.Parts)
		{
			if (!Part.Mesh.IsEmpty() && !KindMeshes.Contains(Part.Mesh) && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Part.Mesh)))
			{
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Part.Mesh))
				{
					KindMeshes.Add(Part.Mesh, Mesh);
				}
			}
		}
	}

	const FBreakLimits& Limits = Break->GetData().Limits;
	const auto Box = [this](const TCHAR* Name, int32 Number)
	{
		UBoxComponent* One = NewObject<UBoxComponent>(this, *FString::Printf(TEXT("%s%d"), Name, Number));
		One->SetupAttachment(RootComponent);
		One->SetUsingAbsoluteLocation(true);
		One->SetUsingAbsoluteRotation(true);
		One->SetUsingAbsoluteScale(true);
		One->SetGenerateOverlapEvents(false);
		One->SetCanEverAffectNavigation(false);
		One->SetHiddenInGame(true);
		One->CanCharacterStepUpOn = ECB_Yes;
		return One;
	};
	for (int32 i = 0; i < Limits.Active; ++i)
	{
		UBoxComponent* Body = Box(TEXT("Piece"), i);
		Body->SetMobility(EComponentMobility::Movable);
		Body->SetCollisionObjectType(ECC_PhysicsBody);
		Body->SetCollisionResponseToAllChannels(ECR_Ignore);
		for (const ECollisionChannel Channel : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Vehicle })
		{
			Body->SetCollisionResponseToChannel(Channel, ECR_Block);
		}
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetLinearDamping(0.1f);
		Body->SetAngularDamping(0.6f);
		// it often begins inside of the vehicle that broke it, and must not kick it away
		Body->BodyInstance.SetMaxDepenetrationVelocity(150);
		Body->RegisterComponent();
		Bodies.Add(Body);
	}
	Active.SetNum(Limits.Active);
	for (int32 i = 0; i < Limits.Solid; ++i)
	{
		UBoxComponent* Solid = Box(TEXT("Solid"), i);
		Solid->SetMobility(EComponentMobility::Movable);
		Solid->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Solid->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Solid->RegisterComponent();
		Solids.Add(Solid);
		FreeSolids.Add(i);
	}

	Small.Init(Limits.Small);
	SmallShown.Init(INDEX_NONE, Limits.Small);
	const TPair<int32, int32> Kinds[] = { { 0, 0 }, { 3, 2 }, { 3, 3 } };
	TArray<FTransform> Hidden;
	Hidden.Init(FTransform(FQuat::Identity, Nothing, Nothing), Limits.Small);
	for (const TPair<int32, int32>& Kind : Kinds)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(this);
		One->SetupAttachment(RootComponent);
		One->SetStaticMesh(Shapes[Kind.Key]);
		One->SetMaterial(0, Looks[Kind.Value]);
		One->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		One->SetCanEverAffectNavigation(false);
		One->SetCastShadow(false);
		One->SetNumCustomDataFloats(NumData);
		One->RegisterComponent();
		One->AddInstances(Hidden, false, true, false);
		SmallLooks.Add(One);
	}
}

// --- instances

int32 AHoamatDestructionView::BucketFor(const FVector& At, int32 Look, UStaticMesh* Mesh, UMaterialInterface* Material)
{
	const uint32 X = uint32(FMath::FloorToInt32(At.X / Square)) & 0xffff, Y = uint32(FMath::FloorToInt32(At.Y / Square)) & 0xffff;
	const uint64 Key = (uint64(X) << 48) | (uint64(Y) << 32) | uint32(Look);
	if (const int32* Found = BucketByKey.Find(Key))
	{
		return *Found;
	}
	UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(this);
	One->SetupAttachment(RootComponent);
	// near its instances, so that they keep their precision far from the origin
	One->SetUsingAbsoluteLocation(true);
	One->SetWorldLocation(FVector((FMath::FloorToDouble(At.X / Square) + 0.5) * Square * Cm, (FMath::FloorToDouble(At.Y / Square) + 0.5) * Square * Cm, At.Z * Cm));
	One->SetStaticMesh(Mesh);
	if (Material)
	{
		One->SetMaterial(0, Material);
	}
	One->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	One->SetCanEverAffectNavigation(false);
	One->SetNumCustomDataFloats(NumData);
	One->RegisterComponent();
	Instances.Add(One);
	BucketByKey.Add(Key, Buckets.AddDefaulted());
	return Buckets.Num() - 1;
}

int32 AHoamatDestructionView::PartBucket(const FVector& At, EBreakShape Shape, EBreakLook Look, bool bMoves)
{
	return BucketFor(bMoves ? FVector::ZeroVector : At, (bMoves ? 32 : 0) + int32(Shape) * 4 + int32(Look), Shapes[int32(Shape)], Looks[int32(Look)]);
}

FVector AHoamatDestructionView::ScaleOf(const FVector& Size, const FString& Mesh) const
{
	return !Mesh.IsEmpty() && KindMeshes.Contains(Mesh) ? FVector::OneVector : Size;
}

AHoamatDestructionView::FPlace AHoamatDestructionView::DrawBody(const FTransform& Transform, EBreakShape Shape, EBreakLook Look, const FString& Mesh, const FVector& Colour, bool bMoves)
{
	const FVector At = Transform.GetLocation() / Cm;
	const TObjectPtr<UStaticMesh>* Own = Mesh.IsEmpty() ? nullptr : KindMeshes.Find(Mesh);
	// moving ones have an odd number
	return Draw(Own ? BucketFor(bMoves ? FVector::ZeroVector : At, 0x40000000 + int32((GetTypeHash(Mesh) & 0x1fffffff) * 2) + (bMoves ? 1 : 0), *Own, nullptr) : PartBucket(At, Shape, Look, bMoves), Transform, Colour);
}

AHoamatDestructionView::FPlace AHoamatDestructionView::Draw(int32 Index, const FTransform& Transform, const FVector& Colour, float Glow)
{
	FBucket& Bucket = Buckets[Index];
	UInstancedStaticMeshComponent* Mesh = Instances[Index];
	FPlace Place;
	Place.Bucket = Index;
	if (Bucket.Free.Num() > 0)
	{
		Place.Instance = Bucket.Free.Pop(EAllowShrinking::No);
		Mesh->UpdateInstanceTransform(Place.Instance, Transform, true, false, true);
	}
	else
	{
		Place.Instance = Mesh->AddInstance(Transform, true);
	}
	const float Values[NumData] = { float(Colour.X), float(Colour.Y), float(Colour.Z), Glow };
	Mesh->SetCustomData(Place.Instance, MakeArrayView(Values, NumData), false);
	Bucket.Used += 1;
	Bucket.bDirty = true;
	return Place;
}

void AHoamatDestructionView::Move(const FPlace& Place, const FTransform& Transform)
{
	Instances[Place.Bucket]->UpdateInstanceTransform(Place.Instance, Transform, true, false, true);
	Buckets[Place.Bucket].bDirty = true;
}

void AHoamatDestructionView::Erase(FPlace& Place)
{
	if (Place.Bucket == INDEX_NONE)
	{
		return;
	}
	// the number of an instance must not change, so it is only made invisible and used again
	Move(Place, FTransform(FQuat::Identity, Instances[Place.Bucket]->GetComponentLocation(), Nothing));
	Buckets[Place.Bucket].Free.Add(Place.Instance);
	Buckets[Place.Bucket].Used -= 1;
	Place = FPlace();
}

void AHoamatDestructionView::Flush()
{
	for (int32 i = 0; i < Buckets.Num(); ++i)
	{
		if (Buckets[i].bDirty)
		{
			Buckets[i].bDirty = false;
			Instances[i]->MarkRenderStateDirty();
		}
	}
}

int32 AHoamatDestructionView::NumInstances() const
{
	int32 Sum = 0;
	for (const FBucket& Bucket : Buckets)
	{
		Sum += Bucket.Used;
	}
	return Sum;
}

// --- things

FTransform AHoamatDestructionView::PartTransform(int32 Thing, const FBreakPart& Part, float Progress) const
{
	const FBreakCore& Core = Break->GetCore();
	const FBreakPose Pose = Core.PoseOf(Thing, Part, Progress);
	const float Stretch = Core.Get(Thing).Stretch;
	return FTransform(Pose.Turn, Pose.At * Cm, ScaleOf(FVector(Part.Size.X * Stretch, Part.Size.Y, Part.Size.Z), Core.Get(Thing).bBurnt ? FString() : Part.Mesh));
}

FTransform AHoamatDestructionView::MeshTransform(int32 Thing, float Progress) const
{
	const FBreakCore& Core = Break->GetCore();
	const FBreakThing& One = Core.Get(Thing);
	if (One.Stage == 2 && Core.KindOf(Thing).bFallen)
	{
		const bool bAround = FMath::Sin(FMath::DegreesToRadians(double(One.BlowYaw - One.Yaw))) * FallenSide < 0;
		return FTransform(FRotator(0, One.Yaw + (bAround ? 180 : 0), 0), One.At * Cm, FVector(One.Stretch, 1, 1));
	}
	if (One.Stage == 1 && Core.KindOf(Thing).bLeanLies)
	{
		return FTransform(FRotator(0, One.Yaw, 0), One.At * Cm, FVector(One.Stretch, 1, 1));
	}
	const FBreakPose Pose = Core.PoseOf(Thing, FBreakPart(), Progress);
	return FTransform(Pose.Turn, Pose.At * Cm, FVector(Core.Get(Thing).Stretch, 1, 1));
}

/** A wire: it hangs lower or steeper than its yaw says, so the place it was built at counts */
static bool Spanned(const FBreakKind& Kind)
{
	return !Kind.MeshBroken.IsEmpty() && Kind.MeshBroken.Contains(TEXT("RailWires"));
}

void AHoamatDestructionView::Show(int32 Thing)
{
	const FBreakCore& Core = Break->GetCore();
	const FBreakKind& Kind = Core.KindOf(Thing);
	const FBreakThing& One = Core.Get(Thing);
	FSeen& Look = Seen.FindOrAdd(Thing);
	for (FPlace& Place : Look.Places)
	{
		Erase(Place);
	}
	Look.Places.Reset();

	if (Look.Outside.Num() > 0)
	{
		HideOutside(Look, One.Stage != 0);
		if (One.Stage == 0)
		{
			return;
		}
	}
	if (!Kind.bDrawn)
	{
		return;
	}
	const float Progress = Core.Progress(Thing);
	if (Look.Outside.Num() > 0 && (Kind.bKeepMesh || (One.Stage == 2 && Spanned(Kind))))
	{
		// as it was built, only in the pose of the thing; or a wire with the mesh of a torn one
		const TObjectPtr<UStaticMesh>* Torn = Kind.bKeepMesh ? nullptr : KindMeshes.Find(Kind.MeshBroken);
		const FTransform Before(FRotator(0, One.Yaw, 0), One.At * Cm);
		const FTransform After = Kind.bKeepMesh ? MeshTransform(Thing, Progress) : Before;
		for (const FOutside& Built : Look.Outside)
		{
			UStaticMesh* Mesh = Torn ? Torn->Get() : Built.Mesh.IsValid() ? Built.Mesh->GetStaticMesh().Get() : nullptr;
			// the glass is in pieces
			const bool bGone = !Torn && One.Stage == 2 && Mesh && Mesh->GetName().EndsWith(TEXT("Glass"));
			if (Mesh && !bGone)
			{
				const FTransform Own = Built.Built.GetRelativeTransform(Before);
				FPlace Place = Draw(BucketFor(One.At, 64 + int32(GetTypeHash(Mesh->GetPathName()) & 0x3fffffff), Mesh, nullptr), Own * After, FVector::OneVector);
				Place.Own = Own;
				Place.bStays = !Kind.bKeepMesh;
				Look.Places.Add(Place);
			}
		}
		if (Look.Places.Num() > 0)
		{
			return;
		}
	}
	FString Own = One.Stage == 0 ? Kind.Mesh : One.Stage == 1 ? (Kind.MeshLean.IsEmpty() ? Kind.Mesh : Kind.MeshLean) : Kind.MeshBroken;
	if (One.Stage == 2 && Own.EndsWith(TEXT("_A")) && (One.Id & 1) && KindMeshes.Contains(Own.LeftChop(1) + TEXT("B")))
	{
		Own = Own.LeftChop(1) + TEXT("B");
	}
	// meshes cannot be made black, the parts can
	if (const TObjectPtr<UStaticMesh>* Mesh = Own.IsEmpty() || One.bBurnt ? nullptr : KindMeshes.Find(Own))
	{
		FPlace Place = Draw(BucketFor(One.At, 64 + int32(GetTypeHash(Own) & 0x3fffffff), *Mesh, nullptr), MeshTransform(Thing, Progress), FVector::OneVector);
		Look.Places.Add(Place);
		return;
	}
	for (int32 i = 0; i < Kind.Parts.Num(); ++i)
	{
		const FBreakPart& Part = Kind.Parts[i];
		// leaves and nets are gone after a fire
		if (Part.IsSeen(One.Stage) && !(One.bBurnt && Part.Look == EBreakLook::Leaves && !Part.bFixed))
		{
			// not two the same
			const double Shade = 0.86 + 0.28 * (Hash(uint32(One.Id) + i * 7919) & 0xff) / 255.0;
			FPlace Place = DrawBody(PartTransform(Thing, Part, Progress), Part.Shape, Part.Look, One.bBurnt ? FString() : Part.Mesh, Part.Colour * (One.bBurnt ? Shade * Char : Shade), false);
			Place.Part = i;
			Look.Places.Add(Place);
		}
	}
	if (One.bBurnt && One.Stage == 2)
	{
		DrawRemains(One, Kind, Look);
	}
}

void AHoamatDestructionView::DrawRemains(const FBreakThing& One, const FBreakKind& Kind, FSeen& Look)
{
	TArray<const FBreakPart*, TInlineAllocator<16>> Fell;
	for (const FBreakPart& Part : Kind.Parts)
	{
		if (!Part.IsSeen(2) && Part.Look == EBreakLook::Solid)
		{
			Fell.Add(&Part);
		}
	}
	if (Fell.Num() == 0)
	{
		return;
	}
	// black boards on a heap, which stay until it is mended
	const int32 Num = FMath::Clamp(FMath::RoundToInt32(Kind.Mass / 30), 2, 12);
	for (int32 i = 0; i < Num; ++i)
	{
		const FBreakPart& Part = *Fell[i % Fell.Num()];
		const auto Dice = [&One, i](int32 Which) { return (Hash(uint32(One.Id) + i * 7919 + Which * 104729) & 0xff) / 255.0; };
		FVector Size = Part.Size;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Size[Axis] = Size[Axis] > 0.3 ? FMath::Min(Size[Axis] * (0.3 + 0.4 * Dice(Axis)), 1.3) : Size[Axis];
		}
		// flat, a little askew
		const FQuat Turn = FRotator(14 * Dice(3) - 7, 360 * Dice(4), 14 * Dice(5) - 7).Quaternion() * FlatTurn(Size, 0);
		const FVector Aside((Dice(6) - 0.5) * 0.8 * Kind.Size.X * One.Stretch, (Dice(7) - 0.5) * 0.8 * Kind.Size.Y, Size.GetMin() / 2 + 0.015 * i);
		FPlace Place = DrawBody(FTransform(Turn, (One.At + FRotator(0, One.Yaw, 0).RotateVector(Aside)) * Cm, Size), Part.Shape, Part.Look, FString(), Part.Colour * Char * (0.7 + 0.8 * Dice(8)), false);
		Place.bStays = true;
		Look.Places.Add(Place);
	}
}

void AHoamatDestructionView::Drop(int32 Thing)
{
	NoLongerSolid(Thing);
	SetWater(Thing, false);
	FSeen Look;
	if (!Seen.RemoveAndCopyValue(Thing, Look))
	{
		return;
	}
	for (FPlace& Place : Look.Places)
	{
		Erase(Place);
	}
	for (const FOutside& Mesh : Look.Outside)
	{
		if (UStaticMeshComponent* There = Mesh.Mesh.Get())
		{
			if (TMap<int32, int32>* Items = OutsideOf.Find(There))
			{
				Items->Remove(Mesh.Instance);
			}
		}
	}
	HideOutside(Look, false);
}

void AHoamatDestructionView::SetOutside(int32 Thing, UStaticMeshComponent* Mesh, int32 Instance)
{
	FOutside One;
	One.Mesh = Mesh;
	One.Instance = Instance;
	One.Built = Mesh->GetComponentTransform();
	if (Instance != INDEX_NONE)
	{
		CastChecked<UInstancedStaticMeshComponent>(Mesh)->GetInstanceTransform(Instance, One.Built, true);
	}
	FSeen& Look = Seen.FindOrAdd(Thing);
	// broken already: the new one has to go as well
	HideOutside(Look, false);
	Look.Outside.Add(One);
	OutsideOf.FindOrAdd(Mesh).Add(Instance, Thing);
}

void AHoamatDestructionView::HideOutside(FSeen& Look, bool bHide)
{
	if (Look.bOutsideHidden == bHide)
	{
		return;
	}
	Look.bOutsideHidden = bHide;
	for (const FOutside& One : Look.Outside)
	{
		UStaticMeshComponent* Mesh = One.Mesh.Get();
		if (!Mesh)
		{
			continue;
		}
		if (One.Instance == INDEX_NONE)
		{
			Mesh->SetVisibility(!bHide);
			Mesh->SetCollisionEnabled(bHide ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
		}
		else
		{
			// a scale of zero also takes away its body
			CastChecked<UInstancedStaticMeshComponent>(Mesh)->UpdateInstanceTransform(One.Instance, bHide ? FTransform(One.Built.GetRotation(), One.Built.GetLocation(), Nothing) : One.Built, true, true, true);
		}
	}
}

int32 AHoamatDestructionView::ThingOf(const UPrimitiveComponent* Component, int32 Item) const
{
	if (const int32* Thing = ThingOfSolid.Find(Component))
	{
		return *Thing;
	}
	const TMap<int32, int32>* Items = OutsideOf.Find(Component);
	const int32* Thing = Items ? Items->Find(Component->IsA<UInstancedStaticMeshComponent>() ? Item : INDEX_NONE) : nullptr;
	return Thing ? *Thing : INDEX_NONE;
}

// --- collision

void AHoamatDestructionView::NoLongerSolid(int32 Thing)
{
	int32 Box = INDEX_NONE;
	if (SolidOf.RemoveAndCopyValue(Thing, Box))
	{
		Solids[Box]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ThingOfSolid.Remove(Solids[Box].Get());
		FreeSolids.Add(Box);
	}
}

void AHoamatDestructionView::MakeSolid(const TArray<TPair<FVector, float>>& Around)
{
	FBreakCore& Core = Break->GetCore();
	TSet<int32> Wanted;
	TArray<int32> Near;
	// the first circles are the most important ones
	for (const TPair<FVector, float>& Circle : Around)
	{
		Near.Reset();
		Core.Near(Circle.Key, Circle.Value, Near);
		for (const int32 Thing : Near)
		{
			const FSeen* Look = Seen.Find(Thing);
			const bool bOwnCollision = Look && Look->Outside.Num() > 0 && !Look->bOutsideHidden;
			if (Core.Get(Thing).Stage < 2 && !bOwnCollision && FMath::Abs(Core.Get(Thing).At.Z - Circle.Key.Z) < 12 && Wanted.Num() < Solids.Num())
			{
				Wanted.Add(Thing);
			}
		}
	}
	TArray<int32> Old;
	for (const TPair<int32, int32>& One : SolidOf)
	{
		if (!Wanted.Contains(One.Key))
		{
			Old.Add(One.Key);
		}
	}
	for (const int32 Thing : Old)
	{
		NoLongerSolid(Thing);
	}
	for (const int32 Thing : Wanted)
	{
		if (SolidOf.Contains(Thing) || FreeSolids.Num() == 0)
		{
			continue;
		}
		const int32 Index = FreeSolids.Pop(EAllowShrinking::No);
		const FBreakThing& One = Core.Get(Thing);
		const FVector Size = Core.KindOf(Thing).Size;
		UBoxComponent* Box = Solids[Index];
		Box->SetBoxExtent(FVector(Size.X * One.Stretch, Size.Y, Size.Z) * Cm / 2, false);
		Box->SetWorldLocationAndRotation((One.At + FVector(0, 0, Size.Z / 2)) * Cm, FRotator(0, One.Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		SolidOf.Add(Thing, Index);
		ThingOfSolid.Add(Box, Thing);
	}
}

float AHoamatDestructionView::TakeDamage(float Damage, const FDamageEvent& Event, AController* By, AActor* Causer)
{
	AActor* Who = By && By->GetPawn() ? By->GetPawn() : Causer;
	if (Event.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(Event);
		const int32 Thing = ThingOf(Point.HitInfo.GetComponent(), Point.HitInfo.Item);
		if (Thing != INDEX_NONE && Damage > 0)
		{
			// a blow with the fist is 8 points of damage: 1.2 kN and 0.12 kJ
			Break->HitThing(Thing, Point.HitInfo.ImpactPoint, Point.ShotDirection, 1.2f * FMath::Sqrt(Damage / 8), 0.12f * Damage / 8, Who);
		}
	}
	else if (Event.IsOfType(FRadialDamageEvent::ClassID))
	{
		const FRadialDamageEvent& Radial = static_cast<const FRadialDamageEvent&>(Event);
		Break->Explode(Radial.Origin, (Radial.Params.GetMaxRadius() / float(Cm) - 5) / 15, Who);
	}
	return Damage;
}

// --- pieces

int32 AHoamatDestructionView::NumActive() const
{
	int32 Sum = 0;
	for (const FActive& One : Active)
	{
		Sum += One.bUsed;
	}
	return Sum;
}

int32 AHoamatDestructionView::FreeSlot()
{
	// round and round: the next one is free, or it is the one that began first
	for (int32 i = 0; i < Active.Num(); ++i)
	{
		const int32 Slot = (NextSlot + i) % Active.Num();
		if (!Active[Slot].bUsed)
		{
			NextSlot = (Slot + 1) % Active.Num();
			return Slot;
		}
	}
	// all in use: one that sleeps, else the slowest. Of the same speed the one that began first.
	int32 Best = NextSlot;
	double Least = UE_BIG_NUMBER;
	for (int32 i = 0; i < Active.Num() && Least > 0; ++i)
	{
		const int32 Slot = (NextSlot + i) % Active.Num();
		// what has just come off is slow as well, but its fall is what one looks at
		const double Speed = (Bodies[Slot]->IsAnyRigidBodyAwake() ? 1 + Bodies[Slot]->GetPhysicsLinearVelocity().SizeSquared() : 0) + (Active[Slot].Age < 1 ? 1000000 : 0);
		if (Speed < Least)
		{
			Least = Speed;
			Best = Slot;
		}
	}
	NextSlot = (Best + 1) % Active.Num();
	Rest(Best);
	return Best;
}

double AHoamatDestructionView::HalfHeight(const FQuat& Turn, const FVector& Size)
{
	return (FMath::Abs(Turn.GetAxisX().Z) * Size.X + FMath::Abs(Turn.GetAxisY().Z) * Size.Y + FMath::Abs(Turn.GetAxisZ().Z) * Size.Z) / 2;
}

FQuat AHoamatDestructionView::FlatTurn(const FVector& Size, double Yaw)
{
	// the thinnest side up
	const FRotator Flat = Size.Y <= Size.X && Size.Y <= Size.Z ? FRotator(0, 0, 90) : Size.X <= Size.Z ? FRotator(90, 0, 0) : FRotator::ZeroRotator;
	return FRotator(0, Yaw, 0).Quaternion() * Flat.Quaternion();
}

int32 AHoamatDestructionView::NumHanging() const
{
	int32 Sum = 0;
	for (const FResting& One : Resting)
	{
		const FVector At = One.Last.GetLocation() / Cm;
		Sum += At.Z - HalfHeight(One.Last.GetRotation(), One.Size) - GroundBelow(At, float(At.Z)) > 0.8 ? 1 : 0;
	}
	return Sum;
}

void AHoamatDestructionView::Rest(int32 Slot)
{
	FActive& One = Active[Slot];
	if (!One.bUsed)
	{
		return;
	}
	One.bUsed = false;
	FTransform Last(Bodies[Slot]->GetComponentQuat(), Bodies[Slot]->GetComponentLocation(), ScaleOf(One.Piece.Size, One.Piece.Mesh));
	if (Bodies[Slot]->IsAnyRigidBodyAwake())
	{
		// its body is needed while it is still in the air: it must not stay there
		const FVector At = Last.GetLocation() / Cm;
		const double Floor = GroundBelow(At, float(At.Z));
		if (At.Z - HalfHeight(Last.GetRotation(), One.Piece.Size) > Floor + 0.15)
		{
			const FQuat Flat = FlatTurn(One.Piece.Size, Last.Rotator().Yaw);
			Last.SetRotation(Flat);
			Last.SetLocation(FVector(At.X, At.Y, Floor + HalfHeight(Flat, One.Piece.Size)) * Cm);
		}
	}
	Erase(One.Place);
	Bodies[Slot]->SetSimulatePhysics(false);
	Bodies[Slot]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	const FBreakLimits& Limits = Break->GetData().Limits;
	if (Resting.Num() >= Limits.Resting)
	{
		Erase(Resting[0].Place);
		Resting.RemoveAt(0, 1, EAllowShrinking::No);
	}
	FResting Lying;
	Lying.Place = DrawBody(Last, One.Piece.Shape, One.Piece.Look, One.Piece.Mesh, One.Piece.Colour, false);
	Lying.Until = Break->GetCore().Now + Limits.RestSeconds;
	Lying.Last = Last;
	Lying.Size = One.Piece.Size;
	Resting.Add(Lying);
}

void AHoamatDestructionView::SpawnPieces(int32 Thing, const FBreakNews& News, float Distance)
{
	const FBreakLimits& Limits = Break->GetData().Limits;
	if (Distance > Limits.Far)
	{
		return;
	}
	const int32 Most = FMath::Min(Distance > Limits.Far * 0.4f ? Limits.PerBreak / 2 : Limits.PerBreak, Limits.PerFrame - ThisFrame);
	if (Most <= 0)
	{
		return;
	}
	TArray<FBreakPiece> Pieces;
	Break->GetCore().Shatter(Thing, News.Old, News.Stage, News.Dir, News.Speed, Most, Pieces);
	if (const FSeen* Look = Seen.Find(Thing); Look && Look->Outside.Num() > 0 && Break->GetCore().KindOf(Thing).bKeepMesh)
	{
		// the mesh of the map lies there in one piece
		Pieces.RemoveAll([](const FBreakPiece& Piece) { return Piece.Look != EBreakLook::Glass; });
	}
	if (Break->GetCore().Get(Thing).bBurnt)
	{
		for (FBreakPiece& Piece : Pieces)
		{
			Piece.Colour = Piece.Colour * Char;
			Piece.Mesh.Reset();
		}
	}
	ThisFrame += Pieces.Num();
	for (const FBreakPiece& Piece : Pieces)
	{
		const int32 Slot = FreeSlot();
		FActive& One = Active[Slot];
		One.Piece = Piece;
		One.Age = 0;
		One.bUsed = true;
		One.Place = DrawBody(FTransform(Piece.Turn, Piece.At * Cm, ScaleOf(Piece.Size, Piece.Mesh)), Piece.Shape, Piece.Look, Piece.Mesh, Piece.Colour, true);
		UBoxComponent* Body = Bodies[Slot];
		Body->SetBoxExtent((Piece.Size * Cm / 2).ComponentMax(FVector(1.5)), false);
		Body->SetWorldLocationAndRotation(Piece.At * Cm, Piece.Turn, false, nullptr, ETeleportType::TeleportPhysics);
		Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		// leaves, laths and wires must not stop a vehicle or wedge themselves under it
		const bool bBlocks = Piece.Look != EBreakLook::Leaves && Piece.Mass >= 12;
		Body->SetCollisionResponseToChannel(ECC_Vehicle, bBlocks ? ECR_Block : ECR_Ignore);
		Body->SetMassOverrideInKg(NAME_None, FMath::Max(0.3f, Piece.Mass));
		Body->SetSimulatePhysics(true);
		Body->SetPhysicsLinearVelocity(Piece.Velocity * Cm);
		Body->SetPhysicsAngularVelocityInRadians(Piece.Spin);
	}
}

void AHoamatDestructionView::WarmUp()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager || !Player->GetPawn())
	{
		return;
	}
	WarmFrames += 1;
	if (WarmFrames == 30)
	{
		// one millimetre in front of the camera: nobody sees it, but shaders and buffers are ready for the first crash
		const FVector At = Player->PlayerCameraManager->GetCameraLocation() + Player->PlayerCameraManager->GetCameraRotation().Vector() * 200;
		for (const EBreakShape Shape : { EBreakShape::Box, EBreakShape::Cylinder })
		{
			for (int32 Look = 0; Look < Looks.Num(); ++Look)
			{
				Warm.Add(DrawBody(FTransform(FQuat::Identity, At, FVector(0.001)), Shape, EBreakLook(Look), FString(), FVector(0.1), true));
			}
		}
	}
	else if (WarmFrames == 60)
	{
		for (FPlace& Place : Warm)
		{
			Erase(Place);
		}
		Warm.Reset();
	}
}

void AHoamatDestructionView::Animate(float DeltaSeconds)
{
	if (WarmFrames < 60)
	{
		WarmUp();
	}
	ThisFrame = 0;
	FBreakCore& Core = Break->GetCore();
	const FBreakLimits& Limits = Break->GetData().Limits;

	// things on the way into their new pose
	for (const int32 Thing : Core.GetMoving())
	{
		const float Progress = Core.Progress(Thing);
		if (const FSeen* Look = Seen.Find(Thing))
		{
			for (const FPlace& Place : Look->Places)
			{
				if (!Place.bStays)
				{
					Move(Place, Place.Part == INDEX_NONE ? Place.Own * MeshTransform(Thing, Progress) : PartTransform(Thing, Core.KindOf(Thing).Parts[Place.Part], Progress));
				}
			}
		}
	}

	for (int32 Slot = 0; Slot < Active.Num(); ++Slot)
	{
		FActive& One = Active[Slot];
		if (!One.bUsed)
		{
			continue;
		}
		One.Age += DeltaSeconds;
		UBoxComponent* Body = Bodies[Slot];
		const bool bSleeps = One.Age > 0.5f && !Body->IsAnyRigidBodyAwake();
		if (!bSleeps)
		{
			Move(One.Place, FTransform(Body->GetComponentQuat(), Body->GetComponentLocation(), ScaleOf(One.Piece.Size, One.Piece.Mesh)));
		}
		// what is heavy stays an obstacle, as long as its box is not needed
		if ((bSleeps && One.Piece.Mass < 40) || (One.Age > Limits.ActiveSeconds && !bSleeps))
		{
			Rest(Slot);
		}
	}
	while (Resting.Num() > 0 && Resting[0].Until < Core.Now)
	{
		Erase(Resting[0].Place);
		Resting.RemoveAt(0, 1, EAllowShrinking::No);
	}

	SinceWater += DeltaSeconds;
	if (SinceWater > 0.04f)
	{
		SinceWater = 0;
		for (const TPair<int32, FVector>& Jet : Water)
		{
			Small.Throw(TEXT("Water"), 5, Jet.Value + FVector(0, 0, 0.3), FVector(0.12, 0.12, 0.1), FVector(0.05, 0, 1), 11, float(Jet.Value.Z), FVector(0.65, 0.75, 0.80));
		}
	}
	for (const TPair<FVector, float>& One : Blasts)
	{
		BlastNow(One.Key, One.Value);
	}
	Blasts.Reset();
	Small.Tick(DeltaSeconds);
	MoveSmall();
	Flush();
}

void AHoamatDestructionView::Sweep()
{
	for (int32 Slot = 0; Slot < Active.Num(); ++Slot)
	{
		Rest(Slot);
	}
	for (FResting& One : Resting)
	{
		Erase(One.Place);
	}
	Resting.Reset();
	Small.Clear();
}

// --- small things

void AHoamatDestructionView::SetWater(int32 Thing, bool bOn)
{
	Water.RemoveAll([Thing](const TPair<int32, FVector>& Jet) { return Jet.Key == Thing; });
	if (bOn)
	{
		Water.Add({ Thing, Break->GetCore().Get(Thing).At });
	}
}

void AHoamatDestructionView::ThrowSmall(int32 Thing, const FBreakNews& News, float Share, float Distance)
{
	if (Distance > Break->GetData().Limits.Far)
	{
		return;
	}
	const FBreakCore& Core = Break->GetCore();
	const FBreakKind& Kind = Core.KindOf(Thing);
	const FBreakThing& One = Core.Get(Thing);
	const FVector Colour = (Kind.Parts.Num() > 0 ? Kind.Parts[0].Colour : FVector(0.4)) * (One.bBurnt ? Char : 1);
	const float Near = Distance > Break->GetData().Limits.Far * 0.4f ? 0.4f : 1.f;
	// not wider than two metres around the blow
	const FVector Extent(FMath::Min(Kind.Size.X, 2.0), FMath::Min(Kind.Size.X, 2.0), Kind.Size.Z * 0.7);
	FVector At = News.At;
	At.Z = One.At.Z + Kind.Size.Z * 0.5;
	const float Floor = GroundBelow(One.At, float(One.At.Z));
	for (const TPair<FName, int32>& Entry : Kind.Small)
	{
		if (One.bBurnt && Entry.Key == TEXT("Leaves"))
		{
			continue;
		}
		const FVector Own = Entry.Key == TEXT("Leaves") ? (Kind.Id == TEXT("flower_box") ? FVector(0.6, 0.1, 0.12) : FVector(0.20, 0.36, 0.11)) : Entry.Key == TEXT("Glass") ? FVector(0.75, 0.88, 0.9)
			: Entry.Key == TEXT("Dust") ? FVector(0.55, 0.50, 0.43) : Entry.Key == TEXT("Water") ? FVector(0.65, 0.75, 0.8) : Entry.Key == TEXT("Sparks") ? FVector(1, 0.6, 0.2) : Entry.Key == TEXT("Paper") ? FVector(0.8, 0.8, 0.78) : Colour;
		Small.Throw(Entry.Key, FMath::RoundToInt32(Entry.Value * Share * Near), At, Extent, News.Dir, News.Speed, Floor, Own);
	}
}

float AHoamatDestructionView::GroundBelow(const FVector& At, float Else) const
{
	FHitResult Hit;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatDestruction), false, this);
	// a little in front of walls would be better, but the side is not known; a box finds the edge
	return GetWorld()->SweepSingleByObjectType(Hit, (At + FVector(0, 0, 0.3)) * Cm, (At - FVector(0, 0, 30)) * Cm, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(2), Query) ? float(Hit.ImpactPoint.Z / Cm) : Else;
}

void AHoamatDestructionView::Blast(const FVector& At, float Strength)
{
	Blasts.Add({ At, Strength });
}

void AHoamatDestructionView::BlastNow(const FVector& At, float Strength)
{
	const float Floor = GroundBelow(At, float(At.Z)), Wide = 1 + 2.5f * Strength;
	// a dark column, and a pale ring along the ground
	Small.Throw(TEXT("Dust"), 30 + FMath::RoundToInt32(40 * Strength), At, FVector(Wide, Wide, Wide), FVector(0, 0, 1), 5 + 7 * Strength, Floor, FVector(0.13, 0.115, 0.10), 2 + 2.5f * Strength);
	Small.Throw(TEXT("Dust"), 20 + FMath::RoundToInt32(30 * Strength), FVector(At.X, At.Y, Floor + 0.4), FVector(Wide * 3, Wide * 3, 0.4), FVector(0, 0, 0.2), 4, Floor, FVector(0.42, 0.37, 0.30), 1.8f + 1.5f * Strength);
	Small.Throw(TEXT("Sparks"), 50, At, FVector(0.6), FVector(0, 0, 1), 10 + 8 * Strength, Floor, FVector(1, 0.55, 0.18));
	Small.Throw(TEXT("Chips"), 40, At, FVector(0.5), FVector(0, 0, 1), 9 + 8 * Strength, Floor, FVector(0.16, 0.14, 0.12));
}

void AHoamatDestructionView::MoveSmall()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector(0, 0, 100000);
	bool bDirty[3] = {};
	for (int32 i = 0; i < Small.All.Num(); ++i)
	{
		const FBreakSmall::FOne& One = Small.All[i];
		const int8 Now = One.Life <= 0 ? INDEX_NONE : One.Kind == FBreakSmall::EKind::Dust ? 2 : One.Kind == FBreakSmall::EKind::Leaf || One.Kind == FBreakSmall::EKind::Paper ? 1 : 0;
		if (SmallShown[i] != Now && SmallShown[i] != INDEX_NONE)
		{
			SmallLooks[SmallShown[i]]->UpdateInstanceTransform(i, FTransform(FQuat::Identity, One.At * Cm, Nothing), true, false, true);
			bDirty[SmallShown[i]] = true;
		}
		const bool bNew = One.Age < 0.05f || SmallShown[i] != Now;
		SmallShown[i] = Now;
		if (Now == INDEX_NONE || (!bNew && Now != 2 && One.Velocity.IsZero()))
		{
			continue;
		}
		const FVector Place = One.At * Cm;
		const float T = One.Age / One.Life;
		FQuat Turn;
		FVector Size;
		if (Now == 2)
		{
			// clouds look at the camera and grow
			Turn = FRotationMatrix::MakeFromZ(Eye - Place).ToQuat() * FQuat(FVector::UpVector, FMath::DegreesToRadians(One.Turn));
			Size = FVector(One.Size * (1 + 2.6f * FMath::Sqrt(T)));
		}
		else
		{
			Turn = FRotator(One.Turn * 0.7f, One.Turn * 1.3f, One.Velocity.IsZero() ? 0 : One.Turn).Quaternion();
			Size = One.Kind == FBreakSmall::EKind::Chip ? FVector(One.Size, One.Size * 0.35f, One.Size * 0.25f) : One.Kind == FBreakSmall::EKind::Glass ? FVector(One.Size, One.Size, 0.003f)
				: One.Kind == FBreakSmall::EKind::Water ? FVector(One.Size * 0.5f, One.Size * 0.5f, One.Size) : FVector(One.Size, One.Size * 0.7f, 0.012f);
			if (One.Velocity.IsZero() && Now == 1)
			{
				Turn = FRotator(0, One.Turn, 0).Quaternion();
			}
		}
		SmallLooks[Now]->UpdateInstanceTransform(i, FTransform(Turn, Place, Size), true, false, true);
		if (bNew || Now == 2 || One.Kind == FBreakSmall::EKind::Spark)
		{
			const float Fourth = Now == 2 ? 0.5f * FMath::Square(1 - T) * FMath::Min(1.f, T * 10) : One.Kind == FBreakSmall::EKind::Spark ? 30 * (1 - T) : 0;
			const float Values[NumData] = { float(One.Colour.X), float(One.Colour.Y), float(One.Colour.Z), Fourth };
			SmallLooks[Now]->SetCustomData(i, MakeArrayView(Values, NumData), false);
		}
		bDirty[Now] = true;
	}
	for (int32 i = 0; i < 3; ++i)
	{
		if (bDirty[i])
		{
			SmallLooks[i]->MarkRenderStateDirty();
		}
	}
}

void AHoamatDestructionView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Break)
	{
		Break->Tick(DeltaSeconds);
	}
}
