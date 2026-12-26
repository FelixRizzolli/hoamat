#include "HoamatSkyActor.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatClimate.h"
#include "HoamatSkyLog.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace
{
	const TCHAR* const Folder = TEXT("/Game/Hoamat/Sky/Generated/");
	/** Tag of the lamps, set by import_props.py */
	const FName PropTag(TEXT("HoamatProps"));

	/** Side of the box around the camera that is full of drops, cm, one per layer */
	constexpr float RainBox[] = { 1000, 2200, 4400, 7500 };
	constexpr float SnowBox[] = { 700, 1500, 3000, 6000 };
	constexpr float SplashBox = 2400;
	/** The picture of the roofs: width in cm, pixels, height of the camera over the viewer */
	constexpr float RoofWidth = 7680;
	constexpr int32 RoofPixels = 512;
	constexpr float RoofCameraHeight = 15000;
	constexpr float RainSpeed = 850;
	constexpr float SnowSpeed = 130;

	/** The engine reckons with three colours only, so its twilight is magenta and lights the ground pink. This puts right what falls on the
		ground: a row for every half degree of the sun from 2.5 above to 7 below the horizon, reckoned with its own method */
	const FLinearColor DuskLight[] = {
		FLinearColor(1.00f, 1.00f, 1.00f), FLinearColor(0.97f, 1.01f, 1.02f), FLinearColor(0.92f, 1.02f, 1.05f),
		FLinearColor(0.87f, 1.03f, 1.08f), FLinearColor(0.82f, 1.05f, 1.11f), FLinearColor(0.77f, 1.07f, 1.12f),
		FLinearColor(0.71f, 1.10f, 1.15f), FLinearColor(0.67f, 1.13f, 1.15f), FLinearColor(0.66f, 1.14f, 1.14f),
		FLinearColor(0.67f, 1.13f, 1.09f), FLinearColor(0.72f, 1.11f, 1.03f), FLinearColor(0.81f, 1.07f, 0.96f),
		FLinearColor(0.93f, 1.03f, 0.90f), FLinearColor(1.11f, 1.00f, 0.85f), FLinearColor(1.30f, 0.98f, 0.82f),
		FLinearColor(1.34f, 0.98f, 0.83f), FLinearColor(1.23f, 0.99f, 0.87f), FLinearColor(1.09f, 0.99f, 0.98f),
		FLinearColor(1.01f, 0.99f, 1.05f), FLinearColor(1.00f, 1.00f, 1.00f),
	};

	// the mountains around the valley take the sun away before it reaches the flat horizon
	float SunOnGround(double Elevation)
	{
		return FMath::SmoothStep(0.3f, 1.8f, static_cast<float>(Elevation));
	}

	// 1 under a closed cover of clouds
	float Shut(const FHoamatWeatherLook& Look)
	{
		return Look.CloudCover * FMath::Clamp(1 - Look.Sunshine * 1.4f, 0.f, 1.f) * FMath::SmoothStep(500.f, 1000.f, Look.CloudBase);
	}

	FLinearColor DuskLightAt(float Elevation)
	{
		const float Row = FMath::Clamp((2.5f - Elevation) * 2, 0.f, static_cast<float>(UE_ARRAY_COUNT(DuskLight) - 1));
		const int32 At = FMath::Min(static_cast<int32>(Row), static_cast<int32>(UE_ARRAY_COUNT(DuskLight)) - 2);
		return FMath::Lerp(DuskLight[At], DuskLight[At + 1], Row - At);
	}

	template <typename AssetType>
	AssetType* Asset(const FString& Name)
	{
		AssetType* Found = LoadObject<AssetType>(nullptr, *(Folder + Name + TEXT(".") + Name));
		if (!Found)
		{
			UE_LOG(LogHoamatSky, Error, TEXT("%s%s is missing. Run tools/import-sky.ps1"), Folder, *Name);
		}
		return Found;
	}

	/** Density of the engine's height fog for a distance of sight in km. The engine uses powers of two and 0.1 per metre */
	float FogDensity(float SightKm)
	{
		return 3.912f / (SightKm * 1000) / (0.1f * UE_LN2);
	}

	float FogFalloff(float HalfHeight)
	{
		return FMath::Clamp(10 / HalfHeight, 0.001f, 2.f);
	}

	FVector Wrapped(const FVector& V, float Box)
	{
		return FVector(FMath::Fmod(V.X, Box), FMath::Fmod(V.Y, Box), FMath::Fmod(V.Z, Box));
	}
}

