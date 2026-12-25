#include "HoamatPoser.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "HoamatHands.h"
#include "HoamatPerson.h"

namespace
{
	const TCHAR* const Ways[8] = { TEXT("Fwd"), TEXT("FwdRight"), TEXT("Right"), TEXT("BwdRight"), TEXT("Bwd"), TEXT("BwdLeft"), TEXT("Left"), TEXT("FwdLeft") };
	constexpr float CrouchDrop = 34;
	constexpr float CrouchBend = 32;

	/** Place of a bone seen from the hips, hanging on the clip alone */
	FVector FromHips(const UAnimSequence& Clip, const TCHAR* Bone, double Time)
	{
		const FReferenceSkeleton& Bones = Clip.GetSkeleton()->GetReferenceSkeleton();
		const int32 Hips = Bones.FindBoneIndex(TEXT("pelvis"));
		FTransform Out;
		for (int32 Index = Bones.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Bones.GetParentIndex(Index))
		{
			FTransform Local;
			Clip.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Time), false);
			Out = Out * Local;
			if (Index == Hips)
			{
				// the turn of the hips counts, their place does not
				return Out.GetLocation() - Local.GetLocation();
			}
		}
		return FVector::ZeroVector;
	}
}

FHoamatStride FHoamatPoser::Measure(const UAnimSequence* Clip)
{
	FHoamatStride Out;
	Out.Clip = Clip;
	if (!Clip)
	{
		return Out;
	}
	Out.Length = FMath::Max(0.1f, Clip->GetPlayLength());
	FTransform From;
	FTransform To;
	Clip->GetBoneTransform(From, FSkeletonPoseBoneIndex(0), FAnimExtractContext(0.0), false);
	Clip->GetBoneTransform(To, FSkeletonPoseBoneIndex(0), FAnimExtractContext(double(Out.Length)), false);
	const FVector Way = (To.GetLocation() - From.GetLocation()) * FVector(1, 1, 0);
	Out.Speed = Way.Size() / Out.Length;
	const FVector Ahead = Way.IsNearlyZero(1) ? FVector(0, 1, 0) : Way.GetSafeNormal();
	double Best = -UE_BIG_NUMBER;
	constexpr int32 Samples = 48;
	for (int32 Sample = 0; Sample < Samples; ++Sample)
	{
		const double Time = Out.Length * Sample / Samples;
		const double Lead = (FromHips(*Clip, TEXT("foot_l"), Time) - FromHips(*Clip, TEXT("foot_r"), Time)) | Ahead;
		if (Lead > Best)
		{
			Best = Lead;
			Out.Phase = float(Sample) / Samples;
		}
	}
	UE_LOG(LogTemp, Verbose, TEXT("Clip %s: %.2f s, %.0f cm/s, left foot in front at %.2f by %.0f cm"), *Clip->GetName(), Out.Length, Out.Speed, Out.Phase, Best);
	return Out;
}

void FHoamatPoser::Load(TArray<TObjectPtr<UObject>>& Keep)
{
	const auto Find = [&Keep](const FString& Role) -> const UAnimSequence*
	{
		const FString* Path = FHoamatPlayerSettings::Get().Clips.Find(*Role);
		UAnimSequence* Clip = Path ? LoadObject<UAnimSequence>(nullptr, **Path) : nullptr;
		if (!Clip)
		{
			UE_LOG(LogTemp, Warning, TEXT("No clip for %s"), *Role);
			return nullptr;
		}
		Keep.Add(Clip);
		return Clip;
	};
	Idle = Find(TEXT("Idle"));
	JumpUp = Find(TEXT("Jump"));
	Fall = Find(TEXT("Fall"));
	for (int32 Way = 0; Way < 8; ++Way)
	{
		Walks[Way] = Measure(Find(FString(TEXT("Walk")) + Ways[Way]));
		Jogs[Way] = Measure(Find(FString(TEXT("Jog")) + Ways[Way]));
	}
}

