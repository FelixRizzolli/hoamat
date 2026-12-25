#include "HoamatCreatorCamera.h"

#include "Camera/CameraComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "HoamatCharacter.h"
#include "HoamatCreatorStudio.h"

namespace
{
	constexpr float Aspect = 16.f / 9.f;

	double Number(const FJsonObject& Object, const TCHAR* Name, double Default)
	{
		double Value = Default;
		Object.TryGetNumberField(Name, Value);
		return Value;
	}

	FVector2D Range(const FJsonObject& Object, const TCHAR* Name, FVector2D Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		return Object.TryGetArrayField(Name, List) && List->Num() == 2 ? FVector2D((*List)[0]->AsNumber(), (*List)[1]->AsNumber()) : Default;
	}
}

AHoamatCreatorCamera::AHoamatCreatorCamera(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UHoamatCreatorLens>(TEXT("CameraComponent")))
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	UCameraComponent* Camera = GetCameraComponent();
	Camera->SetMobility(EComponentMobility::Movable);
	Camera->bConstrainAspectRatio = false;
	// the vertical angle stays on other screen shapes, so the person keeps fitting
	Camera->bOverrideAspectRatioAxisConstraint = true;
	Camera->AspectRatio = Aspect;
	Camera->AspectRatioAxisConstraint = AspectRatio_MaintainYFOV;

	EyeLight = CreateDefaultSubobject<URectLightComponent>(TEXT("EyeLight"));
	EyeLight->SetupAttachment(Camera);
	EyeLight->SetMobility(EComponentMobility::Movable);
	EyeLight->SetRelativeLocation(FVector(10, -18, 14));
	EyeLight->IntensityUnits = ELightUnits::Candelas;
	EyeLight->Intensity = 0;
	EyeLight->SourceWidth = 14;
	EyeLight->SourceHeight = 10;
	EyeLight->AttenuationRadius = 900;
	EyeLight->CastShadows = false;
}

void AHoamatCreatorCamera::Find()
{
	if (!Character)
	{
		TActorIterator<AHoamatCharacter> It(GetWorld());
		if (It)
		{
			SetCharacter(*It);
		}
	}
	if (!Studio)
	{
		TActorIterator<AHoamatCreatorStudio> It(GetWorld());
		Studio = It ? *It : nullptr;
	}
}

void AHoamatCreatorCamera::SetCharacter(AHoamatCharacter* NewCharacter)
{
	Character = NewCharacter;
	if (Character)
	{
		BaseYaw = Character->GetActorRotation().Yaw;
		AddTickPrerequisiteActor(Character);
		bSnap = true;
	}
}

const FJsonObject* AHoamatCreatorCamera::ViewSettings(FName Name) const
{
	const TSharedPtr<FJsonObject>* Views = nullptr;
	const TSharedPtr<FJsonObject>* Found = nullptr;
	if (AHoamatCreatorStudio::Settings().TryGetObjectField(TEXT("views"), Views) && (*Views)->TryGetObjectField(Name.ToString(), Found))
	{
		return Found->Get();
	}
	return nullptr;
}

void AHoamatCreatorCamera::SetView(FName NewView)
{
	if (NewView == View)
	{
		return;
	}
	if (!ViewSettings(NewView))
	{
		UE_LOG(LogTemp, Warning, TEXT("No camera view %s"), *NewView.ToString());
		return;
	}
	View = NewView;
	ResetView();
}

void AHoamatCreatorCamera::ResetView()
{
	Steps = 0;
	if (const FJsonObject* Settings = ViewSettings(View))
	{
		Yaw = Number(*Settings, TEXT("yaw"), 0);
		Pitch = Number(*Settings, TEXT("pitch"), 0);
	}
}

void AHoamatCreatorCamera::Orbit(float AddYaw, float AddPitch)
{
	const FJsonObject* Settings = ViewSettings(View);
	const FVector2D Limits = Settings ? Range(*Settings, TEXT("pitchRange"), FVector2D(-12, 30)) : FVector2D(-12, 30);
	Yaw += AddYaw;
	Pitch = FMath::Clamp(Pitch + AddPitch, Limits.X, Limits.Y);
}

