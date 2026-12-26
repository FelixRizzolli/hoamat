#include "HoamatTrafficActor.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "HAL/IConsoleManager.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HoamatTrafficSim.h"
#include "HoamatTrafficTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr int32 GrowBy = 32;
	constexpr int32 MostBoxes = 40, MostCapsules = 32;
	constexpr float CollisionReach = 7000;
	TAutoConsoleVariable<int32> BeamsVariable(TEXT("Hoamat.Traffic.Beams"), 8,
		TEXT("How many of the nearest vehicles throw light on the road at night"));
	constexpr float BeamReach = 8000, BeamCandela = 14000;
	constexpr float DetailReach = 9000;
	const FTransform Nowhere(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

	FVector ReadVector(const FJsonObject& Json, const TCHAR* Name, const FVector& Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* List;
		return Json.TryGetArrayField(Name, List) && List->Num() == 3
			? FVector((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), (*List)[2]->AsNumber()) : Default;
	}

	TArray<FLinearColor> ReadColours(const FJsonObject& Json, const TCHAR* Name)
	{
		TArray<FLinearColor> Out;
		const TArray<TSharedPtr<FJsonValue>>* List;
		if (Json.TryGetArrayField(Name, List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				const TArray<TSharedPtr<FJsonValue>>& C = Value->AsArray();
				if (C.Num() == 3)
				{
					Out.Add(FLinearColor(C[0]->AsNumber(), C[1]->AsNumber(), C[2]->AsNumber()));
				}
			}
		}
		return Out;
	}

	UStaticMesh* LoadMesh(const FString& Path)
	{
		return FPackageName::DoesPackageExist(Path) ? LoadObject<UStaticMesh>(nullptr, *Path) : nullptr;
	}

	const FLinearColor& Pick(const TArray<FLinearColor>& List, uint32 Number)
	{
		static const FLinearColor Grey(.2f, .2f, .2f);
		return List.Num() > 0 ? List[Number % List.Num()] : Grey;
	}
}

AHoamatTrafficActor::AHoamatTrafficActor()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

int32 AHoamatTrafficActor::AddBatch(UStaticMesh* Mesh, UMaterialInterface* PaintBase, const FLinearColor& Paint, bool bPlain)
{
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Mesh);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCanEverAffectNavigation(false);
	Component->bDisableCollision = true;
	Component->SetHasPerInstancePrevTransforms(true);
	// the light is worked out with ray tracing; keeping moving things in the distance fields costs half a millisecond
	Component->bAffectDistanceFieldLighting = false;
	if (bPlain)
	{
		Component->SetNumCustomDataFloats(4);
		if (Plain)
		{
			Component->SetMaterial(0, Plain);
		}
	}
	else
	{
		for (int32 i = 0; i < Component->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Old = Component->GetMaterial(i);
			UMaterialInterface* New = ForInstances(Old);
			if (PaintBase && Old == PaintBase)
			{
				UMaterialInstanceDynamic* Colour = UMaterialInstanceDynamic::Create(New, this);
				Colour->SetVectorParameterValue(TEXT("Color"), Paint);
				New = Colour;
			}
			if (New != Old)
			{
				Component->SetMaterial(i, New);
			}
		}
	}
	Component->SetupAttachment(GetRootComponent());
	Component->RegisterComponent();
	Components.Add(Component);
	Batches.AddDefaulted_GetRef().bPlain = bPlain;
	return Batches.Num() - 1;
}

FString AHoamatTrafficActor::WithBadges(const FString& Path) const
{
	const FString Own = Path + TEXT("Own");
	return bOwnBadges && Path.EndsWith(TEXT("Badges")) && FPackageName::DoesPackageExist(Own) ? Own : Path;
}

UMaterialInterface* AHoamatTrafficActor::ForInstances(UMaterialInterface* Material)
{
	const FString From = TEXT("/Game/Hoamat/Vehicles/");
	const FString Path = Material ? Material->GetOutermost()->GetName() : FString();
	if (!Path.StartsWith(From))
	{
		return Material;
	}
	const FString Copy = TEXT("/Game/Hoamat/Traffic/Generated/") + Path.Mid(From.Len()).Replace(TEXT("/"), TEXT("_"));
	UMaterialInterface* Found = FPackageName::DoesPackageExist(Copy) ? LoadObject<UMaterialInterface>(nullptr, *Copy) : nullptr;
	return Found ? Found : Material;
}

int32 AHoamatTrafficActor::PlainBatch(const FString& Shape)
{
	if (const int32* Found = PlainBatches.Find(Shape))
	{
		return *Found;
	}
	UStaticMesh* Mesh = LoadMesh(TEXT("/Engine/BasicShapes/") + Shape);
	const int32 Batch = Mesh ? AddBatch(Mesh, nullptr, FLinearColor::White, true) : INDEX_NONE;
	PlainBatches.Add(Shape, Batch);
	return Batch;
}