AHoamatSky::AHoamatSky()
{
	PrimaryActorTick.bCanEverTick = false;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	auto Light = [this](const TCHAR* Name, int32 Index)
	{
		UDirectionalLightComponent* Out = CreateDefaultSubobject<UDirectionalLightComponent>(Name);
		Out->SetupAttachment(RootComponent);
		Out->SetMobility(EComponentMobility::Movable);
		Out->bAtmosphereSunLight = true;
		Out->AtmosphereSunLightIndex = Index;
		Out->bPerPixelAtmosphereTransmittance = true;
		Out->ForwardShadingPriority = 1 - Index;
		Out->bCastCloudShadows = true;
		Out->CloudShadowStrength = 1;
		Out->CloudShadowOnSurfaceStrength = 1;
		Out->CloudShadowOnAtmosphereStrength = 0.6f;
		Out->CloudShadowExtent = 12;
		Out->VolumetricScatteringIntensity = 1;
		return Out;
	};
	Sun = Light(TEXT("Sun"), 0);
	Sun->LightSourceAngle = 0.533f;
	Sun->bCastShadowsOnAtmosphere = true;
	Moon = Light(TEXT("Moon"), 1);
	Moon->LightSourceAngle = 0.52f;

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(RootComponent);
	Atmosphere->HeightFogContribution = 1;
	Atmosphere->AerialPerspectiveStartDepth = 0.05f;

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(RootComponent);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->bLowerHemisphereIsBlack = false;
	SkyLight->CubemapResolution = 128;
	SkyLight->bCloudAmbientOcclusion = false;

	Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("Clouds"));
	Clouds->SetupAttachment(RootComponent);
	Clouds->TracingMaxDistance = 45;
	Clouds->TracingStartMaxDistance = 120;
	Clouds->ShadowTracingDistance = 4;
	Clouds->SkyLightCloudBottomOcclusion = 0.5f;
	Clouds->GroundAlbedo = FColor(70, 78, 55);

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(RootComponent);
	Fog->FogInscatteringLuminance = FLinearColor::Black;
	Fog->DirectionalInscatteringLuminance = FLinearColor::Black;
	Fog->VolumetricFogScatteringDistribution = 0.45f;

	Post = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Post"));
	Post->SetupAttachment(RootComponent);
	Post->bUnbound = true;
	Post->Priority = 10;

	auto Mesh = [this](const FString& Name)
	{
		UStaticMeshComponent* Out = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		Out->SetupAttachment(RootComponent);
		Out->SetMobility(EComponentMobility::Movable);
		Out->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Out->SetGenerateOverlapEvents(false);
		Out->SetCastShadow(false);
		Out->bAffectDynamicIndirectLighting = false;
		Out->bAffectDistanceFieldLighting = false;
		Out->bVisibleInRayTracing = false;
		Out->SetReceivesDecals(false);
		return Out;
	};
	Dome = Mesh(TEXT("Dome"));
	Mountains = Mesh(TEXT("Mountains"));
	Mountains->SetCastShadow(true);
	Mountains->bCastFarShadow = true;
	Mountains->bVisibleInRayTracing = true;
	for (int32 i = 0; i < UE_ARRAY_COUNT(RainBox); i++)
	{
		Drops.Add(Mesh(FString::Printf(TEXT("Drops%d"), i)));
		Flakes.Add(Mesh(FString::Printf(TEXT("Flakes%d"), i)));
	}
	Splashes = Mesh(TEXT("Splashes"));
	Bolt = Mesh(TEXT("Bolt"));

	FlashLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FlashLight"));
	FlashLight->SetupAttachment(RootComponent);
	FlashLight->SetMobility(EComponentMobility::Movable);
	FlashLight->SetCastShadows(false);
	FlashLight->SetVisibility(false);
	FlashLight->IntensityUnits = ELightUnits::Candelas;
	FlashLight->AttenuationRadius = 1500000;
	FlashLight->LightColor = FColor(205, 215, 255);
	FlashLight->bAffectGlobalIllumination = false;

	RoofCamera = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("RoofCamera"));
	RoofCamera->SetupAttachment(RootComponent);
	RoofCamera->ProjectionType = ECameraProjectionMode::Orthographic;
	RoofCamera->OrthoWidth = RoofWidth;
	RoofCamera->bAutoCalculateOrthoPlanes = false;
	RoofCamera->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
	RoofCamera->bCaptureEveryFrame = false;
	RoofCamera->bCaptureOnMovement = false;
	RoofCamera->SetRelativeRotation(FRotator(-90, 0, 0));
}

