#pragma once

#include "CoreMinimal.h"
#include "HoamatRescueCore.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatRescueSubsystem.generated.h"

class AHoamatRescueView;

/** For sound, people and interface: Alarm Driving Working Packing Finished Leaving Lost. Place in cm. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FHoamatRescueChanged, int32, Unit, FName, Kind, FName, Phase, FVector, Place);

/**
 * Fire brigade, ambulance and policemen on foot in a running world. Takes the orders of the desk of HoamatTasks
 * (IPoliceUnits) and passes the driving on to whoever is connected. Knows fires, hydrants and the ground by itself.
 */
UCLASS()
class HOAMATRESCUE_API UHoamatRescueSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UHoamatRescueSubsystem();
	UHoamatRescueSubsystem(FVTableHelper& Helper);
	virtual ~UHoamatRescueSubsystem();
	static UHoamatRescueSubsystem* Get(const UObject* WorldContext);

	/** Metres. Null: nobody drives, the policeman on foot still works. The caller stays its owner. */
	void Connect(IRescueWorld* InGame);

	/** Kinds that are to be sent through here; everything else goes straight to HoamatTraffic */
	static bool Takes(FName Kind);
	/** From and To in metres on the map; the height is looked up */
	int32 Send(FName Kind, const FVector2D& From, const FVector2D& To, bool bFollow, bool bBlueLight);
	void Change(int32 Unit, const FVector2D& To, bool bFollow, bool bBlueLight);
	UFUNCTION(BlueprintCallable, Category = "Rescue")
	void Dismiss(int32 Unit);

	const FRescueCore& GetCore() const { return Core; }
	float GetMilliseconds() const { return LastMilliseconds; }

	UPROPERTY(BlueprintAssignable, Category = "Rescue")
	FHoamatRescueChanged OnChanged;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	/** By the view */
	void Tick(float DeltaSeconds);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override;

private:
	class FWorldLink;

	FRescueCore Core;
	TUniquePtr<FWorldLink> Link;
	UPROPERTY()
	TObjectPtr<AHoamatRescueView> View;
	/** What was told last, by unit */
	TMap<int32, uint8> Told;
	float LastMilliseconds = 0;
};