bool AHoamatTrafficActor::ReadModel(const FJsonObject& Json, bool bSimple, FHoamatTrafficModel& Model)
{
	FString Text;
	if (Json.TryGetStringField(TEXT("name"), Text))
	{
		Model.Name = *Text;
	}
	Json.TryGetStringField(TEXT("real"), Model.Real);
	Json.TryGetBoolField(TEXT("lean"), Model.bLean);
	Model.Box = ReadVector(Json, TEXT("box"), Model.Box);
	Model.Paint = ReadColours(Json, TEXT("paint"));
	TArray<FString> Kinds;
	Json.TryGetStringArrayField(TEXT("kinds"), Kinds);
	for (const FString& Kind : Kinds)
	{
		Model.Kinds.Add(*Kind);
	}

	TArray<FString> Meshes;
	Json.TryGetStringArrayField(TEXT("meshes"), Meshes);
	for (int32 i = 0; i < Meshes.Num(); ++i)
	{
		UStaticMesh* Mesh = LoadMesh(WithBadges(Meshes[i]));
		if (!Mesh)
		{
			return false;
		}
		FHoamatTrafficPart Part;
		UMaterialInterface* Paint = nullptr;
		for (const FStaticMaterial& Material : Mesh->GetStaticMaterials())
		{
			if (Material.MaterialInterface && Material.MaterialInterface->GetName().Contains(TEXT("Paint")))
			{
				Paint = Material.MaterialInterface;
			}
		}
		if (Paint && Model.Paint.Num() > 0)
		{
			Part.bPaintBatch = true;
			for (const FLinearColor& Colour : Model.Paint)
			{
				const int32 Batch = AddBatch(Mesh, Paint, Colour, false);
				Part.Batch = Part.Batch == INDEX_NONE ? Batch : Part.Batch;
			}
		}
		else
		{
			Part.Batch = AddBatch(Mesh, nullptr, FLinearColor::White, false);
		}
		// what is inside or as small as a badge is not seen from far away
		Part.bNearOnly = Meshes[i].EndsWith(TEXT("Interior")) || Meshes[i].EndsWith(TEXT("Badges")) || Meshes[i].EndsWith(TEXT("Plates"));
		Model.Parts.Add(Part);
	}

	const auto ReadPart = [&](const FJsonObject& From, bool bWheel) -> bool
	{
		FHoamatTrafficPart Part;
		const FString Shape = From.GetStringField(TEXT("mesh"));
		Part.At = ReadVector(From, TEXT("at"), FVector::ZeroVector);
		const FVector Turn = ReadVector(From, TEXT("turn"), FVector::ZeroVector);
		Part.Turn = FRotator(Turn.X, Turn.Y, Turn.Z).Quaternion();
		if (Shape.StartsWith(TEXT("/")))
		{
			UStaticMesh* Mesh = LoadMesh(WithBadges(Shape));
			if (!Mesh)
			{
				return false;
			}
			Part.Batch = AddBatch(Mesh, nullptr, FLinearColor::White, false);
			Part.MeshCentre = Mesh->GetBoundingBox().GetCenter();
		}
		else
		{
			Part.Batch = PlainBatch(Shape);
			Part.Scale = ReadVector(From, TEXT("size"), FVector(100, 100, 100)) / 100;
		}
		const TArray<TSharedPtr<FJsonValue>>* Colour;
		FString Named;
		if (From.TryGetArrayField(TEXT("colour"), Colour))
		{
			const FVector C = ReadVector(From, TEXT("colour"), FVector(.2, .2, .2));
			Part.Fill = FLinearColor(C.X, C.Y, C.Z);
		}
		else if (From.TryGetStringField(TEXT("colour"), Named))
		{
			Part.Colour = *Named;
		}
		From.TryGetBoolField(TEXT("driver"), Part.bDriver);
		if (bWheel)
		{
			Part.Role = EHoamatTrafficPart::Wheel;
			From.TryGetNumberField(TEXT("radius"), Part.Radius);
			From.TryGetBoolField(TEXT("steer"), Part.bSteer);
		}
		FString Limb;
		if (From.TryGetStringField(TEXT("role"), Limb))
		{
			Part.Role = Limb == TEXT("LegL") ? EHoamatTrafficPart::LegL : Limb == TEXT("LegR") ? EHoamatTrafficPart::LegR
				: Limb == TEXT("ArmL") ? EHoamatTrafficPart::ArmL : EHoamatTrafficPart::ArmR;
			From.TryGetNumberField(TEXT("pivot"), Part.Pivot);
		}
		if (Part.Batch != INDEX_NONE)
		{
			Model.Parts.Add(Part);
		}
		return true;
	};
	for (const TCHAR* Field : { TEXT("parts"), TEXT("wheels") })
	{
		const TArray<TSharedPtr<FJsonValue>>* List;
		if (Json.TryGetArrayField(Field, List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				if (!ReadPart(*Value->AsObject(), FCString::Strcmp(Field, TEXT("wheels")) == 0))
				{
					return false;
				}
			}
		}
	}
	return Model.Parts.Num() > 0;
}

