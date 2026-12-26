#include "HoamatPersonCamera.h"

#include "Engine/World.h"
#include "HoamatPerson.h"
#include "HoamatPersonMovement.h"

UHoamatPersonCamera::UHoamatPersonCamera()
{
	bUsePawnControlRotation = false;
	bConstrainAspectRatio = false;
}

void UHoamatPersonCamera::GetCameraView(float DeltaTime, FMinimalViewInfo& Out)
{
	const AHoamatPerson* Person = Cast<AHoamatPerson>(GetOwner());
	const FHoamatCameraSettings& Settings = FHoamatPlayerSettings::Get().Camera;
	if (!Person)
	{
		Super::GetCameraView(DeltaTime, Out);
		return;
	}
	const FRotator Turn = Person->GetViewRotation();
	const UHoamatPersonMovement* Movement = Person->GetPersonMovement();
	const bool bInside = bFirstPerson && !Person->IsDown();
	const float Fast = FMath::Clamp<float>((Person->GetVelocity().Size2D() - 400) / 200, 0, 1);

	const float WantedInside = bInside ? 1 : 0;
	const float WantedShoulder = bLeftShoulder ? -1 : 1;
	const float WantedView = FMath::Lerp(Settings.FieldOfView, Settings.SprintFieldOfView, Fast);
	const float WantedEye = Movement->IsCrouching() ? Settings.CrouchEyeHeight : Settings.EyeHeight;
	const FVector Feet = Person->GetBodyLocation();
	if (bCut)
	{
		Inside = WantedInside;
		Shoulder = WantedShoulder;
		View = WantedView;
		EyeHeight = WantedEye;
		PivotZ = Feet.Z;
		Distance = Settings.Distance;
		HeadSway = FVector::ZeroVector;
		Talk = TalkFace ? 1 : 0;
	}
	const float Seconds = FMath::Max(0.01f, Settings.SwitchSeconds);
	Inside = FMath::FInterpConstantTo(Inside, WantedInside, DeltaTime, 1 / Seconds);
	Shoulder = FMath::FInterpTo(Shoulder, WantedShoulder, DeltaTime, 7);
	View = FMath::FInterpTo(View, WantedView, DeltaTime, 4);
	EyeHeight = FMath::FInterpTo(EyeHeight, WantedEye, DeltaTime, 8);
	// steps and kerbs must not shake the picture, but falls and jumps are followed closely
	PivotZ = Movement->IsFalling() ? Feet.Z : FMath::FInterpTo(PivotZ, Feet.Z, DeltaTime, 14);
	PivotZ = FMath::Clamp<float>(PivotZ, Feet.Z - 40, Feet.Z + 40);
	bCut = false;

	const FVector Middle(Feet.X, Feet.Y, PivotZ);
	const FQuat Look = Turn.Quaternion();
	const FQuat Level = FRotator(0, Turn.Yaw, 0).Quaternion();

	FCollisionQueryParams Query(NAME_None, false, Person);
	Person->AddCameraIgnores(Query);
	const FCollisionShape Probe = FCollisionShape::MakeSphere(Settings.ProbeRadius);
	const auto Sweep = [&](const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		if (!GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Camera, Probe, Query))
		{
			return 1.f;
		}
		return Hit.bStartPenetrating ? 0.f : Hit.Time;
	};

	// over the shoulder: from the head to the side, then back
	const FVector Head = Middle + FVector(0, 0, EyeHeight + Settings.PivotAbove);
	const FVector Side = Level.RotateVector(FVector(0, Settings.Shoulder * Shoulder, 0));
	const FVector Pivot = Head + Side * Sweep(Head, Head + Side);
	const float Length = FMath::Lerp(Settings.Distance, Settings.SprintDistance, Fast);
	const float Room = Length * Sweep(Pivot, Pivot - Look.GetForwardVector() * Length);
	// in at once, out slowly
	Distance = Room < Distance ? Room : FMath::FInterpTo(Distance, Room, DeltaTime, 4);
	const FVector Outer = Pivot - Look.GetForwardVector() * Distance;

	// from the eyes, with a part of the movement of the head
	const FVector Eyes = Middle + FVector(0, 0, EyeHeight) + Level.RotateVector(FVector(Settings.EyeForward, 0, 0));
	const FVector Sway = (Person->GetHeadLocation() - (Middle + FVector(0, 0, EyeHeight))).GetClampedToMaxSize(45);
	HeadSway = FMath::VInterpTo(HeadSway, Sway * Settings.HeadMotion, DeltaTime, 12);
	const FVector Inner = Eyes + HeadSway;

	const float Alpha = FMath::SmoothStep(0.f, 1.f, Inside);
	Out.Location = FMath::Lerp(Outer, Inner, Alpha);
	Out.Rotation = Turn;
	Out.FOV = FMath::Lerp(View, Settings.FirstPersonFieldOfView, Alpha);
	// in a talk: close behind the shoulder, the face of the other above the window with the answers
	Talk = FMath::FInterpConstantTo(Talk, TalkFace ? 1 : 0, DeltaTime, 1 / Seconds);
	if (TalkFace)
	{
		LastFace = *TalkFace;
	}
	if (Talk > 0)
	{
		const FVector Mine = Middle + FVector(0, 0, EyeHeight);
		const FVector Way = (LastFace - Mine).GetSafeNormal2D();
		const FVector Across(-Way.Y, Way.X, 0);
		const auto Place = [&](float Sign)
		{
			const FVector Wanted = Mine - Way * 75 + Across * Sign * 82 + FVector(0, 0, 8);
			return Mine + (Wanted - Mine) * Sweep(Mine, Wanted);
		};
		FVector Shot = Place(Shoulder < 0 ? -1 : 1);
		if (FVector::Dist2D(Shot, Mine) < 60)
		{
			Shot = Place(Shoulder < 0 ? 1 : -1);	// a wall on this side
		}
		FRotator Aim = (LastFace - Shot).Rotation();
		Aim.Pitch -= 7;
		const float Part = FMath::SmoothStep(0.f, 1.f, Talk);
		Out.Location = FMath::Lerp(Out.Location, Shot, Part);
		Out.Rotation = FQuat::Slerp(Out.Rotation.Quaternion(), Aim.Quaternion(), Part).Rotator();
		Out.FOV = FMath::Lerp(Out.FOV, 55.f, Part);
	}
	Out.bConstrainAspectRatio = false;
	Out.ProjectionMode = ECameraProjectionMode::Perspective;
	Out.PerspectiveNearClipPlane = Alpha > 0.5f ? 4 : -1;
	Out.PostProcessBlendWeight = 0;
	SetWorldLocationAndRotation(Out.Location, Out.Rotation);
}
