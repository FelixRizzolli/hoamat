#include "HoamatWalkTest.h"

#include "Components/CapsuleComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HoamatHands.h"
#include "HoamatHealth.h"
#include "HoamatInteractable.h"
#include "HoamatInteractor.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerStart.h"
#include "EngineUtils.h"
#include "HoamatPerson.h"
#include "HoamatPersonCamera.h"
#include "HoamatPlayerController.h"
#include "HoamatPlayerControls.h"
#include "HoamatRide.h"
#include "HoamatRider.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogWalkTest, Log, All);

namespace
{
	// stations of the course, each with its own lane along the X axis
	constexpr double GaitY = 0;
	constexpr double SlopeY = 3000;
	constexpr double StairY = 9000;
	constexpr double WallY = 12000;
	constexpr double WaterY = 17400;
	constexpr double PushY = 19000;
	constexpr double HitY = 22000;
	constexpr double RideY = 26000;
	constexpr double UseY = 34000;
	constexpr double FightY = 42000;
	constexpr double CrowdY = 38000;

	/** A slope of the course, 20 m long; Kind is the beginning of a mesh name that player.json knows */
	struct FRamp
	{
		const TCHAR* Name;
		const TCHAR* Kind;
		FVector2D At;
		double Degrees;
		float Wetness;
		bool bHolds;
	};
	const FRamp Ramps[] = {
		{ TEXT("slope 10 road"), TEXT("SM_RoadRamp"), { 0, SlopeY }, 10, 0, true },
		{ TEXT("slope 20 road"), TEXT("SM_RoadRamp"), { 0, SlopeY + 1000 }, 20, 0, true },
		{ TEXT("slope 30 grass"), TEXT("SM_GrassRamp"), { 0, SlopeY + 2000 }, 30, 0, true },
		{ TEXT("slope 45 grass"), TEXT("SM_GrassRamp"), { 0, SlopeY + 3000 }, 45, 0, false },
		{ TEXT("slope 38 grass"), TEXT("SM_GrassRamp"), { 12000, SlopeY }, 38, 0, true },
		{ TEXT("slope 42 grass"), TEXT("SM_GrassRamp"), { 12000, SlopeY + 1000 }, 42, 0, true },
		{ TEXT("slope 35 wet grass"), TEXT("SM_GrassRamp"), { 12000, SlopeY + 2000 }, 35, 1, true },
		{ TEXT("slope 38 wet grass"), TEXT("SM_GrassRamp"), { 12000, SlopeY }, 38, 1, false },
		{ TEXT("slope 44 road"), TEXT("SM_RoadRamp"), { 12000, SlopeY + 3000 }, 44, 0, true },
		{ TEXT("slope 40 wet road"), TEXT("SM_RoadRamp"), { 12000, SlopeY + 4000 }, 40, 1, true },
		{ TEXT("slope 44 wet road"), TEXT("SM_RoadRamp"), { 12000, SlopeY + 3000 }, 44, 1, false },
		{ TEXT("slope 36 gravel"), TEXT("SM_GravelRamp"), { 12000, SlopeY + 5000 }, 36, 0, true },
		{ TEXT("slope 36 wet gravel"), TEXT("SM_GravelRamp"), { 12000, SlopeY + 5000 }, 36, 1, false },
	};

	/** Box of the ground and the ramps: top edge starts at the floor and goes up along X */
	FVector RampMiddle(double X, double Y, double Length, double Thick, double Degrees)
	{
		const double Angle = FMath::DegreesToRadians(Degrees);
		return FVector(X + FMath::Cos(Angle) * Length / 2 + FMath::Sin(Angle) * Thick / 2, Y, FMath::Sin(Angle) * Length / 2 - FMath::Cos(Angle) * Thick / 2);
	}
}

AHoamatWalkTestBody::AHoamatWalkTestBody()
{
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetRootComponent(Mesh);
}

void AHoamatWalkTestBody::ShowPerson(const AHoamatPerson& Person, const FHoamatPersonMotion& Motion)
{
	if (!Mesh->GetSkeletalMeshAsset())
	{
		Mesh->SetSkeletalMesh(Person.GetMesh()->GetSkeletalMeshAsset());
		Mesh->SetLeaderPoseComponent(Person.GetMesh());
	}
	Last = Motion;
	++Calls;
}

AHoamatWalkTest::AHoamatWalkTest()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AHoamatPlayerController::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
}

void AHoamatWalkTest::RestartPlayer(AController* Player)
{
	// the cases put the player where they need it
}

AHoamatPlayerController* AHoamatWalkTest::Keys() const
{
	return Cast<AHoamatPlayerController>(GetWorld()->GetFirstPlayerController());
}

UHoamatPlayerControls* AHoamatWalkTest::Controls() const
{
	return Keys() ? Keys()->FindComponentByClass<UHoamatPlayerControls>() : nullptr;
}

AHoamatPerson* AHoamatWalkTest::Me() const
{
	return Controls() ? Controls()->GetPerson() : nullptr;
}

void AHoamatWalkTest::Key(FName Name, bool bDown)
{
	if (bDown == Pressed.Contains(Name))
	{
		return;
	}
	bDown ? (void)Pressed.Add(Name) : (void)Pressed.Remove(Name);
	Keys()->SimulateKey(Name, bDown ? 1 : 0);
}

void AHoamatWalkTest::Tap(FName Name)
{
	Key(Name, true);
	// released a little later, like a finger does
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Name] { Key(Name, false); }), 0.06f, false);
}

void AHoamatWalkTest::ReleaseAll()
{
	for (const FName& Name : TSet<FName>(Pressed))
	{
		Key(Name, false);
	}
}

void AHoamatWalkTest::Look(float Yaw, float Pitch)
{
	Keys()->SetControlRotation(FRotator(Pitch, Yaw, 0));
}

void AHoamatWalkTest::Put(const FVector& Feet, float Yaw)
{
	Controls()->StartOnFoot(Feet, Yaw);
	Me()->SetStrolling(false);
	Me()->GetPersonMovement()->StopMovementImmediately();
	if (Me()->IsCrouched())
	{
		Me()->ToggleCrouch();
	}
}

void AHoamatWalkTest::Log(const FString& Text)
{
	UE_LOG(LogWalkTest, Display, TEXT("%s"), *Text);
	Report += Text + LINE_TERMINATOR;
	FFileHelper::SaveStringToFile(Report, *(Folder / TEXT("report.txt")));
}

void AHoamatWalkTest::Check(const FString& What, bool bGood, const FString& Value)
{
	Failures += bGood ? 0 : 1;
	Log(FString::Printf(TEXT("%s  %s / %s: %s"), bGood ? TEXT("ok  ") : TEXT("FAIL"), Cases.IsValidIndex(Current) ? *Cases[Current].Name : TEXT("-"), *What, *Value));
}

void AHoamatWalkTest::Shot(const FString& Name, const FVector& From, const FVector& To)
{
	if (bLook)
	{
		Shots.Add({ Name, From, To });
	}
}

bool AHoamatWalkTest::UpdateShots()
{
	if (Shots.IsEmpty())
	{
		return false;
	}
	FShot& Now = Shots[0];
	++Now.Frame;
	if (Now.Frame <= 4)
	{
		if (Now.From.IsZero())
		{
			// the player's own camera
			Keys()->SetViewTarget(Keys()->GetPawn());
		}
		else
		{
			const FTransform Place(FRotator(0, Me()->GetActorRotation().Yaw, 0), Me()->GetBodyLocation());
			Keys()->ViewFrom(Place.TransformPosition(Now.From), Place.TransformPosition(Now.To), 50);
		}
	}
	if (Now.Frame == 4)
	{
		FScreenshotRequest::RequestScreenshot(Folder / (Now.Name + TEXT(".png")), true, false);
	}
	if (Now.Frame >= 6)
	{
		Shots.RemoveAt(0);
		if (Shots.IsEmpty() && Keys()->GetPawn())
		{
			Keys()->SetViewTarget(Keys()->GetPawn());
		}
	}
	return true;
}

AActor* AHoamatWalkTest::Box(const FString& Name, const FVector& Middle, const FVector& Size, const FRotator& Turn, float Mass, const FLinearColor& Colour)
{
	AActor* Actor = GetWorld()->SpawnActor<AActor>();
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor, *Name);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Mesh->SetCollisionProfileName(Mass > 0 ? TEXT("PhysicsActor") : TEXT("BlockAll"));
	Actor->SetRootComponent(Mesh);
	Mesh->SetWorldTransform(FTransform(Turn, Middle, Size / 100));
	Mesh->RegisterComponent();
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Base, Mesh);
		Paint->SetVectorParameterValue(TEXT("Color"), Colour);
		Mesh->SetMaterial(0, Paint);
	}
	if (Mass > 0)
	{
		Mesh->SetSimulatePhysics(true);
		Mesh->SetMassOverrideInKg(NAME_None, Mass);
	}
	Spawned.Add(Actor);
	return Actor;
}

