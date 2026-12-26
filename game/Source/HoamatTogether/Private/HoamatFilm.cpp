#include "HoamatFilm.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TogetherLink.h"
#include "UnrealClient.h"
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_FIELDS
#include "HoamatFieldsSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatSaveSubsystem.h"
#include "HoamatSaveWorld.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif

namespace
{
	/** Smooth through all points, Part from 0 to 1 */
	FVector Along(const TArray<FVector>& Points, float Part)
	{
		if (Points.Num() < 2)
		{
			return Points.Num() ? Points[0] : FVector::ZeroVector;
		}
		const float At = FMath::Clamp(Part, 0.f, 1.f) * (Points.Num() - 1);
		const int32 i = FMath::Min(int32(At), Points.Num() - 2);
		const auto P = [&](int32 k)
		{
			return k < 0 ? Points[0] * 2 - Points[1] : k >= Points.Num() ? Points.Last() * 2 - Points[Points.Num() - 2] : Points[k];
		};
		return FMath::CubicInterp(P(i), (P(i + 1) - P(i - 1)) / 2, P(i + 1), (P(i + 2) - P(i)) / 2, At - i);
	}
}

bool UHoamatFilm::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatFilm="), Unused);
}

TStatId UHoamatFilm::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatFilm, STATGROUP_Tickables);
}

void UHoamatFilm::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FString File, Text;
	FParse::Value(FCommandLine::Get(), TEXT("HoamatFilm="), File);
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Plan) || !Plan || !Plan->TryGetStringField(TEXT("out"), Out))
	{
		UE_LOG(LogHoamatTogether, Error, TEXT("FILM the plan %s cannot be read"), *File);
		Phase = EPhase::Over;
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return;
	}
#if WITH_HOAMAT_SAVE
	// the saves of the player are not touched
	Collection.InitializeDependency<UHoamatSaveSubsystem>();
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->UseForTest(FPaths::ConvertRelativePathToFull(Out / TEXT("saves")), FHoamatSaveFormat());
#endif
	Go(EPhase::Begin);
}

void UHoamatFilm::Go(EPhase To)
{
	Phase = To;
	Clock = 0;
	Since = FPlatformTime::Seconds();
}

double UHoamatFilm::Number(const TCHAR* Name, double Otherwise) const
{
	double Value = Otherwise;
	Shot->TryGetNumberField(Name, Value);
	return Value;
}

bool UHoamatFilm::Flag(const TCHAR* Name) const
{
	bool bValue = false;
	Shot->TryGetBoolField(Name, bValue);
	return bValue;
}

TArray<FVector> UHoamatFilm::Points(const TCHAR* Name) const
{
	TArray<FVector> Result;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Shot->TryGetArrayField(Name, List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TArray<TSharedPtr<FJsonValue>>& Three = Value->AsArray();
			if (Three.Num() == 3)
			{
				Result.Emplace(Three[0]->AsNumber(), Three[1]->AsNumber(), Three[2]->AsNumber());
			}
		}
	}
	return Result;
}

AHoamatVehicle* UHoamatFilm::Car() const
{
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	return Player ? Cast<AHoamatVehicle>(Player->GetPawn()) : nullptr;
}

/** Metres to the east, to the south and above the ground, or from 100 on above the sea */
bool UHoamatFilm::Ground(const FVector& Metres, FVector& To) const
{
	To = Metres * 100;
	if (Metres.Z > 100)
	{
		return true;
	}
	FVector Hit;
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(GetGameInstance()->GetWorld());
	if (!Hub || !Hub->FindGround(FVector2D(To), Hit, Car()))
	{
		return false;
	}
	To = Hit + FVector(0, 0, Metres.Z * 100);
	return true;
}

void UHoamatFilm::Next()
{
	const TArray<TSharedPtr<FJsonValue>>& Shots = Plan->GetArrayField(TEXT("shots"));
	if (++Index >= Shots.Num())
	{
		UE_LOG(LogHoamatTogether, Display, TEXT("FILM done, %d shots"), Shots.Num());
		Phase = EPhase::Over;
		FPlatformMisc::RequestExitWithStatus(false, 0);
		return;
	}
	Shot = Shots[Index]->AsObject();
	Frame = 0;
	Steered = 0;
	Animal = INDEX_NONE;
	Times.Reset();
	Go(EPhase::Ground);
}

