#include "HoamatRescueView.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatRescueSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr double Cm = 100;
	constexpr int32 Most[] = { 160, 900, 160, 420 };
	const FLinearColor Skin(0.55f, 0.36f, 0.26f), Boot(0.02f, 0.02f, 0.02f), Stripe(0.75f, 0.78f, 0.35f), Steel(0.5f, 0.5f, 0.5f);

	struct FDress
	{
		FLinearColor Jacket, Trousers, Hat;
	};

	FDress DressOf(ERescueRole Role)
	{
		switch (Role)
		{
		case ERescueRole::Medic: return { FLinearColor(0.62f, 0.12f, 0.02f), FLinearColor(0.5f, 0.1f, 0.02f), FLinearColor(0.06f, 0.04f, 0.03f) };
		case ERescueRole::Officer: return { FLinearColor(0.02f, 0.03f, 0.08f), FLinearColor(0.03f, 0.04f, 0.09f), FLinearColor(0.7f, 0.7f, 0.72f) };
		case ERescueRole::Leader: return { FLinearColor(0.02f, 0.025f, 0.05f), FLinearColor(0.02f, 0.025f, 0.05f), FLinearColor(0.6f, 0.03f, 0.02f) };
		default: return { FLinearColor(0.02f, 0.025f, 0.05f), FLinearColor(0.02f, 0.025f, 0.05f), FLinearColor(0.72f, 0.7f, 0.55f) };
		}
	}
}

AHoamatRescueView::AHoamatRescueView()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AHoamatRescueView::Init(UHoamatRescueSubsystem& InRescue)
{
	Rescue = &InRescue;
	Dice.Initialize(11);
	Water.SetNum(Most[Drops]);
	const TCHAR* Shapes[] = { TEXT("Cube"), TEXT("Cylinder"), TEXT("Sphere"), TEXT("Plane") };
	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(this);
		One->SetupAttachment(RootComponent);
		One->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shapes[Layer], Shapes[Layer])));
		const TCHAR* Name = Layer == Drops ? TEXT("M_BreakDust") : TEXT("M_BreakSolid");
		const FString Path = FString::Printf(TEXT("/Game/Hoamat/Destruction/Materials/%s"), Name);
		if (FPackageName::DoesPackageExist(Path))
		{
			One->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, *(Path + TEXT(".") + Name)));
		}
		One->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		One->SetCanEverAffectNavigation(false);
		One->SetCastShadow(Layer != Drops);
		One->SetNumCustomDataFloats(4);
		One->RegisterComponent();
		TArray<FTransform> Hidden;
		Hidden.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Most[Layer]);
		One->AddInstances(Hidden, false, true, false);
		Meshes.Add(One);
	}
}

void AHoamatRescueView::Draw(int32 Layer, const FTransform& Transform, const FLinearColor& Colour)
{
	if (Places[Layer].Num() < Most[Layer])
	{
		Places[Layer].Add(Transform);
		Colours[Layer].Add(Colour);
	}
}

void AHoamatRescueView::Limb(const FVector& From, const FVector& To, float Thick, const FLinearColor& Colour)
{
	const FVector Way = To - From;
	Draw(Tube, FTransform(FQuat::FindBetweenVectors(FVector::UpVector, Way), (From + To) / 2, FVector(Thick / Cm, Thick / Cm, Way.Size() / Cm)), Colour);
}

