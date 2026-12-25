#include "HoamatBreakStage.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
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
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "UnrealClient.h"

namespace
{
	constexpr double Cm = 100;

	UInstancedStaticMeshComponent* MakeBlocks(AActor* Owner, USceneComponent* Root, const TCHAR* Shape, bool bSolid)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(Owner);
		One->SetupAttachment(Root);
		One->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		const TCHAR* Path = TEXT("/Game/Hoamat/Destruction/Materials/M_BreakSolid");
		if (FPackageName::DoesPackageExist(Path))
		{
			One->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hoamat/Destruction/Materials/M_BreakSolid.M_BreakSolid")));
		}
		One->SetNumCustomDataFloats(4);
		One->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
		One->RegisterComponent();
		return One;
	}
}

// --- a vehicle

AHoamatBreakDummy::AHoamatBreakDummy()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionProfileName(TEXT("Vehicle"));
}

void AHoamatBreakDummy::Init(const FVector& Size, float Mass, const FLinearColor& Colour)
{
	Body->SetBoxExtent(Size * Cm / 2);
	Body->SetMassOverrideInKg(NAME_None, Mass);
	Body->BodyInstance.DOFMode = EDOFMode::SixDOF;
	Body->BodyInstance.bLockXRotation = true;
	Body->BodyInstance.bLockYRotation = true;
	Body->SetSimulatePhysics(true);
	Course = float(GetActorRotation().Yaw);
	Height = float(GetActorLocation().Z);
	Look = MakeBlocks(this, Body, TEXT("/Engine/BasicShapes/Cube.Cube"), false);
	const auto Add = [this](const FVector& At, const FVector& Part, const FLinearColor& Paint)
	{
		const int32 Index = Look->AddInstance(FTransform(FQuat::Identity, At * Cm, Part));
		const float Values[] = { Paint.R, Paint.G, Paint.B, 0 };
		Look->SetCustomData(Index, MakeArrayView(Values, 4), true);
	};
	Add(FVector(Size.X * 0.18, 0, -Size.Z * 0.15), FVector(Size.X * 0.64, Size.Y * 0.62, Size.Z * 0.42), Colour);
	Add(FVector(-Size.X * 0.22, 0, Size.Z * 0.1), FVector(Size.X * 0.42, Size.Y * 0.86, Size.Z * 0.8), Colour * 0.8f);
	Add(FVector(-Size.X * 0.22, 0, Size.Z * 0.28), FVector(Size.X * 0.43, Size.Y * 0.88, Size.Z * 0.3), FLinearColor(0.03f, 0.04f, 0.05f));
	for (const double X : { -0.32, 0.34 })
	{
		for (const double Y : { -0.43, 0.43 })
		{
			const double Wheel = X < 0 ? 0.62 : 0.45;
			Add(FVector(Size.X * X, Size.Y * Y, -Size.Z * 0.5 + Size.Z * Wheel * 0.42), FVector(Size.Z * Wheel, Size.Y * 0.16, Size.Z * Wheel), FLinearColor(0.02f, 0.02f, 0.02f));
		}
	}
}

float AHoamatBreakDummy::Kmh() const
{
	return float(Body->GetPhysicsLinearVelocity().Size2D() * 0.036);
}

void AHoamatBreakDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const FVector Forward = GetActorForwardVector();
	const double Now = FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Forward) * 0.036;
	if (Kilonewtons > 0 && Now < Speed)
	{
		// never more in one frame than is missing
		const double Force = FMath::Min(double(Kilonewtons) * 1000, (Speed - Now) / 3.6 * Body->GetMass() / FMath::Max(0.001f, DeltaSeconds));
		Body->AddForce(Forward * Force * Cm);
	}
	// springs, which only push: it can be lifted by what lies in the way
	const double Up = 981 + (Height - GetActorLocation().Z) * 90 - Body->GetPhysicsLinearVelocity().Z * 14;
	Body->AddForce(FVector(0, 0, FMath::Clamp(Up, 0.0, 4000.0) * Body->GetMass()));
	// tyres hold it sideways, and the driver steers back to his course, both only as far as the grip goes
	const double Mass = Body->GetMass(), Grip = 0.8 * Mass * 981, Step = FMath::Max(0.001f, DeltaSeconds);
	const FVector Side = GetActorRightVector();
	Body->AddForce(Side * FMath::Clamp(-FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Side) * Mass / Step, -Grip, Grip));
	const double Off = FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(float(GetActorRotation().Yaw), Course));
	const double Wanted = Off * FMath::Min(3.0, FMath::Abs(Now) * 0.3), Inertia = Body->GetInertiaTensor().Z;
	const double Turn = (Wanted - Body->GetPhysicsAngularVelocityInRadians().Z) * Inertia / Step, Most = Grip * 90;
	Body->AddTorqueInRadians(FVector(0, 0, FMath::Clamp(Turn, -Most, Most)));
}

// --- the place

AHoamatBreakStage::AHoamatBreakStage()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

UHoamatDestructionSubsystem* AHoamatBreakStage::Break() const
{
	return GetWorld()->GetSubsystem<UHoamatDestructionSubsystem>();
}

void AHoamatBreakStage::Block(const FVector& At, const FVector& Size, const FLinearColor& Colour, bool bSolid, float Yaw, int32 Shape)
{
	if (Blocks.Num() == 0)
	{
		for (const bool bWith : { true, false })
		{
			Blocks.Add(MakeBlocks(this, RootComponent, TEXT("/Engine/BasicShapes/Cube.Cube"), bWith));
			Blocks.Add(MakeBlocks(this, RootComponent, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), bWith));
		}
	}
	UInstancedStaticMeshComponent* Mesh = Blocks[(bSolid ? 0 : 2) + Shape];
	const int32 Index = Mesh->AddInstance(FTransform(FRotator(0, Yaw, 0), At * Cm, Size), true);
	const float Values[] = { Colour.R, Colour.G, Colour.B, 0 };
	Mesh->SetCustomData(Index, MakeArrayView(Values, 4), true);
}

void AHoamatBreakStage::BuildGround()
{
	Block(FVector(0, 40, -0.5), FVector(3000, 3000, 1), FLinearColor(0.11f, 0.16f, 0.05f));
}

int32 AHoamatBreakStage::BuildVines(int32 Rows, double Length, const FVector& At, FName Kind, FName EndKind, double Between)
{
	int32 Sum = 0;
	for (int32 i = 0; i < Rows; ++i)
	{
		const FVector Start = At + FVector(-Length / 2, i * Between, 0);
		Sum += Break()->AddRow(Kind, EndKind, Start * Cm, (Start + FVector(Length, 0, 0)) * Cm).Num();
	}
	return Sum;
}