AHoamatVehicle* AHoamatWalkTest::Vehicle(const TCHAR* Name, const FVector& Ground, float Yaw)
{
	UHoamatVehicleData* Data = LoadObject<UHoamatVehicleData>(nullptr, *FString::Printf(TEXT("/Game/Hoamat/Vehicles/%s/DA_%s.DA_%s"), Name, Name, Name));
	if (!Data)
	{
		Check(Name, false, TEXT("no data asset"));
		return nullptr;
	}
	const FTransform At(FRotator(0, Yaw, 0), Ground + FVector(0, 0, Data->BoxCentre.Z + 6));
	AHoamatVehicle* Out = GetWorld()->SpawnActorDeferred<AHoamatVehicle>(AHoamatVehicle::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Out->Data = Data;
	Out->FinishSpawning(At);
	Spawned.Add(Out);
	return Out;
}

UHoamatInteractable* AHoamatWalkTest::Thing(FName Kind, const FVector& Place, float Yaw)
{
	AActor* Actor = GetWorld()->SpawnActor<AActor>();
	UHoamatInteractable* Out = NewObject<UHoamatInteractable>(Actor, TEXT("Thing"));
	Out->Kind = Kind;
	Actor->SetRootComponent(Out);
	Out->SetWorldLocationAndRotation(Place, FRotator(0, Yaw, 0));
	Out->RegisterComponent();
	Spawned.Add(Actor);
	return Out;
}

void AHoamatWalkTest::BuildWorld()
{
	ADirectionalLight* Sun = GetWorld()->SpawnActor<ADirectionalLight>(FVector(0, 0, 3000), FRotator(-48, 40, 0));
	Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(6);
	Cast<UDirectionalLightComponent>(Sun->GetLightComponent())->SetAtmosphereSunLight(true);
	GetWorld()->SpawnActor(LoadClass<AActor>(nullptr, TEXT("/Script/Engine.SkyAtmosphere")));
	ASkyLight* Sky = GetWorld()->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->bRealTimeCapture = true;
	Sky->GetLightComponent()->SetIntensity(1);
	Sky->GetLightComponent()->MarkRenderStateDirty();

	const FLinearColor Green(0.16f, 0.3f, 0.09f);
	const FLinearColor Wall(0.55f, 0.5f, 0.42f);
	Box(TEXT("SM_RoadFloor"), FVector(0, 22000, -50), FVector(60000, 70000, 100));

	TSet<FVector2D> Built;
	for (const FRamp& Ramp : Ramps)
	{
		if (!Built.Contains(Ramp.At))
		{
			Built.Add(Ramp.At);
			const bool bGrass = FString(Ramp.Kind).Contains(TEXT("Grass"));
			Box(Ramp.Kind, RampMiddle(Ramp.At.X, Ramp.At.Y, 2000, 60, Ramp.Degrees), FVector(2000, 500, 60), FRotator(Ramp.Degrees, 0, 0), 0, bGrass ? Green : FLinearColor(0.35f, 0.35f, 0.35f));
		}
	}

	// kerb of 14 cm, then stairs with 12 steps of 17 to 29 cm
	Box(TEXT("SM_RoadKerb"), FVector(400, StairY, 7), FVector(300, 400, 14), FRotator::ZeroRotator, 0, Wall);
	for (int32 Step = 0; Step < 12; ++Step)
	{
		const double Height = 17 * (Step + 1);
		const double Depth = Step == 11 ? 400 : 29;
		Box(TEXT("SM_RoadStep"), FVector(1000 + Step * 29 + Depth / 2, StairY, Height / 2), FVector(Depth, 300, Height), FRotator::ZeroRotator, 0, Wall);
	}
	// uneven ground for the feet
	Box(TEXT("SM_RoadBlock"), FVector(0, StairY + 1015, 6), FVector(60, 30, 12), FRotator::ZeroRotator, 0, Wall);

	// walls of 60, 100, 170 and 260 cm
	Box(TEXT("SM_RoadWall"), FVector(300, WallY, 30), FVector(25, 300, 60), FRotator::ZeroRotator, 0, Wall);
	Box(TEXT("SM_RoadWall"), FVector(300, WallY + 500, 50), FVector(25, 300, 100), FRotator::ZeroRotator, 0, Wall);
	Box(TEXT("SM_RoadWall"), FVector(500, WallY + 1000, 85), FVector(400, 300, 170), FRotator::ZeroRotator, 0, Wall);
	Box(TEXT("SM_RoadWall"), FVector(500, WallY + 1500, 130), FVector(400, 300, 260), FRotator::ZeroRotator, 0, Wall);
	// beam at 135 cm to crouch under, towers to fall from
	Box(TEXT("SM_RoadBeam"), FVector(500, WallY + 2000, 185), FVector(300, 400, 100), FRotator::ZeroRotator, 0, Wall);
	Box(TEXT("SM_RoadTower"), FVector(0, WallY + 2600, 125), FVector(300, 300, 250), FRotator::ZeroRotator, 0, Wall);
	Box(TEXT("SM_RoadTower"), FVector(0, WallY + 3200, 300), FVector(300, 300, 600), FRotator::ZeroRotator, 0, Wall);

	Box(TEXT("SM_RiverTest"), FVector(1000, WaterY, 1), FVector(1000, 1000, 2), FRotator::ZeroRotator, 0, FLinearColor(0.02f, 0.12f, 0.2f));
}

void AHoamatWalkTest::AddGaitCases()
{
	struct FGait { const TCHAR* Name; bool bStroll; bool bSprint; float Speed; };
	const FHoamatMoveSettings& Move = FHoamatPlayerSettings::Get().Move;
	for (const FGait& Gait : { FGait{ TEXT("walk"), true, false, Move.Walk }, FGait{ TEXT("jog"), false, false, Move.Jog }, FGait{ TEXT("sprint"), false, true, Move.Sprint } })
	{
		Cases.Add({ Gait.Name,
			[this, Gait]
			{
				Put(FVector(-4000, GaitY, 0), 0);
				Me()->SetStrolling(Gait.bStroll);
				Memo.Add("reach", -1);
				Memo.Add("stop", -1);
			},
			[this, Gait](float T)
			{
				const double Speed = Me()->GetVelocity().Size2D();
				Key("LeftShift", Gait.bSprint && T < 4);
				Key("W", T > 0.2f && T < 4);
				if (Memo["reach"] < 0 && Speed > Gait.Speed * 0.9)
				{
					Memo["reach"] = T - 0.2;
				}
				if (Cases[Current].Name != TEXT("walk") && T > 3 && !Memo.Contains("shot"))
				{
					Memo.Add("shot", 1);
					Shot(TEXT("gait_") + Cases[Current].Name, FVector(60, 330, 110));
				}
				if (T < 3.95f)
				{
					Memo.Add("speed", Speed);
					Memo.Add("x", Me()->GetActorLocation().X);
					return false;
				}
				if (Speed > 3 || T < 4.2f)
				{
					return false;
				}
				Check(TEXT("speed cm/s"), FMath::IsNearlyEqual(Memo["speed"], double(Gait.Speed), Gait.Speed * 0.08), FString::Printf(TEXT("%.0f of %.0f"), Memo["speed"], Gait.Speed));
				Check(TEXT("time to 90 %"), Memo["reach"] > 0.05 && Memo["reach"] < 3, FString::Printf(TEXT("%.2f s"), Memo["reach"]));
				const double Way = Me()->GetActorLocation().X - Memo["x"];
				Check(TEXT("stopping way"), Way > 2 && Way < 500, FString::Printf(TEXT("%.0f cm"), Way));
				return true;
			}, 9 });
	}
	Cases.Add({ TEXT("turning"),
		[this] { Put(FVector(0, GaitY, 0), 0); },
		[this](float T)
		{
			Key("W", T < 1);
			Key("D", T > 1 && T < 2.2f);
			if (T < 2.2f)
			{
				return false;
			}
			const double Yaw = Me()->GetActorRotation().Yaw;
			Check(TEXT("faces where it walks"), FMath::Abs(FRotator::NormalizeAxis(Yaw - 90)) < 12, FString::Printf(TEXT("yaw %.0f"), Yaw));
			return true;
		} });
}

void AHoamatWalkTest::AddGroundCases()
{
	for (const FRamp& Ramp : Ramps)
	{
		Cases.Add({ Ramp.Name,
			[this, Ramp]
			{
				if (Ramp.Wetness > 0)
				{
					UHoamatPersonMovement::GroundQuery().BindLambda([Ramp](const UWorld*, const FVector&, FHoamatGround& Ground) { Ground.Wetness = Ramp.Wetness; });
				}
				const double Angle = FMath::DegreesToRadians(Ramp.Degrees);
				Put(FVector(Ramp.At.X + FMath::Cos(Angle) * 900, Ramp.At.Y, FMath::Sin(Angle) * 900 + 4), 0);
			},
			[this, Ramp](float T)
			{
				if (T < 0.5f)
				{
					Memo.Add("z", Me()->GetActorLocation().Z);
					return false;
				}
				if (Me()->GetPersonMovement()->IsSliding())
				{
					Memo.Add("slid", 1);
				}
				if (T < (Ramp.bHolds ? 3.5f : 1.7f))
				{
					Memo.Add("moved", Me()->GetActorLocation().Z - Memo["z"]);
					if (T > 1.1f && !Memo.Contains("shot"))
					{
						Memo.Add("shot", 1);
						Shot(FString(Ramp.Name).Replace(TEXT(" "), TEXT("_")), FVector(40, 360, 90));
					}
					return false;
				}
				if (!Ramp.bHolds)
				{
					UHoamatPersonMovement::GroundQuery().Unbind();
					Check(TEXT("slides down"), Memo.Contains("slid") && Memo["moved"] < -60, FString::Printf(TEXT("%.0f cm in height"), Memo["moved"]));
					return true;
				}
				Key("W", T < 5.5f);
				if (T < 5.5f)
				{
					Memo.Add("speed", Me()->GetVelocity().Size());
					Memo.Add("climbed", Me()->GetActorLocation().Z - Memo["z"]);
					return false;
				}
				UHoamatPersonMovement::GroundQuery().Unbind();
				Check(TEXT("stands still for 3 s"), FMath::Abs(Memo["moved"]) < 2 && !Memo.Contains("slid"), FString::Printf(TEXT("%.1f cm in height, %s"), Memo["moved"], Memo.Contains("slid") ? TEXT("slid") : TEXT("never slid")));
				// slower the steeper it is, but always upwards
				const double Slowest = Ramp.Degrees > 31 ? 25 : 50;
				const double Fastest = 340 * FMath::Exp(-2.2 * FMath::Tan(FMath::DegreesToRadians(Ramp.Degrees)));
				Check(TEXT("slower uphill"), Memo["speed"] < Fastest * 1.05 && Memo["speed"] > Slowest && Memo["climbed"] > 20, FString::Printf(TEXT("%.0f cm/s, %.0f cm higher"), Memo["speed"], Memo["climbed"]));
				return true;
			} });
	}
	Cases.Add({ TEXT("foothold on a steep bump"),
		[this]
		{
			// for a tenth of a second the ground is too steep for the shoes
			UHoamatPersonMovement::GroundQuery().BindWeakLambda(this, [this](const UWorld*, const FVector&, FHoamatGround& Ground) { Ground.Wetness = Memo.Contains("bump") ? 1 : 0; });
			const double Angle = FMath::DegreesToRadians(38.0);
			Put(FVector(12000 + FMath::Cos(Angle) * 900, SlopeY, FMath::Sin(Angle) * 900 + 4), 0);
		},
		[this](float T)
		{
			if (T < 1)
			{
				Memo.Add("z", Me()->GetActorLocation().Z);
				return false;
			}
			if (T < 1.1f)
			{
				Memo.Add("bump", 1);
				return false;
			}
			Memo.Remove("bump");
			if (T < 2.5f)
			{
				return false;
			}
			UHoamatPersonMovement::GroundQuery().Unbind();
			const double Moved = Me()->GetActorLocation().Z - Memo["z"];
			Check(TEXT("stands still"), FMath::Abs(Moved) < 2, FString::Printf(TEXT("%.1f cm in height"), Moved));
			return true;
		} });

	Cases.Add({ TEXT("slide ends on a meadow"),
		[this]
		{
			// wet for a moment, so the slide starts on a slope where dry shoes hold
			UHoamatPersonMovement::GroundQuery().BindWeakLambda(this, [this](const UWorld*, const FVector&, FHoamatGround& Ground) { Ground.Wetness = Memo.Contains("dry") ? 0 : 1; });
			const double Angle = FMath::DegreesToRadians(38.0);
			Put(FVector(12000 + FMath::Cos(Angle) * 1500, SlopeY, FMath::Sin(Angle) * 1500 + 4), 0);
			Memo.Add("from", Me()->GetActorLocation().Z);
		},
		[this](float T)
		{
			if (Me()->GetPersonMovement()->IsSliding())
			{
				Memo.Add("slid", 1);
			}
			if (T > 1.2f)
			{
				Memo.Add("dry", 1);
			}
			if (T < 6)
			{
				return false;
			}
			UHoamatPersonMovement::GroundQuery().Unbind();
			const double Way = (Memo["from"] - Me()->GetActorLocation().Z) / FMath::Sin(FMath::DegreesToRadians(38.0));
			Check(TEXT("stands again"), Memo.Contains("slid") && !Me()->GetPersonMovement()->IsSliding() && Me()->GetVelocity().Size() < 1 && Me()->GetBodyLocation().Z > 20, FString::Printf(TEXT("after %.0f cm"), Way));
			return true;
		} });
	Cases.Add({ TEXT("kerb and stairs"),
		[this] { Put(FVector(0, StairY, 0), 0); },
		[this](float T)
		{
			Key("W", true);
			const FVector At = Me()->GetBodyLocation();
			if (At.X > 1120 && !Memo.Contains("shot"))
			{
				Memo.Add("shot", 1);
				Shot(TEXT("stairs"), FVector(20, 330, 80));
			}
			if (At.X < 1450)
			{
				return false;
			}
			Check(TEXT("on top"), FMath::Abs(At.Z - 204) < 6, FString::Printf(TEXT("height %.0f of 204 cm after %.1f s"), At.Z, T));
			return true;
		}, 12 });

	Cases.Add({ TEXT("feet on uneven ground"),
		[this] { Put(FVector(0, StairY + 1000, 12), 0); },
		[this](float T)
		{
			if (T < 1.2f)
			{
				return false;
			}
			const USkeletalMeshComponent* Mesh = Me()->GetMesh();
			const double Left = Mesh->GetSocketLocation(TEXT("foot_l")).Z;
			const double Right = Mesh->GetSocketLocation(TEXT("foot_r")).Z;
			Check(TEXT("feet at different heights"), FMath::Abs(Right - Left - 12) < 5, FString::Printf(TEXT("%.1f of 12 cm"), Right - Left));
			Shot(TEXT("uneven"), FVector(230, 60, 60), FVector(0, 0, 50));
			return true;
		} });

	Cases.Add({ TEXT("snow"),
		[this]
		{
			UHoamatPersonMovement::GroundQuery().BindLambda([](const UWorld*, const FVector&, FHoamatGround& Ground) { Ground.SnowDepth = 50; });
			Put(FVector(0, GaitY, 0), 0);
		},
		[this](float T)
		{
			Key("W", true);
			if (T < 2.5f)
			{
				return false;
			}
			UHoamatPersonMovement::GroundQuery().Unbind();
			const double Speed = Me()->GetVelocity().Size2D();
			Check(TEXT("slow in 50 cm snow"), Speed > 60 && Speed < 180, FString::Printf(TEXT("%.0f cm/s"), Speed));
			return true;
		} });

	Cases.Add({ TEXT("water"),
		[this] { Put(FVector(0, WaterY, 0), 0); },
		[this](float T)
		{
			Key("W", true);
			Key("LeftShift", true);
			if (T < 4)
			{
				return false;
			}
			const double X = Me()->GetActorLocation().X;
			Check(TEXT("stops at the bank"), X > 380 && X < 520, FString::Printf(TEXT("x %.0f, water from 500"), X));
			Shot(TEXT("water"), FVector(-200, 260, 160));
			return true;
		} });
	Cases.Add({ TEXT("rescue from water"),
		[this] { Put(FVector(0, WaterY, 0), 0); },
		[this](float T)
		{
			if (T < 1)
			{
				return false;
			}
			if (!Memo.Contains("in"))
			{
				Memo.Add("in", 1);
				Me()->PlaceFeet(FVector(1000, WaterY, 2), 0);
			}
			if (T < 3)
			{
				return false;
			}
			const double X = Me()->GetActorLocation().X;
			Check(TEXT("back on dry ground"), X < 500, FString::Printf(TEXT("x %.0f"), X));
			return true;
		} });
}

void AHoamatWalkTest::AddClimbCases()
{
	struct FWall { const TCHAR* Name; double Y; double Height; bool bOver; bool bOnto; };
	for (const FWall& Wall : { FWall{ TEXT("wall 60"), 0, 60, true, false }, FWall{ TEXT("wall 100"), 500, 100, true, false }, FWall{ TEXT("wall 170"), 1000, 170, false, true }, FWall{ TEXT("wall 260"), 1500, 260, false, false } })
	{
		Cases.Add({ Wall.Name,
			[this, Wall] { Put(FVector(0, WallY + Wall.Y, 0), 0); },
			[this, Wall](float T)
			{
				Key("W", T < 2.4f);
				const FVector At = Me()->GetBodyLocation();
				if (At.X > 215 && !Memo.Contains("jump"))
				{
					Memo.Add("jump", 1);
					Tap("SpaceBar");
				}
				const float Done = Me()->GetPersonMovement()->GetClimbProgress();
				for (const float Part : { 0.25f, 0.5f, 0.75f })
				{
					const FName Name(*FString::Printf(TEXT("part%.0f"), Part * 100));
					if (Me()->GetPersonMovement()->IsClimbing() && Done > Part && !Memo.Contains(Name) && Shots.IsEmpty())
					{
						Memo.Add(Name, 1);
						Shot(FString::Printf(TEXT("%s_%.0f"), *FString(Wall.Name).Replace(TEXT(" "), TEXT("_")), Part * 100), FVector(0, 340, 120));
					}
				}
				if (T < 4.5f)
				{
					return false;
				}
				const FString Value = FString::Printf(TEXT("x %.0f, height %.0f"), At.X, At.Z);
				if (Wall.bOver)
				{
					Check(TEXT("is behind the wall"), At.X > 320 && At.Z < 5, Value);
				}
				else if (Wall.bOnto)
				{
					Check(TEXT("stands on it"), At.X > 300 && FMath::Abs(At.Z - Wall.Height) < 5, Value);
				}
				else
				{
					Check(TEXT("stays in front"), At.X < 300 && At.Z < 5, Value);
				}
				return true;
			} });
	}

	Cases.Add({ TEXT("crouch"),
		[this] { Put(FVector(0, WallY + 2000, 0), 0); },
		[this](float T)
		{
			if (!Memo.Contains("c"))
			{
				Memo.Add("c", 1);
				Tap("LeftControl");
			}
			Key("W", T > 0.4f);
			const double X = Me()->GetActorLocation().X;
			if (X > 480 && X < 620 && !Memo.Contains("up"))
			{
				Memo.Add("up", 1);
				Tap("LeftControl");
				Shot(TEXT("crouch"), FVector(40, 380, 70));
			}
			if (X > 560 && !Memo.Contains("low"))
			{
				Memo.Add("low", Me()->IsCrouched() ? 1 : 0);
			}
			if (X < 760)
			{
				return false;
			}
			Check(TEXT("stays low under the beam"), Memo.Contains("low") && Memo["low"] > 0, FString::Printf(TEXT("through after %.1f s"), T));
			return true;
		}, 14 });

	struct FDrop { const TCHAR* Name; double Y; double Height; bool bFalls; };
	for (const FDrop& Drop : { FDrop{ TEXT("drop 2.5 m"), 2600, 250, false }, FDrop{ TEXT("drop 6 m"), 3200, 600, true } })
	{
		Cases.Add({ Drop.Name,
			[this, Drop] { Put(FVector(60, WallY + Drop.Y, Drop.Height + 2), 0); },
			[this, Drop](float T)
			{
				Key("W", T < 1.0f);
				if (Me()->IsDown())
				{
					Memo.Add("down", 1);
				}
				if (Memo.Contains("down") && !Memo.Contains("shot") && T > 3)
				{
					Memo.Add("shot", 1);
					Shot(TEXT("lying"), FVector(60, 330, 160), FVector(0, 0, 20));
				}
				if (Me()->GetPersonState() == EHoamatPersonState::GettingUp)
				{
					Memo.FindOrAdd("getup") += GetWorld()->GetDeltaSeconds();
					for (const float At : { 0.4f, 1.1f, 1.7f })
					{
						const FName Name(*FString::Printf(TEXT("up%.0f"), At * 10));
						if (Memo["getup"] > At && !Memo.Contains(Name) && Shots.IsEmpty())
						{
							Memo.Add(Name, 1);
							Shot(FString::Printf(TEXT("getup_%.0f"), At * 10), FVector(60, 300, 130), FVector(0, 0, 50));
						}
					}
				}
				if (T < 4 || (Drop.bFalls && Me()->GetPersonState() != EHoamatPersonState::OnFoot))
				{
					return false;
				}
				const FVector At = Me()->GetBodyLocation();
				Check(TEXT("falls over"), Memo.Contains("down") == Drop.bFalls, Memo.Contains("down") ? TEXT("yes") : TEXT("no"));
				Check(TEXT("stands again"), Me()->GetPersonState() == EHoamatPersonState::OnFoot && FMath::Abs(At.Z) < 5, FString::Printf(TEXT("height %.0f after %.1f s"), At.Z, T));
				return true;
			}, 18 });
	}
}

void AHoamatWalkTest::AddReactionCases()
{
	struct FPush { const TCHAR* Name; double Y; float Mass; bool bMoves; };
	for (const FPush& Push : { FPush{ TEXT("push 12 kg"), 0, 12, true }, FPush{ TEXT("push 900 kg"), 500, 900, false } })
	{
		Cases.Add({ Push.Name,
			[this, Push]
			{
				Box(TEXT("SM_RoadCrate"), FVector(300, PushY + Push.Y, 41), FVector(80, 80, 80), FRotator::ZeroRotator, Push.Mass, FLinearColor(0.5f, 0.32f, 0.14f));
				Put(FVector(0, PushY + Push.Y, 0), 0);
			},
			[this, Push](float T)
			{
				Key("W", T > 0.5f);
				if (T < 4)
				{
					return false;
				}
				AActor* Crate = Spawned.Last();
				const double Way = Crate->FindComponentByClass<UStaticMeshComponent>()->GetComponentLocation().X - 300;
				Check(Push.bMoves ? TEXT("moves") : TEXT("stays"), Push.bMoves ? Way > 40 : FMath::Abs(Way) < 15, FString::Printf(TEXT("%.0f cm"), Way));
				return true;
			} });
	}

	struct FCar { const TCHAR* Name; double Y; float Kmh; bool bFalls; };
	for (const FCar& Car : { FCar{ TEXT("hit at 6 km/h"), 0, 6, false }, FCar{ TEXT("hit at 35 km/h"), 1500, 35, true } })
	{
		Cases.Add({ Car.Name,
			[this, Car]
			{
				Vehicle(TEXT("Golf"), FVector(-3500, HitY + Car.Y, 0), 0);
				Put(FVector(0, HitY + Car.Y, 0), 90);
			},
			[this, Car](float T)
			{
				AHoamatVehicle* Golf = Cast<AHoamatVehicle>(Spawned.Last());
				UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Golf ? Golf->GetRootComponent() : nullptr);
				if (!Root)
				{
					return true;
				}
				// keeps its speed as if somebody drove
				if (T > 0.5f && Golf->GetActorLocation().X < 700)
				{
					const FVector Old = Root->GetPhysicsLinearVelocity();
					Root->SetPhysicsLinearVelocity(FVector(Car.Kmh / 0.036, 0, Old.Z));
				}
				if (Me()->IsDown())
				{
					if (!Memo.Contains("down"))
					{
						Memo.Add("down", T);
						Shot(TEXT("hit"), FVector(-100, 520, 200), FVector(0, 0, 60));
					}
					Memo.Add("way", Me()->GetBodyLocation().X);
				}
				const bool bOver = Golf->GetActorLocation().X > (Car.bFalls ? 900 : 500);
				if (!bOver || Me()->GetPersonState() != EHoamatPersonState::OnFoot)
				{
					return false;
				}
				const FVector At = Me()->GetBodyLocation();
				Check(TEXT("falls over"), Memo.Contains("down") == Car.bFalls, Memo.Contains("down") ? FString::Printf(TEXT("yes, thrown to x %.0f"), Memo["way"]) : TEXT("no"));
				Check(TEXT("stands on the ground"), FMath::Abs(At.Z) < 6, FString::Printf(TEXT("at %s"), *At.ToCompactString()));
				return true;
			}, 45 });
	}
}

