#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatPlayerWorld.generated.h"

class AHoamatPerson;
class UHoamatInteractable;
class UHoamatRide;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatDanger, const FVector& /*Where*/, float /*Radius in cm*/, AActor* /*By*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatStruck, const FHitResult& /*What*/, bool /*Shoved, otherwise punched*/, AHoamatPerson* /*By*/);

/** Knows all things and vehicles a person can use, and gives every local player the controls on foot */
UCLASS()
class HOAMATPLAYER_API UHoamatPlayerWorld : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	TArray<TWeakObjectPtr<UHoamatRide>> Rides;

	/** Somebody fights, throws things or takes a car here. People nearby react; children leave at once. */
	FHoamatDanger OnDanger;
	/** Something was hit by hand, for things that break or make a noise */
	FHoamatStruck OnStruck;

	/** Watches a thrown thing until it rests, so that it can hit people */
	void Thrown(UPrimitiveComponent* Thing, AHoamatPerson* By);

	void Add(UHoamatInteractable* Thing);
	void Remove(UHoamatInteractable* Thing);
	/** Things around a point, by a grid, so that a town full of doors costs nothing */
	void Find(const FVector& Where, float Reach, TArray<UHoamatInteractable*>& Out) const;

	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override;

private:
	TMap<FIntPoint, TArray<TWeakObjectPtr<UHoamatInteractable>>> Cells;
	TArray<TWeakObjectPtr<UHoamatInteractable>> Moving;

	struct FFlight
	{
		TWeakObjectPtr<UPrimitiveComponent> Thing;
		TWeakObjectPtr<AHoamatPerson> By;
		FVector Last = FVector::ZeroVector;
		float Seconds = 0;
	};
	TArray<FFlight> Flights;

	void Fly(float DeltaSeconds);
};
