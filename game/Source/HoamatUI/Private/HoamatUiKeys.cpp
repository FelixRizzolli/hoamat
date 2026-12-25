#include "HoamatUiKeys.h"

#include "HoamatUiPaint.h"
#include "HoamatUiText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	bool bPlayStation = false;

	/** Letters on a gamepad button, empty for those that are drawn */
	FString Letters(const FKey& Key)
	{
		if (Key == EKeys::Gamepad_LeftShoulder) return bPlayStation ? TEXT("L1") : TEXT("LB");
		if (Key == EKeys::Gamepad_RightShoulder) return bPlayStation ? TEXT("R1") : TEXT("RB");
		if (Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_LeftTriggerAxis) return bPlayStation ? TEXT("L2") : TEXT("LT");
		if (Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Gamepad_RightTriggerAxis) return bPlayStation ? TEXT("R2") : TEXT("RT");
		if (Key == EKeys::Gamepad_LeftThumbstick) return TEXT("L3");
		if (Key == EKeys::Gamepad_RightThumbstick) return TEXT("R3");
		if (Key == EKeys::Gamepad_LeftX || Key == EKeys::Gamepad_LeftY || Key == EKeys::Gamepad_Left2D) return TEXT("L");
		if (Key == EKeys::Gamepad_RightX || Key == EKeys::Gamepad_RightY || Key == EKeys::Gamepad_Right2D) return TEXT("R");
		if (!bPlayStation)
		{
			if (Key == EKeys::Gamepad_FaceButton_Bottom) return TEXT("A");
			if (Key == EKeys::Gamepad_FaceButton_Right) return TEXT("B");
			if (Key == EKeys::Gamepad_FaceButton_Left) return TEXT("X");
			if (Key == EKeys::Gamepad_FaceButton_Top) return TEXT("Y");
		}
		return FString();
	}

	void DrawSign(FHoamatPainter& P, const FKey& Key, const FLinearColor& Colour)
	{
		const FVector2f M = P.Size / 2;
		const auto Line = [&](TArray<FVector2f> Points)
		{
			for (FVector2f& Point : Points)
			{
				Point += M;
			}
			P.Lines(MoveTemp(Points), Colour, 2.5f);
		};
		const auto Cross = [&](FVector2f Lit)
		{
			// the cross of the D-pad with one arm filled
			for (const FVector2f& Arm : { FVector2f(0, -1), FVector2f(0, 1), FVector2f(-1, 0), FVector2f(1, 0) })
			{
				const bool bLit = Arm == Lit;
				P.Box(M + Arm * 9 - FVector2f(4.5f), FVector2f(9), Colour.CopyWithNewOpacity(Colour.A * (bLit ? 1 : 0.32f)), false);
			}
		};
		if (Key == EKeys::Gamepad_DPad_Up) Cross(FVector2f(0, -1));
		else if (Key == EKeys::Gamepad_DPad_Down) Cross(FVector2f(0, 1));
		else if (Key == EKeys::Gamepad_DPad_Left) Cross(FVector2f(-1, 0));
		else if (Key == EKeys::Gamepad_DPad_Right) Cross(FVector2f(1, 0));
		else if (Key == EKeys::Gamepad_Special_Right)
		{
			for (const float Y : { -5.f, 0.f, 5.f })
			{
				Line({ { -7, Y }, { 7, Y } });
			}
		}
		else if (Key == EKeys::Gamepad_Special_Left)
		{
			Line({ { -7, -6 }, { 3, -6 }, { 3, 2 }, { -7, 2 }, { -7, -6 } });
			Line({ { 3, -2 }, { 7, -2 }, { 7, 6 }, { -3, 6 }, { -3, 2 } });
		}
		else if (Key == EKeys::Gamepad_FaceButton_Bottom)
		{
			Line({ { -7, -7 }, { 7, 7 } });
			Line({ { 7, -7 }, { -7, 7 } });
		}
		else if (Key == EKeys::Gamepad_FaceButton_Left)
		{
			Line({ { -7, -7 }, { 7, -7 }, { 7, 7 }, { -7, 7 }, { -7, -7 } });
		}
		else if (Key == EKeys::Gamepad_FaceButton_Top)
		{
			Line({ { 0, -8 }, { 8, 6 }, { -8, 6 }, { 0, -8 } });
		}
		else if (Key == EKeys::Gamepad_FaceButton_Right)
		{
			TArray<FVector2f> Circle;
			for (int32 Index = 0; Index <= 20; ++Index)
			{
				Circle.Add(FVector2f(8, 0).GetRotated(Index * 18));
			}
			Line(Circle);
		}
	}

	/** The arrow keys, drawn because their names are long */
	bool IsArrow(const FKey& Key, FVector2f& Direction)
	{
		Direction = Key == EKeys::Up ? FVector2f(0, -1) : Key == EKeys::Down ? FVector2f(0, 1) : Key == EKeys::Left ? FVector2f(-1, 0)
			: Key == EKeys::Right ? FVector2f(1, 0) : FVector2f::ZeroVector;
		return !Direction.IsZero();
	}
}

