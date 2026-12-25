#include "HoamatCreatorMode.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HoamatCharacter.h"
#include "HoamatCreatorCamera.h"
#include "HoamatCreatorModel.h"
#include "HoamatCreatorStudio.h"
#include "HoamatCreatorTest.h"
#include "HoamatCreatorWidget.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const TCHAR* DataPaths[] = {
		TEXT("/Game/Hoamat/Characters/Test/Generated/Man/DA_Person.DA_Person"),
		TEXT("/Game/Hoamat/Characters/Test/Generated/Woman/DA_Person.DA_Person") };

	/** Horizontal field of view at 16:9. The height of the picture stays the same on wider screens. */
	constexpr float FieldOfView = 24;
}

AHoamatCreatorMode::AHoamatCreatorMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
}

FHoamatCreatorViewDelegate& AHoamatCreatorMode::OnView()
{
	static FHoamatCreatorViewDelegate Delegate;
	return Delegate;
}

void AHoamatCreatorMode::StartPlay()
{
	Super::StartPlay();

	// the level places the character, so that its assets get cooked with it
	for (TActorIterator<AHoamatCharacter> It(GetWorld()); It; ++It)
	{
		Character = *It;
		break;
	}
	if (!Character)
	{
		Character = GetWorld()->SpawnActorDeferred<AHoamatCharacter>(AHoamatCharacter::StaticClass(), FTransform::Identity);
		if (TActorIterator<AHoamatCreatorStudio> It(GetWorld()); It)
		{
			Character->People = It->People;
		}
		for (const TCHAR* Path : DataPaths)
		{
			if (Character->People.Num() == UE_ARRAY_COUNT(DataPaths))
			{
				break;
			}
			if (UHoamatCharacterData* Data = LoadObject<UHoamatCharacterData>(nullptr, Path))
			{
				Character->People.Add(Data);
			}
		}
		Character->FinishSpawning(FTransform::Identity);
	}

	Driver = FHoamatCreatorDriver::FromCommandLine();
	Model = MakeShared<FHoamatCreatorModel>();
	// an automatic run must not touch what the player has saved
	Model->Init(Character, Driver ? FHoamatCreatorDriver::FreshSaveSlot() : FString(TEXT("HoamatCharacters")));
	if (Driver)
	{
		Model->SetLanguage(TEXT("en"));
	}

	if (TActorIterator<AHoamatCreatorCamera> It(GetWorld()); It)
	{
		StudioCamera = *It;
		StudioCamera->SetCharacter(Character);
		StudioCamera->SetIdleLife(true);
	}
	Camera = GetWorld()->SpawnActor<ACameraActor>();
	UCameraComponent* Lens = Camera->GetCameraComponent();
	Lens->bConstrainAspectRatio = false;
	Lens->bOverrideAspectRatioAxisConstraint = true;
	Lens->AspectRatioAxisConstraint = AspectRatio_MaintainYFOV;
	Lens->SetFieldOfView(FieldOfView);

	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	Widget = SNew(SHoamatCreatorWidget, Model.ToSharedRef())
		.OnView_Lambda([this](FName NewView) { SetView(NewView); })
		.Light_Lambda([this] { return StudioCamera ? StudioCamera->GetLight() : NAME_None; })
		.OnNextLight_Lambda([this] { NextLight(); });
	GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), 10);
	if (APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0))
	{
		Player->bShowMouseCursor = true;
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Widget);
		Player->SetInputMode(Input);
		Player->SetViewTarget(StudioCamera ? StudioCamera.Get() : Camera.Get());
	}
	if (Driver)
	{
		Driver->Start(*this, Model.ToSharedRef(), Widget.ToSharedRef());
	}
}

void AHoamatCreatorMode::EndPlay(const EEndPlayReason::Type Reason)
{
	Driver.Reset();
	if (Widget && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
	}
	Widget.Reset();
	Super::EndPlay(Reason);
}

void AHoamatCreatorMode::SetView(FName NewView)
{
	if (NewView == View || NewView.IsNone())
	{
		return;
	}
	const auto BaseYaw = [this](FName Name)
	{
		const TSharedPtr<FJsonObject>* Views = nullptr;
		const TSharedPtr<FJsonObject>* Found = nullptr;
		double Value = 0;
		if (Model->Settings().TryGetObjectField(TEXT("views"), Views) && (*Views)->TryGetObjectField(Name.ToString(), Found))
		{
			(*Found)->TryGetNumberField(TEXT("yaw"), Value);
		}
		return Value;
	};
	// a view from another side undoes the turning of the player
	if (BaseYaw(View) != BaseYaw(NewView))
	{
		Turn = 0;
	}
	View = NewView;
	if (StudioCamera)
	{
		StudioCamera->SetView(View);
		Turn = 0;
	}
	Zoom = 1;
	bViewChanged = true;
}

