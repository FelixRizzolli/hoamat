#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HoamatVehicleData.generated.h"

class UHoamatSurfaceTable;
class UMaterialInterface;
class UStaticMesh;

UENUM(BlueprintType)
enum class EHoamatGearbox : uint8
{
	/** Clutch and gears, shifted by the driver or by the game for him */
	Manual,
	/** Torque converter, creeps in gear */
	Automatic,
	/** One ratio that changes without steps: Vario tractors, scooters with a belt */
	Stepless
};

/** One axle with one or two equal wheels, front to rear. Lengths in cm. */
USTRUCT(BlueprintType)
struct FHoamatAxle
{
	GENERATED_BODY()

	/** Centre of the right wheel, the left one is mirrored. Y = 0: one wheel in the middle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axle")
	FVector Position = FVector(130, 76, 31);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axle")
	float Radius = 31;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axle")
	float Width = 18;

	/** Of one wheel in kg m2. 0: from its size */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Axle")
	float Inertia = 0;

	/** Natural frequency of the body on this spring, Hz */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float Frequency = 1.6f;

	/** Part of the critical damping */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float Damping = 0.45f;

	/** Travel from standing up to the stop */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float Bump = 9;

	/** Stiffness of the roll bar as a part of the spring */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float RollBar = 0.4f;

	/** Height above the ground */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float RollCentre = 5;

	/** Friction on dry asphalt */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float Grip = 1;

	/** Sideways grip as a part of it */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float SideGrip = 0.95f;

	/** Grip lost when the load doubles */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float LoadLoss = 0.12f;

	/** Load in kg on one side at which the tyre has its Grip. 0: what the vehicle weighs there on its own.
		For vehicles that carry much more than themselves, like a lorry under a semi-trailer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float RatedLoad = 0;

	/** Slip with the best grip, along the wheel */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float PeakSlip = 0.11f;

	/** Slip angle with the best grip, degrees */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float PeakAngle = 8;

	/** Way the tyre rolls until its force has built up */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float Relaxation = 12;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float Rolling = 0.013f;

	/** Grip on loose ground, snow and ice compared with a road tyre */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tyre")
	float LooseGrip = 1;

	/** Nm for one wheel */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brake")
	float Brake = 900;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Brake")
	float Handbrake = 0;

	/** Largest angle of the inner wheel, degrees. A rear axle that steers has a negative one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steering")
	float Steer = 0;

	/** Part of the drive torque, all axles together 1 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float DriveShare = 0;

	/** Limited slip differential: locking torque as a part of the drive torque */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float SlipLimit = 0;

	/** Locking torque that is always there, Nm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float SlipPreload = 0;

	/** The driver can lock the differential */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	bool bCanLock = false;
};

/** Where somebody sits, and the door used for it */
USTRUCT(BlueprintType)
struct FHoamatSeat
{
	GENERATED_BODY()

	/** Hip of the person */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	FVector Position = FVector(0, -36, 55);

	/** Which way the person looks, degrees from the front */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	float Yaw = 0;

	/** Where the person stands beside the vehicle before and after, on the ground */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	FVector Exit = FVector(20, -140, 0);

	/** Part that opens for it, for example DoorFL */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	FName Door;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	bool bDriver = false;

	/** Sits on it like on a saddle */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Seat")
	bool bSaddle = false;
};

