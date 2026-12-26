#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "HoamatVehicleTypes.h"
#include "HoamatVehicle.generated.h"

class AHoamatVehicle;
class UBoxComponent;
class UCameraComponent;
class UHoamatVehicleDamageComponent;
class UHoamatVehicleData;
class UHoamatVehicleMovement;
class UPhysicsConstraintComponent;
class UPointLightComponent;
class USpotLightComponent;
class USpringArmComponent;
class UStaticMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatVehicleImpact, AHoamatVehicle*, Vehicle, const FHoamatImpact&, Impact);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatVehiclePartChanged, AHoamatVehicle*, Vehicle, FName, Part);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatVehicleEvent, AHoamatVehicle*, Vehicle);

/**
 * A drivable vehicle with any number of wheels: cars, tractors, three-wheelers, scooters, trailers. A box
 * carries the physics, the meshes are only looks, and all numbers come from a UHoamatVehicleData. Set
 * Data between SpawnActorDeferred and FinishSpawning.
 */
UCLASS()
class HOAMATVEHICLES_API AHoamatVehicle : public APawn
{
	GENERATED_BODY()

public:
	AHoamatVehicle();

	/** Puts a new vehicle on the ground */
	UFUNCTION(BlueprintCallable, Category = "Vehicle", meta = (WorldContext = "Context"))
	static AHoamatVehicle* SpawnVehicle(const UObject* Context, UHoamatVehicleData* VehicleData, FVector Ground, FRotator Facing);

	virtual void PreInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	TObjectPtr<UHoamatVehicleData> Data;

