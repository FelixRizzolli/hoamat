#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatPerson.h"
#include "HoamatPlayerControls.generated.h"

class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/** Everything about the player that belongs into a saved game */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatPlayerSave
{
	GENERATED_BODY()

	UPROPERTY() int32 Version = 1;
	UPROPERTY() FHoamatPersonSave Person;
	UPROPERTY() TMap<FName, int32> Items;
	/** Sat in a vehicle; Feet is then the place of the vehicle */
	UPROPERTY() bool bInVehicle = false;
	UPROPERTY() FName RideId;
	UPROPERTY() FName Seat;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FHoamatPlayerMessage, const FText& /*Text*/);

/**
 * Keys and gamepad on foot, and getting out of vehicles. Added to every local player controller by
 * UHoamatPlayerWorld. Lies above the driving controls of the controller, which stay as they are: on foot
 * its keys come first, in a vehicle only the key for getting out is added.
 */
UCLASS()
class HOAMATPLAYER_API UHoamatPlayerControls : public UActorComponent
{
	GENERATED_BODY()

public:
	UHoamatPlayerControls();

	/** The person of this player, also while it sits in a vehicle */
	UFUNCTION(BlueprintPure, Category = "Player")
	AHoamatPerson* GetPerson() const { return Person; }

	/** Puts the player on foot at this place, or takes over the person that is there */
	UFUNCTION(BlueprintCallable, Category = "Player")
	AHoamatPerson* StartOnFoot(FVector Feet, float Yaw);

	UInputMappingContext* GetFootContext() const { return Foot; }
	UInputMappingContext* GetRideContext() const { return Ride; }
	/** First key of an action, for prompts */
	FKey GetKey(FName Action, bool bGamepad) const;

	/** Hides the simple prompts when a better screen shows them */
	static bool bDrawPrompts;

	/** Something the player should read, for example why he cannot get in */
	FHoamatPlayerMessage OnMessage;

	/** The block for saved games */
	TArray<uint8> GetSaveData() const;
	bool SetSaveData(const TArray<uint8>& Data);

	/** Degrees per count of the mouse and seconds of the stick are multiplied with this */
	UPROPERTY(BlueprintReadWrite, Category = "Player")
	float LookSpeed = 1;
	/** The stick is multiplied with this as well */
	UPROPERTY(BlueprintReadWrite, Category = "Player")
	float StickLookSpeed = 1;
	UPROPERTY(BlueprintReadWrite, Category = "Player")
	bool bInvertLook = false;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<AHoamatPerson> Person;
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> Foot;
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> Ride;
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UInputAction>> Actions;

	TWeakObjectPtr<UEnhancedInputComponent> Bound;
	const UInputMappingContext* Active = nullptr;
	FDelegateHandle Drawing;
	FText Message;
	float MessageTime = 0;

	APlayerController* Player() const;
	AHoamatPerson* OnFoot() const;
	AHoamatPerson* Spawn(const FTransform& At);
	void Create();
	void Bind(UEnhancedInputComponent& Input);
	void UseContext(const UInputMappingContext* Wanted);
	void Draw(class AHUD* Hud, class UCanvas* Canvas);
	void Show(const FText& Text, float Seconds);

	void OnWalk(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnLookStick(const FInputActionValue& Value);
	void OnSprint(const FInputActionValue& Value);
	void OnStroll();
	void OnJump();
	void OnCrouch();
	void OnCamera();
	void OnShoulder();
	void OnUse();
	void OnUseEnd();
	void OnVehicle();
	void OnGetOut();
	void OnPunch();
	void OnPunchEnd();
	void OnShove();

	/** When the key for throwing went down */
	double ThrowStart = 0;
};
