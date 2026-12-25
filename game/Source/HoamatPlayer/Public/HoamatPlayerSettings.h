#pragma once

#include "CoreMinimal.h"
#include "HoamatPlayerSettings.generated.h"

/** How well one kind of ground carries a person */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatGroundKind
{
	GENERATED_BODY()

	UPROPERTY()
	FName Id;

	/** Beginnings of the names of physical materials, meshes or components that belong to this kind */
	UPROPERTY()
	TArray<FString> Names;

	/** Speed compared with asphalt */
	UPROPERTY()
	float Speed = 1;

	/** Steepest slope in degrees that shoes hold on, dry and wet */
	UPROPERTY()
	float HoldDry = 42;

	UPROPERTY()
	float HoldWet = 36;

	/** Sliding friction on a slope that is too steep to stand on */
	UPROPERTY()
	float SlideFriction = 0.5f;

	/** Water: its surface is not ground */
	UPROPERTY()
	bool bWater = false;

	/** Water: depth in cm to assume where no measured river bed lies below the surface */
	UPROPERTY()
	float AssumedDepth = 0;
};

/** The ground under a person at one moment */
struct HOAMATPLAYER_API FHoamatGround
{
	FName Kind;
	float SnowDepth = 0;	// cm
	float Wetness = 0;		// 0 dry to 1 soaked
};

/** Speeds in cm/s, accelerations in cm/s2 */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatMoveSettings
{
	GENERATED_BODY()

	UPROPERTY() float Walk = 150;
	UPROPERTY() float Jog = 330;
	UPROPERTY() float Sprint = 650;
	UPROPERTY() float Crouch = 110;
	/** Part of the speed when walking backwards */
	UPROPERTY() float Backwards = 0.6f;
	UPROPERTY() float Acceleration = 700;
	/** What is left of the acceleration close to full sprint */
	UPROPERTY() float AccelerationAtSprint = 0.35f;
	UPROPERTY() float Braking = 750;
	/** How fast the direction of movement follows the input */
	UPROPERTY() float TurnGrip = 6;
	/** Turning speed in degrees per second, standing and sprinting */
	UPROPERTY() float TurnSlow = 540;
	UPROPERTY() float TurnFast = 220;
	UPROPERTY() float JumpSpeed = 300;
	UPROPERTY() float AirControl = 0.12f;
	UPROPERTY() float StepHeight = 35;
	/** Slower uphill: speed is multiplied with exp(-this * |rise/run + 0.05|), after Tobler */
	UPROPERTY() float SlopeSlowdown = 2.2f;
	/** Steeper ground than this is a wall, in degrees */
	UPROPERTY() float SteepestGround = 57;
	UPROPERTY() float SlideMaxSpeed = 900;
	UPROPERTY() float SlideSteering = 120;
	/** Speed left in 50 cm deep snow */
	UPROPERTY() float SnowSpeed = 0.35f;
	/** Deepest water a person walks into, cm */
	UPROPERTY() float WadeDepth = 55;
	/** Deeper than this brings the person back to the last dry place */
	UPROPERTY() float RescueDepth = 110;
	UPROPERTY() float CrouchHeight = 120;
	/** Landing speeds: knees bend hard, falls over */
	UPROPERTY() float HardLanding = 620;
	UPROPERTY() float FallOver = 950;
	/** Greatest pushing force in N, and the push that gets a resting thing going */
	UPROPERTY() float PushForce = 350;
};

/** Climbing over and onto things. Lengths in cm, times in seconds. */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatClimbSettings
{
	GENERATED_BODY()

	UPROPERTY() float Reach = 75;
	UPROPERTY() float LowestEdge = 38;
	UPROPERTY() float VaultHeight = 125;
	UPROPERTY() float VaultDepth = 60;
	UPROPERTY() float ClimbHeight = 205;
	UPROPERTY() float VaultSeconds = 0.75f;
	UPROPERTY() float ClimbSecondsLow = 0.8f;
	UPROPERTY() float ClimbSecondsHigh = 1.9f;
};

/** Health is 0 to 100. Nobody dies; at 0 a person is out cold for a while. */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatHealthSettings
{
	GENERATED_BODY()

	UPROPERTY() float RecoverAfter = 8;
	UPROPERTY() float RecoverPerSecond = 4;
	/** Without help it does not get better than this */
	UPROPERTY() float RecoverTo = 50;
	UPROPERTY() float OutSeconds = 7;
	UPROPERTY() float AfterwardsHealth = 35;
	/** Damage per cm/s above the speed at which a person falls over */
	UPROPERTY() float FallDamage = 0.09f;
	UPROPERTY() float VehicleDamage = 0.045f;
};

/** Fists, shoving, carrying. Lengths in cm, speeds in cm/s, impulses in Ns, energy in J. */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatHandSettings
{
	GENERATED_BODY()

	UPROPERTY() float PunchReach = 80;
	UPROPERTY() float PunchDamage = 9;
	UPROPERTY() float PunchSpeed = 130;
	UPROPERTY() float PunchImpulse = 28;
	/** Part of the balance that a blow takes; without balance a person falls */
	UPROPERTY() float PunchBalance = 0.4f;
	UPROPERTY() float ShoveReach = 65;
	UPROPERTY() float ShoveSpeed = 260;
	UPROPERTY() float ShoveImpulse = 90;
	UPROPERTY() float ShoveBalance = 0.6f;
	UPROPERTY() float BalancePerSecond = 0.25f;
	UPROPERTY() float CarryMass = 35;
	UPROPERTY() float CarrySize = 130;
	UPROPERTY() float ThrowSpeed = 1500;
	UPROPERTY() float ThrowEnergy = 190;
};