void AHoamatTrafficActor::AddLamps(FHoamatTrafficModel& Model, const FVector* Blue, const FJsonObject* Given)
{
	const FVector Half = Model.Box / 2;
	const float Height = Model.bLean ? 70 : FMath::Clamp(Model.Box.Z * .45f, 60.f, 105.f);
	const auto Add = [&](EHoamatTrafficPart Does, float X, float Y, float Z, const FVector& Size, const FLinearColor& Colour)
	{
		FHoamatTrafficPart Part;
		Part.Role = Does;
		Part.Batch = PlainBatch(TEXT("Cube"));
		Part.At = FVector(X, Y, Z);
		Part.Scale = Size / 100;
		Part.Fill = Colour;
		if (Part.Batch != INDEX_NONE)
		{
			Model.Parts.Add(Part);
		}
	};
	const FLinearColor Red(1, .01f, .005f), Amber(1, .25f, .0f), White(1, .86f, .62f);
	const float Side = Model.bLean ? 0 : Half.Y - 14;
	const float Wide = Model.bLean ? 18 : Half.Y - 3;
	// where the lamps of a real model are is in looks.json; simple ones are boxes and have them on their ends
	const auto Where = [Given](const TCHAR* Name, const FVector& Else) { return Given ? ReadVector(*Given, Name, Else) : Else; };
	const FVector Rear = Where(TEXT("rear"), FVector(-Half.X - 1, Side, Height));
	const FVector Brake = Where(TEXT("brake"), Rear + FVector(0, 0, 6));
	const FVector Front = Where(TEXT("front"), FVector(Half.X + 1, Side, Height - 8));
	for (const float To : { -1.f, 1.f })
	{
		Add(EHoamatTrafficPart::LampRear, Rear.X, Rear.Y * To, Rear.Z, FVector(3, 14, 5), Red);
		Add(EHoamatTrafficPart::LampBrake, Brake.X, Brake.Y * To, Brake.Z, FVector(3, 16, 7), Red);
		Add(EHoamatTrafficPart::LampFront, Front.X, Front.Y * To, Front.Z, FVector(3, 16, 11), White);
		if (Model.bLean)
		{
			break;
		}
	}
	for (const FVector& At : { Where(TEXT("turnRear"), FVector(-Half.X - 1, Wide, Height)), Where(TEXT("turnFront"), FVector(Half.X + 1, Wide, Height)) })
	{
		Add(EHoamatTrafficPart::LampLeft, At.X, -At.Y, At.Z, FVector(4, 6, 8), Amber);
		Add(EHoamatTrafficPart::LampRight, At.X, At.Y, At.Z, FVector(4, 6, 8), Amber);
	}
	if (Blue)
	{
		Add(EHoamatTrafficPart::LampBlueL, Blue->X, -32, Blue->Z + 6, FVector(20, 34, 12), FLinearColor(.01f, .06f, 1));
		Add(EHoamatTrafficPart::LampBlueR, Blue->X, 32, Blue->Z + 6, FVector(20, 34, 12), FLinearColor(.01f, .06f, 1));
	}
}

void AHoamatTrafficActor::Load(const FString& File)
{
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json)
	{
		UE_LOG(LogTemp, Error, TEXT("Traffic: cannot read %s"), *File);
		return;
	}
	const FString PlainPath = TEXT("/Game/Hoamat/Traffic/Generated/M_TrafficPlain");
	Plain = FPackageName::DoesPackageExist(PlainPath) ? LoadObject<UMaterialInterface>(nullptr, *PlainPath) : nullptr;
	FString Badges;
	bOwnBadges = Json->TryGetStringField(TEXT("badges"), Badges) && Badges == TEXT("own");
	Clothes = ReadColours(*Json, TEXT("clothes"));
	Clothes2 = ReadColours(*Json, TEXT("clothes2"));
	Hair = ReadColours(*Json, TEXT("hair"));
	for (const TCHAR* Field : { TEXT("models"), TEXT("simple") })
	{
		const bool bSimple = FCString::Strcmp(Field, TEXT("simple")) == 0;
		for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(Field))
		{
			const FJsonObject& From = *Value->AsObject();
			FHoamatTrafficModel Model;
			TArray<FString> Kinds;
			From.TryGetStringArrayField(TEXT("kinds"), Kinds);
			bool bWanted = !bSimple;
			for (const FString& Kind : Kinds)
			{
				bWanted |= !ByKind.Contains(*Kind);
			}
			if (!bWanted || !ReadModel(From, bSimple, Model))
			{
				continue;
			}
			const FVector Blue = ReadVector(From, TEXT("blue"), FVector::ZeroVector);
			const TSharedPtr<FJsonObject>* Lamps = nullptr;
			From.TryGetObjectField(TEXT("lamps"), Lamps);
			AddLamps(Model, Blue.Z > 0 ? &Blue : nullptr, Lamps ? Lamps->Get() : nullptr);
			const int32 Index = Models.Add(Model);
			for (const FName Kind : Model.Kinds)
			{
				if (!bSimple || !ByKind.Contains(Kind))
				{
					ByKind.FindOrAdd(Kind).Add(Index);
				}
			}
		}
	}
	// a kind without anything looks like the first model
	FHoamatTrafficModel Person;
	FJsonObject Wrapped;
	Wrapped.SetArrayField(TEXT("parts"), Json->GetArrayField(TEXT("person")));
	ReadModel(Wrapped, true, Person);
	Person.Name = TEXT("Person");
	Person.Box = FVector(40, 50, 175);
	Models.Add(Person);
}

int32 AHoamatTrafficActor::ModelFor(FName Kind, uint8 Look) const
{
	const TArray<int32>* Found = ByKind.Find(Kind);
	return Found ? (*Found)[Look % Found->Num()] : 0;
}

