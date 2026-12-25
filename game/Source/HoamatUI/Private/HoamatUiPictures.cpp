#include "HoamatUiPictures.h"

#include "Dom/JsonObject.h"
#include "HoamatUiText.h"
#include "HoamatVehicleData.h"

namespace
{
	/** The peaks are a little higher than in reality, or they would look flat on a wide screen */
	constexpr float Exaggeration = 1.5f;
	constexpr float Horizon = 0.66f;

	struct FSkyline
	{
		float Angle = 57;
		/** Slopes to the horizon, near to far */
		TArray<TArray<float>> Layers;
		/** The highest of all layers, from 0 to 1 */
		TArray<float> Ridge;

		FSkyline()
		{
			const TSharedPtr<FJsonObject> Data = HoamatUi::LoadJson(TEXT("UI/skyline.json"));
			const TArray<TSharedPtr<FJsonValue>>* List;
			if (!Data->TryGetArrayField(TEXT("layers"), List) || List->IsEmpty())
			{
				return;
			}
			const TArray<TSharedPtr<FJsonValue>>& Angles = Data->GetArrayField(TEXT("angles"));
			Angle = Angles[1]->AsNumber() - Angles[0]->AsNumber();
			for (const TSharedPtr<FJsonValue>& Layer : *List)
			{
				TArray<float>& Slopes = Layers.AddDefaulted_GetRef();
				for (const TSharedPtr<FJsonValue>& Value : Layer->AsArray())
				{
					Slopes.Add(Value->AsNumber() / 10000);
				}
			}
			for (int32 Index = 0; Index < Layers[0].Num(); Index += 2)
			{
				Ridge.Add(Highest(Index));
			}
			const float Low = FMath::Min(Ridge);
			const float High = FMath::Max(Ridge);
			for (float& Value : Ridge)
			{
				Value = (Value - Low) / (High - Low);
			}
		}

		float Highest(int32 Index) const
		{
			float Out = -1;
			for (const TArray<float>& Layer : Layers)
			{
				Out = FMath::Max(Out, Layer[Index]);
			}
			return Out;
		}

		static const FSkyline& Get()
		{
			static const FSkyline Skyline;
			return Skyline;
		}
	};

	FLinearColor Rgb(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B));
	}

	float TorqueAt(const UHoamatVehicleData& Vehicle, float Rpm)
	{
		const TArray<FVector2D>& Curve = Vehicle.TorqueCurve;
		if (Curve.IsEmpty())
		{
			return 0;
		}
		if (Rpm <= Curve[0].X)
		{
			return Curve[0].Y * (0.35f + 0.65f * Rpm / FMath::Max(Curve[0].X, 1.));
		}
		for (int32 Index = 1; Index < Curve.Num(); ++Index)
		{
			if (Rpm <= Curve[Index].X)
			{
				const float A = (Rpm - Curve[Index - 1].X) / (Curve[Index].X - Curve[Index - 1].X);
				return FMath::Lerp(Curve[Index - 1].Y, Curve[Index].Y, (A + A * A * (3 - 2 * A)) / 2);
			}
		}
		return Curve.Last().Y;
	}
}

