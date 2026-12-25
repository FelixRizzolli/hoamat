#include "HoamatAnimalsLook.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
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
	};
	const FShot Shots[] = {
		{ TEXT("cows"), TEXT("cow"), 11, 14, false }, { TEXT("goats"), TEXT("goats_obexer"), 11, 11, false }, { TEXT("castelfeder"), TEXT("castelfeder_sheep"), 16, 10, false },
		{ TEXT("horses"), TEXT("haflinger"), 10, 11, false }, { TEXT("hens"), TEXT("hen"), 9, 5, false }, { TEXT("hens_flee"), TEXT("hen"), 9, 6, true },
		{ TEXT("dog"), TEXT("farm_dog"), 12, 4, false }, { TEXT("pigeons"), TEXT("pigeon"), 12, 5, false }, { TEXT("bees"), TEXT("bees_ploner"), 14, 5, false },
	};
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
		Frames = Think = Draw = 0;
	};
	if (Shot < 0)
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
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
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatAnimalsOnly="), Only) && Only != Now.Name)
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
			const FVector Try = Middle + FRotator(0, i * 30, 0).RotateVector(FVector(-Now.Far, 0, Now.Far * 0.35)) * 100;
			if (!GetWorld()->LineTraceTestByObjectType(Try, Middle + FVector(0, 0, 80), FCollisionObjectQueryParams(ECC_WorldStatic)))
			{
				Best = Try;
				break;
			}
		}
		Camera->SetActorLocationAndRotation(Best, (Middle + FVector(0, 0, 30) - Best).Rotation());
		if (Now.bBang && !bPlaced)
		{
			Animals->ReportBang(Best, 1);
		}
		bPlaced = true;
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
	if (Time > 16)
	{
		Next();
	}
}