void AHoamatWalkTest::AddRideCases()
{
	struct FRide { const TCHAR* Name; double Y; FVector Start; double Beside = 80; };
	for (const FRide& Each : { FRide{ TEXT("Golf"), 0, FVector(40, 330, 0) }, FRide{ TEXT("CityCar"), 1500, FVector(-330, 40, 0) }, FRide{ TEXT("Fendt"), 3000, FVector(0, -330, 0) },
		FRide{ TEXT("Vespa"), 3700, FVector(40, -250, 0), 30 }, FRide{ TEXT("Ape"), 2200, FVector(20, -280, 0), 60 } })
	{
		const FString Name = Each.Name;
		Cases.Add({ TEXT("ride ") + Name,
			[this, Each]
			{
				Vehicle(Each.Name, FVector(0, RideY + Each.Y, 0), 0);
				Put(FVector(0, RideY + Each.Y, 0) + Each.Start, (-Each.Start).Rotation().Yaw);
			},
			[this, Name, Beside = Each.Beside](float T)
			{
				AHoamatVehicle* Car = Cast<AHoamatVehicle>(Spawned.Last());
				UHoamatRide* Ride = UHoamatRide::Of(Car);
				if (!Ride)
				{
					Check(TEXT("has seats"), false, TEXT("no ride component"));
					return true;
				}
				const EHoamatRiding Now = Me()->GetRider()->GetRiding();
				if (T > 0.8f && !Memo.Contains("enter"))
				{
					Memo.Add("enter", T);
					Check(TEXT("prompt"), Me()->GetInteractor()->GetPrompts().Num() == 1, FString::Printf(TEXT("%d prompts"), Me()->GetInteractor()->GetPrompts().Num()));
					Tap("F");
				}
				if (Now == EHoamatRiding::GettingIn && Shots.IsEmpty())
				{
					Memo.FindOrAdd("in") += GetWorld()->GetDeltaSeconds();
					for (const float At : { 0.5f, 1.1f, 1.6f })
					{
						const FName Part(*FString::Printf(TEXT("in%.0f"), At * 10));
						if (Memo["in"] > At && !Memo.Contains(Part) && Shots.IsEmpty())
						{
							Memo.Add(Part, 1);
							Shot(FString::Printf(TEXT("%s_in_%.0f"), *Name, At * 10), FVector(230, -330, 150), FVector(0, 0, 80));
						}
					}
				}
				if (Now == EHoamatRiding::Riding && !Memo.Contains("sat"))
				{
					Memo.Add("sat", T);
					Check(TEXT("drives now"), Keys()->GetPawn() == Car, FString::Printf(TEXT("sits after %.1f s"), T - Memo["enter"]));
					Shot(Name + TEXT("_seat"), FVector(150, -300, 120), FVector(0, 0, 80));
				}
				if (!Memo.Contains("sat"))
				{
					return false;
				}
				const double Since = T - Memo["sat"];
				Key("W", Since > 1 && Since < 4);
				if (Since > 3.9 && !Memo.Contains("fast"))
				{
					Memo.Add("fast", Car->GetSpeedKmh());
					Memo.Add("gap", FVector::Dist(Me()->GetActorLocation(), Car->GetActorLocation()));
				}
				Key("S", Since > 4.1 && Car->GetSpeedKmh() > 2 && !Memo.Contains("out"));
				if (Since > 4.5 && Car->GetSpeedKmh() < 2 && !Memo.Contains("out"))
				{
					Memo.Add("out", T);
					Key("S", false);
					Tap("F");
				}
				if (!Memo.Contains("out") || T < Memo["out"] + 4)
				{
					return false;
				}
				Check(TEXT("drove"), Memo["fast"] > 5 && Memo["gap"] < 250, FString::Printf(TEXT("%.0f km/h, person %.0f cm from the middle"), Memo["fast"], Memo["gap"]));
				const FVector Side = Car->GetActorTransform().InverseTransformPosition(Me()->GetActorLocation());
				Check(TEXT("stands beside it"), Keys()->GetPawn() == Me() && Me()->GetPersonState() == EHoamatPersonState::OnFoot && Side.Y < -Beside && FMath::Abs(Me()->GetBodyLocation().Z) < 5, FString::Printf(TEXT("y %.0f, height %.0f"), Side.Y, Me()->GetBodyLocation().Z));
				Check(TEXT("vehicle stays"), Car->GetSpeedKmh() < 1, FString::Printf(TEXT("%.1f km/h"), Car->GetSpeedKmh()));
				return true;
			}, 40 });

		// the engine starts again, and the handbrake is off again
		Cases.Add({ TEXT("ride again ") + Name,
			[this, Each]
			{
				Vehicle(Each.Name, FVector(0, RideY + Each.Y, 0), 0);
				Put(FVector(0, RideY + Each.Y, 0) + Each.Start, (-Each.Start).Rotation().Yaw);
			},
			[this](float T)
			{
				AHoamatVehicle* Car = Cast<AHoamatVehicle>(Spawned.Last());
				const EHoamatRiding Now = Me()->GetRider()->GetRiding();
				if (!Memo.Contains("step"))
				{
					Memo.Add("step", 0);
					Memo.Add("since", 0);
					Memo.Add("from", 0);
				}
				const int32 Step = FMath::RoundToInt32(Memo["step"]);
				const double Since = Memo["since"];
				const auto Go = [&](float Later = 0) { Memo["step"] = Step + 1; Memo["since"] = T + Later; Memo["from"] = Car->GetActorLocation().X; };
				const int32 Part = Step % 4;
				const double Gone = (Car->GetActorLocation().X - Memo["from"]) / 100;
				if (Part == 0 && T - Since > 0.8f)
				{
					Tap("F");
					Go();
				}
				else if (Part == 1 && Now == EHoamatRiding::Riding && T - Since > 1)
				{
					Key("W", true);
					Go();
				}
				else if (Part == 2 && (Gone > 50 || T - Since > 25))
				{
					Key("W", false);
					Check(Step < 4 ? TEXT("drives 50 m") : TEXT("drives 50 m again"), Gone > 50 && Car->GetTelemetry().bRunning, FString::Printf(TEXT("%.0f m in %.1f s, %.0f km/h, %.0f rpm"), Gone, T - Since, Car->GetSpeedKmh(), Car->GetTelemetry().RPM));
					Key("S", true);
					Go();
				}
				else if (Part == 3 && Car->GetSpeedKmh() < 1.5 && T - Since > 0.5f)
				{
					Key("S", false);
					if (Step > 4)
					{
						return true;
					}
					Tap("F");
					// until he stands beside it
					Go(3);
				}
				return false;
			}, 100 });
	}

	// ways to a door that is hard to reach; walls are given seen from the vehicle
	struct FWall { FVector Middle; FVector Size; float After = 0; };
	struct FShut { const TCHAR* Name; const TCHAR* Vehicle; FVector Start; TArray<FWall> Walls; int32 Side; };
	const TArray<FShut> ShutCases = {
		{ TEXT("wall at the driver's door"), TEXT("Golf"), FVector(330, -40, 0), { { FVector(0, -115, 100), FVector(800, 20, 200) } }, 1 },
		{ TEXT("low wall on the way"), TEXT("Fendt"), FVector(170, 190, 0), { { FVector(440, 40, 20), FVector(480, 20, 40) } }, -1 },
		{ TEXT("way shut while walking"), TEXT("Golf"), FVector(360, -128, 0), { { FVector(130, -250, 100), FVector(20, 320, 200), 0.2f } }, 1 },
		{ TEXT("no way to the door"), TEXT("Fendt"), FVector(300, 60, 0), { { FVector(0, -115, 100), FVector(800, 20, 200) } }, 0 },
		{ TEXT("shut in while walking"), TEXT("Fendt"), FVector(330, -112, 0), { { FVector(130, -250, 100), FVector(20, 360, 200), 0.2f }, { FVector(-215, -250, 100), FVector(20, 420, 200), 0.2f } }, 0 },
	};
	for (const FShut& Each : ShutCases)
	{
		Cases.Add({ Each.Name,
			[this, Each]
			{
				Vehicle(Each.Vehicle, FVector(0, RideY + 4500, 0), 0);
				Put(FVector(0, RideY + 4500, 0) + Each.Start, (-Each.Start).Rotation().Yaw);
				Controls()->OnMessage.AddWeakLambda(this, [this](const FText& Text) { Log(TEXT("      message: ") + Text.ToString()); Memo.Add("message", 1); });
			},
			[this, Each](float T)
			{
				AActor* Car = Spawned[0];
				const EHoamatRiding Now = Me()->GetRider()->GetRiding();
				for (int32 Index = 0; Index < Each.Walls.Num(); ++Index)
				{
					const FWall& Wall = Each.Walls[Index];
					const FName Part(*FString::Printf(TEXT("wall%d"), Index));
					if (!Memo.Contains(Part) && (Wall.After <= 0 || T > 1 + Wall.After))
					{
						Memo.Add(Part, 1);
						Box(TEXT("SM_RoadWall"), FVector(0, RideY + 4500, 0) + Wall.Middle, Wall.Size);
					}
				}
				if (T > 1 && !Memo.Contains("enter"))
				{
					Memo.Add("enter", T);
					Tap("F");
				}
				if (Now == EHoamatRiding::GettingIn && !Memo.Contains("side"))
				{
					Memo.Add("side", Car->GetActorTransform().InverseTransformPosition(Me()->GetActorLocation()).Y);
				}
				if (Now != EHoamatRiding::Riding && !Memo.Contains("message"))
				{
					return false;
				}
				Controls()->OnMessage.RemoveAll(this);
				if (Each.Side == 0)
				{
					Check(TEXT("says why not"), Memo.Contains("message") && Now == EHoamatRiding::None && Me()->GetPersonState() == EHoamatPersonState::OnFoot, FString::Printf(TEXT("after %.1f s"), T - Memo["enter"]));
					return true;
				}
				Check(TEXT("sits at the wheel"), Now == EHoamatRiding::Riding && Keys()->GetPawn() == Car, FString::Printf(TEXT("after %.1f s"), T - Memo["enter"]));
				Check(TEXT("side"), Memo.Contains("side") && Memo["side"] * Each.Side > 0, FString::Printf(TEXT("y %.0f"), Memo.FindRef("side")));
				return true;
			}, 30 });
	}
	Cases.Add({ TEXT("texts"),
		[this] { Put(FVector(0, GaitY, 0), 0); },
		[this](float T)
		{
			FInternationalization& Texts = FInternationalization::Get();
			const FString Before = Texts.GetCurrentLanguage()->GetName();
			const TCHAR* Wanted[3][2] = { { TEXT("de"), TEXT("Die T\u00FCr ist versperrt.") }, { TEXT("it"), TEXT("La portiera \u00E8 bloccata.") }, { TEXT("en"), TEXT("The door is blocked.") } };
			for (const auto& Each : Wanted)
			{
				Texts.SetCurrentLanguage(Each[0]);
				const FString Text = HoamatPlayerText(TEXT("ride.blocked")).ToString();
				Check(Each[0], Text == Each[1], Text);
			}
			Texts.SetCurrentLanguage(Before);
			return true;
		} });

	Cases.Add({ TEXT("exit beside a wall"),
		[this]
		{
			AHoamatVehicle* Car = Vehicle(TEXT("Golf"), FVector(0, RideY + 4500, 0), 0);
			Box(TEXT("SM_RoadWall"), FVector(0, RideY + 4500 - 115, 100), FVector(800, 20, 200));
			Spawned.Swap(Spawned.Num() - 1, Spawned.Num() - 2);
			Put(FVector(0, RideY + 4500 + 300, 0), -90);
			Me()->GetRider()->SitIn(UHoamatRide::Of(Car));
		},
		[this](float T)
		{
			if (T > 1.5f && !Memo.Contains("out"))
			{
				Memo.Add("out", 1);
				Tap("F");
			}
			if (T < 5)
			{
				return false;
			}
			const double Y = Me()->GetBodyLocation().Y - (RideY + 4500);
			Check(TEXT("uses the other side"), Y > 90 && Me()->GetPersonState() == EHoamatPersonState::OnFoot, FString::Printf(TEXT("y %.0f"), Y));
			return true;
		} });
	Cases.Add({ TEXT("no room to get out"),
		[this]
		{
			AHoamatVehicle* Car = Vehicle(TEXT("Golf"), FVector(0, RideY + 6000, 0), 0);
			for (const float Side : { -1.f, 1.f })
			{
				Box(TEXT("SM_RoadWall"), FVector(0, RideY + 6000 + Side * 115, 100), FVector(800, 20, 200));
				Box(TEXT("SM_RoadWall"), FVector(Side * 220, RideY + 6000, 100), FVector(20, 250, 200));
			}
			Put(FVector(0, RideY + 6500, 0), -90);
			Me()->GetRider()->SitIn(UHoamatRide::Of(Car));
		},
		[this](float T)
		{
			if (T > 1.5f && !Memo.Contains("out"))
			{
				Memo.Add("out", 1);
				Tap("F");
			}
			if (T < 4)
			{
				return false;
			}
			Check(TEXT("stays inside"), Me()->GetRider()->GetRiding() == EHoamatRiding::Riding, Me()->GetRider()->GetRide() ? TEXT("in") : TEXT("out"));
			return true;
		} });
	Cases.Add({ TEXT("exit on a slope"),
		[this]
		{
			const double Angle = FMath::DegreesToRadians(20.0);
			AHoamatVehicle* Car = Vehicle(TEXT("Golf"), FVector(0, RideY + 6800, 0), 0);
			const FRotator Turn(20, 0, 0);
			Car->SetActorLocationAndRotation(FVector(FMath::Cos(Angle) * 1000, SlopeY + 1000, FMath::Sin(Angle) * 1000) + Turn.RotateVector(FVector(0, 0, Car->Data->BoxCentre.Z + 3)), Turn, false, nullptr, ETeleportType::ResetPhysics);
			Put(FVector(-500, SlopeY + 1000, 0), 0);
			Me()->GetRider()->SitIn(UHoamatRide::Of(Car));
		},
		[this](float T)
		{
			if (T > 2 && !Memo.Contains("out"))
			{
				Memo.Add("out", 1);
				Tap("F");
			}
			if (T < 6)
			{
				return false;
			}
			const FVector At = Me()->GetBodyLocation();
			const double Ground = At.X * FMath::Tan(FMath::DegreesToRadians(20.0));
			Check(TEXT("stands on the slope"), Me()->GetPersonState() == EHoamatPersonState::OnFoot && FMath::Abs(At.Z - Ground) < 12, FString::Printf(TEXT("%.0f cm above it, at x %.0f, car at x %.0f"), At.Z - Ground, At.X, Spawned.Last()->GetActorLocation().X));
			Shot(TEXT("exit_slope"), FVector(200, -420, 160));
			return true;
		} });
	Cases.Add({ TEXT("jump out"),
		[this]
		{
			AHoamatVehicle* Car = Vehicle(TEXT("Golf"), FVector(-8000, RideY + 7500, 0), 0);
			Put(FVector(-8000, RideY + 7900, 0), 0);
			Me()->GetRider()->SitIn(UHoamatRide::Of(Car));
		},
		[this](float T)
		{
			const AHoamatVehicle* Car = Cast<AHoamatVehicle>(Spawned.Last());
			Key("W", T > 0.5f && !Memo.Contains("out"));
			if (Car->GetSpeedKmh() > 35 && !Memo.Contains("out"))
			{
				Memo.Add("out", T);
				Memo.Add("speed", Car->GetSpeedKmh());
				Tap("F");
			}
			if (Me()->IsDown())
			{
				Memo.Add("down", 1);
			}
			if (!Memo.Contains("out") || T < Memo["out"] + 2 || Me()->GetPersonState() != EHoamatPersonState::OnFoot)
			{
				return false;
			}
			Check(TEXT("rolls and stands up"), Memo.Contains("down") && FMath::Abs(Me()->GetBodyLocation().Z) < 6, FString::Printf(TEXT("out at %.0f km/h, up after %.1f s"), Memo["speed"], T - Memo["out"]));
			Check(TEXT("car rolls out"), Car->GetSpeedKmh() < Memo["speed"], FString::Printf(TEXT("%.0f km/h"), Car->GetSpeedKmh()));
			return true;
		}, 40 });
	Cases.Add({ TEXT("mount Vespa"),
		[this]
		{
			// the real meshes on a plain actor, as soon as the vehicle has been imported; otherwise a box
			AActor* Vespa = Box(TEXT("SM_RoadVespa"), FVector(0, RideY + 6800, 35), FVector(150, 30, 70), FRotator::ZeroRotator, 0, FLinearColor(0.5f, 0.05f, 0.05f));
			// the imported parts carry their place in the vehicle in their own points
			for (const TCHAR* Part : { TEXT("Body"), TEXT("Badges"), TEXT("Glass"), TEXT("Seat"), TEXT("Stand"), TEXT("Steer"), TEXT("SidePanelL"), TEXT("SidePanelR"), TEXT("MirrorL"), TEXT("MirrorR"), TEXT("WheelF"), TEXT("WheelR") })
			{
				const FString Name = FString::Printf(TEXT("SM_Vespa%s"), Part);
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hoamat/Vehicles/Vespa/Model/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					UStaticMeshComponent* Shown = NewObject<UStaticMeshComponent>(Vespa, *Name);
					Shown->SetStaticMesh(Mesh);
					Shown->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Shown->SetupAttachment(Vespa->GetRootComponent());
					Shown->SetUsingAbsoluteScale(true);
					Shown->RegisterComponent();
					Shown->SetWorldLocation(FVector(0, RideY + 6800, 0));
					Vespa->GetRootComponent()->SetVisibility(false);
				}
			}
			UHoamatRide* Ride = NewObject<UHoamatRide>(Vespa);
			Ride->Id = "Vespa";
			Ride->RegisterComponent();
			Put(FVector(0, RideY + 6800 - 260, 0), 90);
		},
		[this](float T)
		{
			if (T > 0.8f && !Memo.Contains("enter"))
			{
				Memo.Add("enter", 1);
				Me()->GetRider()->Enter(UHoamatRide::Of(Spawned.Last()));
			}
			if (T < 5)
			{
				return false;
			}
			Check(TEXT("sits on it"), Me()->GetRider()->GetRiding() == EHoamatRiding::Riding, FString::FromInt(int32(Me()->GetRider()->GetRiding())));
			// the bar runs through the closed hand
			for (const float Side : { -1.f, 1.f })
			{
				const TCHAR* End = Side < 0 ? TEXT("l") : TEXT("r");
				const FVector Palm = Me()->GetMesh()->GetBoneLocation(*FString::Printf(TEXT("middle_01_%s"), End));
				const FVector Tip = Me()->GetMesh()->GetBoneLocation(*FString::Printf(TEXT("middle_03_%s"), End));
				const FVector Bar(30, RideY + 6800 + Side * 26, 97);
				const double Apart = FVector::Dist((Palm + Tip) / 2, Bar);
				Check(Side < 0 ? TEXT("left hand on the grip") : TEXT("right hand on the grip"), Apart < 6, FString::Printf(TEXT("%.1f cm, knuckle %s, finger %s"), Apart, *(Palm - Bar).ToCompactString(), *(Tip - Bar).ToCompactString()));
			}
			Shot(TEXT("vespa"), FVector(200, -260, 130), FVector(0, 0, 80));
			Shot(TEXT("vespa_hands"), FVector(-15, -120, 135), FVector(45, -5, 60));
			return true;
		} });
}

