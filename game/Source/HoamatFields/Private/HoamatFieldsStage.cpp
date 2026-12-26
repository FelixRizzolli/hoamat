#include "HoamatFieldsStage.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "HoamatFieldsSubsystem.h"
#include "HoamatFieldsView.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatFieldsStage, Log, All);

namespace
{
	constexpr double Cm = 100;

	FVector Three(const TSharedPtr<FJsonObject>& From, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		return From->TryGetArrayField(Name, List) && List->Num() == 3 ? FVector((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), (*List)[2]->AsNumber()) : FVector::ZeroVector;
	}

	FString Spread(TArray<float> List)
	{
		if (List.Num() == 0)
		{
			return TEXT("-");
		}
		List.Sort();
		return FString::Printf(TEXT("middle %.2f, 95 %% %.2f, 99 %% %.2f, worst %.2f"), List[List.Num() / 2], List[List.Num() * 95 / 100], List[List.Num() * 99 / 100], List.Last());
	}
}

AHoamatFieldsStage::AHoamatFieldsStage()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AHoamatFieldsStage::Play(const FString& Folder)
{
	Out = Folder;
	FString Text;
	TSharedPtr<FJsonObject> Root;
	FString Only;
	FParse::Value(FCommandLine::Get(), TEXT("HoamatFieldsScenes="), Only, false);
	TArray<FString> Chosen;
	Only.ParseIntoArray(Chosen, TEXT(","));
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Fields/stage.json"))) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root->TryGetArrayField(TEXT("scenes"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> From = Value->AsObject();
			FScene Scene;
			Scene.Name = From->GetStringField(TEXT("name"));
			Scene.Eye = Three(From, TEXT("eye"));
			Scene.Look = Three(From, TEXT("look"));
			double Number = 0;
			if (From->TryGetNumberField(TEXT("season"), Number))
			{
				Scene.Season = float(Number);
			}
			if (From->TryGetNumberField(TEXT("kmh"), Number))
			{
				Scene.Speed = float(Number);
			}
			if (From->TryGetNumberField(TEXT("seconds"), Number))
			{
				Scene.Seconds = float(Number);
			}
			if (From->TryGetNumberField(TEXT("break"), Number))
			{
				Scene.Break = int32(Number);
			}
			if (Chosen.Num() == 0 || Chosen.Contains(Scene.Name))
			{
				Scenes.Add(Scene);
			}
		}
	}
	Real = FPlatformTime::Seconds();
}

double AHoamatFieldsStage::GroundUnder(const FVector& Metres) const
{
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Metres.X * Cm, Metres.Y * Cm, 400000), FVector(Metres.X * Cm, Metres.Y * Cm, -10000), FCollisionObjectQueryParams(ECC_WorldStatic)) ? Hit.ImpactPoint.Z : 0;
}

void AHoamatFieldsStage::Enter(const FScene& Scene)
{
	const FVector Eye(Scene.Eye.X * Cm, Scene.Eye.Y * Cm, GroundUnder(Scene.Eye) + Scene.Eye.Z * Cm), Look(Scene.Look.X * Cm, Scene.Look.Y * Cm, GroundUnder(Scene.Look) + Scene.Look.Z * Cm);
	Camera->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());
	UHoamatFieldsSubsystem::Get(this)->ForceSeason(Scene.Season);
	Clock = 0;
	Shot = -1;
	bBroken = false;
	Frames.Reset();
	Own.Reset();
	Real = FPlatformTime::Seconds();
}