/** Reactions to vehicles and other hits. Speeds in cm/s. */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatHitSettings
{
	GENERATED_BODY()

	/** Slower vehicles only push the person aside */
	UPROPERTY() float FallOver = 330;
	/** Part of the vehicle's speed the body takes over */
	UPROPERTY() float Throw = 0.75f;
	UPROPERTY() float Lift = 120;
	UPROPERTY() float LieSeconds = 1.4f;
	UPROPERTY() float MostSeconds = 9;
	UPROPERTY() float GetUpSeconds = 2.4f;
};

USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatCameraSettings
{
	GENERATED_BODY()

	UPROPERTY() float Distance = 260;
	UPROPERTY() float SprintDistance = 300;
	UPROPERTY() float Shoulder = 42;
	UPROPERTY() float EyeHeight = 166;
	UPROPERTY() float CrouchEyeHeight = 108;
	UPROPERTY() float PivotAbove = -4;
	UPROPERTY() float FieldOfView = 72;
	UPROPERTY() float SprintFieldOfView = 78;
	UPROPERTY() float FirstPersonFieldOfView = 84;
	/** Part of the head movement that the first person camera takes over */
	UPROPERTY() float HeadMotion = 0.35f;
	UPROPERTY() float EyeForward = 13;
	UPROPERTY() float ProbeRadius = 14;
	UPROPERTY() float MouseSpeed = 1;
	/** Degrees per second at full stick */
	UPROPERTY() float StickSpeed = 160;
	UPROPERTY() float PitchMin = -75;
	UPROPERTY() float PitchMax = 65;
	UPROPERTY() float SwitchSeconds = 0.35f;
	UPROPERTY() float VehicleBlendSeconds = 0.9f;
};

/**
 * A pose made from a few targets. Lengths in cm as seen from the person: X forward, Y right, Z up from
 * the ground under the feet. The rest of the body comes from an idle animation and inverse kinematics.
 */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatStance
{
	GENERATED_BODY()

	UPROPERTY() FVector Pelvis = FVector(0, 0, 97);
	/** Pitch above zero leans back */
	UPROPERTY() FRotator PelvisTurn = FRotator::ZeroRotator;
	/** Degrees forward, shared by the bones of the spine and neck */
	UPROPERTY() float Spine = 0;
	UPROPERTY() float Neck = 0;
	UPROPERTY() FVector HandL = FVector(5, -30, 85);
	UPROPERTY() FVector HandR = FVector(5, 30, 85);
	/** 1 closes the hands around a bar: HandL and HandR are then points of the bar instead of the wrists */
	UPROPERTY() float Grip = 0;
	/** Direction of the bar on the side of the thumb */
	UPROPERTY() FVector BarL = FVector(0, 1, 0);
	UPROPERTY() FVector BarR = FVector(0, -1, 0);
	/** Ankles */
	UPROPERTY() FVector FootL = FVector(0, -12, 9);
	UPROPERTY() FVector FootR = FVector(0, 12, 9);
	/** Toes down, degrees */
	UPROPERTY() float FootPitch = 0;
	/** How far knees and elbows point to the side instead of forward and back, 0 to 1 */
	UPROPERTY() float KneesOut = 0.15f;
	UPROPERTY() float ElbowsOut = 0.5f;
	/** 0 leaves the arms to the animation */
	UPROPERTY() float Hands = 1;

	static FHoamatStance Mix(const FHoamatStance& A, const FHoamatStance& B, float Alpha);
};

/** Everything of Content/Hoamat/Player/player.json */
USTRUCT()
struct HOAMATPLAYER_API FHoamatPlayerSettings
{
	GENERATED_BODY()

	UPROPERTY() FHoamatMoveSettings Move;
	UPROPERTY() FHoamatClimbSettings Climb;
	UPROPERTY() FHoamatHitSettings Hit;
	UPROPERTY() FHoamatCameraSettings Camera;
	UPROPERTY() FHoamatHealthSettings Health;
	UPROPERTY() FHoamatHandSettings Hands;
	UPROPERTY() TArray<FHoamatGroundKind> Ground;
	UPROPERTY() TMap<FName, FHoamatStance> Stances;

	/** Stand-in body: mesh, physics asset and animation clips by role */
	UPROPERTY() FString Mesh;
	UPROPERTY() FString Physics;
	UPROPERTY() TMap<FName, FString> Clips;

	static const FHoamatPlayerSettings& Get();

	/** Reads one JSON file of Content/Hoamat/Player into a struct. Says in the log what is wrong. */
	static bool Read(const TCHAR* File, const UStruct* Type, void* Out);

	const FHoamatGroundKind* FindGround(FName Id) const;
	const FHoamatStance& Stance(FName Id) const;
};

/** Text with a key of Content/Hoamat/Player/texts.csv */
HOAMATPLAYER_API FText HoamatPlayerText(const FString& Key);