void HoamatPictures::Sky(FHoamatPainter& P, float Dusk, bool bPeakNames, float MenuRight, float MenuTop)
{
	const FSkyline& Skyline = FSkyline::Get();
	const FVector2f Size = P.Size;
	P.Box(FVector2f::ZeroVector, Size, Rgb(17, 16, 15), false);
	const auto Mix = [Dusk](const FLinearColor& A, const FLinearColor& B) { return FMath::Lerp(A, B, Dusk); };
	const float SkyEnd = Size.Y * 0.72f;
	P.Fade(FVector2f::ZeroVector, FVector2f(Size.X, SkyEnd), {
		FSlateGradientStop(FVector2D(0, 0), Mix(Rgb(28, 30, 38), Rgb(34, 31, 40))),
		FSlateGradientStop(FVector2D(0, SkyEnd * 0.55), Mix(Rgb(66, 66, 76), Rgb(104, 74, 76))),
		FSlateGradientStop(FVector2D(0, SkyEnd), Mix(Rgb(120, 116, 118), Rgb(226, 164, 124))) }, true);
	if (Skyline.Layers.IsEmpty())
	{
		return;
	}
	static const FLinearColor Warm[] = { Rgb(34, 30, 29), Rgb(46, 40, 38), Rgb(60, 50, 47), Rgb(78, 61, 56), Rgb(104, 74, 64), Rgb(158, 96, 76), Rgb(186, 112, 88), Rgb(192, 132, 110) };
	static const FLinearColor Cold[] = { Rgb(34, 32, 33), Rgb(44, 43, 45), Rgb(56, 55, 58), Rgb(68, 67, 71), Rgb(80, 80, 85), Rgb(92, 93, 99), Rgb(104, 105, 111), Rgb(112, 113, 119) };
	const FLinearColor Near = Rgb(17, 16, 15);
	const int32 Count = Skyline.Layers[0].Num();
	const float Scale = Size.X / (2 * FMath::Tan(FMath::DegreesToRadians(Skyline.Angle / 2))) * Exaggeration;
	const float Base = Size.Y * Horizon;
	for (int32 Index = Skyline.Layers.Num() - 1; Index >= 0; --Index)
	{
		TArray<FVector2f> Line;
		Line.Reserve(Count);
		for (int32 At = 0; At < Count; ++At)
		{
			Line.Emplace(At * Size.X / (Count - 1), Base - Skyline.Layers[Index][At] * Scale);
		}
		const int32 Tone = FMath::Min<int32>(Index, UE_ARRAY_COUNT(Warm) - 1);
		const FLinearColor Colour = Mix(Cold[Tone], Warm[Tone]);
		P.Below(Line, Size.Y, Colour, FMath::Lerp(Colour, Near, Index < 3 ? 0.9f : 0.7f), Base - Size.Y * 0.2f, Size.Y * 0.98f);
		P.Lines(Line, Colour, 1.5f);
	}
	if (!bPeakNames)
	{
		return;
	}
	struct FPeak { float At; const TCHAR* Name; int32 Height; };
	for (const FPeak& Peak : { FPeak{ 0.292f, TEXT("peak.schlern"), 2563 }, FPeak{ 0.557f, TEXT("peak.rosengarten"), 2981 }, FPeak{ 0.955f, TEXT("peak.latemar"), 2842 } })
	{
		const int32 Middle = FMath::RoundToInt32(Peak.At * (Count - 1));
		int32 Top = Middle;
		for (int32 Index = FMath::Max(0, Middle - 12); Index <= FMath::Min(Count - 1, Middle + 12); ++Index)
		{
			Top = Skyline.Highest(Index) > Skyline.Highest(Top) ? Index : Top;
		}
		const FVector2f At(Top * Size.X / (Count - 1), Base - Skyline.Highest(Top) * Scale);
		if (At.X < MenuRight && At.Y > MenuTop - 10)
		{
			continue;
		}
		const float Align = At.X > Size.X - 230 ? 1 : 0;
		const HoamatUi::FColours& C = HoamatUi::Colours();
		P.Box(FVector2f(At.X - 1, At.Y - 28), FVector2f(2, 22), C.Text.CopyWithNewOpacity(0.75f), false);
		P.Text(HoamatUi::T(Peak.Name), FVector2f(At.X, At.Y - 88), HoamatUi::Font(HoamatUi::Size::Small), C.Text, Align);
		P.Text(HoamatUi::Height(Peak.Height), FVector2f(At.X, At.Y - 60), HoamatUi::Font(HoamatUi::Size::Small), C.Soft, Align);
	}
}

namespace
{
	FVector2f OnRidge(const FHoamatPainter& P, const TArray<float>& Ridge, int32 Index)
	{
		return FVector2f(Index * P.Size.X / (Ridge.Num() - 1), P.Size.Y - 4 - Ridge[Index] * (P.Size.Y - 10));
	}
}

void HoamatPictures::Ridge(FHoamatPainter& P, float Part, float Width)
{
	const TArray<float>& Ridge = FSkyline::Get().Ridge;
	const auto Run = [&](float To, const FLinearColor& Colour, float LineWidth)
	{
		TArray<FVector2f> Line;
		for (int32 Index = 0; Index < FMath::RoundToInt32(Ridge.Num() * To); ++Index)
		{
			Line.Add(OnRidge(P, Ridge, Index));
		}
		P.Lines(MoveTemp(Line), Colour, LineWidth);
	};
	Run(1, HoamatUi::Colours().Muted.CopyWithNewOpacity(0.45f), Width);
	Run(FMath::Clamp(Part, 0.f, 1.f), HoamatUi::Colours().Accent, Width + 1.4f);
}