int32 AHoamatTrafficActor::BatchOf(const FHoamatTrafficPart& Part, const FDrawn& Drawn) const
{
	return Part.bPaintBatch ? Part.Batch + (Drawn.Look / 7) % Models[Drawn.Model].Paint.Num() : Part.Batch;
}

void AHoamatTrafficActor::Begin(const FVector& InEye, float DeltaTime, double Time)
{
	Eye = InEye;
	Delta = DeltaTime;
	Now = Time;
	bBlinkOn = FMath::Frac(Now * 1.5) < .55;
	bBlueOn = FMath::Frac(Now * 2.2) < .5;
	// single precision on the graphics card: keep the instances close to their component
	const FVector Flat(FMath::RoundToDouble(Eye.X / 100000) * 100000, FMath::RoundToDouble(Eye.Y / 100000) * 100000, 0);
	if (FVector::DistSquared2D(Origin, Eye) > FMath::Square(150000.) && Flat != Origin)
	{
		for (FBatch& Batch : Batches)
		{
			for (FTransform& T : Batch.Transforms)
			{
				if (T.GetScale3D().X > 0)
				{
					T.AddToTranslation(Origin - Flat);
				}
			}
			FMemory::Memset(Batch.Fresh.GetData(), 2, Batch.Fresh.Num());
			Batch.bMoved = true;
		}
		Origin = Flat;
		SetActorLocation(Origin);
	}
}

void AHoamatTrafficActor::Hide(FDrawn& Drawn)
{
	if (Drawn.Model != INDEX_NONE)
	{
		const TArray<FHoamatTrafficPart>& Parts = Models[Drawn.Model].Parts;
		for (int32 i = 0; i < Drawn.Slots.Num(); ++i)
		{
			if (Drawn.Slots[i] != INDEX_NONE)
			{
				FBatch& Batch = Batches[BatchOf(Parts[i], Drawn)];
				Batch.Transforms[Drawn.Slots[i]] = Batch.Before[Drawn.Slots[i]] = Nowhere;
				Batch.Free.Add(Drawn.Slots[i]);
				Batch.Fresh[Drawn.Slots[i]] = 2;
				Batch.bMoved = true;
			}
		}
	}
	Drawn.Slots.Reset();
	Drawn.Model = INDEX_NONE;
	Drawn.Id = 0;
	Drawn.bShown = false;
}

void AHoamatTrafficActor::HideVehicle(int32 Index)
{
	if (Vehicles.IsValidIndex(Index) && Vehicles[Index].bShown)
	{
		Hide(Vehicles[Index]);
	}
}

void AHoamatTrafficActor::HidePerson(int32 Index)
{
	if (Persons.IsValidIndex(Index) && Persons[Index].bShown)
	{
		Hide(Persons[Index]);
	}
}

void AHoamatTrafficActor::DrawVehicle(int32 Index, const FHoamatTrafficDraw& Draw)
{
	if (!Vehicles.IsValidIndex(Index))
	{
		Vehicles.SetNum(Index + 16);
	}
	Show(Vehicles[Index], Draw, false);
}

void AHoamatTrafficActor::DrawPerson(int32 Index, const FHoamatTrafficDraw& Draw)
{
	if (!Persons.IsValidIndex(Index))
	{
		Persons.SetNum(Index + 16);
	}
	FHoamatTrafficDraw Person = Draw;
	Person.Model = Models.Num() - 1;
	Show(Persons[Index], Person, true);
}

