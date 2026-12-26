#include "HoamatPeoplePoses.h"

namespace
{
	constexpr float SeatHeight = 45;
	/** Seats above this are bar stools */
	constexpr float HighSeat = 60;

	bool IsAny(FName Word, std::initializer_list<const TCHAR*> List)
	{
		for (const TCHAR* Each : List)
		{
			if (Word == Each)
			{
				return true;
			}
		}
		return false;
	}

	FPeopleStance Sitting(float Height, float Size)
	{
		FPeopleStance S;
		S.Legs = 1;
		S.Hips = FVector(0, 0, (Height + 5) / Size);
		S.HipsPitch = 6;
		S.Spine = 4;
		S.KneesOut = 0.25f;
		const bool bHigh = Height > HighSeat;
		for (int32 i = 0; i < 2; ++i)
		{
			const float Out = i == 0 ? -1 : 1;
			S.Foot[i] = bHigh ? FVector(32, Out * 14, S.Hips.Z - 48) : FVector(42, Out * 12, FMath::Max(9.f, S.Hips.Z - 52));
			S.Hand[i] = FVector(26, Out * 12, 12);
			S.Arm[i] = 1;
		}
		return S;
	}
}

void FPeopleStance::MixTo(const FPeopleStance& O, float Part)
{
	Hips = FMath::Lerp(Hips, O.Hips, Part);
	HipsPitch = FMath::Lerp(HipsPitch, O.HipsPitch, Part);
	Spine = FMath::Lerp(Spine, O.Spine, Part);
	Neck = FMath::Lerp(Neck, O.Neck, Part);
	KneesOut = FMath::Lerp(KneesOut, O.KneesOut, Part);
	ElbowsOut = FMath::Lerp(ElbowsOut, O.ElbowsOut, Part);
	Legs = FMath::Lerp(Legs, O.Legs, Part);
	for (int32 i = 0; i < 2; ++i)
	{
		Hand[i] = FMath::Lerp(Hand[i], O.Hand[i], Part);
		Foot[i] = FMath::Lerp(Foot[i], O.Foot[i], Part);
		Arm[i] = FMath::Lerp(Arm[i], O.Arm[i], Part);
	}
}