/** The vehicle of the player: in the picture where "car" says, otherwise out of sight below the camera, so that the place stays loaded */
bool UHoamatFilm::PlaceCar()
{
#if WITH_HOAMAT_SAVE
	UWorld* World = GetGameInstance()->GetWorld();
	const TArray<TSharedPtr<FJsonValue>>* At = nullptr;
	const bool bSeen = Shot->TryGetArrayField(TEXT("car"), At) && At->Num() >= 2;
	const TArray<FVector> Eyes = Points(Shot->HasField(TEXT("near")) ? TEXT("near") : TEXT("eyes"));
	const FVector2D Place = (bSeen ? FVector2D((*At)[0]->AsNumber(), (*At)[1]->AsNumber()) : Eyes.Num() ? FVector2D(Eyes[0]) : FVector2D::ZeroVector) * 100;
	FString Vehicle;
	Shot->TryGetStringField(TEXT("vehicle"), Vehicle);
	IHoamatSaveWorld* Mode = Cast<IHoamatSaveWorld>(World->GetAuthGameMode());
	if (!Mode || !Mode->StartAt(FName(*Vehicle), &Place) || !Car())
	{
		return false;
	}
	AHoamatVehicle* Now = Car();
	if (bSeen && At->Num() > 2)
	{
		FVector Foot;
		if (UHoamatTogetherSubsystem::Get(World)->FindGround(Place, Foot, Now))
		{
			Now->PlaceOnGround(Foot, FRotator(0, (*At)[2]->AsNumber(), 0));
		}
	}
	else if (Flag(TEXT("turn")))
	{
		const FTransform Is = Now->GetActorTransform();
		FVector Foot;
		if (UHoamatTogetherSubsystem::Get(World)->FindGround(FVector2D(Is.GetLocation()), Foot, Now))
		{
			Now->PlaceOnGround(Foot, FRotator(0, Is.Rotator().Yaw + 180, 0));
		}
	}
	Now->SetActorHiddenInGame(!bSeen);
	Now->SetLights(Flag(TEXT("lamps")));
	return true;
#else
	return false;
#endif
}

void UHoamatFilm::Enter()
{
	UWorld* World = GetGameInstance()->GetWorld();
	const TArray<TSharedPtr<FJsonValue>>* Orders = nullptr;
	if (Shot->TryGetArrayField(TEXT("commands"), Orders))
	{
		for (const TSharedPtr<FJsonValue>& Order : *Orders)
		{
			GEngine->Exec(World, *Order->AsString());
		}
	}
#if WITH_HOAMAT_FIELDS
	if (UHoamatFieldsSubsystem* Fields = UHoamatFieldsSubsystem::Get(World))
	{
		Fields->ForceSeason(Number(TEXT("season"), -1));
	}
#endif
#if WITH_HOAMAT_UI
	FString Screen;
	if (Shot->TryGetStringField(TEXT("screen"), Screen))
	{
		const int64 Value = StaticEnum<EHoamatScreen>()->GetValueByNameString(Screen);
		UHoamatUiSubsystem* Ui = GetGameInstance()->GetSubsystem<UHoamatUiSubsystem>();
		if (Value == INDEX_NONE || !Ui)
		{
			UE_LOG(LogHoamatTogether, Error, TEXT("FILM there is no screen %s"), *Screen);
		}
		else if (EHoamatScreen(Value) == EHoamatScreen::None)
		{
			Ui->CloseAll();
		}
		else
		{
			Ui->Open(EHoamatScreen(Value));
		}
	}
#endif
}

/** Keeps to the right half of the road and to the speed */
void UHoamatFilm::Drive(float DeltaSeconds)
{
	AHoamatVehicle* Now = Car();
	const double Kmh = Number(TEXT("kmh"), 0);
	if (!Now || Kmh <= 0)
	{
		return;
	}
	const FVector Ahead = Now->GetActorForwardVector().GetSafeNormal2D();
	const FVector At = Now->GetActorLocation();
	const float Speed = FVector::DotProduct(Now->GetVelocity(), Ahead);
	float Wanted = Steered;
#if WITH_HOAMAT_TRAFFIC
	const UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(Now->GetWorld());
	const float Reach = FMath::Clamp(Speed * 0.75f, 700.f, 2200.f);
	FHoamatRoadSpot Spot;
	if (Traffic && Traffic->FindRoadAhead(At, Ahead * FMath::Max(Speed, 300.f), Reach, Reach + 150, Spot))
	{
		const FVector Way = Spot.Transform.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		const float Beside = Spot.bOneWay ? 0 : Number(TEXT("beside"), Spot.Width / 400) * 100;
		const FVector To = Spot.Transform.GetLocation() + FVector(-Way.Y, Way.X, 0) * Beside - At;
		const float Angle = FMath::Atan2(FVector::DotProduct(To, FVector(-Ahead.Y, Ahead.X, 0)), FVector::DotProduct(To, Ahead));
		Wanted = FMath::RadiansToDegrees(FMath::Atan2(2 * 260 * FMath::Sin(Angle), FMath::Max(To.Size2D(), 100.)));
	}
#endif
	Steered = FMath::FInterpTo(Steered, Wanted, DeltaSeconds, 8);
	FHoamatDriverInput Input;
	const float Missing = Kmh - Speed * 0.036f;
	Input.Throttle = FMath::Clamp(0.25f + Missing * 0.12f, 0.f, 1.f);
	Input.Brake = FMath::Clamp(-Missing * 0.06f - 0.2f, 0.f, 0.6f);
	Input.SteerAngle = Steered;
	Now->SetDriverInput(Input);
}