void AHoamatTrafficActor::Show(FDrawn& Drawn, const FHoamatTrafficDraw& Draw, bool bPerson)
{
	if (!Models.IsValidIndex(Draw.Model))
	{
		return;
	}
	if (Drawn.Id != Draw.Id || Drawn.Model != Draw.Model)
	{
		Hide(Drawn);
		const int32 Collision = Drawn.Collision;
		Drawn = FDrawn();
		Drawn.Collision = Collision;
		Drawn.Id = Draw.Id;
		Drawn.Model = Draw.Model;
		Drawn.Look = Draw.Look;
		Drawn.Slots.Init(INDEX_NONE, Models[Draw.Model].Parts.Num());
		Drawn.Lit = 255;
	}
	const bool bWasNear = Drawn.bNear;
	const FTransform Before = Drawn.At;
	const float OldSteer = Drawn.Steer;
	Drawn.bShown = true;
	Drawn.bOnGround &= Draw.bParked;
	Drawn.bParked = Draw.bParked;
	const FHoamatTrafficModel& Model = Models[Drawn.Model];
	Drawn.Size = Model.Box;
	Drawn.bNear = FVector::DistSquared(Draw.At.GetLocation(), Eye) < DetailReach * DetailReach;
	Drawn.Lift = FMath::FInterpTo(Drawn.Lift, Drawn.LiftGoal, Delta, 6);
	Drawn.Spin = FMath::Fmod(Drawn.Spin + Draw.Speed * Delta, 100000.f);
	FTransform At = Draw.At;
	At.AddToTranslation(FVector(0, 0, Drawn.Lift));
	if (!bPerson)
	{
		const float V = FMath::Max(FMath::Abs(Draw.Speed), 80.f);
		const float Angle = FMath::Clamp(FMath::Atan(Model.Box.X * .62f * Draw.YawRate / V), -.62f, .62f);
		Drawn.Steer = FMath::FInterpTo(Drawn.Steer, FMath::Abs(Draw.Speed) > 20 ? Angle : Drawn.Steer, Delta, 8);
		if (Model.bLean)
		{
			// a standing scooter rests on its stand
			const float Lean = FMath::Abs(Draw.Speed) < 5 ? -.14f : FMath::Clamp(FMath::Atan(Draw.Speed * Draw.YawRate / 981), -.75f, .75f);
			Drawn.Lean = FMath::FInterpTo(Drawn.Lean, Lean, Delta, 5);
			At.SetRotation(At.GetRotation() * FQuat(FVector::ForwardVector, -Drawn.Lean));
		}
	}
	else
	{
		Drawn.Phase = FMath::Fmod(Drawn.Phase + Draw.Speed * Delta / (Draw.Posture == uint8(EHoamatPosture::Run) ? 210. : 140.), 1.);
		if (Draw.Posture == uint8(EHoamatPosture::Lie))
		{
			At.SetRotation(At.GetRotation() * FRotator(-88, 0, 0).Quaternion());
			At.AddToTranslation(FVector(0, 0, 14));
		}
		else if (Draw.Posture == uint8(EHoamatPosture::Sit))
		{
			At.AddToTranslation(FVector(0, 0, -44));
		}
	}
	Drawn.At = At;

	const uint8 Lit = uint8(Draw.Lights & 15) | (Draw.bLamps ? 16 : 0) | (bBlinkOn && (Draw.Lights & (HoamatTraffic::LightLeft | HoamatTraffic::LightRight)) ? 32 : 0) | ((Draw.Lights & HoamatTraffic::LightBlue) ? (bBlueOn ? 64 : 128) : 0);
	const bool bLit = Lit != Drawn.Lit;
	Drawn.Lit = Lit;
	// what stands there as before costs nothing
	const bool bSame = !bLit && bWasNear == Drawn.bNear && Draw.Speed == 0 && Drawn.Speed == 0 && Drawn.Posture == Draw.Posture && Drawn.bDriver == Draw.bDriver
		&& FMath::Abs(OldSteer - Drawn.Steer) < 1e-4f && Before.Equals(At, .02);
	Drawn.Speed = Draw.Speed;
	Drawn.bDriver = Draw.bDriver;
	Drawn.Posture = Draw.Posture;
	if (bSame)
	{
		Drawn.At = Before;
		return;
	}
	const float Stride = FMath::Min(Draw.Speed / 140, 1.f) * (Draw.Posture == uint8(EHoamatPosture::Run) ? .95f : .52f);
	const float Swing = FMath::Sin(Drawn.Phase * 2 * UE_PI) * Stride;
	const FTransform Local(At.GetRotation(), At.GetLocation() - Origin);

	for (int32 i = 0; i < Model.Parts.Num(); ++i)
	{
		const FHoamatTrafficPart& Part = Model.Parts[i];
		bool bOn = (!Part.bNearOnly || Drawn.bNear) && (!Part.bDriver || Draw.bDriver);
		float Glow = 0;
		FVector Place = Part.At;
		FQuat Turn = Part.Turn;
		const auto Limb = [&](float Angle)
		{
			const FQuat Bend(FVector::RightVector, Angle);
			const FVector Pivot(0, Part.At.Y, Part.Pivot);
			Place = Pivot + Bend.RotateVector(Part.At - Pivot);
			Turn = Bend * Part.Turn;
		};
		const bool bSits = Draw.Posture == uint8(EHoamatPosture::Sit);
		switch (Part.Role)
		{
		case EHoamatTrafficPart::Wheel:
			Turn = FQuat(FVector::UpVector, Part.bSteer ? Drawn.Steer : 0.f) * FQuat(FVector::RightVector, Drawn.Spin / Part.Radius) * Part.Turn;
			break;
		case EHoamatTrafficPart::LegL:
			Limb(bSits ? -1.45f : Swing);
			break;
		case EHoamatTrafficPart::LegR:
			Limb(bSits ? -1.45f : -Swing);
			break;
		case EHoamatTrafficPart::ArmL:
			Limb(bSits ? -.6f : -Swing * .8f);
			break;
		case EHoamatTrafficPart::ArmR:
			Limb(bSits ? -.6f : Swing * .8f);
			break;
		case EHoamatTrafficPart::LampBrake:
			bOn = (Lit & HoamatTraffic::LightBrake) != 0;
			Glow = 12;
			break;
		case EHoamatTrafficPart::LampLeft:
			bOn = (Lit & HoamatTraffic::LightLeft) && bBlinkOn;
			Glow = 14;
			break;
		case EHoamatTrafficPart::LampRight:
			bOn = (Lit & HoamatTraffic::LightRight) && bBlinkOn;
			Glow = 14;
			break;
		case EHoamatTrafficPart::LampBlueL:
			bOn = (Lit & 64) != 0;
			Glow = 60;
			break;
		case EHoamatTrafficPart::LampBlueR:
			bOn = (Lit & 128) != 0;
			Glow = 60;
			break;
		case EHoamatTrafficPart::LampFront:
			bOn = Draw.bLamps;
			Glow = 40;
			break;
		case EHoamatTrafficPart::LampRear:
			bOn = Draw.bLamps;
			Glow = 4;
			break;
		default:
			break;
		}

		int32& Slot = Drawn.Slots[i];
		if (!bOn)
		{
			if (Slot != INDEX_NONE)
			{
				FBatch& Batch = Batches[BatchOf(Part, Drawn)];
				Batch.Transforms[Slot] = Batch.Before[Slot] = Nowhere;
				Batch.Free.Add(Slot);
				Batch.Fresh[Slot] = 2;
				Batch.bMoved = true;
				Slot = INDEX_NONE;
			}
			continue;
		}
		FBatch& Batch = Batches[BatchOf(Part, Drawn)];
		const bool bNew = Slot == INDEX_NONE;
		if (bNew)
		{
			if (Batch.Free.Num() == 0)
			{
				const int32 Old = Batch.Transforms.Num();
				Batch.Transforms.SetNum(Old + GrowBy);
				Batch.Before.SetNum(Old + GrowBy);
				Batch.Fresh.SetNumZeroed(Old + GrowBy);
				for (int32 k = Old + GrowBy - 1; k >= Old; --k)
				{
					Batch.Transforms[k] = Batch.Before[k] = Nowhere;
					Batch.Free.Add(k);
				}
				if (Batch.bPlain)
				{
					Batch.Custom.SetNumZeroed((Old + GrowBy) * 4);
				}
				Batch.bGrown = true;
			}
			Slot = Batch.Free.Pop(EAllowShrinking::No);
		}
		if (Batch.bPlain && bNew)
		{
			const FLinearColor Colour = Part.Colour == TEXT("paint") ? Pick(Model.Paint, Drawn.Look / 7)
				: Part.Colour == TEXT("clothes") ? Pick(Clothes, Drawn.Look)
				: Part.Colour == TEXT("clothes2") ? Pick(Clothes2, Drawn.Look / 8)
				: Part.Colour == TEXT("hair") ? Pick(Hair, Drawn.Look / 32) : Part.Fill;
			float* Custom = &Batch.Custom[Slot * 4];
			Custom[0] = Colour.R;
			Custom[1] = Colour.G;
			Custom[2] = Colour.B;
			Custom[3] = Glow;
			Batch.bColoured = true;
		}
		const FTransform InModel(Turn, Place - Turn.RotateVector(Part.MeshCentre * Part.Scale), Part.Scale);
		FTransform::Multiply(&Batch.Transforms[Slot], &InModel, &Local);
		if (bNew)
		{
			Batch.Before[Slot] = Batch.Transforms[Slot];
		}
		Batch.Fresh[Slot] = 2;
		Batch.bMoved = true;
	}
}

