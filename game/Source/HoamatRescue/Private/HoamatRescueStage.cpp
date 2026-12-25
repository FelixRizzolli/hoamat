#include "HoamatRescueStage.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "HoamatRescueSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UnrealClient.h"

namespace
{
	constexpr double Cm = 100;

	UInstancedStaticMeshComponent* MakeBlocks(AActor* Owner, bool bSolid)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(Owner);
		One->SetupAttachment(Owner->GetRootComponent());
		One->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		if (FPackageName::DoesPackageExist(TEXT("/Game/Hoamat/Destruction/Materials/M_BreakSolid")))
		{
			One->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hoamat/Destruction/Materials/M_BreakSolid.M_BreakSolid")));
		}
		One->SetNumCustomDataFloats(4);
		One->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
		One->RegisterComponent();
		return One;
	}
}

// --- the boxes that drive

int32 FRescueStandIn::Drive(const FRescueOrder& Order)
{
	FCar One;
	One.Id = ++Last;
	One.Kind = Order.Kind;
	One.At = One.Home = Order.From;
	One.Goal = Order.To + (Order.From - Order.To).GetSafeNormal2D() * (Order.Kind == TEXT("Ambulance") ? 9 : 17);
	Cars.Add(One);
	return One.Id;
}

void FRescueStandIn::Redirect(int32 Id, const FRescueOrder& Order)
{
	for (FCar& One : Cars)
	{
		if (One.Id == Id)
		{
			One.Goal = Order.To;
		}
	}
}

FRescueVehicle FRescueStandIn::Vehicle(int32 Id) const
{
	FRescueVehicle Out;
	Out.bLost = true;
	for (const FCar& One : Cars)
	{
		if (One.Id == Id)
		{
			Out.bLost = false;
			Out.At = One.At;
			Out.Yaw = float((One.Goal - One.Home).Rotation().Yaw);
			Out.bThere = FVector::Dist2D(One.At, One.Goal) < 0.5;
		}
	}
	return Out;
}

void FRescueStandIn::Leave(int32 Id)
{
	Left += 1;
	Cars.RemoveAll([Id](const FCar& One) { return One.Id == Id; });
}

bool FRescueStandIn::Patient(const FVector& At, float Radius, FVector& OutAt) const
{
	OutAt = PatientAt;
	return bLies && FVector::Dist2D(At, PatientAt) < Radius;
}

void FRescueStandIn::Move(float Seconds)
{
	for (FCar& One : Cars)
	{
		const FVector Way = One.Goal - One.At;
		One.At += Way.GetClampedToMaxSize(12.0 * Seconds);
	}
}

// --- the scenes

AHoamatRescueStage::AHoamatRescueStage()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AHoamatRescueStage::Block(const FVector& At, const FVector& Size, const FLinearColor& Colour)
{
	if (!Blocks)
	{
		Blocks = MakeBlocks(this, true);
	}
	const int32 Index = Blocks->AddInstance(FTransform(FQuat::Identity, At * Cm, Size), true);
	const float Values[] = { Colour.R, Colour.G, Colour.B, 0 };
	Blocks->SetCustomData(Index, MakeArrayView(Values, 4), true);
}

void AHoamatRescueStage::Build()
{
	Block(FVector(0, 0, -0.5), FVector(600, 600, 1), FLinearColor(0.11f, 0.16f, 0.05f));
	// the road ends before the yard
	Block(FVector(-65, 0, 0.01), FVector(110, 5.5, 0.05), FLinearColor(0.055f, 0.055f, 0.06f));
	UHoamatDestructionSubsystem* Break = GetWorld()->GetSubsystem<UHoamatDestructionSubsystem>();
	Break->AddRow(TEXT("fence_wood"), NAME_None, FVector(0, -900, 0), FVector(0, 1100, 0));
	Break->AddThing(TEXT("shed"), FVector(320, -200, 0), 90, 1);
	Break->AddThing(TEXT("wood_pile"), FVector(180, 300, 0), 90, 1);
	Break->AddThing(TEXT("hydrant"), FVector(-2600, 700, 0), 0, 1);
}