void UHoamatFilm::Aim(float Part, float DeltaSeconds, bool bCut)
{
	TArray<FVector> Eyes = Points(TEXT("eyes")), Looks = Points(TEXT("looks"));
	if (!Eyes.Num() || !Looks.Num())
	{
		return;
	}
	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* Player = World->GetFirstPlayerController();
	ACameraActor* Own = Camera.Get();
	if (!Own)
	{
		Own = World->SpawnActor<ACameraActor>();
		Own->GetCameraComponent()->SetConstraintAspectRatio(false);
		Camera = Own;
	}
	const float Ease = Number(TEXT("ease"), 0);
	Part = FMath::Lerp(Part, FMath::SmoothStep(0.f, 1.f, Part), Ease);
	FVector Eye, Look;
	const AHoamatVehicle* Now = Car();
	const bool bRigid = Flag(TEXT("rigid"));
	if (Now && (bRigid || Flag(TEXT("follow"))))
	{
		// metres ahead of the car, to its right and up
		const FTransform Is = Now->GetActorTransform();
		const float Pull = bCut ? 1 : 1 - FMath::Exp(-DeltaSeconds * Number(TEXT("pull"), 6));
		FollowedYaw += FRotator::NormalizeAxis(Is.Rotator().Yaw - FollowedYaw) * Pull;
		// sideways and ahead at once, up and down softly
		Followed = FVector(Is.GetLocation().X, Is.GetLocation().Y, bCut ? Is.GetLocation().Z : FMath::Lerp(Followed.Z, Is.GetLocation().Z, Pull));
		const FTransform From = bRigid ? FTransform(Is.GetRotation(), Is.GetLocation()) : FTransform(FRotator(0, FollowedYaw, 0), Followed);
		Eye = From.TransformPosition(Along(Eyes, Part) * 100);
		Look = From.TransformPosition(Along(Looks, Part) * 100);
	}
	else if (FString Species; Shot->TryGetStringField(TEXT("animal"), Species))
	{
		// metres east, south and above the ground, as seen from the animal
		const FVector Beast = FindAnimal(FName(*Species), Eyes);
		for (FVector& Point : Eyes)
		{
			FVector To;
			const FVector At = Beast / 100 + FVector(Point.X, Point.Y, 0);
			Ground(FVector(At.X, At.Y, Point.Z), To);
			Point = To;
		}
		Eye = Along(Eyes, Part);
		Look = Beast + Along(Looks, Part) * 100;
	}
	else
	{
		for (TArray<FVector>* List : { &Eyes, &Looks })
		{
			for (FVector& Point : *List)
			{
				FVector To;
				Ground(Point, To);
				Point = To;
			}
		}
		Eye = Along(Eyes, Part);
		Look = Flag(TEXT("watch")) && Now ? Now->GetActorLocation() + FVector(0, 0, 60) : Along(Looks, Part);
	}
	FRotator Facing = (Look - Eye).Rotation();
	if (bRigid)
	{
		Facing.Roll = Now ? Now->GetActorRotation().Roll : 0;
	}
	if (const float Shake = Number(TEXT("shake"), 0); Shake > 0)
	{
		// like a camera in the hand
		const float T = Clock * 1.3f;
		Facing.Pitch += Shake * FMath::PerlinNoise1D(T);
		Facing.Yaw += Shake * FMath::PerlinNoise1D(T + 37.4f);
		Facing.Roll += Shake * 0.5f * FMath::PerlinNoise1D(T + 71.9f);
	}
	Own->SetActorLocationAndRotation(Eye, Facing);
	UCameraComponent* Lens = Own->GetCameraComponent();
	const float Fov = Number(TEXT("fov"), 60);
	Lens->SetFieldOfView(FMath::Lerp(Fov, Number(TEXT("fovTo"), Fov), Part));
	Lens->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Lens->PostProcessSettings.MotionBlurAmount = Number(TEXT("blur"), 0.5);
	Lens->PostProcessSettings.bOverride_MotionBlurTargetFPS = true;
	Lens->PostProcessSettings.MotionBlurTargetFPS = 0;
	Lens->PostProcessSettings.bOverride_VignetteIntensity = true;
	Lens->PostProcessSettings.VignetteIntensity = 0.3f;
	if (const float Stop = Number(TEXT("fstop"), 0); Stop > 0)
	{
		Lens->PostProcessSettings.bOverride_DepthOfFieldFstop = true;
		Lens->PostProcessSettings.DepthOfFieldFstop = Stop;
		Lens->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
		Lens->PostProcessSettings.DepthOfFieldFocalDistance = Number(TEXT("focus"), FVector::Dist(Eye, Look) / 100) * 100;
	}
	else
	{
		Lens->PostProcessSettings.bOverride_DepthOfFieldFstop = false;
		Lens->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = false;
	}
	if (bCut)
	{
		Lens->NotifyCameraCut();
	}
	Player->SetViewTarget(Own);
}