void AHoamatTrafficActor::Finish()
{
	const double T0 = FPlatformTime::Seconds();
	for (int32 i = 0; i < Batches.Num(); ++i)
	{
		FBatch& Batch = Batches[i];
		UInstancedStaticMeshComponent* Component = Components[i];
		if (Batch.bGrown)
		{
			TArray<FTransform> More;
			More.Init(Nowhere, Batch.Transforms.Num() - Component->GetInstanceCount());
			Component->AddInstances(More, false, false, false);
		}
		if (Batch.bColoured)
		{
			Component->SetCustomData(0, Batch.Transforms.Num() - 1, MakeArrayView(Batch.Custom), false);
		}
		if (Batch.bMoved || Batch.bSettle)
		{
			// the instances alone are sent, and of these only the ones that moved; making the whole render state again would cost much more
			Batch.bSettle = false;
			for (int32 k = 0; k < Batch.Fresh.Num(); ++k)
			{
				const int32 First = k;
				SendNow.Reset();
				SendBefore.Reset();
				for (; k < Batch.Fresh.Num() && Batch.Fresh[k] > 0; ++k)
				{
					SendNow.Add(Batch.Transforms[k]);
					SendBefore.Add(Batch.Before[k]);
					Batch.Before[k] = Batch.Transforms[k];
					Batch.bSettle |= --Batch.Fresh[k] > 0;
				}
				if (SendNow.Num() > 0)
				{
					Component->BatchUpdateInstancesTransforms(First, SendNow, SendBefore, false, false, false);
				}
			}
		}
		Batch.bGrown = Batch.bColoured = Batch.bMoved = false;
	}
	const double T1 = FPlatformTime::Seconds();
	PlaceCollision();
	const double T2 = FPlatformTime::Seconds();
	TraceGround();
	PlaceBeams();
	Seconds += FVector(T1 - T0, T2 - T1, FPlatformTime::Seconds() - T2);
}