void HoamatPictures::RidgeLight(FHoamatPainter& P, float Way, float Width)
{
	constexpr float Half = 0.1f;
	const TArray<float>& Ridge = FSkyline::Get().Ridge;
	const float Middle = FMath::Lerp(-Half, 1 + Half, Way);
	for (int32 Index = 0; Index + 1 < Ridge.Num(); ++Index)
	{
		const float Off = FMath::Abs((Index + 0.5f) / (Ridge.Num() - 1) - Middle) / Half;
		if (Off < 1)
		{
			P.Lines({ OnRidge(P, Ridge, Index), OnRidge(P, Ridge, Index + 1) }, HoamatUi::Colours().Text.CopyWithNewOpacity(FMath::Square(1 - Off)), Width);
		}
	}
}

void HoamatPictures::Fires(FHoamatPainter& P, FVector2f At, FVector2f Size, int32 Step, bool bHidden)
{
	static const FVector2f Peaks[] = { { 0.08f, 0.42f }, { 0.27f, 0.7f }, { 0.47f, 0.96f }, { 0.68f, 0.62f }, { 0.9f, 0.84f } };
	const auto Place = [&](float X, float Y) { return At + FVector2f(X * Size.X, Size.Y - Y * (Size.Y - 40)); };
	TArray<FVector2f> Line = { Place(0, 0.1f) };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Peaks); ++Index)
	{
		Line.Add(Place(Peaks[Index].X, Peaks[Index].Y));
		const bool bLast = Index + 1 == UE_ARRAY_COUNT(Peaks);
		Line.Add(bLast ? Place(1, 0.5f) : Place((Peaks[Index].X + Peaks[Index + 1].X) / 2, FMath::Min(Peaks[Index].Y, Peaks[Index + 1].Y) * 0.45f));
	}
	const HoamatUi::FColours& C = HoamatUi::Colours();
	P.Below(Line, At.Y + Size.Y, C.Rail, C.Rail, 0, 0);
	P.Lines(Line, C.Muted, 2.5f);
	const auto Flame = [&P](FVector2f Foot, float S, const FLinearColor& Colour)
	{
		// right side from the tip to the foot; the left one is a little lower, so that the flame leans
		static const FVector2f Right[] = { { 0, -30 }, { 2.4f, -23.5f }, { 6.5f, -17.5f }, { 9.7f, -11.5f }, { 10.4f, -6.5f }, { 9, -3 }, { 5, -0.3f }, { 0, 0.6f } };
		TArray<FVector2f> Shape;
		for (const FVector2f& Point : Right)
		{
			Shape.Add(Foot + Point * S);
		}
		for (int32 Index = UE_ARRAY_COUNT(Right) - 2; Index > 0; --Index)
		{
			Shape.Add(Foot + FVector2f(-Right[Index].X, Right[Index].Y * 0.88f) * S);
		}
		P.Shape(Shape, Foot + FVector2f(0, -8) * S, Colour);
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Peaks); ++Index)
	{
		const FVector2f Foot = Place(Peaks[Index].X, Peaks[Index].Y) - FVector2f(0, 2);
		if (Index >= Step)
		{
			P.Dot(Foot - FVector2f(0, 6), 5.5f, C.Muted);
			P.Dot(Foot - FVector2f(0, 6), 3.5f, C.Ink);
		}
		else if (bHidden)
		{
			Flame(Foot, 0.5f, HoamatUi::Hex(TEXT("F08A4B")));
		}
		else
		{
			for (const float Radius : { 28.f, 21.f, 14.f })
			{
				P.Dot(Foot - FVector2f(0, 12), Radius, HoamatUi::Hex(TEXT("FF9646"), 0.14f));
			}
			Flame(Foot, 1, HoamatUi::Hex(TEXT("F08A4B")));
			Flame(Foot, 0.55f, HoamatUi::Hex(TEXT("FFD58A")));
		}
	}
}

