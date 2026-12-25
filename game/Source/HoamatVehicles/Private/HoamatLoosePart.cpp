#include "HoamatLoosePart.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr float LieSeconds = 120;
	constexpr float NotSeenSeconds = 5;
}

AHoamatLoosePart::AHoamatLoosePart()
{
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetCollisionProfileName(TEXT("PhysicsActor"));
	Box->BodyInstance.bUseCCD = true;
	SetRootComponent(Box);
}

void AHoamatLoosePart::SetUp(const TArray<UStaticMeshComponent*>& Meshes, float Mass, const FVector& Velocity, const FVector& Spin)
{
	const FBoxSphereBounds Bounds = Meshes[0]->GetStaticMesh()->GetBounds();
	const FTransform First = Meshes[0]->GetComponentTransform();
	SetActorLocationAndRotation(First.TransformPosition(Bounds.Origin), First.GetRotation());
	Box->SetBoxExtent(Bounds.BoxExtent.ComponentMax(FVector(2)));
	for (const UStaticMeshComponent* From : Meshes)
	{
		if (!From->GetStaticMesh())
		{
			continue;
		}
		UStaticMeshComponent* Look = NewObject<UStaticMeshComponent>(this);
		Look->SetupAttachment(Box);
		Look->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Look->SetStaticMesh(From->GetStaticMesh());
		for (int32 i = 0; i < From->GetNumMaterials(); ++i)
		{
			Look->SetMaterial(i, From->GetMaterial(i));
		}
		Look->RegisterComponent();
		Look->SetWorldTransform(From->GetComponentTransform());
	}
	Box->SetMassOverrideInKg(NAME_None, Mass);
	Box->SetSimulatePhysics(true);
	Box->SetPhysicsLinearVelocity(Velocity);
	Box->SetPhysicsAngularVelocityInRadians(Spin);
	GetWorldTimerManager().SetTimer(Timer, this, &AHoamatLoosePart::TryToVanish, NotSeenSeconds, true, LieSeconds);
}

void AHoamatLoosePart::TryToVanish()
{
	if (!WasRecentlyRendered(NotSeenSeconds))
	{
		Destroy();
	}
}