void FHoamatPoser::Land(float Speed)
{
	DipSpeed -= FMath::Clamp(Speed * 0.45f, 0.f, 380.f);
}

void FHoamatPoser::PlaceFeet(const AHoamatPerson& Person, float DeltaSeconds, bool bGrounded)
{
	const USkeletalMeshComponent* Shape = Person.GetMesh();
	const FVector Base = Person.GetBodyLocation() - FVector(0, 0, 2);
	const FQuat ToPerson = Person.GetActorQuat().Inverse();
	float Wanted[2] = { 0, 0 };
	FVector WantedNormal[2] = { FVector::UpVector, FVector::UpVector };
	if (bGrounded)
	{
		FCollisionQueryParams Query(NAME_None, true, &Person);
		const FCollisionResponseParams Response(Person.GetCapsuleComponent()->GetCollisionResponseToChannels());
		for (int32 Foot = 0; Foot < 2; ++Foot)
		{
			const FVector At = Shape->GetBoneLocation(Foot == 0 ? TEXT("ball_l") : TEXT("ball_r"));
			const FVector Heel = Shape->GetBoneLocation(Foot == 0 ? TEXT("foot_l") : TEXT("foot_r"));
			const FVector Middle = (At + Heel) / 2;
			const FVector Top(Middle.X, Middle.Y, Base.Z + 45);
			FHitResult Hit;
			if (Person.GetWorld()->SweepSingleByChannel(Hit, Top, Top - FVector(0, 0, 100), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(4), Query, Response) && !Hit.bStartPenetrating)
			{
				Wanted[Foot] = FMath::Clamp<float>(Hit.ImpactPoint.Z - Base.Z, -45, 40);
				if (Hit.ImpactNormal.Z > 0.6f)
				{
					WantedNormal[Foot] = ToPerson.RotateVector(Hit.ImpactNormal);
				}
			}
		}
	}
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		Lift[Foot] = bCut ? Wanted[Foot] : FMath::FInterpTo(Lift[Foot], Wanted[Foot], DeltaSeconds, 16);
		Normal[Foot] = bCut ? WantedNormal[Foot] : FMath::VInterpTo(Normal[Foot], WantedNormal[Foot], DeltaSeconds, 12).GetSafeNormal();
	}
	// the hips go down so that the lower foot reaches the ground, or up a little with both feet
	const float Lowest = FMath::Clamp(FMath::Min(Lift[0], Lift[1]), -40.f, 12.f);
	Drop = bCut ? Lowest : FMath::FInterpTo(Drop, Lowest, DeltaSeconds, 12);
}