void AHoamatWalkTest::AddUseCases()
{
	Cases.Add({ TEXT("door"),
		[this]
		{
			UHoamatInteractable* Door = Thing("door", FVector(300, UseY - 45, 0), 0);
			Door->Point = FVector(0, 80, 105);
			UStaticMeshComponent* Leaf = NewObject<UStaticMeshComponent>(Door->GetOwner(), TEXT("SM_RoadLeaf"));
			Leaf->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Leaf->SetCollisionProfileName(TEXT("BlockAllDynamic"));
			Leaf->SetupAttachment(Door);
			Leaf->SetRelativeLocation(FVector(0, 45, 105));
			Leaf->SetRelativeScale3D(FVector(0.05, 0.9, 2.1));
			Leaf->RegisterComponent();
			for (const float Side : { -1.f, 1.f })
			{
				Box(TEXT("SM_RoadWall"), FVector(300, UseY + Side * 196, 120), FVector(20, 300, 240));
			}
			Swap(Spawned[Spawned.Num() - 1], Spawned[Spawned.Num() - 3]);
			Put(FVector(190, UseY, 0), 0);
		},
		[this](float T)
		{
			UHoamatInteractable* Door = Spawned.Last()->FindComponentByClass<UHoamatInteractable>();
			if (T > 0.8f && !Memo.Contains("use"))
			{
				Memo.Add("use", 1);
				Check(TEXT("in view"), Me()->GetInteractor()->GetTarget() == Door, Door->GetVerb().ToString());
				Shot(TEXT("door_prompt"), FVector::ZeroVector);
				Tap("E");
			}
			Key("W", T > 2.6f);
			if (T < 5)
			{
				return false;
			}
			Check(TEXT("walks through"), Door->IsOpen() && Me()->GetActorLocation().X > 400, FString::Printf(TEXT("x %.0f, door %.2f"), Me()->GetActorLocation().X, Door->GetOpen()));
			return true;
		} });
	Cases.Add({ TEXT("bench"),
		[this]
		{
			Box(TEXT("SM_RoadBench"), FVector(300, UseY + 1000, 22), FVector(45, 180, 44), FRotator::ZeroRotator, 0, FLinearColor(0.4f, 0.22f, 0.08f));
			Thing("benchSeat", FVector(300, UseY + 1000, 45), 180);
			Put(FVector(200, UseY + 1000, 0), 0);
		},
		[this](float T)
		{
			if (T > 0.8f && !Memo.Contains("use"))
			{
				Memo.Add("use", 1);
				Tap("E");
			}
			if (T > 2.5f && !Memo.Contains("sat"))
			{
				Memo.Add("sat", 1);
				const double Hip = Me()->GetMesh()->GetSocketLocation(TEXT("pelvis")).Z;
				Check(TEXT("sits"), Me()->GetInteractor()->IsSitting() && Hip > 40 && Hip < 72, FString::Printf(TEXT("hips at %.0f cm"), Hip));
				Shot(TEXT("bench"), FVector(260, 200, 110), FVector(0, 0, 70));
			}
			Key("W", T > 3.2f && T < 3.6f);
			if (T < 5.5f)
			{
				return false;
			}
			Check(TEXT("stands up again"), Me()->GetPersonState() == EHoamatPersonState::OnFoot, FString::Printf(TEXT("x %.0f"), Me()->GetActorLocation().X));
			return true;
		} });
	Cases.Add({ TEXT("sign and item"),
		[this]
		{
			UHoamatInteractable* Sign = Thing("sign", FVector(200, UseY + 2000, 140), 180);
			Sign->Reading = FText::FromString(TEXT("Montan"));
			UHoamatInteractable* Item = Thing("item", FVector(110, UseY + 3000, 20), 0);
			Item->Item = "apple";
			Item->Count = 3;
			Put(FVector(0, UseY + 2000, 0), 0);
			Me()->GetInteractor()->OnRead.AddWeakLambda(this, [this](const FText&, const FText& Text) { Memo.Add("read", Text.ToString().Len()); });
		},
		[this](float T)
		{
			if (T > 0.8f && !Memo.Contains("use"))
			{
				Memo.Add("use", 1);
				Tap("E");
			}
			if (T > 1.5f && !Memo.Contains("moved"))
			{
				Memo.Add("moved", 1);
				Put(FVector(0, UseY + 3000, 0), 0);
				Look(0, -35);
			}
			if (T > 2.4f && !Memo.Contains("take"))
			{
				Memo.Add("take", 1);
				Tap("E");
			}
			if (T < 3)
			{
				return false;
			}
			Check(TEXT("read"), Memo.Contains("read"), Memo.Contains("read") ? TEXT("yes") : TEXT("no"));
			const int32 Apples = Me()->GetInteractor()->Items.FindRef("apple");
			Check(TEXT("took"), Apples == 3, FString::Printf(TEXT("%d apples"), Apples));
			return true;
		} });
}