	// Driving by the player. Throttle and brake are 0..1, steering is -1 (left) to 1 (right) of what the
	// speed allows. Holding the brake at standstill drives backwards.
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetThrottle(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetBrake(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetSteering(float Value);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void SetHandbrake(bool bOn);

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	bool GetHandbrake() const;

	/** Driving by an AI, in real units. Works without a controller; call StopDriverInput to get out. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|AI")
	void SetDriverInput(const FHoamatDriverInput& Input);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|AI")
	void StopDriverInput();

	// Engine and gearbox
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetEngineOn(bool bOn);

	/** With bAutoGears off. -1 is reverse */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetGear(int32 Gear);

	/** Pedal 0..1, with bAutoClutch off. The engine can stall. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetClutch(float Value);

	/** Front axle of a part time four-wheel drive */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetFourWheelDrive(bool bOn);

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	bool IsFourWheelDrive() const;

	/** True if the driver can switch the front axle on and off */
	UFUNCTION(BlueprintPure, Category = "Vehicle")
	bool HasSwitchableFrontAxle() const;

	/** Locks the differentials the vehicle can lock */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetDifferentialLocks(bool bFront, bool bRear, bool bCentre);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Drive")
	void SetAids(const FHoamatDriveAids& Aids);

	UFUNCTION(BlueprintPure, Category = "Vehicle|Drive")
	FHoamatDriveAids GetAids() const;

	/** Puts the vehicle back on its wheels where it is */
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void ResetUpright();

	/** Moves the vehicle so that its wheels stand on this ground point, and stops it */
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void PlaceOnGround(FVector Ground, FRotator Facing);

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void ToggleCamera();

	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void TurnCamera(float Degrees);

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	float GetSpeedKmh() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	int32 GetGear() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	float GetRpm() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	int32 GetWheelsOnGround() const;

	UFUNCTION(BlueprintPure, Category = "Vehicle")
	const FHoamatVehicleTelemetry& GetTelemetry() const { return Telemetry; }

	// People
	UFUNCTION(BlueprintPure, Category = "Vehicle|People")
	int32 GetNumSeats() const;

	/** Hip of the person on this seat, in the world */
	UFUNCTION(BlueprintPure, Category = "Vehicle|People")
	FTransform GetSeat(int32 Index) const;

	/** Where to attach somebody who shall move with the seat, lean included */
	UFUNCTION(BlueprintPure, Category = "Vehicle|People")
	USceneComponent* GetSeatPoint(int32 Index) const;

	/** Where to stand beside the vehicle to get in or out, on the ground. False: something is in the way. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|People")
	bool FindExit(int32 Index, FTransform& Exit) const;

	/** Seats are only counted here, the walking system moves the person */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|People")
	bool TakeSeat(int32 Index, AActor* Person);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|People")
	void LeaveSeat(AActor* Person);

	UFUNCTION(BlueprintPure, Category = "Vehicle|People")
	AActor* GetPersonOn(int32 Index) const;

	/** Somebody drives: a controller, an AI input or a person on the driver's seat */
	UFUNCTION(BlueprintPure, Category = "Vehicle|People")
	bool HasDriver() const;

	/** A player sits in it, on any seat */
	bool HasPlayer() const;

	// Parts and damage
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void OpenPart(FName Part, bool bOpen);

	UFUNCTION(BlueprintPure, Category = "Vehicle|Damage")
	EHoamatPartState GetPart(FName Part) const;

	/** All parts this vehicle has: DoorFL, Bonnet, MirrorL ... */
	UFUNCTION(BlueprintPure, Category = "Vehicle|Parts")
	TArray<FName> GetPartNames() const;

	/** Headlamps with the tail lamps, and which indicators blink: -1 left, 1 right, 2 all, 0 none. Brake and reversing
		lamps and the instruments work by themselves. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Look")
	void SetLights(bool bHeadlamps, int32 Blink = 0);

	/** Flashing lights of police, ambulance and fire brigade. Nothing happens if this look has none. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Look")
	void SetBlueLight(bool bOn);

	/** -1 left, 1 right, 2 both, 0 none, as given to SetLights */
	UFUNCTION(BlueprintPure, Category = "Vehicle")
	int32 GetBlinker() const { return Blinker; }

	UFUNCTION(BlueprintPure, Category = "Vehicle|Look")
	bool IsBlueLightOn() const { return bBlue; }

	UFUNCTION(BlueprintPure, Category = "Vehicle|Look")
	bool AreHeadlampsOn() const { return bLamps; }

	/** Colours and lettering, one of GetSkinNames. False if this vehicle has no such skin */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Look")
	bool SetSkin(FName Name);

	/** None: the vehicle has only one look */
	UFUNCTION(BlueprintPure, Category = "Vehicle|Look")
	FName GetSkin() const { return Skin; }

	UFUNCTION(BlueprintPure, Category = "Vehicle|Look")
	TArray<FName> GetSkinNames() const;

	/** Hits the bodywork: with a bat, by an explosion, by the test. Strength in km/h like FHoamatImpact. */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void Damage(FVector Location, FVector Direction, float Strength);

	/** Lets the air out */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void PunctureTyre(int32 Wheel);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void Ignite();

	/** The fire brigade, or a lot of luck */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void Extinguish();

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Damage")
	void Repair();

	UFUNCTION(BlueprintPure, Category = "Vehicle|Damage")
	const FHoamatVehicleDamage& GetDamage() const;

	/** A scooter that lies on its side */
	UFUNCTION(BlueprintPure, Category = "Vehicle")
	bool IsDown() const;

	// Trailers
	/** Couples a trailer: it is moved so that its drawbar meets the hitch */
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Hitch")
	bool HitchTo(AHoamatVehicle* Trailer);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Hitch")
	void Unhitch();

	UFUNCTION(BlueprintPure, Category = "Vehicle|Hitch")
	AHoamatVehicle* GetTrailer() const;

	// Saving. As a struct, or as bytes for a save system that knows no vehicles.
	UFUNCTION(BlueprintCallable, Category = "Vehicle|Save")
	FHoamatVehicleSave GetSave() const;

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Save")
	void ApplySave(const FHoamatVehicleSave& Save);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Save")
	static TArray<uint8> ToBytes(const FHoamatVehicleSave& Save);

	UFUNCTION(BlueprintCallable, Category = "Vehicle|Save")
	static bool FromBytes(const TArray<uint8>& Bytes, FHoamatVehicleSave& Save);

	// Events
	/** Bodywork against something, from about 3 km/h on */
	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehicleImpact OnImpact;

	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehiclePartChanged OnPartChanged;

	/** A pane broke, for the sound */
	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehicleImpact OnGlassBroken;

	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehicleEvent OnFire;

	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehicleEvent OnBurntOut;

	/** A two-wheeler threw off its rider */
	UPROPERTY(BlueprintAssignable, Category = "Vehicle")
	FHoamatVehicleEvent OnFall;

private:
	friend class UHoamatVehicleDamageComponent;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> Chassis;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Glass;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Interior;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Badges;

	/** Fork and handlebar */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Steer;

	/** Front left, front right, rear left, rear right for four wheels; otherwise as in the data */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UHoamatVehicleMovement> Movement;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UHoamatVehicleDamageComponent> Wreck;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> ChaseArm;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> DriverCamera;

	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> SeatPoints;

	/** How fork and wheels have moved from where they are drawn in the model, for parts on them. Fork first. */
	TArray<FTransform> Carriers;
	/** Cranks of a bicycle, and its stand from 0 folded to 1 */
	double CrankAngle = 0;
	float StandOut = 0;

	UPROPERTY()
	TObjectPtr<UPhysicsConstraintComponent> Coupling;

	UPROPERTY(Transient)
	FHoamatVehicleTelemetry Telemetry;

	UFUNCTION()
	void OnChassisHit(UPrimitiveComponent* HitComponent, AActor* Other, UPrimitiveComponent* OtherComponent, FVector Impulse, const FHitResult& Hit);

	void UpdateWheelMeshes();
	void UpdateLights();
	/** Needles of the dials, see turned() of the importer */
	void UpdateGauges();
	void PlaceWheelMesh(int32 Index, const FVector& Hub, const FQuat& Turn);
	/** From the ground under the middle of the vehicle to the chassis box */
	FVector ToChassis(const FVector& Point) const;

	TArray<TWeakObjectPtr<AActor>> People;
	FName Skin;
	TWeakObjectPtr<AHoamatVehicle> Trailer;
	float CameraTurn = 0;
	float FlippedTime = 0;
	/** Crash that is still being added up */
	UPROPERTY(Transient)
	FHoamatImpact Pending;
	double LastImpact = -1;
	float LastStrength = 0;
	bool bAiDrives = false;
	bool bLamps = false;
	bool bBlue = false;
	/** Mesh with the blue lamps, if the present look has them */
	const UStaticMeshComponent* FindBlueLamp() const;
	int32 Blinker = 0;
	/** What the materials show now: instruments, headlamps, red lamps, reversing lamps; left, right */
	FVector4f LampLight = FVector4f(-1, 0, 0, 0);
	FVector4f BlinkLight = FVector4f(0, 0, 0, 0);
	FVector2f BlueNow = FVector2f(0, 0);
	/** Blue light on the surroundings */
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> BlueGlow;

	/** What the instruments light up in the cabin at night, only for the player */
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> CabinGlow;
	/** Light on the road, only while the headlamps are on */
	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> Beam;
};