void HoamatPictures::Damage(FHoamatPainter& P, FVector2f At, FVector2f Size, const FHoamatDamageView& Damage)
{
	const HoamatUi::FColours& C = HoamatUi::Colours();
	const auto Colour = [&C](float Value) { return Value < 0.15f ? C.Muted : Value < 0.55f ? C.Gold : HoamatUi::Hex(TEXT("F0715A")); };
	const auto Width = [](float Value) { return Value < 0.15f ? 2.5f : Value < 0.55f ? 4.f : 6.f; };
	const FVector2f A = At + FVector2f(8, 7);
	const FVector2f B = At + Size - FVector2f(8, 7);
	constexpr float R = 9;
	const auto Side = [&](float Value, float X) { P.Lines({ { X, A.Y + R + 5 }, { X, B.Y - R - 5 } }, Colour(Value), Width(Value)); };
	const auto End = [&](float Value, float Y, float Inwards)
	{
		TArray<FVector2f> Line;
		for (int32 Index = 0; Index <= 12; ++Index)
		{
			const float X = Index / 6.f - 1;
			Line.Emplace((A.X + B.X) / 2 + X * ((B.X - A.X) / 2 - 1), Y + Inwards * R * FMath::Pow(FMath::Abs(X), 4));
		}
		P.Lines(MoveTemp(Line), Colour(Value), Width(Value));
	};
	Side(Damage.Left, A.X);
	Side(Damage.Right, B.X);
	End(Damage.Front, A.Y, 1);
	End(Damage.Rear, B.Y, -1);
	P.Box(FVector2f((A.X + B.X) / 2 - 7, A.Y + 12), FVector2f(14, 11), Colour(Damage.Engine), false);
}

void HoamatPictures::Engine(FHoamatPainter& P, FVector2f At, FVector2f Size, const UHoamatVehicleData& Vehicle, float Rpm, bool bScale)
{
	const HoamatUi::FColours& C = HoamatUi::Colours();
	const float Top = FMath::Max(TorqueNm(Vehicle) * 1.04, 0.1);
	const float Last = FMath::Max(Vehicle.MaxRPM, 1.f);
	const float Bottom = At.Y + Size.Y - (bScale ? 32 : 2);
	const auto Point = [&](float Speed) { return FVector2f(At.X + Speed / Last * Size.X, Bottom - TorqueAt(Vehicle, Speed) / Top * (Bottom - At.Y - 6)); };
	const auto Curve = [&](float From, float To)
	{
		TArray<FVector2f> Line;
		for (int32 Index = 0; Index <= 60; ++Index)
		{
			Line.Add(Point(FMath::Lerp(From, To, Index / 60.f)));
		}
		return Line;
	};
	const auto Area = [&](float From, float To, const FLinearColor& Colour)
	{
		if (To > From)
		{
			P.Below(Curve(From, To), Bottom, Colour, Colour, 0, 0);
		}
	};
	const float Shift = FMath::Min(Vehicle.ShiftUpRPM, Last);
	Area(0, Last, C.Muted.CopyWithNewOpacity(0.28f));
	Area(Shift, Last, C.Accent.CopyWithNewOpacity(0.6f));
	Area(0, FMath::Min(Rpm, Shift), C.Text);
	Area(Shift, FMath::Min(Rpm, Last), HoamatUi::Hex(TEXT("FF9A66")));
	if (bScale)
	{
		const float Step = Last > 4000 ? 2000 : 500;
		for (float Speed = Step; Speed <= Last; Speed += Step)
		{
			const float X = At.X + Speed / Last * Size.X;
			P.Text(HoamatUi::Number(Speed), FVector2f(X, Bottom + 5), HoamatUi::Font(HoamatUi::Size::Small), C.Muted, X > At.X + Size.X - 30 ? 1 : 0.5f);
		}
		P.Lines(Curve(0, Last), C.Text, 3);
	}
}

double HoamatPictures::PowerKw(const UHoamatVehicleData& Vehicle)
{
	double Out = 0;
	for (const FVector2D& Point : Vehicle.TorqueCurve)
	{
		Out = FMath::Max(Out, Point.X * Point.Y / 9549);
	}
	return Out;
}

double HoamatPictures::TorqueNm(const UHoamatVehicleData& Vehicle)
{
	double Out = 0;
	for (const FVector2D& Point : Vehicle.TorqueCurve)
	{
		Out = FMath::Max(Out, Point.Y);
	}
	return Out;
}
