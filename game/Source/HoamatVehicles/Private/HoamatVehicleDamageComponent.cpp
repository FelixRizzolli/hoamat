#include "HoamatVehicleDamageComponent.h"

#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HoamatLoosePart.h"
#include "HoamatPuffs.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleMovement.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	/** As many as the material M_VehiclePaint knows */
	constexpr int32 MaxDents = 8;
	constexpr float MaxDepth = 34;
	// km/h
	constexpr float DentFrom = 7;
	constexpr float EngineHurtFrom = 25;
	constexpr float GlassFrom = 16;
	constexpr float WheelBentFrom = 28;
	constexpr float TyreBurstFrom = 45;
	// seconds
	constexpr float BurnSeconds = 28;
	constexpr float SmokeBelow = 0.5f;
}

UHoamatVehicleDamageComponent::UHoamatVehicleDamageComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UHoamatVehicleDamageComponent::SetUp(AHoamatVehicle* InVehicle, UHoamatVehicleMovement* InMovement)
{
	Vehicle = InVehicle;
	Movement = InMovement;
	const UHoamatVehicleData* Data = Vehicle->Data;
	State.Air.Init(1, Data->NumWheels());
	State.Bent.Init(0, Data->NumWheels());
	for (const FHoamatPartLook& Look : Data->Parts)
	{
		if (!Look.Mesh)
		{
			continue;    // the asset is missing
		}
		FPart& Part = Parts.AddDefaulted_GetRef();
		Part.Look = &Look;
		if (Look.On == TEXT("Steer"))
		{
			Part.Carrier = 0;
		}
		else if (const int32 Turning = TArray<FName>({ TEXT("Crank"), TEXT("PedalL"), TEXT("PedalR"), TEXT("Stand") }).Find(Look.On); Turning != INDEX_NONE)
		{
			Part.Carrier = 1 + Data->NumWheels() + Turning;
		}
		else if (Look.On != NAME_None)
		{
			// left before right, front to rear, like the wheels
			const FString Wheel = Look.On.ToString();
			const bool bRear = Wheel.Contains(TEXT("WheelR"));
			Part.Carrier = 1 + (bRear ? Data->NumWheels() - (Data->Axles.Last().Position.Y > 0 ? 2 : 1) : 0) + (Wheel.EndsWith(TEXT("FR")) || Wheel.EndsWith(TEXT("RR")) ? 1 : 0);
		}
		TArray<UStaticMesh*> Looks = { Look.Mesh, Look.GlassMesh, Look.BadgesMesh };
		Looks.Append(Look.ExtraMeshes);
		for (UStaticMesh* Mesh : Looks)
		{
			if (Mesh)
			{
				UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Vehicle);
				Component->SetupAttachment(Vehicle->GetRootComponent());
				Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Component->SetStaticMesh(Mesh);
				Component->RegisterComponent();
				Part.Meshes.Add(Component);
				PartMeshes.Add(Component);
			}
		}
		PlacePart(Part);
	}
}

void UHoamatVehicleDamageComponent::PlacePart(const FPart& Part)
{
	const FHoamatPartLook& Look = *Part.Look;
	const FQuat Turn(Look.Axis.GetSafeNormal(), Look.OpenAngle > 0 ? FMath::DegreesToRadians(Part.Angle) : 0);
	const FVector Slid = Look.Limit() > 0 ? Look.Slide * (Part.Angle / Look.Limit()) : FVector::ZeroVector;
	FTransform Place(Turn, Vehicle->ToChassis(Look.Pivot) + Slid - Turn.RotateVector(Look.MeshPivot));
	if (Vehicle->Carriers.IsValidIndex(Part.Carrier))
	{
		Place *= Vehicle->Carriers[Part.Carrier];
	}
	for (UStaticMeshComponent* Mesh : Part.Meshes)
	{
		Mesh->SetRelativeLocationAndRotation(Place.GetLocation(), Place.GetRotation());
	}
}

void UHoamatVehicleDamageComponent::Open(FName Which, bool bOpen)
{
	for (FPart& Part : Parts)
	{
		const EHoamatPartState Now = StateOf(Part);
		if (Part.Look->Name == Which && Part.Look->Opens() && (Now == EHoamatPartState::Closed || Now == EHoamatPartState::Open))
		{
			SetPart(Part, bOpen ? EHoamatPartState::Open : EHoamatPartState::Closed, false);
		}
	}
}