void AHoamatSky::BeginPlay()
{
	Super::BeginPlay();

	Parameters = Asset<UMaterialParameterCollection>(TEXT("MPC_Sky"));
	// belongs to the street lamps
	LampParameters = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Hoamat/World/Props/Materials/MPC_PropLights.MPC_PropLights"));

	if (UMaterialInterface* Material = Asset<UMaterialInterface>(TEXT("M_SkyClouds")))
	{
		Clouds->SetMaterial(Material);
	}
	auto Fill = [](UStaticMeshComponent* Component, UStaticMesh* Mesh, UMaterialInterface* Material)
	{
		if (Mesh && Material)
		{
			Component->SetStaticMesh(Mesh);
			Component->SetMaterial(0, Material);
		}
	};
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere"));
	Fill(Dome, Sphere, Asset<UMaterialInterface>(TEXT("M_SkyDome")));
	if (Sphere)
	{
		// 200 km, behind the last mountains
		Dome->SetWorldScale3D(FVector(20000000 / Sphere->GetBounds().BoxExtent.X));
	}
	Fill(Mountains, Asset<UStaticMesh>(TEXT("SM_SkyMountains")), Asset<UMaterialInterface>(TEXT("M_SkyMountains")));

	UStaticMesh* DropMesh = Asset<UStaticMesh>(TEXT("SM_SkyDrops"));
	UMaterialInterface* Rain = Asset<UMaterialInterface>(TEXT("M_SkyRain"));
	UMaterialInterface* Snow = Asset<UMaterialInterface>(TEXT("M_SkySnow"));
	for (int32 i = 0; i < Drops.Num(); i++)
	{
		Fill(Drops[i], DropMesh, Rain);
		Fill(Flakes[i], DropMesh, Snow);
		// read by the materials: side of the box, number of the layer
		Drops[i]->SetCustomPrimitiveDataVector2(0, FVector2D(RainBox[i], i));
		Flakes[i]->SetCustomPrimitiveDataVector2(0, FVector2D(SnowBox[i], i));
	}
	Fill(Splashes, DropMesh, Asset<UMaterialInterface>(TEXT("M_SkySplash")));
	Splashes->SetCustomPrimitiveDataVector2(0, FVector2D(SplashBox, 0));
	for (UStaticMeshComponent* Component : { Splashes.Get(), Bolt.Get() })
	{
		Component->SetVisibility(false);
	}
	for (int32 i = 0; i < 4; i++)
	{
		if (UStaticMesh* Mesh = Asset<UStaticMesh>(FString::Printf(TEXT("SM_SkyBolt%d"), i)))
		{
			BoltMeshes.Add(Mesh);
		}
	}
	if (BoltMeshes.Num())
	{
		Fill(Bolt, BoltMeshes[0], Asset<UMaterialInterface>(TEXT("M_SkyBolt")));
	}

	// an asset, because the surface material function samples it
	RoofPicture = Asset<UTextureRenderTarget2D>(TEXT("RT_SkyRoofs"));
	RoofCamera->TextureTarget = RoofPicture;
	RoofCamera->ShowFlags.SetAtmosphere(false);
	RoofCamera->ShowFlags.SetFog(false);
	RoofCamera->ShowFlags.SetVolumetricFog(false);
	RoofCamera->ShowFlags.SetCloud(false);
	RoofCamera->ShowFlags.SetLighting(false);
	RoofCamera->ShowFlags.SetDynamicShadows(false);
	RoofCamera->ShowFlags.SetGlobalIllumination(false);
	RoofCamera->ShowFlags.SetLumenGlobalIllumination(false);
	RoofCamera->ShowFlags.SetLumenReflections(false);
	RoofCamera->ShowFlags.SetPostProcessing(false);
	RoofCamera->ShowFlags.SetTranslucency(false);
	RoofCamera->ShowFlags.SetSkyLighting(false);
	RoofCamera->HideComponent(Dome);
	for (int32 i = 0; i < Drops.Num(); i++)
	{
		RoofCamera->HideComponent(Drops[i]);
		RoofCamera->HideComponent(Flakes[i]);
	}
	RoofCamera->HideComponent(Splashes);
	RoofCamera->HideComponent(Bolt);
}

void AHoamatSky::EndPlay(const EEndPlayReason::Type Reason)
{
	HurryLight(false);
	TakeOver(false);
	Super::EndPlay(Reason);
}

void AHoamatSky::TakeLevel(ULevel* InLevel)
{
	if (!InLevel)
	{
		return;
	}
	for (AActor* Actor : InLevel->Actors)
	{
		if (!Actor || Actor == this)
		{
			continue;
		}
		TInlineComponentArray<USceneComponent*> Found(Actor);
		for (USceneComponent* Component : Found)
		{
			const bool bSky = Component->IsA<UDirectionalLightComponent>() || Component->IsA<USkyLightComponent>() || Component->IsA<USkyAtmosphereComponent>()
				|| Component->IsA<UVolumetricCloudComponent>() || Component->IsA<UExponentialHeightFogComponent>();
			if (bSky && Component->IsVisible())
			{
				Component->SetVisibility(false);
				Taken.Add(Component);
			}
			else if (USpotLightComponent* Lamp = Actor->ActorHasTag(PropTag) ? Cast<USpotLightComponent>(Component) : nullptr)
			{
				DimLamp(*Lamp);
				// a level that was away comes back as it was, perhaps with its lamps off since the day
				Lamp->SetVisibility(bLampsShown);
			}
		}
	}
}

void AHoamatSky::TakeOver(bool bTake)
{
	if (bTake == bTaken)
	{
		return;
	}
	bTaken = bTake;
	if (bTake)
	{
		for (ULevel* Each : GetWorld()->GetLevels())
		{
			TakeLevel(Each);
		}
		LevelAdded = FWorldDelegates::LevelAddedToWorld.AddWeakLambda(this, [this](ULevel* InLevel, UWorld* InWorld)
		{
			if (InWorld == GetWorld())
			{
				TakeLevel(InLevel);
			}
		});
		return;
	}
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAdded);
	for (const TWeakObjectPtr<USceneComponent>& Component : Taken)
	{
		if (Component.IsValid())
		{
			Component->SetVisibility(true);
		}
	}
	Taken.Reset();
	ShowLamps(true);
}

void AHoamatSky::HurryLight(bool bWhole)
{
	if (bWhole != bWholeSky)
	{
		bWholeSky = bWhole;
		for (const TPair<const TCHAR*, int32>& Slow : { TPair<const TCHAR*, int32>(TEXT("r.SkyLight.RealTimeReflectionCapture.TimeSlice"), 0),
			TPair<const TCHAR*, int32>(TEXT("r.LumenScene.DirectLighting.UpdateFactor"), 1), TPair<const TCHAR*, int32>(TEXT("r.LumenScene.Radiosity.UpdateFactor"), 1),
			TPair<const TCHAR*, int32>(TEXT("r.LumenScene.SurfaceCache.CardCaptureFactor"), 1),
			TPair<const TCHAR*, int32>(TEXT("r.Lumen.RadianceCache.ForceFullUpdate"), 1) })
		{
			if (bWhole)
			{
				Engine(Slow.Key, Slow.Value);
			}
			else if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Slow.Key))
			{
				// back to what the quality settings say
				Variable->Unset(ECVF_SetByGameSetting);
			}
		}
	}
}