/** A part that opens or comes off, with its panes and badges. A model can have any number of them. */
USTRUCT(BlueprintType)
struct FHoamatPartLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	TObjectPtr<UStaticMesh> GlassMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	TObjectPtr<UStaticMesh> BadgesMesh;

	/** Meshes that only some skins show, for example lettering on this part */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	TArray<TObjectPtr<UStaticMesh>> ExtraMeshes;

	/** Hinge, or the middle of a bumper */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FVector Pivot = FVector::ZeroVector;

	/** Where the hinge is inside the mesh file */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FVector MeshPivot = FVector::ZeroVector;

	/** Axis it opens around, and how far, degrees. 0: it does not turn */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FVector Axis = FVector(0, 0, 1);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	float OpenAngle = 0;

	/** Sliding doors: how far it moves when it opens, cm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FVector Slide = FVector::ZeroVector;

	/** Moves together with "Steer", "Crank", "PedalL", "PedalR", "Stand" or with a wheel such as "WheelFL" (mudguards). None: with the body */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	FName On;

	/** Cannot be opened, hangs down when it is loose: bumpers */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	bool bHangs = false;

	/** Hits in km/h that open its lock and that tear it off */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	float LooseFrom = 26;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	float LostFrom = 50;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Part")
	float Mass = 18;

	bool Opens() const { return !bHangs && (OpenAngle > 0 || !Slide.IsZero()); }
	/** End of the way. Sliding parts count from 0 to 90 too. */
	float Limit() const { return OpenAngle > 0 ? OpenAngle : Slide.IsZero() ? 0 : 90; }
};

/** Colours and lettering of one version of a vehicle: private, village police ... */
USTRUCT(BlueprintType)
struct FHoamatVehicleSkin
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skin")
	FName Name;

	/** By material slot. Slots that are not named keep the colour of the model */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skin")
	TMap<FName, FLinearColor> Colours;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skin")
	TArray<TObjectPtr<UStaticMesh>> HiddenMeshes;
};

/**
 * Everything that makes one vehicle different from another. The assets are generated from
 * Content/Python/vehicles.json. Lengths are in cm, seen from the ground under the middle of the
 * vehicle: X forward, Y right, Z up.
 */
