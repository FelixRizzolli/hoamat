#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HoamatPersonMovement.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPerson.generated.h"

class UHoamatHands;
class UHoamatHealth;
class UHoamatInteractor;
class UHoamatPersonAnim;
class UHoamatPersonCamera;
class UHoamatRider;
struct FHoamatBodyInput;
struct FHoamatPersonMotion;
struct FHoamatPoser;

UENUM(BlueprintType)
enum class EHoamatPersonState : uint8
{
	/** Walks, climbs, falls */
	OnFoot,
	/** Moved by something else: a vehicle, a bench, a door */
	Held,
	/** Lies on the ground after a fall or a hit */
	Down,
	GettingUp,
};

/** A foot touches the ground: where, ground kind of player.json, speed in cm/s */
DECLARE_MULTICAST_DELEGATE_FourParams(FHoamatPersonStep, class AHoamatPerson& /*Person*/, const FVector& /*Where*/, FName /*Ground*/, float /*Speed*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatFellOver, class AHoamatPerson& /*Person*/, AActor* /*By*/);

/** What has to be saved about the player on foot */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatPersonSave
{
	GENERATED_BODY()

	UPROPERTY() FVector Feet = FVector::ZeroVector;
	UPROPERTY() float Yaw = 0;
	UPROPERTY() FRotator View = FRotator::ZeroRotator;
	UPROPERTY() bool bCrouched = false;
	UPROPERTY() bool bWalk = false;
	UPROPERTY() bool bFirstPerson = false;
	UPROPERTY() bool bLeftShoulder = false;
	UPROPERTY() float Health = 100;
};

/**
 * A person that walks, climbs, falls, gets up, enters vehicles and uses things. The player's pawn on
 * foot, and usable for others: everything the controls do is a function here.
 * The body is the engine's mannequin until a real one is attached with SetBody.
 */
UCLASS()
class HOAMATPLAYER_API AHoamatPerson : public ACharacter
{
	GENERATED_BODY()

public:
	explicit AHoamatPerson(const FObjectInitializer& ObjectInitializer);
	/** Only for hot reload; the poser is incomplete in the generated code */
	explicit AHoamatPerson(FVTableHelper& Helper);
	virtual ~AHoamatPerson() override;

	// Controls
	/** Forward and right as seen by the camera, up to 1 */
	UFUNCTION(BlueprintCallable, Category = "Person")
	void Walk(FVector2D Way);
	UFUNCTION(BlueprintCallable, Category = "Person")
	void SetSprinting(bool bOn);
	UFUNCTION(BlueprintCallable, Category = "Person")
	void SetStrolling(bool bOn);
	UFUNCTION(BlueprintPure, Category = "Person")
	bool IsStrolling() const { return bStroll; }
	UFUNCTION(BlueprintCallable, Category = "Person")
	void ToggleCrouch();
	/** Climbs over or onto what is in front, jumps otherwise */
	UFUNCTION(BlueprintCallable, Category = "Person")
	void JumpOrClimb();
	UFUNCTION(BlueprintCallable, Category = "Person")
	void ToggleFirstPerson();
	UFUNCTION(BlueprintCallable, Category = "Person")
	void ChangeShoulder();

	/** The last input of Walk in the world, zero without any */
	FVector GetWish() const;

	// Reactions
	/** Falls and gets up again by itself. Velocity is added to all parts of the body, in cm/s. */
	UFUNCTION(BlueprintCallable, Category = "Person")
	void FallOver(FVector Velocity, AActor* By);
	/** Pushed or hit by hand: gives way, and falls when nothing is left of the balance. Protected persons only step aside. */
	void TakeShove(const FVector& Velocity, float Balance, AActor* By);
	bool IsDown() const { return State == EHoamatPersonState::Down; }
	FHoamatFellOver OnFellOver;
	/** For footstep sounds, also after a landing */
	FHoamatPersonStep OnStep;

	UFUNCTION(BlueprintPure, Category = "Person")
	EHoamatPersonState GetPersonState() const { return State; }

	/** Hands the person over to something that moves it. The capsule stops colliding. */
	void Hold();
	/** Back on the own feet, at this place */
	void Release(const FVector& Feet, float Yaw);