void AHoamatSky::Engine(const TCHAR* Name, int32 Value)
{
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
	{
		Variable->Set(Value, ECVF_SetByGameSetting);
	}
}

void AHoamatSky::DimLamp(USpotLightComponent& Lamp)
{
	static const FName Dimmed(TEXT("HoamatDimmed"));
	if (!Lamp.ComponentHasTag(Dimmed))
	{
		Lamp.ComponentTags.Add(Dimmed);
		Lamp.SetIntensity(Lamp.Intensity * LampShare);
	}
}

void AHoamatSky::ShowLamps(bool bShow)
{
	if (bShow == bLampsShown)
	{
		return;
	}
	bLampsShown = bShow;
	for (ULevel* Each : GetWorld()->GetLevels())
	{
		for (AActor* Actor : Each ? Each->Actors : TArray<TObjectPtr<AActor>>())
		{
			if (Actor && Actor->ActorHasTag(PropTag))
			{
				TInlineComponentArray<USpotLightComponent*> Lamps(Actor);
				for (USpotLightComponent* Lamp : Lamps)
				{
					Lamp->SetVisibility(bShow);
					DimLamp(*Lamp);
				}
			}
		}
	}
}

void AHoamatSky::SetQuality(const FHoamatSkyQuality& InLevel)
{
	Level = InLevel;
	for (const TPair<FString, FString>& Setting : Level.Console)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(*Setting.Key))
		{
			// stronger than the scalability groups, which set some of the same values
			Variable->Set(*Setting.Value, ECVF_SetByGameSetting);
		}
		else
		{
			UE_LOG(LogHoamatSky, Warning, TEXT("quality.json: no console variable %s"), *Setting.Key);
		}
	}
	const FString* Mode = Level.Console.Find(TEXT("r.VolumetricRenderTarget.Mode"));
	UsualCloudMode = Mode ? FCString::Atoi(**Mode) : 0;
	CloudMode = -1;
	Clouds->SetViewSampleCountScale(Level.CloudSamples);
	Clouds->SetShadowViewSampleCountScale(Level.CloudShadowSamples);
	Clouds->SetReflectionViewSampleCountScale(Level.CloudReflectionSamples);
	Clouds->SetShadowReflectionViewSampleCountScale(Level.CloudReflectionSamples);
	for (UDirectionalLightComponent* Light : { Sun.Get(), Moon.Get() })
	{
		Light->CloudShadowMapResolutionScale = Level.CloudShadowMap;
		Light->MarkRenderStateDirty();
	}
	Fog->SetVolumetricFog(Level.bVolumetricFog);
	Fog->SetVolumetricFogDistance(Level.FogReach * 100);

	FPostProcessSettings& Settings = Post->Settings;
	// the valley sides light each other from far away
	Settings.bOverride_LumenMaxTraceDistance = true;
	Settings.LumenMaxTraceDistance = 200000;
	Settings.bOverride_LumenSceneViewDistance = true;
	Settings.LumenSceneViewDistance = 30000;
	Settings.bOverride_LumenSkylightLeaking = true;
	Settings.LumenSkylightLeaking = 0;
}

void AHoamatSky::Show(const FHoamatSkyFrame& Frame)
{
	const float Seconds = Frame.RealSeconds;
	if (Seconds > 0)
	{
		const FVector Speed = (Frame.Camera - LastCamera) / Seconds;
		// a cut of the camera is not a movement
		CameraSpeed = Frame.bJump || Speed.SizeSquared() > FMath::Square(15000.0) ? FVector::ZeroVector : FMath::Lerp(CameraSpeed, Speed, FMath::Min(1.f, Seconds * 12));
	}
	LastCamera = Frame.Camera;
	WeatherClock += Seconds;
	CloudDrift += FVector2D(Frame.WindAloft) * 0.001 * Seconds * Frame.Light->CloudHurry * HoamatCloudPace(Frame.TimeScale);

	ShowLights(Frame);
	ShowAir(Frame);
	ShowRain(Frame);
	ShowFlash(Frame);
	SendParameters(Frame);
}

