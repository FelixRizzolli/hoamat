#include "HoamatAnimalModel.h"
#include "HoamatAnimalScenes.h"
#include "HoamatAnimalsSubsystem.h"

#include "Animation/AnimSequence.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString Content(const TCHAR* Name)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Animals") / Name));
		return Text;
	}

	/** A world with a floor at 2 m and a wall, without a map */
	struct FAnimalTestWorld
	{
		UWorld* World = nullptr;
		UHoamatAnimalsSubsystem* Animals = nullptr;

		FAnimalTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			Box(FVector(0, 0, 100), FVector(60000, 60000, 100));
			Animals = World->GetSubsystem<UHoamatAnimalsSubsystem>();
			Animals->SetConditions(12, 6, 24, 0);
			Animals->SetViewer(FVector::ZeroVector);
		}
		~FAnimalTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		AActor* Box(const FVector& At, const FVector& Half, ECollisionChannel Channel = ECC_WorldStatic)
		{
			AActor* Actor = World->SpawnActor<AActor>();
			UBoxComponent* Shape = NewObject<UBoxComponent>(Actor);
			Shape->SetBoxExtent(Half);
			Shape->SetCollisionProfileName(TEXT("BlockAll"));
			Shape->SetCollisionObjectType(Channel);
			Actor->SetRootComponent(Shape);
			Shape->RegisterComponent();
			Actor->SetActorLocation(At);
			return Actor;
		}

		void Run(float Seconds)
		{
			for (int32 i = 0; i < FMath::RoundToInt32(Seconds * 60); ++i)
			{
				World->Tick(LEVELTICK_All, 1 / 60.f);
				++GFrameCounter;
			}
		}

		FAnimalGroupData Group(const TCHAR* Species, int32 Count, const FVector2D& At, float Radius) const
		{
			FAnimalGroupData Out;
			Out.Id = FName(*FString::Printf(TEXT("%s_%d_%d"), Species, int32(At.X), int32(At.Y)));
			Out.Species = Animals->GetCore().Data.Find(Species);
			Out.Count = Count;
			Out.At = At;
			Out.Radius = Radius;
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatAnimalsScenesTest, "Hoamat.Animals.Scenes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The same scenes as in the simulation without the engine */
bool FHoamatAnimalsScenesTest::RunTest(const FString& Parameters)
{
	FAnimalData Data;
	Data.AddSpecies(Content(TEXT("animals.json")));
	Data.AddGroups(Content(TEXT("groups.json")));
	for (const FString& Problem : Data.Problems)
	{
		AddError(Problem);
	}
	TestTrue(TEXT("species and herds are there"), Data.Species.Num() > 20 && Data.Groups.Num() > 500);
	FAnimalScenes Scenes(Data);
	Scenes.RunAll();
	for (const FString& Note : Scenes.Notes)
	{
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s"), *Note);
	}
	for (const FString& Fail : Scenes.Failed)
	{
		AddError(Fail);
	}
	UE_LOG(LogTemp, Display, TEXT("HOAMAT %d of %d checks failed"), Scenes.Failed.Num(), Scenes.Checks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatAnimalsModelTest, "Hoamat.Animals.Model", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The real cow: complete, near ones with a skeleton, and it lies down and gets up instead of jumping between poses */
bool FHoamatAnimalsModelTest::RunTest(const FString& Parameters)
{
	FAnimalTestWorld Test;
	FAnimalModel* Model = Test.Animals->GetModel(TEXT("cow"));
	if (!TestNotNull(TEXT("the cow has a model"), Model) || !TestNotNull(TEXT("the calf has one too"), Test.Animals->GetModel(TEXT("calf"))))
	{
		return false;
	}
	TestEqual(TEXT("breeds"), Model->CountVariants(), 3);
	for (const TCHAR* Name : { TEXT("Stand"), TEXT("Graze"), TEXT("Lie"), TEXT("Walk"), TEXT("Run"), TEXT("Alert"), TEXT("Jump"), TEXT("Tumble"), TEXT("GetUp"), TEXT("LieDown") })
	{
		const int32 Index = Model->Find(Name);
		if (TestTrue(FString::Printf(TEXT("motion %s"), Name), Index != INDEX_NONE))
		{
			const FAnimalModel::FMotion& Motion = Model->Get(Index);
			TestTrue(FString::Printf(TEXT("%s is as long as the far version: %.2f and %.2f s"), Name, Motion.Clip->GetPlayLength(), Motion.Seconds), FMath::Abs(Motion.Clip->GetPlayLength() - Motion.Seconds) < 0.07f);
		}
	}
	FAnimal Cow;
	Cow.Id = 1;
	const auto Run = [&](EAnimalPose Pose, float Seconds)
	{
		Cow.Pose = Pose;
		for (float Left = Seconds; Left > 0; Left -= 1 / 30.f)
		{
			Model->Begin(1 / 30.f);
			Model->Add(Cow, 0, true, FVector(1000, 0, 0), 1.42f, FVector::ZeroVector);
			Model->End();
		}
		return Model->GetShown()[0].Motion;
	};
	TestEqual(TEXT("stands"), Run(EAnimalPose::Stand, 1), Model->Find(TEXT("Stand")));
	TestEqual(TEXT("lies down first"), Run(EAnimalPose::Lie, 1), Model->Find(TEXT("LieDown")));
	TestEqual(TEXT("then lies"), Run(EAnimalPose::Lie, 4), Model->Find(TEXT("Lie")));
	TestEqual(TEXT("gets up first"), Run(EAnimalPose::Graze, 1), Model->Find(TEXT("GetUp")));
	TestEqual(TEXT("then grazes"), Run(EAnimalPose::Graze, 2), Model->Find(TEXT("Graze")));
	TestEqual(TEXT("one with a skeleton"), Model->CountNear(), 1);
	Model->Begin(0);
	for (int32 i = 0; i < 60; ++i)
	{
		Cow.Id = i + 1;
		Model->Add(Cow, i, false, FVector(i * 200, 0, 0), 1.42f, FVector::ZeroVector);
	}
	Model->End();
	TestEqual(TEXT("only the nearest have a skeleton"), Model->CountNear(), Model->NearMost);
	TestEqual(TEXT("all others are drawn too"), Model->CountFar(), 60 - Model->NearMost);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatAnimalsWorldTest, "Hoamat.Animals.World", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHoamatAnimalsWorldTest::RunTest(const FString& Parameters)
{
	FAnimalTestWorld Test;
	UHoamatAnimalsSubsystem& Animals = *Test.Animals;
	Test.Box(FVector(1500, 0, 300), FVector(50, 6000, 300));
	Animals.UseGroups({ Test.Group(TEXT("cow"), 6, FVector2D(0, 0), 10), Test.Group(TEXT("hen"), 8, FVector2D(-40, 0), 6), Test.Group(TEXT("pigeon"), 10, FVector2D(0, 40), 8) });
	Test.Run(1);
	TestEqual(TEXT("all animals are there"), Animals.GetCore().Count(), 24);
	TestEqual(TEXT("all animals are drawn"), Animals.CountDrawn(), 24);
	bool bOnFloor = true;
	for (const FHoamatAnimalInfo& Info : Animals.FindNear(FVector::ZeroVector, 10000, TEXT("cow")))
	{
		bOnFloor = bOnFloor && FMath::Abs(Info.Location.Z - 200) < 5;
	}
	TestTrue(TEXT("cows stand on the floor"), bOnFloor);
	TestEqual(TEXT("no bodies without vehicles"), Animals.CountBodies(), 0);

	// a slow vehicle meets a solid cow
	FAnimalMover Car;
	Car.Id = 900;
	Car.At = FVector2D(-9, 0);
	Car.Up = 2;
	Car.Length = 2;
	Car.Width = 0.8f;
	Car.bVehicle = true;
	Animals.MoreMovers = [&Car](TArray<FAnimalMover>& Out) { Out.Add(Car); };
	Test.Run(0.2f);
	TestEqual(TEXT("cows near a slow vehicle are solid"), Animals.CountBodies(), 6);
	const TArray<FHoamatAnimalInfo> Cows = Animals.FindNear(FVector::ZeroVector, 10000, TEXT("cow"));
	if (Cows.Num())
	{
		FHitResult Hit;
		const FVector Above = Cows[0].Location + FVector(0, 0, 400);
		TestTrue(TEXT("a cow stops things"), Test.World->LineTraceSingleByObjectType(Hit, Above, Above - FVector(0, 0, 390), FCollisionObjectQueryParams(ECC_Pawn)) && Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("HoamatAnimal")));
	}
	// a person beside it is stopped, a vehicle that comes along fast is not
	Animals.MoreMovers = nullptr;
	if (Cows.Num())
	{
		FAnimalMover Person;
		Person.Id = 901;
		Person.At = FVector2D(Cows[0].Location.X / 100 - 1.9, Cows[0].Location.Y / 100);
		Person.Up = 2;
		Animals.MoreMovers = [&Person](TArray<FAnimalMover>& Out) { Out.Add(Person); };
		Test.Run(1 / 30.f);
		TestTrue(TEXT("a cow is solid for a person"), Animals.CountBodies() > 0);
		int32 Wrong = 0;
		for (TActorIterator<AHoamatAnimalBody> It(Test.World); It; ++It)
		{
			Wrong += It->Animal != INDEX_NONE && (It->Box->GetCollisionResponseToChannel(ECC_Vehicle) != ECR_Ignore || It->Box->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block);
		}
		TestEqual(TEXT("but not for vehicles"), Wrong, 0);
	}
	Animals.MoreMovers = [&Car](TArray<FAnimalMover>& Out) { Out.Add(Car); };
	Car.Velocity = FVector2D(20, 0);
	Test.Run(1 / 30.f);
	TestEqual(TEXT("nobody drives fast into a solid cow"), Animals.CountBodies(), 0);
	Animals.MoreMovers = nullptr;

	// a bang sends the flock up; nobody goes through the wall
	Animals.ReportBang(FVector(-2000, 0, 200), 1);
	Test.Run(3);
	bool bUp = false, bThrough = false;
	for (const FHoamatAnimalInfo& Info : Animals.FindNear(FVector::ZeroVector, 100000, TEXT("pigeon")))
	{
		bUp = bUp || Info.Location.Z > 500;
	}
	Test.Run(8);
	for (const FHoamatAnimalInfo& Info : Animals.FindNear(FVector::ZeroVector, 100000, TEXT("cow")))
	{
		bThrough = bThrough || Info.Location.X > 1450;
	}
	TestTrue(TEXT("pigeons fly up"), bUp);
	TestFalse(TEXT("cows run through a wall"), bThrough);

	// a herd gets out, is saved and loaded
	FAnimalGroupData Pasture = Test.Group(TEXT("goat"), 7, FVector2D(-100, -100), 18);
	Pasture.Area = { FVector2D(-118, -118), FVector2D(-82, -118), FVector2D(-82, -82), FVector2D(-118, -82) };
	Animals.UseGroups({ Pasture }, 5);
	Animals.SetViewer(FVector(-10000, -10000, 300));
	Test.Run(1);
	TestTrue(TEXT("the pasture has a fence"), Animals.OpenFence(FVector(-8200, -10000, 200)));
	TestFalse(TEXT("there is no fence here"), Animals.OpenFence(FVector(5000, 5000, 200)));
	for (int32 i = 0; i < 90 && !Animals.GetCore().GetHerds()[0].bEscaped; ++i)
	{
		Test.Run(10);
	}
	const FHoamatAnimalsSave Save = Animals.GetSave();
	TestTrue(TEXT("escaped goats are saved"), Save.Herds.Num() == 1 && Save.Herds[0].bEscaped);
	Animals.UseGroups({ Pasture }, 9);
	Animals.SetSave(Save);
	Test.Run(0.5f);
	TestTrue(TEXT("and are still out after loading"), Animals.GetCore().GetHerds().Num() == 1 && Animals.GetCore().GetHerds()[0].bEscaped);
	Animals.BringHome(Pasture.Id);
	Test.Run(0.5f);
	TestEqual(TEXT("the owner brought them home"), Animals.GetSave().Herds.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoamatAnimalsCostTest, "Hoamat.Animals.Cost", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** How much time they need: an ordinary place and everything at once */
bool FHoamatAnimalsCostTest::RunTest(const FString& Parameters)
{
	FAnimalTestWorld Test;
	UHoamatAnimalsSubsystem& Animals = *Test.Animals;
	for (const int32 Herds : { 12, 60 })
	{
		TArray<FAnimalGroupData> Groups;
		const TCHAR* Kinds[] = { TEXT("cow"), TEXT("hen"), TEXT("goat"), TEXT("sparrow"), TEXT("sheep"), TEXT("swallow") };
		for (int32 i = 0; i < Herds; ++i)
		{
			// a spiral, so that near, middle and far are all there
			const float Turn = i * 2.4f, Far = 12 * FMath::Sqrt(float(i));
			Groups.Add(Test.Group(Kinds[i % 6], 11, FVector2D(FMath::Cos(Turn) * Far, FMath::Sin(Turn) * Far), 8));
		}
		Animals.UseGroups(Groups, 3);
		Animals.MoreMovers = [&Test](TArray<FAnimalMover>& Out)
		{
			for (int32 i = 0; i < 20; ++i)
			{
				FAnimalMover& Mover = Out.AddDefaulted_GetRef();
				Mover.Id = 1000 + i;
				Mover.bVehicle = i < 10;
				Mover.Length = Mover.bVehicle ? 2 : 0.3f;
				Mover.Width = Mover.bVehicle ? 0.8f : 0.3f;
				Mover.Up = 2;
				Mover.Velocity = FVector2D(Mover.bVehicle ? 9 : 1, 0);
				Mover.At = FVector2D(FMath::Fmod(Test.World->GetTimeSeconds() * Mover.Velocity.X + i * 23, 200.) - 100, i * 9 - 90);
			}
		};
		Test.Run(3);
		TArray<float> Think, Draw;
		for (int32 i = 0; i < 600; ++i)
		{
			Test.Run(1 / 60.f);
			Think.Add(Animals.ThinkMs);
			Draw.Add(Animals.DrawMs);
		}
		Think.Sort();
		Draw.Sort();
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %d animals, 20 movers: thinking %.2f ms (99%%: %.2f), drawing %.2f ms (99%%: %.2f)"), Animals.GetCore().Count(), Think[300], Think[594], Draw[300], Draw[594]);
		TestTrue(TEXT("the animals need too much time"), Think[300] + Draw[300] < 6);
	}
	return true;
}

#endif
