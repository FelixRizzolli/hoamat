#include "HoamatPlayerControls.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHands.h"
#include "HoamatInteractor.h"
#include "HoamatPersonCamera.h"
#include "HoamatPlayerWorld.h"
#include "HoamatRider.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace
{
	/** Above the driving controls, which use 0 */
	constexpr int32 Priority = 10;
	constexpr float StickDeadZone = 0.18f;
}

bool UHoamatPlayerControls::bDrawPrompts = true;

UHoamatPlayerControls::UHoamatPlayerControls()
{
	PrimaryComponentTick.bCanEverTick = true;
}

APlayerController* UHoamatPlayerControls::Player() const
{
	return CastChecked<APlayerController>(GetOwner());
}

AHoamatPerson* UHoamatPlayerControls::OnFoot() const
{
	return Cast<AHoamatPerson>(Player()->GetPawn());
}

void UHoamatPlayerControls::Create()
{
	Foot = NewObject<UInputMappingContext>(this, TEXT("IMC_Foot"));
	Ride = NewObject<UInputMappingContext>(this, TEXT("IMC_Ride"));
	const auto Action = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Result = NewObject<UInputAction>(this, Name);
		Result->ValueType = Type;
		Actions.Add(Name, Result);
		return Result;
	};
	// a key as a direction: which axis, and backwards
	const auto Direction = [this](UInputAction* To, const FKey& Key, bool bSecondAxis, bool bNegative)
	{
		FEnhancedActionKeyMapping& Mapping = Foot->MapKey(To, Key);
		if (bNegative)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(Foot));
		}
		if (bSecondAxis)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Foot));
		}
	};
	const auto Stick = [this](UInputAction* To, const FKey& Key)
	{
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(Foot);
		DeadZone->LowerThreshold = StickDeadZone;
		DeadZone->Type = EDeadZoneType::Radial;
		Foot->MapKey(To, Key).Modifiers.Add(DeadZone);
	};

	// X is to the right, Y forward, as sticks and mice give it
	UInputAction* Walk = Action(TEXT("IA_Walk"), EInputActionValueType::Axis2D);
	Direction(Walk, EKeys::W, true, false);
	Direction(Walk, EKeys::Up, true, false);
	Direction(Walk, EKeys::S, true, true);
	Direction(Walk, EKeys::Down, true, true);
	Direction(Walk, EKeys::D, false, false);
	Direction(Walk, EKeys::Right, false, false);
	Direction(Walk, EKeys::A, false, true);
	Direction(Walk, EKeys::Left, false, true);
	Stick(Walk, EKeys::Gamepad_Left2D);
	Foot->MapKey(Action(TEXT("IA_LookAround"), EInputActionValueType::Axis2D), EKeys::Mouse2D);
	Stick(Action(TEXT("IA_LookStick"), EInputActionValueType::Axis2D), EKeys::Gamepad_Right2D);

	const auto Button = [&](UInputMappingContext* In, const TCHAR* Name, const FKey& Key, const FKey& Pad)
	{
		UInputAction* To = Action(Name, EInputActionValueType::Boolean);
		In->MapKey(To, Key);
		In->MapKey(To, Pad);
	};
	Button(Foot, TEXT("IA_Sprint"), EKeys::LeftShift, EKeys::Gamepad_LeftThumbstick);
	Button(Foot, TEXT("IA_Stroll"), EKeys::CapsLock, EKeys::Gamepad_DPad_Down);
	Button(Foot, TEXT("IA_Jump"), EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom);
	Button(Foot, TEXT("IA_Crouch"), EKeys::LeftControl, EKeys::Gamepad_FaceButton_Right);
	Button(Foot, TEXT("IA_PersonCamera"), EKeys::C, EKeys::Gamepad_RightShoulder);
	Button(Foot, TEXT("IA_Shoulder"), EKeys::Q, EKeys::Gamepad_RightThumbstick);
	Button(Foot, TEXT("IA_Use"), EKeys::E, EKeys::Gamepad_FaceButton_Left);
	Button(Foot, TEXT("IA_Vehicle"), EKeys::F, EKeys::Gamepad_FaceButton_Top);
	Button(Foot, TEXT("IA_Punch"), EKeys::LeftMouseButton, EKeys::Gamepad_RightTrigger);
	Button(Foot, TEXT("IA_Shove"), EKeys::RightMouseButton, EKeys::Gamepad_LeftTrigger);
	Button(Ride, TEXT("IA_GetOut"), EKeys::F, EKeys::Gamepad_FaceButton_Right);
}