void AHoamatSky::ShowLights(const FHoamatSkyFrame& Frame)
{
	const FHoamatSkyBody& SunBody = Frame.Bodies->Sun;
	const FHoamatSkyBody& MoonBody = Frame.Bodies->Moon;
	const FHoamatSkyLight& Set = *Frame.Light;

	// after astronomical twilight the sun gives nothing any more
	const bool bSunUp = SunBody.Elevation > -19;
	const bool bNight = SunBody.Elevation < -6;
	Sun->SetVisibility(bSunUp);
	Sun->SetWorldRotation((-SunBody.Direction).Rotation());
	Sun->SetIntensity(Set.SunLux / FMath::Square(SunBody.Distance));
	// a closed cover hides the low sun; in the engine its red light goes through the clouds and paints the ground
	const float LowSun = FMath::SmoothStep(-2.5f, -0.5f, static_cast<float>(SunBody.Elevation)) * (1 - FMath::SmoothStep(1.f, 11.f, static_cast<float>(SunBody.Elevation)));
	Sun->SetLightColor(Set.SunColour * FMath::Lerp(FLinearColor::White, FLinearColor(0.38f, 1.f, 2.1f), LowSun * Shut(*Frame.Look))
		// a thunder cloud is grey and not brown where it lets light through
		* FMath::Lerp(FLinearColor::White, FLinearColor(0.86f, 0.97f, 1.24f), Gloom(Frame) / FMath::Max(0.01f, Set.StormDark)));
	Sun->SetCastShadows(SunBody.Elevation > -1.5);
	// the setting sun leaves the ground softly; in the air it stays, there it makes the twilight
	const float Sets = SunOnGround(SunBody.Elevation);
	Sun->SetDiffuseScale(Sets);
	Sun->SetSpecularScale(Sets);
	// below the horizon it lights only the air and the clouds, otherwise it shines through the ground from below
	const bool bOnGround = SunBody.Elevation > -1.5;
	if (bOnGround != static_cast<bool>(Sun->LightingChannels.bChannel0))
	{
		Sun->SetLightingChannels(bOnGround, false, false);
		Sun->SetAffectGlobalIllumination(bOnGround);
	}

	MoonShare = 0;
	const double Phase = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(2 * Frame.Bodies->MoonLit - 1, -1.0, 1.0)));
	const double MoonLux = Set.MoonLux * Set.MoonBoost * FMath::Pow(10, -0.4 * (0.026 * Phase + 4e-9 * FMath::Pow(Phase, 4))) * FMath::Square(384400 / MoonBody.Distance);
	Moon->SetVisibility(SunBody.Elevation < 0 && MoonBody.Elevation > -3);
	Moon->SetWorldRotation((-MoonBody.Direction).Rotation());
	Moon->SetIntensity(MoonLux);
	MoonShare = FMath::Clamp(static_cast<float>(MoonLux / FMath::Max(0.01f, Set.MoonLux * Set.MoonBoost)) * 1.5f, 0.f, 1.f) * FMath::Clamp(static_cast<float>(MoonBody.Elevation) / 10, 0.f, 1.f) * Frame.Look->Sunshine;
	Moon->SetLightColor(Set.MoonColour);
	Moon->SetCastShadows(bNight && MoonBody.Elevation > -1);

	// a grey card on the ground reflects 18 percent; EV100 0 is 0.125 cd/m2
	const float Expected = FMath::Log2(FMath::Max(1e-5f, Frame.Lux) * 0.18f / UE_PI / 0.125f);
	const float Dark = FMath::Clamp(static_cast<float>(-SunBody.Elevation) / 10, 0.f, 1.f);
	FPostProcessSettings& Settings = Post->Settings;
	Settings.bOverride_AutoExposureMethod = true;
	Settings.AutoExposureMethod = AEM_Histogram;
	Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Settings.AutoExposureApplyPhysicalCameraExposure = false;
	Settings.bOverride_AutoExposureMinBrightness = true;
	// with lamps on, the lit part of the picture counts and not the black of the night around it
	Settings.bOverride_AutoExposureLowPercent = Settings.bOverride_AutoExposureHighPercent = true;
	Settings.AutoExposureLowPercent = FMath::Lerp(40.f, 60.f, Frame.LampGlow);
	Settings.AutoExposureHighPercent = FMath::Lerp(92.f, 97.f, Frame.LampGlow);
	Settings.AutoExposureMinBrightness = FMath::Max(Set.ExposureDarkest, Expected - Set.ExposureBelow);
	// a room has its own light: dim by day, lamps in the evening
	Settings.AutoExposureMinBrightness = FMath::Lerp(Settings.AutoExposureMinBrightness, FMath::Min(Settings.AutoExposureMinBrightness, Set.ExposureRoom), Frame.Indoors);
	Settings.bOverride_AutoExposureMaxBrightness = true;
	Settings.AutoExposureMaxBrightness = FMath::Max(Set.ExposureDarkest + FMath::Lerp(0.5f, 7.5f, FMath::Max(Frame.LampGlow, 1 - Dark)), Expected + Set.ExposureAbove);
	Settings.AutoExposureMaxBrightness = FMath::Lerp(Settings.AutoExposureMaxBrightness, FMath::Max(Settings.AutoExposureMaxBrightness, Set.ExposureRoom + 4), Frame.Indoors);
	Settings.bOverride_AutoExposureBias = true;
	const float White = FMath::Clamp(Frame.Ground->At(Frame.Ground->SnowDepth, Frame.Camera.Z / 100) / 5, 0.f, 1.f);
	Settings.AutoExposureBias = FMath::Lerp(Set.DayBias + Set.SnowBias * White - Gloom(Frame), Set.NightBias - Set.MoonDim * MoonShare, Dark);
	Settings.bOverride_AutoExposureSpeedUp = Settings.bOverride_AutoExposureSpeedDown = true;
	// from day into night are 12 stops: after a jump the eye must be there at once, not seconds later
	const float Before = JumpAge;
	JumpAge = Frame.bJump ? 0 : JumpAge + Frame.RealSeconds;
	// Lumen would show the light of the old hour for seconds, far fields longest. It empties its stores by itself only when the
	// colour of a light changes, but the sun stays the same and goes on lighting the air. Once at the jump, once when the sky is captured anew.
	if (Frame.bJump || (Before < 0.5f && JumpAge >= 0.5f))
	{
		Engine(TEXT("r.LumenScene.SurfaceCache.Reset"), 1);
		Engine(TEXT("r.Lumen.WorldCache.Reset"), 1);
		if (const APlayerController* Player = GetWorld()->GetFirstPlayerController(); Player && Player->PlayerCameraManager)
		{
			Player->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
	// the engine spreads the light of the sky and of far ground over many frames, after a jump it has to come at once
	HurryLight(JumpAge < 1);
	Settings.AutoExposureSpeedUp = Settings.AutoExposureSpeedDown = JumpAge < 1 ? 100 : FMath::Lerp(2.f, 3.f, Frame.Indoors);
	Settings.bOverride_LocalExposureHighlightContrastScale = true;
	Settings.LocalExposureHighlightContrastScale = Set.LocalHighlights;
	Settings.bOverride_LocalExposureShadowContrastScale = true;
	Settings.LocalExposureShadowContrastScale = FMath::Lerp(Set.LocalShadows, 0.6f, Dark);
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = Set.Bloom;
}

float AHoamatSky::Gloom(const FHoamatSkyFrame& Frame)
{
	const FHoamatWeatherLook& Look = *Frame.Look;
	return Frame.Light->StormDark * FMath::Clamp(Look.CloudThickness / 6500, 0.f, 1.f) * Look.CloudCover * FMath::Clamp(1 - Look.Sunshine * 1.4f, 0.f, 1.f);
}

void AHoamatSky::ShowAir(const FHoamatSkyFrame& Frame)
{
	const FHoamatWeatherLook& Look = *Frame.Look;
	Atmosphere->SetMieScatteringScale(Frame.Light->Mie * Look.Dust);
	Atmosphere->SetMieAbsorptionScale(Frame.Light->Mie * 0.11f * Look.Dust);

	// under a closed sky the light has gone through the clouds many times and is grey; the engine only knows the blue of a clear sky.
	// Low fog is closed only from below, so there the sky stays as it is.
	const float Closed = Shut(Look);
	const float Below = static_cast<float>(-Frame.Bodies->Sun.Elevation);
	const FLinearColor Dusk = FMath::Lerp(FLinearColor::White, Frame.Light->Twilight, FMath::SmoothStep(1.f, 5.f, Below) * (1 - FMath::SmoothStep(9.f, 14.f, Below)));
	const FLinearColor Low = DuskLightAt(-Below);
	// a thunder cloud lets less of its own grey through, so more of the blue between the clouds is left than in rain
	const FLinearColor StormSky(1.10f, 0.98f, 0.79f);
	Atmosphere->SetSkyAndAerialPerspectiveLuminanceFactor(FMath::Lerp(Dusk, Frame.Light->ClosedSky * Low * Dusk, Closed) * FMath::Lerp(FLinearColor::White, StormSky, Gloom(Frame) / FMath::Max(0.01f, Frame.Light->StormDark)) * (1 - Gloom(Frame)));
	// no sun comes through closed clouds, so it must not light the haze under them either
	// and the engine knows no shadow of the earth: after sunset the haze in the valley would still glow red. The share of the sky stays.
	const float SunInHaze = FMath::Lerp(0.15f, 1.f, FMath::Max(SunOnGround(-Below), FMath::SmoothStep(4.f, 7.f, Below)));
	Atmosphere->SetHeightFogContribution(FMath::Lerp(1.f, 0.55f, Closed) * SunInHaze);
	Fog->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor::White / SunInHaze);
	// the same for the air itself in front of the mountains
	Atmosphere->SetAerialPespectiveViewDistanceScale(FMath::Lerp(0.2f, 1.f, SunInHaze));
	SkyLight->SetLightColor(FMath::Lerp(Low, Frame.Light->ClosedLight, Closed));
	Sun->SetVolumetricScatteringIntensity(FMath::Lerp(1.f, 0.2f, Closed) * SunInHaze);
	const int32 Mode = Look.CloudBase < 2300 && Look.CloudCover > 0.01f ? Level.LowCloudMode : UsualCloudMode;
	if (Mode != CloudMode)
	{
		CloudMode = Mode;
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.Mode")))
		{
			Variable->Set(Mode, ECVF_SetByGameSetting);
		}
	}

	Clouds->SetVisibility(Look.CloudCover > 0.01f);
	Clouds->SetLayerBottomAltitude(Look.CloudBase / 1000);
	Clouds->SetLayerHeight(FMath::Max(0.1f, Look.CloudThickness / 1000));

	// both layers start at the valley floor
	Fog->SetWorldLocation(FVector(Frame.Camera.X, Frame.Camera.Y, 23000));
	Fog->SetFogDensity(FogDensity(Look.HazeSight));
	Fog->SetFogHeightFalloff(FogFalloff(Look.HazeHalfHeight));
	FExponentialHeightFogData Layer;
	// rain and falling snow take the sight as well: about 4 km in 5 mm per hour, snow four times less
	const float Falling = Look.Precipitation > 0.05f ? 11 * FMath::Pow(Look.Precipitation, -0.63f) * FMath::Lerp(1.f, 0.22f, Frame.SnowShare) : 1000;
	Layer.FogDensity = Look.FogSight < 200 ? FogDensity(Look.FogSight) : 0;
	Layer.FogHeightFalloff = FogFalloff(Look.FogHalfHeight);
	Layer.FogHeightOffset = 0;
	Fog->SetSecondFogData(Layer);
	Fog->SetFogDensity(FogDensity(Look.HazeSight) + FogDensity(Falling));
	Fog->SetVolumetricFogAlbedo(Look.FogSight < 5 ? FColor(250, 250, 250) : FColor(235, 238, 242));
}