void AHoamatRescueView::DrawPerson(const FRescuePerson& Person, int32 Seed)
{
	const FDress Dress = DressOf(Person.Role);
	const bool bKneels = Person.Act == ERescueAct::Work && Person.Role == ERescueRole::Medic;
	const bool bRuns = Person.Act == ERescueAct::Run || Person.Act == ERescueAct::Dodge;
	const bool bWalks = bRuns || Person.Act == ERescueAct::Walk || Person.Act == ERescueAct::Carry;
	const float Phase = Time * (bRuns ? 10.5f : 6.5f) + Seed;
	const float Swing = bWalks ? FMath::Sin(Phase) * (bRuns ? 0.75f : 0.42f) : 0;
	const FTransform Body(FRotator(0, Person.Yaw, 0), Person.At * Cm + FVector(0, 0, bWalks ? 2 * FMath::Abs(FMath::Cos(Phase)) : 0));
	const auto P = [&](double X, double Y, double Z) { return Body.TransformPosition(FVector(X, Y, Z)); };
	const double Hip = bKneels ? 48 : 90;
	const double Lean = bRuns ? 12 : Person.Act == ERescueAct::Spray ? 10 : bKneels ? 14 : 2;
	for (const int32 Side : { -1, 1 })
	{
		const double Step = Swing * Side;
		FVector Knee = P(22 * Step + 4, 10 * Side, 48), Foot = P(44 * Step - (Step < 0 ? 12 : 0), 10 * Side, Step < 0 ? 14 : 5);
		if (bKneels)
		{
			Knee = Side > 0 ? P(30, 11, 46) : P(12, -11, 6);
			Foot = Side > 0 ? P(26, 11, 5) : P(-32, -11, 6);
		}
		else if (Person.Act == ERescueAct::Spray)
		{
			Knee = P(Side > 0 ? 22 : -10, 12 * Side, 47);
			Foot = P(Side > 0 ? 30 : -30, 14 * Side, 5);
		}
		Limb(P(0, 9 * Side, Hip), Knee, 15, Dress.Trousers);
		Limb(Knee, Foot, 12, Dress.Trousers);
		Draw(Box, FTransform(Body.GetRotation(), Foot + Body.TransformVector(FVector(6, 0, 0)), FVector(0.27, 0.1, 0.09)), Boot);

		// arms: hold the hose or the stretcher, work, or swing
		const FVector Shoulder = P(Lean, 21 * Side, Hip + 52);
		FVector Elbow = P(Lean - 24 * Step, 25 * Side, Hip + 26), Hand = P(Lean - 34 * Step + (bRuns ? 22 : 8), 23 * Side, Hip + (bRuns ? 24 : 2));
		if (Person.Act == ERescueAct::Spray)
		{
			Elbow = P(Side > 0 ? 8 : 26, 22 * Side, Hip + 26);
			Hand = P(Side > 0 ? 30 : 52, 6 * Side, Hip + 30);
		}
		else if (Person.Act == ERescueAct::Carry)
		{
			Elbow = P(2, 26 * Side, Hip + 24);
			Hand = P(6, 26 * Side, Hip - 6);
		}
		else if (Person.Act == ERescueAct::Work)
		{
			const double Busy = 6 * FMath::Sin(Time * 4 + Side + Seed);
			Elbow = P(Lean + 16, 22 * Side, Hip + 28);
			Hand = P(Lean + 42 + Busy, 12 * Side, Hip + (bKneels ? -14 : 20) + Busy);
		}
		Limb(Shoulder, Elbow, 11, Dress.Jacket);
		Limb(Elbow, Hand, 9, Dress.Jacket);
		Draw(Ball, FTransform(FQuat::Identity, Hand, FVector(0.1)), Skin);
	}
	const FQuat Tilt = Body.GetRotation() * FQuat(FVector::RightVector, FMath::DegreesToRadians(Lean * 0.9));
	Draw(Tube, FTransform(Tilt, P(Lean / 2, 0, Hip + 28), FVector(0.27, 0.4, 0.62)), Dress.Jacket);
	if (Person.Role != ERescueRole::Officer)
	{
		Draw(Tube, FTransform(Tilt, P(Lean / 2 - 1, 0, Hip + 14), FVector(0.285, 0.415, 0.05)), Stripe);
		Draw(Tube, FTransform(Tilt, P(Lean / 2 + 1, 0, Hip + 36), FVector(0.285, 0.415, 0.05)), Stripe);
	}
	const FVector Head = P(Lean * 1.35, 0, Hip + 73);
	Limb(P(Lean, 0, Hip + 56), Head, 11, Skin);
	Draw(Ball, FTransform(Tilt, Head, FVector(0.2, 0.17, 0.25)), Skin);
	const bool bHelmet = Person.Role != ERescueRole::Medic && Person.Role != ERescueRole::Officer;
	Draw(Ball, FTransform(Tilt, Head + FVector(0, 0, bHelmet ? 5 : 6), bHelmet ? FVector(0.29, 0.25, 0.22) : FVector(0.225, 0.2, 0.19)), Dress.Hat);
	if (bHelmet)
	{
		Draw(Tube, FTransform(Tilt, Head + FVector(0, 0, 3), FVector(0.34, 0.29, 0.02)), Dress.Hat);
	}
	else if (Person.Role == ERescueRole::Officer)
	{
		// peak of the cap
		Draw(Box, FTransform(Tilt, Head + Body.TransformVector(FVector(12, 0, 5)), FVector(0.1, 0.15, 0.015)), FLinearColor(0.02f, 0.02f, 0.03f));
	}
}

