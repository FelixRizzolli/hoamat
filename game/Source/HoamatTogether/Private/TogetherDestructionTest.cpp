#include "TogetherLink.h"

// -HoamatBrokenTest=<report file> breaks things that were added before the modules are connected, saves, changes them,
// loads, looks whether they are as in the saved game, and quits. Without the option nothing happens.
#if WITH_HOAMAT_DESTRUCTION && WITH_HOAMAT_SAVE && !UE_BUILD_SHIPPING

#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HoamatDamage.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	/** Real seconds for one step */
	constexpr double MostSeconds = 90;

	class FBrokenTest
	{
	public:
		explicit FBrokenTest(const FString& InFile) : File(InFile), Since(FPlatformTime::Seconds()) {}

		/** Before the first tick of the world, so before the modules are connected */
		void MapLoaded(UWorld* In)
		{
			UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(In);
			const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(In);
			if (!Break || !Hub || !In->IsGameWorld())
			{
				return;
			}
			World = In;
			++Maps;
			Since = FPlatformTime::Seconds();
			Began = In->GetTimeSeconds();
			if (Maps == 1)
			{
				const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HoamatBrokenTest"));
				IFileManager::Get().DeleteDirectory(*Folder, false, true);
				UHoamatSaveSubsystem::Get(In)->UseForTest(Folder, FHoamatSaveFormat());
			}
			Check(Hub->Describe().IsEmpty(), FString::Printf(TEXT("map %d: the modules are not connected yet"), Maps));
			const FVector Foot(3000, 0, 0);
			Check(Break->MakeId(TEXT("fence_wood"), Foot) == UHoamatDamageSubsystem::MakeId(TEXT("fence_wood"), Foot), FString::Printf(TEXT("map %d: an id made now is the one of the saved game"), Maps));
			AStaticMeshActor* Floor = In->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->SetActorScale3D(FVector(3000, 3000, 1));
			Fence = Break->AddThing(TEXT("fence_wood"), FVector(3000, 0, 0), 90, 1);
			Lamp = Break->AddThing(TEXT("lamp"), FVector(3000, 3000, 0), 0, 1);
			Burning = Break->AddThing(TEXT("fence_wood"), FVector(3000, -6000, 0), 90, 1);
			Check(Fence >= 0 && Lamp >= 0 && Burning >= 0, FString::Printf(TEXT("map %d: two fences and a lamp are added"), Maps));
		}

		bool Tick(float)
		{
			if (bDone)
			{
				return false;
			}
			if (FPlatformTime::Seconds() - Since > MostSeconds)
			{
				Check(false, FString::Printf(TEXT("step %d ends in %.0f s"), Step, MostSeconds));
				Finish();
				return false;
			}
			if (!World.IsValid() || World->GetTimeSeconds() < Began + 2)
			{
				return true;
			}
			UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(World.Get());
			UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(World.Get());
			UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(World.Get());
			UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(World.Get());
			if (Step == 0)
			{
				const FString Links = FString::Join(UHoamatTogetherSubsystem::Get(World.Get())->Describe(), TEXT(" | "));
				Check(Links.Contains(TEXT("destruction:")), TEXT("connected: ") + Links);
				Hit(*Break, FVector(3000, 0, 0));
				Fire->Ignite(FVector(3000, -6000, 50), 1, nullptr);
				Go(1);
			}
			else if (Step == 1 && Waited(5) && Save->IsSafe())
			{
				Check(Break->GetStage(Fence) == 2 && Break->GetStage(Lamp) == 0, FString::Printf(TEXT("the fence is broken, the lamp is whole: %d %d"), Break->GetStage(Fence), Break->GetStage(Lamp)));
				Check(List->Count() == 1, FString::Printf(TEXT("the damage list has one thing: %d"), List->Count()));
				Check(Fire->GetFires().Num() == 1, TEXT("the other fence burns"));
				Check(Save->CanSave(), TEXT("saving is possible"));
				Slot = Save->SaveNew(TEXT("broken"));
				Go(2);
			}
			else if (Step == 2 && Waited(0.5f))
			{
				Save->Flush();
				Go(3);
			}
			else if (Step == 3 && Waited(0.5f))
			{
				FHoamatSlotInfo Info;
				Check(Save->FindSlot(Slot, Info), TEXT("the game is saved"));
				if (Failed > 0)
				{
					Finish();
					return false;
				}
				// now the other way round, so that only the file can bring it back
				List->Repair(Break->MakeId(TEXT("fence_wood"), FVector(3000, 0, 0)));
				Hit(*Break, FVector(3000, 3000, 0));
				Fire->Water(FVector(3000, -6000, 0), 800, 100000);
				Go(4);
			}
			else if (Step == 4 && Waited(1))
			{
				Check(Break->GetStage(Fence) == 0, TEXT("the repair in the damage list mends the fence"));
				Check(Break->GetStage(Lamp) == 2, FString::Printf(TEXT("the lamp is broken: %d"), Break->GetStage(Lamp)));
				Go(5);
				Save->LoadSlot(Slot);
			}
			else if (Step == 5 && Maps == 2 && !Save->IsLoading() && Waited(2))
			{
				Check(Break->GetStage(Fence) == 2, FString::Printf(TEXT("after loading the fence is broken again: %d"), Break->GetStage(Fence)));
				Check(Break->GetStage(Lamp) == 0, FString::Printf(TEXT("after loading the lamp is whole again: %d"), Break->GetStage(Lamp)));
				Check(Fire->GetFires().Num() == 1, FString::Printf(TEXT("after loading the other fence burns again: %d"), Fire->GetFires().Num()));
				Finish();
			}
			return !bDone;
		}

	private:
		const FString File;
		TWeakObjectPtr<UWorld> World;
		TArray<FString> Report;
		FString Slot;
		double Since, Began = 0;
		int32 Failed = 0, Maps = 0, Step = 0, Fence = -1, Lamp = -1, Burning = -1;
		bool bDone = false;

		static void Hit(UHoamatDestructionSubsystem& Break, const FVector& Foot) { Break.HitAt(Foot + FVector(0, 0, 60), FVector(1, 0, 0), 500, 60, nullptr); }
		void Go(int32 To)
		{
			Step = To;
			Since = FPlatformTime::Seconds();
			Began = World->GetTimeSeconds() - 2;
		}
		bool Waited(float Seconds) const { return World->GetTimeSeconds() > Began + 2 + Seconds; }
		void Check(bool bOk, const FString& What)
		{
			Failed += bOk ? 0 : 1;
			Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
			UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT %s"), *Report.Last());
		}
		void Finish()
		{
			bDone = true;
			Report.Add(FString::Printf(TEXT("%d of %d checks failed"), Failed, Report.Num()));
			UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT done: %s"), *Report.Last());
			FFileHelper::SaveStringArrayToFile(Report, *File, FFileHelper::EEncodingOptions::ForceUTF8);
			FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
		}
	};

	// early, because the first map is loaded before the engine has finished starting
	FDelayedAutoRegisterHelper StartBrokenTest(EDelayedRegisterRunPhase::ObjectSystemReady, []
	{
		FString Report;
		if (FParse::Value(FCommandLine::Get(), TEXT("HoamatBrokenTest="), Report))
		{
			const TSharedRef<FBrokenTest> Test = MakeShared<FBrokenTest>(Report);
			FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([Test](UWorld* World) { Test->MapLoaded(World); });
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float Seconds) { return Test->Tick(Seconds); }));
		}
	});
}

#endif
