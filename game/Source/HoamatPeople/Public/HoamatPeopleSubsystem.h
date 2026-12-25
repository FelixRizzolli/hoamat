#pragma once

#include "CoreMinimal.h"
#include "HoamatDeeds.h"
#include "HoamatPeopleSim.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatPeopleSubsystem.generated.h"

class AHoamatStandInPeople;
class FStandInPeopleBodies;
class FStandInPeopleMovement;
class FStandInPeopleWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatRemark, FName, Person, const FText&, Name, const FText&, Text);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoamatTalkChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatCrimeWasSeen, const FHoamatCrimeSeen&, Seen);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatPersonReacted, FName, Person, EHoamatReaction, Reaction);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatPersonEvent, FName, Person, FName, Name, const FString&, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatDeedReported, const FHoamatDeed&, Deed);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatHookChanged, FName, Hook, FName, OldState, FName, NewState);

/** The talk with the player, for the text window. Closed when Person is None. */
USTRUCT(BlueprintType)
struct HOAMATPEOPLE_API FHoamatTalkView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "People")
	FName Person;

	UPROPERTY(BlueprintReadOnly, Category = "People")
	FText Name;

	/** In the language of the game */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	FText Text;

	/** What is really said, in the language of the person */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	FString Spoken;

	/** de, it, en or lld */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	FName Language;

	/** Id of a recording, if there is one */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	FName Voice;

	UPROPERTY(BlueprintReadOnly, Category = "People")
	FName Mood;

	/** Answers for ChooseAnswer. Empty: go on with ContinueTalk. */
	UPROPERTY(BlueprintReadOnly, Category = "People")
	TArray<FText> Answers;
};

/**
 * The people of South Tyrol in a running world. Reads the data, runs the simulation and connects it with the
 * neighbours. Without data nothing happens. Other systems report what goes on and listen to the events.
 */
UCLASS()
class HOAMATPEOPLE_API UHoamatPeopleSubsystem : public UTickableWorldSubsystem, public IHoamatDeeds
{
	GENERATED_BODY()

public:
	UHoamatPeopleSubsystem();
	virtual ~UHoamatPeopleSubsystem();

	static UHoamatPeopleSubsystem* Get(const UObject* WorldContext);

	/** Null while there is no data */
	FPeopleSim* GetSim() const { return Sim.Get(); }
	const FPeopleData* GetData() const { return Data.Get(); }

	/** Reads a folder and starts again. An empty folder means the one of the settings. */
	bool StartPeople(const FString& Folder = FString());

	// --- neighbours. Null goes back to the stand-in. The caller keeps the object alive until then.

	void ConnectWorld(IPeopleWorld* InWorld);
	void ConnectMovement(IPeopleMovement* InMovement);
	void ConnectBodies(IPeopleBodies* InBodies);
	/** The simple figures, for those who show only some persons themselves. Null before StartPeople. */
	IPeopleBodies* GetStandInBodies() const;
	/** Jobs that appear as answers in talks */
	void ConnectOffers(IPeopleOffers* InOffers);

	/** Without a call, everything that is not a character counts as a vehicle */
	UFUNCTION(BlueprintCallable, Category = "People")
	void SetPlayerInVehicle(bool bInVehicle) { PlayerInVehicle = bInVehicle; }

	// --- what happens around the persons

	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportHorn(FVector Location, bool bByPlayer = true);
	/** Every frame for moving vehicles other than the player's */
	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportVehicle(FVector Location, FVector Velocity, bool bByPlayer = false);
	/** Velocity of what hit the person, in cm/s */
	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportHit(FName Person, FVector Velocity, bool bByPlayer, bool bByVehicle);
	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportDanger(FVector Location, float RadiusInMetres);
	/** Strength in m/s of speed lost */
	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportCrash(FVector Location, float Strength, bool bByPlayer);
	UFUNCTION(BlueprintCallable, Category = "People")
	void ReportCrime(const FHoamatCrime& Crime);
	/** False for children: nothing may hurt them */
	UFUNCTION(BlueprintPure, Category = "People")
	bool CanBeHurt(FName Person) const;

	// --- IHoamatDeeds: what the player has done

	virtual void ReportDeed(FName What, const FVector& Location, FName Person = NAME_None) override;
	virtual const TArray<FHoamatDeed>& GetDeeds() const override;
	virtual const FHoamatDeed* FindDeed(FName What, float WithinDays, bool bOnlySeen = false) const override;
	virtual int32 MinutesSince(const FHoamatDeed& Deed) const override;
	virtual FHoamatDeedDone& OnDeedDone() override { return DeedDone; }