FHoamatStance FHoamatPoser::ClimbStance(const AHoamatPerson& Person) const
{
	const FHoamatPlayerSettings& Settings = FHoamatPlayerSettings::Get();
	const UHoamatPersonMovement& Movement = *Person.GetPersonMovement();
	const FHoamatLedge& Ledge = Movement.GetLedge();
	const float Alpha = Movement.GetClimbProgress();
	const FVector Feet = Person.GetBodyLocation();
	const auto Seen = [&](const FVector& World) { return Person.GetActorQuat().UnrotateVector(World - Feet); };
	const FVector Side = FVector::UpVector ^ Ledge.Into;
	const FVector Edge = Ledge.Edge + Ledge.Into * 6 + FVector(0, 0, 4);

	if (Ledge.Kind == EHoamatClimb::Vault)
	{
		FHoamatStance Out = Settings.Stance(TEXT("vault"));
		// the left hand holds the wall until the body is over
		const float Leave = FMath::SmoothStep(0.55f, 0.75f, Alpha);
		Out.HandL = FMath::Lerp(Seen(Edge - Side * 28), Out.HandL, Leave);
		// the legs swing through and reach for the ground
		const float Swing = FMath::SmoothStep(0.f, 1.f, Alpha);
		Out.FootL += FVector(FMath::Lerp(-38.f, 6.f, Swing), 0, -26 * Leave);
		Out.FootR += FVector(FMath::Lerp(-30.f, 4.f, Swing), 0, -30 * Leave);
		return Out;
	}

	const float Up = FMath::SmoothStep(0.15f, 0.7f, Alpha);
	const float Over = FMath::SmoothStep(0.6f, 0.95f, Alpha);
	FHoamatStance Out = FHoamatStance::Mix(Settings.Stance(TEXT("climbHang")), Settings.Stance(TEXT("climbPush")), Up);
	Out.HandL = FMath::Lerp(Seen(Edge - Side * 24), Out.HandL, Over);
	Out.HandR = FMath::Lerp(Seen(Edge + Side * 24), Out.HandR, Over);
	// first the right foot finds the edge, then the left one follows
	const FVector OnTop = Ledge.Edge + Ledge.Into * 20 + FVector(0, 0, 9);
	const FVector AtWall = Ledge.Edge - Ledge.Into * 14;
	const float WallZ = FMath::Max<float>(Feet.Z + 12, Ledge.Edge.Z - 75);
	const float Right = FMath::SmoothStep(0.35f, 0.6f, Alpha);
	const float Left = FMath::SmoothStep(0.65f, 0.95f, Alpha);
	const FVector Start = FVector(AtWall.X, AtWall.Y, WallZ);
	Out.FootR = Seen(FMath::Lerp(Start, OnTop, Right) + Side * 13);
	Out.FootL = Seen(FMath::Lerp(Start - FVector(0, 0, 15), OnTop, Left) - Side * 13);
	return Out;
}

