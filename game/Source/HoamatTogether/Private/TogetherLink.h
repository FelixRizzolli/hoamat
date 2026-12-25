#pragma once

#include "CoreMinimal.h"

class UHoamatTogetherSubsystem;
class UHoamatVehicleData;
enum class EHoamatParking : uint8;

DECLARE_LOG_CATEGORY_EXTERN(LogHoamatTogether, Log, All);

/** Stands on a vehicle while its driver holds the horn */
inline const FName TogetherHornTag = TEXT("HornOn");

/** Stands on a thing of a job, with its number in ITaskWorld */
inline FName TogetherThingTag(int32 Handle) { return FName(TEXT("Thing|") + FString::FromInt(Handle)); }

/** Stands on a vehicle that a job has lent, so that the job finds it again in a saved game */
inline FName TogetherLentTag(FName Task, FName Wanted) { return FName(TEXT("Lent|") + Task.ToString() + TEXT("|") + Wanted.ToString()); }

/** A vehicle whose box has its middle here is in the way of the traffic */
bool TogetherIsOnLane(const UWorld& World, const UHoamatVehicleData& Data, const FTransform& Middle);

/** A place for a vehicle that a job lends, beside the lanes of the traffic. Near and Ground in centimetres. */
EHoamatParking TogetherFindParking(const UWorld& World, const UHoamatVehicleData& Data, const FVector2D& Near, FVector& Ground, FRotator& Facing);

/** A connection between modules, as long as the world lives */
class FTogetherLink
{
public:
	explicit FTogetherLink(UHoamatTogetherSubsystem& InHub) : Hub(InHub) {}
	virtual ~FTogetherLink() = default;
	virtual void Tick(float DeltaTime) {}
	/** About once a second */
	virtual void TickSlow() {}
	virtual FString Describe() const = 0;

protected:
	UHoamatTogetherSubsystem& Hub;
};

// Null if a side is missing. In this order they are made, and their data is loaded from a saved game.
TUniquePtr<FTogetherLink> MakeTasksLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeSoundLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakePlayerLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakePeopleLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeDestructionLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeScreensLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeHornLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeTrafficLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeFieldsLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeAnimalsLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeSaveLink(UHoamatTogetherSubsystem& Hub);
TUniquePtr<FTogetherLink> MakeLevelsLink(UHoamatTogetherSubsystem& Hub);