int32 AHoamatSky::CountRainLayers() const
{
	int32 Count = 0;
	for (const auto& Layer : Drops)
	{
		Count += Layer->IsVisible();
	}
	return Count;
}

void AHoamatSky::ShowRain(const FHoamatSkyFrame& Frame)
{
	const float Rain = Frame.Look->Precipitation * (1 - Frame.SnowShare);
	const float Snow = Frame.Look->Precipitation * Frame.SnowShare;
	const float Seconds = Frame.RealSeconds;
	RainFall += (Frame.Wind * 100 - FVector(0, 0, RainSpeed)) * Seconds;
	SnowFall += (Frame.Wind * 60 - FVector(0, 0, SnowSpeed)) * Seconds;

	for (int32 i = 0; i < Drops.Num(); i++)
	{
		const bool bLayer = i < Level.DropLayers;
		Drops[i]->SetVisibility(bLayer && Rain > 0.02f);
		Flakes[i]->SetVisibility(bLayer && Snow > 0.02f);
		// the material puts every drop in its place around the camera; the mesh only has to be in view
		Drops[i]->SetWorldLocation(Frame.Camera);
		Flakes[i]->SetWorldLocation(Frame.Camera);
	}
	Splashes->SetVisibility(Level.bSplashes && Rain > 0.1f);
	Splashes->SetWorldLocation(Frame.Camera);
	ShowRoofs(Frame, Rain > 0.02f || Snow > 0.02f || Frame.Ground->At(Frame.Ground->Film, Frame.Camera.Z / 100) > 0.02f);
}

