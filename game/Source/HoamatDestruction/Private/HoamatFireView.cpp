#include "HoamatFireView.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr double Cm = 100;
	constexpr int32 NumLights = 5;
	constexpr int32 Most[] = { 420, 320, 160 };
	/** For one thing in full flames, per second, and for all together */
	constexpr float Each[] = { 26, 5, 5 }, All[] = { 460, 52, 60 };
	/** Metres: nearer than this everything is shown, further than that nothing */
	constexpr double Far = 250;
}

AHoamatFireView::AHoamatFireView()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AHoamatFireView::Init(UHoamatFireSubsystem& InFire)
{
	Fire = &InFire;
	Dice.Initialize(7);
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	const TCHAR* Names[] = { TEXT("M_BreakFire"), TEXT("M_BreakDust"), TEXT("M_BreakFire") };
	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(this);
		One->SetupAttachment(RootComponent);
		One->SetStaticMesh(Plane);
		const FString Path = FString::Printf(TEXT("/Game/Hoamat/Destruction/Materials/%s"), Names[Layer]);
		if (FPackageName::DoesPackageExist(Path))
		{
			One->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, *(Path + TEXT(".") + Names[Layer])));
		}
		One->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		One->SetCanEverAffectNavigation(false);
		One->SetCastShadow(false);
		One->SetNumCustomDataFloats(4);
		// smoke behind flames
		One->SetTranslucentSortPriority(Layer == Smoke ? 0 : 1);
		One->RegisterComponent();
		TArray<FTransform> Hidden;
		Hidden.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Most[Layer]);
		One->AddInstances(Hidden, false, true, false);
		Planes.Add(One);
		Layers[Layer].Puffs.SetNum(Most[Layer]);
	}
	for (int32 i = 0; i < NumLights; ++i)
	{
		UPointLightComponent* One = NewObject<UPointLightComponent>(this);
		One->SetupAttachment(RootComponent);
		One->SetUsingAbsoluteLocation(true);
		One->SetMobility(EComponentMobility::Movable);
		One->SetLightColor(FLinearColor(1, 0.42f, 0.12f));
		One->SetAttenuationRadius(1600);
		One->SetSourceRadius(40);
		// one shadow is enough, and the nearest fire has it
		One->SetCastShadows(i == 0);
		One->SetVisibility(false);
		One->RegisterComponent();
		Lights.Add(One);
	}
}

void AHoamatFireView::Throw(int32 Layer, const FVector& At, const FVector& Speed, float Life, float Size, float Strength)
{
	FLayer& To = Layers[Layer];
	FPuff& One = To.Puffs[To.Next];
	To.Next = (To.Next + 1) % To.Puffs.Num();
	One.At = At;
	One.Speed = Speed;
	One.Age = 0.0001f;
	One.Life = Life;
	One.Size = Size;
	One.Strength = Strength;
	One.Turn = Dice.FRandRange(0, 360);
}

