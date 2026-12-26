#include "TogetherLink.h"

// -HoamatFieldsBreakTest=<report file> drives a tractor through a vineyard of the real map, saves, changes what is broken,
// loads, looks whether the rows are as in the saved game, and quits. Without the option nothing happens.
// -HoamatFieldsAt=<x/z in metres> takes another vineyard, -HoamatFieldsKmh=<speed> the speed at which the tractor meets the rows.
#if WITH_HOAMAT_FIELDS && WITH_HOAMAT_DESTRUCTION && WITH_HOAMAT_SAVE && WITH_HOAMAT_SKY && !UE_BUILD_SHIPPING

#include "Camera/CameraActor.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Ticker.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HoamatDamage.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFieldsSubsystem.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSkySubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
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
	/** Edge of a flat vineyard with open grass beside it, cm */
	FVector2D Vineyard(-361033, 1710387);
	/** The tractor starts so many metres before the first row */
	constexpr int32 RunUp = 26;

	class FFieldsBreakTest
	{
	public:
		explicit FFieldsBreakTest(const FString& InFile) : File(InFile), Since(FPlatformTime::Seconds())
		{
			FString Place, X, Z;
			if (FParse::Value(FCommandLine::Get(), TEXT("HoamatFieldsAt="), Place) && Place.Split(TEXT("/"), &X, &Z))
			{
				Vineyard = FVector2D(FCString::Atod(*X), FCString::Atod(*Z)) * 100;
			}
			FParse::Value(FCommandLine::Get(), TEXT("HoamatFieldsKmh="), Kmh);
		}

		void MapLoaded(UWorld* In)
		{
			if (!In->IsGameWorld() || !UHoamatFieldsSubsystem::Get(In))
			{
				return;
			}
			Maps += 1;
			World = In;
			Began = In->GetTimeSeconds();
			Since = FPlatformTime::Seconds();
			if (Maps == 1)
			{
				// boxes where a plant has no mesh yet; what nobody sees does not break
				if (IConsoleVariable* StandIns = IConsoleManager::Get().FindConsoleVariable(TEXT("Hoamat.Fields.StandIns")))
				{
					StandIns->Set(2);
				}
				const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HoamatFieldsBreakTest"));
				IFileManager::Get().DeleteDirectory(*Folder, false, true);
				UHoamatSaveSubsystem::Get(In)->UseForTest(Folder, FHoamatSaveFormat());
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
			APlayerController* Player = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
			if (!Player || !Waited(2))
			{
				return true;
			}
			UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(World.Get());
			UHoamatFieldsSubsystem* Fields = UHoamatFieldsSubsystem::Get(World.Get());
			UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(World.Get());
			UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(World.Get());
			if (Step == 0)
			{
				const FString Links = FString::Join(UHoamatTogetherSubsystem::Get(World.Get())->Describe(), TEXT(" | "));
				Check(Links.Contains(TEXT("destruction:")) && Links.Contains(TEXT("fields:")), TEXT("connected: ") + Links);
				FVector Ground;
				if (!Check(Hub()->FindGround(Vineyard, Ground), TEXT("the ground of the vineyard is there")))
				{
					Finish();
					return false;
				}
				if (const UHoamatSkySubsystem* Sky = World->GetSubsystem<UHoamatSkySubsystem>())
				{
					const double Wind = Sky->GetMeanWind(Ground).Size2D() / 100;
					Check(Wind >= 0 && Wind < 15, FString::Printf(TEXT("the plants get a wind of %.1f m/s"), Wind));
				}
				ACameraActor* Camera = World->SpawnActor<ACameraActor>(Ground + FVector(0, 0, 1000), FRotator::ZeroRotator);
				Player->SetViewTarget(Camera);
				Go(1);
			}
			else if (Step == 1 && Waited(3) && Fields->IsSettled())
			{
				const int32 Things = Fields->GetCounts().Things;
				Check(Things > 500, FString::Printf(TEXT("sections that can break: %d of the fields, %d in the destruction"), Things, Break->GetCounts().Things));
				if (!Check(FindRow(*Break), TEXT("a row with free ground in front of it")) || !Check(PutTractor(*Player), TEXT("a tractor stands in front of it")))
				{
					Finish();
					return false;
				}
				Go(2);
			}
			else if (Step == 2 && Waited(3))
			{
				Check(List->Count() == 0, FString::Printf(TEXT("nothing is broken by standing there: %d"), List->Count()));
				Start = Tractor->GetActorLocation();
				UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT stands: %s; at %s; around it: %s"), *HowItStands(), *(Start / 100).ToCompactString(), *InTheWay(Start, FVector(330, 180, 150), Tractor->GetActorRotation(), Tractor.Get()));
				Tractor->SetEngineOn(true);
				Tractor->SetHandbrake(false);
				Go(3);
			}
			else if (Step == 3)
			{
				const float Speed = Tractor->GetSpeedKmh(), Metres = float(FVector::Dist2D(Tractor->GetActorLocation(), Start) / 100);
				Tractor->SetThrottle(FMath::Clamp((Kmh - Speed) / 3, 0.f, 1.f));
				Fastest = FMath::Max(Fastest, Speed);
				if (Metres < RunUp - 4)
				{
					AtRow = Speed;
				}
				if (World->GetTimeSeconds() > Told + 1)
				{
					Told = World->GetTimeSeconds();
					UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT drives: %s"), *HowItStands());
				}
				if (Metres > RunUp - 4 && Frames < 150)
				{
					Frames += 1;
					UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT frame %d: %s"), Frames, *Closely(*Break));
				}
				Stands = Metres > 3 && FMath::Abs(Speed) < 1 ? Stands + World->GetDeltaSeconds() : 0;
				if (Stands > 2)
				{
					Stands = 0;
					Stuck += 1;
					UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT stuck (%d): %s; solid around it: %s; things: %s"), Stuck, *HowItStands(),
						*InTheWay(Tractor->GetActorLocation() + FVector(0, 0, 20), FVector(330, 180, 150), Tractor->GetActorRotation(), Tractor.Get()), *ThingsAhead(*Break));
					// only to learn whether the pieces hold it, the run has failed already
					if (Stuck == 1)
					{
						Break->Sweep();
					}
				}
				if (Metres > RunUp + 9 || Waited(30))
				{
					UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT brakes: %s"), *HowItStands());
					Tractor->SetThrottle(0);
					Tractor->SetHandbrake(true);
					Tractor->SetBrake(1);
					Go(4);
				}
			}
			else if (Step == 4 && Tractor->GetSpeedKmh() < 3 && !bPedalUp)
			{
				// the pedal of a standing vehicle means backwards
				Tractor->SetBrake(0);
				bPedalUp = true;
			}
			else if (Step == 4 && Waited(4) && FMath::Abs(Tractor->GetSpeedKmh()) < 1)
			{
				Go(5);
			}
			else if (Step == 5 && Waited(3) && (Save->IsSafe() || Waited(15)))
			{
				Check(Save->IsSafe(), TEXT("the tractor stands safely: ") + HowItStands());
				const float Went = float(FVector::Dist2D(Tractor->GetActorLocation(), Start) / 100);
				Broken = Sections(*List);
				const int32 Flat = Lying(*List);
				Check(Stuck == 0, FString::Printf(TEXT("nothing holds the tractor: stuck %d times"), Stuck));
				Check(Went > RunUp + 2 && Went < RunUp + 25, FString::Printf(TEXT("the tractor went %.1f m, the first row stood at %d m; up to %.0f km/h"), Went, RunUp, Fastest));
				Check(FMath::Abs(AtRow - Kmh) < 4, FString::Printf(TEXT("it met the row at %.1f km/h, wanted %.0f"), AtRow, Kmh));
				Check(Flat >= 2, FString::Printf(TEXT("%d sections are broken, %d damaged"), Flat, Broken.Num() - Flat));
				Check(Break->GetStage(Break->GetCore().FindById(First)) == 2, TEXT("the first row is broken in the destruction"));
				Same(*Fields, *Break, *List, TEXT("after driving"));
				Check(Save->CanSave(), TEXT("saving is possible"));
				Slot = Save->SaveNew(TEXT("fields"));
				Go(6);
			}
			else if (Step == 6 && Waited(1))
			{
				Save->Flush();
				Go(7);
			}
			else if (Step == 7 && Waited(0.5f))
			{
				FHoamatSlotInfo Info;
				Check(Save->FindSlot(Slot, Info), TEXT("the game is saved"));
				// the opposite: what lies stands again, another one falls. The tractor would break it again where it stands.
				FVector Aside;
				if (Hub()->FindGround(FVector2D(Before), Aside))
				{
					Tractor->PlaceOnGround(Aside, Way.Rotation());
				}
				for (const TPair<int64, uint8>& One : Broken)
				{
					List->Repair(One.Key);
				}
				Other = FindWhole(*Break);
				if (Break->GetCore().IsLive(Other))
				{
					const FBreakThing Thing = Break->GetCore().Get(Other);
					OtherId = Thing.Id;
					Break->HitAt(Thing.At * 100 + FVector(0, 0, 60), FRotator(0, Thing.Yaw + 90, 0).Vector(), 500, 60, nullptr);
				}
				Go(8);
			}
			else if (Step == 8 && Waited(2))
			{
				const TMap<int64, uint8> Now = Sections(*List);
				Check(Now.Contains(OtherId), TEXT("another section is broken after saving"));
				bool bRepaired = true;
				for (const TPair<int64, uint8>& One : Broken)
				{
					bRepaired &= Now.Contains(One.Key) == false;
				}
				Check(bRepaired, TEXT("the rows of the tractor stand again"));
				Same(*Fields, *Break, *List, TEXT("after the change"));
				Save->LoadSlot(Slot);
				Go(9);
			}
			else if (Step == 9 && Waited(3) && !Save->IsLoading() && Fields->IsSettled())
			{
				Check(Maps == 1, TEXT("the same map is not opened again"));
				const TMap<int64, uint8> Now = Sections(*List);
				Check(Now.OrderIndependentCompareEqual(Broken), FString::Printf(TEXT("loaded: %d sections in the damage list, %d were saved"), Now.Num(), Broken.Num()));
				Check(Break->GetStage(Break->GetCore().FindById(First)) == 2, TEXT("loaded: the first row lies again"));
				Check(Break->GetStage(Break->GetCore().FindById(OtherId)) == 0, TEXT("loaded: the other section stands again"));
				Same(*Fields, *Break, *List, TEXT("after loading"));
				Finish();
			}
			return !bDone;
		}

	private:
		const FString File;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AHoamatVehicle> Tractor;
		TArray<FString> Report;
		TMap<int64, uint8> Broken;
		FString Slot;
		FVector Start = FVector::ZeroVector, Before = FVector::ZeroVector, Way = FVector::ForwardVector;
		double Since, Began = 0, Told = 0;
		int64 First = 0, OtherId = 0;
		float Fastest = 0, Kmh = 15, AtRow = 0, Stands = 0;
		int32 Frames = 0, Stuck = 0, Failed = 0, Maps = 0, Step = 0, Other = INDEX_NONE;
		bool bDone = false, bPedalUp = false;

		UHoamatTogetherSubsystem* Hub() const { return UHoamatTogetherSubsystem::Get(World.Get()); }

		static bool IsRow(const UHoamatDestructionSubsystem& Break, int32 Thing)
		{
			const FBreakCore& Core = const_cast<UHoamatDestructionSubsystem&>(Break).GetCore();
			const FString Kind = Core.IsLive(Thing) ? Core.KindOf(Thing).Id.ToString() : FString();
			return Kind.StartsWith(TEXT("field_vine_")) && Kind != TEXT("field_vine_end");
		}

		/** The outermost row next to the place: free ground without steps in front of it and more rows behind */
		bool FindRow(UHoamatDestructionSubsystem& Break)
		{
			const FBreakCore& Core = Break.GetCore();
			const auto Away = [&Core](int32 i) { return FVector2D::Distance(FVector2D(Core.Get(i).At) * 100, Vineyard); };
			TArray<int32> Rows;
			for (int32 i = 0; i < Core.NumSlots(); ++i)
			{
				if (IsRow(Break, i) && Core.Get(i).Prev != INDEX_NONE && Core.Get(i).Next != INDEX_NONE && Away(i) < 7000)
				{
					Rows.Add(i);
				}
			}
			Rows.Sort([&Away](int32 A, int32 B) { return Away(A) < Away(B); });
			for (const int32 i : Rows)
			{
				const FBreakThing Thing = Core.Get(i);
				for (const float Turn : { 90.f, -90.f })
				{
					const FVector To = FRotator(0, Thing.Yaw + Turn, 0).Vector(), Foot = Thing.At * 100;
					bool bFree = true;
					FVector Ground;
					double Last = Foot.Z;
					for (int32 Metre = 4; Metre <= RunUp + 4 && bFree; ++Metre)
					{
						const FVector At = Foot - To * (Metre * 100);
						bFree = Hub()->FindGround(FVector2D(At), Ground) && FMath::Abs(Ground.Z - Last) < (Metre == 4 ? 110 : 30) && Break.FindThing(Ground, 150) == INDEX_NONE;
						Last = Ground.Z;
						// walls, rock and trees are not in the destruction
						const FString Solid = bFree ? InTheWay(Ground + FVector(0, 0, 140), FVector(120, 160, 90), To.Rotation()) : FString();
						if (!Solid.IsEmpty())
						{
							UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT not free %d m before %s: %s"), Metre, *Thing.At.ToCompactString(), *Solid);
							bFree = false;
						}
					}
					if (bFree && IsRow(Break, Break.FindThing(Foot + To * 220, 150)))
					{
						First = Thing.Id;
						Way = To;
						Before = Foot - To * (RunUp * 100);
						UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT row at %s, kind %s"), *Thing.At.ToCompactString(), *Core.KindOf(i).Id.ToString());
						return true;
					}
				}
			}
			return false;
		}

		/** Everything solid in the box, by name */
		FString InTheWay(const FVector& Middle, const FVector& Half, const FRotator& Turn, const AActor* Not = nullptr) const
		{
			TArray<FOverlapResult> Hits;
			FCollisionObjectQueryParams Kinds(ECC_WorldStatic);
			Kinds.AddObjectTypesToQuery(ECC_WorldDynamic);
			Kinds.AddObjectTypesToQuery(ECC_PhysicsBody);
			Kinds.AddObjectTypesToQuery(ECC_Vehicle);
			Kinds.AddObjectTypesToQuery(ECC_Pawn);
			World->OverlapMultiByObjectType(Hits, Middle, Turn.Quaternion(), Kinds, FCollisionShape::MakeBox(Half), FCollisionQueryParams(NAME_None, false, Not));
			TArray<FString> Names;
			for (const FOverlapResult& Hit : Hits)
			{
				const UPrimitiveComponent* One = Hit.GetComponent();
				if (One && One->GetCollisionResponseToChannel(ECC_Vehicle) == ECR_Block)
				{
					Names.AddUnique(GetNameSafe(One->GetOwner()) + TEXT(".") + One->GetName());
				}
			}
			return FString::Join(Names, TEXT(", "));
		}

		/** The vehicle as the destruction sees it, and each standing thing it could touch; the last number changes when that thing holds */
		FString Closely(UHoamatDestructionSubsystem& Break) const
		{
			const FBreakCore& Core = Break.GetCore();
			const UPrimitiveComponent* Body = Cast<UPrimitiveComponent>(Tractor->GetRootComponent());
			const FBox Box = Body ? Body->CalcLocalBounds().GetBox() : FBox(ForceInit);
			const FVector Middle = Tractor->GetActorTransform().TransformPosition(Box.GetCenter());
			const FHoamatVehicleTelemetry& Now = Tractor->GetTelemetry();
			FString Out = FString::Printf(TEXT("%.1f km/h, throttle %.2f, gear %d, engine %d, %.0f kg, half %s, middle %.2f m up, feels %.1f km/h |"), Tractor->GetSpeedKmh(), Now.Throttle, Now.Gear, Now.bRunning ? 1 : 0, Body ? Body->GetMass() : 0.f,
				*(Box.GetExtent() / 100).ToCompactString(), (Middle.Z - Start.Z) / 100, Body ? Body->GetPhysicsLinearVelocity().Size2D() * 0.036 : 0);
			// the destruction looks after 48 bodies within 90 m
			int32 Known = 0, Bodies = 0;
			bool bKnown = false;
			Break.EachVehicle([&](AActor* Actor, const FVector&) { Known += 1; bKnown |= Actor == Tractor.Get(); });
			TArray<FOverlapResult> Found;
			FCollisionObjectQueryParams Kinds(ECC_Vehicle);
			Kinds.AddObjectTypesToQuery(ECC_PhysicsBody);
			World->OverlapMultiByObjectType(Found, Tractor->GetActorLocation(), FQuat::Identity, Kinds, FCollisionShape::MakeSphere(9000));
			// in the order in which the destruction finds them
			int32 Mine = INDEX_NONE;
			TSet<const UPrimitiveComponent*> Seen;
			TArray<FString> Names;
			for (const FOverlapResult& One : Found)
			{
				const UPrimitiveComponent* Near = One.GetComponent();
				if (Near && Near->IsSimulatingPhysics() && GetNameSafe(Near->GetOwner()).Contains(TEXT("DestructionView")) == false && !Seen.Contains(Near))
				{
					Seen.Add(Near);
					Mine = Near->GetOwner() == Tractor.Get() && Mine == INDEX_NONE ? Bodies : Mine;
					Names.Add(FString::Printf(TEXT("%d %s.%s %.0f m %.1f km/h"), Bodies, *GetNameSafe(Near->GetOwner()), *Near->GetName(), FVector::Dist(Near->GetComponentLocation(), Tractor->GetActorLocation()) / 100, Near->GetPhysicsLinearVelocity().Size() * 0.036));
					Bodies += 1;
				}
			}
			Out += FString::Printf(TEXT(" watched %d, vehicles %d, tractor is number %d of %d bodies;"), bKnown ? 1 : 0, Known, Mine, Bodies);
			if (Frames == 1 || Frames == 20)
			{
				UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT bodies: %s"), *FString::Join(Names, TEXT(" | ")));
			}
			for (int32 i = 0; i < Core.NumSlots(); ++i)
			{
				if (Core.IsLive(i) && Core.Get(i).Stage < 2 && FVector::Dist2D(Core.Get(i).At * 100, Middle) < 450)
				{
					const FBreakThing& One = Core.Get(i);
					const FVector Off = One.At * 100 - Middle;
					Out += FString::Printf(TEXT(" #%d %s stage %d wear %.2f ahead %.2f side %.2f up %.2f turned %.0f knock %.2f;"), i, *Core.KindOf(i).Id.ToString().Replace(TEXT("field_vine_"), TEXT("")), One.Stage, One.Wear, (Off | Way) / 100,
						(Off | FVector(-Way.Y, Way.X, 0)) / 100, Off.Z / 100, One.Yaw - Way.Rotation().Yaw, One.NextKnock);
				}
			}
			return Out;
		}

		/** Breakable things within 5 m: kind, stage, metres ahead and to the side */
		FString ThingsAhead(UHoamatDestructionSubsystem& Break) const
		{
			const FBreakCore& Core = Break.GetCore();
			TArray<FString> Out;
			for (int32 i = 0; i < Core.NumSlots(); ++i)
			{
				const FVector Off = Core.IsLive(i) ? Core.Get(i).At * 100 - Tractor->GetActorLocation() : FVector(100000, 0, 0);
				if (Off.Size2D() < 500)
				{
					Out.Add(FString::Printf(TEXT("%s stage %d %.1f/%.1f"), *Core.KindOf(i).Id.ToString(), Core.Get(i).Stage, (Off | Way) / 100, (Off | FVector(-Way.Y, Way.X, 0)) / 100));
				}
			}
			return FString::Join(Out, TEXT(", "));
		}

		bool PutTractor(APlayerController& Player)
		{
			UHoamatVehicleData* Data = LoadObject<UHoamatVehicleData>(nullptr, TEXT("/Game/Hoamat/Vehicles/Fendt/DA_Fendt.DA_Fendt"));
			FVector Ground;
			if (!Data || !Hub()->FindGround(FVector2D(Before), Ground))
			{
				return false;
			}
			const FTransform At(Way.Rotation(), Ground + FVector(0, 0, 200));
			AHoamatVehicle* New = World->SpawnActorDeferred<AHoamatVehicle>(AHoamatVehicle::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			New->Data = Data;
			New->FinishSpawning(At);
			New->PlaceOnGround(Ground, Way.Rotation());
			Player.Possess(New);
			Player.SetViewTarget(New);
			Tractor = New;
			return true;
		}

		FString HowItStands() const
		{
			return FString::Printf(TEXT("%.1f m from the start, %.1f km/h, %d wheels on the ground, up %.2f, height %.2f m above where it began"), FVector::Dist2D(Tractor->GetActorLocation(), Start) / 100, Tractor->GetSpeedKmh(),
				Tractor->GetWheelsOnGround(), Tractor->GetActorUpVector().Z, (Tractor->GetActorLocation().Z - Start.Z) / 100);
		}

		/** A whole one far from the tractor, but near enough to be there */
		int32 FindWhole(UHoamatDestructionSubsystem& Break) const
		{
			const FBreakCore& Core = Break.GetCore();
			for (int32 i = 0; i < Core.NumSlots(); ++i)
			{
				const double Distance = IsRow(Break, i) ? FVector::Dist2D(Core.Get(i).At * 100, Tractor->GetActorLocation()) : 0;
				if (Distance < 3500 || Distance > 9000 || Core.Get(i).Stage != 0)
				{
					continue;
				}
				// what is hit takes its neighbours with it: none of them may be a section that the tractor has touched
				bool bFree = true;
				for (const TPair<int64, uint8>& One : Broken)
				{
					const int32 Touched = Core.FindById(One.Key);
					bFree &= !Core.IsLive(Touched) || FVector::Dist2D(Core.Get(Touched).At, Core.Get(i).At) > 20;
				}
				if (bFree)
				{
					return i;
				}
			}
			return INDEX_NONE;
		}

		/** The damage list around the vineyard */
		static TMap<int64, uint8> Sections(const UHoamatDamageSubsystem& List)
		{
			TMap<int64, uint8> Out;
			for (const FHoamatBroken& One : List.FindNear(FVector(Vineyard, 25000), 60000))
			{
				Out.Add(One.Id, One.Stage);
			}
			return Out;
		}
		static int32 Lying(const UHoamatDamageSubsystem& List)
		{
			int32 Out = 0;
			for (const TPair<int64, uint8>& One : Sections(List))
			{
				Out += One.Value >= 2 ? 1 : 0;
			}
			return Out;
		}
		/** The three of them agree */
		void Same(UHoamatFieldsSubsystem& Fields, UHoamatDestructionSubsystem& Break, const UHoamatDamageSubsystem& List, const FString& When)
		{
			int32 Different = 0;
			const TMap<int64, uint8> All = Sections(List);
			for (const TPair<int64, uint8>& One : All)
			{
				const int32 Thing = Break.GetCore().FindById(One.Key);
				Different += Thing == INDEX_NONE || Break.GetStage(Thing) != FMath::Min<int32>(One.Value, 2) ? 1 : 0;
			}
			const int32 Drawn = Fields.GetCounts().Broken;
			Check(Different == 0 && Drawn == All.Num(), FString::Printf(TEXT("%s: %d in the damage list, %d of them different in the destruction, %d drawn as broken"), *When, All.Num(), Different, Drawn));
		}
		void Go(int32 To)
		{
			Step = To;
			Since = FPlatformTime::Seconds();
			Began = World->GetTimeSeconds();
		}
		bool Waited(float Seconds) const { return World->GetTimeSeconds() > Began + Seconds; }
		bool Check(bool bOk, const FString& What)
		{
			Failed += bOk ? 0 : 1;
			Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
			UE_LOG(LogHoamatTogether, Display, TEXT("HOAMAT %s"), *Report.Last());
			return bOk;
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
	FDelayedAutoRegisterHelper StartFieldsBreakTest(EDelayedRegisterRunPhase::ObjectSystemReady, []
	{
		FString Report;
		if (FParse::Value(FCommandLine::Get(), TEXT("HoamatFieldsBreakTest="), Report))
		{
			const TSharedRef<FFieldsBreakTest> Test = MakeShared<FFieldsBreakTest>(Report);
			FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([Test](UWorld* World) { Test->MapLoaded(World); });
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float Seconds) { return Test->Tick(Seconds); }));
		}
	});
}

#endif
