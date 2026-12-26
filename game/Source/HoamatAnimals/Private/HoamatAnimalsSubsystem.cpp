#include "HoamatAnimalsSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HoamatAnimalModel.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatAnimals, Log, All);

namespace
{
	constexpr float Cm = 100;
	/** Bodies further from a vehicle than this are not needed, cm */
	constexpr float BodyReach = 3500;
	constexpr int32 MostBodies = 16;
	/** The same for persons, who must not walk through a cow, metres */
	constexpr float PersonReach = 3.5f;

	FVector ToCm(const FVector2D& At, float Up) { return FVector(At.X * Cm, At.Y * Cm, Up * Cm); }
	FVector2D ToMetres(const FVector& At) { return FVector2D(At.X / Cm, At.Y / Cm); }

	FString ContentFile(const TCHAR* Name)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Animals") / Name));
		return Text;
	}

	/** The world as the core sees it */
	struct FGround : IAnimalGround
	{
		const UWorld& World;
		FVector2D Viewer;

		FGround(const UWorld& InWorld, const FVector2D& InViewer) : World(InWorld), Viewer(InViewer) {}

		virtual bool Height(const FVector2D& At, float Near, float& Up) const override
		{
			// a new animal does not know its height yet
			const bool bNew = Near > 1e8f;
			const float From = bNew ? 3000.f : Near + 2.5f, To = bNew ? -100.f : Near - 25;
			FHitResult Hit;
			if (!World.LineTraceSingleByObjectType(Hit, ToCm(At, From), ToCm(At, To), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(HoamatAnimals))))
			{
				return false;
			}
			Up = float(Hit.ImpactPoint.Z / Cm);
			return true;
		}

		virtual bool IsBlocked(const FVector2D& From, const FVector2D& To, float Up) const override
		{
			const FVector2D Way = To - From;
			const double Size = Way.Size();
			if (Size < 0.001 || FVector2D::Distance(From, Viewer) > 60)
			{
				return false;
			}
			// a little further than the step, at the height of the chest
			const FVector2D End = From + Way * ((Size + 0.35) / Size);
			FHitResult Hit;
			return World.LineTraceSingleByObjectType(Hit, ToCm(From, Up + 0.45f), ToCm(End, Up + 0.45f), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(HoamatAnimals)))
				&& Hit.ImpactNormal.Z < 0.5;
		}
	};

	FLinearColor ColourOf(const FJsonObject& From, const TCHAR* Field)
	{
		FString Hex;
		return From.TryGetStringField(Field, Hex) ? FLinearColor(FColor::FromHex(Hex)) : FLinearColor::Gray;
	}

	FAutoConsoleCommandWithWorldAndArgs CommandList(TEXT("Hoamat.Animals.List"), TEXT("Which herds exist right now"), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		if (const UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(World))
		{
			for (const FAnimalHerd& Herd : Animals->GetCore().GetHerds())
			{
				UE_LOG(LogHoamatAnimals, Display, TEXT("%s: %d, %.0f m away%s"), *Animals->GetCore().Data.Groups[Herd.Group].Id.ToString(), Herd.Animals.Num(), Herd.Distance, Herd.bEscaped ? TEXT(", escaped") : TEXT(""));
			}
			UE_LOG(LogHoamatAnimals, Display, TEXT("thinking %.2f ms, drawing %.2f ms"), Animals->ThinkMs, Animals->DrawMs);
		}
	}));

	FAutoConsoleCommandWithWorldAndArgs CommandFence(TEXT("Hoamat.Animals.OpenFence"), TEXT("Opens the nearest fence within 12 m of the player"), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(World);
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		if (Animals && Player && Player->GetPawn())
		{
			UE_LOG(LogHoamatAnimals, Display, TEXT("%s"), Animals->OpenFence(Player->GetPawn()->GetActorLocation()) ? TEXT("open") : TEXT("no pasture here"));
		}
	}));
}

