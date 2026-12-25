#include "HoamatAnimalsLook.h"

#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "DynamicRHI.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatAnimalModel.h"
#include "HoamatAnimalsSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace
{
	struct FShot
	{
		const TCHAR* Name;
		/** Id of a herd, or a species: then its first herd */
		const TCHAR* Of;
		float Hour;
		/** Metres away */
		float Far;
		/** 1: a bang before the picture */
		bool bBang;
		/** 1, 2: five motions each, in front with a skeleton, behind the far version; 3: one of each breed */
		int32 Parade = 0;
		float Fov = 90;
		/** Height of the camera, share of the distance */
		float High = 0.35f;
		/** After the picture: frame time with the models, with stand-ins and without animals */
		bool bCompare = false;
		/** A person walks (1) or runs (2) through the herd */
		int32 Walk = 0;
	};
	const FShot Shots[] = {
		{ TEXT("cows"), TEXT("cow"), 11, 14, false }, { TEXT("goats"), TEXT("goats_obexer"), 11, 11, false }, { TEXT("castelfeder"), TEXT("castelfeder_sheep"), 16, 10, false },
		{ TEXT("horses"), TEXT("haflinger"), 10, 11, false }, { TEXT("hens"), TEXT("hen"), 9, 5, false }, { TEXT("hens_flee"), TEXT("hen"), 9, 6, true },
		{ TEXT("dog"), TEXT("farm_dog"), 12, 4, false }, { TEXT("pigeons"), TEXT("pigeon"), 12, 5, false }, { TEXT("bees"), TEXT("bees_ploner"), 14, 5, false },
		{ TEXT("cows_low"), TEXT("cow"), 16, 17, false, 0, 45, 0.13f, true }, { TEXT("cows_100"), TEXT("cow"), 11, 100, false, 0, 45, 0.13f, true }, { TEXT("cows_far"), TEXT("cow"), 11, 75, false, 0, 22 }, { TEXT("cow_motions_1"), TEXT("cow"), 11, 11, false, 1 }, { TEXT("cow_motions_2"), TEXT("cow"), 11, 11, false, 2 },
		{ TEXT("cow_breeds"), TEXT("cow"), 11, 5, false, 3, 70 },
		{ TEXT("cow_walk"), TEXT("cow"), 11, 14, false, 0, 90, 0.35f, false, 1 }, { TEXT("cow_sprint"), TEXT("cow"), 11, 14, false, 0, 90, 0.35f, false, 2 },
	};

	/** Puts cows on a floor in the air, all in the middle of their motion */
	void Parade(FAnimalModel& Model, UWorld& World, int32 Which, const FVector& At)
	{
		AStaticMeshActor* Floor = World.SpawnActor<AStaticMeshActor>(At - FVector(0, 0, 10), FRotator::ZeroRotator);
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorScale3D(FVector(24, 14, 0.2));
		const TCHAR* const Motions[] = { TEXT("Stand"), TEXT("Graze"), TEXT("Walk"), TEXT("Run"), TEXT("Alert"), TEXT("Lie"), TEXT("LieDown"), TEXT("GetUp"), TEXT("Jump"), TEXT("Tumble") };
		const int32 Number = Which == 3 ? Model.CountVariants() : 10;
		for (int32 i = 0; i < Number; ++i)
		{
			FAnimalModel::FShown One;
			One.Id = -10 - Which * 100 - i;
			One.Motion = Model.Find(Which == 3 ? TEXT("Stand") : Motions[(Which - 1) * 5 + i % 5]);
			One.bFar = Which != 3 && i >= 5;
			One.Variant = i % (Which == 3 ? Number : 5) % Model.CountVariants();
			One.Time = Model.Get(One.Motion).Seconds * 0.4f;
			One.bBell = i % 5 == 0;
			One.bHorns = One.bFar || i % 5 != 1;
			One.At = Which == 3 ? FTransform(FRotator(0, 50, 0), At + FVector((i - 1) * 260, 0, 0)) : FTransform(FRotator::ZeroRotator, At + FVector((i % 5 - 2) * 340, One.bFar ? -300 : 150, 0));
			Model.Extra.Add(One);
		}
	}
}

/** Turns of 4 seconds, the first second of each is not counted */
void UHoamatAnimalsLook::Compare(UHoamatAnimalsSubsystem& Animals, float DeltaTime)
{
	const float Since = Time - 16;
	const int32 Turn = FMath::FloorToInt32(Since / 4);
	const int32 Kind = Turn % 3;
	Animals.bStandIns = Turn < 6 && Kind == 1;
	Animals.bHidden = Turn < 6 && Kind == 2;
	if (Turn < 6 && FMath::Fmod(Since, 4.f) > 1)
	{
		Cost[Kind][0] += 1;
		Cost[Kind][1] += DeltaTime * 1000;
		Cost[Kind][2] += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	}
}