void UHoamatVehicleDamageComponent::SetPart(FPart& Part, EHoamatPartState To, bool bThrow)
{
	if (StateOf(Part) == To)
	{
		return;
	}
	State.Parts.Add(Part.Look->Name, To);
	if (To == EHoamatPartState::Closed)
	{
		State.Parts.Remove(Part.Look->Name);
	}
	if (To == EHoamatPartState::Lost)
	{
		if (bThrow)
		{
			const FVector Velocity = Vehicle->GetVelocity();
			const FVector Out = (Part.Meshes[0]->Bounds.Origin - Vehicle->GetActorLocation()).GetSafeNormal();
			AHoamatLoosePart* Loose = GetWorld()->SpawnActor<AHoamatLoosePart>();
			TArray<UStaticMeshComponent*> Shown;
			for (UStaticMeshComponent* Mesh : Part.Meshes)
			{
				if (!Mesh->bHiddenInGame)
				{
					Shown.Add(Mesh);
				}
			}
			Loose->SetUp(Shown, Part.Look->Mass, Velocity * 0.8f + Out * 150 + FVector(0, 0, 120), Out * 3);
		}
		for (UStaticMeshComponent* Mesh : Part.Meshes)
		{
			Mesh->SetVisibility(false);
		}
	}
	Vehicle->OnPartChanged.Broadcast(Vehicle, Part.Look->Name);
}

void UHoamatVehicleDamageComponent::MovePart(FPart& Part, float DeltaTime)
{
	const EHoamatPartState Now = StateOf(Part);
	const float Before = Part.Angle;
	const float Limit = Part.Look->Limit();
	if (Now == EHoamatPartState::Loose)
	{
		const FHoamatVehicleTelemetry& Felt = Vehicle->GetTelemetry();
		if (Part.Look->bHangs || Part.Look->OpenAngle <= 0)
		{
			// hangs down on one side and shakes with the road
			Part.Angle = FMath::FInterpTo(Part.Angle, Limit, DeltaTime, 6) + FMath::FRandRange(-.4f, .4f) * FMath::Min(FMath::Abs(Felt.SpeedKmh) / 40, 1.f);
		}
		else
		{
			// it swings: the push at its middle around the hinge
			const FVector Arm = FQuat(Part.Look->Axis, FMath::DegreesToRadians(Part.Angle)).RotateVector(
				Part.Look->Mesh->GetBounds().Origin - Part.Look->MeshPivot) / 100;
			const FVector Wind = FVector(-FMath::Square(Felt.SpeedKmh / 3.6f) * 0.02f, 0, 0);
			const FVector Push = -Felt.Acceleration * 9.81f + (Felt.SpeedKmh > 0 ? Wind : FVector::ZeroVector);
			const float Inertia = FMath::Max(1.4f * Arm.SizeSquared(), .05f);
			Part.Speed += FVector::DotProduct(FVector::CrossProduct(Arm, Push), Part.Look->Axis) / Inertia * DeltaTime;
			Part.Speed *= FMath::Exp(-1.2f * DeltaTime);
			Part.Angle += FMath::RadiansToDegrees(Part.Speed) * DeltaTime;
			if (Part.Angle < 0 || Part.Angle > Limit)
			{
				Part.Angle = FMath::Clamp(Part.Angle, 0.f, Limit);
				Part.Speed *= -.35f;
			}
			// a bonnet that flies up at speed tears off
			if (Part.Angle > .9f * Limit && FMath::Abs(Felt.SpeedKmh) > 90)
			{
				SetPart(Part, EHoamatPartState::Lost, true);
			}
		}
	}
	else if (Now != EHoamatPartState::Lost)
	{
		Part.Angle = FMath::FInterpConstantTo(Part.Angle, Now == EHoamatPartState::Open ? Limit : 0, DeltaTime, 130);
	}
	if (Part.Angle != Before || Part.Carrier >= 0)
	{
		PlacePart(Part);
	}
}