void AHoamatCreatorCamera::Zoom(float Add)
{
	const FJsonObject* Settings = ViewSettings(View);
	const FVector2D Limits = Settings ? Range(*Settings, TEXT("zoom"), FVector2D(-3, 6)) : FVector2D(-3, 6);
	Steps = FMath::Clamp(Steps + Add, Limits.X, Limits.Y);
}

void AHoamatCreatorCamera::SetPanelOffset(float Share)
{
	Panel = FMath::Clamp(Share, -0.6f, 0.6f);
}

void AHoamatCreatorCamera::SetToolOffset(float Share)
{
	Tools = FMath::Clamp(Share, 0.f, 0.4f);
}

void AHoamatCreatorCamera::SetLight(FName Light)
{
	Find();
	if (Studio)
	{
		Studio->SetLight(Light);
	}
}

FName AHoamatCreatorCamera::GetLight() const
{
	return Studio ? Studio->GetLight() : NAME_None;
}

void AHoamatCreatorCamera::SetIdleLife(bool bOn)
{
	Find();
	if (Studio)
	{
		Studio->bIdleLife = bOn;
	}
}

void AHoamatCreatorCamera::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Find();
	const FJsonObject* Settings = ViewSettings(View);
	if (!Character || !Character->GetData() || !Settings)
	{
		return;
	}

	// points of the person, relative to the ground below, not turned
	const FTransform Stand = Character->GetActorTransform();
	const auto Point = [&Stand](const USkeletalMeshComponent* Mesh, const TCHAR* Bone)
	{
		return Stand.InverseTransformPosition(Mesh->GetBoneLocation(Bone));
	};
	const USkeletalMeshComponent* Body = Character->GetBody();
	const USkeletalMeshComponent* Face = Character->GetFace();
	const FVector Eyes = (Point(Face, TEXT("FACIAL_L_Eye")) + Point(Face, TEXT("FACIAL_R_Eye"))) / 2;
	const float Top = Eyes.Z + Number(AHoamatCreatorStudio::Settings(), TEXT("headTop"), 14);

	const FString At = Settings->GetStringField(TEXT("at"));
	FVector Wanted = Eyes;
	float WantedHeight = Number(*Settings, TEXT("height"), 40);
	float WantedWidth = Number(*Settings, TEXT("width"), 0);
	if (At == TEXT("body"))
	{
		Wanted = FVector(0, 0, Top / 2);
		WantedHeight = Top * Number(*Settings, TEXT("height"), 1.1);
	}
	else if (At == TEXT("chest"))
	{
		Wanted = Point(Body, TEXT("spine_04"));
	}
	else if (At == TEXT("mouth"))
	{
		Wanted = (Point(Face, TEXT("FACIAL_C_LipUpper")) + Point(Face, TEXT("FACIAL_C_LipLower"))) / 2;
	}
	else if (At == TEXT("hand"))
	{
		Wanted = (Point(Body, TEXT("hand_l")) + Point(Body, TEXT("middle_03_l"))) / 2;
	}
	else if (At == TEXT("feet"))
	{
		Wanted = (Point(Body, TEXT("ball_l")) + Point(Body, TEXT("ball_r"))) / 2;
	}
	const TArray<TSharedPtr<FJsonValue>>* Offset = nullptr;
	if (Settings->TryGetArrayField(TEXT("offset"), Offset) && Offset->Num() == 3)
	{
		Wanted += FVector((*Offset)[0]->AsNumber(), (*Offset)[1]->AsNumber(), (*Offset)[2]->AsNumber());
	}
	// small movements of the body are left to be seen, not followed
	if (bSnap || FVector::Dist(Wanted, Anchor) > Number(*Settings, TEXT("still"), 1.2))
	{
		Anchor = Wanted;
	}

	const float WantedFov = Number(*Settings, TEXT("fov"), 20);
	const float WantedStop = Number(*Settings, TEXT("fstop"), 4);
	const float Speed = Number(AHoamatCreatorStudio::Settings(), TEXT("moveSpeed"), 5);
	if (bSnap)
	{
		Target = Anchor;
		Height = WantedHeight;
		Width = WantedWidth;
		NowYaw = Yaw;
		NowPitch = Pitch;
		NowFov = WantedFov;
		NowPanel = Panel;
		NowTools = Tools;
		NowStop = WantedStop;
		bSnap = false;
	}
	else
	{
		Target = FMath::VInterpTo(Target, Anchor, DeltaSeconds, Speed);
		Height = FMath::FInterpTo(Height, WantedHeight, DeltaSeconds, Speed);
		Width = FMath::FInterpTo(Width, WantedWidth, DeltaSeconds, Speed);
		// turning is limited, or the hair would be flung about
		NowYaw += FMath::Clamp(FMath::FInterpTo(NowYaw, Yaw, DeltaSeconds, Speed * 1.5f) - NowYaw, -240 * DeltaSeconds, 240 * DeltaSeconds);
		NowPitch = FMath::FInterpTo(NowPitch, Pitch, DeltaSeconds, Speed * 1.5f);
		NowFov = FMath::FInterpTo(NowFov, WantedFov, DeltaSeconds, Speed);
		NowPanel = FMath::FInterpTo(NowPanel, Panel, DeltaSeconds, Speed);
		NowTools = FMath::FInterpTo(NowTools, Tools, DeltaSeconds, Speed);
		NowStop = FMath::FInterpTo(NowStop, WantedStop, DeltaSeconds, Speed);
	}
	Character->SetActorRotation(FRotator(0, BaseYaw + NowYaw, 0));

	float HalfTan = FMath::Tan(FMath::DegreesToRadians(NowFov) / 2);
	float Distance = FMath::Max(Height / 2 / (HalfTan * (1 - NowTools)), Width / 2 / (HalfTan * Aspect * (1 - FMath::Abs(NowPanel))));
	Distance *= FMath::Pow(0.88f, Steps);

	const FVector Focus = Character->GetActorTransform().TransformPosition(Target);
	const float Radians = FMath::DegreesToRadians(NowPitch);
	// the room ends here, from there on a wider lens shows more
	const float Farthest = (490 - Focus.Y) / FMath::Cos(Radians);
	if (Distance > Farthest)
	{
		HalfTan *= Distance / Farthest;
		Distance = Farthest;
	}
	FVector Eye = Focus + FVector(0, FMath::Cos(Radians), FMath::Sin(Radians)) * Distance;
	// stay above the floor and below the ceiling
	Eye.Z = FMath::Clamp(Eye.Z, 8, 245);
	Eye.Y = FMath::Min(Eye.Y, 500);
	SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());

	UCameraComponent* Camera = GetCameraComponent();
	CastChecked<UHoamatCreatorLens>(Camera)->Shift = NowPanel;
	CastChecked<UHoamatCreatorLens>(Camera)->Rise = NowTools;
	Camera->SetFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(HalfTan * Aspect)));

	FPostProcessSettings& Post = Camera->PostProcessSettings;
	Post.bOverride_DepthOfFieldFocalDistance = Post.bOverride_DepthOfFieldFstop = Post.bOverride_DepthOfFieldSensorWidth = true;
	// sharp at the near surface of what is shown, not at its middle
	Post.DepthOfFieldFocalDistance = FVector::Dist(Eye, Focus) - Number(*Settings, TEXT("focusNear"), 3);
	Post.DepthOfFieldFstop = NowStop;
	Post.DepthOfFieldSensorWidth = 36;
	Post.bOverride_AutoExposureMinBrightness = Post.bOverride_AutoExposureMaxBrightness = Post.bOverride_AutoExposureBias = true;
	Post.AutoExposureMinBrightness = Post.AutoExposureMaxBrightness = Studio ? Studio->GetExposure() : 2.4f;
	Post.AutoExposureBias = 0;
	Post.bOverride_WhiteTemp = true;
	Post.WhiteTemp = Studio ? Studio->GetWhite() : 6500;
	Post.bOverride_MotionBlurAmount = Post.bOverride_VignetteIntensity = Post.bOverride_LensFlareIntensity = true;
	Post.MotionBlurAmount = 0;
	Post.VignetteIntensity = 0.2f;
	Post.LensFlareIntensity = 0;

	// as strong on the face at every distance
	EyeLight->SetIntensity(Studio ? Studio->GetEyeLight() * FMath::Square(Distance / 110) : 0);
}

void UHoamatCreatorLens::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
	Super::GetCameraView(DeltaTime, DesiredView);
	DesiredView.OffCenterProjectionOffset = FVector2D(Shift, -Rise);
}