void AHoamatBreakStage::BuildHouse(const FVector& At)
{
	UHoamatDestructionSubsystem* Own = Break();
	const FLinearColor Wall(0.80f, 0.72f, 0.56f), Dark(0.05f, 0.045f, 0.04f);
	// front looks to -y; the openings are only dark boxes behind the glass
	Block(At + FVector(0, 4.2, 3.2), FVector(12, 8, 6.4), Wall);
	const double Front = At.Y + 0.14;
	const auto Put = [&](FName Kind, double X, double Z, double Off = 0, float Yaw = 0) { return Own->AddThing(Kind, FVector(At.X + X, Front + Off, At.Z + Z) * Cm, Yaw); };
	const auto Hole = [&](double X, double Z, double W, double H) { Block(FVector(At.X + X, Front + 0.055, At.Z + Z + H / 2), FVector(W, 0.02, H), Dark, false); };
	for (int32 i = 0; i < 4; ++i)
	{
		const double X = -4.2 + 2.8 * i;
		Hole(X, 3.9, 1, 1.3);
		Put(TEXT("window_old"), X, 3.9);
		Put(TEXT("shutter"), X - 0.78, 3.9, -0.05);
		Put(TEXT("shutter"), X + 0.78, 3.9, -0.05);
		Put(TEXT("flower_box"), X, 3.45, -0.2);
	}
	Hole(-4.2, 0.9, 1.4, 1.4);
	Put(TEXT("window_new"), -4.2, 0.9);
	Hole(-1.5, 0, 1, 2.1);
	Put(TEXT("door"), -1.5, 0);
	Hole(1.6, 0.3, 2.4, 2.2);
	Put(TEXT("shop_window"), 1.6, 0.3);
	Hole(4.6, 0, 1.3, 2.6);
	Put(TEXT("cellar_gate"), 4.6, 0);
	Put(TEXT("plaster"), 3.4, 0.3);
	Put(TEXT("plaster"), 3.5, 2.7);
	Put(TEXT("plaster"), -2.7, 1.2);
	Put(TEXT("post_box"), -0.55, 1.1, -0.15);
	// roof, 24 degrees; the tiles lie on it as flat fields in steps, because things only have a yaw
	for (int32 Row = 0; Row < 5; ++Row)
	{
		for (int32 i = 0; i < 12; ++i)
		{
			Own->AddThing(TEXT("roof_tiles"), FVector(At.X - 5.5 + i, Front - 0.5 + Row, At.Z + 6.4 + 0.42 * Row) * Cm, 0);
		}
		Block(FVector(At.X, Front - 0.5 + Row, At.Z + 6.32 + 0.42 * Row), FVector(12.2, 1, 0.16), FLinearColor(0.16f, 0.11f, 0.07f));
	}
	Block(At + FVector(0, 6.6, 7.4), FVector(12.2, 3.4, 2), FLinearColor(0.42f, 0.18f, 0.11f));
	// balcony along the side street
	Block(At + FVector(8.2, 2.2, 3.1), FVector(4.4, 1.4, 0.16), FLinearColor(0.35f, 0.22f, 0.12f));
	for (int32 i = 0; i < 3; ++i)
	{
		const int32 Rail = Own->AddThing(TEXT("balcony_rail"), (At + FVector(6.8 + 1.5 * i, 1.55, 3.18)) * Cm, 0);
		Own->PutOn(Own->AddThing(TEXT("flower_box"), (At + FVector(6.8 + 1.5 * i, 1.4, 3.7)) * Cm, 0), Rail);
	}
}