void AHoamatTrafficActor::PlaceCollision()
{
	const auto Place = [&](TArray<FDrawn>& All, TArray<int32>& Users, int32 Most, float Reach, auto&& Make, auto&& Get)
	{
		for (int32 i = 0; i < Users.Num(); ++i)
		{
			if (Users[i] == INDEX_NONE)
			{
				continue;
			}
			FDrawn& Drawn = All[Users[i]];
			if (!Drawn.bShown || FVector::DistSquared(Drawn.At.GetLocation(), Eye) > FMath::Square(Reach * 1.1f))
			{
				Drawn.Collision = INDEX_NONE;
				Users[i] = INDEX_NONE;
				Get(i)->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
		}
		for (int32 i = 0; i < All.Num(); ++i)
		{
			FDrawn& Drawn = All[i];
			if (!Drawn.bShown)
			{
				continue;
			}
			const FVector Middle = Drawn.At.GetLocation() + Drawn.At.GetRotation().GetUpVector() * (Drawn.Size.Z / 2 + 8);
			if (Drawn.Collision == INDEX_NONE)
			{
				if (FVector::DistSquared(Drawn.At.GetLocation(), Eye) > Reach * Reach)
				{
					continue;
				}
				int32 Free = Users.Find(INDEX_NONE);
				if (Free == INDEX_NONE && Users.Num() < Most)
				{
					Make();
					Free = Users.Add(INDEX_NONE);
				}
				if (Free == INDEX_NONE)
				{
					continue;
				}
				Users[Free] = i;
				Drawn.Collision = Free;
				Get(Free)->SetWorldLocationAndRotation(Middle, Drawn.At.GetRotation(), false, nullptr, ETeleportType::ResetPhysics);
				Get(Free)->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			}
			Get(Drawn.Collision)->SetWorldLocationAndRotation(Middle, Drawn.At.GetRotation());
		}
	};
	const auto Setup = [this](UShapeComponent* Shape, ECollisionChannel Channel)
	{
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetCollisionObjectType(Channel);
		Shape->SetCollisionResponseToAllChannels(ECR_Block);
		Shape->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetGenerateOverlapEvents(false);
		Shape->SetCanEverAffectNavigation(false);
		Shape->SetupAttachment(GetRootComponent());
		Shape->RegisterComponent();
	};
	Place(Vehicles, BoxOwner, MostBoxes, CollisionReach, [&] { Setup(Boxes.Add_GetRef(NewObject<UBoxComponent>(this)), ECC_WorldDynamic); },
		[&](int32 i) -> UPrimitiveComponent* { return Boxes[i]; });
	for (int32 i = 0; i < BoxOwner.Num(); ++i)
	{
		if (BoxOwner[i] != INDEX_NONE)
		{
			const FVector Half = Vehicles[BoxOwner[i]].Size / 2 - FVector(0, 0, 10);
			if (!Boxes[i]->GetUnscaledBoxExtent().Equals(Half, .5))
			{
				Boxes[i]->SetBoxExtent(Half, false);
			}
		}
	}
	Place(Persons, CapsuleOwner, MostCapsules, CollisionReach * .4f, [&]
	{
		UCapsuleComponent* Capsule = Capsules.Add_GetRef(NewObject<UCapsuleComponent>(this));
		Capsule->InitCapsuleSize(22, 80);
		Setup(Capsule, ECC_WorldDynamic);
		// a vehicle knocks a person over, it does not stop at one
		Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
		Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}, [&](int32 i) -> UPrimitiveComponent* { return Capsules[i]; });
}

void AHoamatTrafficActor::PlaceBeams()
{
	const auto Lit = [this](int32 Index) { return Vehicles.IsValidIndex(Index) && Vehicles[Index].bShown && (Vehicles[Index].Lit & 16); };
	if (Now >= NextBeams || Now < NextBeams - 1)
	{
		// the nearest ones; who has a light keeps it as long as it is among them
		NextBeams = Now + .25;
		TArray<TPair<double, int32>> Near;
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			const double Away = Lit(i) ? FVector::DistSquared(Vehicles[i].At.GetLocation(), Eye) : MAX_dbl;
			if (Away < FMath::Square(BeamReach))
			{
				Near.Emplace(Away, i);
			}
		}
		Near.Sort();
		Near.SetNum(FMath::Min(Near.Num(), FMath::Clamp(BeamsVariable.GetValueOnGameThread(), 0, 32)));
		for (int32& Lamp : BeamOwner)
		{
			const int32 Kept = Near.IndexOfByPredicate([Lamp](const TPair<double, int32>& One) { return One.Value == Lamp; });
			if (Kept == INDEX_NONE)
			{
				Lamp = INDEX_NONE;
			}
			else
			{
				Near.RemoveAt(Kept);
			}
		}
		for (const TPair<double, int32>& One : Near)
		{
			int32 Free = BeamOwner.Find(INDEX_NONE);
			if (Free == INDEX_NONE)
			{
				USpotLightComponent* Beam = NewObject<USpotLightComponent>(this);
				Beam->SetMobility(EComponentMobility::Movable);
				Beam->IntensityUnits = ELightUnits::Candelas;
				Beam->Intensity = 0;
				Beam->AttenuationRadius = 4000;
				Beam->InnerConeAngle = 8;
				Beam->OuterConeAngle = 36;
				Beam->bUseTemperature = true;
				Beam->Temperature = 4300;
				Beam->CastShadows = false;
				Beam->IndirectLightingIntensity = 0;
				Beam->VolumetricScatteringIntensity = 0;
				Beam->SetupAttachment(GetRootComponent());
				Beam->RegisterComponent();
				Beams.Add(Beam);
				Free = BeamOwner.Add(INDEX_NONE);
			}
			BeamOwner[Free] = One.Value;
		}
	}
	for (int32 i = 0; i < Beams.Num(); ++i)
	{
		const bool bOn = Lit(BeamOwner[i]);
		if (Beams[i]->IsVisible() != bOn)
		{
			Beams[i]->SetVisibility(bOn);
		}
		if (!bOn)
		{
			BeamOwner[i] = INDEX_NONE;
			continue;
		}
		const FDrawn& Drawn = Vehicles[BeamOwner[i]];
		const FTransform& At = Drawn.At;
		Beams[i]->SetWorldLocationAndRotation(At.TransformPosition(FVector(Drawn.Size.X / 2 + 12, 0, 70)), At.GetRotation() * FRotator(-5, 0, 0).Quaternion());
		// comes and goes softly at the end of its reach
		const float Away = FVector::Dist(At.GetLocation(), Eye);
		Beams[i]->SetIntensity(BeamCandela * FMath::Clamp((BeamReach - Away) / 2000, 0.f, 1.f) * (Models[Drawn.Model].bLean ? .5f : 1.f));
	}
}