UCLASS(BlueprintType)
class HOAMATVEHICLES_API UHoamatVehicleData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Name")
	FText DisplayName;

	/** Key in vehicles.json, for save games */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Name")
	FName Key;

	/** car, tractor, scooter, ... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Name")
	FName Kind;

	// Looks. Swap these meshes to use a better model; the physics does not depend on them.
	// Body, glass, interior and badges have their origin on the ground at the centre. Every wheel turns
	// around the centre of its mesh bounds, so it may sit anywhere in its own file.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> BodyMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> GlassMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> InteriorMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> BadgesMesh;

	/** One for every wheel: front left, front right, rear left, ... A single wheel counts as left. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TArray<TObjectPtr<UStaticMesh>> WheelMeshes;

	/** Fork and handlebar of vehicles with a single front wheel */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UStaticMesh> SteerMesh;

	/** Smoke, fire and dust */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UMaterialInterface> PuffMaterial;

	/** Bicycles: axis of the cranks and of the two pedals. The parts Crank, PedalL and PedalR turn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector CrankPivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector PedalLPivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector PedalRPivot = FVector::ZeroVector;

	/** The part Stand folds out around this axis, by this many degrees, when nobody sits on it */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector StandPivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector StandAxis = FVector(0, 1, 0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float StandAngle = 0;

	/** Shape of the low beam. Without it the light is a plain cone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TObjectPtr<UMaterialInterface> BeamMaterial;

	/** Brightest point of the low beam, both lamps together, cd */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float HeadlampCandela = 14000;

	/** Weak light in the cabin with lamps on, cd. Less where bright displays lie near it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float CabinCandela = .35f;

	/** Colour of the lamps as the driver sees it, K */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float HeadlampKelvin = 4300;

	/** Of the headlamps above the ground */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float HeadlampHeight = 65;

	/** A point on the steering axis, and how far the axis leans back, degrees */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector SteerPivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	float SteerRake = 0;

	/** Where the steering axis is inside the mesh file */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FVector SteerMeshPivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TArray<FHoamatPartLook> Parts;

	/** The first one is the usual one */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TArray<FHoamatVehicleSkin> Skins;

	// Chassis: the collision box and the mass properties.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector BoxSize = FVector(400, 170, 110);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector BoxCentre = FVector(0, 0, 85);

	/** With driver, kg */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	float Mass = 1300;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector CentreOfMass = FVector(10, 0, 55);

	/** Distance at which the mass would turn like the vehicle: around X, Y and Z. cm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	FVector Gyration = FVector(58, 120, 124);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	float DragCoefficient = 0.32f;

	/** Frontal area, m2 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Chassis")
	float FrontalArea = 1.9f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheels")
	TArray<FHoamatAxle> Axles;

	// Engine and gearbox
	/** Points of (rpm, torque in Nm) at full throttle */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<FVector2D> TorqueCurve;

	/** Where the smoke comes out. 0: under a bonnet at the front */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	FVector EnginePlace = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float MaxRPM = 6000;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float IdleRPM = 850;

	/** Turning parts of the engine, kg m2 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float EngineInertia = 0.15f;

	/** Braking torque of the closed throttle at idle and at MaxRPM, Nm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	FVector2D EngineBrake = FVector2D(10, 35);

	/** Seconds until the brakes have full pressure, about 0.5 for the air brakes of a truck */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float BrakeDelay = 0;

	/** Seconds until a turbo has its pressure */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float TurboLag = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	EHoamatGearbox Gearbox = EHoamatGearbox::Manual;

	/** Stepless: the shortest and the longest ratio */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<float> GearRatios;

	/** 0: no reverse gear, the driver pushes with the feet */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ReverseRatio = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float FinalRatio = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float Efficiency = 0.92f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ShiftUpRPM = 5200;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ShiftDownRPM = 2000;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ShiftTime = 0.35f;

	/** Engine speed while the clutch slips at full throttle */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float LaunchRPM = 2500;

	/** Most the clutch carries, Nm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ClutchTorque = 250;

	/** Stepless: most torque on all driven wheels together, Nm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float MaxPull = 0;

	/** The throttle closes at this speed. 0 means no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float SpeedLimitKmh = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float ReverseLimitKmh = 0;

	/** Differential between the axles: as SlipLimit and SlipPreload of an axle */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float CentreSlipLimit = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	float CentrePreload = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	bool bCanLockCentre = false;

	/** One axle is only driven when switched on. Without a centre differential, so it is locked then. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	bool bPartTimeFourWheel = false;

	/** Which one: 0 the front axle, 1 the rear axle of a front-driven car */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	int32 SwitchedAxle = 0;

	// What the real vehicle has
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists")
	bool bHasABS = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assists")
	bool bHasTractionControl = false;

	// Two-wheelers
	/** Largest lean in a bend, degrees. 0: does not lean */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lean")
	float MaxLean = 0;

	/** Lean on the side stand, degrees, to the left negative */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lean")
	float StandLean = 0;

	// People and trailers
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "People")
	TArray<FHoamatSeat> Seats;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hitch")
	bool bHasHitch = false;

	/** Coupling at the rear for something to pull */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hitch")
	FVector Hitch = FVector(-200, 0, 45);

	/** Eye of the drawbar, for trailers */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hitch")
	bool bHasDrawbar = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hitch")
	FVector Drawbar = FVector(300, 0, 45);

	// Cameras
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	float ChaseDistance = 600;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	float ChaseHeight = 180;

	/** Second camera: above the bonnet for closed bodies, the driver's head for an open cab */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	FVector DriverEye = FVector(70, 0, 130);

	int32 NumWheels() const
	{
		int32 Count = 0;
		for (const FHoamatAxle& Axle : Axles)
		{
			Count += Axle.Position.Y > 0 ? 2 : 1;
		}
		return Count;
	}
};

/** The vehicles the player can switch between, in this order. */
UCLASS(BlueprintType)
class HOAMATVEHICLES_API UHoamatVehicleCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicles")
	TArray<TObjectPtr<UHoamatVehicleData>> Vehicles;

	/** The game finds it by its path. Named here so that it is packed with the game. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicles")
	TObjectPtr<UHoamatSurfaceTable> Surfaces;
};