/** The real person on the real meadow, straight through the middle */
void UHoamatAnimalsLook::WalkThrough(UHoamatAnimalsSubsystem& Animals, const FAnimalHerd& Herd, float DeltaTime, bool bSprint)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FRotator Way(0, 0, 0);
	if (!Walker)
	{
		UClass* Kind = LoadClass<ACharacter>(nullptr, TEXT("/Script/HoamatPlayer.HoamatPerson"));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FHitResult Hit;
		if (!Kind || !GetWorld()->LineTraceSingleByObjectType(Hit, From + FVector(0, 0, 3000), From - FVector(0, 0, 3000), FCollisionObjectQueryParams(ECC_WorldStatic)))
		{
			return;
		}
		From = Hit.ImpactPoint;
		Walker = GetWorld()->SpawnActor<ACharacter>(Kind, From + FVector(0, 0, 100), Way, Params);
		Player->Possess(Walker);
	}
	if (!Walker)
	{
		return;
	}
	Player->SetControlRotation(Way);
	if (UFunction* Sprint = Walker->FindFunction(TEXT("SetSprinting")))
	{
		struct { bool bOn; } Values = { bSprint };
		Walker->ProcessEvent(Sprint, &Values);
	}
	if (UFunction* Walk = Walker->FindFunction(TEXT("Walk")))
	{
		struct { FVector2D Way; } Values = { FVector2D(1, 0) };
		Walker->ProcessEvent(Walk, &Values);
	}
	const FVector At = Walker->GetActorLocation();
	Camera->SetActorLocationAndRotation(At + FVector(-450, 120, 230), FRotator(-14, 0, 0));
	HeldUpNow = Walker->GetVelocity().Size2D() < 30 ? HeldUpNow + DeltaTime : 0;
	HeldUp = FMath::Max(HeldUp, HeldUpNow);
	bool bInside = false;
	for (const FAnimal& Animal : Herd.Animals)
	{
		// middle of the person against the line from the chest to the tail
		const FAnimalSpecies& S = Animals.GetCore().SpeciesOf(Animal);
		const FVector2D Off = FVector2D(At.X, At.Y) / 100 - Animal.At, Front(FMath::Cos(FMath::DegreesToRadians(Animal.Yaw)), FMath::Sin(FMath::DegreesToRadians(Animal.Yaw)));
		const double Along = FMath::Clamp(FVector2D::DotProduct(Off, Front), -S.Length * 0.4, S.Length * 0.4);
		const float Gap = float((Off - Front * Along).Size() - S.Width * 0.5);
		Nearest = FMath::Min(Nearest, Gap);
		bInside = bInside || Gap < 0;
	}
	InsideNow = bInside ? InsideNow + DeltaTime : 0;
	Inside += bInside ? DeltaTime : 0;
	Longest = FMath::Max(Longest, InsideNow);
}

bool UHoamatAnimalsLook::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Folder;
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && FParse::Value(FCommandLine::Get(), TEXT("HoamatAnimalsLook="), Folder);
}