FPeopleStance PeoplePoses::Of(FName Gesture, FName SpotKind, float Time, float Size, float Seat, bool bMoving)
{
	const bool bBar = SpotKind == TEXT("stand_bar");
	const bool bSits = !bMoving && Gesture != TEXT("kneel") && Gesture != TEXT("sleep")
		&& (IsAny(SpotKind, { TEXT("sit"), TEXT("sit_table"), TEXT("desk"), TEXT("pupil"), TEXT("tractor"), TEXT("pray") }) || (bBar && Seat > HighSeat));
	const bool bTable = bSits && (bBar || IsAny(SpotKind, { TEXT("sit_table"), TEXT("desk"), TEXT("pupil") }));

	FPeopleStance A = bSits ? Sitting(Seat > 0 ? Seat : SeatHeight, Size) : FPeopleStance();
	if (bTable)
	{
		A.Hand[0] = FVector(34, -15, 27);
		A.Hand[1] = FVector(34, 15, 27);
		A.Spine = 9;
	}
	else if (bBar && !bMoving)
	{
		// one lower arm on the bar
		A.Hand[0] = FVector(36, -8, 18);
		A.Arm[0] = 1;
		A.Spine = 7;
	}
	FPeopleStance B = A;
	/** Seconds from A to B and back */
	float Seconds = 2;
	const auto Both = [&A, &B](int32 i, const FVector& At) { A.Hand[i] = B.Hand[i] = At; A.Arm[i] = B.Arm[i] = 1; };
	const auto Between = [&A, &B](int32 i, const FVector& From, const FVector& To) { A.Hand[i] = From; B.Hand[i] = To; A.Arm[i] = B.Arm[i] = 1; };

	if (Gesture == TEXT("wave"))
	{
		Between(1, FVector(18, 34, 78), FVector(18, 54, 72));
		Seconds = 0.7f;
	}
	else if (Gesture == TEXT("phone"))
	{
		Both(1, FVector(9, 14, 62));
		A.Neck = B.Neck = 4;
	}
	else if (Gesture == TEXT("scared"))
	{
		Between(0, FVector(22, -14, 58), FVector(22, -14, 61));
		Between(1, FVector(22, 14, 58), FVector(22, 14, 61));
		A.Spine = B.Spine = 12;
		Seconds = 0.3f;
	}
	else if (Gesture == TEXT("drink") || Gesture == TEXT("eat"))
	{
		Between(1, bTable || bBar ? FVector(36, 14, bTable ? 28 : 20) : FVector(26, 16, 26), FVector(18, 5, 60));
		Seconds = Gesture == TEXT("eat") ? 4 : 11;
	}
	else if (Gesture == TEXT("write"))
	{
		Between(1, FVector(36, 8, bSits ? 27 : 16), FVector(36, 18, bSits ? 27 : 16));
		A.Spine = B.Spine = 12;
		A.Neck = B.Neck = 16;
		Seconds = 1.6f;
	}
	else if (Gesture == TEXT("read"))
	{
		Both(0, FVector(32, -10, 34));
		Both(1, FVector(32, 10, 34));
		A.Neck = B.Neck = 16;
	}
	else if (Gesture == TEXT("clap") || Gesture == TEXT("laugh"))
	{
		Between(0, FVector(28, -4, 38), FVector(26, -16, 38));
		Between(1, FVector(28, 4, 38), FVector(26, 16, 38));
		B.HipsPitch += Gesture == TEXT("laugh") ? 5 : 0;
		Seconds = 0.5f;
	}
	else if (Gesture == TEXT("talk") || Gesture == TEXT("shrug") || Gesture == TEXT("angry"))
	{
		if (!bBar)
		{
			Between(0, FVector(20, -28, 10), FVector(29, -18, 28));
		}
		Between(1, FVector(30, 16, 32), FVector(20, 29, 10));
		Seconds = Gesture == TEXT("angry") ? 0.6f : 2.4f;
	}
	else if (Gesture == TEXT("nod") || Gesture == TEXT("listen"))
	{
		B.Neck += Gesture == TEXT("nod") ? 16 : 4;
		Seconds = Gesture == TEXT("nod") ? 0.8f : 3.5f;
	}
	else if (Gesture == TEXT("point"))
	{
		Both(1, FVector(58, 16, 46));
	}
	else if (Gesture == TEXT("cook") || Gesture == TEXT("play"))
	{
		Both(0, FVector(34, -12, bSits ? 27 : 14));
		Between(1, FVector(38, 8, bSits ? 28 : 16), FVector(32, 18, bSits ? 28 : 18));
		A.Neck = B.Neck = 12;
		Seconds = 1.4f;
	}
	else if (Gesture == TEXT("hammer"))
	{
		Both(0, FVector(34, -12, 12));
		Between(1, FVector(38, 8, 14), FVector(26, 20, 50));
		A.Spine = B.Spine = 10;
		Seconds = 0.8f;
	}
	else if (Gesture == TEXT("prune"))
	{
		Both(0, FVector(38, -10, 46));
		Between(1, FVector(40, 6, 44), FVector(36, 16, 52));
		Seconds = 2.2f;
	}
	else if (Gesture == TEXT("carry"))
	{
		Both(0, FVector(30, -17, 8));
		Both(1, FVector(30, 17, 8));
		A.HipsPitch = B.HipsPitch = 3;
	}
	else if (Gesture == TEXT("umbrella"))
	{
		Both(1, FVector(22, 12, 34));
	}
	else if ((Gesture == TEXT("sweep") || Gesture == TEXT("dig")) && !bSits)
	{
		const bool bDig = Gesture == TEXT("dig");
		Between(0, FVector(18, -6, 34), FVector(bDig ? 24 : 18, bDig ? -2 : 4, bDig ? 44 : 34));
		Between(1, FVector(38, 8, 2), bDig ? FVector(34, 8, 20) : FVector(36, 30, 2));
		A.Spine = B.Spine = 14;
		A.Neck = B.Neck = 10;
	}
	else if (Gesture == TEXT("pray"))
	{
		Both(0, FVector(24, -2, bSits ? 22 : 34));
		Both(1, FVector(24, 2, bSits ? 22 : 34));
		A.Neck = 6;
		B.Neck = 12;
		Seconds = 9;
	}
	else if (Gesture == TEXT("dance"))
	{
		A.Legs = B.Legs = 1;
		A.Hips = FVector(0, -6, 90);
		B.Hips = FVector(0, 6, 90);
		Between(0, FVector(22, -24, 26), FVector(16, -34, 40));
		Between(1, FVector(16, 34, 40), FVector(22, 24, 26));
		Seconds = 1;
	}

	// whole-body work, only at the spot
	if (!bMoving && !bSits)
	{
		if (Gesture == TEXT("kneel"))
		{
			A.Legs = 1;
			A.Hips = FVector(-6, 0, 50);
			A.HipsPitch = -12;
			A.Spine = 20;
			A.Foot[0] = FVector(30, -13, 9);
			A.Foot[1] = FVector(-46, 14, 14);
			A.Hand[0] = FVector(34, -14, 6);
			A.Hand[1] = FVector(34, 14, 4);
			A.Arm[0] = A.Arm[1] = 1;
			B = A;
			B.Spine += 5;
		}
		else if (Gesture == TEXT("sit"))
		{
			// on the ground
			A = Sitting(6, Size);
			A.HipsPitch = 14;
			A.Spine = 18;
			A.Foot[0] = FVector(64, -18, 9);
			A.Foot[1] = FVector(64, 18, 9);
			A.Hand[0] = FVector(-22, -32, 2);
			A.Hand[1] = FVector(-22, 32, 2);
			B = A;
		}
		else if (Gesture == TEXT("sleep"))
		{
			A.Legs = 1;
			A.Hips = FVector(0, 0, 55 / Size);
			A.HipsPitch = 88;
			A.Foot[0] = FVector(84, -10, A.Hips.Z);
			A.Foot[1] = FVector(84, 10, A.Hips.Z);
			A.Hand[0] = FVector(6, -20, 10);
			A.Hand[1] = FVector(6, 20, 10);
			A.Arm[0] = A.Arm[1] = 1;
			B = A;
		}
		else if (Gesture == TEXT("pick") || Gesture == TEXT("load"))
		{
			Both(0, FVector(32, -14, 20));
			Both(1, FVector(32, 14, 20));
			A.Legs = B.Legs = 1;
			A.Hips.Z = 92;
			B.Hips = FVector(2, 0, 50);
			B.HipsPitch = -20;
			B.Spine = 28;
			B.Hand[0] = FVector(42, -16, -8);
			B.Hand[1] = FVector(42, 16, -8);
			B.Foot[0] = FVector(12, -16, 9);
			B.Foot[1] = FVector(12, 16, 9);
			B.KneesOut = 0.4f;
			Seconds = 5;
		}
	}
	float Part = 0.5f - 0.5f * FMath::Cos(2 * UE_PI * Time / Seconds);
	if (Gesture == TEXT("drink"))
	{
		// the glass stands most of the time
		Part = FMath::SmoothStep(0.75f, 0.98f, Part);
	}
	A.MixTo(B, Part);
	return A;
}