void FHoamatPoser::Update(AHoamatPerson& Person, float DeltaSeconds, FHoamatBodyInput& Out)
{
	const UHoamatPersonMovement& Movement = *Person.GetPersonMovement();
	const EHoamatPersonState State = Person.GetPersonState();
	const bool bOnFoot = State == EHoamatPersonState::OnFoot;
	const bool bClimbing = Movement.IsClimbing();
	const bool bFalling = bOnFoot && Movement.IsFalling();
	const bool bSliding = bOnFoot && Movement.IsSliding();
	const FVector Velocity = bOnFoot && !bClimbing ? Person.GetActorQuat().UnrotateVector(Person.GetVelocity()) : FVector::ZeroVector;
	const float Speed = bFalling || bSliding ? 0 : Velocity.Size2D();
	const auto Ease = [&](float& Value, float Target, float Rate) { Value = bCut ? Target : FMath::FInterpTo(Value, Target, DeltaSeconds, Rate); };
	Time += DeltaSeconds;
	Out.Clips.Reset();

	// ---- legs: idle, eight directions of walking and jogging, all in the same step
	Ease(Moving, FMath::Clamp(Speed / 70, 0.f, 1.f), 10);
	const float Angle = Speed > 5 ? FMath::RadiansToDegrees(FMath::Atan2(Velocity.Y, Velocity.X)) : 0;
	const float Sector = FMath::Fmod(Angle / 45 + 8, 8.f);
	const int32 First = FMath::FloorToInt32(Sector) % 8;
	const int32 Second = (First + 1) % 8;
	const float Turn = FMath::Frac(Sector);
	const float WalkSpeed = FMath::Lerp(Walks[First].Speed, Walks[Second].Speed, Turn);
	const float JogSpeed = FMath::Lerp(Jogs[First].Speed, Jogs[Second].Speed, Turn);
	const float Run = JogSpeed > WalkSpeed + 1 ? FMath::Clamp((Speed - WalkSpeed) / (JogSpeed - WalkSpeed), 0.f, 1.f) : 0;
	const float WalkStride = WalkSpeed * FMath::Lerp(Walks[First].Length, Walks[Second].Length, Turn);
	const float JogStride = JogSpeed * FMath::Lerp(Jogs[First].Length, Jogs[Second].Length, Turn);
	// slow steps are also shorter ones
	const float Short = FMath::GetMappedRangeValueClamped(FVector2f(0, FMath::Max(1.f, WalkSpeed)), FVector2f(0.6f, 1), Speed);
	// bent knees take short steps
	const float StepSize = 1 - 0.4f * Crouch;
	const float Stride = FMath::Max(40.f, FMath::Lerp(WalkStride, JogStride, Run) * Short * StepSize);
	const float Before = Phase;
	Phase = FMath::Frac(Phase + Speed * DeltaSeconds / Stride);
	if (Speed > 20 && !bCut)
	{
		const bool bLeft = Before < 0.05f && Phase >= 0.05f;
		if (bLeft || (Before < 0.55f && Phase >= 0.55f))
		{
			Person.OnStep.Broadcast(Person, Person.GetMesh()->GetBoneLocation(bLeft ? TEXT("foot_l") : TEXT("foot_r")), Movement.GetGround().Kind, Speed);
		}
	}
	const float Ground = 1 - Air;
	const auto Step = [&](const FHoamatStride& Clip, float Weight)
	{
		if (Clip.Clip && Weight > 0.001f)
		{
			Out.Clips.Add({ Clip.Clip, FMath::Frac(Phase + Clip.Phase) * Clip.Length, Weight * Moving * StepSize * Ground });
		}
	};
	Step(Walks[First], (1 - Turn) * (1 - Run));
	Step(Walks[Second], Turn * (1 - Run));
	Step(Jogs[First], (1 - Turn) * Run);
	Step(Jogs[Second], Turn * Run);
	if (Idle)
	{
		Out.Clips.Add({ Idle, float(FMath::Fmod(Time, double(Idle->GetPlayLength()))), (1 - Moving * StepSize) * Ground });
	}

	// ---- in the air
	AirTime = bFalling ? AirTime + DeltaSeconds : 0;
	// short drops from kerbs and stairs do not count
	const bool bAir = bFalling && (AirTime > 0.12f || Person.GetVelocity().Z > 100);
	Ease(Air, bAir ? 1 : 0, bAir ? 12 : 9);
	if (Air > 0.001f)
	{
		const bool bJump = JumpUp && Person.GetVelocity().Z > -50;
		if (bJump)
		{
			Out.Clips.Add({ JumpUp, FMath::Min(AirTime, JumpUp->GetPlayLength() - 0.01f), Air });
		}
		else if (Fall)
		{
			Out.Clips.Add({ Fall, float(FMath::Fmod(Time, double(Fall->GetPlayLength()))), Air });
		}
	}

	// ---- weight: knees give way after a landing like a damped spring
	const float Pull = -Dip * 160 - DipSpeed * 19;
	DipSpeed += Pull * FMath::Min(DeltaSeconds, 0.03f);
	Dip = FMath::Clamp(Dip + DipSpeed * FMath::Min(DeltaSeconds, 0.03f), -48.f, 3.f);

	const float Yaw = Person.GetActorRotation().Yaw;
	const float Rate = DeltaSeconds > 0 && !bCut ? FMath::FindDeltaAngleDegrees(LastYaw, Yaw) / DeltaSeconds : 0;
	const float Gain = DeltaSeconds > 0 && !bCut ? (Speed - LastSpeed) / DeltaSeconds : 0;
	LastYaw = Yaw;
	LastSpeed = Speed;
	const float Uphill = bOnFoot ? Movement.GetSlope() : 0;
	const float Sprinting = FMath::Clamp((Speed - 420) / 230, 0.f, 1.f);
	Ease(LeanForward, FMath::Clamp(Gain * 0.012f, -9.f, 11.f) + Sprinting * 11 + FMath::Clamp(Uphill * 28, -8.f, 16.f) * Moving, 6);
	// leaning into the curve: the tangent of the angle is speed times turning rate by gravity
	const float Curve = FMath::RadiansToDegrees(FMath::Atan(Speed * FMath::DegreesToRadians(Rate) / 980));
	Ease(LeanRight, FMath::Clamp(Curve * 0.7f, -16.f, 16.f), 6);

	Ease(Crouch, Movement.IsCrouching() ? 1 : 0, 9);
	const bool bStands = bOnFoot && !bClimbing && !bFalling && !bSliding;
	PlaceFeet(Person, DeltaSeconds, bStands);

	Out.PelvisMove = FVector(Crouch * -6, 0, Drop + Dip - Crouch * CrouchDrop);
	Out.LeanForward = LeanForward - Dip * 0.35f;
	Out.LeanRight = LeanRight;
	Out.Spine = Crouch * CrouchBend;
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		Out.FootLift[Foot] = Lift[Foot];
		Out.FootNormal[Foot] = Normal[Foot];
	}

	// ---- the capsule jumps up steps, the body goes up smoothly
	const float Z = Person.GetBodyLocation().Z;
	if (bCut || !bStands)
	{
		StepOffset = bCut ? 0 : FMath::FInterpTo(StepOffset, 0, DeltaSeconds, 14);
	}
	else
	{
		// what a slope explains is no step
		const float Explained = Speed * DeltaSeconds * Uphill;
		const float Jump = Z - LastZ - Explained;
		StepOffset = FMath::Clamp(StepOffset - (FMath::Abs(Jump) > 2 ? Jump : 0), -38.f, 38.f);
		StepOffset = FMath::FInterpTo(StepOffset, 0, DeltaSeconds, 11);
	}
	LastZ = Z;

	// ---- poses from targets
	Ease(Slide, bSliding ? 1 : 0, 8);
	if (bClimbing)
	{
		Out.Stance = ClimbStance(Person);
		Stance = FMath::FInterpConstantTo(Stance, Movement.GetClimbProgress() > 0.85f ? 0 : 1, DeltaSeconds, 7);
		Out.StanceWeight = Stance;
	}
	else if (Person.GivenWeight > 0)
	{
		Stance = 0;
		Out.Stance = Person.GivenStance;
		Out.StanceWeight = Person.GivenWeight;
	}
	else if (Slide > 0.01f)
	{
		Stance = 0;
		Out.Stance = FHoamatPlayerSettings::Get().Stance(TEXT("slide"));
		Out.StanceWeight = Slide;
	}
	else
	{
		Stance = FMath::FInterpConstantTo(Stance, 0, DeltaSeconds, 5);
		Out.StanceWeight = Stance;
	}

	Out.Moving = Moving;
	Person.GetHands()->Pose(Out);

	// ---- head: a point somebody gave, or where the camera looks
	FRotator View = FRotator::ZeroRotator;
	if (GFrameCounter - Person.LookFrame <= 1)
	{
		View = ((Person.LookPoint - Person.GetHeadLocation()).Rotation() - Person.GetActorRotation()).GetNormalized();
	}
	else if (Person.GetController())
	{
		View = (Person.GetController()->GetControlRotation() - Person.GetActorRotation()).GetNormalized();
	}
	// nobody turns the head to things behind the back
	const float Reach = FMath::GetMappedRangeValueClamped(FVector2f(100, 140), FVector2f(1, 0), FMath::Abs(float(View.Yaw))) * (bClimbing ? 0.3f : 1);
	Ease(LookYaw, FMath::Clamp<float>(View.Yaw, -75, 75) * Reach, 6);
	Ease(LookPitch, FMath::Clamp<float>(View.Pitch, -45, 40) * Reach * 0.8f, 6);
	Out.LookYaw = LookYaw;
	Out.LookPitch = LookPitch;

	Out.HeldWeight = 0;
	if (State == EHoamatPersonState::GettingUp && Person.LyingPose.Num())
	{
		Out.Held = Person.LyingPose;
		Out.HeldWeight = 1 - FMath::SmoothStep(0.f, 0.35f, Person.StateTime / FHoamatPlayerSettings::Get().Hit.GetUpSeconds);
	}
	bCut = false;
}