void AHoamatFireView::Feed(float DeltaSeconds)
{
	const TArray<FFireSpot>& Spots = Fire->GetCore().GetSpots();
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() / Cm : FVector::ZeroVector;
	// how much each spot gives, the bigger the more
	TArray<TPair<int32, float>, TInlineAllocator<64>> Seen;
	float Sum = 0;
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const double Metres = FVector::Dist(Spots[i].At, Eye);
		if (Metres < Far)
		{
			const float Part = FMath::Clamp(float(Spots[i].Size.X * 0.4), 0.5f, 3.f) * (Metres > Far * 0.4 ? 0.5f : 1.f);
			Seen.Add({ i, Part });
			Sum += Part;
		}
	}
	if (Seen.Num() == 0)
	{
		return;
	}
	const auto Pick = [&]() -> const FFireSpot&
	{
		float At = Dice.FRand() * Sum;
		for (const TPair<int32, float>& One : Seen)
		{
			At -= One.Value;
			if (At <= 0)
			{
				return Spots[One.Key];
			}
		}
		return Spots[Seen.Last().Key];
	};
	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		Owed[Layer] = FMath::Min(Owed[Layer] + FMath::Min(Each[Layer] * Sum, All[Layer]) * DeltaSeconds, 40.f);
		for (; Owed[Layer] >= 1; Owed[Layer] -= 1)
		{
			const FFireSpot& Spot = Pick();
			const bool bGrass = Spot.Thing == INDEX_NONE;
			const FRotator Yaw(0, Spot.Yaw, 0);
			// flames sit on the whole thing, and come up its height with the power
			const FVector Local((Dice.FRand() - 0.5) * Spot.Size.X * 0.95, (Dice.FRand() - 0.5) * Spot.Size.Y * 0.9, Dice.FRand() * Spot.Size.Z * FMath::Min(0.8f, 0.15f + Spot.Power * 0.7f));
			const FVector At = (Spot.At + Yaw.RotateVector(Local)) * Cm;
			const FVector Wild(Dice.FRandRange(-25, 25), Dice.FRandRange(-25, 25), 0);
			if (Layer == Flame)
			{
				if (Spot.bFlames && Dice.FRand() < 0.25f + Spot.Power)
				{
					const float Size = (bGrass ? 0.45f : 0.65f) + (bGrass ? 0.35f : 1.0f) * Spot.Power * Dice.FRandRange(0.6f, 1.2f);
					Throw(Flame, At, Wild + FVector(0, 0, 90 + 130 * Spot.Power), Dice.FRandRange(0.45f, 0.95f), Size, 1);
				}
			}
			else if (Layer == Smoke)
			{
				Throw(Smoke, At + FVector(0, 0, Spot.Size.Z * 50 + 60 * Spot.Power), Wild + FVector(0, 0, 110 + 130 * Spot.Power), Dice.FRandRange(5, 9), bGrass ? 0.8f : 1.1f + 0.8f * Spot.Power, bGrass ? 0.5f : 0.45f + 0.55f * Spot.Power);
			}
			else if (Spot.bFlames && Spot.Power > 0.3f)
			{
				Throw(Ember, At, Wild * 5 + FVector(0, 0, Dice.FRandRange(150, 420)), Dice.FRandRange(1.2f, 3.2f), Dice.FRandRange(0.012f, 0.03f), 1);
			}
		}
	}
}

void AHoamatFireView::Move(float DeltaSeconds)
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector(0, 0, 100000);
	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		FLayer& Of = Layers[Layer];
		UInstancedStaticMeshComponent* Mesh = Planes[Layer];
		bool bDirty = false;
		Of.Alive = 0;
		for (int32 i = 0; i < Of.Puffs.Num(); ++i)
		{
			FPuff& One = Of.Puffs[i];
			if (One.Age <= 0)
			{
				continue;
			}
			bDirty = true;
			One.Age += DeltaSeconds;
			if (One.Age >= One.Life)
			{
				One.Age = 0;
				Mesh->UpdateInstanceTransform(i, FTransform(FQuat::Identity, One.At, FVector::ZeroVector), true, false, true);
				continue;
			}
			Of.Alive += 1;
			const float T = One.Age / One.Life;
			// smoke gives in to the wind at once, flames only lean
			const float Give = Layer == Smoke ? 0.9f : Layer == Ember ? 0.7f : 0.35f;
			const FVector Blown = Wind * Give * FMath::Min(1.f, One.Age * 0.8f);
			if (Layer == Ember)
			{
				One.Speed += FVector(FMath::Sin(Time * 5 + i), FMath::Cos(Time * 4 + i * 2), 0) * 260 * DeltaSeconds;
			}
			One.Speed.Z *= FMath::Exp(-(Layer == Smoke ? 0.16f : 0.5f) * DeltaSeconds);
			One.At += (One.Speed + Blown) * DeltaSeconds;
			const FVector To = Eye - One.At;
			FQuat Turn;
			FVector Size;
			float Values[4];
			if (Layer == Flame)
			{
				// upright, turned to the camera, tip up
				const FVector Up = (FVector(0, 0, 1) + Wind * 0.0006).GetSafeNormal();
				Turn = FRotationMatrix::MakeFromZY(FVector(To.X, To.Y, 0).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector), -Up).ToQuat();
				const float Grow = 0.6f + 0.6f * FMath::Sin(T * UE_PI * 0.8f);
				Size = FVector(One.Size * Grow * 0.8f, One.Size * Grow * 1.5f, 1);
				const float Fade = FMath::Min(1.f, T * 6) * (1 - T);
				Values[0] = 1;
				Values[1] = 0.36f - 0.22f * T;
				Values[2] = 0.07f - 0.06f * T;
				Values[3] = Fade;
			}
			else if (Layer == Smoke)
			{
				Turn = FRotationMatrix::MakeFromZ(To).ToQuat() * FQuat(FVector::UpVector, FMath::DegreesToRadians(One.Turn + 12 * One.Age));
				Size = FVector(One.Size * (1 + 4.5f * T));
				const float Dark = 0.05f + 0.16f * T;
				Values[0] = Dark;
				Values[1] = Dark * 0.97f;
				Values[2] = Dark * 0.95f;
				Values[3] = 0.55f * One.Strength * FMath::Min(1.f, T * 8) * FMath::Square(1 - T);
			}
			else
			{
				Turn = FRotationMatrix::MakeFromZ(To).ToQuat();
				Size = FVector(One.Size);
				Values[0] = 1;
				Values[1] = 0.4f;
				Values[2] = 0.1f;
				Values[3] = 3 * (1 - T) * (0.6f + 0.4f * FMath::Sin(One.Age * 23 + i));
			}
			Mesh->UpdateInstanceTransform(i, FTransform(Turn, One.At, Size), true, false, true);
			Mesh->SetCustomData(i, MakeArrayView(Values, 4), false);
		}
		if (bDirty)
		{
			Mesh->MarkRenderStateDirty();
		}
	}
}