AHoamatPerson* AHoamatWalkTest::Other(const FVector& Feet, float Yaw)
{
	FActorSpawnParameters How;
	How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHoamatPerson* Out = GetWorld()->SpawnActor<AHoamatPerson>(Feet + FVector(0, 0, 92), FRotator(0, Yaw, 0), How);
	Out->GetPersonMovement()->bRunPhysicsWithNoController = true;
	Spawned.Add(Out);
	return Out;
}

void AHoamatWalkTest::AddFightCases()
{
	Cases.Add({ TEXT("fists"),
		[this]
		{
			Other(FVector(85, FightY, 0), 180);
			Put(FVector(0, FightY, 0), 0);
		},
		[this](float T)
		{
			AHoamatPerson* Him = Cast<AHoamatPerson>(Spawned.Last());
			// a player who keeps pressing and stays close
			const double Gap = FVector::Dist2D(Him->GetActorLocation(), Me()->GetActorLocation());
			Key("W", T > 0.8f && !Him->IsDown() && Gap > 85);
			const int32 Beat = FMath::FloorToInt32((T - 0.8f) / 0.45f);
			if (T > 0.8f && !Him->IsDown() && Memo.FindRef("beat") <= Beat)
			{
				Memo.Add("beat", Beat + 1);
				Tap("LeftMouseButton");
			}
			if (T > 1.05f && !Memo.Contains("shot"))
			{
				Memo.Add("shot", 1);
				Shot(TEXT("punch"), FVector(40, 300, 130));
			}
			if (Him->IsDown() && !Memo.Contains("down"))
			{
				Memo.Add("down", T);
				Memo.Add("health", Him->GetHealth()->Get());
				Shot(TEXT("knocked"), FVector(60, 330, 130), FVector(80, 0, 40));
			}
			if (!Memo.Contains("down") || Him->GetPersonState() != EHoamatPersonState::OnFoot)
			{
				return false;
			}
			Check(TEXT("falls and stands up"), true, FString::Printf(TEXT("down after %.1f s with health %.0f"), Memo["down"] - 0.8, Memo["health"]));
			return true;
		}, 25 });
	Cases.Add({ TEXT("knocked out"),
		[this]
		{
			Other(FVector(300, FightY, 0), 180);
			Put(FVector(0, FightY, 0), 0);
		},
		[this](float T)
		{
			AHoamatPerson* Him = Cast<AHoamatPerson>(Spawned.Last());
			if (T > 0.5f && !Memo.Contains("hit"))
			{
				Memo.Add("hit", T);
				Him->GetHealth()->Hurt(150, Me());
			}
			if (!Memo.Contains("hit") || Him->GetPersonState() != EHoamatPersonState::OnFoot || T < 1)
			{
				return false;
			}
			Check(TEXT("wakes up again"), T - Memo["hit"] > 7 && Him->GetHealth()->Get() > 30, FString::Printf(TEXT("after %.1f s with health %.0f"), T - Memo["hit"], Him->GetHealth()->Get()));
			return true;
		}, 25 });
	// moved 500 m while lying: by the actor with and without teleport, by the feet, and by the rescue.
	// It is somebody else who is knocked out, because for the player that ends in the hospital.
	struct FMove { const TCHAR* Name; int32 How; float Within; };
	for (const FMove& Each : { FMove{ TEXT("moved while lying"), 0, 5 }, FMove{ TEXT("moved without teleport while lying"), 3, 5 }, FMove{ TEXT("placed while lying"), 1, 0.5f }, FMove{ TEXT("rescued while lying"), 2, 0.5f } })
	{
		Cases.Add({ Each.Name,
			[this, Each]
			{
				Put(FVector(Each.How == 1 ? -24000 : -25000, GaitY, 0), 0);
				if (Each.How == 1)
				{
					Other(FVector(-25000, GaitY, 0), 0);
				}
			},
			[this, Each](float T)
			{
				AHoamatPerson& Who = Each.How == 1 ? *Cast<AHoamatPerson>(Spawned.Last()) : *Me();
				const bool bActor = Each.How == 0 || Each.How == 3;
				if (T < 1)
				{
					return false;
				}
				if (!Memo.Contains("hit"))
				{
					Memo.Add("hit", T);
					Each.How == 1 ? Who.GetHealth()->Hurt(150, nullptr) : Who.FallOver(FVector(0, 120, 60), nullptr);
				}
				if (T < Memo["hit"] + (bActor ? 1.2f : 0.8f))
				{
					return false;
				}
				if (!Memo.Contains("moved"))
				{
					Memo.Add("moved", T);
					Memo.Add("lay", Who.GetPersonState() == EHoamatPersonState::Down);
					if (bActor)
					{
						Who.SetActorLocation(Who.GetActorLocation() + FVector(50000, 0, 0), false, nullptr, Each.How == 0 ? ETeleportType::TeleportPhysics : ETeleportType::None);
					}
					else if (Each.How == 1)
					{
						Who.PlaceFeet(FVector(25000, GaitY, 0), 0);
					}
					else
					{
						// as if the ground below had gone
						Who.SetActorLocation(FVector(25000, GaitY, -4000), false, nullptr, ETeleportType::TeleportPhysics);
						Who.FellOutOfWorld(*GetDefault<UDamageType>());
					}
				}
				// getting up takes its time, the others stand at once
				if (T < Memo["moved"] + Each.Within && (!bActor || Who.GetPersonState() != EHoamatPersonState::OnFoot))
				{
					return false;
				}
				const FVector At = Who.GetBodyLocation();
				const FVector Bone = Who.GetMesh()->GetBoneLocation(TEXT("pelvis"));
				const double Wanted = Each.How == 2 ? -25000 : 25000;
				Check(TEXT("lay before"), Memo["lay"] > 0, Memo["lay"] > 0 ? TEXT("yes") : TEXT("no"));
				Check(TEXT("stands there"), Who.GetPersonState() == EHoamatPersonState::OnFoot && Who.GetPersonMovement()->IsMovingOnGround() && FMath::Abs(At.X - Wanted) < 300 && FMath::Abs(At.Z) < 6,
					FString::Printf(TEXT("%.1f s later at %s, state %d"), T - Memo["moved"], *At.ToCompactString(), int32(Who.GetPersonState())));
				Check(TEXT("body is there as well"), FVector::Dist(Bone, At) < 130 && Bone.Z > 60, FString::Printf(TEXT("hips at %s"), *Bone.ToCompactString()));
				Check(TEXT("is awake"), !Who.GetHealth()->IsOut(), FString::Printf(TEXT("health %.0f"), Who.GetHealth()->Get()));
				Who.GetHealth()->Set(100);
				return true;
			} });
	}
	Cases.Add({ TEXT("protected"),
		[this]
		{
			AHoamatPerson* Child = Other(FVector(85, FightY, 0), 180);
			Child->GetHealth()->bProtected = true;
			Put(FVector(0, FightY, 0), 0);
		},
		[this](float T)
		{
			AHoamatPerson* Child = Cast<AHoamatPerson>(Spawned.Last());
			const int32 Beat = FMath::FloorToInt32((T - 0.8f) / 0.5f);
			if (T > 0.8f && Memo.FindRef("beat") <= Beat)
			{
				Memo.Add("beat", Beat + 1);
				Tap(Beat % 2 ? "RightMouseButton" : "LeftMouseButton");
				Child->GetHealth()->Hurt(50, Me());
				Child->FallOver(FVector(500, 0, 0), Me());
			}
			if (T < 4)
			{
				return false;
			}
			const double Way = FMath::Abs(Child->GetActorLocation().X - 85);
			Check(TEXT("nothing happens"), Child->GetHealth()->Get() == 100 && Way < 3 && Child->GetPersonState() == EHoamatPersonState::OnFoot, FString::Printf(TEXT("health %.0f, moved %.1f cm"), Child->GetHealth()->Get(), Way));
			return true;
		} });
	Cases.Add({ TEXT("protected and car"),
		[this]
		{
			AHoamatPerson* Child = Other(FVector(0, FightY + 1500, 0), 90);
			Child->GetHealth()->bProtected = true;
			Vehicle(TEXT("Golf"), FVector(-3000, FightY + 1500, 0), 0);
			Put(FVector(0, FightY + 700, 0), 90);
		},
		[this](float T)
		{
			AHoamatVehicle* Golf = Cast<AHoamatVehicle>(Spawned.Last());
			AHoamatPerson* Child = Cast<AHoamatPerson>(Spawned[0]);
			UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Golf->GetRootComponent());
			if (T > 0.5f)
			{
				Root->SetPhysicsLinearVelocity(FVector(1000, 0, Root->GetPhysicsLinearVelocity().Z));
			}
			Memo.Add("fell", Memo.FindRef("fell") + (Child->GetPersonState() != EHoamatPersonState::OnFoot));
			// how deep the body gets into the car
			FVector Near;
			const float Gap = Root->GetClosestPointOnCollision(Child->GetActorLocation(), Near);
			Memo.Add("gap", FMath::Min(Memo.Contains("gap") ? Memo["gap"] : 1000.0, double(Gap)));
			if (Golf->GetActorLocation().X < 800)
			{
				return false;
			}
			Check(TEXT("gets out of the way"), Memo["fell"] == 0 && Memo["gap"] > 40 && Child->GetHealth()->Get() == 100, FString::Printf(TEXT("nearest %.0f cm from the middle of the body"), Memo["gap"]));
			return true;
		}, 30 });
	Cases.Add({ TEXT("carry and throw"),
		[this]
		{
			Other(FVector(380, FightY, 0), 180);
			Box(TEXT("SM_RoadCrate"), FVector(75, FightY, 16), FVector(40, 50, 30), FRotator::ZeroRotator, 8, FLinearColor(0.5f, 0.32f, 0.14f));
			Put(FVector(0, FightY, 0), 0);
		},
		[this](float T)
		{
			AHoamatPerson* Him = Cast<AHoamatPerson>(Spawned[0]);
			UPrimitiveComponent* Crate = Spawned[1]->FindComponentByClass<UStaticMeshComponent>();
			if (T > 0.8f && !Memo.Contains("up"))
			{
				Memo.Add("up", 1);
				Tap("E");
			}
			if (T > 1.15f && !Memo.Contains("shot"))
			{
				Memo.Add("shot", 1);
				Shot(TEXT("carry_low"), FVector(60, 280, 110));
			}
			if (T > 2 && !Memo.Contains("held"))
			{
				Memo.Add("held", Me()->GetHands()->GetCarried() == Crate ? Crate->Bounds.Origin.Z : -1);
				Shot(TEXT("carry"), FVector(90, 280, 130));
			}
			if (T > 2.3f && !Memo.Contains("e2"))
			{
				Memo.Add("e2", 1);
				Tap("E");
			}
			if (T > 3 && !Memo.Contains("down"))
			{
				Memo.Add("down", Me()->GetHands()->GetCarried() ? -1 : Crate->Bounds.Origin.Z);
				Tap("E");
			}
			Key("LeftMouseButton", T > 4.2f && T < 5.2f);
			if (T > 4 && T < 5)
			{
				Look(0, -8);
			}
			if (Him->IsDown() || Him->GetHealth()->Get() < 100)
			{
				Memo.Add("hit", Him->GetHealth()->Get());
			}
			if (Crate->Bounds.Origin.X > 330 && !Memo.Contains("past"))
			{
				Memo.Add("past", 1);
				Log(FString::Printf(TEXT("      crate at %s, %.0f cm/s, person at %s"), *Crate->Bounds.Origin.ToCompactString(), Crate->GetPhysicsLinearVelocity().Size(), *Him->GetActorLocation().ToCompactString()));
			}
			if (T < 7.5f)
			{
				return false;
			}
			Check(TEXT("lifts it"), Memo["held"] > 90, FString::Printf(TEXT("at %.0f cm"), Memo["held"]));
			Check(TEXT("puts it down"), Memo["down"] > 0 && Memo["down"] < 25, FString::Printf(TEXT("at %.0f cm"), Memo["down"]));
			Check(TEXT("throws it at somebody"), Memo.Contains("hit"), Memo.Contains("hit") ? FString::Printf(TEXT("health %.0f"), Memo["hit"]) : FString::Printf(TEXT("missed, lies at x %.0f"), Crate->Bounds.Origin.X));
			return true;
		}, 20 });
	for (const bool bChild : { false, true })
	{
		Cases.Add({ bChild ? TEXT("car with a child") : TEXT("take a car"),
			[this, bChild]
			{
				AHoamatVehicle* Car = Vehicle(TEXT("Golf"), FVector(0, FightY + 3000, 0), 0);
				AHoamatPerson* Driver = Other(FVector(0, FightY + 3500, 0), 0);
				Driver->GetRider()->SitIn(UHoamatRide::Of(Car));
				if (bChild)
				{
					AHoamatPerson* Child = Other(FVector(0, FightY + 3700, 0), 0);
					Child->GetHealth()->bProtected = true;
					Child->GetRider()->SitIn(UHoamatRide::Of(Car), TEXT("passenger"));
				}
				Put(FVector(0, FightY + 3000 - 300, 0), 90);
			},
			[this, bChild](float T)
			{
				AHoamatVehicle* Car = Cast<AHoamatVehicle>(Spawned[0]);
				AHoamatPerson* Driver = Cast<AHoamatPerson>(Spawned[1]);
				if (T > 0.8f && !Memo.Contains("enter"))
				{
					Memo.Add("enter", T);
					Tap("F");
				}
				if (Driver->IsDown() && !Memo.Contains("out"))
				{
					Memo.Add("out", T);
					Shot(TEXT("carjack"), FVector(150, -350, 160), FVector(0, 0, 80));
				}
				if (T < 9)
				{
					return false;
				}
				if (bChild)
				{
					Check(TEXT("is refused"), Keys()->GetPawn() == Me() && !Memo.Contains("out") && UHoamatRide::Of(Car)->GetDriver() == Driver, TEXT("driver stays"));
					return true;
				}
				Check(TEXT("driver is pulled out"), Memo.Contains("out") && FMath::Abs(Driver->GetBodyLocation().Z) < 12, FString::Printf(TEXT("after %.1f s, at %s"), Memo.FindRef("out") - 0.8, *Driver->GetBodyLocation().ToCompactString()));
				Check(TEXT("player drives"), Keys()->GetPawn() == Car, FString::FromInt(int32(Me()->GetRider()->GetRiding())));
				return true;
			}, 25 });
	}
}