void AHoamatCreatorMode::NextLight()
{
	if (TActorIterator<AHoamatCreatorStudio> It(GetWorld()); It && StudioCamera)
	{
		const TArray<FName> Lights = It->GetLights();
		StudioCamera->SetLight(Lights[(Lights.Find(StudioCamera->GetLight()) + 1) % Lights.Num()]);
	}
}

void AHoamatCreatorMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Widget && Character)
	{
		float Turned = 0;
		float Tilted = 0;
		float Steps = 0;
		Widget->TakeCameraInput(DeltaSeconds, Turned, Tilted, Steps);
		if (StudioCamera)
		{
			StudioCamera->Orbit(Turned, Tilted);
			StudioCamera->Zoom(Steps);
			// the panel is on the left
			StudioCamera->SetPanelOffset(-Widget->PanelFraction());
			StudioCamera->SetToolOffset(Widget->ToolFraction());
		}
		Turn = FMath::UnwindDegrees(Turn + Turned);
		if (Steps != 0)
		{
			Zoom = FMath::Clamp(Zoom * FMath::Pow(1.12f, Steps), 0.7f, 2.5f);
			bViewChanged = true;
		}
		UpdateCamera(DeltaSeconds);

		// the game viewport takes the focus back now and then, keys would be lost then
		FSlateApplication& Slate = FSlateApplication::Get();
		if (GEngine->GameViewport && Slate.GetKeyboardFocusedWidget() == GEngine->GameViewport->GetGameViewportWidget())
		{
			Slate.SetKeyboardFocus(Widget, EFocusCause::SetDirectly);
			Widget->FocusItem(Widget->FocusedId());
		}
	}
	if (Driver)
	{
		Driver->Tick();
	}
}

void AHoamatCreatorMode::UpdateCamera(float DeltaSeconds)
{
	if (StudioCamera)
	{
		if (bViewChanged)
		{
			OnView().Broadcast(View, 1 / Zoom);
			bViewChanged = false;
		}
		return;
	}
	const TSharedPtr<FJsonObject>* Views = nullptr;
	const TSharedPtr<FJsonObject>* Found = nullptr;
	double ViewHeight = 225;
	double Center = 84;
	double BaseYaw = 0;
	bool bAtEyes = false;
	bool bStill = false;
	if (Model->Settings().TryGetObjectField(TEXT("views"), Views) && (*Views)->TryGetObjectField(View.ToString(), Found))
	{
		(*Found)->TryGetNumberField(TEXT("height"), ViewHeight);
		(*Found)->TryGetNumberField(TEXT("center"), Center);
		(*Found)->TryGetNumberField(TEXT("yaw"), BaseYaw);
		(*Found)->TryGetBoolField(TEXT("atEyes"), bAtEyes);
		(*Found)->TryGetBoolField(TEXT("still"), bStill);
	}
	// the face has to hold still while it is changed
	Character->SetStill(bStill);

	const bool bFirst = Height == 0;
	Yaw = bFirst ? BaseYaw + Turn : Yaw + FMath::FindDeltaAngleDegrees(Yaw, BaseYaw + Turn) * FMath::Min(DeltaSeconds * 10, 1.f);
	Character->SetActorRotation(FRotator(0, Yaw, 0));

	if (OnView().IsBound())
	{
		if (bViewChanged)
		{
			OnView().Broadcast(View, 1 / Zoom);
			bViewChanged = false;
		}
		return;
	}

	FVector Wanted(0, 0, Center);
	if (bAtEyes)
	{
		// turned around the head, not around the feet
		const FVector Head = Character->GetFace()->GetBoneLocation(TEXT("head"));
		Wanted = FVector(Head.X, Head.Y, Center + Character->GetEyeHeight());
	}
	const float Alpha = bFirst ? 1 : FMath::Min(DeltaSeconds * 6, 1.f);
	Height = FMath::Lerp(Height, float(ViewHeight) / Zoom, Alpha);
	Target = FMath::Lerp(Target, Wanted, Alpha);

	FVector2D Screen(16, 9);
	GEngine->GameViewport->GetViewportSize(Screen);
	const float Aspect = Screen.Y > 0 ? Screen.X / Screen.Y : 16.f / 9;
	// the view fits above the toolbar
	const float Tools = Widget->ToolFraction();
	const float Seen = Height / (1 - Tools);
	const float Distance = Seen / 2 / (FMath::Tan(FMath::DegreesToRadians(FieldOfView / 2)) * 9 / 16);
	// the camera looks along -Y, so +X is to the right on the screen. Shifted left, the character stands
	// in the middle of what the panel leaves free.
	const FVector Shift(-Seen * Aspect * Widget->PanelFraction() / 2, 0, -Seen * Tools / 2);
	Camera->SetActorLocationAndRotation(Target + Shift + FVector(0, Distance, 0), FRotator(0, -90, 0));
}