AHoamatAnimalBody::AHoamatAnimalBody()
{
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	RootComponent = Box;
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCollisionObjectType(ECC_Pawn);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetGenerateOverlapEvents(false);
	Box->SetCanEverAffectNavigation(false);
	Tags.Add(TEXT("HoamatAnimal"));
}

UHoamatAnimalsSubsystem* UHoamatAnimalsSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatAnimalsSubsystem>() : nullptr;
}

bool UHoamatAnimalsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatAnimalsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatAnimalsSubsystem, STATGROUP_Tickables);
}

void UHoamatAnimalsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Load();
}

void UHoamatAnimalsSubsystem::Deinitialize()
{
	bReady = false;
	Looks.Reset();
	Super::Deinitialize();
}

void UHoamatAnimalsSubsystem::Load()
{
	const FString Animals = ContentFile(TEXT("animals.json"));
	Core.Data = FAnimalData();
	if (Animals.IsEmpty())
	{
		UE_LOG(LogHoamatAnimals, Warning, TEXT("No Content/Hoamat/Animals/animals.json, no animals"));
		return;
	}
	Core.Data.AddSpecies(Animals);
	// the groups belong to one map
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* Maps = nullptr;
	FString File;
	const FString Map = UWorld::RemovePIEPrefix(GetWorld()->GetMapName());
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Animals), Root) && Root->TryGetObjectField(TEXT("maps"), Maps) && (*Maps)->TryGetStringField(Map, File))
	{
		Core.Data.AddGroups(ContentFile(*File));
	}
	for (const FString& Problem : Core.Data.Problems)
	{
		UE_LOG(LogHoamatAnimals, Warning, TEXT("%s"), *Problem);
	}
	Core.Start(uint32(FPlatformTime::Cycles()));
	MakeLooks(ContentFile(TEXT("models.json")));
	bReady = Core.Data.Groups.Num() > 0;
	UE_LOG(LogHoamatAnimals, Display, TEXT("%d species, %d herds and flocks on %s"), Core.Data.Species.Num(), Core.Data.Groups.Num(), *Map);
}

void UHoamatAnimalsSubsystem::UseGroups(const TArray<FAnimalGroupData>& Groups, uint32 Seed)
{
	Core.Data.Groups = Groups;
	Core.Start(Seed);
	bReady = Core.Data.Species.Num() > 0;
}

// --- shapes