void HoamatKeys::UsePlayStation(bool bOn)
{
	bPlayStation = bOn;
}

TSharedRef<SWidget> HoamatKeys::Make(const FKey& Key, bool bDimmed)
{
	const float Opacity = bDimmed ? 0.55f : 1;
	const bool bPad = Key.IsGamepadKey();
	FVector2f Arrow;
	const bool bArrow = IsArrow(Key, Arrow);
	const FString Sign = bPad ? Letters(Key) : FString();
	const bool bDrawn = bArrow || (bPad && Sign.IsEmpty());
	const FText Label = bDrawn ? FText::GetEmpty() : bPad ? FText::AsCultureInvariant(Sign) : HoamatUi::KeyName(Key);
	return SNew(SBox).MinDesiredWidth(38).HeightOverride(38).VAlign(VAlign_Fill)
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHoamatPaint).OnDraw_Lambda([Key, Arrow, bArrow, bPad, bDrawn, Opacity](FHoamatPainter& P)
			{
				const FLinearColor Edge = HoamatUi::Colours().Muted.CopyWithNewOpacity(Opacity);
				if (bPad)
				{
					// round buttons, long ones with round ends
					const float R = P.Size.Y / 2;
					TArray<FVector2f> Line;
					for (int32 Index = 0; Index <= 32; ++Index)
					{
						const float Angle = -UE_HALF_PI + UE_PI * Index / 16;
						const float Middle = Index <= 16 ? P.Size.X - R : R;
						Line.Emplace(Middle + FMath::Cos(Angle) * (R - 2), R + FMath::Sin(Angle) * (R - 2));
					}
					Line.Add(FVector2f(Line[0]));
					P.Shape(Line, P.Size / 2, HoamatUi::Colours().Ink.CopyWithNewOpacity(0.8f));
					P.Lines(Line, Edge, 2);
				}
				else
				{
					P.Box(FVector2f(0), P.Size, Edge);
					P.Box(FVector2f(2), P.Size - FVector2f(4), HoamatUi::Colours().Ink);
				}
				if (bArrow)
				{
					const FVector2f M = P.Size / 2;
					const FVector2f Side(-Arrow.Y, Arrow.X);
					P.Lines({ M - Arrow * 8, M + Arrow * 8 }, HoamatUi::Colours().Text.CopyWithNewOpacity(Opacity), 2.5f);
					P.Lines({ M + Arrow * 2 + Side * 6, M + Arrow * 8, M + Arrow * 2 - Side * 6 }, HoamatUi::Colours().Text.CopyWithNewOpacity(Opacity), 2.5f);
				}
				else if (bDrawn)
				{
					DrawSign(P, Key, HoamatUi::Colours().Text.CopyWithNewOpacity(Opacity));
				}
			})
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(11, 0)
		[
			SNew(STextBlock).Text(Label).Font(HoamatUi::Font(HoamatUi::Size::Tiny, "Bold"))
			.ColorAndOpacity(HoamatUi::Colours().Text.CopyWithNewOpacity(Opacity))
		]
	];
}
