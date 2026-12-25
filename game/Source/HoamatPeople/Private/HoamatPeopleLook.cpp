#include "HoamatPeopleLook.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatPeopleSubsystem.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderTimer.h"
#include "UnrealClient.h"

namespace
{
	constexpr float M = 100;
}

AHoamatPeopleLook::AHoamatPeopleLook()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void AHoamatPeopleLook::Box(const FVector& Middle, const FVector& Size, const FLinearColor& Colour, bool bSolid)
{
	AStaticMeshActor* Actor = GetWorld()->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Middle));
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Mesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
	if (UMaterialInstanceDynamic* Paint = Mesh->CreateAndSetMaterialInstanceDynamic(0))
	{
		Paint->SetVectorParameterValue(TEXT("Color"), Colour);
	}
	Mesh->SetCollisionEnabled(bSolid ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Mesh->SetCollisionObjectType(ECC_WorldStatic);
	Actor->FinishSpawning(FTransform(FQuat::Identity, Middle, Size / 100));
}

void AHoamatPeopleLook::BeginPlay()
{
	Super::BeginPlay();
	FParse::Value(FCommandLine::Get(), TEXT("PeopleLook="), Folder);
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(this);
	const FPeopleData* Data = People ? People->GetData() : nullptr;
	if (!Data)
	{
		UE_LOG(LogHoamatPeople, Error, TEXT("HOAMAT look has no persons"));
		UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, true);
		return;
	}
	const int32 Middle = FMath::Max(0, Data->Places.IndexOfByPredicate([](const FPeoplePlace& P) { return P.Kind == TEXT("square"); }));
	Square = FVector(Data->Places[Middle].Pos, 0);

	Box(Square + FVector(0, 0, -50), FVector(3000 * M, 3000 * M, 100), FLinearColor(0.22f, 0.21f, 0.19f), true);
	for (const FPeoplePlace& Place : Data->Places)
	{
		if (Place.bIndoor && FVector2D::Distance(Place.Pos, FVector2D(Square)) < 500 * M)
		{
			Box(FVector(Place.Pos, 3 * M), FVector(8 * M, 8 * M, 6 * M), FLinearColor(0.5f, 0.45f, 0.36f), false);
		}
	}
	ADirectionalLight* Sun = GetWorld()->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-42, 25, 0));
	Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(60000);
	AActor* Air = GetWorld()->SpawnActor<AActor>();
	USkyAtmosphereComponent* Atmosphere = NewObject<USkyAtmosphereComponent>(Air);
	Air->SetRootComponent(Atmosphere);
	Atmosphere->RegisterComponent();
	ASkyLight* Sky = GetWorld()->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCapture(true);

	Camera = GetWorld()->SpawnActor<ACameraActor>();
	Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	LookFrom(Square + FVector(-17 * M, -9 * M, 5 * M), Square + FVector(0, 0, 1 * M));
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		Player->SetViewTarget(Camera);
	}
}

void AHoamatPeopleLook::LookFrom(const FVector& Eye, const FVector& Target)
{
	Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	FPeopleView View;
	View.Player = FVector(Eye.X, Eye.Y, 0);
	View.Eye = Eye;
	View.Direction = (Target - Eye).GetSafeNormal();
	View.Cosine = 0.6f;
	UHoamatPeopleSubsystem::Get(this)->TestView = View;
}

void AHoamatPeopleLook::Gallery()
{
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(this);
	IPeopleBodies* Dolls = People->GetStandInBodies();
	const FPeopleData& Data = *People->GetData();
	struct FShown
	{
		const TCHAR* Gesture;
		const TCHAR* Spot;
	};
	static const FShown All[] = { { TEXT("talk"), TEXT("chat") }, { TEXT("sit"), TEXT("sit") }, { TEXT("drink"), TEXT("stand_bar") }, { TEXT("write"), TEXT("desk") }, { TEXT("sweep"), TEXT("sweep") }, { TEXT("dig"), TEXT("garden") },
		{ TEXT("carry"), TEXT("shop") }, { TEXT("hammer"), TEXT("work_bench") }, { TEXT("pray"), TEXT("pray") }, { TEXT("phone"), TEXT("stand") }, { TEXT("umbrella"), TEXT("") }, { TEXT("drink"), TEXT("sit_table") },
		{ TEXT("pick"), TEXT("work_field") }, { TEXT("kneel"), TEXT("stand") }, { TEXT("point"), TEXT("stand") }, { TEXT("scared"), TEXT("") }, { TEXT("sit"), TEXT("") }, { TEXT("idle"), TEXT("walk") } };
	Row = Square + FVector(700 * M, 0, 0);
	int32 Next = 0;
	for (int32 i = 0; i < UE_ARRAY_COUNT(All); ++i)
	{
		// every sixth is a child
		const bool bChild = i % 6 == 5;
		while (Next < Data.Persons.Num() - 1 && (Data.Persons[Next].Look.Height < 1.5f) != bChild) { ++Next; }
		const FVector At = Row + FVector(i / 6 * 170, (i % 6 - 2.5f) * 130, 0);
		const int32 Id = 100000 + i;
		Dolls->Show(Id, Data.Persons[Next], At, 200);
		Dolls->Place(Id, At, 200, 0, false, true);
		Dolls->Seat(Id, 0);
		Dolls->Gesture(Id, All[i].Gesture, FName(), All[i].Spot);
		Next += 7;
	}
	LookFrom(Row + FVector(-620, -160, 240), Row + FVector(60, 0, 80));
}

void AHoamatPeopleLook::Picture(const TCHAR* Name)
{
	FScreenshotRequest::RequestScreenshot(Folder / Name, false, false);
}

