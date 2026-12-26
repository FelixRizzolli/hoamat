#include "HoamatBreakStage.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformTime.h"
#include "PhysicsEngine/BodySetup.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** Hears what the neighbours would hear */
	class FHoamatBreakEar : public IHoamatDestructionGame
	{
	public:
		virtual void Broken(FName Repair, int64 Id, const FVector& Place, bool bPlayer) override { Crews.FindOrAdd(Repair) += 1; }
		virtual void PlayImpact(FName Material, const FVector& Place, float Strength) override { Sounds.FindOrAdd(Material) += 1; }
		virtual void Danger(const FVector& Place, float Radius, AActor* By) override { Dangers += 1; }
		virtual void VehicleHit(AActor* Vehicle, const FVector& Place, const FVector& Direction, float Kmh) override { Hits += 1; }
		virtual void Remember(int64 Id, const FVector& Place, uint8 Stage, float Yaw, bool bCrew) override
		{
			IHoamatDestructionGame::Remember(Id, Place, Stage, Yaw, bCrew);
			Burnt += Stage == 3 ? 1 : 0;
		}
		virtual void FireBegan(int32 Fire, const FVector& Place, bool bPlayer) override { Fires += 1; }
		virtual void FireOut(int32 Fire, const FVector& Place) override { Fires -= 1; Out += 1; }
		virtual void LampChanged(int64 Id, const FVector& Place, bool bLit) override { Dark += bLit ? -1 : 1; }

		TMap<FName, int32> Crews, Sounds;
		int32 Dangers = 0, Hits = 0, Dark = 0, Burnt = 0, Fires = 0, Out = 0;
	};

	/** A small world with physics, without a map */
	struct FBreakWorld
	{
		UWorld* World = nullptr;
		UHoamatDestructionSubsystem* Break = nullptr;
		AHoamatBreakStage* Stage = nullptr;
		FHoamatBreakEar Ear;
		/** The part of this module and the whole frame, in ms */
		TArray<float> Own, Frame;
		int32 MostActive = 0, MostResting = 0, MostSmall = 0, MostSolid = 0;

		FBreakWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			// without a game mode nobody tells the actors that it has begun
			World->GetWorldSettings()->NotifyBeginPlay();
			Break = World->GetSubsystem<UHoamatDestructionSubsystem>();
			Break->SetGame(&Ear);
			Stage = World->SpawnActor<AHoamatBreakStage>();
			Stage->BuildGround();
		}
		~FBreakWorld()
		{
			Break->SetGame(nullptr);
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
		/** Frames in a second, and every how many frames one takes a tenth of a second, 0: never */
		float Rate = 60;
		int32 Hitch = 0;

		void Run(float Seconds, TFunctionRef<bool()> Until = [] { return false; })
		{
			for (int32 i = 0; i < FMath::RoundToInt32(Seconds * Rate) && !Until(); ++i)
			{
				const double Begin = FPlatformTime::Seconds();
				World->Tick(LEVELTICK_All, Hitch > 0 && i % Hitch == Hitch - 1 ? 0.1f : 1 / Rate);
				GFrameCounter++;
				Frame.Add(float((FPlatformTime::Seconds() - Begin) * 1000));
				const FHoamatDestructionCounts Now = Break->GetCounts();
				Own.Add(Now.Milliseconds);
				MostActive = FMath::Max(MostActive, Now.Active);
				MostResting = FMath::Max(MostResting, Now.Resting);
				MostSmall = FMath::Max(MostSmall, Now.Small);
				MostSolid = FMath::Max(MostSolid, Now.Solid);
			}
		}
		int32 Count(int32 InStage) const
		{
			int32 Sum = 0;
			const FBreakCore& Core = Break->GetCore();
			for (int32 i = 0; i < Core.NumSlots(); ++i)
			{
				Sum += Core.IsLive(i) && Core.Get(i).Stage == InStage;
			}
			return Sum;
		}
		static float Of(TArray<float> From, float Part)
		{
			From.Sort();
			return From.Num() > 0 ? From[FMath::Min(From.Num() - 1, int32(From.Num() * Part))] : 0;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakTractorTest, "Hoamat.Destruction.Tractor", Flags)

/** The worst case: a tractor of four tonnes straight through 20 rows of vines, then a car */
bool FHoamatBreakTractorTest::RunTest(const FString& Parameters)
{
	FBreakWorld Test;
	const double Begin = FPlatformTime::Seconds();
	const int32 Things = Test.Stage->BuildVines(20, 60, FVector(0, 0, 0), TEXT("vine_steel"), TEXT("vine_end"), 1.92);
	UE_LOG(LogTemp, Display, TEXT("HOAMAT vineyard: %d things, %d instances, built in %.0f ms"), Things, Test.Break->GetCounts().Instances, (FPlatformTime::Seconds() - Begin) * 1000);
	TestEqual(TEXT("20 rows with 12 sections and two end posts"), Things, 280);
	Test.Run(1);
	const float Idle = FBreakWorld::Of(Test.Own, 0.5f), IdleFrame = FBreakWorld::Of(Test.Frame, 0.5f);
	Test.Own.Reset();
	Test.Frame.Reset();

	AHoamatBreakDummy* Tractor = Test.Stage->Drive(FVector(0.6, -8, 0), 90, 22, true);
	float Slowest = 100;
	bool bTold = false;
	Test.Run(16, [&]
	{
		Slowest = FMath::Min(Slowest, Tractor->Kmh());
		if (Tractor->Kmh() < 1 && !bTold)
		{
			bTold = true;
			FHitResult Hit;
			FCollisionQueryParams Query;
			Query.AddIgnoredActor(Tractor);
			const FVector From = Tractor->GetActorLocation();
			Test.World->SweepSingleByChannel(Hit, From, From + Tractor->GetActorForwardVector() * 60, Tractor->GetActorQuat(), ECC_Vehicle, FCollisionShape::MakeBox(FVector(190, 75, 110)), Query);
			UE_LOG(LogTemp, Display, TEXT("HOAMAT tractor stands at %s, yaw %.0f, before it %s of %s, mass %.0f"), *From.ToCompactString(), Tractor->GetActorRotation().Yaw, *GetNameSafe(Hit.GetComponent()), *GetNameSafe(Hit.GetActor()), Hit.GetComponent() ? Hit.GetComponent()->GetMass() : 0.f);
		}
		return Tractor->GetActorLocation().Y > 4300;
	});
	UE_LOG(LogTemp, Display, TEXT("HOAMAT tractor: at y = %.1f m after %.1f s, slowest %.1f km/h; %d broken, %d hang"), Tractor->GetActorLocation().Y / 100, Test.Own.Num() / 60.f, Slowest, Test.Count(2), Test.Count(1));
	UE_LOG(LogTemp, Display, TEXT("HOAMAT tractor: destruction %.3f ms idle, %.3f median, %.3f in 99 of 100 frames, %.3f worst; whole frame %.2f idle, %.2f median, %.2f worst"), Idle, FBreakWorld::Of(Test.Own, 0.5f), FBreakWorld::Of(Test.Own, 0.99f), FBreakWorld::Of(Test.Own, 1),
		IdleFrame, FBreakWorld::Of(Test.Frame, 0.5f), FBreakWorld::Of(Test.Frame, 1));
	UE_LOG(LogTemp, Display, TEXT("HOAMAT tractor: at most %d pieces move, %d lie, %d small, %d solid; vehicle hits %d, danger %d"), Test.MostActive, Test.MostResting, Test.MostSmall, Test.MostSolid, Test.Ear.Hits, Test.Ear.Dangers);
	const int32 Hanging = Test.Break->NumHanging(), Lying = Test.Break->GetCounts().Resting;
	UE_LOG(LogTemp, Display, TEXT("HOAMAT tractor: %d of %d lying pieces hang in the air"), Hanging, Lying);
	TestTrue(TEXT("Pieces lie on the ground"), Hanging * 50 <= Lying);
	const FBreakLimits& Limits = Test.Break->GetData().Limits;
	TestTrue(TEXT("It is through"), Tractor->GetActorLocation().Y > 4000);
	TestTrue(TEXT("Every row is broken"), Test.Count(2) >= 20 && Test.Count(2) <= 60);
	TestTrue(TEXT("It never stops"), Slowest > 5);
	TestTrue(TEXT("Limits"), Test.MostActive <= Limits.Active && Test.MostResting <= Limits.Resting && Test.MostSmall <= Limits.Small && Test.MostSolid <= Limits.Solid);
	TestTrue(TEXT("Crews are called"), Test.Ear.Crews.FindRef(TEXT("vines")) == Test.Count(2));
	TestTrue(TEXT("Vines are heard"), Test.Ear.Sounds.FindRef(TEXT("Vines")) > 0 && Test.Ear.Dangers > 0 && Test.Ear.Hits >= 20);
	Tractor->Destroy();

	// everything comes to rest
	Test.Run(10);
	TestTrue(TEXT("Nothing moves any more"), Test.Break->GetCounts().Active < 12);

	AHoamatBreakDummy* Car = Test.Stage->Drive(FVector(-20, -6, 0), 90, 50, false);
	Test.Run(8);
	const double Went = Car->GetActorLocation().Y / 100 + 2.05;
	UE_LOG(LogTemp, Display, TEXT("HOAMAT car of 1300 kg with 50 km/h: %.0f rows deep, %.1f km/h left"), Went / 1.92, Car->Kmh());
	TestTrue(TEXT("A car gets stuck in the vines"), Went > 1.92 * 3 && Went < 1.92 * 17 && Car->Kmh() < 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakSlantTest, "Hoamat.Destruction.Slant", Flags)

/** Rows that are not quite across the way must not hold a tractor like a wall, at any frame rate and among many other bodies */
bool FHoamatBreakSlantTest::RunTest(const FString& Parameters)
{
	struct FRound
	{
		float Rate;
		int32 Hitch, Others;
	};
	for (const FRound& Round : { FRound{ 60, 0, 0 }, FRound{ 30, 0, 0 }, FRound{ 60, 7, 0 }, FRound{ 60, 0, 80 } })
	{
		for (const float Turn : { 0.f, 1.f, -2.f, 6.f, -15.f })
		{
			FBreakWorld Test;
			Test.Rate = Round.Rate;
			Test.Hitch = Round.Hitch;
			TArray<int32> Rows;
			for (int32 i = 0; i < 5; ++i)
			{
				Rows.Add(Test.Break->AddThing(TEXT("vine_steel"), FVector(20, i * 400, 0), Turn));
			}
			// more bodies than the destruction looks after, all found before the tractor
			for (int32 i = 0; i < Round.Others; ++i)
			{
				AHoamatBreakDummy* Other = Test.Stage->Drive(FVector(-60 + (i % 20) * 6, -40 - (i / 20) * 6, 0), 0, 0, false);
				Other->Body->SetCollisionObjectType(ECC_PhysicsBody);
			}
			AHoamatBreakDummy* Tractor = Test.Stage->Drive(FVector(0, -8, 0), 90, 23, true);
			float Slowest = 100;
			Test.Run(6, [&]
			{
				Slowest = FMath::Min(Slowest, Tractor->Kmh());
				return Tractor->GetActorLocation().Y > 1900;
			});
			int32 Down = 0;
			for (const int32 Row : Rows)
			{
				Down += Test.Break->GetStage(Row) == 2;
			}
			const FString Name = FString::Printf(TEXT("%.0f frames a second, long one every %d, %d others, rows turned by %.0f"), Round.Rate, Round.Hitch, Round.Others, Turn);
			UE_LOG(LogTemp, Display, TEXT("HOAMAT slant: %s: %d of 5 down, slowest %.1f km/h, y %.1f m"), *Name, Down, Slowest, Tractor->GetActorLocation().Y / 100);
			TestEqual(*(Name + TEXT(": all rows are down")), Down, 5);
			TestTrue(*(Name + TEXT(": nothing stops it")), Slowest > 8);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakVillageTest, "Hoamat.Destruction.Village", Flags)

bool FHoamatBreakVillageTest::RunTest(const FString& Parameters)
{
	FBreakWorld Test;
	UHoamatDestructionSubsystem* Break = Test.Break;
	TestEqual(TEXT("Mistakes in the data"), Break->GetData().Problems.Num(), 0);
	Test.Stage->BuildVillage(FVector(0, 0, 0));
	Test.Run(0.5f);
	TestEqual(TEXT("Nothing breaks by itself"), Test.Count(0), Break->GetCounts().Things);
	UE_LOG(LogTemp, Display, TEXT("HOAMAT village: %d things, %d instances"), Break->GetCounts().Things, Break->GetCounts().Instances);

	// a car along the market
	AHoamatBreakDummy* Car = Test.Stage->Drive(FVector(-19, -2.9, 0), 0, 55, false);
	Test.Run(2.5f);
	UE_LOG(LogTemp, Display, TEXT("HOAMAT car through the market: %d broken, crates %d, stalls %d, %.0f km/h left"), Test.Count(2), Test.Ear.Crews.FindRef(TEXT("crates")), Test.Ear.Crews.FindRef(TEXT("stall")), Car->Kmh());
	TestEqual(TEXT("Both stalls are down, with what lay on them"), Test.Ear.Crews.FindRef(TEXT("stall")), 2);
	TestTrue(TEXT("Crates too"), Test.Ear.Crews.FindRef(TEXT("crates")) >= 3);
	Car->Destroy();

	// what holds: a slow car at a dry wall is stopped by physics
	Car = Test.Stage->Drive(FVector(20, -3, 0), 90, 9, false);
	Test.Run(4);
	TestTrue(TEXT("A dry wall holds a slow car"), Car->GetActorLocation().Y < 0.3 * 100);
	TestEqual(TEXT("and stands"), Break->GetStage(Break->FindThing(FVector(2050, 200, 50), 80)) == 2, false);
	Car->Destroy();
	AHoamatBreakDummy* Tractor = Test.Stage->Drive(FVector(17.6, -8, 0), 90, 35, true);
	Test.Run(1.8f);
	TestTrue(TEXT("A tractor makes a hole"), Break->GetStage(Break->FindThing(FVector(1750, 200, 50), 80)) == 2);
	Tractor->Destroy();

	// street goes dark
	const int32 Before = Test.Ear.Dark;
	Break->HitAt(FVector(650, 40, 50), FVector(0, 1, 0), 40, 5, nullptr);
	Test.Run(0.2f);
	TestTrue(TEXT("The street goes dark"), Test.Ear.Dark - Before >= 4);

	// a blow as damage, as HoamatPlayer gives it, through the collision box
	const int32 Bin = Break->AddThing(TEXT("window_old"), FVector(300, 3000, 90), 0);
	AHoamatBreakDummy* Near = Test.Stage->Drive(FVector(3, 26.5, 0), 0, 0, false);
	Test.Run(0.4f);
	FHitResult Hit;
	const bool bHit = Test.World->LineTraceSingleByChannel(Hit, FVector(300, 2900, 150), FVector(300, 3100, 150), ECC_Visibility);
	TestTrue(TEXT("An untouched thing near a vehicle is solid"), bHit && Hit.GetActor());
	if (bHit && Hit.GetActor())
	{
		Hit.GetActor()->TakeDamage(8, FPointDamageEvent(8, Hit, FVector(0, 1, 0), nullptr), nullptr, nullptr);
		Test.Run(0.1f);
		TestEqual(TEXT("A fist breaks a window"), Break->GetStage(Bin), 2);
		TestFalse(TEXT("The way is free"), Test.World->LineTraceSingleByChannel(Hit, FVector(300, 2900, 150), FVector(300, 3100, 150), ECC_Visibility));
	}
	Near->Destroy();

	// explosion in front of the house
	Break->Explode(FVector(-700, -100, 120), 0.8f, nullptr);
	Test.Run(3);
	UE_LOG(LogTemp, Display, TEXT("HOAMAT explosion: windows %d, doors %d, front %d; at most %d pieces; destruction worst %.2f ms"), Test.Ear.Crews.FindRef(TEXT("window")), Test.Ear.Crews.FindRef(TEXT("door")), Test.Ear.Crews.FindRef(TEXT("house_front")), Test.MostActive, FBreakWorld::Of(Test.Own, 1));
	TestTrue(TEXT("Windows burst"), Test.Ear.Crews.FindRef(TEXT("window")) >= 6);
	const int32 Cross = Break->FindThing(FVector(3700, -960, 100), 100);
	Break->Explode(FVector(3700, -900, 100), 1, nullptr);
	Test.Run(1);
	TestEqual(TEXT("The wayside cross stands"), Break->GetStage(Cross), 0);

	// the same after loading: another registration with the same list
	const int32 Broken = Test.Count(2);
	Break->CompareAll();
	TestEqual(TEXT("The damage list knows all of it"), Test.Count(2), Broken);
	const int32 Instances = Break->GetCounts().Instances;
	FHoamatBreakEar Fresh;
	Break->SetGame(&Fresh);
	TestEqual(TEXT("A new game is whole"), Test.Count(0), Break->GetCounts().Things);
	Break->SetGame(&Test.Ear);
	TestEqual(TEXT("The old game is broken again"), Test.Count(2), Broken);
	TestEqual(TEXT("Nothing is drawn twice"), Break->GetCounts().Instances, Instances);

	// sections that another module draws, registered in one frame, from two sides
	const double Begin = FPlatformTime::Seconds();
	int32 First = INDEX_NONE;
	for (int32 i = 0; i < 100; ++i)
	{
		const int32 Place = i < 50 ? i : 149 - i;
		const int32 One = Break->AddThing(TEXT("vine_steel"), FVector(-10000 + Place * 500, 6000, 0), 0);
		First = i == 0 ? One : First;
	}
	const int32 Post = Break->AddThing(TEXT("vine_end"), FVector(-10000 + 99 * 500 + 255, 6000, 0), 180);
	const double Took = (FPlatformTime::Seconds() - Begin) * 1000;
	int32 Chain = 1;
	for (int32 One = First; Break->GetCore().Get(One).Next != INDEX_NONE && Chain < 200; ++Chain)
	{
		One = Break->GetCore().Get(One).Next;
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT 100 sections added and joined in %.2f ms"), Took);
	TestEqual(TEXT("A row that comes from two sides is one row, with its end post"), Chain, 101);
	TestTrue(TEXT("The end post is the last"), Break->GetCore().Get(Post).Prev != INDEX_NONE && Break->GetCore().Get(Post).Next == INDEX_NONE);

	// crews
	FBreakCore& Core = Break->GetCore();
	for (int32 i = 0; i < Core.NumSlots(); ++i)
	{
		if (Core.IsLive(i) && Core.Get(i).Stage > 0)
		{
			Break->RepairThing(Core.Get(i).Id);
		}
	}
	Test.Run(0.1f);
	TestEqual(TEXT("All repaired"), Test.Count(0), Break->GetCounts().Things);
	Break->CompareAll();
	TestEqual(TEXT("For the damage list too"), Test.Count(0), Break->GetCounts().Things);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakAdoptTest, "Hoamat.Destruction.MapMeshes", Flags)

/** Instanced meshes of a map become things and come back whole */
bool FHoamatBreakAdoptTest::RunTest(const FString& Parameters)
{
	FBreakWorld Test;
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	// a mesh with the name of a prop
	UStaticMesh* Rail = DuplicateObject<UStaticMesh>(Mesh, GetTransientPackage(), TEXT("SM_Prop_RailBeamTest"));
	AActor* Props = Test.World->SpawnActor<AActor>();
	UInstancedStaticMeshComponent* Many = NewObject<UInstancedStaticMeshComponent>(Props);
	Props->SetRootComponent(Many);
	Many->SetStaticMesh(Rail);
	Many->SetCollisionProfileName(TEXT("BlockAll"));
	Many->RegisterComponent();
	for (int32 i = 0; i < 6; ++i)
	{
		Many->AddInstance(FTransform(FRotator(0, 0, 0), FVector(0, i * 200, 0), FVector(0.1, 2, 1.2)), true);
	}
	// a post at a joint goes with a beam; a wire hangs between two poles and tears with one of them
	const auto Single = [&](const TCHAR* Name, const FVector& At, const FVector& Scale)
	{
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(Props);
		One->SetStaticMesh(DuplicateObject<UStaticMesh>(Mesh, GetTransientPackage(), Name));
		One->RegisterComponent();
		One->AddInstance(FTransform(FQuat::Identity, At, Scale), true);
		return One;
	};
	UInstancedStaticMeshComponent* Post = Single(TEXT("SM_Prop_RailPostTest"), FVector(0, 320, 0), FVector(0.1, 0.1, 1));
	Single(TEXT("SM_Prop_PoleTestA"), FVector(3000, 0, 0), FVector(0.2, 0.2, 8));
	Single(TEXT("SM_Prop_PoleTestB"), FVector(3000, 3900, 0), FVector(0.2, 0.2, 8));
	Single(TEXT("SM_Prop_WiresTest"), FVector(3000, 1950, 0), FVector(1, 39, 1));
	TestEqual(TEXT("Six rails, two poles and a wire"), Test.Break->Adopt(Props), 9);
	const int32 Third = Test.Break->FindThing(FVector(0, 400, 50), 50);
	TestTrue(TEXT("They are a row"), Third != INDEX_NONE && Test.Break->GetCore().Get(Third).Prev != INDEX_NONE && Test.Break->GetCore().Get(Third).Next != INDEX_NONE);
	const auto Solid = [&] { FHitResult Hit; return Test.World->LineTraceSingleByChannel(Hit, FVector(-300, 400, 30), FVector(300, 400, 30), ECC_Visibility); };
	Test.Run(0.1f);
	FHitResult Ground;
	TestTrue(TEXT("The ground is solid"), Test.World->LineTraceSingleByChannel(Ground, FVector(-3000, 0, 500), FVector(-3000, 0, -500), ECC_Visibility));
	UE_LOG(LogTemp, Display, TEXT("HOAMAT rail: physics state %d, %d simple shapes"), Many->IsPhysicsStateCreated(), Rail->GetBodySetup() ? Rail->GetBodySetup()->AggGeom.GetElementCount() : -1);
	TestTrue(TEXT("The mesh is solid"), Solid());
	Test.Break->HitAt(FVector(0, 400, 50), FVector(1, 0, 0), 200, 100, nullptr);
	Test.Run(0.8f);
	FTransform Now;
	Many->GetInstanceTransform(2, Now, true);
	TestTrue(TEXT("The mesh is gone"), Now.GetScale3D().IsNearlyZero() && !Solid());
	TestEqual(TEXT("Broken"), Test.Break->GetStage(Third), 2);
	Post->GetInstanceTransform(0, Now, true);
	TestTrue(TEXT("Its post is gone too"), Now.GetScale3D().IsNearlyZero());
	Test.Break->RepairThing(Test.Break->GetCore().Get(Third).Id);
	Test.Run(0.1f);
	Many->GetInstanceTransform(2, Now, true);
	TestTrue(TEXT("The mesh is back"), Now.GetScale3D().Equals(FVector(0.1, 2, 1.2), 0.001) && Solid());
	Post->GetInstanceTransform(0, Now, true);
	TestFalse(TEXT("The post is back"), Now.GetScale3D().IsNearlyZero());
	const int32 Pole = Test.Break->FindThing(FVector(3000, 3900, 50), 50), Wire = Test.Break->FindThing(FVector(3000, 1950, 740), 100);
	TestTrue(TEXT("Pole and wire are there"), Pole != INDEX_NONE && Wire != INDEX_NONE && Pole != Wire);
	Test.Break->HitAt(FVector(3000, 3900, 50), FVector(1, 0, 0), 900, 900, nullptr);
	Test.Run(0.3f);
	TestEqual(TEXT("The pole is broken"), Test.Break->GetStage(Pole), 2);
	TestEqual(TEXT("The wire tore with it"), Test.Break->GetStage(Wire), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakFireTest, "Hoamat.Destruction.Fire", Flags)

/** A fence burns: told once, people warned before the flames, saved and loaded, put out, stage 3 in the list */
bool FHoamatBreakFireTest::RunTest(const FString& Parameters)
{
	FBreakWorld Test;
	UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(Test.World);
	TestNotNull(TEXT("fire subsystem"), Fire);
	if (!Fire)
	{
		return false;
	}
	const TArray<int32> Fence = Test.Break->AddRow(TEXT("fence_wood"), NAME_None, FVector(0, 0, 0), FVector(5000, 0, 0));
	const int32 Cross = Test.Break->AddThing(TEXT("wayside_cross"), FVector(1000, 60, 0), 0, 1);
	Test.Run(1);
	TestEqual(TEXT("a match is too little"), Fire->Ignite(FVector(1000, 20, 50), 0.1f, nullptr), 0);
	TestTrue(TEXT("petrol is not"), Fire->Ignite(FVector(1000, 20, 50), 1, nullptr) > 0);
	TArray<float> Costs;
	const auto Flames = [Fire]
	{
		for (const FFireSpot& Spot : Fire->GetCore().GetSpots())
		{
			if (Spot.bFlames)
			{
				return true;
			}
		}
		return false;
	};
	Test.Run(3.5f, [&] { Costs.Add(Fire->GetMilliseconds()); return Flames(); });
	TestFalse(TEXT("no flames in the first seconds"), Flames());
	TestTrue(TEXT("people are warned while it smokes"), Test.Ear.Dangers > 0);
	Test.Run(120, [&] { Costs.Add(Fire->GetMilliseconds()); return false; });
	const int32 Burnt = Test.Ear.Burnt;
	TestTrue(FString::Printf(TEXT("something is burnt after two minutes: %d"), Burnt), Burnt > 0 && Burnt < Fence.Num());
	TestEqual(TEXT("one fire"), Test.Ear.Fires, 1);
	TestEqual(TEXT("the cross stands"), Test.Break->GetStage(Cross), 0);

	const FHoamatFireSave Save = Fire->GetSave();
	const int32 Before = Fire->GetCore().GetSpots().Num();
	Test.Break->CompareAll();
	Fire->SetSave(Save);
	Test.Run(1 / 60.f);
	TestTrue(TEXT("goes on after loading"), Before > 0 && FMath::Abs(Fire->GetCore().GetSpots().Num() - Before) <= 1);

	for (int32 i = 0; i < 40 && Fire->GetFires().Num() > 0; ++i)
	{
		for (const FHoamatFireInfo& One : Fire->GetFires())
		{
			Fire->Water(One.Place, 600, 60);
		}
		Test.Run(0.1f);
	}
	TestEqual(TEXT("water puts it out"), Fire->GetFires().Num(), 0);
	TestEqual(TEXT("told that it is out"), Test.Ear.Out, 1);
	Costs.Sort();
	AddInfo(FString::Printf(TEXT("fire: %d of %d burnt after two minutes; median %.3f, 99 %% %.3f, worst %.3f ms"), Burnt, Fence.Num(), Costs[Costs.Num() / 2], Costs[Costs.Num() * 99 / 100], Costs.Last()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatBreakRailTest, "Hoamat.Destruction.Rail", Flags)

/** Masts and wires as instances with the names of the railway: a mast falls and takes the wires on both sides with it */
bool FHoamatBreakRailTest::RunTest(const FString& Parameters)
{
	FBreakWorld Test;
	const auto Make = [&](const TCHAR* Name)
	{
		UStaticMesh* Mesh = DuplicateObject<UStaticMesh>(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")), GetTransientPackage(), Name);
		UInstancedStaticMeshComponent* One = NewObject<UInstancedStaticMeshComponent>(Test.Stage);
		One->SetStaticMesh(Mesh);
		One->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		One->RegisterComponent();
		return One;
	};
	UInstancedStaticMeshComponent* Masts = Make(TEXT("SM_RailMastOut"));
	UInstancedStaticMeshComponent* Wires = Make(TEXT("SM_RailWires"));
	for (int32 i = 0; i < 4; ++i)
	{
		Masts->AddInstance(FTransform(FVector(5000 * i, 0, 0)), true);
	}
	for (int32 i = 0; i < 3; ++i)
	{
		Wires->AddInstance(FTransform(FRotator::ZeroRotator, FVector(5000 * i, 20, 550), FVector(50 / 55.0, 1, 1)), true);
	}
	TestEqual(TEXT("four masts and three wires"), Test.Break->Adopt(Test.Stage), 7);
	const int32 Mast = Test.Break->FindThing(FVector(5000, 0, 0), 100), Wire = Test.Break->FindThing(FVector(2500, 20, 550), 100), Next = Test.Break->FindThing(FVector(7500, 20, 550), 100), Third = Test.Break->FindThing(FVector(12500, 20, 550), 100);
	if (!TestTrue(TEXT("mast and wires are found at their places"), Mast >= 0 && Wire >= 0 && Next >= 0 && Third >= 0))
	{
		return false;
	}
	Test.Break->HitAt(FVector(5000, 0, 100), FVector(0, 1, 0), 600, 60, nullptr);
	Test.Run(3);
	TestEqual(TEXT("mast down"), Test.Break->GetStage(Mast), 2);
	TestEqual(TEXT("wire before it torn"), Test.Break->GetStage(Wire), 2);
	TestEqual(TEXT("wire after it torn"), Test.Break->GetStage(Next), 2);
	TestTrue(TEXT("the third one still hangs"), Test.Break->GetStage(Third) < 2);
	FTransform At;
	Masts->GetInstanceTransform(1, At, true);
	TestTrue(TEXT("the mast that was built is hidden"), At.GetScale3D().Size() < 0.1);
	Test.Break->RepairThing(Test.Break->GetCore().Get(Mast).Id);
	Test.Run(0.2f);
	Masts->GetInstanceTransform(1, At, true);
	TestTrue(TEXT("and is back after the repair"), At.GetScale3D().Size() > 1);
	return true;
}

#endif
