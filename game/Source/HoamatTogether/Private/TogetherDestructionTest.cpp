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
#include "Kismet/GameplayStatics.h"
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
	constexpr double MostSeconds = 60;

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
			for (FOne& One : All)
			{
				One.Thing = Break->AddThing(One.Kind, One.Foot, 90, 1);
				Check(One.Thing >= 0, FString::Printf(TEXT("map %d: %s is added"), Maps, *One.Name));
			}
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
			const UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(World.Get());
			UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(World.Get());
			UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(World.Get());
			UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(World.Get());
			if (Step == 0)
			{
				const FString Links = FString::Join(UHoamatTogetherSubsystem::Get(World.Get())->Describe(), TEXT(" | "));
				Check(Links.Contains(TEXT("destruction:")), TEXT("connected: ") + Links);
				Hit(All[Wall]);
				Hit(All[Lamp]);
				Fire->Ignite(All[Burning].Foot + FVector(0, 0, 50), 1, nullptr);
				Go(1);
			}
			else if (Step == 1 && Waited(1))
			{
				Stages(2, 0, 2, TEXT("wall and lamp are broken"));
				Repair(All[Lamp]);
				Go(2);
			}
			else if (Step == 2 && Waited(4) && Save->IsSafe())
			{
				Stages(2, 0, 0, TEXT("the lamp is repaired"));
				Check(List->Count() == 1, FString::Printf(TEXT("the damage list has one thing: %d"), List->Count()));
				Check(Fire->GetFires().Num() == 1, TEXT("the other fence burns"));
				Check(Save->CanSave(), TEXT("saving is possible"));
				Slot = Save->SaveNew(TEXT("broken"));
				Go(3);
			}
			else if (Step == 3 && Waited(0.5f))
			{
				Save->Flush();
				Go(4);
			}
			else if (Step == 4 && Waited(0.5f))
			{
				FHoamatSlotInfo Info;
				Check(Save->FindSlot(Slot, Info), TEXT("the game is saved"));
				Change();
				Go(5);
			}
			else if (Step == 5 && Waited(1))
			{
				const FHoamatDestructionCounts Now = Break->GetCounts();
				Stages(0, 2, 2, TEXT("after saving the wall is repaired, fence and lamp are broken"));
				Check(Now.Active + Now.Resting > 0 && Now.Small > 0, FString::Printf(TEXT("pieces lie around: %d and %d small ones"), Now.Active + Now.Resting, Now.Small));
				Save->LoadSlot(Slot);
				Go(6);
			}
			else if (Step == 6 && Settled(*Save))
			{
				Check(Maps == 1, TEXT("the same map is not opened again"));
				Loaded(TEXT("same map"));
				Bodies = Break->GetCounts().Instances;
				Change();
				Go(7);
			}
			else if (Step == 7 && Waited(1))
			{
				Save->LoadSlot(Slot);
				Go(8);
			}
			else if (Step == 8 && Settled(*Save))
			{
				Loaded(TEXT("same map, second time"));
				Same();
				Change();
				Go(9);
			}
			else if (Step == 9 && Waited(1))
			{
				Go(10);
				UGameplayStatics::OpenLevel(World.Get(), TEXT("/Engine/Maps/Templates/Template_Default"));
			}
			else if (Step == 10 && Maps == 2 && Waited(1))
			{
				Stages(0, 2, 2, TEXT("another map finds them in the damage list"));
				Save->LoadSlot(Slot);
				Go(11);
			}
			else if (Step == 11 && Maps == 3 && Settled(*Save))
			{
				Loaded(TEXT("from another map"));
				Same();
				Finish();
			}
			return !bDone;
		}

	private:
		const FString File;
		TWeakObjectPtr<UWorld> World;
		TArray<FString> Report;
		FString Slot;
		double Since, Began = 0, Quiet = -1;
		int32 Failed = 0, Maps = 0, Step = 0, Bodies = 0;
		bool bDone = false;

		struct FOne
		{
			FString Name;
			FName Kind;
			FVector Foot;
			int32 Thing = -1;
		};
		enum { Wall, Fence, Lamp, Burning };
		FOne All[4] = {
			{ TEXT("wall"), TEXT("garden_wall"), FVector(3000, 0, 0) },
			{ TEXT("fence"), TEXT("fence_wood"), FVector(3000, 3000, 0) },
			{ TEXT("lamp"), TEXT("lamp"), FVector(3000, 6000, 0) },
			{ TEXT("burning fence"), TEXT("fence_wood"), FVector(3000, -6000, 0) } };

		void Hit(const FOne& One) const { UHoamatDestructionSubsystem::Get(World.Get())->HitAt(One.Foot + FVector(0, 0, 60), FVector(1, 0, 0), 500, 60, nullptr); }
		void Repair(const FOne& One) const { UHoamatDamageSubsystem::Get(World.Get())->Repair(UHoamatDamageSubsystem::MakeId(One.Kind, One.Foot)); }
		/** The opposite of the saved game */
		void Change() const
		{
			Repair(All[Wall]);
			Hit(All[Fence]);
			Hit(All[Lamp]);
			UHoamatFireSubsystem::Get(World.Get())->Water(All[Burning].Foot, 800, 100000);
		}
		void Stages(int32 OfWall, int32 OfFence, int32 OfLamp, const FString& What)
		{
			const UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(World.Get());
			const int32 Now[] = { Break->GetStage(All[Wall].Thing), Break->GetStage(All[Fence].Thing), Break->GetStage(All[Lamp].Thing) };
			Check(Now[0] == OfWall && Now[1] == OfFence && Now[2] == OfLamp, FString::Printf(TEXT("%s: %d %d %d, expected %d %d %d"), *What, Now[0], Now[1], Now[2], OfWall, OfFence, OfLamp));
		}
		void Loaded(const FString& How)
		{
			const FHoamatDestructionCounts Now = UHoamatDestructionSubsystem::Get(World.Get())->GetCounts();
			const int32 InList = UHoamatDamageSubsystem::Get(World.Get())->Count(), Fires = UHoamatFireSubsystem::Get(World.Get())->GetFires().Num();
			Stages(2, 0, 0, How + TEXT(", loaded: wall broken, fence and lamp whole"));
			Check(Now.Active + Now.Resting + Now.Small == 0, FString::Printf(TEXT("%s: no loose pieces: %d move, %d lie, %d small"), *How, Now.Active, Now.Resting, Now.Small));
			Check(Now.Things == 4 && InList == 1, FString::Printf(TEXT("%s: every thing once: %d things, %d in the damage list"), *How, Now.Things, InList));
			Check(Fires == 1, FString::Printf(TEXT("%s: the other fence burns again: %d"), *How, Fires));
		}
		void Same()
		{
			const int32 Now = UHoamatDestructionSubsystem::Get(World.Get())->GetCounts().Instances;
			Check(Now == Bodies, FString::Printf(TEXT("nothing is drawn twice: %d bodies, %d after the first loading"), Now, Bodies));
		}
		/** Half a second after loading */
		bool Settled(const UHoamatSaveSubsystem& Save)
		{
			const double Now = World->GetTimeSeconds();
			Quiet = Save.IsLoading() || Quiet > Now ? -1 : Quiet < 0 ? Now : Quiet;
			return Quiet >= 0 && Now > Quiet + 0.5;
		}
		/** Everything needed to understand a failed check */
		void Explain() const
		{
			const UHoamatDestructionSubsystem* Break = World.IsValid() ? UHoamatDestructionSubsystem::Get(World.Get()) : nullptr;
			const UHoamatDamageSubsystem* List = Break ? UHoamatDamageSubsystem::Get(World.Get()) : nullptr;
			if (!List)
			{
				return;
			}
			for (const FOne& One : All)
			{
				const int64 Id = UHoamatDamageSubsystem::MakeId(One.Kind, One.Foot), Own = Break->MakeId(One.Kind, One.Foot);
				const FHoamatBroken* Known = List->Find(Id);
				UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT   %s: number %d, place %s, id %lld, own id %lld, stage %d, in the list %d"), *One.Name, One.Thing, *One.Foot.ToCompactString(), Id, Own, Break->GetStage(One.Thing), Known ? Known->Stage : -1);
			}
			for (const FHoamatBroken& One : List->FindNear(FVector::ZeroVector, 1000000))
			{
				UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT   list: id %lld, place %s, stage %d, yaw %.0f"), One.Id, *One.Location.ToCompactString(), One.Stage, One.Yaw);
			}
			for (const FHoamatFireInfo& One : UHoamatFireSubsystem::Get(World.Get())->GetFires())
			{
				UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT   fire %d, place %s, size %.2f"), One.Fire, *One.Place.ToCompactString(), One.Size);
			}
			const FHoamatDestructionCounts Now = Break->GetCounts();
			UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT   map %d, step %d, loading %d; %d things, %d bodies, %d move, %d lie, %d small"), Maps, Step, UHoamatSaveSubsystem::Get(World.Get())->IsLoading(), Now.Things, Now.Instances, Now.Active, Now.Resting, Now.Small);
		}
		void Go(int32 To)
		{
			Step = To;
			Since = FPlatformTime::Seconds();
			Began = World->GetTimeSeconds() - 2;
			Quiet = -1;
		}
		bool Waited(float Seconds) const { return World->GetTimeSeconds() > Began + 2 + Seconds; }
		void Check(bool bOk, const FString& What)
		{
			Failed += bOk ? 0 : 1;
			Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
			UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT %s"), *Report.Last());
			if (!bOk)
			{
				Explain();
			}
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
