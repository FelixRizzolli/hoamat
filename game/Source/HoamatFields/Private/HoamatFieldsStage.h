#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatFieldsStage.generated.h"

class ACameraActor;

/**
 * With -HoamatFieldsStage=<folder> on the command line of a game it goes to the places of Content/Hoamat/Fields/stage.json,
 * waits until everything is there, takes pictures and measures. No part of the game.
 */
UCLASS(NotPlaceable, Transient)
class AHoamatFieldsStage : public AActor
{
	GENERATED_BODY()

public:
	AHoamatFieldsStage();
	void Play(const FString& Folder);
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FScene
	{
		FString Name;
		/** Metres; z above the ground */
		FVector Eye = FVector::ZeroVector, Look = FVector::ZeroVector;
		float Season = 2;
		/** Flies on with so many km/h for so many seconds and measures */
		float Speed = 0, Seconds = 0;
		/** Breaks so many sections beside the viewer */
		int32 Break = 0;
	};
	void Enter(const FScene& Scene);
	void Leave(const FScene& Scene);
	double GroundUnder(const FVector& Metres) const;

	UPROPERTY()
	TObjectPtr<ACameraActor> Camera;
	TArray<FScene> Scenes;
	FString Out;
	int32 Now = INDEX_NONE;
	float Clock = 0, Shot = -1;
	bool bBroken = false;
	double Real = 0;
	TArray<float> Frames, Own;
};