void UHoamatPlayerControls::Bind(UEnhancedInputComponent& Input)
{
	using Self = UHoamatPlayerControls;
	Input.BindAction(Actions[TEXT("IA_Walk")], ETriggerEvent::Triggered, this, &Self::OnWalk);
	Input.BindAction(Actions[TEXT("IA_LookAround")], ETriggerEvent::Triggered, this, &Self::OnLook);
	Input.BindAction(Actions[TEXT("IA_LookStick")], ETriggerEvent::Triggered, this, &Self::OnLookStick);
	for (const ETriggerEvent Event : { ETriggerEvent::Started, ETriggerEvent::Completed })
	{
		Input.BindAction(Actions[TEXT("IA_Sprint")], Event, this, &Self::OnSprint);
	}
	Input.BindAction(Actions[TEXT("IA_Stroll")], ETriggerEvent::Started, this, &Self::OnStroll);
	Input.BindAction(Actions[TEXT("IA_Jump")], ETriggerEvent::Started, this, &Self::OnJump);
	Input.BindAction(Actions[TEXT("IA_Crouch")], ETriggerEvent::Started, this, &Self::OnCrouch);
	Input.BindAction(Actions[TEXT("IA_PersonCamera")], ETriggerEvent::Started, this, &Self::OnCamera);
	Input.BindAction(Actions[TEXT("IA_Shoulder")], ETriggerEvent::Started, this, &Self::OnShoulder);
	Input.BindAction(Actions[TEXT("IA_Use")], ETriggerEvent::Started, this, &Self::OnUse);
	Input.BindAction(Actions[TEXT("IA_Use")], ETriggerEvent::Completed, this, &Self::OnUseEnd);
	Input.BindAction(Actions[TEXT("IA_Vehicle")], ETriggerEvent::Started, this, &Self::OnVehicle);
	Input.BindAction(Actions[TEXT("IA_Punch")], ETriggerEvent::Started, this, &Self::OnPunch);
	Input.BindAction(Actions[TEXT("IA_Punch")], ETriggerEvent::Completed, this, &Self::OnPunchEnd);
	Input.BindAction(Actions[TEXT("IA_Shove")], ETriggerEvent::Started, this, &Self::OnShove);
	Input.BindAction(Actions[TEXT("IA_GetOut")], ETriggerEvent::Started, this, &Self::OnGetOut);
}

FKey UHoamatPlayerControls::GetKey(FName Action, bool bGamepad) const
{
	const TObjectPtr<UInputAction>* Found = Actions.Find(Action);
	for (const UInputMappingContext* Context : { Foot.Get(), Ride.Get() })
	{
		if (!Found || !Context)
		{
			continue;
		}
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action == *Found && Mapping.Key.IsGamepadKey() == bGamepad)
			{
				return Mapping.Key;
			}
		}
	}
	return EKeys::Invalid;
}

void UHoamatPlayerControls::UseContext(const UInputMappingContext* Wanted)
{
	if (Active == Wanted)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player()->GetLocalPlayer()))
	{
		if (Active)
		{
			Input->RemoveMappingContext(Active);
		}
		if (Wanted)
		{
			Input->AddMappingContext(Wanted, Priority);
		}
		Active = Wanted;
	}
}

AHoamatPerson* UHoamatPlayerControls::Spawn(const FTransform& At)
{
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Person = GetWorld()->SpawnActor<AHoamatPerson>(AHoamatPerson::StaticClass(), At, Parameters);
	Person->GetRider()->OnRefused.AddWeakLambda(this, [this](const FText& Why) { Show(Why, 3); });
	Person->GetInteractor()->OnRead.AddWeakLambda(this, [this](const FText& Title, const FText& Text) { Show(Text.IsEmpty() ? Title : Text, 7); });
	return Person;
}

AHoamatPerson* UHoamatPlayerControls::StartOnFoot(FVector Feet, float Yaw)
{
	if (!Person)
	{
		Spawn(FTransform(FRotator(0, Yaw, 0), Feet + FVector(0, 0, 95)));
	}
	Person->GetRider()->LetGo();
	Person->Release(Feet, Yaw);
	if (Player()->GetPawn() != Person)
	{
		Player()->Possess(Person);
	}
	Player()->SetControlRotation(FRotator(-8, Yaw, 0));
	Person->GetPersonCamera()->Cut();
	return Person;
}

