#include "HoamatCreatorStudio.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "HoamatCharacterData.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	double Number(const FJsonObject& Object, const TCHAR* Name, double Default)
	{
		double Value = Default;
		Object.TryGetNumberField(Name, Value);
		return Value;
	}

	FVector Vector(const FJsonObject& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!Object.TryGetArrayField(Name, List) || List->Num() < 3)
		{
			return FVector::ZeroVector;
		}
		return FVector((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), (*List)[2]->AsNumber());
	}
}

AHoamatCreatorStudio::AHoamatCreatorStudio()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

const FJsonObject& AHoamatCreatorStudio::Settings()
{
	static const TSharedRef<FJsonObject> Read = []
	{
		FString Text;
		const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Studio/studio.json");
		TSharedPtr<FJsonObject> Object;
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object) || !Object)
		{
			UE_LOG(LogTemp, Error, TEXT("Cannot read %s"), *File);
			Object = MakeShared<FJsonObject>();
		}
		return Object.ToSharedRef();
	}();
	return *Read;
}

void AHoamatCreatorStudio::BeginPlay()
{
	Super::BeginPlay();
	// the pictures behind the windows, the sky and the lamp get their brightness from the preset
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const bool bView = It->ActorHasTag(TEXT("StudioView"));
		if (!bView && !It->ActorHasTag(TEXT("StudioLamp")))
		{
			continue;
		}
		if (UStaticMeshComponent* Mesh = It->FindComponentByClass<UStaticMeshComponent>())
		{
			(bView ? Views : Glows).Add(Mesh->CreateDynamicMaterialInstance(0));
		}
	}
	SetLight(Light.IsNone() ? FName(TEXT("soft")) : Light);
}

TArray<FName> AHoamatCreatorStudio::GetLights() const
{
	TArray<FName> Names;
	const TSharedPtr<FJsonObject>* Presets = nullptr;
	if (Settings().TryGetObjectField(TEXT("lights"), Presets))
	{
		for (const auto& Preset : (*Presets)->Values)
		{
			Names.Add(FName(*Preset.Key));
		}
	}
	return Names;
}

void AHoamatCreatorStudio::SetLight(FName Name)
{
	const TSharedPtr<FJsonObject>* Presets = nullptr;
	const TSharedPtr<FJsonObject>* Found = nullptr;
	if (!Settings().TryGetObjectField(TEXT("lights"), Presets) || !(*Presets)->TryGetObjectField(Name.ToString(), Found))
	{
		UE_LOG(LogTemp, Warning, TEXT("No light preset %s"), *Name.ToString());
		return;
	}
	const FJsonObject& Preset = **Found;
	Light = Name;
	Exposure = Number(Preset, TEXT("exposure"), 2.4);
	White = Number(Preset, TEXT("white"), 6500);
	EyeLight = Number(Preset, TEXT("eyeLight"), 0);

	const FString Surroundings = Preset.GetStringField(TEXT("surroundings"));
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		for (const TCHAR* Kind : { TEXT("Room"), TEXT("Outdoor"), TEXT("Grey") })
		{
			if (It->ActorHasTag(FName(*FString::Printf(TEXT("Studio%s"), Kind))))
			{
				It->SetActorHiddenInGame(Surroundings != Kind);
			}
		}
	}
	bool bNight = false;
	Preset.TryGetBoolField(TEXT("night"), bNight);
	for (UMaterialInstanceDynamic* Material : Views)
	{
		Material->SetScalarParameterValue(TEXT("Brightness"), Number(Preset, TEXT("view"), 1));
		if (UTexture* Picture = bNight ? Night : Day)
		{
			Material->SetTextureParameterValue(TEXT("Picture"), Picture);
		}
	}
	for (UMaterialInstanceDynamic* Material : Glows)
	{
		Material->SetScalarParameterValue(TEXT("Glow"), Number(Preset, TEXT("lamp"), 0));
	}

	for (ULightComponent* Old : Lights)
	{
		Old->DestroyComponent();
	}
	Lights.Reset();
	for (const TSharedPtr<FJsonValue>& Value : Preset.GetArrayField(TEXT("lamps")))
	{
		const FJsonObject& Wanted = *Value->AsObject();
		const FString Type = Wanted.GetStringField(TEXT("type"));
		const FVector At = Vector(Wanted, TEXT("at"));
		const FVector Aim = Vector(Wanted, TEXT("aim"));
		const float Intensity = Number(Wanted, TEXT("intensity"), 1);
		ULightComponent* Component = nullptr;
		if (Type == TEXT("sun"))
		{
			UDirectionalLightComponent* Sun = NewObject<UDirectionalLightComponent>(this);
			Sun->LightSourceAngle = Number(Wanted, TEXT("angle"), 2);
			Sun->DynamicShadowDistanceMovableLight = 3000;
			Component = Sun;
		}
		else
		{
			ULocalLightComponent* Local = nullptr;
			if (Type == TEXT("rect"))
			{
				URectLightComponent* Rect = NewObject<URectLightComponent>(this);
				const FVector Size = Vector(Wanted, TEXT("size"));
				Rect->SourceWidth = Size.X;
				Rect->SourceHeight = Size.Y;
				Local = Rect;
			}
			else
			{
				UPointLightComponent* Point = NewObject<UPointLightComponent>(this);
				Point->SourceRadius = Number(Wanted, TEXT("radius"), 4);
				Local = Point;
			}
			Local->IntensityUnits = ELightUnits::Candelas;
			Local->AttenuationRadius = Number(Wanted, TEXT("reach"), 1200);
			Component = Local;
		}
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(RootComponent);
		Component->SetWorldLocationAndRotation(At, (Aim - At).Rotation());
		Component->Intensity = Intensity;
		Component->bUseTemperature = true;
		Component->Temperature = Number(Wanted, TEXT("kelvin"), 6500);
		bool bShadows = false;
		Wanted.TryGetBoolField(TEXT("shadows"), bShadows);
		Component->CastShadows = bShadows;
		Component->SpecularScale = Number(Wanted, TEXT("specular"), 1);
		Component->IndirectLightingIntensity = Number(Wanted, TEXT("bounce"), 1);
		const FVector Colour = Vector(Wanted, TEXT("colour"));
		if (!Colour.IsZero())
		{
			Component->LightColor = FLinearColor(Colour.X, Colour.Y, Colour.Z).ToFColor(true);
		}
		Component->RegisterComponent();
		Lights.Add(Component);
	}
}