void AHoamatWalkTest::AddOtherCases()
{
	Cases.Add({ TEXT("camera"),
		[this]
		{
			Put(FVector(0, GaitY, 0), 0);
			Look(20, -10);
		},
		[this](float T)
		{
			const FVector Eye = Keys()->PlayerCameraManager->GetCameraLocation();
			const double Gap = FVector::Dist(Eye, Me()->GetHeadLocation());
			if (T > 1 && !Memo.Contains("third"))
			{
				Memo.Add("third", Gap);
				Shot(TEXT("camera_right"), FVector::ZeroVector);
				Tap("Q");
			}
			if (T > 2 && !Memo.Contains("left"))
			{
				Memo.Add("left", Gap);
				Shot(TEXT("camera_left"), FVector::ZeroVector);
				Tap("C");
			}
			if (T > 3 && !Memo.Contains("first"))
			{
				Memo.Add("first", Gap);
				Look(20, -45);
				Shot(TEXT("camera_first"), FVector::ZeroVector);
			}
			if (T > 4 && !Memo.Contains("back"))
			{
				Memo.Add("back", 1);
				Tap("C");
				Tap("Q");
				Put(FVector(260, WallY + 1500, 0), 180);
				Look(180, 0);
			}
			if (T < 5.2f)
			{
				return false;
			}
			Check(TEXT("over the shoulder"), Memo["third"] > 180 && Memo["third"] < 340, FString::Printf(TEXT("%.0f cm, left %.0f cm"), Memo["third"], Memo["left"]));
			Check(TEXT("from the eyes"), Memo["first"] < 30, FString::Printf(TEXT("%.0f cm"), Memo["first"]));
			Check(TEXT("not inside the wall behind"), Eye.X < 300, FString::Printf(TEXT("camera x %.0f, wall from 300"), Eye.X));
			return true;
		} });
	Cases.Add({ TEXT("save and load"),
		[this]
		{
			Put(FVector(100, GaitY + 200, 0), 45);
			Me()->GetInteractor()->Items.Add("key", 2);
			Tap("LeftControl");
		},
		[this](float T)
		{
			if (T < 1)
			{
				return false;
			}
			const TArray<uint8> Data = Controls()->GetSaveData();
			Me()->GetInteractor()->Items.Reset();
			Put(FVector(-900, GaitY, 0), 0);
			const bool bDone = Controls()->SetSaveData(Data);
			const FVector At = Me()->GetBodyLocation();
			Check(TEXT("same place, items and posture"), bDone && FVector::Dist2D(At, FVector(100, GaitY + 200, 0)) < 3 && Me()->GetInteractor()->Items.FindRef("key") == 2, FString::Printf(TEXT("%d bytes, at %s"), Data.Num(), *At.ToCompactString()));
			Check(TEXT("bad data refused"), !Controls()->SetSaveData({}), TEXT("empty block"));
			return true;
		} });
	Cases.Add({ TEXT("other body"),
		[this]
		{
			Vehicle(TEXT("Golf"), FVector(-3000, CrowdY - 900, 0), 0);
			Put(FVector(-3000, CrowdY - 1500, 0), 0);
			AHoamatWalkTestBody* Body = GetWorld()->SpawnActor<AHoamatWalkTestBody>();
			Spawned.Add(Body);
			Me()->SetBody(Body);
		},
		[this](float T)
		{
			AHoamatWalkTestBody& Body = *CastChecked<AHoamatWalkTestBody>(Me()->GetBody());
			const FHoamatPersonMotion& Now = Body.Last;
			const auto Once = [this](const TCHAR* Name) { const bool bNew = !Memo.Contains(Name); Memo.Add(Name, 1); return bNew; };
			Key("W", T > 0.5f && T < 3.4f);
			if (T > 2 && T < 3)
			{
				const double Foot = Body.Mesh->GetBoneLocation(TEXT("foot_l")).Z;
				Memo.Add("low", FMath::Min(Memo.Contains("low") ? Memo["low"] : 1000, Foot));
				Memo.Add("high", FMath::Max(Memo.FindRef("high"), Foot));
				Memo.Add("speed", Now.Speed);
			}
			if (T > 2.5f && Once(TEXT("picture")))
			{
				Shot(TEXT("body_jog"), FVector(60, 330, 110));
			}
			if (T > 3 && Once(TEXT("jump")))
			{
				Tap("SpaceBar");
			}
			if (Now.bInAir)
			{
				Memo.Add("air", FMath::Max(Memo.FindRef("air"), double(Now.RiseSpeed)));
			}
			if (T > 4.5f && Once(TEXT("down")))
			{
				Tap("LeftControl");
			}
			if (T > 5.2f && Once(TEXT("bench")))
			{
				Memo.Add("crouched", Now.bCrouched);
				Tap("LeftControl");
			}
			if (T > 5.8f && Once(TEXT("sit")))
			{
				Me()->GetInteractor()->SitOn(Thing("benchSeat", Me()->GetBodyLocation() + FVector(120, 0, 45), 180));
			}
			if (T > 8 && Once(TEXT("stand")))
			{
				Check(TEXT("told about the bench"), Now.Sits == "sitBench" && Now.State == EHoamatPersonState::Held, Now.Sits.ToString());
				Shot(TEXT("body_bench"), FVector(260, 200, 110), FVector(0, 0, 70));
				Me()->GetInteractor()->StandUp();
			}
			if (T > 10.5f && Once(TEXT("car")))
			{
				Me()->GetRider()->SitIn(UHoamatRide::Of(Spawned[0]));
			}
			if (T > 11.3f && Once(TEXT("out")))
			{
				Check(TEXT("told about the car"), Now.Sits == "sitCar" && Now.bDrives && Now.RideProgress == 1, FString::Printf(TEXT("%s, progress %.1f"), *Now.Sits.ToString(), Now.RideProgress));
				Me()->GetRider()->Leave();
			}
			if (T < 14)
			{
				return false;
			}
			Check(TEXT("told about walking"), FMath::Abs(Memo["speed"] - 330) < 15 && FMath::Abs(Now.Direction) < 5, FString::Printf(TEXT("%.0f cm/s, %d frames"), Memo["speed"], Body.Calls));
			Check(TEXT("told about jump and crouch"), Memo.FindRef("air") > 100 && Memo.FindRef("crouched") > 0, FString::Printf(TEXT("rises with %.0f cm/s"), Memo.FindRef("air")));
			Check(TEXT("takes over the pose"), Memo["high"] - Memo["low"] > 8 && Me()->GetMesh()->bHiddenInGame, FString::Printf(TEXT("foot moves %.0f cm up and down"), Memo["high"] - Memo["low"]));
			Me()->SetBody(nullptr);
			Check(TEXT("stand-in is back"), !Me()->GetMesh()->bHiddenInGame && !Body.GetAttachParentActor(), TEXT(""));
			return true;
		}, 20 });
	Cases.Add({ TEXT("cost"),
		[this] { Put(FVector(-3000, CrowdY, 0), 0); },
		[this](float T)
		{
			// real time between two frames; without graphics that is the work of the game
			const double Real = FPlatformTime::Seconds();
			const double Now = (Real - Memo.FindRef("real")) * 1000;
			Memo.Add("real", Real);
			if (T > 1 && T <= 3)
			{
				Memo.FindOrAdd("one") += Now;
				Memo.FindOrAdd("ones") += 1;
			}
			if (T > 3 && !Memo.Contains("crowd"))
			{
				Memo.Add("crowd", 1);
				for (int32 Number = 0; Number < 30; ++Number)
				{
					FActorSpawnParameters How;
					How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					Spawned.Add(GetWorld()->SpawnActor<AHoamatPerson>(FVector(-2000 + Number % 6 * 200, CrowdY + Number / 6 * 200, 95), FRotator::ZeroRotator, How));
				}
			}
			if (Memo.Contains("crowd"))
			{
				for (AActor* Actor : Spawned)
				{
					if (AHoamatPerson* Other = Cast<AHoamatPerson>(Actor))
					{
						Other->AddMovementInput(FVector::ForwardVector);
					}
				}
			}
			if (T > 5)
			{
				Memo.FindOrAdd("many") += Now;
				Memo.FindOrAdd("manys") += 1;
			}
			if (T < 7)
			{
				return false;
			}
			const double Each = (Memo["many"] / Memo["manys"] - Memo["one"] / Memo["ones"]) / 30;
			Check(TEXT("game thread per walking person"), Each < 0.25, FString::Printf(TEXT("%.3f ms, frame with one person %.2f ms"), Each, Memo["one"] / Memo["ones"]));
			return true;
		} });
}