/** Stays with one animal near "near" that nothing hides */
FVector UHoamatFilm::FindAnimal(FName Species, const TArray<FVector>& Eyes)
{
	FVector Place = FVector::ZeroVector;
#if WITH_HOAMAT_ANIMALS
	UWorld* World = GetGameInstance()->GetWorld();
	const TArray<FVector> Near = Points(TEXT("near"));
	Ground(Near.Num() ? FVector(Near[0].X, Near[0].Y, 0) : FVector::ZeroVector, Place);
	const UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(World);
	const TArray<FHoamatAnimalInfo> All = Animals ? Animals->FindNear(Place, 20000, Species) : TArray<FHoamatAnimalInfo>();
	const FHoamatAnimalInfo* Kept = All.FindByPredicate([this](const FHoamatAnimalInfo& One) { return One.Animal == Animal; });
	// while it settles there may still come a better one
	if (!Kept || Phase == EPhase::Settle)
	{
		Kept = nullptr;
		for (const FHoamatAnimalInfo& One : All)
		{
			bool bFree = true;
			for (const FVector& Point : Eyes)
			{
				FVector Eye;
				FHitResult Hit;
				const FVector At = One.Location / 100 + FVector(Point.X, Point.Y, 0);
				bFree = bFree && Ground(FVector(At.X, At.Y, Point.Z), Eye)
					&& !World->LineTraceSingleByObjectType(Hit, Eye, One.Location + FVector(0, 0, 80), FCollisionObjectQueryParams(ECC_WorldStatic));
			}
			if (bFree)
			{
				Kept = &One;
				break;
			}
		}
		Kept = !Kept && All.Num() ? &All[0] : Kept;
	}
	if (Kept)
	{
		if (Animal != Kept->Animal)
		{
			UE_LOG(LogHoamatTogether, Display, TEXT("FILM watches %s %d of %d"), *Species.ToString(), Kept->Animal, All.Num());
		}
		Animal = Kept->Animal;
		return Kept->Location;
	}
#endif
	return Place;
}

void UHoamatFilm::HidePeople() const
{
#if WITH_HOAMAT_TRAFFIC
	UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(GetGameInstance()->GetWorld());
	if (Traffic && Camera.IsValid() && !Flag(TEXT("people")))
	{
		TArray<FHoamatTrafficPerson> Persons;
		Traffic->GetPersons(Camera->GetActorLocation(), 25000, Persons);
		for (const FHoamatTrafficPerson& Person : Persons)
		{
			Traffic->RemovePerson(Person.Id);
		}
	}
#endif
}