void AHoamatPeopleLook::Tick(float Seconds)
{
	Super::Tick(Seconds);
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(this);
	FPeopleSim* Sim = People ? People->GetSim() : nullptr;
	if (!Sim)
	{
		return;
	}
	Time += FMath::Min(Seconds, 0.1f);
	const double Marks[] = { 15, 17, 20, 21, 24, 26, 28, 31, 33, 60, 61, 64, 65, 67, 68, 78, 79, 80 };
	if (Time > 34 && Time < 60)
	{
		++Frames;
		const float Ms = Sim->Stats.Milliseconds - Sim->Stats.BodiesMilliseconds;
		SumMs += Ms;
		SumDrawing += Sim->Stats.BodiesMilliseconds;
		LongestMs = FMath::Max(LongestMs, Ms);
		Slow += Ms > 1.5f;
		SumBodies += Sim->Stats.Bodies;
		Bodies = FMath::Max(Bodies, Sim->Stats.Bodies);
	}
	for (int32 i = 0; i < 2; ++i)
	{
		// with all bodies, and with nobody
		if (Time > (i == 0 ? 34 : 70) && Time < (i == 0 ? 60 : 78))
		{
			++Timed[i];
			GameMs[i] += FPlatformTime::ToMilliseconds(GGameThreadTime);
			RenderMs[i] += FPlatformTime::ToMilliseconds(GRenderThreadTime);
			FrameMs[i] += FApp::GetDeltaTime() * 1000;
		}
	}
	if (Step >= UE_ARRAY_COUNT(Marks) || Time < Marks[Step])
	{
		return;
	}
	auto Nearest = [&](const FVector& To)
	{
		int32 Best = INDEX_NONE;
		for (int32 i = 0; i < People->GetData()->Persons.Num(); ++i)
		{
			const int32 Place = Sim->PlaceOf(i);
			if (Sim->HasBody(i) && Sim->CanBeHurt(i) && Place >= 0 && !People->GetData()->Places[Place].bIndoor
				&& (Best < 0 || FVector::Dist(Sim->PositionOf(i), To) < FVector::Dist(Sim->PositionOf(Best), To)))
			{
				Best = i;
			}
		}
		return Best;
	};
	switch (Step++)
	{
	case 0:
		Picture(TEXT("1-square.png"));
		break;
	case 1:
		if (const int32 Person = Nearest(Square); Person >= 0)
		{
			// in front of somebody, eye to eye
			const FVector At = Sim->PositionOf(Person);
			const FVector Side = (At - Square).GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : (At - Square).GetSafeNormal2D();
			LookFrom(At + Side * 2.2f * M + FVector(0, 0, 165), At + FVector(0, 0, 145));
		}
		break;
	case 2:
		if (const int32 Person = Sim->FindPartner(People->TestView->Player, People->TestView->Direction); Person >= 0)
		{
			Sim->StartTalk(Person);
			UE_LOG(LogHoamatPeople, Display, TEXT("HOAMAT talk with %s: %s (%d answers)"), *People->GetTalk().Name.ToString(), *People->GetTalk().Text.ToString(), People->GetTalk().Answers.Num());
		}
		break;
	case 3:
		Picture(TEXT("2-talk.png"));
		break;
	case 4:
		Sim->EndTalk();
		LookFrom(Square + FVector(-17 * M, -9 * M, 5 * M), Square + FVector(0, 0, 1 * M));
		break;
	case 5:
		if (const int32 Person = Nearest(Square); Person >= 0)
		{
			Sim->Hit(Person, FVector(700, 200, 0), true, false);
		}
		break;
	case 6:
		Picture(TEXT("3-assault.png"));
		break;
	case 7:
		People->ReportDanger(Square, 60);
		break;
	case 8:
		Picture(TEXT("4-panic.png"));
		break;
	case 9:
		UE_LOG(LogHoamatPeople, Display, TEXT("HOAMAT in the game: %d frames, simulation %.3f ms on average, longest %.3f ms, %d frames above 1.5 ms; stand-in figures %.3f ms; %.1f bodies on average, up to %d, %d appeared, %d seen appearing"),
			Frames, SumMs / FMath::Max(1, Frames), LongestMs, Slow, SumDrawing / FMath::Max(1, Frames), SumBodies / FMath::Max(1, Frames), Bodies, Sim->Stats.Appeared, Sim->Stats.SeenPops);
		break;
	case 10:
		Gallery();
		break;
	case 11:
		Picture(TEXT("5-poses.png"));
		break;
	case 12:
		LookFrom(Row + FVector(-420, -420, 170), Row + FVector(0, -260, 90));
		break;
	case 13:
		Picture(TEXT("6-near.png"));
		break;
	case 14:
		// away from everybody
		LookFrom(Row + FVector(90000, 90000, 300), Row + FVector(99000, 99000, 0));
		break;
	case 15:
		UE_LOG(LogHoamatPeople, Display, TEXT("HOAMAT frame with %.0f bodies: game %.2f ms, render %.2f ms, whole %.2f ms; with nobody: game %.2f ms, render %.2f ms, whole %.2f ms"), SumBodies / FMath::Max(1, Frames),
			GameMs[0] / FMath::Max(1, Timed[0]), RenderMs[0] / FMath::Max(1, Timed[0]), FrameMs[0] / FMath::Max(1, Timed[0]),
			GameMs[1] / FMath::Max(1, Timed[1]), RenderMs[1] / FMath::Max(1, Timed[1]), FrameMs[1] / FMath::Max(1, Timed[1]));
		break;
	default:
		UE_LOG(LogHoamatPeople, Display, TEXT("HOAMAT look done"));
		UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, true);
	}
}
