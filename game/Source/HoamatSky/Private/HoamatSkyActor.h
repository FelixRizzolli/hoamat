#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatAstronomy.h"
#include "HoamatSkyData.h"
#include "HoamatSkyTypes.h"
#include "HoamatSkyActor.generated.h"

class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UPointLightComponent;
class UPostProcessComponent;
class USceneCaptureComponent2D;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
class UVolumetricCloudComponent;

/** What the sky actor shows in one frame */
struct FHoamatSkyFrame
{
	const FHoamatSkyBodies* Bodies = nullptr;
	const FHoamatWeatherLook* Look = nullptr;
	const FHoamatSkyGround* Ground = nullptr;
	const FHoamatSkyLight* Light = nullptr;
	FVector Camera = FVector::ZeroVector;
	float Lux = 0;
	/** Of the air at the camera, and the share of snow in what falls there */
	float Temperature = 10;
	float SnowShare = 0;
	/** m/s, with gusts, at the camera and at the height of the clouds */
	FVector Wind = FVector::ZeroVector;
	FVector WindAloft = FVector::ZeroVector;
	float LampGlow = 0;
	/** 1 with the camera in a room */
	float Indoors = 0;
	/** 0 to 1 through the year */
	float YearTime = 0;
	float RealSeconds = 0;
	/** How fast time runs, for the drift of the clouds */
	float TimeScale = 0;
	/** A jump in time or place: nothing may trail behind */
	bool bJump = false;
};

/** Holds the lights, atmosphere, clouds, fog, rain and snow. Made and moved by UHoamatSkySubsystem. */
UCLASS(NotPlaceable, Transient)
class AHoamatSky : public AActor
{
	GENERATED_BODY()

public:
	AHoamatSky();

	void Show(const FHoamatSkyFrame& Frame);
	void SetQuality(const FHoamatSkyQuality& Level);
	int32 CountRainLayers() const;
	void Flash(const FVector& Ground, float Strength);

	/** Switches the map's own sky lights off, or on again */
	void TakeOver(bool bTake);
	/** Lamps cost light time by day although they are dark */
	void ShowLamps(bool bShow);
	/** Share of their own light that street lamps give, so that they and the moon fit into one picture */
	float LampShare = 1;
	float JumpAge = 0;
	float MoonShare = 0;
	bool bWholeSky = false;

	/** Height of the roof picture at a point in cm, for tests */
	bool ReadRoof(const FVector& Location, float& Height) const;
	/** Seconds that passed, way of the clouds in m and way of the rain in m, for tests */
	FVector GetMoves() const { return FVector(WeatherClock, CloudDrift.Size() * 1000, RainFall.Size() / 100); }

	UPROPERTY()
	TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY()
	TObjectPtr<UDirectionalLightComponent> Moon;
	UPROPERTY()
	TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY()
	TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY()
	TObjectPtr<UVolumetricCloudComponent> Clouds;
	UPROPERTY()
	TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY()
	TObjectPtr<UPostProcessComponent> Post;
	/** Sun disk, moon, stars and high clouds */
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Dome;
	/** Mountains outside the map */
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Mountains;
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> RoofCamera;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Drops;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Flakes;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Splashes;
	UPROPERTY()
	TObjectPtr<UPointLightComponent> FlashLight;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Bolt;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Parameters;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> LampParameters;
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> RoofPicture;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> BoltMeshes;

	TArray<TWeakObjectPtr<USceneComponent>> Taken;
	FDelegateHandle LevelAdded;
	bool bTaken = false;
	bool bLampsShown = true;

	FHoamatSkyQuality Level;
	/** km */
	FVector2D CloudDrift = FVector2D::ZeroVector;
	/** Way that the drops have fallen, cm */
	FVector RainFall = FVector::ZeroVector;
	FVector SnowFall = FVector::ZeroVector;
	FVector LastCamera = FVector::ZeroVector;
	FVector CameraSpeed = FVector::ZeroVector;
	double WeatherClock = 0;
	int32 UsualCloudMode = 0;
	int32 CloudMode = -1;

	FVector RoofAt = FVector(1e12);
	float RoofAge = 1000;

	float FlashTime = 100;
	float FlashStrength = 0;
	FVector FlashAt = FVector::ZeroVector;

	void ShowLights(const FHoamatSkyFrame& Frame);
	void HurryLight(bool bWhole);
	static void Engine(const TCHAR* Name, int32 Value);
	void DimLamp(class USpotLightComponent& Lamp);
	void ShowAir(const FHoamatSkyFrame& Frame);
	/** How much light the clouds take away, 0 to StormDark */
	static float Gloom(const FHoamatSkyFrame& Frame);
	void ShowRain(const FHoamatSkyFrame& Frame);
	void ShowFlash(const FHoamatSkyFrame& Frame);
	void ShowRoofs(const FHoamatSkyFrame& Frame, bool bNeeded);
	void SendParameters(const FHoamatSkyFrame& Frame);
	void TakeLevel(ULevel* InLevel);
};
