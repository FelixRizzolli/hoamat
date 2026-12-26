#pragma once

#include "CoreMinimal.h"
#include "HoamatPeoplePoses.h"
#include "HoamatPeopleSim.h"
#include "HoamatPeopleStandIns.generated.h"

class UAnimSequence;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class USkeletalMesh;
class USkeletalMeshComponent;
class UTextRenderComponent;

/** Clock and weather until HoamatSky is connected. The weather changes every few hours and fits the season. */
class FStandInPeopleWorld : public IPeopleWorld
{
public:
	double Time = 0;
	float Speed = 1;
	uint32 Seed = 0;
	/** For tests: the real weather may differ from the forecast */
	TMap<int32, FPeopleWeather> RealByHour;
	TWeakObjectPtr<const UWorld> GroundIn;
	/** What a search for the ground does not hit */
	TWeakObjectPtr<const AActor> Ignored;

	virtual double Now() const override { return Time; }
	virtual float ClockSpeed() const override { return Speed; }
	virtual FPeopleWeather WeatherAt(int32 Minute) const override;
	virtual float Ground(const FVector2D& At, float Height) const override;
};

/** Straight lines through everything until HoamatTraffic is connected */
class FStandInPeopleMovement : public IPeopleMovement
{
public:
	/** For tests: how many trips never move */
	float BrokenShare = 0;
	const IPeopleWorld* World = nullptr;

	virtual bool Start(const FPeopleTrip& Trip) override;
	virtual void Cancel(int32 Person) override { Trips.Remove(Person); }
	virtual FPeopleMove Get(int32 Person) const override;
	virtual FVector2D OnTheWay(const FVector2D& From, const FVector2D& To, EPeopleWay Way, float Part) const override { return FMath::Lerp(From, To, Part); }
	virtual void Tick(float Seconds) override;

private:
	struct FRunning
	{
		FPeopleTrip Trip;
		FPeopleMove Move;
		float Wait = 0;
		float Speed = 0;
	};
	TMap<int32, FRunning> Trips;
	int32 Started = 0;
};

/** Nothing to see: for tests and servers */
class FNoPeopleBodies : public IPeopleBodies
{
public:
	virtual void Show(int32, const FPeoplePerson&, const FVector&, float) override {}
	virtual void Hide(int32) override {}
	virtual void Place(int32, const FVector&, float, float, bool, bool) override {}
	virtual void Gesture(int32, FName, FName, FName) override {}
	virtual void LookAt(int32, const FVector*) override {}
	virtual void Say(int32, const FPeopleLine&) override {}
};

/** Colours and cut of the clothes of a stand-in */
struct FPeopleClothes
{
	FLinearColor Shirt, Trousers, Shoes, Skin, Hair, Apron;
	bool bApron = false;
	bool bShortSleeves = false;
	/** Skirt or shorts: bare below the knee */
	bool bShortLegs = false;
	/** Reflecting bands */
	bool bBands = false;
	bool bBald = false;
	bool bBeard = false;
	bool bBun = false;
	bool bLongHair = false;
	enum class EHat : uint8 { None, Farmer, Cap, Cook, Helmet, Scarf } Hat = EHat::None;
	FLinearColor HatColour;
};

/**
 * Stand-in bodies until the character team has some for crowds: adults are the engine's mannequin in coloured clothes,
 * with own poses. Children are simple dolls of round parts, as is everybody if the mannequin is not in the project.
 */
UCLASS(NotBlueprintable, NotPlaceable, Transient)
class AHoamatStandInPeople : public AActor
{
	GENERATED_BODY()

public:
	/** Reads meshes and movements. Slow, so it is done while the map opens. */
	void Load();

	AHoamatStandInPeople();

	void Show(int32 Person, const FPeoplePerson& Who, const FVector& Feet, float Yaw);
	void Hide(int32 Person);
	void Move(int32 Person, const FVector& Feet, float Yaw, float Speed, bool bInVehicle);
	void Pose(int32 Person, FName Gesture, FName SpotKind);
	void Look(int32 Person, const FVector* Point);
	void Say(int32 Person, const FPeopleLine& Line);
	void Update();
	void SetSeat(int32 Person, float Height);

	/** Decides about short sleeves of persons who appear from now on */
	float Temperature = 15;