void AHoamatSky::ShowRoofs(const FHoamatSkyFrame& Frame, bool bNeeded)
{
	RoofAge += Frame.RealSeconds;
	if (!bNeeded || !RoofPicture)
	{
		return;
	}
	const float Moved = FVector::Dist2D(Frame.Camera, RoofAt);
	// the picture reaches 38 m, so a few metres of lag do not matter; cars and doors move, so look again now and then
	const bool bDue = Moved > 400 || FMath::Abs(Frame.Camera.Z - RoofAt.Z) > 1000 || RoofAge > 1;
	if (!Frame.bJump && (!bDue || RoofAge < 1 / FMath::Max(0.1f, Level.RoofRate)))
	{
		return;
	}
	RoofAge = 0;
	// whole pixels, or edges would crawl; X and Y of the picture are world Y and minus X
	const double Pixel = RoofWidth / RoofPixels;
	RoofAt = FVector(FMath::GridSnap(Frame.Camera.X, Pixel), FMath::GridSnap(Frame.Camera.Y, Pixel), Frame.Camera.Z);
	RoofCamera->SetWorldLocationAndRotation(RoofAt + FVector(0, 0, RoofCameraHeight), FRotator(-90, 0, 0));
	RoofCamera->CaptureSceneDeferred();
}

bool AHoamatSky::ReadRoof(const FVector& Location, float& Height) const
{
	FTextureRenderTargetResource* Resource = RoofPicture ? RoofPicture->GameThread_GetRenderTargetResource() : nullptr;
	TArray<FLinearColor> Pixels;
	if (!Resource || !Resource->ReadLinearColorPixels(Pixels, FReadSurfaceDataFlags(RCM_MinMax)))
	{
		return false;
	}
	const int32 X = FMath::FloorToInt32(((Location.Y - RoofAt.Y) / RoofWidth + 0.5) * RoofPixels);
	const int32 Y = FMath::FloorToInt32((0.5 - (Location.X - RoofAt.X) / RoofWidth) * RoofPixels);
	if (X < 0 || Y < 0 || X >= RoofPixels || Y >= RoofPixels)
	{
		return false;
	}
	Height = RoofAt.Z + RoofCameraHeight - Pixels[Y * RoofPixels + X].R;
	return true;
}

void AHoamatSky::Flash(const FVector& Ground, float Strength)
{
	FlashTime = 0;
	FlashStrength = Strength;
	FlashAt = Ground;
	if (BoltMeshes.Num())
	{
		Bolt->SetStaticMesh(BoltMeshes[FMath::RandHelper(BoltMeshes.Num())]);
	}
}

