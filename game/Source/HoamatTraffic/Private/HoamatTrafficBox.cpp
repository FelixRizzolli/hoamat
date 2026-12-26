#include "HoamatTrafficBox.h"

#include "Components/BoxComponent.h"

AHoamatTrafficBox::AHoamatTrafficBox()
{
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	SetRootComponent(Box);
	Box->SetCollisionObjectType(ECC_Vehicle);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetCanEverAffectNavigation(false);
}

void AHoamatTrafficBox::SetUp(const FVector& Size)
{
	Box->SetBoxExtent(Size / 2 - FVector(0, 0, 9));
	Box->SetSimulatePhysics(true);
	// it appears in the moment of a crash, often a little inside the other one: slowly out of there, not up into the air
	Box->BodyInstance.SetMaxDepenetrationVelocity(100);
	// an average car has 160 kg in a cubic metre of its box
	Box->SetMassOverrideInKg(NAME_None, FMath::Max(120., Size.X * Size.Y * Size.Z * 1e-6 * 160), true);
	Box->SetCenterOfMass(FVector(0, 0, -Size.Z * .2f));
	Box->SetLinearDamping(.35f);
	Box->SetAngularDamping(.6f);
}
