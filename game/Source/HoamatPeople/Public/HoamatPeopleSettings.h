#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "HoamatPeopleSettings.generated.h"

/** All numbers of the people system. Distances in metres, plan times in minutes of the game clock, the rest in seconds. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Hoamat People"))
class HOAMATPEOPLE_API UHoamatPeopleSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Below game/Content */
	UPROPERTY(Config, EditAnywhere, Category = "Data")
	FString DataFolder = TEXT("Hoamat/People/Data");

	UPROPERTY(Config, EditAnywhere, Category = "Data")
	int32 Seed = 20260612;

	/** Date, time and speed of the clock as long as no other system provides them */
	UPROPERTY(Config, EditAnywhere, Category = "Data")
	FDateTime StartTime = FDateTime(2026, 6, 12, 8);
	UPROPERTY(Config, EditAnywhere, Category = "Data")
	float StandInClockSpeed = 10;

	// --- day plans

	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float WalkSpeed = 1.35f;
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float CycleSpeed = 4;
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float DriveSpeed = 9;
	/** As a passenger or by bus */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float RideSpeed = 7;
	/** Getting in, parking, waiting for the bus */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float DriveExtraMinutes = 3;
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float RideExtraMinutes = 8;
	/** Length of the real way divided by the straight line */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float Detour = 1.3f;
	/** From here on "far" vehicles are used */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float FarDistance = 1000;
	/** Nobody walks further than this if there is another way */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float LongestWalk = 1800;
	/**
	 * With a fast game clock nearby persons need longer for a way than their plan says. Part of that is
	 * planned in: 0 = plans as if the clock was real, 1 = full length.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float FastClockShare = 0.25f;
	/** Shortest free time that is filled */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	int32 ShortestGap = 20;
	/** A shortened block is dropped below this */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	int32 ShortestStay = 15;
	/** Staff may be inside this long before and after the opening hours */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	int32 StaffMinutes = 60;
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float StayHomeScore = 0.35f;
	/** How much chance there is in the choice of free time */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	float ChoiceNoise = 0.35f;
	/** Growth per hour: hunger, rest, social, fun, faith, outdoors, shopping */
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	TArray<float> NeedsPerHour = { 0.17f, 0.05f, 0.08f, 0.07f, 0.01f, 0.07f, 0.03f };
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	int32 AloneFromAge = 8;
	UPROPERTY(Config, EditAnywhere, Category = "Plans")
	int32 AdultAge = 14;

	// --- levels of detail

	/**
	 * Shows the stand-in figures as long as there are no other bodies. Off: everybody lives the day as planned,
	 * but only those are to be seen and spoken to who have a job for the player or are part of one.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	bool bShowStandIns = false;

	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	int32 MostBodies = 60;
	/** Full simulation with senses */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float NearDistance = 60;
	/** Further away nobody notices that somebody appears or vanishes */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float SeenDistance = 170;
	/** Bodies outdoors are made from here on. The way from here to SeenDistance is the time that a fast player leaves for it. */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float AppearDistance = 200;
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float VanishDistance = 240;
	/** Out of sight persons may appear from here on */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float HiddenAppearDistance = 25;
	/** Persons in a room only have a body when the player is this near */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	float IndoorDistance = 35;
	/** Tomorrow is planned in the evening in small steps; every person needs three. A number and not a time, so that the result is the same on every PC. */
	UPROPERTY(Config, EditAnywhere, Category = "Detail")
	int32 PlanningStepsPerFrame = 2;

	// --- senses and reactions

	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float ThinkInterval = 0.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float GreetDistance = 5;
	/** Hours of the game clock until the same person greets again */
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float GreetAgainHours = 6;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float TalkDistance = 2.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float TalkBreakDistance = 5;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float HornDistance = 25;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float SightDistance = 60;
	/** A vehicle that comes this near in the next seconds makes people jump aside */
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float DodgeDistance = 1.8f;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float DodgeSeconds = 1.6f;
	/** m/s; faster next to a person counts as reckless */
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float RecklessSpeed = 13;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float RunSpeed = 4;
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float FleeDistance = 50;
	/** Witnesses with these jobs are the police themselves */
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	TArray<FName> PoliceJobs = { TEXT("police") };
	/** How long a call to the police takes */
	UPROPERTY(Config, EditAnywhere, Category = "Reactions")
	float CallSeconds = 8;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