void AHoamatRescueStage::Play(const FString& Folder)
{
	Out = Folder;
	bPlaying = true;
	Build();
	CarBlocks = MakeBlocks(this, false);
	UWorld* World = GetWorld();
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-34, 40, 0));
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(9);
	Cast<UDirectionalLightComponent>(Sun->GetLightComponent())->SetAtmosphereSunLight(true);
	NewObject<USkyAtmosphereComponent>(World->SpawnActor<AActor>())->RegisterComponent();
	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCapture(true);
	ACameraActor* Eye = World->SpawnActor<ACameraActor>();
	Eye->GetCameraComponent()->SetFieldOfView(60);
	Eye->GetCameraComponent()->bConstrainAspectRatio = false;
	Camera = Eye;
	UHoamatRescueSubsystem::Get(this)->Connect(&Game);
}

void AHoamatRescueStage::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UHoamatRescueSubsystem* Rescue = UHoamatRescueSubsystem::Get(this); Rescue && bPlaying)
	{
		Rescue->Connect(nullptr);
	}
	Super::EndPlay(Reason);
}

void AHoamatRescueStage::DrawCars()
{
	CarBlocks->ClearInstances();
	for (const FRescueStandIn::FCar& One : Game.Cars)
	{
		const FTransform At(FRotator(0, (One.Goal - One.Home).Rotation().Yaw, 0), One.At * Cm);
		const bool bEngine = One.Kind == TEXT("FireEngine");
		const auto Add = [&](const FVector& Middle, const FVector& Size, const FLinearColor& Colour)
		{
			const int32 Index = CarBlocks->AddInstance(FTransform(At.GetRotation(), At.TransformPosition(Middle * Cm), Size), true);
			const float Values[] = { Colour.R, Colour.G, Colour.B, Colour.A };
			CarBlocks->SetCustomData(Index, MakeArrayView(Values, 4), true);
		};
		const FLinearColor Paint = bEngine ? FLinearColor(0.45f, 0.02f, 0.015f, 0) : FLinearColor(0.75f, 0.75f, 0.72f, 0), Dark(0.02f, 0.02f, 0.025f, 0);
		Add(FVector(-0.9, 0, 1.55), FVector(3.6, 2.1, 1.7), Paint);
		Add(FVector(1.7, 0, 1.45), FVector(1.5, 2.0, 1.6), Paint);
		Add(FVector(2.1, 0, 1.85), FVector(0.75, 2.04, 0.6), Dark);
		Add(FVector(1.6, 0, 2.33), FVector(0.3, 1.4, 0.15), FLinearColor(0.02f, 0.1f, 1, FMath::Fmod(Clock, 0.5f) < 0.25f ? 6.f : 0.f));
		for (const double X : { -1.9, 1.7 })
		{
			Add(FVector(X, 0, 0.45), FVector(0.85, 2.14, 0.8), Dark);
		}
	}
	if (Game.bLies)
	{
		// somebody on the ground: only a blanket
		const int32 Index = CarBlocks->AddInstance(FTransform(FRotator(0, 70, 0), Game.PatientAt * Cm + FVector(0, 0, 14), FVector(1.7, 0.5, 0.25)), true);
		const float Values[] = { 0.25f, 0.27f, 0.4f, 0 };
		CarBlocks->SetCustomData(Index, MakeArrayView(Values, 4), true);
	}
}

void AHoamatRescueStage::Shoot(const TCHAR* Name)
{
	FScreenshotRequest::RequestScreenshot(Out / FString::Printf(TEXT("%s.png"), Name), false, false);
	Costs.Sort();
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %s at %.0f s: rescue median %.3f, worst %.3f ms"), Name, Clock, Costs[Costs.Num() / 2], Costs.Last());
	Costs.Reset();
	SinceShot = 0;
}

void AHoamatRescueStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bPlaying)
	{
		return;
	}
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController(); Player && Player->GetViewTarget() != Camera)
	{
		Player->SetViewTarget(Camera);
	}
	Clock += DeltaSeconds;
	SinceShot += DeltaSeconds;
	Game.Move(DeltaSeconds);
	DrawCars();
	UHoamatRescueSubsystem* Rescue = UHoamatRescueSubsystem::Get(this);
	Costs.Add(Rescue->GetMilliseconds());
	const FRescueUnit* Now = Rescue->GetCore().Find(Unit);
	const auto Look = [this](const FVector& Eye, const FVector& To) { Camera->SetActorLocationAndRotation(Eye * Cm, (To - Eye).Rotation()); };
	const auto Next = [this] { Part += 1; SinceShot = 0; };
	switch (Part)
	{
	case 0:
		Look(FVector(-9, -19, 4), FVector(-3, 0, 1));
		if (SinceShot > 1)
		{
			UHoamatFireSubsystem::Get(this)->Ignite(FVector(0, 0, 60), 1, nullptr);
			UHoamatFireSubsystem::Get(this)->Ignite(FVector(320, -200, 60), 1, nullptr);
			Unit = Rescue->Send(TEXT("FireEngine"), FVector2D(-110, 0), FVector2D(0, 0), false, true);
			Next();
		}
		break;
	case 1:
		if (Now && Now->Phase == ERescuePhase::Working && Now->Age > 3.5f)
		{
			Shoot(TEXT("1_out"));
			Next();
		}
		break;
	case 2:
		Look(FVector(-16, -13, 2.4), FVector(-6, 0, 1.4));
		if (Now && Now->Age > 14)
		{
			Shoot(TEXT("2_water"));
			Next();
		}
		break;
	case 3:
	{
		const FVector Man = Now && Now->Crew.Num() > 1 ? Now->Crew[1].At : FVector::ZeroVector;
		Look(Man + FVector(-3.5, -3.2, 2), Man + FVector(2, 0.6, 1));
		if (SinceShot > 3)
		{
			Shoot(TEXT("3_nozzle"));
			Next();
		}
		break;
	}
	case 4:
		Look(FVector(-34, -14, 8), FVector(-10, 2, 1));
		if (!Now || Now->bLine || SinceShot > 25)
		{
			if (SinceShot > 2)
			{
				Shoot(TEXT("4_hydrant"));
				Next();
			}
		}
		break;
	case 5:
		if (!Now || Now->Phase == ERescuePhase::Packing || SinceShot > 200)
		{
			Shoot(TEXT("5_packing"));
			Rescue->Dismiss(Unit);
			Game.bLies = true;
			Game.PatientAt = FVector(-30, -30, 0);
			Unit = Rescue->Send(TEXT("Ambulance"), FVector2D(-80, -30), FVector2D(-30, -30), false, true);
			Next();
		}
		break;
	case 6:
		Look(FVector(-34, -39, 2.6), FVector(-34, -30, 0.9));
		if (!Now || Now->Care >= 1 || SinceShot > 60)
		{
			Next();
		}
		break;
	case 7:
		if (SinceShot > 5)
		{
			Shoot(TEXT("6_helping"));
			Next();
		}
		break;
	case 8:
		if (!Now || (Now->Care == 2 && Now->CareTime > 0 && FVector::Dist2D(Now->Stretcher, Game.PatientAt) > 3) || SinceShot > 60)
		{
			Shoot(TEXT("7_carried"));
			Game.PlayerAt = FVector(-40, -60, 0);
			Rescue->Dismiss(Unit);
			Unit = Rescue->Send(TEXT("Officer"), FVector2D(-60, -60), FVector2D(-40, -60), true, true);
			Next();
		}
		break;
	case 9:
		Look(FVector(-48, -68, 2), FVector(-48, -60, 1));
		if (SinceShot > 3.2f)
		{
			Shoot(TEXT("8_officer"));
			Next();
		}
		break;
	default:
		if (SinceShot > 1.5f)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT stage finished"));
			FPlatformMisc::RequestExit(false);
		}
	}
}
