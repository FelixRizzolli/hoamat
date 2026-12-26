#include "HoamatAnimalsLook.h"

#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "DynamicRHI.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatAnimalModel.h"
#include "HoamatAnimalsSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/StructOnScope.h"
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
		/** The Golf drives into the middle one at this speed, km/h */
		float Drive = 0;
	};
	const FShot Shots[] = {
		{ TEXT("cows"), TEXT("cow"), 11, 14, false }, { TEXT("goats"), TEXT("goats_obexer"), 11, 11, false }, { TEXT("castelfeder"), TEXT("castelfeder_sheep"), 16, 10, false },
		{ TEXT("horses"), TEXT("haflinger"), 10, 11, false }, { TEXT("hens"), TEXT("hen"), 9, 5, false }, { TEXT("hens_flee"), TEXT("hen"), 9, 6, true },
		{ TEXT("dog"), TEXT("farm_dog"), 12, 4, false }, { TEXT("pigeons"), TEXT("pigeon"), 12, 5, false }, { TEXT("bees"), TEXT("bees_ploner"), 14, 5, false },
		{ TEXT("cows_low"), TEXT("cow"), 16, 17, false, 0, 45, 0.13f, true }, { TEXT("cows_100"), TEXT("cow"), 11, 100, false, 0, 45, 0.13f, true }, { TEXT("cows_far"), TEXT("cow"), 11, 75, false, 0, 22 }, { TEXT("cow_motions_1"), TEXT("cow"), 11, 11, false, 1 }, { TEXT("cow_motions_2"), TEXT("cow"), 11, 11, false, 2 },
		{ TEXT("cow_breeds"), TEXT("cow"), 11, 5, false, 3, 70 },
		{ TEXT("cow_walk"), TEXT("cow"), 11, 14, false, 0, 90, 0.35f, false, 1 }, { TEXT("cow_sprint"), TEXT("cow"), 11, 14, false, 0, 90, 0.35f, false, 2 },
		{ TEXT("cow_golf_30"), TEXT("cow"), 11, 22, false, 0, 90, 0.35f, false, 0, 30 }, { TEXT("cow_golf_near"), TEXT("cow"), 11, 4.6f, false, 0, 90, 0.35f, false, 0, 30 }, { TEXT("cow_golf_20"), TEXT("cow"), 11, 15, false, 0, 90, 0.35f, false, 0, 20 },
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

void UHoamatAnimalsLook::OnAnimal(const FHoamatAnimalEvent& Event)
{
	Bumped += Event.What == EHoamatAnimalEvent::Bumped;
}

/** Calls a function without arguments and gives back its answer as text; the other modules are only known by name here */
static FString Ask(UObject* Of, const TCHAR* Name)
{
	UFunction* Function = Of ? Of->FindFunction(Name) : nullptr;
	FProperty* Answer = Function ? Function->GetReturnProperty() : nullptr;
	if (!Answer || Function->NumParms != 1)
	{
		return TEXT("?");
	}
	FStructOnScope Values(Function);
	Of->ProcessEvent(Function, Values.GetStructMemory());
	FString Text;
	Answer->ExportTextItem_Direct(Text, Answer->ContainerPtrToValuePtr<void>(Values.GetStructMemory()), nullptr, nullptr, PPF_None);
	return Text;
}

static UActorComponent* FindPart(const AActor* Of, const TCHAR* Kind)
{
	UClass* Class = LoadClass<UActorComponent>(nullptr, Kind);
	return Of && Class ? Of->FindComponentByClass(Class) : nullptr;
}

/** The real Golf with a real person in it, on a flat floor high above the map, with the foot on the throttle all the time */
void UHoamatAnimalsLook::DriveInto(UHoamatAnimalsSubsystem& Animals, const FAnimalHerd& Herd, float DeltaTime, const TCHAR* Name, float Kmh, float Start)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const auto Ground = [&](const FVector& At, FVector& Out)
	{
		FHitResult Hit;
		const bool bHit = GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 3000), At - FVector(0, 0, 3000), FCollisionObjectQueryParams(ECC_WorldStatic));
		Out = Hit.ImpactPoint;
		return bHit;
	};
	const auto Place = [&](const FVector& Floor)
	{
		if (UFunction* Function = Vehicle->FindFunction(TEXT("PlaceOnGround")))
		{
			struct { FVector Ground; FRotator Facing; } Values = { Floor, FRotator::ZeroRotator };
			Vehicle->ProcessEvent(Function, &Values);
		}
	};
	const auto State = [&]
	{
		return FString::Printf(TEXT("person %s, %s, health %s; Golf has a driver %s, damage %s"), *Ask(FindPart(Walker, TEXT("/Script/HoamatPlayer.HoamatRider")), TEXT("GetRiding")), *Ask(Walker, TEXT("GetPersonState")),
			*Ask(FindPart(Walker, TEXT("/Script/HoamatPlayer.HoamatHealth")), TEXT("Get")), *Ask(Vehicle, TEXT("HasDriver")), *Ask(Vehicle, TEXT("GetDamage")));
	};
	FVector Floor;
	if (!Vehicle)
	{
		// far away from the cows, so that they do not mind the person that gets in
		const FVector Far(From.X - 3000, From.Y, From.Z);
		UClass* Kind = LoadClass<APawn>(nullptr, TEXT("/Script/HoamatVehicles.HoamatVehicle"));
		UClass* Human = LoadClass<ACharacter>(nullptr, TEXT("/Script/HoamatPlayer.HoamatPerson"));
		UObject* Data = LoadObject<UObject>(nullptr, TEXT("/Game/Hoamat/Vehicles/Golf/DA_Golf.DA_Golf"));
		FObjectProperty* Field = Kind ? FindFProperty<FObjectProperty>(Kind, TEXT("Data")) : nullptr;
		if (!Data || !Field || !Human || !Ground(Far, Floor))
		{
			return;
		}
		const FTransform At(FRotator::ZeroRotator, Floor + FVector(0, 0, 60));
		Vehicle = GetWorld()->SpawnActorDeferred<APawn>(Kind, At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		Field->SetObjectPropertyValue_InContainer(Vehicle, Data);
		Vehicle->FinishSpawning(At);
		Place(Floor);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Walker = GetWorld()->SpawnActor<ACharacter>(Human, Floor + FVector(0, -250, 100), FRotator::ZeroRotator, Params);
		Player->Possess(Walker);
		Animals.OnAnimalEvent.AddUniqueDynamic(this, &UHoamatAnimalsLook::OnAnimal);
		Phase = InPhase = 0;
		return;
	}
	InPhase += DeltaTime;
	if (Phase == 0)
	{
		Camera->SetActorLocationAndRotation(Vehicle->GetActorLocation() + FVector(-500, -520, 330), FRotator(-20, 42, 0));
		if (InPhase > 1)
		{
			UActorComponent* Rider = FindPart(Walker, TEXT("/Script/HoamatPlayer.HoamatRider"));
			UFunction* Enter = Rider ? Rider->FindFunction(TEXT("Enter")) : nullptr;
			struct { UObject* Ride; bool bYes; } Values = { FindPart(Vehicle, TEXT("/Script/HoamatPlayer.HoamatRide")), false };
			if (Enter && Values.Ride)
			{
				Rider->ProcessEvent(Enter, &Values);
			}
			UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: the person %s"), Name, Values.bYes ? TEXT("gets in") : TEXT("CANNOT GET IN"));
			Phase = 1;
			InPhase = 0;
		}
		return;
	}
	if (Phase == 1)
	{
		if (InPhase < 1 || (Player->GetPawn() != Vehicle && InPhase < 9))
		{
			return;
		}
		if (Player->GetPawn() != Vehicle)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: NOBODY IN THE GOLF"), Name);
			Player->Possess(Vehicle);
		}
		// the first cow of the herd in the way, so that nothing stands before it
		for (int32 i = 0; i < Herd.Animals.Num(); ++i)
		{
			Target = i == 0 || Herd.Animals[i].At.X < Herd.Animals[Target].At.X ? i : Target;
		}
		const FAnimal& Cow = Herd.Animals[Target];
		if (!Ground(FVector((Cow.At.X - Start) * 100, Cow.At.Y * 100, Cow.Up * 100), Floor))
		{
			return;
		}
		Before = State();
		Place(Floor);
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Vehicle->GetRootComponent()))
		{
			Root->SetPhysicsLinearVelocity(FVector(Kmh / 0.036, 0, 0));
		}
		From = Vehicle->GetActorLocation();
		Bumped = 0;
		LastSpeed = Kmh;
		Contact = -1;
		Phase = 2;
		InPhase = 0;
		return;
	}
	const FVector At = Vehicle->GetActorLocation();
	const float Speed = float(Vehicle->GetVelocity().Size() * 0.036);
	const auto Tell = [&](const TCHAR* Control, float Value)
	{
		if (UFunction* Function = Vehicle->FindFunction(Control))
		{
			struct { float Value; } Values = { Value };
			Vehicle->ProcessEvent(Function, &Values);
		}
	};
	Tell(TEXT("SetThrottle"), Speed < Kmh ? 0.6f : 0.f);
	Camera->SetActorLocationAndRotation(At + FVector(-500, -520, 330), FRotator(-20, 42, 0));
	Fastest = FMath::Max(Fastest, Speed);
	bool bInside = false;
	const FVector Front = Vehicle->GetActorForwardVector(), Right = Vehicle->GetActorRightVector();
	int32 Next = 0;
	double Gap = 1e9;
	for (int32 i = 0; i < Herd.Animals.Num(); ++i)
	{
		const FAnimal& Animal = Herd.Animals[i];
		const FVector Off = FVector(Animal.At.X * 100, Animal.At.Y * 100, At.Z) - At;
		const float Along = float(FMath::Abs(Off | Front)), Side = float(FMath::Abs(Off | Right));
		Next = Off.Size2D() < Gap ? i : Next;
		Gap = FMath::Min(Gap, Off.Size2D());
		bInside = bInside || (Along < 190 && Side < 80 && Animal.Lift < 0.3f);
	}
	Closest = FMath::Min(Closest, float(Gap) / 100);
	// somebody who wants to hit one: steers after the nearest cow until he has it
	const FVector To = FVector(Herd.Animals[Next].At.X * 100, Herd.Animals[Next].At.Y * 100, At.Z) - At;
	Tell(TEXT("SetSteering"), Contact < 0 ? FMath::Clamp(float(FMath::RadiansToDegrees(FMath::Atan2(To | Right, To | Front))) / 25, -1.f, 1.f) : 0.f);
	// thrown away by the herd's own rules, or a cow that stood like a wall and took the speed
	if (Contact < 0 && (Bumped > 0 || (Gap < 400 && LastSpeed - Speed > 2.5f)))
	{
		Contact = InPhase;
		AtImpact = LastSpeed;
		Target = Next;
		CowFrom = Herd.Animals[Target].At;
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: TOUCHED after %.2f s, cow %d %s, middle to middle %.2f m, the Golf %.1f km/h before and %.1f after"), Name, InPhase, Target, Bumped > 0 ? TEXT("is thrown") : TEXT("stands like a wall"), Gap / 100, LastSpeed, Speed);
	}
	// rolling and braking take less than this, a cow takes more
	LastSpeed = FMath::Max(Speed, LastSpeed - 20 * DeltaTime);
	if (Contact >= 0 && InPhase < Contact + 1)
	{
		Slowest = FMath::Min(Slowest, Speed);
	}
	if (Contact >= 0 && Herd.Animals.IsValidIndex(Target))
	{
		CowHigh = FMath::Max(CowHigh, float(Herd.Animals[Target].Lift));
	}
	InsideNow = bInside ? InsideNow + DeltaTime : 0;
	Longest = FMath::Max(Longest, InsideNow);
	Tilt = FMath::Max(Tilt, float(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Vehicle->GetActorUpVector().Z, -1., 1.)))));
	if (Ground(At, Floor))
	{
		Highest = FMath::Max(Highest, float(At.Z - Floor.Z));
	}
	if (Phase == 2 && InPhase > (Contact >= 0 ? Contact + 5 : 30))
	{
		Phase = 3;
		InPhase = 0;
		const FAnimal& Cow = Herd.Animals[Target];
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s before: %s"), Name, *Before);
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s after: %s"), Name, *State());
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s cow: %s, highest %.2f m, now %.1f m from there, pose %d, lift %.2f"), Name, Contact >= 0 ? TEXT("touched") : TEXT("NOT TOUCHED"), CowHigh, FVector2D::Distance(CowFrom, Cow.At), int32(Cow.Pose), Cow.Lift);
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
	if (Now.Drive > 0 && !bFlat)
	{
		// a meadow would turn the Golf aside before it is there; from here on there are only these cows
		bFlat = true;
		FAnimalGroupData Cows;
		Cows.Id = TEXT("look_cows");
		Cows.Species = Core.Data.Find(TEXT("cow"));
		Cows.Count = 8;
		Cows.Radius = 7;
		for (const FAnimalGroupData& Item : Core.Data.Groups)
		{
			if (Item.Species == Cows.Species)
			{
				Cows.At = Item.At;
				break;
			}
		}
		AStaticMeshActor* Floor = GetWorld()->SpawnActor<AStaticMeshActor>(FVector(Cows.At.X * 100, Cows.At.Y * 100, 150000), FRotator::ZeroRotator);
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorScale3D(FVector(240, 100, 1));
		Animals->UseGroups({ Cows }, 3);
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
		if (Vehicle)
		{
			Vehicle->Destroy();
			Vehicle = nullptr;
		}
		Fastest = AtImpact = Highest = Tilt = CowHigh = 0;
		Contact = -1;
		Phase = 0;
		Slowest = Closest = 1000;
		Bumped = 0;
		bPlaced = true;
	}
	if (Herd && Now.Walk)
	{
		WalkThrough(*Animals, *Herd, DeltaTime, Now.Walk == 2);
	}
	if (Herd && Now.Drive > 0)
	{
		DriveInto(*Animals, *Herd, DeltaTime, Now.Name, Now.Drive, Now.Far);
	}
	if (Now.bCompare && Time > 16)
	{
		Compare(*Animals, DeltaTime);
	}
	++Frames;
	Think += Animals->ThinkMs;
	Draw += Animals->DrawMs;
	if ((Now.Drive > 0 ? (Contact >= 0 && InPhase > Contact + 0.2f) || Phase == 3 : Time > (Now.bBang ? 13.2f : 15)) && !bTaken)
	{
		FString Folder;
		FParse::Value(FCommandLine::Get(), TEXT("HoamatAnimalsLook="), Folder);
		FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s.png"), Now.Name), false, false);
		UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: %d animals here, %d in all, thinking %.2f ms, drawing %.2f ms, the first is at %s, pose %d"), Now.Name, Herd ? Herd->Animals.Num() : 0, Core.Count(), Think / Frames, Draw / Frames,
			Herd ? *Herd->Animals[0].At.ToString() : TEXT("-"), Herd ? int32(Herd->Animals[0].Pose) : -1);
		bTaken = true;
	}
	if (Time > (Now.bCompare ? 41 : Now.Walk ? 12 + 30 / Now.Walk : Now.Drive > 0 ? (Phase == 3 && InPhase > 1 ? 0 : 60) : 16))
	{
		if (Now.bCompare)
		{
			for (int32 i = 0; i < 3; ++i)
			{
				UE_LOG(LogTemp, Display, TEXT("HOAMAT %s %s: frame %.2f ms, graphics card %.2f ms, %.0f frames"), Now.Name, i == 0 ? TEXT("with the models") : i == 1 ? TEXT("with stand-ins") : TEXT("without animals"), Cost[i][1] / FMath::Max(1., Cost[i][0]), Cost[i][2] / FMath::Max(1., Cost[i][0]), Cost[i][0]);
			}
		}
		if (Now.Drive > 0)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: %s, %.0f m of way, nearest cow %.1f m, there %.0f km/h, then at least %.0f, never more than %.0f km/h, %d thrown clear, a cow in the car for %.2f s, highest %.2f m, tilt %.0f degrees"), Now.Name, Vehicle ? TEXT("the Golf") : TEXT("NO GOLF"),
				Vehicle ? FVector::Dist2D(From, Vehicle->GetActorLocation()) / 100 : 0., Closest, AtImpact, Slowest, Fastest, Bumped, Longest, Highest / 100, Tilt);
		}
		if (Now.Walk)
		{
			UE_LOG(LogTemp, Display, TEXT("HOAMAT %s: %s, %.1f m of way, nearest animal %.2f m, inside one for %.2f s, at most %.2f s at once, held up for %.1f s at most"), Now.Name, Walker ? TEXT("a person") : TEXT("NO PERSON"), Walker ? FVector::Dist2D(From, Walker->GetActorLocation()) / 100 : 0., Nearest, Inside, Longest, HeldUp);
		}
		Next();
	}
}
