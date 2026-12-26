#pragma once

#include "CoreMinimal.h"
#include "HoamatTrafficTypes.h"
#include "HoamatTravel.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatTrafficTour.generated.h"

class ACameraActor;
class UHoamatTrafficSubsystem;

/**
 * Only for tests: started with -HoamatTrafficTour=<folder> it visits some places, measures the traffic
 * there, takes pictures and tries out crashes, panic, units and trips, then quits. See tools/look-traffic.ps1.
 */
UCLASS()
class UHoamatTrafficTour : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FStep
	{
		float Wait = 0;
		TFunction<void()> Do;
		TFunction<bool()> Until;		// goes on earlier when this is true
	};
	TArray<FStep> Steps;
	int32 Next = 0;
	float Waited = 0;
	FString Folder;

	UPROPERTY()
	TObjectPtr<ACameraActor> Camera;

	TMap<uint8, int32> Reports;
	float Hardest = 0;
	int32 Unit = 0;
	int32 Chosen = 0;
	double Lowest = 0, Highest = 0;
	FVector Middle = FVector::ZeroVector;
	double FrameSum = 0;
	double GpuSum = 0;
	int32 FrameCount = 0;

	UHoamatTrafficSubsystem& Traffic() const;
	void Then(float Wait, TFunction<void()> Do, TFunction<bool()> Until = nullptr);
	void GoTo(float X, float Y, float Hour, int32 Month, bool bWeekend);
	void Look(const FVector& From, const FVector& At);
	void Shot(const FString& Name);
	void Light();
	void Evening();
	void Measure(const FString& Name);
	FVector GroundAt(FVector Place) const;
	bool Nearest(bool bMoving, float MinSpeed, FHoamatTrafficVehicle& Out) const;
	void Say(const FString& Text) const;
};
