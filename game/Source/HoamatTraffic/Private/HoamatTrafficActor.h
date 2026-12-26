#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatTrafficActor.generated.h"

class UBoxComponent;
class UCapsuleComponent;
class UInstancedStaticMeshComponent;
class USpotLightComponent;
class UMaterialInterface;
class UStaticMesh;

/** What a part does while the vehicle or the person moves */
enum class EHoamatTrafficPart : uint8 { Fixed, Wheel, LegL, LegR, ArmL, ArmR, LampBrake, LampLeft, LampRight, LampBlueL, LampBlueR, LampFront, LampRear };

struct FHoamatTrafficPart
{
	EHoamatTrafficPart Role = EHoamatTrafficPart::Fixed;
	int32 Batch = INDEX_NONE;			// or the first of a row of them, one for each paint
	bool bPaintBatch = false;
	bool bSteer = false;
	bool bDriver = false;				// belongs to the driver: gone when nobody sits there
	bool bNearOnly = false;
	FVector At = FVector::ZeroVector;
	FQuat Turn = FQuat::Identity;
	FVector Scale = FVector::OneVector;
	FVector MeshCentre = FVector::ZeroVector;
	float Radius = 30;
	float Pivot = 0;
	FName Colour;						// paint, clothes, clothes2, hair, or none: Fill
	FLinearColor Fill = FLinearColor::White;
};

struct FHoamatTrafficModel
{
	FName Name;
	TArray<FName> Kinds;
	FString Real;
	TArray<FLinearColor> Paint;
	TArray<FHoamatTrafficPart> Parts;
	FVector Box = FVector(400, 170, 140);
	bool bLean = false;
};

/** Where one vehicle or person is in this frame */
struct FHoamatTrafficDraw
{
	uint32 Id = 0;
	int32 Model = 0;
	uint8 Look = 0;
	FTransform At;
	float Speed = 0;					// cm/s, below 0 backwards
	float YawRate = 0;					// radians a second
	uint8 Lights = 0;					// HoamatTraffic::ELights
	bool bLamps = false;
	bool bParked = false;
	bool bDriver = true;
	uint8 Posture = 0;					// EHoamatPosture, for persons
};

/** Draws the traffic with instanced meshes and gives the nearest vehicles and persons a collision */
UCLASS(Transient, NotPlaceable)
class AHoamatTrafficActor : public AActor
{
	GENERATED_BODY()

public:
	AHoamatTrafficActor();

	/** Reads looks.json and loads the meshes */
	void Load(const FString& File);

	/** Model for a kind: always the same for the same look */
	int32 ModelFor(FName Kind, uint8 Look) const;
	const FHoamatTrafficModel& GetModel(int32 Index) const { return Models[Index]; }

	void Begin(const FVector& Eye, float DeltaTime, double Time);
	void DrawVehicle(int32 Index, const FHoamatTrafficDraw& Draw);
	void HideVehicle(int32 Index);
	void DrawPerson(int32 Index, const FHoamatTrafficDraw& Draw);
	void HidePerson(int32 Index);
	void Finish();

	/** Height of the ground compared with the lanes, followed smoothly near the player */
	float LiftOf(bool bPerson, int32 Index) const;

	/** Vehicle or person that owns a collision, INDEX_NONE for others */
	int32 FindVehicle(const UPrimitiveComponent* Component) const;
	int32 FindPerson(const UPrimitiveComponent* Component) const;
	/** Takes the collision away at once, because a real vehicle comes into this place */
	void RemoveCollision(int32 Vehicle);
	bool HasCollision(int32 Vehicle) const { return Vehicles.IsValidIndex(Vehicle) && Vehicles[Vehicle].Collision != INDEX_NONE; }

	int32 NumInstances() const;

	/** Riders that are really drawn on parked two-wheelers: must be 0. Bikes: how many of these stand here */
	int32 RidersOnParked(int32& Bikes) const;

	/** Seconds since the last reset: instances, collision, ground */
	FVector Seconds = FVector::ZeroVector;

private:
	struct FBatch
	{
		TArray<FTransform> Transforms;
		TArray<FTransform> Before;			// of the last frame: without them moving things look torn (temporal anti-aliasing)
		TArray<float> Custom;
		TArray<int32> Free;
		TArray<uint8> Fresh;				// how many frames this instance is still to be sent: when it moved and once more after that
		bool bSettle = false;				// moved in the last frame
		bool bMoved = false, bColoured = false, bGrown = false;
		bool bPlain = false;
	};

	struct FDrawn
	{
		uint32 Id = 0;
		int32 Model = INDEX_NONE;
		uint8 Look = 0;
		uint8 Lit = 0;
		bool bNear = false;
		TArray<int32> Slots;
		FTransform At;
		FVector Size = FVector::ZeroVector;
		float Spin = 0, Steer = 0, Lean = 0, Lift = 0, LiftGoal = 0;
		double Phase = 0;
		int32 Collision = INDEX_NONE;
		bool bShown = false;
		bool bParked = false, bOnGround = false, bDriver = true;
		uint8 Posture = 0;
		float Speed = 0;
	};

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;

	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> Boxes;

	UPROPERTY()
	TArray<TObjectPtr<UCapsuleComponent>> Capsules;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Plain;

	/** The light that the nearest vehicles throw on the road at night, made when it is first needed */
	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> Beams;
	TArray<int32> BeamOwner;
	double NextBeams = 0;

	TArray<FBatch> Batches;
	TArray<FTransform> SendNow, SendBefore;
	TArray<FHoamatTrafficModel> Models;		// the last one is the person
	TMap<FName, TArray<int32>> ByKind;
	TArray<FLinearColor> Clothes, Clothes2, Hair;
	TArray<FDrawn> Vehicles, Persons;
	TArray<int32> BoxOwner, CapsuleOwner;
	FVector Origin = FVector::ZeroVector;
	FVector Eye = FVector::ZeroVector;
	float Delta = 0;
	double Now = 0;
	int32 NextTrace = 0;
	bool bBlinkOn = false, bBlueOn = false;

	int32 AddBatch(UStaticMesh* Mesh, UMaterialInterface* PaintBase, const FLinearColor& Paint, bool bPlain);
	/** The badges to show: one switch in looks.json, never both sets, and the real one where there is no other */
	bool bOwnBadges = false;
	FString WithBadges(const FString& Path) const;
	/** The copy of a vehicle material that may be used for instances, see import_traffic.py */
	static UMaterialInterface* ForInstances(UMaterialInterface* Material);
	bool ReadModel(const class FJsonObject& Json, bool bSimple, FHoamatTrafficModel& Model);
	int32 PlainBatch(const FString& Shape);
	void AddLamps(FHoamatTrafficModel& Model, const FVector* Blue, const FJsonObject* Given);
	void Show(FDrawn& Drawn, const FHoamatTrafficDraw& Draw, bool bPerson);
	void Hide(FDrawn& Drawn);
	int32 BatchOf(const FHoamatTrafficPart& Part, const FDrawn& Drawn) const;
	void PlaceCollision();
	void TraceGround();
	void PlaceBeams();
	TMap<FString, int32> PlainBatches;
};