void UHoamatAnimalsSubsystem::MakeLooks(const FString& Json)
{
	Looks.Reset();
	Looks.SetNum(Core.Data.Species.Num());
	Models.Reset();
	Models.SetNum(Core.Data.Species.Num());
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* List = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root->TryGetObjectField(TEXT("species"), List))
	{
		UE_LOG(LogHoamatAnimals, Warning, TEXT("models.json cannot be read, the animals are invisible"));
		return;
	}
	if (!Holder)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Holder = GetWorld()->SpawnActor<AActor>(Params);
		USceneComponent* Middle = NewObject<USceneComponent>(Holder);
		Holder->SetRootComponent(Middle);
		Middle->RegisterComponent();
	}
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	for (int32 i = 0; i < Looks.Num(); ++i)
	{
		const FAnimalSpecies& S = Core.Data.Species[i];
		const TSharedPtr<FJsonObject>* Item = nullptr;
		if (!(*List)->TryGetObjectField(S.Id.ToString(), Item))
		{
			UE_LOG(LogHoamatAnimals, Warning, TEXT("%s has no entry in models.json"), *S.Id.ToString());
			continue;
		}
		const FJsonObject& J = **Item;
		const TSharedPtr<FJsonObject>* Real = nullptr;
		if (J.TryGetObjectField(TEXT("model"), Real))
		{
			Models[i] = FAnimalModel::Load(**Real, *Holder, S.View);
			if (Models[i] && !FParse::Param(FCommandLine::Get(), TEXT("HoamatAnimalsBoth")))
			{
				continue;
			}
			UE_CLOG(!Models[i], LogHoamatAnimals, Warning, TEXT("%s: the model is not complete, a stand-in is drawn"), *S.Id.ToString());
		}
		FString Look, Mesh;
		J.TryGetStringField(TEXT("look"), Look);
		double Legs = 0.4;
		J.TryGetNumberField(TEXT("legs"), Legs);
		const FLinearColor Body = ColourOf(J, TEXT("body")), Second = ColourOf(J, TEXT("second"));

		const auto Add = [&](UStaticMesh* Shape, const FVector& At, const FVector& Size, int32 Role, const FLinearColor* Colour, bool bFar)
		{
			UInstancedStaticMeshComponent* Part = NewObject<UInstancedStaticMeshComponent>(Holder);
			Part->SetStaticMesh(Shape);
			if (Colour && Paint)
			{
				UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Paint, Part);
				Material->SetVectorParameterValue(TEXT("Color"), *Colour);
				Part->SetMaterial(0, Material);
			}
			Part->SetMobility(EComponentMobility::Movable);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetCanEverAffectNavigation(false);
			Part->SetCastShadow(S.Height > 0.2f || !bFar);
			Part->SetupAttachment(Holder->GetRootComponent());
			Part->RegisterComponent();
			Part->SetCullDistances(0, int32(S.View * 1.2f * Cm));
			FPart& New = Looks[i].AddDefaulted_GetRef();
			New.Mesh = Part;
			New.At = At;
			New.Size = Size;
			New.Role = Role;
			New.bFar = bFar;
		};

		const float L = S.Length, W = S.Width, H = S.Height, Leg = H * float(Legs);
		if (J.TryGetStringField(TEXT("mesh"), Mesh))
		{
			if (UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *Mesh))
			{
				Add(Model, FVector::ZeroVector, FVector::OneVector, 0, nullptr, true);
				continue;
			}
			UE_LOG(LogHoamatAnimals, Warning, TEXT("%s: no mesh %s"), *S.Id.ToString(), *Mesh);
		}
		if (Look == TEXT("four"))
		{
			Add(Ball, FVector(-L * 0.06, 0, (H + Leg * 0.85) / 2), FVector(L * 0.82, W, (H - Leg) * 1.15), 0, &Body, true);
			Add(Ball, FVector(L * 0.36, 0, H * 1.02), FVector(L * 0.24, W * 0.42, H * 0.42), 1, &Body, false);
			Add(Ball, FVector(L * 0.47, 0, H * 1.16), FVector(L * 0.24, W * 0.42, H * 0.2), 1, &Second, false);
			for (int32 k = 0; k < 4; ++k)
			{
				Add(Cube, FVector((k < 2 ? 0.25 : -0.33) * L, (k % 2 ? 0.27 : -0.27) * W, Leg * 0.55), FVector(H * 0.09, H * 0.09, Leg * 1.1), 2 + k, &Second, false);
			}
		}
		else if (Look == TEXT("bird"))
		{
			Add(Ball, FVector(-L * 0.08, 0, Leg + (H - Leg) * 0.4), FVector(L * 0.85, W, (H - Leg) * 0.7), 0, &Body, true);
			Add(Ball, FVector(L * 0.34, 0, H * 0.92), FVector(L * 0.24, W * 0.5, H * 0.24), 1, &Second, false);
			for (int32 k = 0; k < 2; ++k)
			{
				Add(Cube, FVector(-L * 0.05, (k ? 0.2 : -0.2) * W, Leg * 0.6), FVector(H * 0.05, H * 0.05, Leg * 1.2), 2 + k, &Second, false);
			}
			Add(Cube, FVector(0, W * 0.4, Leg + (H - Leg) * 0.5), FVector(L * 0.45, W * 1.3, H * 0.04), 6, &Body, false);
			Add(Cube, FVector(0, -W * 0.4, Leg + (H - Leg) * 0.5), FVector(L * 0.45, W * 1.3, H * 0.04), 7, &Body, false);
		}
		else if (Look == TEXT("wings"))
		{
			Add(Ball, FVector::ZeroVector, FVector(L, L * 0.2, L * 0.18), 0, &Body, true);
			Add(Cube, FVector(L * 0.1, W * 0.25, 0), FVector(L * 0.35, W * 0.5, L * 0.02), 6, &Second, true);
			Add(Cube, FVector(L * 0.1, -W * 0.25, 0), FVector(L * 0.35, W * 0.5, L * 0.02), 7, &Second, true);
		}
		else if (Look == TEXT("hives"))
		{
			// the box stays, the cloud of the core moves
			Add(Cube, FVector(0, 0, H / 2 + 0.25), FVector(L, W, H), 8, &Body, true);
			for (int32 k = 0; k < 8; ++k)
			{
				Add(Ball, FVector::ZeroVector, FVector(0.025, 0.018, 0.018), 10 + k, &Second, false);
			}
		}
		else
		{
			Add(Ball, FVector(0, 0, H * 0.5), FVector(L, W, H), 0, &Body, true);
		}
	}
}

