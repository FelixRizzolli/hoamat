#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatVehicleTypes.h"
#include "HoamatVehicleDamageComponent.generated.h"

class AHoamatVehicle;
class UHoamatPuffs;
class UHoamatVehicleMovement;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/** Dents, doors, panes, tyres, smoke and fire of one vehicle */
UCLASS()
class UHoamatVehicleDamageComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHoamatVehicleDamageComponent();

	void SetUp(AHoamatVehicle* InVehicle, UHoamatVehicleMovement* InMovement);
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

	void Hit(const FHoamatImpact& Impact);
	void Puncture(int32 Wheel);
	void Ignite();
	void Extinguish();
	void Repair();
	/** Water in the engine: it stops for good, and nothing burns any more */
	void Drown();
	void Open(FName Which, bool bOpen);
	void Apply(const FHoamatVehicleDamage& Saved);

	/** From vehicle to mesh coordinates */
	FVector ShiftOf(const UStaticMeshComponent* Mesh) const;

	FHoamatVehicleDamage State;

private:
	struct FPart
	{
		const FHoamatPartLook* Look = nullptr;
		TArray<UStaticMeshComponent*> Meshes;
		float Angle = 0;
		float Speed = 0;
		/** Index in the carriers of the vehicle, -1: fixed to the body */
		int32 Carrier = -1;
	};

	void AddDent(const FVector& Position, const FVector& Push, float Radius);
	void HitParts(const FVector& Position, float Reach, const FHoamatImpact& Impact);
	void SetPart(FPart& Part, EHoamatPartState To, bool bThrow);
	void MovePart(FPart& Part, float DeltaTime);
	void PlacePart(const FPart& Part);
	EHoamatPartState StateOf(const FPart& Part) const { return State.Parts.FindRef(Part.Look->Name); }
	void UpdateEngine();
	void UpdateLook();
	void Smoke(float DeltaTime);
	void TyreClouds(float DeltaTime);
	void BurnOut();
	FVector EnginePlace() const;

	UPROPERTY()
	TObjectPtr<AHoamatVehicle> Vehicle;

	UPROPERTY()
	TObjectPtr<UHoamatVehicleMovement> Movement;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> PartMeshes;

	/** Materials that show dents, with the shift from vehicle to mesh coordinates */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Skins;
	TArray<FVector> SkinShifts;

	UPROPERTY()
	TObjectPtr<UHoamatPuffs> Puffs;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> FireLight;

	TArray<FPart> Parts;
	float SmokeDue = 0;
	float CloudDue = 0;
};