void AHoamatWalkTest::AddMapCases()
{
	Cases.Add({ TEXT("map"),
		[this]
		{
			FVector Ground = FVector::ZeroVector;
			for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
			{
				Ground = It->GetActorLocation();
			}
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Ground + FVector(0, 0, 400), Ground - FVector(0, 0, 1500), ECC_Visibility))
			{
				Ground = Hit.ImpactPoint;
			}
			AHoamatVehicle* Car = Vehicle(TEXT("Golf"), Ground, 0);
			Put(Ground + FVector(0, 400, 50), 0);
			Me()->GetRider()->SitIn(UHoamatRide::Of(Car));
		},
		[this](float T)
		{
			if (T > 3 && !Memo.Contains("out"))
			{
				Memo.Add("out", 1);
				Tap("F");
			}
			if (T > 6.5f && !Memo.Contains("shot"))
			{
				Memo.Add("shot", 1);
				Check(TEXT("got out"), Keys()->GetPawn() == Me() && Me()->GetPersonState() == EHoamatPersonState::OnFoot, Me()->GetPersonMovement()->GetGround().Kind.ToString());
				Shot(TEXT("map_out"), FVector(500, -350, 220));
				Look(Me()->GetActorRotation().Yaw - 90);
				Memo.Add("x", Me()->GetActorLocation().X);
				Memo.Add("y", Me()->GetActorLocation().Y);
				Memo.Add("z", Me()->GetActorLocation().Z);
			}
			Key("W", T > 7 && T < 27);
			Key("LeftShift", T > 17 && T < 27);
			const int32 Second = FMath::FloorToInt32(T);
			if (T > 7 && Memo.FindRef("second") < Second)
			{
				Memo.Add("second", Second);
				const UHoamatPersonMovement& Movement = *Me()->GetPersonMovement();
				Log(FString::Printf(TEXT("      %2d s: %s, %.0f cm/s, slope %.2f, height %.0f%s%s"), Second, *Movement.GetGround().Kind.ToString(), Me()->GetVelocity().Size2D(), Movement.GetSlope(), Me()->GetActorLocation().Z - Memo["z"],
					Movement.IsSliding() ? TEXT(", slides") : TEXT(""), Movement.IsStoppedByWater() ? TEXT(", water") : TEXT("")));
				if (Second % 6 == 0)
				{
					Shot(FString::Printf(TEXT("map_%d"), Second), Second % 12 == 0 ? FVector::ZeroVector : FVector(150, 420, 150));
				}
			}
			if (T < 29)
			{
				return false;
			}
			const double Way = FVector::Dist2D(Me()->GetActorLocation(), FVector(Memo["x"], Memo["y"], 0));
			Check(TEXT("walked"), Way > 1500, FString::Printf(TEXT("%.0f m"), Way / 100));
			return true;
		}, 40 });
}

