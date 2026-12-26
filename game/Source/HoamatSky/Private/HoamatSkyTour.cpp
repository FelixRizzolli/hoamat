// Takes screenshots and measures the GPU for tools/test-sky.ps1: Hoamat.Sky.Tour <file.json>

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/LocalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatAstronomy.h"
#include "HoamatSkyActor.h"
#include "HoamatSkyLog.h"
#include "HoamatSkySubsystem.h"
#include "LandscapeProxy.h"
#include "MaterialShared.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectIterator.h"

namespace
{
	class FHoamatSkyTour
	{
	public:
		FHoamatSkyTour(UWorld* InWorld, const TSharedPtr<FJsonObject>& InPlan) : World(InWorld), Plan(InPlan)
		{
			Shots = Plan->GetArrayField(TEXT("shots"));
			Out = Plan->GetStringField(TEXT("out"));
			Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FHoamatSkyTour::Tick));
		}

		~FHoamatSkyTour()
		{
			FTSTicker::RemoveTicker(Ticker);
		}

	private:
		TWeakObjectPtr<UWorld> World;
		TSharedPtr<FJsonObject> Plan;
		TArray<TSharedPtr<FJsonValue>> Shots;
		FString Out;
		FTSTicker::FDelegateHandle Ticker;
		TWeakObjectPtr<ACameraActor> Camera;
		TArray<AActor*> Boxes;
		int32 Index = -1;
		int32 Frame = 0;
		int32 Settle = 0;
		int32 Measure = 0;
		float Drive = 0;
		double GpuMs = 0;
		/** milliseconds of every frame since the shot began: whole frame, graphics card */
		TArray<FVector2f> Frames;
		FHoamatSkySave Saved;
		/** the clock runs to this moment, then stops */
		FDateTime Until = FDateTime(0);
		FVector Moves = FVector::ZeroVector;
		bool bReady = false;

		static FVector Point(const TArray<TSharedPtr<FJsonValue>>& V)
		{
			return FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber()) * 100;
		}

		/** Metres east, south and above the ground, or above the sea if "sea" is set; with "vehicle" ahead, right and up from the car of the player */
		FVector Place(const TSharedPtr<FJsonObject>& View, const TCHAR* Field) const
		{
			FVector P = Point(View->GetArrayField(Field));
			if (View->HasField(TEXT("vehicle")))
			{
				// found by name, so that this module needs no other
				for (TActorIterator<APawn> It(World.Get()); It; ++It)
				{
					if (It->GetName().StartsWith(TEXT("HoamatVehicle")))
					{
						return It->GetActorLocation() + It->GetActorRotation().RotateVector(P);
					}
				}
				UE_LOG(LogHoamatSky, Error, TEXT("HOAMAT FAIL no vehicle for this view"));
				return P;
			}
			FHitResult Hit;
			FCollisionQueryParams Query;
			Query.AddIgnoredActors(Boxes);
			if (!View->HasField(TEXT("sea")) && World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, 400000), FVector(P.X, P.Y, -10000), ECC_Visibility, Query))
			{
				P.Z += Hit.ImpactPoint.Z;
			}
			return P;
		}

		void Prepare()
		{
			APlayerController* Player = World->GetFirstPlayerController();
			Camera = World->SpawnActor<ACameraActor>();
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
			Player->SetViewTarget(Camera.Get());
			if (AHUD* Hud = Player->GetHUD())
			{
				Hud->bShowHUD = false;
			}
			GEngine->bEnableOnScreenDebugMessages = false;
			for (const TCHAR* Command : { TEXT("r.VSync 0"), TEXT("t.MaxFPS 0"), TEXT("r.GPUCsvStatsEnabled 1"), TEXT("r.MotionBlurQuality 0") })
			{
				GEngine->Exec(World.Get(), Command);
			}

			const TArray<TSharedPtr<FJsonValue>>* Wanted = nullptr;
			if (Plan->TryGetArrayField(TEXT("boxes"), Wanted))
			{
				// stand-ins for buildings, which the map does not have yet
				UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
				for (const TSharedPtr<FJsonValue>& Value : *Wanted)
				{
					const TSharedPtr<FJsonObject> Box = Value->AsObject();
					AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Place(Box, TEXT("at")), FRotator::ZeroRotator);
					Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
					Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
					if (UMaterialInterface* Grey = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hoamat/Materials/M_Concrete.M_Concrete")))
					{
						Actor->GetStaticMeshComponent()->SetMaterial(0, Test(Grey));
					}
					Actor->SetActorScale3D(Point(Box->GetArrayField(TEXT("size"))) / 100);
					Boxes.Add(Actor);
				}
			}
			ShowSurfaces();
		}

		/** The copy of a material with the surface function in it, made by import_sky.py for these tests only */
		static UMaterialInterface* Test(UMaterialInterface* Material)
		{
			const FString Name = TEXT("/Game/Hoamat/Sky/Test/") + Material->GetName();
			return FPackageName::DoesPackageExist(Name) ? LoadObject<UMaterialInterface>(nullptr, *(Name + TEXT(".") + Material->GetName())) : Material;
		}

		void ShowSurfaces()
		{
			int32 Changed = 0;
			for (TActorIterator<AStaticMeshActor> It(World.Get()); It; ++It)
			{
				UStaticMeshComponent* Component = It->GetStaticMeshComponent();
				for (int32 i = 0; Component && i < Component->GetNumMaterials(); i++)
				{
					UMaterialInterface* Material = Component->GetMaterial(i);
					if (UMaterialInterface* Other = Material ? Test(Material) : nullptr; Other != Material)
					{
						Component->SetMaterial(i, Other);
						Changed++;
					}
				}
			}
#if WITH_EDITOR
			// each part of the landscape has instances of its own; the ones that hold its layers get the other parent
			FMaterialUpdateContext Context;
			TMap<UMaterialInterface*, UMaterialInterface*> Grounds;
			for (TActorIterator<ALandscapeProxy> It(World.Get()); It; ++It)
			{
				for (UMaterialInterface* Material : { It->GetLandscapeMaterial(), It->GetLandscapeHoleMaterial() })
				{
					if (Material)
					{
						Grounds.Add(Material, Test(Material));
					}
				}
			}
			TArray<UMaterialInstanceConstant*> Instances;
			for (TObjectIterator<UMaterialInstanceConstant> It; It; ++It)
			{
				if (UMaterialInterface* const* Other = Grounds.Find(It->Parent); Other && *Other != It->Parent)
				{
					Instances.Add(*It);
				}
			}
			for (UMaterialInstanceConstant* Instance : Instances)
			{
				UMaterialInterface* Other = Grounds[Instance->Parent];
				// outside the editor only an empty parent may be filled
				Instance->Parent = nullptr;
				Instance->SetParentEditorOnly(Other);
				Context.AddMaterialInstance(Instance);
				Instance->PostEditChange();
				Changed++;
			}
#endif
#if WITH_EDITOR
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
#endif
			UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT %d surfaces show wetness and snow"), Changed);
		}

		void Start(const TSharedPtr<FJsonObject>& Shot)
		{
			UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World.Get());
			const TSharedPtr<FJsonObject> View = Plan->GetObjectField(TEXT("views"))->GetObjectField(Shot->GetStringField(TEXT("view")));
			const FVector Eye = Place(View, TEXT("eye"));
			const FVector Target = Place(View, TEXT("target"));
			Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
			Camera->GetCameraComponent()->SetFieldOfView(View->GetNumberField(TEXT("fov")));
			// the sky reads the camera, so it has to know the new place before the jump
			World->GetFirstPlayerController()->PlayerCameraManager->UpdateCamera(0);

			Sky->SetTimeScale(0);
			double Quality = 2;
			Shot->TryGetNumberField(TEXT("quality"), Quality);
			// as if the player had chosen it
			double Shadows = Quality;
			Shot->TryGetNumberField(TEXT("shadows"), Shadows);
			GEngine->Exec(World.Get(), *FString::Printf(TEXT("sg.EffectsQuality %d"), static_cast<int32>(Quality)));
			GEngine->Exec(World.Get(), *FString::Printf(TEXT("sg.ShadowQuality %d"), static_cast<int32>(Shadows)));
			FString Text;
			if (Shot->TryGetStringField(TEXT("preset"), Text))
			{
				Sky->ApplyPreset(*Text);
			}
			FDateTime Time;
			if (Shot->TryGetStringField(TEXT("time"), Text) && HoamatAstronomy::ReadTime(Text, Time))
			{
				Sky->SetLocalTime(Time);
			}
			if (Shot->TryGetStringField(TEXT("weather"), Text))
			{
				Sky->ForceWeather(*Text, 0);
			}
			const TArray<TSharedPtr<FJsonValue>>* Commands = nullptr;
			if (Shot->TryGetArrayField(TEXT("commands"), Commands))
			{
				for (const TSharedPtr<FJsonValue>& Command : *Commands)
				{
					GEngine->Exec(World.Get(), *Command->AsString());
				}
			}
			double Number = 0;
			if (Shot->TryGetNumberField(TEXT("scale"), Number))
			{
				Sky->SetTimeScale(Number);
			}
			// as if the player loaded the game saved in an earlier shot
			if (Shot->HasField(TEXT("load")))
			{
				Sky->SetSave(Saved);
				Sky->SetTimeScale(0);
			}
			Until = FDateTime(0);
			if (Shot->TryGetStringField(TEXT("until"), Text))
			{
				HoamatAstronomy::ReadTime(Text, Until);
			}
			Frames.Reset();
			Moves = Sky->GetSkyActor() ? Sky->GetSkyActor()->GetMoves() : FVector::ZeroVector;
			Settle = Shot->TryGetNumberField(TEXT("settle"), Number) ? Number : 100;
			Number = 0;
			Shot->TryGetNumberField(TEXT("measure"), Number);
			Measure = Number;
			GpuMs = 0;
			Frame = 0;
			// metres per second ahead, as from a car
			Number = 0;
			Shot->TryGetNumberField(TEXT("drive"), Number);
			Drive = Number;
		}

		/** Clouds and rain have to follow the choice for effects, fog the one for shadows: samples of the clouds, layers of rain in sight, fine fog */
		void CheckQuality(const FString& Name, const TArray<TSharedPtr<FJsonValue>>& Wanted) const
		{
			const AHoamatSky* Sky = UHoamatSkySubsystem::Get(World.Get())->GetSkyActor();
			const UVolumetricCloudComponent* Clouds = Sky ? Sky->FindComponentByClass<UVolumetricCloudComponent>() : nullptr;
			const float Samples = Clouds ? Clouds->ViewSampleCountScale : 0;
			const int32 Layers = Sky ? Sky->CountRainLayers() : 0;
			const IConsoleVariable* Fine = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricFog"));
			const bool bFog = Fine && Fine->GetInt() > 0;
			const bool bGood = FMath::IsNearlyEqual(Samples, static_cast<float>(Wanted[0]->AsNumber()), 0.001f) && Layers == static_cast<int32>(Wanted[1]->AsNumber()) && bFog == Wanted[2]->AsBool();
			UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT %s quality %s: clouds %.2f, rain %d layers, fine fog %d"), bGood ? TEXT("ok") : TEXT("FAIL"), *Name, Samples, Layers, bFog);
		}

		/** What a jump costs: the worst frame of the first 1.5 s against the usual ones at the end of the shot */
		void ReportFrames(const FString& Name) const
		{
			if (!Shots[Index]->AsObject()->HasField(TEXT("frames")) || Frames.Num() < 40)
			{
				return;
			}
			FVector2f Worst(0, 0), Usual(0, 0);
			int32 WorstAt = 0, Slow = 0;
			float Seconds = 0;
			for (int32 i = 0; i < Frames.Num() && Seconds < 1.5f; i++)
			{
				Seconds += Frames[i].X / 1000;
				WorstAt = Frames[i].X > Worst.X ? i + 1 : WorstAt;
				Worst = FVector2f::Max(Worst, Frames[i]);
				Slow += Frames[i].X > 30;
			}
			for (int32 i = Frames.Num() - 20; i < Frames.Num(); i++)
			{
				Usual += Frames[i] / 20;
			}
			UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT frames %s: worst %.1f ms (frame %d), graphics card %.1f ms, %d frames over 30 ms; usual %.1f ms, graphics card %.1f ms"),
				*Name, Worst.X, WorstAt, Worst.Y, Slow, Usual.X, Usual.Y);
		}

		void Report(const FString& Name)
		{
			const TArray<TSharedPtr<FJsonValue>>* Wanted = nullptr;
			if (Shots[Index]->AsObject()->TryGetArrayField(TEXT("follows"), Wanted))
			{
				CheckQuality(Name, *Wanted);
			}
			UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World.Get());
			if (Shots[Index]->AsObject()->HasField(TEXT("save")))
			{
				Saved = Sky->GetSave();
			}
			ReportFrames(Name);
			const FVector At = Camera->GetActorLocation();
			const FHoamatSurfaceState Ground = Sky->GetSurface(At);
			const FHoamatFireWeather Fire = Sky->GetFireWeather(At);
			FString Line = FString::Printf(TEXT("HOAMAT shot %s: %s %s, sun %.1f deg%s, %.3g lux, lamps %d, %.1f C, snow line %.0f m, wind %.1f m/s, wet %.2f, pool %.1f mm, snow %.1f cm, tyre %.2f, fire damping %.3f"),
				*Name, *Sky->GetLocalTime().ToString(TEXT("%Y-%m-%d %H:%M")), *Sky->GetWeather().ToString(), Sky->GetSunElevation(), Sky->IsSunOverMountains() ? TEXT("") : TEXT(" (hidden)"),
				Sky->GetLightLevel(), Sky->AreLampsOn(), Sky->GetTemperature(At), Sky->GetSnowLine(), Sky->GetWind(At).Size() / 100, Ground.Wetness, Ground.WaterDepth, Ground.SnowDepth, Ground.TyreGrip, Fire.Damping);
			if (Measure > 0)
			{
				Line += FString::Printf(TEXT(", GPU frame %.2f ms"), GpuMs / Measure);
			}
			UE_LOG(LogHoamatSky, Display, TEXT("%s"), *Line);

			if (Sky->AreLampsOn())
			{
				TArray<TPair<float, const ULocalLightComponent*>> Lights;
				for (TObjectIterator<ULocalLightComponent> It; It; ++It)
				{
					if (It->GetWorld() == World.Get() && It->IsVisible())
					{
						Lights.Emplace(FVector::Dist(It->GetComponentLocation(), At) / 100, *It);
					}
				}
				Lights.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
				for (int32 i = 0; i < FMath::Min(3, Lights.Num()); i++)
				{
					const ULocalLightComponent* Light = Lights[i].Value;
					UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT light %d of %d: %s of %s, %.0f m away, %.0f units, reach %.0f m"), i + 1, Lights.Num(), *Light->GetName(), *GetNameSafe(Light->GetOwner()), Lights[i].Key, Light->Intensity, Light->AttenuationRadius / 100);
				}
			}

			// clouds, rain and wind keep their speed when the clock runs faster
			if (Sky->GetTimeScale() > 0 && Sky->GetSkyActor())
			{
				const FVector Way = Sky->GetSkyActor()->GetMoves() - Moves;
				UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT clock %.0f: in %.2f s clouds %.2f m/s, rain %.2f m/s"), Sky->GetTimeScale(), Way.X, Way.Y / Way.X, Way.Z / Way.X);
			}

			// the roof picture against line traces
			float Worst = 0, Height = 0;
			int32 Compared = 0;
			if (Ground.Wetness > 0.1f && Sky->GetSkyActor())
			{
				for (int32 i = 0; i < 25; i++)
				{
					const FVector P = At + FVector(i % 5 - 2, i / 5 - 2, 0) * 600;
					FHitResult Hit;
					if (World->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 14000), P - FVector(0, 0, 100000), ECC_Visibility) && Sky->GetSkyActor()->ReadRoof(P, Height))
					{
						Worst = FMath::Max(Worst, FMath::Abs(Height - static_cast<float>(Hit.ImpactPoint.Z)));
						Compared++;
					}
				}
				UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT roofs: %d points, picture and line trace differ by %.0f cm at most"), Compared, Worst);
			}
		}

		bool Tick(float Seconds)
		{
			if (!World.IsValid() || !World->GetFirstPlayerController())
			{
				return true;
			}
			if (!bReady)
			{
				// streaming and the first shaders
				if (++Frame < 150)
				{
					return true;
				}
				bReady = true;
				Prepare();
				Next();
				return true;
			}
			const FString Name = Shots[Index]->AsObject()->GetStringField(TEXT("name"));
			Frame++;
			Frames.Emplace(Seconds * 1000, FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			if (Until.GetTicks() > 0)
			{
				UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World.Get());
				if (Sky->GetLocalTime() < Until)
				{
					Frame = 0;
				}
				else
				{
					Sky->SetTimeScale(0);
					Until = FDateTime(0);
				}
			}
			if (Drive > 0 && Camera.IsValid())
			{
				Camera->AddActorWorldOffset(Camera->GetActorForwardVector().GetSafeNormal2D() * Drive * 100 * Seconds);
			}
#if CSV_PROFILER
			if (Measure > 0 && Frame == Settle)
			{
				FCsvProfiler::Get()->BeginCapture(-1, Out, Name + TEXT(".csv"));
			}
#endif
			if (Measure > 0 && Frame > Settle && Frame <= Settle + Measure)
			{
				GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			}
			// the parts of the map around a new place come in after the jump
			if ((Frame == 25 || Frame == 60) && !Shots[Index]->AsObject()->HasField(TEXT("frames")))
			{
				ShowSurfaces();
			}
			// a stroke of lightning, east, south in m from the camera, short before the picture
			const TArray<TSharedPtr<FJsonValue>>* Strike = nullptr;
			if (Frame == Settle - 2 && Shots[Index]->AsObject()->TryGetArrayField(TEXT("strike"), Strike))
			{
				FVector P = Camera->GetActorLocation() + FVector((*Strike)[0]->AsNumber(), (*Strike)[1]->AsNumber(), 0) * 100;
				P.Z = 60000;
				UHoamatSkySubsystem::Get(World.Get())->Strike(P, 1);
			}
			if (Frame == Settle + Measure + 1)
			{
#if CSV_PROFILER
				if (Measure > 0)
				{
					FCsvProfiler::Get()->EndCapture();
				}
#endif
				Report(Name);
				if (!Shots[Index]->AsObject()->HasField(TEXT("nopicture")))
				{
					FScreenshotRequest::RequestScreenshot(Out / Name + TEXT(".png"), false, false);
				}
			}
			// the picture and the file of numbers need a few frames
			if (Frame > Settle + Measure + 12)
			{
				Next();
			}
			return true;
		}

		void Next()
		{
			if (++Index < Shots.Num())
			{
				Start(Shots[Index]->AsObject());
				return;
			}
			UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT done"));
			FPlatformMisc::RequestExit(false);
			Index = Shots.Num() - 1;
			Frame = -100000;
		}
	};

	TUniquePtr<FHoamatSkyTour> Tour;

	FAutoConsoleCommandWithWorldAndArgs TourCommand(TEXT("Hoamat.Sky.Tour"), TEXT("Takes the screenshots listed in a JSON file, then quits"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FString Text;
			TSharedPtr<FJsonObject> Plan;
			if (Args.Num() && World && FFileHelper::LoadFileToString(Text, *Args[0]) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Plan) && Plan)
			{
				Tour = MakeUnique<FHoamatSkyTour>(World, Plan);
			}
			else
			{
				UE_LOG(LogHoamatSky, Error, TEXT("HOAMAT FAIL no tour"));
				FPlatformMisc::RequestExit(false);
			}
		}));
}

#endif