void AHoamatTrafficActor::TraceGround()
{
	// a few in each frame are compared with the ground that is really there
	const int32 Total = Vehicles.Num() + Persons.Num();
	int32 Traces = 0;
	for (int32 k = 0; k < Total && Traces < 6; ++k)
	{
		NextTrace = (NextTrace + 1) % FMath::Max(Total, 1);
		const bool bPerson = NextTrace >= Vehicles.Num();
		FDrawn& Drawn = bPerson ? Persons[NextTrace - Vehicles.Num()] : Vehicles[NextTrace];
		// a parked car stands on the ground that is drawn there, also far away; once is enough
		const bool bParked = Drawn.bShown && Drawn.bParked;
		if (bParked && Drawn.bOnGround)
		{
			continue;
		}
		if (!bParked && (!Drawn.bShown || FVector::DistSquared(Drawn.At.GetLocation(), Eye) > FMath::Square(bPerson ? 4000. : 8000.)))
		{
			Drawn.LiftGoal = Drawn.bShown ? Drawn.LiftGoal : 0;
			continue;
		}
		++Traces;
		const FVector Lane = Drawn.At.GetLocation() - FVector(0, 0, Drawn.Lift);
		const double Reach = bParked ? 400 : 90;
		Drawn.bOnGround = bParked;
		FHitResult Hit;
		FCollisionQueryParams Query(NAME_None, true, this);
		if (GetWorld()->LineTraceSingleByObjectType(Hit, Lane + FVector(0, 0, Reach), Lane - FVector(0, 0, Reach), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
		{
			Drawn.LiftGoal = Hit.ImpactPoint.Z - Lane.Z;
			Drawn.Lift = bParked ? Drawn.LiftGoal : Drawn.Lift;
		}
	}
}

float AHoamatTrafficActor::LiftOf(bool bPerson, int32 Index) const
{
	const TArray<FDrawn>& All = bPerson ? Persons : Vehicles;
	return All.IsValidIndex(Index) ? All[Index].Lift : 0;
}

int32 AHoamatTrafficActor::FindVehicle(const UPrimitiveComponent* Component) const
{
	const int32 Index = Boxes.IndexOfByPredicate([&](const UBoxComponent* Box) { return Box == Component; });
	return Index == INDEX_NONE ? INDEX_NONE : BoxOwner[Index];
}

int32 AHoamatTrafficActor::FindPerson(const UPrimitiveComponent* Component) const
{
	const int32 Index = Capsules.IndexOfByPredicate([&](const UCapsuleComponent* Capsule) { return Capsule == Component; });
	return Index == INDEX_NONE ? INDEX_NONE : CapsuleOwner[Index];
}

void AHoamatTrafficActor::RemoveCollision(int32 Vehicle)
{
	if (Vehicles.IsValidIndex(Vehicle) && Vehicles[Vehicle].Collision != INDEX_NONE)
	{
		const int32 Index = Vehicles[Vehicle].Collision;
		Boxes[Index]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BoxOwner[Index] = INDEX_NONE;
		Vehicles[Vehicle].Collision = INDEX_NONE;
	}
}

int32 AHoamatTrafficActor::RidersOnParked(int32& Bikes) const
{
	int32 Riders = 0;
	Bikes = 0;
	for (const FDrawn& Drawn : Vehicles)
	{
		if (!Drawn.bShown || !Drawn.bParked || !Models.IsValidIndex(Drawn.Model) || !Models[Drawn.Model].bLean)
		{
			continue;
		}
		++Bikes;
		// found by shape and place, not by the flag that hides them: simple boxes higher than the seat are a person
		const TArray<FHoamatTrafficPart>& Parts = Models[Drawn.Model].Parts;
		for (int32 i = 0; i < Parts.Num(); ++i)
		{
			FTransform At;
			if (Drawn.Slots[i] != INDEX_NONE && Batches[Parts[i].Batch].bPlain && Parts[i].At.Z > 115
				&& Components[BatchOf(Parts[i], Drawn)]->GetInstanceTransform(Drawn.Slots[i], At) && !At.GetScale3D().IsNearlyZero())
			{
				++Riders;
				break;
			}
		}
	}
	return Riders;
}

int32 AHoamatTrafficActor::NumInstances() const
{
	int32 Count = 0;
	for (const FBatch& Batch : Batches)
	{
		Count += Batch.Transforms.Num() - Batch.Free.Num();
	}
	return Count;
}
