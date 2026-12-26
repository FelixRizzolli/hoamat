#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatTogetherSubsystem.generated.h"

class AHoamatVehicle;
class FTogetherFade;
class FTogetherLink;
class UHoamatEventCatcher;

/** The weather in words and numbers that every module understands */
struct FTogetherWeather
{
	/** clear cloudy fog rain storm snow, as in the data of people, tasks and radio */
	FName Kind = TEXT("clear");
	float Celsius = 20;
	/** m/s, where it blows to */
	FVector Wind = FVector(2, 0, 0);
	/** 0 dry, 1 heavy */
	float Rain = 0;
	/** 0 dry, 1 standing water */
	float Wet = 0;
	/** 0 none, 1 everything covered */
	float Snow = 0;
	/** Degrees; above 90: nobody knows */
	float SunHeight = 999;

	/** From the names and numbers of the sky */
	static FName KindOf(FName Sky, float Precipitation, float Celsius);
};

/** Somebody did something that people and radio may talk about */
DECLARE_MULTICAST_DELEGATE_TwoParams(FTogetherDeed, FName /*What*/, const FVector& /*Where*/);

/**
 * Connects the modules with each other. Each connection is a link of its own and is only made if both sides are
 * there. The modules do not know this one; nothing calls it but the engine.
 */
UCLASS()
class HOAMATTOGETHER_API UHoamatTogetherSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UHoamatTogetherSubsystem();
	UHoamatTogetherSubsystem(FVTableHelper& Helper);
	virtual ~UHoamatTogetherSubsystem() override;

	static UHoamatTogetherSubsystem* Get(const UObject* WorldContext);

	/** The clock of the sky, or a simple one of its own */
	FDateTime Now() const;
	/** Game seconds per real second */
	float ClockSpeed() const;
	void SkipMinutes(int32 Minutes);
	/** Only while there is no sky */
	void SetOwnClock(FDateTime To) { OwnClock = To; }
	FTogetherWeather Weather(const FVector& Where) const;

	APawn* PlayerPawn() const;
	/** Metres, as the tasks count */
	FVector2D PlayerPlace() const;
	/** The surface below a place, false while it is not loaded */
	bool FindGround(const FVector2D& Centimetres, FVector& Out, const AActor* Ignored = nullptr, FString* Surface = nullptr, double From = 500000) const;
	/** True when the map around a place is there. Before that FindGround may find only the coarse land of the distance. */
	bool IsGroundLoaded(const FVector2D& Centimetres, float Radius = 3000) const;

	/**
	 * Puts the player, or the vehicle he sits in, on the ground at a place, centimetres. Everything that moves him uses
	 * this: jobs, hospital, cell, tests. It waits until he no longer lies, holds him while the map comes, and lets him go
	 * when the ground has carried for some frames. With Feet the ground is looked for from that height down, for places
	 * under a roof or a bridge.
	 */
	void JumpTo(const FVector2D& Centimetres, TOptional<double> Feet = {});
	bool IsJumping() const { return Jump.IsSet(); }

	/** Black picture for jumps in time or place. JumpTo and SkipMinutes themselves are at once. */
	FTogetherFade& Fade() { return *Black; }

	/** Tells people and radio */
	void ReportDeed(FName What, const FVector& Where);
	FTogetherDeed OnDeed;

	/** Calls Do for every vehicle there is and every one that comes */
	void ForVehicles(TFunction<void(AHoamatVehicle&)> Do);

	/**
	 * Listens to a dynamic event of another module. TArgs is a struct with the same parameters in the same order.
	 * UFUNCTIONs cannot be left out by the preprocessor, so there is none here with the types of a neighbour.
	 */
	template <typename TArgs, typename TEvent, typename TDo>
	void Listen(TEvent& Event, TDo Do)
	{
		typename TEvent::FDelegate Delegate;
		Delegate.BindUFunction(Catch([Do](void* Args) { Do(*static_cast<const TArgs*>(Args)); }), TEXT("Caught"));
		Event.Add(Delegate);
	}

	/** How often the player was brought back because he fell through the ground. Tests want none. */
	int32 Rescues = 0;

	/** One line for each link, for the log and tests */
	TArray<FString> Describe() const;

	virtual void Tick(float DeltaTime) override;
	virtual void Deinitialize() override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<TUniquePtr<FTogetherLink>> Links;
	TUniquePtr<FTogetherFade> Black;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UHoamatEventCatcher>> Catchers;
	TArray<TFunction<void(AHoamatVehicle&)>> VehicleTasks;
	FDelegateHandle Spawned;
	FDateTime OwnClock = FDateTime(2026, 6, 15, 10, 0, 0);
	float UntilSlow = 0;
	bool bConnected = false;

	struct FJump
	{
		FVector2D To;
		TOptional<double> Feet;
		double Since = 0;
		/** Where he hangs until the ground is there */
		double Height = 0;
		bool bHeld = false;
		bool bWarned = false;
		bool bLay = false;
		/** For so many frames the ground has been solid */
		int32 Solid = 0;
	};
	TOptional<FJump> Jump;

	void Connect();
	void HoldJump();
	UObject* Catch(TFunction<void(void*)> Do);
};