FAnimalModel* UHoamatAnimalsSubsystem::GetModel(FName Species) const
{
	const int32 Index = Core.Data.Find(Species);
	return Models.IsValidIndex(Index) ? Models[Index].Get() : nullptr;
}

int32 UHoamatAnimalsSubsystem::CountDrawn() const
{
	int32 Number = 0;
	for (const TSharedPtr<FAnimalModel>& Model : Models)
	{
		Number += Model ? Model->CountDrawn() : 0;
	}
	for (const TArray<FPart>& Look : Looks)
	{
		Number += Look.Num() && Look[0].Mesh.IsValid() ? Look[0].Mesh->GetInstanceCount() : 0;
	}
	return Number;
}

int32 UHoamatAnimalsSubsystem::CountBodies() const
{
	int32 Number = 0;
	for (const AHoamatAnimalBody* Body : Bodies)
	{
		Number += Body && Body->Animal != INDEX_NONE;
	}
	return Number;
}

// --- every frame

void UHoamatAnimalsSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bReady)
	{
		return;
	}
	if (!bOwnViewer)
	{
		const APlayerController* Player = GetWorld()->GetFirstPlayerController();
		if (!Player)
		{
			return;
		}
		FRotator Facing;
		Player->GetPlayerViewPoint(ViewerAt, Facing);
	}
	const double Start = FPlatformTime::Seconds();
	LookLeft -= DeltaTime;
	if (LookLeft <= 0)
	{
		LookLeft = 0.5f;
		FindActors();
	}
	ReadMovers();
	const FVector2D Viewer = ToMetres(ViewerAt);
	Core.Tick(FMath::Min(DeltaTime, 0.1f), Viewer, Movers, FGround(*GetWorld(), Viewer));
	PlaceBodies();
	SendNews();
	const double Middle = FPlatformTime::Seconds();
	Draw();
	ThinkMs = float((Middle - Start) * 1000);
	DrawMs = float((FPlatformTime::Seconds() - Middle) * 1000);
}

void UHoamatAnimalsSubsystem::FindActors()
{
	Actors.Reset();
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* Pawn = *It;
		if (FVector::Dist(Pawn->GetActorLocation(), ViewerAt) > 40000 || Pawn->IsHidden() || !Pawn->GetRootComponent())
		{
			continue;
		}
		FMoverActor& New = Actors.AddDefaulted_GetRef();
		New.Actor = Pawn;
		New.Mover.Id = int64(Pawn->GetUniqueID()) + 1;
		// size without the direction it looks to
		const FBox Bounds = Pawn->CalculateComponentsBoundingBoxInLocalSpace();
		const FVector Half = Bounds.IsValid ? Bounds.GetExtent() / Cm : FVector(0.3);
		New.Mover.bVehicle = !Pawn->IsA<ACharacter>() && FMath::Max(Half.X, Half.Y) > 0.6;
		if (New.Mover.bVehicle)
		{
			New.Half = FVector2D(FMath::Min(Half.X, 6.), FMath::Min(Half.Y, 1.6));
			New.Mover.Kind = KindOf ? KindOf(*Pawn) : FName(*Pawn->GetClass()->GetName());
		}
		New.Mover.bPlayer = Pawn->IsPlayerControlled();
		New.Mover.bProtected = Pawn->ActorHasTag(TEXT("Protected")) || (IsProtected && IsProtected(*Pawn));
	}
}

