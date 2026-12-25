#include "HoamatSurface.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	const TCHAR* TablePath = TEXT("/Game/Hoamat/Vehicles/DA_Surfaces.DA_Surfaces");
}

void UHoamatGround::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (const UHoamatSurfaceTable* Asset = LoadObject<UHoamatSurfaceTable>(nullptr, TablePath, nullptr, LOAD_NoWarn))
	{
		for (const FHoamatSurfaceRow& Entry : Asset->Rows)
		{
			Table[static_cast<int32>(Entry.Surface)] = Entry;
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("%s is missing, every ground feels like dry asphalt. Run tools/import-vehicles.ps1."), TablePath);
	}
}

UHoamatGround* UHoamatGround::Get(const UObject* Context)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UHoamatGround>() : nullptr;
}

const FHoamatSurfaceRow& UHoamatGround::Row(EHoamatSurface Surface) const
{
	return Table[FMath::Min(static_cast<int32>(Surface), static_cast<int32>(EHoamatSurface::Count) - 1)];
}

EHoamatSurface UHoamatGround::FromName(const UMaterialInterface* Material)
{
	if (const EHoamatSurface* Found = Known.Find(Material))
	{
		return *Found;
	}
	EHoamatSurface Best = EHoamatSurface::Asphalt;
	const FString Name = Material->GetName();
	int32 Length = 0;
	for (const FHoamatSurfaceRow& Entry : Table)
	{
		for (const FString& Word : Entry.Materials)
		{
			// the longest word wins: "GravelPath" before "Path"
			if (Word.Len() > Length && Name.Contains(Word))
			{
				Best = Entry.Surface;
				Length = Word.Len();
			}
		}
	}
	Known.Add(Material, Best);
	return Best;
}

EHoamatSurface UHoamatGround::SurfaceAt(const FHitResult& Hit)
{
	if (const UPhysicalMaterial* Physical = Hit.PhysMaterial.Get())
	{
		const int32 Type = static_cast<int32>(Physical->SurfaceType.GetValue());
		if (Type > 0 && Type <= static_cast<int32>(EHoamatSurface::Count))
		{
			return static_cast<EHoamatSurface>(Type - 1);
		}
	}
	if (const UPrimitiveComponent* Component = Hit.GetComponent())
	{
		int32 Section = 0;
		const UMaterialInterface* Material = Hit.FaceIndex >= 0 ? Component->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
		Material = Material ? Material : Component->GetMaterial(0);
		if (Material)
		{
			return FromName(Material);
		}
	}
	return EHoamatSurface::Asphalt;
}

FHoamatGrip UHoamatGround::GripAt(const FHitResult& Hit)
{
	if (WeatherAt)
	{
		const FVector Here = WeatherAt(Hit.ImpactPoint);
		SetWeather(Here.X, Here.Y, Here.Z);
	}
	FHoamatGrip Result;
	Result.Surface = SurfaceAt(Hit);
	const FHoamatSurfaceRow& Ground = Row(Result.Surface);
	Result.Grip = FMath::Lerp(Ground.Dry, Ground.Wet, Wetness);
	Result.Slide = Ground.Slide;
	Result.Slip = Ground.Slip;
	Result.Rolling = Ground.Rolling;
	Result.Loose = Ground.bLoose ? 1 : 0;

	const auto Cover = [&Result](const FHoamatSurfaceRow& Top, float Part)
	{
		Result.Grip = FMath::Lerp(Result.Grip, FMath::Min(Result.Grip, Top.Dry), Part);
		Result.Slide = FMath::Lerp(Result.Slide, Top.Slide, Part);
		Result.Slip = FMath::Lerp(Result.Slip, Top.Slip, Part);
		Result.Rolling = FMath::Max(Result.Rolling, Top.Rolling * Part);
		Result.Loose = FMath::Max(Result.Loose, Top.bLoose ? Part : 0);
		if (Part > 0.5f)
		{
			Result.Surface = Top.Surface;
		}
	};
	if (Snow > 0 && Result.Surface != EHoamatSurface::Water)
	{
		Cover(Row(EHoamatSurface::Snow), Snow);
	}
	if (Ice > 0)
	{
		Cover(Row(EHoamatSurface::Ice), Ice);
	}
	return Result;
}

void UHoamatGround::AddPool(FBox Area, FVector Flow)
{
	Pools.Emplace(Area, Flow);
}

bool UHoamatGround::FindWater(const FVector& Place, FHoamatWater& Water) const
{
	for (const TPair<FBox, FVector>& Pool : Pools)
	{
		if (Pool.Key.IsInsideXY(Place))
		{
			Water.Height = Pool.Key.Max.Z;
			Water.Depth = Pool.Key.Max.Z - Pool.Key.Min.Z;
			Water.Flow = Pool.Value;
			return true;
		}
	}
	return WaterAt && WaterAt(Place, Water);
}

void UHoamatGround::SetWeather(float InWetness, float InSnow, float InIce)
{
	Wetness = FMath::Clamp(InWetness, 0.f, 1.f);
	Snow = FMath::Clamp(InSnow, 0.f, 1.f);
	Ice = FMath::Clamp(InIce, 0.f, 1.f);
}
