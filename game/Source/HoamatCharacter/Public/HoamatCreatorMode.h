#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatCreatorMode.generated.h"

class ACameraActor;
class AHoamatCharacter;
class AHoamatCreatorCamera;
class FHoamatCreatorDriver;
class FHoamatCreatorModel;
class SHoamatCreatorWidget;

/**
 * The View name of the entry in use (full, torso, face, eyes, mouth, hair, side, back, hands, feet) and the zoom,
 * 1 for the normal distance. As long as something is bound here, the creator leaves the camera to it.
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatCreatorViewDelegate, FName /*View*/, float /*Zoom*/);

/**
 * The character creator. With -HoamatCreatorShots=<folder> it takes pictures of its screens and quits,
 * with -HoamatCreatorTest=<report> it works through them with mouse, keys and gamepad events.
 */
UCLASS()
class HOAMATCHARACTER_API AHoamatCreatorMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatCreatorMode();

	static FHoamatCreatorViewDelegate& OnView();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	float GetTurn() const { return Turn; }
	float GetZoom() const { return Zoom; }

private:
	UPROPERTY(Transient)
	TObjectPtr<AHoamatCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;

	/** The camera of the studio, if the level has one. It frames the views instead of the one above. */
	UPROPERTY(Transient)
	TObjectPtr<AHoamatCreatorCamera> StudioCamera;

	TSharedPtr<FHoamatCreatorModel> Model;
	TSharedPtr<SHoamatCreatorWidget> Widget;
	TSharedPtr<FHoamatCreatorDriver> Driver;

	FName View = TEXT("full");
	/** What the player has turned the character from the direction of the view */
	float Turn = 0;
	float Zoom = 1;
	bool bViewChanged = true;

	// where the camera and the character are on their way
	float Height = 0;
	FVector Target = FVector::ZeroVector;
	float Yaw = 0;

	void SetView(FName NewView);
	void UpdateCamera(float DeltaSeconds);
	void NextLight();
};
