#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPersonMovement.generated.h"

UENUM(BlueprintType)
enum class EHoamatGait : uint8
{
	Walk,
	Jog,
	Sprint,
};

UENUM(BlueprintType)
enum class EHoamatClimb : uint8
{
	None,
	/** Over a low, thin obstacle with one hand on it */
	Vault,
	/** Onto something */
	Climb,
};

/** Something in front of the person that can be climbed */
struct HOAMATPLAYER_API FHoamatLedge
{
	EHoamatClimb Kind = EHoamatClimb::None;
	/** On the edge, in the middle of the person's path */
	FVector Edge = FVector::ZeroVector;
	/** Level direction into the obstacle */
	FVector Into = FVector::ForwardVector;
	/** Height of the edge above the feet */
	float Height = 0;
	/** Where the feet arrive */
	FVector Landing = FVector::ZeroVector;
};

/**
 * Asked for snow and wetness of the ground, by whoever knows the weather. Kind is filled in already
 * and may be changed.
 */
DECLARE_DELEGATE_ThreeParams(FHoamatGroundQuery, const UWorld*, const FVector& /*Where*/, FHoamatGround&);

/**
 * Walking with the weight of a person: gaits, slopes, slippery ground, snow, water, low walls.
 * Built on the character movement of the engine; all numbers come from player.json.
 */
UCLASS()
class HOAMATPLAYER_API UHoamatPersonMovement : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UHoamatPersonMovement();

	/** Set by the weather or the terrain, one for the game */
	static FHoamatGroundQuery& GroundQuery();

	void SetGait(EHoamatGait NewGait) { Gait = NewGait; }
	EHoamatGait GetGait() const { return Gait; }

	/** Part of all speeds, for example while carrying something heavy or limping */
	float SpeedScale = 1;

	/** Looks for a wall in front, from the feet up */
	FHoamatLedge FindLedge(const FVector& Direction) const;

	/** Starts to climb what FindLedge found */
	bool StartClimb(const FHoamatLedge& NewLedge);
	bool IsClimbing() const { return MovementMode == MOVE_Custom; }
	const FHoamatLedge& GetLedge() const { return Ledge; }
	/** 0 to 1 while climbing */
	float GetClimbProgress() const { return ClimbLength > 0 ? FMath::Clamp(ClimbTime / ClimbLength, 0.f, 1.f) : 0; }

	bool IsSliding() const { return bSliding; }
	const FHoamatGround& GetGround() const { return Ground; }
	/** Uphill is positive, as rise over run in the direction of movement */
	float GetSlope() const { return Slope; }
	/** Depth of the water around the feet in cm */
	float GetWaterDepth() const { return WaterDepth; }
	/** Water in front keeps the person from going on */
	bool IsStoppedByWater() const { return bStoppedByWater; }

	/** Slows down for a moment, for hard landings and stumbles */
	void Stagger(float Seconds);
	bool IsStaggering() const { return StaggerTime > 0; }

	/** Water depth at a point, 0 on land */
	float WaterAt(const FVector& Point, UPrimitiveComponent** Surface = nullptr) const;

	/** Last place where the person stood on dry, safe ground */
	const FVector& GetLastDry() const { return LastDry; }

	/** The person is in water that is too deep */
	FSimpleMulticastDelegate OnRescue;

	//~ UCharacterMovementComponent
	virtual float GetMaxSpeed() const override;
	virtual float GetMaxAcceleration() const override;
	virtual float GetMaxBrakingDeceleration() const override;
	virtual void StopMovementImmediately() override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;
	virtual FRotator GetDeltaRotation(float DeltaTime) const override;
	virtual bool CanAttemptJump() const override;

private:
	const FHoamatPlayerSettings* Settings = nullptr;

	EHoamatGait Gait = EHoamatGait::Jog;
	FHoamatGround Ground;
	FVector LastDry = FVector::ZeroVector;
	float Slope = 0;
	float WaterDepth = 0;
	float StaggerTime = 0;
	float DryTime = 0;
	/** How long the ground has been too steep */
	float SteepTime = 0;
	bool bSliding = false;
	bool bStoppedByWater = false;

	FHoamatLedge Ledge;
	FVector ClimbStart = FVector::ZeroVector;
	float ClimbTime = 0;
	float ClimbLength = 0;

	void ReadGround(float DeltaSeconds);
	/** Steepest slope for shoes on this ground, as wet as it is now */
	float HoldOf(const FHoamatGroundKind& Kind) const;
	void UpdateSlide(float DeltaSeconds);
	void Slide(float DeltaTime);
	/** Takes the part of a velocity away that leads into deep water */
	FVector KeepDry(const FVector& Wanted) const;
	FVector ClimbPoint(float Alpha) const;
	const FHoamatGroundKind* KindOf(const FHitResult& Hit) const;
};