void AHoamatBreakStage::BuildVillage(const FVector& At)
{
	UHoamatDestructionSubsystem* Own = Break();
	Block(At + FVector(0, -5, 0.01), FVector(90, 7, 0.06), FLinearColor(0.055f, 0.055f, 0.06f));
	BuildHouse(At + FVector(-8, 1.5, 0));
	const auto Put = [&](FName Kind, double X, double Y, float Yaw = 0) { return Own->AddThing(Kind, (At + FVector(X, Y, 0)) * Cm, Yaw); };
	// the street: lamps on one cable
	const int32 Box = Put(TEXT("power_box"), 6.5, 0.4);
	Own->SetCircuit(Box, 1);
	for (int32 i = 0; i < 5; ++i)
	{
		Own->SetCircuit(Put(TEXT("lamp"), -28 + 13 * i, -9.2, 90), 1);
	}
	Put(TEXT("sign"), 9, -8.9);
	Put(TEXT("mirror"), 12, -8.9);
	Put(TEXT("sign_town"), 30, -9.2);
	Put(TEXT("hiking_post"), 8, 0.6);
	Put(TEXT("bench"), -14, -9.4, 180);
	Put(TEXT("bin"), -12, -9.4);
	Put(TEXT("hydrant"), 16, -9);
	Put(TEXT("bus_shelter"), 21, -10, 180);
	Put(TEXT("wheelie_bin"), 4.6, -0.3);
	Put(TEXT("wheelie_bin"), 5.3, -0.2, 20);
	Put(TEXT("bollard_stone"), -1, -0.8);
	// market in front of the house
	for (int32 i = 0; i < 2; ++i)
	{
		const int32 Stall = Put(TEXT("stall"), -12 + 4.2 * i, -2.8);
		Own->PutOn(Own->AddThing(TEXT("crates"), (At + FVector(-12.6 + 4.2 * i, -3.0, 0.88)) * Cm, 90), Stall);
	}
	Put(TEXT("crates"), -9.9, -2.6);
	Put(TEXT("crates"), -9.9, -3.6);
	for (int32 i = 0; i < 3; ++i)
	{
		Put(TEXT("table"), 0.5 + 1.9 * i, -1.6);
		Put(TEXT("chair"), 0.5 + 1.9 * i, -2.3, 180);
		Put(TEXT("chair"), 0.5 + 1.9 * i, -0.9);
	}
	Put(TEXT("parasol"), 1.4, -1.6);
	// walls and garden to the east
	Own->AddRow(TEXT("dry_wall"), NAME_None, (At + FVector(12, 2, 0)) * Cm, (At + FVector(24, 2, 0)) * Cm);
	Own->AddRow(TEXT("garden_wall"), NAME_None, (At + FVector(25, 2, 0)) * Cm, (At + FVector(33, 2, 0)) * Cm);
	Own->AddRow(TEXT("fence_wood"), NAME_None, (At + FVector(12, 14, 0)) * Cm, (At + FVector(32, 14, 0)) * Cm);
	Own->AddRow(TEXT("fence_mesh"), NAME_None, (At + FVector(12, 22, 0)) * Cm, (At + FVector(32, 22, 0)) * Cm);
	Own->AddRow(TEXT("hedge"), NAME_None, (At + FVector(34, 3, 0)) * Cm, (At + FVector(34, 13, 0)) * Cm);
	Put(TEXT("shed"), 16, 8);
	Put(TEXT("wood_pile"), 20, 8);
	Put(TEXT("hive"), 23, 10);
	Put(TEXT("hive"), 24, 10);
	Put(TEXT("tree_small"), 28, 9.5);
	Put(TEXT("tree_young"), 31, 6);
	Put(TEXT("wayside_cross"), 37, -9.6);
	Own->AddRow(TEXT("guard_rail"), NAME_None, (At + FVector(-44, -9.6, 0)) * Cm, (At + FVector(-30, -9.6, 0)) * Cm);
	Put(TEXT("fountain_wood"), -20, 0.6);
	Put(TEXT("apple_bin"), -22, -1);
	Put(TEXT("apple_bin"), -23.6, -1.1, 8);
}

AHoamatBreakDummy* AHoamatBreakStage::Drive(const FVector& From, float Yaw, float Kmh, bool bTractor)
{
	const FVector Size = bTractor ? FVector(3.8, 1.5, 2.2) : FVector(4.1, 1.7, 1.25);
	const FTransform At(FRotator(0, Yaw, 0), (From + FVector(0, 0, Size.Z / 2 + 0.22)) * Cm);
	AHoamatBreakDummy* Dummy = GetWorld()->SpawnActor<AHoamatBreakDummy>(AHoamatBreakDummy::StaticClass(), At);
	Dummy->Init(Size, bTractor ? 4000 : 1300, bTractor ? FLinearColor(0.08f, 0.22f, 0.05f) : FLinearColor(0.45f, 0.05f, 0.04f));
	Dummy->Speed = Kmh;
	Dummy->Kilonewtons = bTractor ? 26 : 0;
	Dummy->Body->SetPhysicsLinearVelocity(Dummy->GetActorForwardVector() * Kmh / 3.6 * Cm);
	return Dummy;
}

// --- pictures