EPeopleProp PeoplePoses::PropOf(FName Gesture, FName SpotKind)
{
	return Gesture == TEXT("drink") ? EPeopleProp::Glass
		: Gesture == TEXT("phone") ? EPeopleProp::Phone
		: Gesture == TEXT("read") ? EPeopleProp::Book
		: Gesture == TEXT("sweep") ? EPeopleProp::Broom
		: Gesture == TEXT("dig") ? EPeopleProp::Hoe
		: Gesture == TEXT("hammer") ? EPeopleProp::Hammer
		: Gesture == TEXT("umbrella") ? EPeopleProp::Umbrella
		: Gesture == TEXT("carry") || (Gesture == TEXT("load") && !SpotKind.IsNone()) ? EPeopleProp::Box : EPeopleProp::None;
}

FVector PeoplePoses::Joint(const FVector& Root, FVector& End, float Upper, float Lower, const FVector& Pole)
{
	const FVector Along = (End - Root).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
	const float Length = FMath::Clamp(FVector::Dist(Root, End), FMath::Abs(Upper - Lower) + 1, (Upper + Lower) * 0.995f);
	End = Root + Along * Length;
	const float Part = (Upper * Upper - Lower * Lower + Length * Length) / (2 * Length);
	const FVector Side = FVector::VectorPlaneProject(Pole, Along).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	return Root + Along * Part + Side * FMath::Sqrt(FMath::Max(0.f, Upper * Upper - Part * Part));
}
