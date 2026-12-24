#include "HoamatCreatorIdle.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HoamatCharacter.h"
#include "HoamatCharacterAnim.h"
#include "HoamatCreatorStudio.h"

namespace
{
	/** A rig control of the eyes is at 1 at about this angle */
	constexpr float EyeRange = 32;

	float Tune(const TCHAR* Name, float Default)
	{
		const TSharedPtr<FJsonObject>* Idle = nullptr;
		double Value = Default;
		if (AHoamatCreatorStudio::Settings().TryGetObjectField(TEXT("idle"), Idle))
		{
			(*Idle)->TryGetNumberField(Name, Value);
		}
		return Value;
	}

	float Noise(float At)
	{
		return FMath::PerlinNoise1D(At);
	}
}

void UHoamatCreatorIdle::Build(AHoamatCharacter& Character)
{
	if (TActorIterator<AHoamatCreatorStudio>(Character.GetWorld()))
	{
		Character.SetStill(true);
	}
}

void UHoamatCreatorIdle::Tick(AHoamatCharacter& Character, float DeltaSeconds)
{
	if (!bSearched)
	{
		bSearched = true;
		TActorIterator<AHoamatCreatorStudio> It(Character.GetWorld());
		Studio = It ? *It : nullptr;
	}
	UHoamatCharacterAnim* Body = Cast<UHoamatCharacterAnim>(Character.GetBody()->GetAnimInstance());
	UHoamatCharacterAnim* Face = Cast<UHoamatCharacterAnim>(Character.GetFace()->GetAnimInstance());
	if (!Studio.IsValid() || !Body || !Face)
	{
		return;
	}
	Body->IdleTurns.Reset();
	Face->IdleControls.Reset();

	// the arms hang down, also with the life switched off
	const float Arms = Tune(TEXT("armsDown"), 0);
	if (Arms != 0 && !Body->Sequence)
	{
		Body->IdleTurns.Add(TEXT("upperarm_l"), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(Arms)));
		Body->IdleTurns.Add(TEXT("upperarm_r"), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-Arms)));
	}
	if (!Studio->bIdleLife)
	{
		return;
	}
	Time += DeltaSeconds;

	// look: toward the camera while the face is turned to it, otherwise straight ahead
	FVector2D Toward = FVector2D::ZeroVector;
	float Weight = 0;
	const APlayerController* Player = Character.GetWorld()->GetFirstPlayerController();
	if (Player && Player->PlayerCameraManager)
	{
		const FVector Eyes = (Character.GetFace()->GetBoneLocation(TEXT("FACIAL_L_Eye")) + Character.GetFace()->GetBoneLocation(TEXT("FACIAL_R_Eye"))) / 2;
		// the person looks along +Y of the actor, +X is their left
		const FVector To = Character.GetActorTransform().InverseTransformVectorNoScale(Player->PlayerCameraManager->GetCameraLocation() - Eyes);
		const FVector2D Angles(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)), FMath::RadiansToDegrees(FMath::Atan2(To.Z, FVector2D(To.X, To.Y).Size())));
		Weight = FMath::Clamp((Tune(TEXT("lookLimit"), 50) - FMath::Abs(Angles.X)) / 15, 0.f, 1.f);
		Toward = Angles * Weight;
	}
	const float HeadShare = Tune(TEXT("headShare"), 0.35f);
	Head = FMath::Vector2DInterpTo(Head, FVector2D(FMath::Clamp(Toward.X * HeadShare, -9., 9.), FMath::Clamp(Toward.Y * HeadShare, -5., 5.)), DeltaSeconds, 2.5f);

	NextGlance -= DeltaSeconds;
	if (NextGlance <= 0)
	{
		// mostly back to the middle, now and then away from it
		const bool bAway = FMath::FRand() < 0.4f;
		const float Far = bAway ? Tune(TEXT("glance"), 7) : 1.2f;
		Glance = FVector2D(FMath::FRandRange(-Far, Far), FMath::FRandRange(-Far, Far) * 0.45f);
		NextGlance = bAway ? FMath::FRandRange(0.5f, 1.2f) : FMath::FRandRange(1.2f, 3.2f);
	}
	// eyes jump, they do not glide
	GlanceNow = FMath::Vector2DInterpTo(GlanceNow, Glance, DeltaSeconds, 30);
	const FVector2D Look = Toward - Head + GlanceNow;
	const FVector2D Eye(FMath::Clamp(Look.X / EyeRange, -0.7, 0.7), FMath::Clamp(Look.Y / EyeRange, -0.5, 0.5));
	for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
	{
		const auto Set = [Face, Side](const TCHAR* Control, float Value)
		{
			Face->IdleControls.Add(FName(*FString::Printf(TEXT("CTRL_expressions_%s%s"), Control, Side)), Value);
		};
		Set(TEXT("eyeLookLeft"), FMath::Max(Eye.X, 0.));
		Set(TEXT("eyeLookRight"), FMath::Max(-Eye.X, 0.));
		Set(TEXT("eyeLookUp"), FMath::Max(Eye.Y, 0.));
		Set(TEXT("eyeLookDown"), FMath::Max(-Eye.Y, 0.));
	}

	// blink: fast down, slower up, sometimes twice
	NextBlink -= DeltaSeconds;
	if (NextBlink <= 0 && BlinkTime < 0)
	{
		BlinkTime = 0;
		NextBlink = FMath::FRand() < 0.12f ? 0.35f : FMath::FRandRange(Tune(TEXT("blinkMin"), 2.2f), Tune(TEXT("blinkMax"), 5.5f));
	}
	if (BlinkTime >= 0)
	{
		const float Closed = BlinkTime < 0.07f ? BlinkTime / 0.07f : BlinkTime < 0.11f ? 1 : 1 - (BlinkTime - 0.11f) / 0.13f;
		Face->IdleControls.Add(TEXT("CTRL_expressions_eyeBlinkL"), FMath::Clamp(Closed, 0.f, 1.f));
		Face->IdleControls.Add(TEXT("CTRL_expressions_eyeBlinkR"), FMath::Clamp(Closed, 0.f, 1.f));
		BlinkTime += DeltaSeconds;
		if (BlinkTime > 0.24f)
		{
			BlinkTime = -1;
		}
	}

	// breathing: the chest lifts and the shoulders rise a little, the neck keeps the head level
	const float Cycle = FMath::Frac(Time / Tune(TEXT("breathSeconds"), 4.4f));
	const float Breath = Cycle < 0.42f ? 0.5f - 0.5f * FMath::Cos(PI * Cycle / 0.42f) : 0.5f + 0.5f * FMath::Cos(PI * (Cycle - 0.42f) / 0.58f);
	const float Deep = Tune(TEXT("breathDegrees"), 0.9f) * Breath;
	const auto Turn = [Body](const TCHAR* Bone, const FVector& Axis, float Degrees)
	{
		FQuat& Delta = Body->IdleTurns.FindOrAdd(Bone, FQuat::Identity);
		Delta = FQuat(Axis, FMath::DegreesToRadians(Degrees)) * Delta;
	};
	Turn(TEXT("spine_04"), FVector::XAxisVector, Deep);
	Turn(TEXT("spine_05"), FVector::XAxisVector, Deep * 0.6f);
	Turn(TEXT("neck_01"), FVector::XAxisVector, -Deep * 1.2f);
	Turn(TEXT("clavicle_l"), FVector::YAxisVector, -Deep);
	Turn(TEXT("clavicle_r"), FVector::YAxisVector, Deep);

	// head: slow drift and part of the way to the camera
	const float Sway = Tune(TEXT("headDegrees"), 1.6f);
	const float Side = Head.X + Noise(Time * 0.23f) * Sway * 2;
	const float Nod = Head.Y + Noise(Time * 0.19f + 17) * Sway;
	for (const TCHAR* Bone : { TEXT("neck_02"), TEXT("head") })
	{
		Turn(Bone, FVector::ZAxisVector, -Side / 2);
		Turn(Bone, FVector::XAxisVector, Nod / 2);
		Turn(Bone, FVector::YAxisVector, Noise(Time * 0.13f + 41) * Sway / 2);
	}
}