void UHoamatVehicleDamageComponent::AddDent(const FVector& Position, const FVector& Push, float Radius)
{
	FHoamatVehicleDent* Smallest = nullptr;
	for (FHoamatVehicleDent& Dent : State.Dents)
	{
		if (FVector::Dist(Dent.Position, Position) < .6f * FMath::Max(Dent.Radius, Radius))
		{
			Dent.Push = (Dent.Push + Push * .6f).GetClampedToMaxSize(MaxDepth);
			Dent.Radius = FMath::Max(Dent.Radius, Radius);
			return;
		}
		if (!Smallest || Dent.Push.SizeSquared() < Smallest->Push.SizeSquared())
		{
			Smallest = &Dent;
		}
	}
	FHoamatVehicleDent New;
	New.Position = Position;
	New.Push = Push.GetClampedToMaxSize(MaxDepth);
	New.Radius = Radius;
	if (State.Dents.Num() < MaxDents)
	{
		State.Dents.Add(New);
	}
	else if (New.Push.SizeSquared() > Smallest->Push.SizeSquared())
	{
		*Smallest = New;
	}
}

void UHoamatVehicleDamageComponent::Hit(const FHoamatImpact& Impact)
{
	const float Strength = Impact.Strength;
	if (Strength < DentFrom)
	{
		return;
	}
	const UHoamatVehicleData* Data = Vehicle->Data;
	const FTransform Place = Vehicle->GetActorTransform();
	const FVector Position = Place.InverseTransformPosition(Impact.Location) + Data->BoxCentre;
	const FVector Inward = Place.InverseTransformVectorNoScale(Impact.Normal);
	const float Size = Data->BoxSize.Y / 160;    // a scooter is not dented like a lorry
	const float Radius = (26 + .9f * FMath::Min(Strength, 70.f)) * FMath::Clamp(Size, .4f, 1.3f);
	AddDent(Position, Inward * (.42f * (Strength - DentFrom) + 1.5f) * FMath::Clamp(Size, .3f, 1.2f), Radius);
	HitParts(Position, Radius, Impact);

	const bool bAtEngine = FVector::Dist2D(Position, EnginePlace()) < .33f * Data->BoxSize.X;
	State.Engine = FMath::Max(State.Engine - FMath::Max(Strength - EngineHurtFrom, 0.f) / (bAtEngine ? 85 : 260), 0.f);
	for (int32 i = 0; i < State.Air.Num(); ++i)
	{
		const FVector Hub = Movement->HubPosition(i);
		if (FVector::Dist(Hub, Position) < Radius + 35 && Strength > WheelBentFrom)
		{
			const float Way = Position.Y > Hub.Y ? 1 : -1;
			State.Bent[i] = FMath::Clamp(State.Bent[i] + Way * (Strength - WheelBentFrom) * .12f, -9.f, 9.f);
			if (Strength > TyreBurstFrom)
			{
				State.Air[i] = 0;
			}
		}
	}
	const bool bGlass = Data->GlassMesh && Strength > GlassFrom
		&& Position.Z + Radius > Data->BoxCentre.Z + .15f * Data->BoxSize.Z;
	if (bGlass)
	{
		Vehicle->OnGlassBroken.Broadcast(Vehicle, Impact);
	}
	UpdateEngine();
	UpdateLook();
	if (State.Engine < .1f && Strength > 40 && !State.bBurntOut && Data->TorqueCurve.Num() > 0 && FMath::FRand() < .5f)
	{
		Ignite();
	}
}

void UHoamatVehicleDamageComponent::HitParts(const FVector& Position, float Reach, const FHoamatImpact& Impact)
{
	for (FPart& Part : Parts)
	{
		const EHoamatPartState Now = StateOf(Part);
		// a part that this skin does not have cannot be hit
		if (Now == EHoamatPartState::Lost || Part.Meshes[0]->bHiddenInGame)
		{
			continue;
		}
		const FBoxSphereBounds Bounds = Part.Look->Mesh->GetBounds();
		const FBox Box = FBox(Bounds.Origin - Bounds.BoxExtent, Bounds.Origin + Bounds.BoxExtent).ShiftBy(Part.Look->Pivot - Part.Look->MeshPivot);
		const float Away = FMath::Sqrt(Box.ComputeSquaredDistanceToPoint(Position));
		const float Force = Impact.Strength * (1 - .7f * FMath::Clamp(Away / Reach, 0.f, 1.5f));
		const float Lost = Part.Look->LostFrom;
		if (Force > Lost || (Now == EHoamatPartState::Loose && Force > .6f * Lost))
		{
			SetPart(Part, EHoamatPartState::Lost, true);
		}
		else if (Force > Part.Look->LooseFrom && Part.Look->Limit() > 0)
		{
			SetPart(Part, EHoamatPartState::Loose, false);
			Part.Speed = Force / 15;
		}
	}
}

