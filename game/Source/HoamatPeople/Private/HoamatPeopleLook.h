#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatPeopleLook.generated.h"

/**
 * For tools\test-people.ps1 -Look: builds a bare village on a plane, looks at the square, makes some trouble, takes
 * pictures and measures the time per frame. Only made when the game is started with -PeopleLook=<folder>.
 */
UCLASS(NotBlueprintable, NotPlaceable, Transient)
class AHoamatPeopleLook : public AActor
{
	GENERATED_BODY()

public:
	AHoamatPeopleLook();

	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;

private:
	UPROPERTY()
	TObjectPtr<class ACameraActor> Camera;

	FString Folder;
	FVector Row = FVector::ZeroVector;
	int32 Timed[2] = { 0, 0 };
	double GameMs[2] = { 0, 0 };
	double RenderMs[2] = { 0, 0 };
	double FrameMs[2] = { 0, 0 };
	FVector Square = FVector::ZeroVector;
	double Time = 0;
	int32 Step = 0;
	int32 Frames = 0;
	double SumMs = 0;
	double SumDrawing = 0;
	double SumBodies = 0;
	int32 Slow = 0;
	float LongestMs = 0;
	int32 Bodies = 0;

	void Box(const FVector& Middle, const FVector& Size, const FLinearColor& Colour, bool bSolid);
	void LookFrom(const FVector& Eye, const FVector& Target);
	/** A row of figures in different poses */
	void Gallery();
	void Picture(const TCHAR* Name);
};