	/** For the measurement in the look */
	int32 NumMannequins() const;
	float LastMilliseconds = 0;
	/** Middle of the head and where it looks, as drawn. For tests. */
	FTransform GetHead(int32 Person) const { return Figures.Contains(Person) ? Figures[Person].Skull : FTransform::Identity; }

private:
	struct FFigure
	{
		FVector Feet = FVector::ZeroVector;
		uint32 Key = 0;
		float Yaw = 0;
		float Speed = 0;
		/** 1 = 180 cm */
		float Size = 1;
		float Broad = 1;
		bool bChild = false;
		bool bHidden = false;
		FName Gesture;
		FName SpotKind;
		float Seat = 0;
		/** Seconds, with another start for everybody */
		float Time = 0;
		/** 0 to 1 over two steps */
		float Steps = 0;
		float Walk = 0;
		float Run = 0;
		float LookYaw = 0;
		float LookPitch = 0;
		float LookOn = 0;
		FTransform Skull;
		FPeopleClothes Clothes;
		FPeopleStance Stance;
		TOptional<FVector> Look;
		TWeakObjectPtr<USkeletalMeshComponent> Body;
		TWeakObjectPtr<UTextRenderComponent> Bubble;
		float BubbleLeft = 0;
	};

	enum EShape { Cylinder, Sphere, Cube, Cone, ShapeCount };
	struct FPart
	{
		FTransform At;
		FLinearColor Colour;
	};

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Shapes;
	/** Bodies that nobody uses now */
	UPROPERTY()
	TArray<TObjectPtr<USkeletalMeshComponent>> Spare;
	/** Man and woman */
	UPROPERTY()
	TObjectPtr<USkeletalMesh> Meshes[2];
	UPROPERTY()
	TObjectPtr<UAnimSequence> Clips[3];
	UPROPERTY()
	TObjectPtr<UMaterialInterface> Cloth;

	/** Measures of the two meshes standing at rest, in cm, for the borders of the clothes */
	struct FMeasures
	{
		float Shoulder = 18, Elbow = 38, Wrist = 56, Ankle = 9, Knee = 50, Hips = 96, Chest = 130, Neck = 150, Head = 163, HeadFront = 0;
		FTransform HeadAtRest;
	};
	FMeasures Measures[2];
	/** cm/s of the clips for walking and running */
	float ClipSpeed[3] = { 0, 150, 350 };

	TMap<int32, FFigure> Figures;
	TArray<FPart> Parts[ShapeCount];
	TArray<FLinearColor> Painted[ShapeCount];
	bool bLoaded = false;

	USkeletalMeshComponent* Dress(const FFigure& Figure, int32 Sex);
	void DrawDoll(const FFigure& Figure, FVector OutHands[2], FTransform& OutHead);
	void DrawHat(const FFigure& Figure, const FTransform& Head);
	void DrawProp(const FFigure& Figure, const FVector Hands[2]);
	void Add(EShape Shape, const FTransform& At, const FLinearColor& Colour) { Parts[Shape].Add({ At, Colour }); }
	void AddLimb(const FVector& From, const FVector& To, float Width, const FLinearColor& Colour, float Depth = 0, const FVector& Front = FVector::ForwardVector);
};

/** Hands the wishes of the simulation to the figures */
class FStandInPeopleBodies : public IPeopleBodies
{
public:
	TWeakObjectPtr<AHoamatStandInPeople> Actor;

	virtual void Show(int32 Person, const FPeoplePerson& Who, const FVector& Feet, float Yaw) override { if (Actor.IsValid()) { Actor->Show(Person, Who, Feet, Yaw); } }
	virtual void Hide(int32 Person) override { if (Actor.IsValid()) { Actor->Hide(Person); } }
	virtual void Place(int32 Person, const FVector& Feet, float Yaw, float Speed, bool bInVehicle, bool) override { if (Actor.IsValid()) { Actor->Move(Person, Feet, Yaw, Speed, bInVehicle); } }
	virtual void Gesture(int32 Person, FName Name, FName, FName SpotKind) override { if (Actor.IsValid()) { Actor->Pose(Person, Name, SpotKind); } }
	virtual void Seat(int32 Person, float Height) override { if (Actor.IsValid()) { Actor->SetSeat(Person, Height); } }
	virtual void LookAt(int32 Person, const FVector* Point) override { if (Actor.IsValid()) { Actor->Look(Person, Point); } }
	virtual void Say(int32 Person, const FPeopleLine& Line) override { if (Actor.IsValid()) { Actor->Say(Person, Line); } }
	virtual void EndFrame() override { if (Actor.IsValid()) { Actor->Update(); } }
};