void UHoamatVehicleDamageComponent::Puncture(int32 Wheel)
{
	if (State.Air.IsValidIndex(Wheel))
	{
		State.Air[Wheel] = 0;
		UpdateEngine();
	}
}

void UHoamatVehicleDamageComponent::UpdateEngine()
{
	Movement->Solver.Power = State.Engine <= 0 ? 0 : FMath::Lerp(.35f, 1.f, FMath::Clamp(State.Engine / .6f, 0.f, 1.f));
	if (State.Engine <= 0)
	{
		Movement->Solver.State.bRunning = false;
	}
	for (int32 i = 0; i < State.Air.Num(); ++i)
	{
		Movement->Solver.Damage[i].Air = State.Air[i];
		Movement->Solver.Damage[i].Toe = FMath::DegreesToRadians(State.Bent[i]);
	}
	Movement->Wake();
}

FVector UHoamatVehicleDamageComponent::ShiftOf(const UStaticMeshComponent* Mesh) const
{
	const FPart* Part = Parts.FindByPredicate([Mesh](const FPart& One) { return One.Meshes.Contains(Mesh); });
	return Part ? FVector(Part->Look->MeshPivot - Part->Look->Pivot) : FVector::ZeroVector;
}

void UHoamatVehicleDamageComponent::UpdateLook()
{
	if (Skins.Num() == 0)
	{
		if (State.Dents.Num() == 0 && !State.bBurntOut)
		{
			return;
		}
		// own materials only for vehicles that need them
		const auto Take = [this](UStaticMeshComponent* Mesh, const FVector& Shift)
		{
			for (int32 i = 0; Mesh->GetStaticMesh() && i < Mesh->GetNumMaterials(); ++i)
			{
				if (UMaterialInstanceDynamic* Skin = Mesh->CreateDynamicMaterialInstance(i))
				{
					Skins.Add(Skin);
					SkinShifts.Add(Shift);
				}
			}
		};
		for (UStaticMeshComponent* Mesh : { Vehicle->Body.Get(), Vehicle->Glass.Get(), Vehicle->Interior.Get(), Vehicle->Badges.Get() })
		{
			Take(Mesh, FVector::ZeroVector);
		}
		for (UStaticMeshComponent* Mesh : Vehicle->Wheels)
		{
			Take(Mesh, FVector(1e6));    // only turns black
		}
		for (const FPart& Part : Parts)
		{
			for (UStaticMeshComponent* Mesh : Part.Meshes)
			{
				Take(Mesh, Part.Look->MeshPivot - Part.Look->Pivot);
			}
		}
	}
	static const TArray<FName> DentNames = [] { TArray<FName> N; for (int32 i = 0; i < MaxDents; ++i) { N.Add(*FString::Printf(TEXT("Dent%d"), i)); } return N; }();
	static const TArray<FName> PushNames = [] { TArray<FName> N; for (int32 i = 0; i < MaxDents; ++i) { N.Add(*FString::Printf(TEXT("Push%d"), i)); } return N; }();
	for (int32 s = 0; s < Skins.Num(); ++s)
	{
		for (int32 i = 0; i < MaxDents; ++i)
		{
			const bool bUsed = State.Dents.IsValidIndex(i);
			const FVector At = bUsed ? State.Dents[i].Position + SkinShifts[s] : FVector::ZeroVector;
			const FVector Push = bUsed ? State.Dents[i].Push : FVector::ZeroVector;
			Skins[s]->SetVectorParameterValue(DentNames[i], FLinearColor(At.X, At.Y, At.Z, bUsed ? State.Dents[i].Radius : 1));
			Skins[s]->SetVectorParameterValue(PushNames[i], FLinearColor(Push.X, Push.Y, Push.Z, 0));
		}
		Skins[s]->SetScalarParameterValue(TEXT("Burnt"), State.bBurntOut ? 1 : FMath::Clamp(State.Fire / BurnSeconds, 0.f, 1.f));
	}
}

FVector UHoamatVehicleDamageComponent::EnginePlace() const
{
	const UHoamatVehicleData* Data = Vehicle->Data;
	return Data->EnginePlace.IsZero()
		? Data->BoxCentre + FVector(.38f * Data->BoxSize.X, 0, .1f * Data->BoxSize.Z) : Data->EnginePlace;
}