	/** Pose while held or while something is done with the hands. Weight 0 gives it back to the animation. */
	void SetStance(const FHoamatStance& Stance, float Weight);

	/** Turns the head to a point for this frame, instead of where the camera looks */
	void LookAt(const FVector& Point);

	/** Puts the feet on this point. A lying person stands there at once; moved in any other way it goes on lying. */
	void PlaceFeet(const FVector& Feet, float Yaw);

	/** Back to the last dry, safe place, also from lying. Not in a vehicle. */
	void Rescue();

	/**
	 * Shows another body instead of the stand-in, which stays as a hidden source of the pose. It is attached
	 * to the mesh of the person. See HoamatPersonBody.h for what it can do. Null brings the stand-in back.
	 */
	UFUNCTION(BlueprintCallable, Category = "Person")
	void SetBody(AActor* NewBody);
	AActor* GetBody() const { return Body; }

	/** What the person does in this frame, in a few plain values */
	FHoamatPersonMotion GetMotion() const;

	UHoamatPersonMovement* GetPersonMovement() const { return PersonMovement; }
	UHoamatPersonCamera* GetPersonCamera() const { return Camera; }
	UHoamatRider* GetRider() const { return Rider; }
	UHoamatInteractor* GetInteractor() const { return Interactor; }
	UHoamatHealth* GetHealth() const { return Health; }
	UHoamatHands* GetHands() const { return Hands; }

	/** Where the feet are, or the hips of a lying person on the ground */
	FVector GetBodyLocation() const;
	FVector GetHeadLocation() const;
	void AddCameraIgnores(struct FCollisionQueryParams& Query) const;

	FHoamatPersonSave Save() const;
	void Load(const FHoamatPersonSave& Saved);

	//~ AActor, APawn, ACharacter
	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual bool CanCrouch() const override;
	virtual void FellOutOfWorld(const UDamageType& Type) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	friend struct FHoamatPoser;

	UPROPERTY(VisibleAnywhere, Category = "Person")
	TObjectPtr<UHoamatPersonCamera> Camera;

	UPROPERTY(VisibleAnywhere, Category = "Person")
	TObjectPtr<UHoamatRider> Rider;

	UPROPERTY(VisibleAnywhere, Category = "Person")
	TObjectPtr<UHoamatInteractor> Interactor;

	UPROPERTY(VisibleAnywhere, Category = "Person")
	TObjectPtr<UHoamatHealth> Health;

	UPROPERTY(VisibleAnywhere, Category = "Person")
	TObjectPtr<UHoamatHands> Hands;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatPersonMovement> PersonMovement;

	/** Keeps the clips of the poser loaded */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Loaded;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Body;

	/** The part of the body that wants to know about the motion, may be missing */
	TWeakObjectPtr<UObject> BodyShows;

	TUniquePtr<FHoamatPoser> Poser;

	EHoamatPersonState State = EHoamatPersonState::OnFoot;
	FVector Wish = FVector::ZeroVector;
	uint64 WishFrame = 0;
	bool bSprint = false;
	bool bStroll = false;

	FHoamatStance GivenStance;
	float GivenWeight = 0;
	FVector LookPoint = FVector::ZeroVector;
	uint64 LookFrame = 0;

	/** Seconds since the person fell or started to get up */
	float StateTime = 0;
	float RestTime = 0;
	/** 1 stands firmly, 0 falls */
	float Balance = 1;
	bool bOnBack = false;
	TArray<FTransform> LyingPose;
	/** Where the limp body has put the actor; anywhere else means that somebody moved it */
	FVector LyingAt = FVector::ZeroVector;

	void LoadStandIn();
	/** PlaceFeet without a change of the state */
	void MoveFeet(const FVector& Feet, float Yaw);
	/** Ends the physics of the limp body */
	void Stiffen();
	/** On the feet at once, without getting up */
	void StopLying();
	void SetCollision(bool bOn);
	void PlaceMesh();
	void UpdateVehicles(float DeltaSeconds);
	/** Protected persons leave the way of a vehicle long before it arrives */
	void StepAside(float DeltaSeconds);
	void UpdateDown(float DeltaSeconds);
	void UpdateGettingUp(float DeltaSeconds);
	void StartGettingUp();
};