void UHoamatPlayerControls::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function)
{
	Super::TickComponent(DeltaTime, TickType, Function);
	if (!Foot)
	{
		Create();
		Drawing = AHUD::OnHUDPostRender.AddUObject(this, &UHoamatPlayerControls::Draw);
	}
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(Player()->InputComponent);
	if (Input && Bound.Get() != Input)
	{
		Bind(*Input);
		Bound = Input;
	}

	APawn* Pawn = Player()->GetPawn();
	if (AHoamatPerson* Own = Cast<AHoamatPerson>(Pawn))
	{
		Person = Own;
		UseContext(Foot);
	}
	else if (UHoamatRide* In = UHoamatRide::Of(Pawn))
	{
		// started in a vehicle: somebody has to sit in it
		if (!Person)
		{
			Spawn(Pawn->GetActorTransform());
		}
		if (Person->GetRider()->GetRiding() == EHoamatRiding::None && !In->GetDriver())
		{
			Person->GetRider()->SitIn(In);
		}
		UseContext(Ride);
	}
	else
	{
		UseContext(nullptr);
	}
	MessageTime = FMath::Max(0.f, MessageTime - DeltaTime);
}

void UHoamatPlayerControls::EndPlay(const EEndPlayReason::Type Reason)
{
	AHUD::OnHUDPostRender.Remove(Drawing);
	UseContext(nullptr);
	Super::EndPlay(Reason);
}

// ---- Input ----

void UHoamatPlayerControls::OnWalk(const FInputActionValue& Value)
{
	if (AHoamatPerson* Who = OnFoot())
	{
		const FVector2D Stick = Value.Get<FVector2D>();
		Who->Walk(FVector2D(Stick.Y, Stick.X).ClampAxes(-1, 1));
	}
}

void UHoamatPlayerControls::OnLook(const FInputActionValue& Value)
{
	if (OnFoot())
	{
		const FVector2D Move = Value.Get<FVector2D>() * LookSpeed * FHoamatPlayerSettings::Get().Camera.MouseSpeed;
		FRotator View = Player()->GetControlRotation();
		const FHoamatCameraSettings& Camera = FHoamatPlayerSettings::Get().Camera;
		View.Yaw += Move.X;
		View.Pitch = FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) + Move.Y * (bInvertLook ? -1 : 1), double(Camera.PitchMin), double(Camera.PitchMax));
		Player()->SetControlRotation(View);
	}
}

void UHoamatPlayerControls::OnLookStick(const FInputActionValue& Value)
{
	// slow near the middle for aiming the view, fast at the edge
	const FVector2D Stick = Value.Get<FVector2D>();
	const FVector2D Turn = Stick * Stick.Size() * FHoamatPlayerSettings::Get().Camera.StickSpeed * StickLookSpeed * GetWorld()->GetDeltaSeconds();
	OnLook(FInputActionValue(FVector2D(Turn.X, Turn.Y * 0.7)));
}

void UHoamatPlayerControls::OnSprint(const FInputActionValue& Value)
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->SetSprinting(Value.Get<bool>());
	}
}

void UHoamatPlayerControls::OnStroll()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->SetStrolling(!Who->IsStrolling());
	}
}

void UHoamatPlayerControls::OnJump()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->JumpOrClimb();
	}
}

void UHoamatPlayerControls::OnCrouch()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->ToggleCrouch();
	}
}

void UHoamatPlayerControls::OnCamera()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->ToggleFirstPerson();
	}
}

void UHoamatPlayerControls::OnShoulder()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->ChangeShoulder();
	}
}

void UHoamatPlayerControls::OnUse()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->GetInteractor()->Press();
	}
}

void UHoamatPlayerControls::OnUseEnd()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->GetInteractor()->Release();
	}
}

void UHoamatPlayerControls::OnVehicle()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->GetRider()->Enter(Who->GetRider()->FindRide());
	}
}

void UHoamatPlayerControls::OnGetOut()
{
	if (Person && !OnFoot())
	{
		Person->GetRider()->Leave();
	}
}

void UHoamatPlayerControls::OnPunch()
{
	ThrowStart = 0;
	if (AHoamatPerson* Who = OnFoot())
	{
		if (Who->GetHands()->GetCarried())
		{
			ThrowStart = GetWorld()->GetTimeSeconds();
		}
		else
		{
			Who->GetHands()->Punch();
		}
	}
}

void UHoamatPlayerControls::OnPunchEnd()
{
	AHoamatPerson* Who = OnFoot();
	if (Who && ThrowStart > 0)
	{
		// the longer the key was held, the further it flies
		Who->GetHands()->Throw(float(GetWorld()->GetTimeSeconds() - ThrowStart) / 0.8f);
	}
	ThrowStart = 0;
}

void UHoamatPlayerControls::OnShove()
{
	if (AHoamatPerson* Who = OnFoot())
	{
		Who->GetHands()->Shove();
	}
}

// ---- Prompts, until HoamatUI shows them ----