void AHoamatBreakStage::PlayScenes(const FString& Folder)
{
	Out = Folder;
	bPlaying = true;
	UWorld* World = GetWorld();
	BuildGround();
	const int32 Vines = BuildVines(20, 60, FVector(0, 30, 0), TEXT("vine_steel"), TEXT("vine_end"), 1.92);
	BuildVines(6, 50, FVector(75, 30, 0), TEXT("apple_row_net"), TEXT("apple_end"), 3.1);
	BuildVillage(FVector(0, -20, 0));
	UE_LOG(LogTemp, Display, TEXT("HOAMAT stage with %d things, %d in the vineyard, %d instances"), Break()->GetCounts().Things, Vines, Break()->GetCounts().Instances);

	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-38, 60, 0));
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(9);
	Cast<UDirectionalLightComponent>(Sun->GetLightComponent())->SetAtmosphereSunLight(true);
	AActor* Air = World->SpawnActor<AActor>();
	USkyAtmosphereComponent* Atmosphere = NewObject<USkyAtmosphereComponent>(Air);
	Atmosphere->RegisterComponent();
	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCapture(true);
	ACameraActor* Eye = World->SpawnActor<ACameraActor>();
	Eye->GetCameraComponent()->SetFieldOfView(62);
	Eye->GetCameraComponent()->bConstrainAspectRatio = false;
	Eye->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Eye->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0;
	Camera = Eye;

	const auto Add = [this](float After, const TCHAR* Name, const FVector& From, const FVector& To, TFunction<void()> Before = nullptr)
	{
		FPicture One;
		One.At = After;
		One.Name = Name;
		One.Eye = From;
		One.Look = To;
		One.Before = MoveTemp(Before);
		Pictures.Add(One);
	};
	UHoamatDestructionSubsystem* Own = Break();
	// time after the picture before
	Add(5.0f, TEXT("01_street_whole"), FVector(-24, -37, 6), FVector(-4, -20, 2));
	Add(1.0f, TEXT("02_vines_whole"), FVector(-14, 20, 6), FVector(2, 34, 1));
	Add(2.6f, TEXT("03_tractor_in"), FVector(-7, 24, 4.2), FVector(1, 34, 1), [this] { Drive(FVector(0.6, 20, 0), 90, 22, true); });
	Add(1.6f, TEXT("04_tractor_middle"), FVector(-9, 33, 5), FVector(1, 43, 1));
	Add(4.0f, TEXT("05_tractor_through"), FVector(-13, 22, 11), FVector(2, 48, 0));
	Add(0.45f, TEXT("06_car_stall"), FVector(-17, -31, 3.0), FVector(-8, -22.5, 1), [this] { Drive(FVector(-20, -22.9, 0), 0, 55, false); });
	Add(0.5f, TEXT("07_car_stall_after"), FVector(-17, -31, 3.0), FVector(-6, -22, 1));
	Add(1.5f, TEXT("08_car_lamp"), FVector(-24, -34, 2.6), FVector(-12, -29, 1.6), [this] { Drive(FVector(-32, -29.3, 0), 0, 48, false); });
	Add(0.10f, TEXT("09_wall_hit"), FVector(9, -27, 2.4), FVector(17, -18, 0.8), [this] { Drive(FVector(17.6, -22, 0), 90, 45, true); });
	Add(2.5f, TEXT("10_wall_hole"), FVector(9, -27, 2.8), FVector(17, -18, 0.6));
	Add(2.2f, TEXT("11_tree_fence"), FVector(20, -21, 4), FVector(28, -7, 1.5), [Own] { Own->HitAt(FVector(2800, -1050, 60), FVector(0, 1, 0), 90, 30, nullptr); });
	Add(0.12f, TEXT("12_explosion"), FVector(-16, -34, 4.5), FVector(-7, -18, 3), [Own] { Own->Explode(FVector(-700, -2150, 120), 0.75f, nullptr); });
	Add(0.7f, TEXT("13_explosion_later"), FVector(-16, -34, 4.5), FVector(-7, -18, 3));
	Add(0.8f, TEXT("13b_roof"), FVector(-22, -33, 11), FVector(-7, -17, 5));
	Add(3.5f, TEXT("14_house_after"), FVector(-13, -29, 2.6), FVector(-7, -18, 3));
	Add(1.6f, TEXT("15_hydrant"), FVector(9, -35, 2.4), FVector(16, -29, 1.8), [Own] { Own->HitAt(FVector(1600, -2900, 60), FVector(1, 0.2, 0), 60, 9, nullptr); });
	Add(1.6f, TEXT("16_net_orchard"), FVector(62, 24, 5), FVector(72, 33, 1.5), [this] { Drive(FVector(70, 18, 0), 90, 60, false); });
	Add(2.0f, TEXT("17_net_orchard_after"), FVector(60, 23, 7), FVector(74, 34, 1));
	const auto Fire = [this] { return UHoamatFireSubsystem::Get(this); };
	Add(1.0f, TEXT("18_repaired"), FVector(-24, -37, 6), FVector(-4, -20, 2), [this] { UKismetSystemLibrary::ExecuteConsoleCommand(this, TEXT("Hoamat.Break.RepairAll")); });
	// the shed and the wooden fence behind the garden wall
	Add(4.0f, TEXT("19_fire_smoke"), FVector(10, -21, 3.2), FVector(17, -9, 1.2), [Fire] { Fire()->Ignite(FVector(1600, -1200, 60), 1, nullptr); Fire()->Ignite(FVector(2000, -600, 60), 1, nullptr); });
	Add(16.0f, TEXT("20_fire_flames"), FVector(10, -21, 3.2), FVector(17, -9, 1.2));
	Add(35.0f, TEXT("21_fire_big"), FVector(6, -24, 5), FVector(19, -8, 2.5));
	Add(1.2f, TEXT("22_fire_near"), FVector(15, -10, 1.7), FVector(20, -6, 1.1));
	Add(70.0f, TEXT("23_fire_burnt"), FVector(10, -21, 3.2), FVector(17, -9, 1.2));
	Add(3.0f, TEXT("24_fire_out"), FVector(13, -16, 3.2), FVector(19, -8, 0.8), [Fire] { for (int32 i = 0; i < 12; ++i) { for (const FHoamatFireInfo& One : Fire()->GetFires()) { Fire()->Water(One.Place, 1500, 400); } } });
	Add(1.0f, TEXT("25_net_whole"), FVector(60, 23, 7), FVector(74, 34, 1));
}

void AHoamatBreakStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bPlaying)
	{
		return;
	}
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player && Player->GetViewTarget() != Camera)
	{
		Player->SetViewTarget(Camera);
	}
	if (Next >= Pictures.Num())
	{
		Clock += DeltaSeconds;
		if (Clock > 1.5f)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT stage finished"));
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	FPicture& Now = Pictures[Next];
	if (Clock == 0)
	{
		Camera->SetActorLocationAndRotation(Now.Eye * Cm, (Now.Look - Now.Eye).Rotation());
		if (Now.Before)
		{
			Now.Before();
		}
	}
	Clock += DeltaSeconds;
	const FHoamatDestructionCounts Counts = Break()->GetCounts();
	Costs.Add(Counts.Milliseconds);
	Frames.Add(float(FApp::GetDeltaTime() * 1000));
	MostActive = FMath::Max(MostActive, Counts.Active);
	if (Clock < Now.At)
	{
		return;
	}
	FScreenshotRequest::RequestScreenshot(Out / (Now.Name + TEXT(".png")), false, false);
	Costs.Sort();
	Frames.Sort();
	const auto At = [](const TArray<float>& From, float Part) { return From[FMath::Min(From.Num() - 1, int32(From.Num() * Part))]; };
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: destruction median %.2f, worst %.2f ms; frame median %.1f, worst %.1f ms; pieces %d (at most), lying %d (%d in the air), small %d, solid %d, broken %d"),
		*Now.Name, At(Costs, 0.5f), Costs.Last(), At(Frames, 0.5f), Frames.Last(), MostActive, Counts.Resting, UHoamatDestructionSubsystem::Get(this)->NumHanging(), Counts.Small, Counts.Solid, Counts.Broken);
	Costs.Reset();
	Frames.Reset();
	MostActive = 0;
	Clock = 0;
	Next += 1;
}