void UHoamatVehicleDamageComponent::Ignite()
{
	if (State.Fire <= 0 && !State.bBurntOut)
	{
		State.Fire = .01f;
		Vehicle->OnFire.Broadcast(Vehicle);
	}
}

void UHoamatVehicleDamageComponent::Extinguish()
{
	State.Fire = 0;
	UpdateLook();
	if (FireLight)
	{
		FireLight->SetVisibility(false);
	}
}

void UHoamatVehicleDamageComponent::BurnOut()
{
	State.Fire = 0;
	State.bBurntOut = true;
	State.Engine = 0;
	for (float& Air : State.Air)
	{
		Air = 0;
	}
	if (FireLight)
	{
		FireLight->SetVisibility(false);
	}
	Vehicle->Glass->SetVisibility(false);
	UpdateEngine();
	UpdateLook();
	Vehicle->OnBurntOut.Broadcast(Vehicle);
}

void UHoamatVehicleDamageComponent::Drown()
{
	Extinguish();
	State.Engine = 0;
	UpdateEngine();
}

void UHoamatVehicleDamageComponent::Repair()
{
	FHoamatVehicleDamage New;
	New.Air.Init(1, State.Air.Num());
	New.Bent.Init(0, State.Bent.Num());
	Apply(New);
}

void UHoamatVehicleDamageComponent::Apply(const FHoamatVehicleDamage& Saved)
{
	// a save may come from another version of the vehicle
	const int32 NumWheels = State.Air.Num();
	State = Saved;
	State.Bent.SetNum(NumWheels);
	while (State.Air.Num() < NumWheels)
	{
		State.Air.Add(1);
	}
	State.Air.SetNum(NumWheels);
	for (FPart& Part : Parts)
	{
		const EHoamatPartState Now = StateOf(Part);
		Part.Angle = Now == EHoamatPartState::Open ? Part.Look->Limit() : 0;
		Part.Speed = 0;
		for (UStaticMeshComponent* Mesh : Part.Meshes)
		{
			Mesh->SetVisibility(Now != EHoamatPartState::Lost);
		}
		PlacePart(Part);
	}
	Vehicle->Glass->SetVisibility(!State.bBurntOut);
	if (FireLight)
	{
		FireLight->SetVisibility(State.Fire > 0);
	}
	if (State.Engine > 0)
	{
		Movement->Solver.State.bRunning = true;
	}
	UpdateEngine();
	UpdateLook();
}

void UHoamatVehicleDamageComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (!Vehicle || !Movement)
	{
		return;
	}
	for (FPart& Part : Parts)
	{
		MovePart(Part, DeltaTime);
	}
	if (State.Fire > 0)
	{
		const int32 Before = FMath::FloorToInt32(State.Fire);
		State.Fire += DeltaTime;
		State.Engine = FMath::Max(State.Engine - DeltaTime / 10, 0.f);
		if (FMath::FloorToInt32(State.Fire) != Before)
		{
			UpdateEngine();
			UpdateLook();
		}
		if (State.Fire > BurnSeconds)
		{
			BurnOut();
		}
	}
	// nobody sees the clouds of a far vehicle
	if (Vehicle->WasRecentlyRendered(1))
	{
		Smoke(DeltaTime);
		TyreClouds(DeltaTime);
	}
}