void UHoamatPlayerControls::Show(const FText& Text, float Seconds)
{
	Message = Text;
	MessageTime = Seconds;
	OnMessage.Broadcast(Text);
}

void UHoamatPlayerControls::Draw(AHUD* Hud, UCanvas* Canvas)
{
	if (!bDrawPrompts || !Hud || !Canvas || Hud->GetOwningPlayerController() != Player())
	{
		return;
	}
	const float Scale = Canvas->SizeY / 720.f;
	float Y = Canvas->SizeY * 0.7f;
	const auto Line = [&](const FString& Text, const FLinearColor& Colour)
	{
		float Width = 0;
		float Height = 0;
		Hud->GetTextSize(Text, Width, Height, GEngine->GetMediumFont(), Scale);
		Hud->DrawRect(FLinearColor(0, 0, 0, 0.45f), (Canvas->SizeX - Width) / 2 - 8 * Scale, Y - 3 * Scale, Width + 16 * Scale, Height + 6 * Scale);
		Hud->DrawText(Text, Colour, (Canvas->SizeX - Width) / 2, Y, GEngine->GetMediumFont(), Scale);
		Y += Height + 10 * Scale;
	};
	if (const AHoamatPerson* Who = OnFoot())
	{
		for (const FHoamatPrompt& Prompt : Who->GetInteractor()->GetPrompts())
		{
			const FString Key = GetKey(Prompt.Action, false).GetDisplayName(false).ToString();
			FString Text = FString::Printf(TEXT("[%s]  %s %s"), *Key, *Prompt.Verb.ToString(), *Prompt.Subject.ToString()).TrimEnd();
			if (Prompt.Held > 0)
			{
				Text += FString::Printf(TEXT("  %d %%"), FMath::RoundToInt32(Prompt.Held * 100));
			}
			Line(Text, FLinearColor::White);
		}
	}
	if (MessageTime > 0)
	{
		Line(Message.ToString(), FLinearColor(1, 0.85f, 0.5f));
	}
}

// ---- Saving ----

TArray<uint8> UHoamatPlayerControls::GetSaveData() const
{
	FHoamatPlayerSave Save;
	if (Person)
	{
		Save.Person = Person->Save();
		Save.Items = Person->GetInteractor()->Items;
		if (const UHoamatRide* In = Person->GetRider()->GetRide(); In && Person->GetRider()->GetRiding() != EHoamatRiding::Coming)
		{
			Save.bInVehicle = true;
			Save.RideId = In->Id;
			Save.Seat = Person->GetRider()->GetSeat();
			Save.Person.Feet = In->GetBase().GetLocation();
		}
	}
	TArray<uint8> Data;
	FMemoryWriter Writer(Data, true);
	FObjectAndNameAsStringProxyArchive Archive(Writer, false);
	FHoamatPlayerSave::StaticStruct()->SerializeItem(Archive, &Save, nullptr);
	return Data;
}

bool UHoamatPlayerControls::SetSaveData(const TArray<uint8>& Data)
{
	FHoamatPlayerSave Save;
	FMemoryReader Reader(Data, true);
	FObjectAndNameAsStringProxyArchive Archive(Reader, false);
	FHoamatPlayerSave::StaticStruct()->SerializeItem(Archive, &Save, nullptr);
	if (Reader.IsError() || Data.IsEmpty())
	{
		return false;
	}
	APawn* Pawn = Player()->GetPawn();
	if (Save.bInVehicle && !Person && Pawn)
	{
		// the map is new, and nobody has been in the vehicle yet
		Spawn(Pawn->GetActorTransform());
	}
	if (Save.bInVehicle && Person)
	{
		// the vehicles are loaded by their own module; this finds the one the player sat in
		for (const TWeakObjectPtr<UHoamatRide>& Each : GetWorld()->GetSubsystem<UHoamatPlayerWorld>()->Rides)
		{
			if (Each.IsValid() && Each->Id == Save.RideId && FVector::Dist(Each->GetBase().GetLocation(), Save.Person.Feet) < 300)
			{
				Person->GetInteractor()->Items = Save.Items;
				return Person->GetRider()->SitIn(Each.Get(), Save.Seat);
			}
		}
	}
	if (Save.bInVehicle && Pawn && !Cast<AHoamatPerson>(Pawn))
	{
		// the vehicle is there, but not in the list yet; he takes his seat with the next frame
		Person->GetInteractor()->Items = Save.Items;
		return true;
	}
	StartOnFoot(Save.Person.Feet, Save.Person.Yaw);
	Person->Load(Save.Person);
	Person->GetInteractor()->Items = Save.Items;
	return true;
}