void UHoamatFilm::Tick(float DeltaSeconds)
{
	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	const double Real = FPlatformTime::Seconds() - Since;
	Clock += DeltaSeconds;
	const bool bWorld = Shot && Shot->HasField(TEXT("eyes"));
	switch (Phase)
	{
	case EPhase::Begin:
		// the map with its first tiles, or the title
		if (Player && Real > 10)
		{
			GAreScreenMessagesEnabled = false;
			Next();
		}
		break;
	case EPhase::Ground:
	{
		if (!bWorld)
		{
			Enter();
			Go(EPhase::Settle);
			break;
		}
		APawn* Body = Player ? Player->GetPawn() : nullptr;
		if (!Body)
		{
			break;
		}
		// with a follow camera the points belong to the car
		const TArray<TSharedPtr<FJsonValue>>* At = nullptr;
		const bool bCar = Shot->TryGetArrayField(TEXT("car"), At) && At->Num() >= 2;
		const TArray<FVector> Eyes = Points(Shot->HasField(TEXT("near")) ? TEXT("near") : TEXT("eyes"));
		const FVector First = Eyes.Num() ? Eyes[0] : FVector::ZeroVector;
		const FVector2D Place = (bCar ? FVector2D((*At)[0]->AsNumber(), (*At)[1]->AsNumber()) : FVector2D(First)) * 100;
		const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(World);
		FVector Foot;
		const bool bThere = Hub && Hub->IsGroundLoaded(Place) && Hub->FindGround(Place, Foot, Body);
		if (Real < 4 || !bThere)
		{
			// he hangs above the place and so holds it loaded
			Body->SetActorLocation(bThere ? Foot + FVector(0, 0, 3000) : FVector(Place, 150000), false, nullptr, ETeleportType::ResetPhysics);
			Player->SetViewTarget(Body);
			if (Real > 90)
			{
				UE_LOG(LogHoamatTogether, Error, TEXT("FILM %s: no ground"), *Shot->GetStringField(TEXT("name")));
				Next();
			}
			break;
		}
		if (!PlaceCar())
		{
			UE_LOG(LogHoamatTogether, Error, TEXT("FILM %s: no vehicle"), *Shot->GetStringField(TEXT("name")));
			Next();
			break;
		}
		Enter();
		Aim(0, 0, true);
		Go(EPhase::Settle);
		break;
	}
	case EPhase::Settle:
	{
		if (bWorld)
		{
			Aim(0, DeltaSeconds, false);
			HidePeople();
		}
		bool bReady = Real > Number(TEXT("settle"), 10);
#if WITH_HOAMAT_FIELDS
		const UHoamatFieldsSubsystem* Fields = UHoamatFieldsSubsystem::Get(World);
		bReady = bReady && (!bWorld || !Fields || Fields->IsSettled() || Real > 60);
#endif
		if (bReady)
		{
			AHoamatVehicle* Now = Car();
			UPrimitiveComponent* Body = Now ? Cast<UPrimitiveComponent>(Now->GetRootComponent()) : nullptr;
			if (const double Kmh = Number(TEXT("kmh"), 0); Body && bWorld && Kmh > 0)
			{
				Now->SetHandbrake(false);
				Now->SetEngineOn(true);
				Body->SetPhysicsLinearVelocity(Now->GetActorForwardVector() * Kmh / 0.036);
			}
			Go(EPhase::LeadIn);
		}
		break;
	}
	case EPhase::LeadIn:
		if (bWorld)
		{
			Drive(DeltaSeconds);
			Aim(0, DeltaSeconds, false);
			HidePeople();
		}
		if (Clock >= Number(TEXT("lead"), 1))
		{
			Go(EPhase::Film);
		}
		break;
	case EPhase::Film:
	{
		const float Seconds = Number(TEXT("seconds"), 4);
		const FString Name = Shot->GetStringField(TEXT("name"));
		if (Clock > Seconds)
		{
			FFileHelper::SaveStringArrayToFile(Times, *(Out / Name / TEXT("times.txt")));
			const AHoamatVehicle* Now = Car();
			UE_LOG(LogHoamatTogether, Display, TEXT("FILM %s: %d pictures in %.0f s, car at %s with %.0f km/h"), *Name, Frame, Real, Now ? *(Now->GetActorLocation() / 100).ToCompactString() : TEXT("-"), Now ? Now->GetSpeedKmh() : 0.f);
			Go(EPhase::Written);
			break;
		}
		if (bWorld)
		{
			Drive(DeltaSeconds);
			Aim(Clock / Seconds, DeltaSeconds, false);
			HidePeople();
		}
		// every n-th picture is enough to choose
		const int32 Every = FMath::Max(1, int32(Number(TEXT("every"), 1)));
		if (Frame % Every == 0)
		{
			FScreenshotRequest::RequestScreenshot(Out / Name / FString::Printf(TEXT("%05d.png"), Frame / Every), Flag(TEXT("ui")), false);
			Times.Add(FString::Printf(TEXT("%05d %.4f"), Frame / Every, Real));
		}
		++Frame;
		break;
	}
	case EPhase::Written:
		// the last pictures have to reach the disk
		if (Real > 1.5)
		{
			if (AHoamatVehicle* Now = Car())
			{
				Now->StopDriverInput();
			}
			Next();
		}
		break;
	default:
		break;
	}
}