void UHoamatVehicleDamageComponent::Smoke(float DeltaTime)
{
	const bool bFire = State.Fire > 0;
	const bool bSmokes = Movement->bEngineOn && State.Engine < SmokeBelow && Vehicle->Data->TorqueCurve.Num() > 0;
	SmokeDue -= DeltaTime;
	if ((!bFire && !bSmokes) || SmokeDue > 0 || State.bBurntOut)
	{
		return;
	}
	if (!Puffs)
	{
		Puffs = NewObject<UHoamatPuffs>(Vehicle);
		Puffs->SetMaterial(0, Vehicle->Data->PuffMaterial);
		Puffs->RegisterComponent();
	}
	const FTransform Place = Vehicle->GetActorTransform();
	const FVector At = Place.TransformPosition(Vehicle->ToChassis(EnginePlace()) + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-35.f, 35.f), 15));
	FHoamatPuff Cloud;
	if (bFire)
	{
		const float Big = FMath::Clamp(State.Fire / 8, .4f, 1.f);
		FHoamatPuff Flame;
		Flame.Colour = FLinearColor(1, .32f, .05f, .9f);
		Flame.Glow = 14;
		Flame.Life = .7f;
		Flame.SizeFrom = 60 * Big;
		Flame.SizeTo = 25 * Big;
		Flame.Rise = 190;
		Puffs->Emit(Flame, At, Vehicle->GetVelocity() * .7f + FMath::VRand() * 40);
		Cloud.Colour = FLinearColor(.015f, .014f, .013f, .75f);
		Cloud.Life = 4;
		Cloud.SizeTo = 330 * Big;
		Cloud.Rise = 230;
		if (!FireLight)
		{
			FireLight = NewObject<UPointLightComponent>(Vehicle);
			FireLight->SetupAttachment(Vehicle->GetRootComponent());
			FireLight->SetLightColor(FLinearColor(1, .45f, .12f));
			FireLight->SetIntensityUnits(ELightUnits::Lumens);
			FireLight->SetAttenuationRadius(1500);
			FireLight->SetCastShadows(false);
			FireLight->RegisterComponent();
			FireLight->SetRelativeLocation(Vehicle->ToChassis(EnginePlace()) + FVector(0, 0, 90));
		}
		FireLight->SetVisibility(true);
		FireLight->SetIntensity(9000 * Big * FMath::FRandRange(.7f, 1.2f));
		SmokeDue = .06f;
	}
	else
	{
		// steam first, then dark smoke
		const float Bad = 1 - State.Engine / SmokeBelow;
		const float Grey = FMath::Lerp(.55f, .03f, Bad);
		Cloud.Colour = FLinearColor(Grey, Grey, Grey, FMath::Lerp(.18f, .6f, Bad));
		Cloud.Life = 2.5f;
		Cloud.SizeTo = FMath::Lerp(90.f, 200.f, Bad);
		Cloud.Rise = 110;
		SmokeDue = FMath::Lerp(.25f, .1f, Bad);
	}
	Puffs->Emit(Cloud, At + FVector(0, 0, bFire ? 60 : 0), Vehicle->GetVelocity() * .5f + FMath::VRand() * 25);
}

void UHoamatVehicleDamageComponent::TyreClouds(float DeltaTime)
{
	CloudDue -= DeltaTime;
	if (CloudDue > 0)
	{
		return;
	}
	CloudDue = .08f;
	for (const FHoamatWheelTelemetry& Wheel : Vehicle->GetTelemetry().Wheels)
	{
		if (!Wheel.bContact)
		{
			continue;
		}
		const bool bDust = Wheel.Surface == EHoamatSurface::Gravel || Wheel.Surface == EHoamatSurface::Dirt || Wheel.Surface == EHoamatSurface::Sand;
		const bool bSnow = Wheel.Surface == EHoamatSurface::Snow;
		const bool bHard = Wheel.Surface == EHoamatSurface::Asphalt || Wheel.Surface == EHoamatSurface::Concrete;
		const float Need = bHard ? 5 : 2;
		const float Moves = FMath::Max(Wheel.SlideSpeed, bDust || bSnow ? FMath::Abs(Wheel.RollSpeed) / 5 : 0);
		if (Moves < Need || (!bHard && !bDust && !bSnow))
		{
			continue;
		}
		if (!Puffs)
		{
			Puffs = NewObject<UHoamatPuffs>(Vehicle);
			Puffs->SetMaterial(0, Vehicle->Data->PuffMaterial);
			Puffs->RegisterComponent();
		}
		const float Much = FMath::Clamp((Moves - Need) / 8, .1f, 1.f);
		FHoamatPuff Cloud;
		Cloud.Colour = bDust ? FLinearColor(.36f, .30f, .23f, .35f * Much) : FLinearColor(.75f, .75f, .77f, (bSnow ? .5f : .3f) * Much);
		Cloud.Life = bDust ? 2.2f : 1.5f;
		Cloud.SizeFrom = 25;
		Cloud.SizeTo = 170;
		Cloud.Rise = 35;
		Puffs->Emit(Cloud, Wheel.Contact + FVector(0, 0, 10), Vehicle->GetVelocity() * .35f + FMath::VRand() * 30);
	}
}