void AHoamatSky::ShowFlash(const FHoamatSkyFrame& Frame)
{
	FlashTime += Frame.RealSeconds;
	// a stroke has two to four pulses within a third of a second
	float Glow = 0;
	for (const FVector2f Pulse : { FVector2f(0, 1), FVector2f(0.07f, 0.55f), FVector2f(0.19f, 0.8f), FVector2f(0.3f, 0.3f) })
	{
		if (FlashTime >= Pulse.X)
		{
			Glow = FMath::Max(Glow, Pulse.Y * FMath::Exp(-(FlashTime - Pulse.X) * 22));
		}
	}
	Glow = Glow < 0.01f ? 0 : Glow * FlashStrength;
	const double Base = FMath::Max(Frame.Look->CloudBase * 100.0, FlashAt.Z + 30000);
	FlashLight->SetVisibility(Glow > 0);
	Bolt->SetVisibility(Glow > 0 && BoltMeshes.Num() > 0);
	if (Glow > 0)
	{
		FlashLight->SetWorldLocation(FVector(FlashAt.X, FlashAt.Y, (Base + FlashAt.Z) / 2));
		// about 1000 lux at 1 km
		FlashLight->SetIntensity(1e9f * Glow);
		Bolt->SetWorldLocation(FlashAt);
		Bolt->SetWorldRotation(FRotator(0, (Frame.Camera - FlashAt).Rotation().Yaw, 0));
		// the mesh is 1000 m high and faces +X
		const double Height = (Base - FlashAt.Z) / 100000;
		Bolt->SetWorldScale3D(FVector(Height));
	}
	if (UMaterialParameterCollectionInstance* Out = Parameters ? GetWorld()->GetParameterCollectionInstance(Parameters) : nullptr)
	{
		Out->SetVectorParameterValue(TEXT("Flash"), FLinearColor(FlashAt.X / 100000, FlashAt.Y / 100000, Base / 100000, Glow));
	}
}

void AHoamatSky::SendParameters(const FHoamatSkyFrame& Frame)
{
	UWorld* World = GetWorld();
	if (UMaterialParameterCollectionInstance* Lamps = LampParameters ? World->GetParameterCollectionInstance(LampParameters) : nullptr)
	{
		Lamps->SetScalarParameterValue(TEXT("Night"), Frame.LampGlow);
	}
	UMaterialParameterCollectionInstance* Out = Parameters ? World->GetParameterCollectionInstance(Parameters) : nullptr;
	if (!Out)
	{
		return;
	}
	auto Send = [Out](const TCHAR* Name, double X, double Y, double Z, double W)
	{
		Out->SetVectorParameterValue(Name, FLinearColor(X, Y, Z, W));
	};
	const FHoamatWeatherLook& Look = *Frame.Look;
	const FHoamatSkyGround& Ground = *Frame.Ground;
	const FHoamatSkyBodies& Bodies = *Frame.Bodies;
	auto SendBands = [&Send](const TCHAR* Low, const TCHAR* High, const float (&V)[FHoamatSkyGround::Bands])
	{
		Send(Low, V[0], V[1], V[2], V[3]);
		Send(High, V[4], V[5], V[6], V[7]);
	};
	SendBands(TEXT("SnowLow"), TEXT("SnowHigh"), Ground.SnowDepth);
	SendBands(TEXT("FilmLow"), TEXT("FilmHigh"), Ground.Film);
	SendBands(TEXT("PoolLow"), TEXT("PoolHigh"), Ground.Pool);

	const float Rain = Look.Precipitation * (1 - Frame.SnowShare);
	const float Snow = Look.Precipitation * Frame.SnowShare;
	Send(TEXT("Wind"), Frame.Wind.X, Frame.Wind.Y, Frame.Wind.Z, FMath::Fmod(WeatherClock, 3600.0));
	Send(TEXT("Falling"), Rain, Snow, Frame.Temperature, Frame.YearTime);
	Send(TEXT("Sun"), Bodies.Sun.Direction.X, Bodies.Sun.Direction.Y, Bodies.Sun.Direction.Z, Frame.LampGlow);
	Send(TEXT("Moon"), Bodies.Moon.Direction.X, Bodies.Moon.Direction.Y, Bodies.Moon.Direction.Z, Bodies.MoonLit);
	for (int32 i = 0; i < 3; i++)
	{
		static const TCHAR* Names[] = { TEXT("StarX"), TEXT("StarY"), TEXT("StarZ") };
		Send(Names[i], Bodies.StarRows[i].X, Bodies.StarRows[i].Y, Bodies.StarRows[i].Z, 0);
	}
	// stars appear between the ends of civil and nautical twilight
	const float Stars = FMath::Clamp((-6 - Bodies.Sun.Elevation) / 6, 0.0, 1.0);
	Send(TEXT("Night"), Frame.Light->NightGlow.R, Frame.Light->NightGlow.G, Frame.Light->NightGlow.B, Stars * Frame.Light->StarBoost);
	Send(TEXT("Clouds"), Look.CloudCover, Look.CloudDensity, Look.CloudHeap, Look.CloudOnRidges);
	Send(TEXT("CloudsAt"), CloudDrift.X, CloudDrift.Y, Look.HighClouds, Look.Precipitation);

	// smallest lengths that every box fits into, so that nothing jumps when they wrap
	const FVector RainAt = Wrapped(RainFall, 330000), SnowAt = Wrapped(SnowFall, 42000);
	Send(TEXT("RainFall"), RainAt.X, RainAt.Y, RainAt.Z, 0);
	Send(TEXT("SnowFall"), SnowAt.X, SnowAt.Y, SnowAt.Z, 0);
	const FVector Streak = Frame.Wind * 100 - FVector(0, 0, RainSpeed) - CameraSpeed;
	Send(TEXT("Streak"), Streak.X, Streak.Y, Streak.Z, 0);
	Send(TEXT("Camera"), Frame.Camera.X, Frame.Camera.Y, Frame.Camera.Z, 0);
	Send(TEXT("Roofs"), RoofAt.X, RoofAt.Y, RoofAt.Z + RoofCameraHeight, RoofPicture && RoofAge < 1000 ? RoofWidth : 0);
}