void AHoamatRescueView::Spray(const FVector& From, const FVector& To, float PerSecond, float DeltaSeconds)
{
	Owed = FMath::Min(Owed + PerSecond * DeltaSeconds, 30.f);
	const FVector Way = To - From;
	const float Flight = FMath::Clamp(float(Way.Size2D() / 1700), 0.25f, 1.6f);
	for (; Owed >= 1; Owed -= 1)
	{
		FDrop& One = Water[NextDrop];
		NextDrop = (NextDrop + 1) % Water.Num();
		const FVector Wild(Dice.FRandRange(-60, 60), Dice.FRandRange(-60, 60), Dice.FRandRange(-60, 60));
		One.Speed = Way / Flight + FVector(0, 0, 0.5 * 981 * Flight) + Wild;
		// spread over the frame, else it comes in clouds
		One.Age = 0.001f + Dice.FRand() * DeltaSeconds;
		One.Life = Flight + Dice.FRandRange(0.1f, 0.45f);
		One.At = From + One.Speed * One.Age;
	}
}

void AHoamatRescueView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Rescue)
	{
		return;
	}
	Rescue->Tick(DeltaSeconds);
	Time += DeltaSeconds;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		Places[Layer].Reset();
		Colours[Layer].Reset();
	}

	for (const FRescueUnit& Unit : Rescue->GetCore().GetUnits())
	{
		for (int32 i = 0; i < Unit.Crew.Num(); ++i)
		{
			const FRescuePerson& Person = Unit.Crew[i];
			if (Person.bInside || FVector::Dist(Person.At * Cm, Eye) > 25000)
			{
				continue;
			}
			if (bFigures)
			{
				DrawPerson(Person, Unit.Id * 7 + i * 3);
			}
			const FVector Ahead = FRotator(0, Person.Yaw, 0).Vector();
			const FVector Hands = Person.At * Cm + Ahead * 45 + FVector(0, 0, 120);
			if (Person.Role == ERescueRole::Nozzle && Unit.Hose.Num() > 0)
			{
				FVector Before = Unit.Hose[0] * Cm + FVector(0, 0, 60);
				for (int32 k = 0; k <= Unit.Hose.Num(); ++k)
				{
					const bool bLast = k == Unit.Hose.Num();
					// it does not lie as if it were drawn with a ruler
					const double Off = bLast ? 0 : 28 * FMath::Sin(k * 1.9 + Unit.Id);
					const FVector Next = bLast ? Person.At * Cm - Ahead * 40 + FVector(0, 0, 6) : Unit.Hose[k] * Cm + FVector(Off, -Off, 5);
					Limb(Before, Next, 6, FLinearColor(0.62f, 0.56f, 0.42f));
					Before = Next;
				}
				Limb(Before, Hands - Ahead * 40, 6, FLinearColor(0.62f, 0.56f, 0.42f));
				Limb(Hands - Ahead * 40, Hands + Ahead * 25, 6, Steel);
				if (Person.Act == ERescueAct::Spray)
				{
					Spray(Hands + Ahead * 25, Person.Aim * Cm, 110, DeltaSeconds);
				}
			}
		}
		if (Unit.bLine)
		{
			Limb(Unit.HydrantAt * Cm + FVector(0, 0, 40), Unit.Seen.At * Cm + FVector(0, 0, 40), 8, FLinearColor(0.5f, 0.08f, 0.04f));
		}
		if (Unit.bMonitor)
		{
			// the roof of the Unimog: 0.1 m in front of the middle, 2.7 m up
			Spray(Unit.Seen.At * Cm + FRotator(0, Unit.Seen.Yaw, 0).RotateVector(FVector(10, 0, 275)), Unit.MonitorAim * Cm, 150, DeltaSeconds);
		}
		if (Unit.bStretcher)
		{
			const FQuat Turn = FRotator(0, Unit.StretcherYaw, 0).Quaternion();
			const FVector At = Unit.Stretcher * Cm + FVector(0, 0, Unit.Care >= 2 ? 84 : 18);
			Draw(Box, FTransform(Turn, At, FVector(1.9, 0.5, 0.05)), FLinearColor(0.65f, 0.3f, 0.02f));
			for (const int32 Side : { -1, 1 })
			{
				const FVector Off = Turn.RotateVector(FVector(0, 26 * Side, 0)), Half = Turn.RotateVector(FVector(118, 0, 0));
				Limb(At + Off - Half, At + Off + Half, 4, Steel);
			}
			if (Unit.bOnIt)
			{
				Draw(Ball, FTransform(Turn, At + FVector(0, 0, 12), FVector(1.7, 0.46, 0.26)), FLinearColor(0.55f, 0.55f, 0.6f));
			}
		}
	}

	for (FDrop& One : Water)
	{
		if (One.Age <= 0)
		{
			continue;
		}
		One.Age += DeltaSeconds;
		if (One.Age > One.Life)
		{
			One.Age = 0;
			continue;
		}
		One.Speed.Z -= 981 * DeltaSeconds;
		One.At += One.Speed * DeltaSeconds;
		const float T = One.Age / One.Life;
		// long drops along their way, turned to the eye
		const FVector To = (Eye - One.At).GetSafeNormal(), Along = One.Speed.GetSafeNormal();
		const FMatrix Turn = FRotationMatrix::MakeFromZX(To, Along);
		Draw(Drops, FTransform(Turn.ToQuat(), One.At, FVector(1.5 - 0.6 * T, 0.14 + 0.6 * T, 1)), FLinearColor(0.75f, 0.8f, 0.85f, 0.75f * (1 - T * 0.7f)));
	}

	for (int32 Layer = 0; Layer < NumLayers; ++Layer)
	{
		UInstancedStaticMeshComponent* Mesh = Meshes[Layer];
		const int32 Num = Places[Layer].Num();
		const int32 Changed = FMath::Max(Num, Shown[Layer]);
		if (Changed == 0)
		{
			continue;
		}
		for (int32 i = Num; i < Changed; ++i)
		{
			Places[Layer].Add(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector));
		}
		for (int32 i = 0; i < Num; ++i)
		{
			const FLinearColor& C = Colours[Layer][i];
			const float Values[] = { C.R, C.G, C.B, Layer == Drops ? C.A : 0 };
			Mesh->SetCustomData(i, MakeArrayView(Values, 4), false);
		}
		Mesh->BatchUpdateInstancesTransforms(0, Places[Layer], true, true, true);
		Shown[Layer] = Num;
	}
}