void UHoamatAnimalsSubsystem::ReadMovers()
{
	Movers.Reset();
	for (const FMoverActor& Item : Actors)
	{
		const AActor* Actor = Item.Actor.Get();
		if (!Actor || Actor->IsHidden())
		{
			continue;
		}
		FAnimalMover& Mover = Movers.Add_GetRef(Item.Mover);
		const FVector At = Actor->GetActorLocation(), Speed = Actor->GetVelocity(), Front = Actor->GetActorForwardVector();
		Mover.At = ToMetres(At);
		Mover.Up = float(At.Z / Cm);
		Mover.Velocity = ToMetres(Speed);
		Mover.Front = FVector2D(Front.X, Front.Y).GetSafeNormal();
		Mover.Length = float(Item.Half.X);
		Mover.Width = float(Item.Half.Y);
		if (const ACharacter* Person = Cast<ACharacter>(Actor))
		{
			Mover.bQuiet = Person->bIsCrouched;
		}
	}
	if (MoreMovers)
	{
		MoreMovers(Movers);
	}
}

void UHoamatAnimalsSubsystem::PlaceBodies()
{
	// only large animals: near persons, and near vehicles as long as they would stand there like a wall
	int32 Used = 0;
	for (const FAnimalHerd& Herd : Core.GetHerds())
	{
		const FAnimalSpecies& First = Core.Data.Species[Core.Data.Groups[Herd.Group].Species];
		if (First.WallBelow <= 0 || Herd.Distance > 150)
		{
			continue;
		}
		for (const FAnimal& Animal : Herd.Animals)
		{
			const FVector At = ToCm(Animal.At, Animal.Up);
			bool bNeeded = false, bPerson = false;
			for (const FAnimalMover& Mover : Movers)
			{
				bNeeded = bNeeded || (Mover.bVehicle && FVector2D::Distance(Mover.At, Animal.At) < BodyReach / Cm && Core.IsWall(Animal, float(Mover.Velocity.Size()) * 3.6f));
				bPerson = bPerson || (!Mover.bVehicle && FVector2D::Distance(Mover.At, Animal.At) < PersonReach && Core.IsWall(Animal, 0));
			}
			if ((!bNeeded && !bPerson) || Used >= MostBodies)
			{
				continue;
			}
			if (Bodies.Num() <= Used)
			{
				FActorSpawnParameters Params;
				Params.ObjectFlags |= RF_Transient;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Bodies.Add(GetWorld()->SpawnActor<AHoamatAnimalBody>(At, FRotator::ZeroRotator, Params));
			}
			AHoamatAnimalBody* Body = Bodies[Used++];
			if (!Body)
			{
				continue;
			}
			const FAnimalSpecies& S = Core.SpeciesOf(Animal);
			if (Body->Animal != Animal.Id)
			{
				Body->Animal = Animal.Id;
				Body->Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			}
			// a lying one is only half as high
			const float High = Animal.Pose == EAnimalPose::Lie ? 0.3f : 0.5f;
			const FVector Half = FVector(S.Length * 0.45, S.Width * 0.5, S.Height * High) * Cm;
			if (!Half.Equals(Body->Box->GetUnscaledBoxExtent(), 0.1))
			{
				Body->Box->SetBoxExtent(Half, false);
			}
			// a fast vehicle is not stopped because somebody stands beside the cow
			const ECollisionResponse ForVehicles = bNeeded ? ECR_Block : ECR_Ignore;
			if (Body->Box->GetCollisionResponseToChannel(ECC_Vehicle) != ForVehicles)
			{
				Body->Box->SetCollisionResponseToChannel(ECC_Vehicle, ForVehicles);
				Body->Box->SetCollisionResponseToChannel(ECC_PhysicsBody, ForVehicles);
			}
			Body->SetActorLocationAndRotation(At + FVector(0, 0, S.Height * (High + 0.05) * Cm), FRotator(0, Animal.Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	for (int32 i = Used; i < Bodies.Num(); ++i)
	{
		if (Bodies[i] && Bodies[i]->Animal != INDEX_NONE)
		{
			Bodies[i]->Animal = INDEX_NONE;
			Bodies[i]->Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}

void UHoamatAnimalsSubsystem::SendNews()
{
	// the listeners may call back into the core
	const TArray<FAnimalNews> News = MoveTemp(Core.News);
	const TArray<FAnimalSound> Sounds = MoveTemp(Core.Sounds);
	Core.News.Reset();
	Core.Sounds.Reset();
	for (const FAnimalNews& Item : News)
	{
		const FAnimalGroupData& Group = Core.Data.Groups[Item.Group];
		FHoamatAnimalEvent Event;
		Event.What = EHoamatAnimalEvent(Item.What);
		Event.Group = Group.Id;
		Event.Species = Core.Data.Species[Group.Species].Id;
		Event.Animal = Item.Animal;
		Event.Owner = Group.Owner;
		Event.Location = ToCm(Item.At, Item.Up);
		Event.bByPlayer = Item.bByPlayer;
		Event.Count = Item.Count;
		Event.Push = FVector(Item.Push.X, Item.Push.Y, 0) * Cm;
		for (const FMoverActor& Actor : Actors)
		{
			if (Actor.Mover.Id == Item.Mover)
			{
				Event.Actor = Actor.Actor;
			}
		}
		if (Item.What == EAnimalNews::Rammed && bPushCharacters)
		{
			if (ACharacter* Person = Cast<ACharacter>(Event.Actor.Get()))
			{
				Person->LaunchCharacter(Event.Push + FVector(0, 0, 220), true, true);
			}
		}
		OnAnimalEvent.Broadcast(Event);
	}
	for (const FAnimalSound& Item : Sounds)
	{
		OnAnimalSound.Broadcast(Item.Name, ToCm(Item.At, Item.Up + 0.5f), Item.Strength);
	}
}

void UHoamatAnimalsSubsystem::Draw()
{
	for (TArray<FPart>& Look : Looks)
	{
		for (FPart& Part : Look)
		{
			Part.Places.Reset();
		}
	}
	for (const TSharedPtr<FAnimalModel>& Model : Models)
	{
		if (Model)
		{
			Model->Begin(GetWorld()->GetDeltaSeconds());
		}
	}
	const float Time = GetWorld()->GetTimeSeconds();
	for (const FAnimalHerd& Herd : Core.GetHerds())
	{
		const FAnimalGroupData& Group = Core.Data.Groups[Herd.Group];
		for (int32 Index = 0; Index < Herd.Animals.Num(); ++Index)
		{
			const FAnimal& Animal = Herd.Animals[Index];
			const FAnimalSpecies& S = Core.SpeciesOf(Animal);
			const bool bHives = S.Kind == EAnimalKind::Bees;
			if (bHidden || !Animal.bGrounded || (Animal.Pose == EAnimalPose::Hidden && !bHives))
			{
				continue;
			}
			const FVector2D At = Core.Shown(Herd, Animal);
			if (FAnimalModel* Model = bStandIns ? nullptr : Models[Animal.Species].Get())
			{
				Model->Add(Animal, Herd.Group, Index == 0, ToCm(At, Animal.Up + Animal.Lift), S.Height, ViewerAt);
				continue;
			}
			TArray<FPart>& Look = Looks[Animal.Species];
			const bool bFar = Herd.Distance > S.Detail && FVector2D::Distance(At, ToMetres(ViewerAt)) > S.Detail;
			// the pose of the stand-in: a few angles and heights
			const EAnimalPose Pose = Animal.Pose;
			const bool bFlying = Pose == EAnimalPose::Fly || Pose == EAnimalPose::Glide;
			const float Speed = float(Animal.Velocity.Size());
			const float Steps = Time * FMath::Clamp(Speed / FMath::Max(S.Height, 0.1f), 1.f, 12.f) * 3 + Animal.Tint * 6;
			const float Swing = Speed > 0.1f && Animal.Lift <= 0.4f ? FMath::Sin(Steps) * 28 : 0;
			const float Down = Pose == EAnimalPose::Lie ? S.Height * 0.38f : 0;
			const float Nod = Pose == EAnimalPose::Graze || Pose == EAnimalPose::Charge ? 1.f : 0.f;
			float Shake = 0;
			if (Pose == EAnimalPose::GetUp)
			{
				Shake = FMath::Sin(Time * 40) * 7;
			}
			const FRotator Turn(Pose == EAnimalPose::Tumble ? Animal.Spin : 0, Animal.Yaw, bFlying ? Animal.Spin : Shake);
			const FTransform Whole(Turn, ToCm(At, Animal.Up + Animal.Lift + (Pose == EAnimalPose::Tumble ? S.Height * 0.4f : 0) - Down), FVector(Animal.Size));
			for (FPart& Part : Look)
			{
				if (bFar && !Part.bFar)
				{
					continue;
				}
				FVector Place = Part.At;
				FRotator Own = FRotator::ZeroRotator;
				if (Part.Role == 1 && Nod > 0)
				{
					Place += FVector(S.Length * 0.06, 0, -S.Height * (Pose == EAnimalPose::Charge ? 0.3 : 0.75));
				}
				else if (Part.Role >= 2 && Part.Role < 6)
				{
					if (bFlying)
					{
						continue;
					}
					if (Down > 0)
					{
						Place.Z = S.Height * 0.42;
					}
					Own.Pitch = Part.Role == 2 || Part.Role == 5 ? Swing : -Swing;
				}
				else if (Part.Role == 6 || Part.Role == 7)
				{
					if (Look.Num() == 6 && !bFlying)
					{
						// folded wings
						continue;
					}
					const float Beat = Pose == EAnimalPose::Glide ? 6 : FMath::Sin(Time * (S.Kilograms > 0.3f ? 22 : 45) + Animal.Tint * 9) * 40;
					Own.Roll = Part.Role == 6 ? -Beat : Beat;
				}
				else if (Part.Role == 8)
				{
					// the hive itself does not fly
					const FVector2D Row = Group.At + FVector2D(FMath::Cos(FMath::DegreesToRadians(Group.Flow)), FMath::Sin(FMath::DegreesToRadians(Group.Flow))) * ((Index - (Herd.Animals.Num() - 1) * 0.5) * 0.8);
					Part.Places.Add(FTransform(FRotator(0, Group.Flow + 90, 0), ToCm(Row, Animal.Up) + Place * Cm, Part.Size));
					continue;
				}
				else if (Part.Role >= 10)
				{
					const float T = Time * (3 + Part.Role * 0.3f) + Part.Role * 1.7f + Index;
					Place = FVector(FMath::Sin(T), FMath::Cos(T * 1.3f), FMath::Sin(T * 0.7f) * 0.6) * (0.35 + 0.05 * (Part.Role - 10));
				}
				Part.Places.Add(FTransform(Own, Place * Cm, Part.Size) * Whole);
			}
		}
	}
	for (const TSharedPtr<FAnimalModel>& Model : Models)
	{
		if (Model)
		{
			Model->End();
		}
	}
	for (TArray<FPart>& Look : Looks)
	{
		for (FPart& Part : Look)
		{
			UInstancedStaticMeshComponent* Mesh = Part.Mesh.Get();
			if (!Mesh)
			{
				continue;
			}
			const int32 Old = Mesh->GetInstanceCount(), Want = Part.Places.Num();
			if (Want == 0)
			{
				if (Old > 0)
				{
					Mesh->ClearInstances();
				}
				continue;
			}
			if (Old > Want)
			{
				TArray<int32> Extra;
				for (int32 i = Old - 1; i >= Want; --i)
				{
					Extra.Add(i);
				}
				Mesh->RemoveInstances(Extra, true);
			}
			else if (Old < Want)
			{
				Mesh->AddInstances(TArray<FTransform>(Part.Places.GetData() + Old, Want - Old), false, true);
			}
			Mesh->BatchUpdateInstancesTransforms(0, Part.Places, true, true, true);
		}
	}
}

// --- calls

void UHoamatAnimalsSubsystem::SetConditions(float Hour, int32 Month, float Celsius, float Rain)
{
	Core.Conditions.Hour = Hour;
	Core.Conditions.Month = Month;
	Core.Conditions.Celsius = Celsius;
	Core.Conditions.Rain = Rain;
}

void UHoamatAnimalsSubsystem::ReportHorn(FVector Location, bool bByPlayer) { Core.Hoot(ToMetres(Location), bByPlayer); }
void UHoamatAnimalsSubsystem::ReportBang(FVector Location, float Loud, bool bByPlayer) { Core.Bang(ToMetres(Location), Loud, bByPlayer); }
bool UHoamatAnimalsSubsystem::OpenFence(FVector Location) { return Core.OpenFence(ToMetres(Location)); }
void UHoamatAnimalsSubsystem::CloseFence(FVector Location) { Core.CloseFence(ToMetres(Location)); }
bool UHoamatAnimalsSubsystem::DisturbBees(FVector Location, AActor* By) { return Core.DisturbBees(ToMetres(Location), 2, By ? int64(By->GetUniqueID()) + 1 : 0); }
bool UHoamatAnimalsSubsystem::Lead(int32 Animal, AActor* By) { return By && Core.Lead(Animal, int64(By->GetUniqueID()) + 1); }
void UHoamatAnimalsSubsystem::LetGo(int32 Animal) { Core.LetGo(Animal); }

void UHoamatAnimalsSubsystem::BringHome(FName Group)
{
	for (int32 i = 0; i < Core.Data.Groups.Num(); ++i)
	{
		if (Core.Data.Groups[i].Id == Group)
		{
			Core.BringHome(i);
		}
	}
}

TArray<FHoamatAnimalInfo> UHoamatAnimalsSubsystem::FindNear(FVector Location, float Radius, FName Species) const
{
	TArray<FHoamatAnimalInfo> Out;
	for (const FAnimalHerd& Herd : Core.GetHerds())
	{
		for (const FAnimal& Animal : Herd.Animals)
		{
			const FAnimalSpecies& S = Core.SpeciesOf(Animal);
			const FVector At = ToCm(Animal.At, Animal.Up + Animal.Lift);
			if (Animal.Pose != EAnimalPose::Hidden && (Species.IsNone() || S.Id == Species) && FVector::Dist(At, Location) < Radius)
			{
				FHoamatAnimalInfo& Info = Out.AddDefaulted_GetRef();
				Info.Animal = Animal.Id;
				Info.Species = S.Id;
				Info.Group = Core.Data.Groups[Herd.Group].Id;
				Info.Location = At;
			}
		}
	}
	Out.Sort([&Location](const FHoamatAnimalInfo& A, const FHoamatAnimalInfo& B) { return FVector::DistSquared(A.Location, Location) < FVector::DistSquared(B.Location, Location); });
	return Out;
}

FHoamatAnimalsSave UHoamatAnimalsSubsystem::GetSave() const
{
	FHoamatAnimalsSave Out;
	for (const FAnimalHerdSave& Item : Core.Save())
	{
		FHoamatAnimalsHerdSave& New = Out.Herds.AddDefaulted_GetRef();
		New.Group = Item.Group;
		New.bGap = Item.bGap;
		New.Gap = Item.Gap;
		New.bEscaped = Item.bEscaped;
		New.bOnRoad = Item.bOnRoad;
		New.Outside = Item.Outside;
	}
	return Out;
}

void UHoamatAnimalsSubsystem::SetSave(const FHoamatAnimalsSave& From)
{
	TArray<FAnimalHerdSave> In;
	for (const FHoamatAnimalsHerdSave& Item : From.Herds)
	{
		FAnimalHerdSave& New = In.AddDefaulted_GetRef();
		New.Group = Item.Group;
		New.bGap = Item.bGap;
		New.Gap = Item.Gap;
		New.bEscaped = Item.bEscaped;
		New.bOnRoad = Item.bOnRoad;
		New.Outside = Item.Outside;
	}
	Core.Load(In);
}