void AHoamatFireView::Shine()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() / Cm : FVector::ZeroVector;
	TArray<TPair<double, const FFireSpot*>, TInlineAllocator<64>> Order;
	for (const FFireSpot& Spot : Fire->GetCore().GetSpots())
	{
		if (Spot.bFlames && FVector::Dist(Spot.At, Eye) < 160)
		{
			Order.Add({ FVector::Dist(Spot.At, Eye) - 20 * Spot.Power, &Spot });
		}
	}
	Order.Sort([](const TPair<double, const FFireSpot*>& A, const TPair<double, const FFireSpot*>& B) { return A.Key < B.Key; });
	// not five lights in the same metre
	TArray<const FFireSpot*, TInlineAllocator<NumLights>> Chosen;
	for (const TPair<double, const FFireSpot*>& One : Order)
	{
		const bool bNear = Chosen.ContainsByPredicate([&One](const FFireSpot* Other) { return FVector::Dist2D(Other->At, One.Value->At) < 4; });
		if (!bNear && Chosen.Num() < NumLights)
		{
			Chosen.Add(One.Value);
		}
	}
	for (int32 i = 0; i < NumLights; ++i)
	{
		UPointLightComponent* Light = Lights[i];
		const bool bOn = i < Chosen.Num();
		if (Light->IsVisible() != bOn)
		{
			Light->SetVisibility(bOn);
		}
		if (bOn)
		{
			const float Flicker = 0.8f + 0.12f * FMath::Sin(Time * 11 + i * 3) + 0.12f * FMath::Sin(Time * 17.3f + i * 5);
			Light->SetWorldLocation((Chosen[i]->At + FVector(0, 0, FMath::Max(0.6, Chosen[i]->Size.Z * 0.7))) * Cm);
			Light->SetIntensity(9000 * Chosen[i]->Power * Flicker);
		}
	}
}

void AHoamatFireView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Fire)
	{
		return;
	}
	Fire->Tick(DeltaSeconds);
	const TArray<FFireSpot>& Spots = Fire->GetCore().GetSpots();
	if (Spots.Num() == 0 && Layers[Flame].Alive + Layers[Smoke].Alive + Layers[Ember].Alive == 0 && Time == 0)
	{
		return;
	}
	Time = Spots.Num() == 0 && Layers[Smoke].Alive == 0 ? 0 : Time + DeltaSeconds;
	if (Spots.Num() > 0)
	{
		if (UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(this))
		{
			Wind = Break->GetGame().FireWeather(Spots[0].At * Cm).Wind * Cm;
		}
		Feed(DeltaSeconds);
	}
	Move(DeltaSeconds);
	Shine();
}