void AHoamatFieldsStage::Leave(const FScene& Scene)
{
	const FHoamatFieldsCounts Count = UHoamatFieldsSubsystem::Get(this)->GetCounts();
	UE_LOG(LogHoamatFieldsStage, Display, TEXT("HOAMAT %s: there after %.1f s; %d tiles, %d meshes in %d groups, %d card groups with %d triangles, %d can break, %d broken"), *Scene.Name, Shot, Count.Tiles, Count.Meshes, Count.MeshGroups,
		Count.CardGroups, Count.CardTriangles, Count.Things, Count.Broken);
	UE_LOG(LogHoamatFieldsStage, Display, TEXT("HOAMAT %s: frame ms %s; fields on the game thread ms %s"), *Scene.Name, *Spread(Frames), *Spread(Own));
	if (const AHoamatFieldsView* View = UHoamatFieldsSubsystem::Get(this)->GetView())
	{
		UE_LOG(LogHoamatFieldsStage, Display, TEXT("HOAMAT %s: ground between its points %.3f m off at most"), *Scene.Name, View->CheckGround());
	}
}

void AHoamatFieldsStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	UHoamatFieldsSubsystem* Fields = UHoamatFieldsSubsystem::Get(this);
	if (!Player || !Fields)
	{
		return;
	}
	if (!Camera)
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		Camera->GetCameraComponent()->SetFieldOfView(70);
	}
	Player->SetViewTarget(Camera);
	const double Time = FPlatformTime::Seconds();
	const float Frame = float((Time - Real) * 1000);
	Real = Time;
	Clock += DeltaSeconds;
	if (Now == INDEX_NONE)
	{
		// the map and its shaders first
		if (Clock > 8)
		{
			Now = 0;
			if (Scenes.Num() > 0)
			{
				Enter(Scenes[0]);
			}
		}
		return;
	}
	if (Now >= Scenes.Num())
	{
		UE_LOG(LogHoamatFieldsStage, Display, TEXT("HOAMAT stage finished"));
		Now = INDEX_NONE;
		SetActorTickEnabled(false);
		UKismetSystemLibrary::QuitGame(this, Player, EQuitPreference::Quit, false);
		return;
	}
	const FScene& Scene = Scenes[Now];
	if (Shot < 0)
	{
		if (Clock > 2 && (Fields->IsSettled() || Clock > 50))
		{
			Shot = Clock;
			Fields->GetCounts();
		}
		return;
	}
	const float Since = Clock - Shot;
	if (Scene.Break > 0 && !bBroken)
	{
		bBroken = true;
		// what a car would leave behind, without a car
		const AHoamatFieldsView* View = Fields->GetView();
		for (int32 i = 0; View && i < Scene.Break; ++i)
		{
			for (const FFieldsKind& Kind : View->GetCatalog().Kinds)
			{
				FVector Foot;
				float Yaw = 0;
				if (!Kind.Thing.IsNone() && View->FindThing(Kind.Thing, Foot, Yaw))
				{
					Fields->ThingChanged(Foot, i % 4 == 3 ? 1 : 2, Yaw + 90);
				}
			}
		}
	}
	const float Wait = FMath::Max(Scene.Break > 0 ? 6.f : 3.f, Scene.Seconds);
	if (Since > 1 && Since < Wait)
	{
		Frames.Add(Frame);
		Own.Add(Fields->GetCounts().Milliseconds);
		if (Scene.Speed > 0)
		{
			const FVector Way = FVector(Scene.Look.X - Scene.Eye.X, Scene.Look.Y - Scene.Eye.Y, 0).GetSafeNormal();
			FVector At = Camera->GetActorLocation() + Way * (Scene.Speed / 3.6 * Cm * DeltaSeconds);
			At.Z = GroundUnder(At / Cm) + Scene.Eye.Z * Cm;
			Camera->SetActorLocation(At);
		}
	}
	else if (Since >= Wait && Since - DeltaSeconds < Wait)
	{
		FScreenshotRequest::RequestScreenshot(Out / Scene.Name + TEXT(".png"), false, false);
	}
	else if (Since > Wait + 1)
	{
		Leave(Scene);
		Now += 1;
		if (Scenes.IsValidIndex(Now))
		{
			Enter(Scenes[Now]);
		}
	}
}