void UHoamatAnimalsLook::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(GetWorld());
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Animals || !Player)
	{
		return;
	}
	Time += DeltaTime;
	const FAnimalCore& Core = Animals->GetCore();
	const auto Next = [&]
	{
		++Shot;
		Time = 0;
		bTaken = bPlaced = false;
		if (FAnimalModel* Model = Animals->GetModel(TEXT("cow")))
		{
			Model->Extra.Reset();
		}
		Frames = Think = Draw = 0;
		FMemory::Memzero(Cost);
		Inside = Longest = InsideNow = HeldUp = HeldUpNow = 0;
		Nearest = 1000;
		Animals->bStandIns = Animals->bHidden = false;
	};
	if (Shot < 0)
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		GEngine->bSmoothFrameRate = false;
		for (const TCHAR* Name : { TEXT("r.VSync"), TEXT("t.MaxFPS") })
		{
			if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
			{
				Variable->Set(0, ECVF_SetByCode);
			}
		}
		Next();
	}
	if (Shot >= int32(UE_ARRAY_COUNT(Shots)))
	{
		if (Time > 2)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT look finished"));
			FPlatformMisc::RequestExit(false);
			Time = -1000;
		}
		return;
	}
	const FShot& Now = Shots[Shot];
	FString Only;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatAnimalsOnly="), Only) && !FString(Now.Name).StartsWith(Only))
	{
		Next();
		return;
	}
	const FAnimalGroupData* Group = nullptr;
	for (const FAnimalGroupData& Item : Core.Data.Groups)
	{
		if (Item.Id == Now.Of || (!Group && Core.Data.Species[Item.Species].Id == Now.Of))
		{
			Group = &Item;
		}
	}
	if (!Group)
	{
		UE_LOG(LogTemp, Display, TEXT("HOAMAT no herd %s"), Now.Of);
		Next();
		return;
	}
	Animals->SetConditions(Now.Hour, 7, 24, 0);
	Player->SetViewTarget(Camera);
	if (Time < 12)
	{
		// high above until the ground is loaded
		Camera->SetActorLocationAndRotation(FVector(Group->At.X * 100, Group->At.Y * 100, 90000), FRotator(-80, 0, 0));
		if (Time < 1 || Time > 7)
		{
			const TArray<FHoamatAnimalInfo> Near = Animals->FindNear(FVector(Group->At.X * 100, Group->At.Y * 100, 0), 300000);
			for (const FHoamatAnimalInfo& Info : Near)
			{
				if (Info.Group == Group->Id && Info.Location.Z > 1000)
				{
					Camera->SetActorLocation(Info.Location + FVector(-1500, 0, 2500));
					break;
				}
			}
		}
		return;
	}
	const FAnimalHerd* Herd = nullptr;
	for (const FAnimalHerd& Item : Core.GetHerds())
	{
		Herd = &Core.Data.Groups[Item.Group] == Group ? &Item : Herd;
	}
	// a single animal walks out of the picture, so the camera goes with it
	if (Herd && (!bPlaced || (Herd->Animals.Num() == 1 && !bTaken)))
	{
		FVector Middle = FVector::ZeroVector;
		for (const FAnimal& Animal : Herd->Animals)
		{
			Middle += FVector(Animal.At.X, Animal.At.Y, Animal.Up + Animal.Lift) * 100 / Herd->Animals.Num();
		}
		// the free side: where nothing is between the camera and the herd
		FVector Best = Middle + FVector(-Now.Far, 0, Now.Far * 0.4) * 100;
		for (int32 i = 0; i < 12; ++i)
		{
			const FVector Try = Middle + FRotator(0, i * 30, 0).RotateVector(FVector(-Now.Far, 0, Now.Far * Now.High)) * 100;
			if (!GetWorld()->LineTraceTestByObjectType(Try, Middle + FVector(0, 0, 80), FCollisionObjectQueryParams(ECC_WorldStatic)))
			{
				Best = Try;
				break;
			}
		}
		Camera->GetCameraComponent()->SetFieldOfView(Now.Fov);
		if (Now.Parade)
		{
			Middle.Z += 6000;
			Best = Middle + FVector(0, Now.Far, Now.Far * (Now.Parade == 3 ? 0.3 : 0.45)) * 100;
			if (FAnimalModel* Model = Animals->GetModel(TEXT("cow")))
			{
				Parade(*Model, *GetWorld(), Now.Parade, Middle);
			}
			Middle.Z += 60;
		}
		Camera->SetActorLocationAndRotation(Best, (Middle + FVector(0, 0, 30) - Best).Rotation());
		if (Now.bBang && !bPlaced)
		{
			Animals->ReportBang(Best, 1);
		}
		From = Middle - FVector(Now.Far * 100, 0, 0);
		if (Walker)
		{
			Walker->Destroy();
			Walker = nullptr;
		}
		bPlaced = true;
	}
	if (Herd && Now.Walk)
	{
		WalkThrough(*Animals, *Herd, DeltaTime, Now.Walk == 2);
	}
	if (Now.bCompare && Time > 16)
	{
		Compare(*Animals, DeltaTime);
	}
	++Frames;
	Think += Animals->ThinkMs;
	Draw += Animals->DrawMs;
	if (Time > (Now.bBang ? 13.2f : 15) && !bTaken)
	{
		FString Folder;
		FParse::Value(FCommandLine::Get(), TEXT("HoamatAnimalsLook="), Folder);
		FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s.png"), Now.Name), false, false);
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: %d animals here, %d in all, thinking %.2f ms, drawing %.2f ms, the first is at %s, pose %d"), Now.Name, Herd ? Herd->Animals.Num() : 0, Core.Count(), Think / Frames, Draw / Frames,
			Herd ? *Herd->Animals[0].At.ToString() : TEXT("-"), Herd ? int32(Herd->Animals[0].Pose) : -1);
		bTaken = true;
	}
	if (Time > (Now.bCompare ? 41 : Now.Walk ? 12 + 30 / Now.Walk : 16))
	{
		if (Now.bCompare)
		{
			for (int32 i = 0; i < 3; ++i)
			{
				UE_LOG(LogTemp, Display, TEXT("HOAMAT %s %s: frame %.2f ms, graphics card %.2f ms, %.0f frames"), Now.Name, i == 0 ? TEXT("with the models") : i == 1 ? TEXT("with stand-ins") : TEXT("without animals"), Cost[i][1] / FMath::Max(1., Cost[i][0]), Cost[i][2] / FMath::Max(1., Cost[i][0]), Cost[i][0]);
			}
		}
		if (Now.Walk)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: %s, %.1f m of way, nearest animal %.2f m, inside one for %.2f s, at most %.2f s at once, held up for %.1f s at most"), Now.Name, Walker ? TEXT("a person") : TEXT("NO PERSON"), Walker ? FVector::Dist2D(From, Walker->GetActorLocation()) / 100 : 0., Nearest, Inside, Longest, HeldUp);
		}
		Next();
	}
}
