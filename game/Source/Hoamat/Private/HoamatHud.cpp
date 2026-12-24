#include "HoamatHud.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"

void AHoamatHud::DrawHUD()
{
	Super::DrawHUD();

	const AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(GetOwningPawn());
	if (!Canvas || !Vehicle || !Vehicle->Data)
	{
		return;
	}
	const float Scale = Canvas->SizeY / 720;
	const float Left = 30 * Scale;
	const float Bottom = Canvas->SizeY - 30 * Scale;
	const int32 Gear = Vehicle->GetGear();
	const FString GearName = Gear < 0 ? TEXT("R") : Gear == 0 ? TEXT("N") : FString::FromInt(Gear);
	const FString Speed = FString::Printf(TEXT("%3.0f km/h   %s"), FMath::Abs(Vehicle->GetSpeedKmh()), *GearName);

	DrawText(Vehicle->Data->DisplayName.ToString(), FLinearColor::White, Left, Bottom - 90 * Scale, GEngine->GetMediumFont(), Scale);
	DrawText(Speed, FLinearColor::White, Left, Bottom - 65 * Scale, GEngine->GetLargeFont(), 1.5f * Scale);
	DrawText(TEXT("WASD drive   Space handbrake   C camera   R reset   V next vehicle"),
		FLinearColor(1, 1, 1, 0.7f), Left, Bottom - 15 * Scale, GEngine->GetSmallFont(), Scale);
}
