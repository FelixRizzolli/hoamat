#include "HoamatPlayerController.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "HoamatGameMode.h"
#include "HoamatPlayerControls.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSettings.h"
#include "HoamatVehicle.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

namespace
{
	constexpr float StickDeadZone = 0.2f;
	constexpr float LookSpeed = 2;
}

AHoamatPlayerController::AHoamatPlayerController()
{
	// keeps World Partition streaming centred on the vehicle
	bAttachToPawn = true;
}

void AHoamatPlayerController::CreateControls()
{
	Controls = NewObject<UInputMappingContext>(this, TEXT("IMC_Driving"));

	auto Action = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Result = NewObject<UInputAction>(this, Name);
		Result->ValueType = Type;
		return Result;
	};
	Throttle = Action(TEXT("IA_Throttle"), EInputActionValueType::Axis1D);
	Brake = Action(TEXT("IA_Brake"), EInputActionValueType::Axis1D);
	Steer = Action(TEXT("IA_Steer"), EInputActionValueType::Axis1D);
	Handbrake = Action(TEXT("IA_Handbrake"), EInputActionValueType::Boolean);
	Look = Action(TEXT("IA_Look"), EInputActionValueType::Axis1D);
	CameraSwitch = Action(TEXT("IA_Camera"), EInputActionValueType::Boolean);
	Reset = Action(TEXT("IA_Reset"), EInputActionValueType::Boolean);
	SwitchVehicle = Action(TEXT("IA_SwitchVehicle"), EInputActionValueType::Boolean);
	FourWheelDrive = Action(TEXT("IA_FourWheelDrive"), EInputActionValueType::Boolean);

	QuickSave = Action(TEXT("IA_QuickSave"), EInputActionValueType::Boolean);
	QuickLoad = Action(TEXT("IA_QuickLoad"), EInputActionValueType::Boolean);

	auto Negated = [this](UInputAction* To, const FKey& Key)
	{
		Controls->MapKey(To, Key).Modifiers.Add(NewObject<UInputModifierNegate>(Controls));
	};
	auto Stick = [this](UInputAction* To, const FKey& Key)
	{
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(Controls);
		DeadZone->LowerThreshold = StickDeadZone;
		DeadZone->Type = EDeadZoneType::Axial;
		Controls->MapKey(To, Key).Modifiers.Add(DeadZone);
	};

	for (const FKey& Key : { EKeys::W, EKeys::Up, EKeys::Gamepad_RightTriggerAxis })
	{
		Controls->MapKey(Throttle, Key);
	}
	for (const FKey& Key : { EKeys::S, EKeys::Down, EKeys::Gamepad_LeftTriggerAxis })
	{
		Controls->MapKey(Brake, Key);
	}
	Controls->MapKey(Steer, EKeys::D);
	Controls->MapKey(Steer, EKeys::Right);
	Negated(Steer, EKeys::A);
	Negated(Steer, EKeys::Left);
	Stick(Steer, EKeys::Gamepad_LeftX);
	Controls->MapKey(Handbrake, EKeys::SpaceBar);
	Controls->MapKey(Handbrake, EKeys::Gamepad_FaceButton_Bottom);
	Controls->MapKey(Look, EKeys::MouseX);
	Stick(Look, EKeys::Gamepad_RightX);
	Controls->MapKey(CameraSwitch, EKeys::C);
	Controls->MapKey(CameraSwitch, EKeys::Gamepad_RightShoulder);
	Controls->MapKey(Reset, EKeys::R);
	Controls->MapKey(Reset, EKeys::Gamepad_FaceButton_Top);
	Controls->MapKey(SwitchVehicle, EKeys::V);
	Controls->MapKey(SwitchVehicle, EKeys::Gamepad_DPad_Up);
	Controls->MapKey(QuickSave, EKeys::F5);
	Controls->MapKey(QuickLoad, EKeys::F9);
	Controls->MapKey(FourWheelDrive, EKeys::X);
	Controls->MapKey(FourWheelDrive, EKeys::Gamepad_FaceButton_Left);
}

void AHoamatPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input || !IsLocalPlayerController())
	{
		return;
	}
	CreateControls();
	if (UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(this))
	{
		// puts in the keys that the player has chosen
		Settings->UseContext(Controls);
		Settings->OnChanged.AddUniqueDynamic(this, &AHoamatPlayerController::OnSettingChanged);
	}
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(Controls, 0);
	}

	// Completed brings the value back to zero when the key is released
	for (const ETriggerEvent Event : { ETriggerEvent::Triggered, ETriggerEvent::Completed })
	{
		Input->BindAction(Throttle, Event, this, &AHoamatPlayerController::OnThrottle);
		Input->BindAction(Brake, Event, this, &AHoamatPlayerController::OnBrake);
		Input->BindAction(Steer, Event, this, &AHoamatPlayerController::OnSteer);
		Input->BindAction(Handbrake, Event, this, &AHoamatPlayerController::OnHandbrake);
	}
	Input->BindAction(Handbrake, ETriggerEvent::Started, this, &AHoamatPlayerController::OnHandbrakePressed);
	Input->BindAction(QuickSave, ETriggerEvent::Started, this, &AHoamatPlayerController::OnQuickSave);
	Input->BindAction(QuickLoad, ETriggerEvent::Started, this, &AHoamatPlayerController::OnQuickLoad);
	Input->BindAction(Look, ETriggerEvent::Triggered, this, &AHoamatPlayerController::OnLook);
	Input->BindAction(CameraSwitch, ETriggerEvent::Started, this, &AHoamatPlayerController::OnCamera);
	Input->BindAction(Reset, ETriggerEvent::Started, this, &AHoamatPlayerController::OnReset);
	Input->BindAction(SwitchVehicle, ETriggerEvent::Started, this, &AHoamatPlayerController::OnSwitchVehicle);
	Input->BindAction(FourWheelDrive, ETriggerEvent::Started, this, &AHoamatPlayerController::OnFourWheelDrive);
}

void AHoamatPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	JoinFootControls();
}

void AHoamatPlayerController::JoinFootControls()
{
	const UHoamatPlayerControls* OnFoot = JoinedFoot.IsValid() ? nullptr : FindComponentByClass<UHoamatPlayerControls>();
	UHoamatSettingsSubsystem* Settings = OnFoot && OnFoot->GetFootContext() ? UHoamatSettingsSubsystem::Get(this) : nullptr;
	if (Settings)
	{
		JoinedFoot = OnFoot->GetFootContext();
		Settings->UseContext(OnFoot->GetFootContext());
		Settings->UseContext(OnFoot->GetRideContext());
		OnSettingChanged(TEXT("mouse_sensitivity"));
	}
}

void AHoamatPlayerController::OnSettingChanged(FName Id)
{
	UHoamatPlayerControls* OnFoot = FindComponentByClass<UHoamatPlayerControls>();
	const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(this);
	if (OnFoot && Settings && (Id == TEXT("mouse_sensitivity") || Id == TEXT("stick_sensitivity")))
	{
		const float Mouse = FMath::Max(0.01f, Settings->GetNumber(TEXT("mouse_sensitivity")));
		OnFoot->LookSpeed = Mouse;
		OnFoot->StickLookSpeed = Settings->GetNumber(TEXT("stick_sensitivity")) / Mouse;
	}
}

AHoamatVehicle* AHoamatPlayerController::Vehicle() const
{
	return Cast<AHoamatVehicle>(GetPawn());
}

void AHoamatPlayerController::OnThrottle(const FInputActionValue& Value)
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->SetThrottle(Value.Get<float>());
	}
}

void AHoamatPlayerController::OnBrake(const FInputActionValue& Value)
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->SetBrake(Value.Get<float>());
	}
}

void AHoamatPlayerController::OnSteer(const FInputActionValue& Value)
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->SetSteering(Value.Get<float>());
	}
}

void AHoamatPlayerController::OnHandbrake(const FInputActionValue& Value)
{
	AHoamatVehicle* Car = Vehicle();
	if (Car && !HandbrakeToggles())
	{
		Car->SetHandbrake(Value.Get<bool>());
	}
}

void AHoamatPlayerController::OnHandbrakePressed()
{
	AHoamatVehicle* Car = Vehicle();
	if (Car && HandbrakeToggles())
	{
		Car->SetHandbrake(!Car->GetHandbrake());
	}
}

bool AHoamatPlayerController::HandbrakeToggles() const
{
	const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(this);
	return Settings && Settings->GetValue(TEXT("handbrake_mode")) == TEXT("toggle");
}

void AHoamatPlayerController::OnQuickSave()
{
	if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(this))
	{
		Save->QuickSave();
	}
}

void AHoamatPlayerController::OnQuickLoad()
{
	if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(this))
	{
		Save->QuickLoad();
	}
}

void AHoamatPlayerController::OnLook(const FInputActionValue& Value)
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->TurnCamera(Value.Get<float>() * LookSpeed);
	}
}

void AHoamatPlayerController::OnCamera()
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->ToggleCamera();
	}
}

void AHoamatPlayerController::OnReset()
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->ResetUpright();
	}
}

void AHoamatPlayerController::OnSwitchVehicle()
{
	if (AHoamatGameMode* Mode = GetWorld()->GetAuthGameMode<AHoamatGameMode>())
	{
		Mode->NextVehicle(this);
	}
}

void AHoamatPlayerController::OnFourWheelDrive()
{
	if (AHoamatVehicle* Car = Vehicle())
	{
		Car->SetFourWheelDrive(!Car->IsFourWheelDrive());
	}
}

void AHoamatPlayerController::SimulateKey(FName Key, float Value)
{
	const FKey Pressed(Key);
	const EInputEvent Event = Pressed.IsAxis1D() ? IE_Axis : Value != 0 ? IE_Pressed : IE_Released;
	InputKey(FInputKeyEventArgs::CreateSimulated(Pressed, Event, Value, 1));
}

void AHoamatPlayerController::ViewFrom(FVector Eye, FVector Target, float FieldOfView)
{
	if (!FixedCamera)
	{
		FixedCamera = GetWorld()->SpawnActor<ACameraActor>();
		FixedCamera->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	FixedCamera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	FixedCamera->GetCameraComponent()->SetFieldOfView(FieldOfView);
	SetViewTarget(FixedCamera);
}

void AHoamatPlayerController::ViewVehicle()
{
	SetViewTarget(GetPawn());
}