	// --- talking

	/** The person the player could talk to, None if there is none. For the prompt of HoamatPlayer. */
	UFUNCTION(BlueprintPure, Category = "People")
	FName FindTalkPartner(FVector From, FVector Direction) const;
	UFUNCTION(BlueprintCallable, Category = "People")
	bool StartTalk(FName Person);
	UFUNCTION(BlueprintCallable, Category = "People")
	void ChooseAnswer(int32 Answer);
	UFUNCTION(BlueprintCallable, Category = "People")
	void ContinueTalk();
	UFUNCTION(BlueprintCallable, Category = "People")
	void EndTalk();
	UFUNCTION(BlueprintPure, Category = "People")
	FHoamatTalkView GetTalk() const;

	// --- knowledge

	UFUNCTION(BlueprintPure, Category = "People")
	FText GetPersonName(FName Person) const;
	UFUNCTION(BlueprintPure, Category = "People")
	FVector GetPersonLocation(FName Person) const;
	/** Not asleep and not behind a closed door */
	UFUNCTION(BlueprintPure, Category = "People")
	bool CanMeet(FName Person) const;
	/** -100 to 100 */
	UFUNCTION(BlueprintPure, Category = "People")
	float GetOpinion(FName Person) const;
	UFUNCTION(BlueprintPure, Category = "People")
	float GetTownOpinion(FName Town) const;
	UFUNCTION(BlueprintCallable, Category = "People")
	void ChangeOpinion(FName Person, float Change);
	/** Of the town where the person lives */
	UFUNCTION(BlueprintCallable, Category = "People")
	void ChangeTownOpinion(FName Person, float Change);
	/** Is today a public holiday? Sundays are none. */
	UFUNCTION(BlueprintPure, Category = "People")
	bool IsHoliday() const;

	/** Facts that talks set and ask for. Empty if not set; yes is "true". */
	UFUNCTION(BlueprintPure, Category = "People")
	FString GetFlag(FName Flag) const;
	/** An empty value clears it */
	UFUNCTION(BlueprintCallable, Category = "People")
	void SetFlag(FName Flag, const FString& Value);

	// --- hooks for a later task system: who gives it, what it is about and its state

	UFUNCTION(BlueprintPure, Category = "People")
	FName GetHookState(FName Hook) const;
	UFUNCTION(BlueprintCallable, Category = "People")
	bool SetHookState(FName Hook, FName State);

	// --- saving, made for RegisterStruct of HoamatSave under the name "people"

	FHoamatPeopleState CaptureState() const;
	/** Null starts from the beginning */
	void RestoreState(const FHoamatPeopleState* State);

	// --- events

	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatRemark OnRemark;
	/** Opened, next text or closed; see GetTalk */
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatTalkChanged OnTalkChanged;
	/** Somebody saw a crime, and again when the call to the police is finished */
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatCrimeWasSeen OnCrimeSeen;
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatPersonReacted OnPersonReacted;
	/** From dialogues, and "person_hits_player" and "person_gives_in" */
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatPersonEvent OnPersonEvent;
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatHookChanged OnHookChanged;
	/** The same as OnDeedDone, for Blueprints */
	UPROPERTY(BlueprintAssignable, Category = "People")
	FHoamatDeedReported OnDeed;

	// --- UTickableWorldSubsystem

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	/** Looks from here instead of from the player, for tests */
	TOptional<FPeopleView> TestView;

private:
	TUniquePtr<FPeopleData> Data;
	TUniquePtr<FPeopleSim> Sim;
	TUniquePtr<FStandInPeopleWorld> StandInWorld;
	TUniquePtr<FStandInPeopleMovement> StandInMovement;
	TUniquePtr<FStandInPeopleBodies> StandInBodies;
	IPeopleWorld* PeopleWorld = nullptr;
	IPeopleMovement* Movement = nullptr;
	IPeopleBodies* Bodies = nullptr;
	IPeopleOffers* Offers = nullptr;
	TOptional<bool> PlayerInVehicle;
	FHoamatDeedDone DeedDone;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatStandInPeople> Figures;

	void Reconnect();
	double Clock() const;
	FPeopleView MakeView() const;
};
