#include "HoamatSoundTestDrive.h"

#include "Components/SceneComponent.h"

AHoamatSoundTestDrive::AHoamatSoundTestDrive()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	State.Rpm = 900;
	State.Gear = 1;
}

void AHoamatSoundTestDrive::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	AddActorWorldOffset(State.Velocity * DeltaTime);
	if (RevUpTo > 0)
	{
		State.Load = State.Rpm < RevUpTo ? 1 : 0.2f;
		State.Rpm = FMath::Min(State.Rpm + 900 * DeltaTime, RevUpTo);
	}
}