void AHoamatWalkTest::BeginPlay()
{
	Super::BeginPlay();
	if (!FParse::Value(FCommandLine::Get(), TEXT("WalkOut="), Folder))
	{
		Folder = FPaths::ProjectSavedDir() / TEXT("WalkTest");
	}
	FParse::Value(FCommandLine::Get(), TEXT("WalkOnly="), Only, false);
	bLook = FParse::Param(FCommandLine::Get(), TEXT("WalkLook"));
	IFileManager::Get().MakeDirectory(*Folder, true);

	if (!GetWorld()->GetMapName().Contains(TEXT("Entry")))
	{
		AddMapCases();
		return;
	}
	BuildWorld();
	AddGaitCases();
	AddGroundCases();
	AddClimbCases();
	AddReactionCases();
	AddRideCases();
	AddUseCases();
	AddFightCases();
	AddOtherCases();
	if (!Only.IsEmpty())
	{
		TArray<FString> Wanted;
		Only.ParseIntoArray(Wanted, TEXT(","));
		Cases.RemoveAll([&Wanted](const FCase& Case)
		{
			return !Wanted.ContainsByPredicate([&Case](const FString& Part) { return Case.Name.Replace(TEXT(" "), TEXT("_")).Contains(Part); });
		});
	}
}

void AHoamatWalkTest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Keys() || !Controls() || !Controls()->GetFootContext())
	{
		return;
	}
	const bool bPictures = Me() && UpdateShots();
	Time += DeltaSeconds;
	if (Current < 0)
	{
		// the first second lets shaders, meshes and the ground arrive
		if (GetWorld()->GetTimeSeconds() < (GetWorld()->GetMapName().Contains(TEXT("Entry")) ? 1.5f : 12.f))
		{
			return;
		}
	}
	else if (Cases.IsValidIndex(Current))
	{
		if (Time > Cases[Current].Limit)
		{
			Check(TEXT("finished in time"), false, FString::Printf(TEXT("stopped after %.0f s at %s, state %d, riding %d"), Time, *Me()->GetBodyLocation().ToCompactString(), int32(Me()->GetPersonState()), int32(Me()->GetRider()->GetRiding())));
		}
		else if (!Cases[Current].Step(Time))
		{
			return;
		}
		if (bPictures || !Shots.IsEmpty())
		{
			// pictures asked for at the end of a case
			Cases[Current].Step = [this](float) { return Shots.IsEmpty(); };
			Cases[Current].Limit = Time + 5;
			return;
		}
		ReleaseAll();
		if (Me())
		{
			Me()->GetRider()->LetGo();
		}
		if (Keys()->GetPawn() != Me() && Me())
		{
			Keys()->Possess(Me());
		}
		for (const TObjectPtr<AActor>& Actor : Spawned)
		{
			if (Actor)
			{
				Actor->Destroy();
			}
		}
		Spawned.Reset();
	}
	++Current;
	if (!Cases.IsValidIndex(Current))
	{
		Finish();
		return;
	}
	if (Current == 0)
	{
		// the course itself stays
		Spawned.Reset();
	}
	Memo.Reset();
	Time = 0;
	Cases[Current].Start();
}

void AHoamatWalkTest::Finish()
{
	Current = Cases.Num();
	SetActorTickEnabled(false);
	Log(FString::Printf(TEXT("WALK done: %d cases, %d failed checks"), Cases.Num(), Failures));
	FPlatformMisc::RequestExit(false);
}
