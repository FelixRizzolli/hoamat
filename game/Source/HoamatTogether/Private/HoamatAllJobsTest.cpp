#include "HoamatAllJobsTest.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TogetherLink.h"
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatInteractor.h"
#include "HoamatPerson.h"
#include "HoamatPersonMovement.h"
#endif

bool UHoamatAllJobsTest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatAllJobs="), Unused);
}

TStatId UHoamatAllJobsTest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatAllJobsTest, STATGROUP_Tickables);
}

void UHoamatAllJobsTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatAllJobs="), ReportFile);
}

void UHoamatAllJobsTest::Note(const FString& What)
{
	Report.Add(What);
	UE_LOG(LogHoamatTogether, Display, TEXT("JOBS %s"), *What);
	FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
}

void UHoamatAllJobsTest::Fault(const FString& What)
{
	bool bKnown = false;
	Said.Add(What, &bKnown);
	if (!bKnown)
	{
		Faults.Add(What);
	}
}

void UHoamatAllJobsTest::Remark(const FString& What)
{
	bool bKnown = false;
	Said.Add(What, &bKnown);
	if (!bKnown)
	{
		Remarks.Add(What);
	}
}

void UHoamatAllJobsTest::Finish()
{
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(GetGameInstance()->GetWorld());
	const int32 Falls = Hub ? Hub->Rescues - RescuesBefore : 0;
	Note(FString::Printf(TEXT("%s the player fell through the ground %d times during the jobs"), Falls == 0 ? TEXT("ok    ") : TEXT("BROKEN"), Falls));
	Note(FString::Printf(TEXT("%s %d things were looked at, %d are not where the marker says or cannot be reached on foot"), WrongPlaces == 0 ? TEXT("ok    ") : TEXT("BROKEN"), Looked.Num(), WrongPlaces));
	Note(FString::Printf(TEXT("     %d places to unload from a vehicle, %d of them without a road beside them"), Unloads, FarUnloads));
	Note(FString::Printf(TEXT("%s %d markers were looked at, %d are inside a wall or are goods on a road; %d of all are on a road"), BadMarkers == 0 && Markers.Num() > 0 ? TEXT("ok    ") : TEXT("BROKEN"), Markers.Num(), BadMarkers, OnRoad));
	const TSet<FString> Unseen = Goals.Difference(Markers);
	Note(FString::Printf(TEXT("       %d goals of moving things, %d of them looked at. Not: %s"), Goals.Num(), Goals.Num() - Unseen.Num(), *FString::Join(Unseen, TEXT(", "))));
	Note(FString::Printf(TEXT("%d jobs and stories: %d can be finished, %d of these with remarks; %d cannot"), Jobs.Num(), Good, WithRemarks, Jobs.Num() - Good));
	FPlatformMisc::RequestExitWithStatus(false, Jobs.Num() > 0 && Good == Jobs.Num() && !bFallFault && WrongPlaces == 0 && BadMarkers == 0 && Markers.Num() > 0 && Falls == 0 ? 0 : 1);
	ReportFile.Reset();
}

APlayerController* UHoamatAllJobsTest::Player() const
{
	return GetGameInstance()->GetFirstLocalPlayerController();
}

#if WITH_HOAMAT_TASKS && WITH_HOAMAT_PLAYER && WITH_HOAMAT_PEOPLE

UHoamatTasksSubsystem* UHoamatAllJobsTest::Tasks() const
{
	return UHoamatTasksSubsystem::Get(GetGameInstance()->GetWorld());
}

AHoamatVehicle* UHoamatAllJobsTest::Lent(FName Job, FName Vehicle) const
{
	for (TActorIterator<AHoamatVehicle> It(GetGameInstance()->GetWorld()); It; ++It)
	{
		if (It->Tags.Contains(TogetherLentTag(Job, Vehicle)))
		{
			return *It;
		}
	}
	return nullptr;
}

void UHoamatAllJobsTest::HoldKey(bool bDown)
{
	if (bDown != bHeld)
	{
		bHeld = bDown;
		Player()->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E, bDown ? IE_Pressed : IE_Released, bDown ? 1 : 0, 1));
	}
}

void UHoamatAllJobsTest::Walk()
{
	if (Player()->GetPawn() != Me.Get() && Me.IsValid())
	{
		if (const APawn* Old = Player()->GetPawn())
		{
			Me->SetActorLocation(Old->GetActorLocation() + FVector(0, 0, 400), false, nullptr, ETeleportType::ResetPhysics);
		}
		Player()->Possess(Me.Get());
		bGround = false;
	}
}

bool UHoamatAllJobsTest::Drive(FName Vehicle, const FName Job)
{
	AHoamatVehicle* Car = Lent(Job, Vehicle);
	if (!Car)
	{
		// the task may use another one than it has lent; the player would have to find it himself
		if (Vehicle != Tasks()->GetData().Find(Job)->Vehicle)
		{
			Remark(FString::Printf(TEXT("needs a %s that nobody lends"), *Vehicle.ToString()));
		}
		return false;
	}
	if (Player()->GetPawn() != Car)
	{
		Player()->Possess(Car);
		bGround = false;
	}
	return true;
}

bool UHoamatAllJobsTest::Go(const FVector2D& To, const FString& Where, float DeltaSeconds)
{
	APawn* Body = Player()->GetPawn();
	if (!Body)
	{
		return false;
	}
	if (FVector2D::Distance(To, At) > 0.5)
	{
		At = To;
		SincePut = 0;
		bGround = false;
		bJumped = false;
		HoldKey(false);	// a new press is needed at the new place
	}
	SincePut += DeltaSeconds;
	UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	if (bGround)
	{
		if (!bSlid && Put.Z - Body->GetActorLocation().Z > 500 && FVector2D::Distance(FVector2D(Put), FVector2D(Body->GetActorLocation())) < 5000)
		{
			bSlid = true;
			FVector Beside;
			Hub->FindGround(FVector2D(Put) + FVector2D(100, 0), Beside, Body);
			Remark(FString::Printf(TEXT("%s: went %.0f m down from %s, put at height %.1f, the ground a metre beside %.1f"), *Where, (Put.Z - Body->GetActorLocation().Z) / 100, *Surface, Put.Z / 100, Beside.Z / 100));
		}
		return SincePut > 0.4f;
	}
	if (!bJumped)
	{
		Hub->JumpTo(To * 100);
		bJumped = true;
		return false;
	}
	if (Hub->IsJumping())
	{
		if (SincePut > 40)
		{
			Fault(FString::Printf(TEXT("no ground at %s (%.0f, %.0f)"), *Where, To.X, To.Y));
		}
		return false;
	}
	bJumped = false;
	if (SincePut > 25)
	{
		Fault(FString::Printf(TEXT("%s: the map needs %.0f s"), *Where, SincePut));
	}
	Hub->FindGround(To * 100, Put, Body, &Surface);
	if (!Surface.StartsWith(TEXT("SM_Road")) && !Surface.StartsWith(TEXT("Landscape")) && !Surface.StartsWith(TEXT("SM_Place")))
	{
		Remark(FString::Printf(TEXT("%s: stands on %s"), *Where, *Surface));
	}
	bSlid = false;
	bGround = true;
	SincePut = 0;
	return false;
}

void UHoamatAllJobsTest::Begin(FName Id)
{
	UHoamatTasksSubsystem* Jobs1 = Tasks();
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(GetGameInstance()->GetWorld());
	const FTaskDef& Def = *Jobs1->GetData().Find(Id);
	Faults.Reset();
	Remarks.Reset();
	Said.Reset();
	LastState.Reset();
	Still = 0;
	Walk();
	if (!Def.Giver.IsNone() && People->GetData()->FindPerson(Def.Giver) == INDEX_NONE)
	{
		Fault(FString::Printf(TEXT("the giver %s does not exist"), *Def.Giver.ToString()));
	}

	// the next hour in which it is offered, with the weather of now
	UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	FTaskDef& Free = const_cast<FTaskDef&>(Def);	// only this test: the conditions are looked at here and then taken away
	FTaskMoment Moment = Jobs1->GetRunnerWorld().Moment();
	int32 Minutes = 0;
	const FTaskMoment First = Moment;
	const auto SeasonOf = [](int64 Minute)
	{
		static const FName Seasons[] = { TEXT("winter"), TEXT("spring"), TEXT("summer"), TEXT("autumn") };
		return Seasons[(FDateTime(2000, 1, 1) + FTimespan::FromMinutes(double(Minute))).GetMonth() % 12 / 3];
	};
	bool bFound = false;
	for (; Minutes < 366 * 1440 && !bFound; Minutes += bFound ? 0 : 30)
	{
		Moment.Minute = First.Minute + Minutes;
		Moment.Season = SeasonOf(Moment.Minute);
		bFound = Def.When.IsTrue(Moment, nullptr);
		if (bFound)
		{
			break;
		}
	}
	if (!bFound)
	{
		Remark(TEXT("is not offered in this weather or needs something that happened before; begun without its conditions"));
		Minutes = 0;
	}
	if (Minutes > 0)
	{
		Hub->SkipMinutes(Minutes);
	}
	Free.When = FTaskCondition();
	if (!Def.On.Event.IsNone())
	{
		Remark(FString::Printf(TEXT("begins with the event %s, sent by the test"), *Def.On.Event.ToString()));
		Jobs1->ReportEvent(Def.On.Event, Def.On.About.IsNone() ? FName(TEXT("something")) : Def.On.About, Me->GetActorLocation(), Def.Giver.IsNone() ? FName(TEXT("erwin_mitterer")) : Def.Giver);
	}
	if (!Def.bStory && !Jobs1->StartJob(Id))
	{
		Fault(TEXT("does not begin: ") + Jobs1->WhyNot(Id).ToString());
	}
	if (Def.bStory && !People->SetHookState(Id, TEXT("active")))
	{
		Fault(TEXT("the people do not know this story"));
	}
	if (!Def.Vehicle.IsNone() && !Def.bStory && !Lent(Id, Def.Vehicle))
	{
		Fault(FString::Printf(TEXT("the vehicle %s is not there"), *Def.Vehicle.ToString()));
	}
}

void UHoamatAllJobsTest::Over(FName Id, bool bDone, const FString& Why)
{
	HoldKey(false);
	if (!Why.IsEmpty())
	{
		Fault(Why);
	}
	const FTaskDef& Def = *Tasks()->GetData().Find(Id);
	Good += bDone ? 1 : 0;
	WithRemarks += bDone && Faults.Num() + Remarks.Num() > 0 ? 1 : 0;
	Note(FString::Printf(TEXT("%s %s (%s) in %.0f s"), bDone ? TEXT("DONE  ") : TEXT("BROKEN"), *Id.ToString(), Def.bStory ? TEXT("story") : TEXT("job"), Seconds));
	for (const FString& One : Faults)
	{
		Note(TEXT("         fault: ") + One);
	}
	for (const FString& One : Remarks)
	{
		Note(TEXT("         ") + One);
	}
	Tasks()->CancelTask(Id);
	++Index;
	Phase = EPhase::Rest;
	Seconds = 0;
}

bool UHoamatAllJobsTest::CanWalkTo(const FVector& Thing) const
{
	constexpr float Pace = 50, From = 600, Reach = 110;
	/** A step a person gets up, and what he can walk up on a metre, cm */
	constexpr float Step = 45, Rise = 73;
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FCollisionQueryParams Query(NAME_None, false, Me.Get());
	for (int32 Angle = 0; Angle < 360; Angle += 45)
	{
		const FVector2D Way(FRotator(0, Angle, 0).Vector());
		TArray<FVector> Feet;
		bool bFree = true;
		for (float Away = From; bFree && Away >= Reach; Away -= Pace)
		{
			FVector Ground = FVector::ZeroVector;
			bFree = Hub->FindGround(FVector2D(Thing) + Way * Away, Ground, Me.Get());
			if (bFree && Feet.Num() > 0)
			{
				const FVector Last = Feet.Last();
				const FVector Up(0, 0, 105);
				FHitResult Hit;
				bFree = Ground.Z - Last.Z < Step && Last.Z - Ground.Z < 150 && (Feet.Num() < 2 || Ground.Z - Feet[Feet.Num() - 2].Z < Rise)
					&& !Me->GetWorld()->SweepSingleByChannel(Hit, Last + Up, Ground + Up, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(35), Query);
			}
			Feet.Add(Ground);
		}
		if (bFree && FMath::Abs(Feet.Last().Z - Thing.Z) < 100)
		{
			return true;
		}
	}
	return false;
}

/** What a vehicle brings has to be unloaded where the vehicle can stand: a road at the same height, as near as the door rule says */
void UHoamatAllJobsTest::CheckUnload(const FTaskRun& Run, const FTaskStep& Step, const FVector2D& Marker, const FVector& Floor)
{
	if (Step.Kind->Verb != TEXT("unload") || Run.Def->Vehicle.IsNone())
	{
		return;
	}
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	double Level = UE_BIG_NUMBER, Any = UE_BIG_NUMBER;
	for (float Away = 0; Away <= 60 && Level > 100; Away += Away < 10 ? 0.5f : 2)
	{
		for (int32 Angle = 0; Angle < 360; Angle += 15)
		{
			FVector Street;
			FString On;
			if (Hub->FindGround(Marker + FVector2D(FRotator(0, Angle, 0).Vector()) * Away * 100, Street, Me.Get(), &On) && (On.StartsWith(TEXT("SM_Road")) || On.StartsWith(TEXT("SM_Bridge"))))
			{
				Any = FMath::Min<double>(Any, Away);
				Level = FMath::Abs(Street.Z - Floor.Z) < 150 ? FMath::Min<double>(Level, Away) : Level;
			}
		}
	}
	++Unloads;
	if (Level > 7.5)
	{
		++FarUnloads;
		Note(FString::Printf(TEXT("     %s: unloads at (%.0f, %.0f), the nearest road %s, at the same height %s"), *Run.Def->Id.ToString(), Marker.X / 100, Marker.Y / 100,
			Any < 100 ? *FString::Printf(TEXT("%.0f m away"), Any) : TEXT("more than 60 m away"), Level < 100 ? *FString::Printf(TEXT("%.0f m"), Level) : TEXT("none")));
	}
}

void UHoamatAllJobsTest::LookAtThings(const FTaskRun& Run, const FTaskStepRun& On, const FString& Where)
{
	const TArray<FHoamatTaskView> Views = Tasks()->GetTasks();
	const FHoamatTaskView* View = Views.FindByPredicate([&Run](const FHoamatTaskView& One) { return One.Id == Run.Def->Id; });
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FTaskStep* Step = Tasks()->GetRunner().CurrentStep(Run);
	// what walks or is pushed takes its marker along: the place where it starts counts, and where it has to go
	const bool bMoves = Step && (Step->Kind->Goal == ETaskGoal::Bring || Step->Kind->Goal == ETaskGoal::Follow || Step->Kind->Goal == ETaskGoal::Catch);
	TArray<FVector2D> Marks = View ? View->Locations : TArray<FVector2D>();
	const int32 Shown = Marks.Num();
	const FTaskPlace* Goal = bMoves && Shown > 0 ? Tasks()->GetData().Place(Step->To) : nullptr;
	if (Goal)
	{
		Marks.Add(Goal->At * 100);
		Goals.Add(FString::Printf(TEXT("%s step %d goal"), *Run.Def->Id.ToString(), Run.Index));
	}
	for (int32 i = 0; i < Marks.Num(); ++i)
	{
		const FVector2D& Marker = Marks[i];
		const FString Key = i == Shown ? FString::Printf(TEXT("%s step %d goal"), *Run.Def->Id.ToString(), Run.Index)
			: bMoves ? FString::Printf(TEXT("%s step %d number %d"), *Run.Def->Id.ToString(), Run.Index, i)
			: FString::Printf(TEXT("%s %.0f %.0f"), *Run.Def->Id.ToString(), Marker.X / 100, Marker.Y / 100);
		FVector Floor;
		FString On1;
		if (!Step || Markers.Contains(Key) || !Hub->IsGroundLoaded(Marker) || !Hub->FindGround(Marker, Floor, Me.Get(), &On1))
		{
			continue;
		}
		Markers.Add(Key);
		// goods beside the road; what is repaired or cleaned may lie on it, and who drives stops there
		static const TSet<FName> Goods = { TEXT("load"), TEXT("unload"), TEXT("take") };
		if (On1.StartsWith(TEXT("SM_Road")) || On1.StartsWith(TEXT("SM_Bridge")))
		{
			++OnRoad;
			// a vehicle that is itself delivered may stand on the road
			if (Goods.Contains(Step->Kind->Verb) && Tasks()->GetData().Thing(Step->What).Vehicle.IsNone())
			{
				++BadMarkers;
				Note(FString::Printf(TEXT("BROKEN %s, %s: the marker of goods at (%.0f, %.0f) is on the road, %s"), *Run.Def->Id.ToString(), *Where, Marker.X / 100, Marker.Y / 100, *On1));
			}
		}
		TArray<FOverlapResult> Hits;
		CheckUnload(Run, *Step, Marker, Floor);
		Me->GetWorld()->OverlapMultiByObjectType(Hits, Floor + FVector(0, 0, 130), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeCapsule(30, 80), FCollisionQueryParams(NAME_None, false, Me.Get()));
		for (const FOverlapResult& Hit : Hits)
		{
			const UPrimitiveComponent* Wall = Hit.GetComponent();
			if (Wall && Wall->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block && !Wall->GetName().StartsWith(TEXT("Landscape")))
			{
				++BadMarkers;
				Note(FString::Printf(TEXT("BROKEN %s, %s: the marker at (%.0f, %.0f) is inside %s, %s"), *Run.Def->Id.ToString(), *Where, Marker.X / 100, Marker.Y / 100, *GetNameSafe(Hit.GetActor()),
					Cast<UStaticMeshComponent>(Wall) ? *GetNameSafe(Cast<UStaticMeshComponent>(Wall)->GetStaticMesh()) : TEXT("no mesh")));
				break;
			}
		}
	}
	for (const int32 Handle : On.Handles)
	{
		if (Handle <= 0 || Looked.Contains(Handle) || !View)
		{
			continue;
		}
		for (TActorIterator<AActor> It(Me->GetWorld()); It; ++It)
		{
			// it is hidden until the ground is loaded
			if (!It->ActorHasTag(TogetherThingTag(Handle)) || It->IsHidden() || !Hub->IsGroundLoaded(FVector2D(It->GetActorLocation())))
			{
				continue;
			}
			Looked.Add(Handle);
			const FVector2D Thing(It->GetActorLocation());
			double Off = UE_BIG_NUMBER;
			for (const FVector2D& Marker : View->Locations)
			{
				Off = FMath::Min(Off, FVector2D::Distance(Marker, Thing) / 100);
			}
			FVector Ground;
			const bool bReach = Hub->FindGround(Thing, Ground, *It) && CanWalkTo(Ground);
			if (Off >= 1 || !bReach)
			{
				++WrongPlaces;
				Note(FString::Printf(TEXT("BROKEN %s, %s: thing %d at (%.0f, %.0f), nearest marker %.1f m away, %s"), *Run.Def->Id.ToString(), *Where, Handle, Thing.X / 100, Thing.Y / 100, Off < UE_BIG_NUMBER ? Off : -1., bReach ? TEXT("can be reached") : TEXT("CANNOT be reached on foot")));
			}
			break;
		}
	}
}

void UHoamatAllJobsTest::Act(const FTaskRun& Run, const FTaskStep& Step, const FTaskStepRun& On, float DeltaSeconds)
{
	UHoamatTasksSubsystem* Jobs1 = Tasks();
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(GetGameInstance()->GetWorld());
	const FTaskData& Data = Jobs1->GetData();
	const FTaskThing& Thing = Data.Thing(Step.What);
	const FTaskPlace* Place = Data.Place(Step.At);
	const FString Name = FString::Printf(TEXT("step %d %s"), Run.Index + 1, *Step.Do.ToString());
	const FVector2D There = Place ? Place->At : FVector2D(Me->GetActorLocation()) / 100;
	const FString Where = Name + TEXT(", ") + Step.At.ToString();
	if (!Step.At.IsNone() && !Place)
	{
		Fault(Where + TEXT(": this place does not exist"));
	}
	ITaskWorld& World = Jobs1->GetRunnerWorld();
	if (bGround && SincePut > 0.3f)
	{
		LookAtThings(Run, On, Where);
	}

	// the nearest thing to use
	int32 Handle = 0;
	FVector2D Spot = FVector2D::ZeroVector;
	for (const int32 One : On.Handles)
	{
		FVector2D Here;
		if (One > 0 && World.Where(One, Here) && (!Handle || FVector2D::Distance(Here, At) < FVector2D::Distance(Spot, At)))
		{
			Handle = One;
			Spot = Here;
		}
	}
	const auto UseIt = [&]
	{
		Walk();
		if (!Handle)
		{
			return;
		}
		// from one side after the other, as somebody would who does not reach it
		static const FVector2D Sides[] = { { 1.1, 0 }, { -1.1, 0 }, { 0, 1.1 }, { 0, -1.1 } };
		const FVector2D Beside = Spot + Sides[Side % 4];
		if (!Go(Beside, Where, DeltaSeconds))
		{
			return;
		}
		FVector Ground;
		if (!UHoamatTogetherSubsystem::Get(this)->FindGround(Spot * 100, Ground, Me.Get()))
		{
			Fault(FString::Printf(TEXT("%s: no ground under the thing %s"), *Where, *Step.What.ToString()));
		}
		// the first one of a step with the key, the others at once
		const FRotator To = (Ground + FVector(0, 0, 30) - Me->GetActorLocation()).Rotation();
		Player()->SetControlRotation(FRotator(-25, To.Yaw, 0));
		if (!bKeyTried && FVector2D::Distance(FVector2D(Me->GetBodyLocation()) / 100, Beside) > 1.5 && Slips < 3)
		{
			// he has slipped or fallen; the next try begins from the same side
			++Slips;
			SideNote += FString::Printf(TEXT(" (slipped %.1f m, %.1f m down)"), FVector2D::Distance(FVector2D(Me->GetBodyLocation()) / 100, Beside), (Ground.Z - Me->GetBodyLocation().Z) / 100);
			At = FVector2D::ZeroVector;
			HoldKey(false);
			return;
		}
		if (!bKeyTried && SincePut < 1.6f)
		{
			Me->SetActorRotation(FRotator(0, To.Yaw, 0));
			return;
		}
		if (!bKeyTried && SincePut < 3 + Step.Kind->Seconds)
		{
			HoldKey(true);
			return;
		}
		if (!bKeyTried)
		{
			HoldKey(false);
			FString Can;
			for (const FHoamatPrompt& One : Me->GetInteractor()->GetPrompts())
			{
				Can += FString::Printf(TEXT(" [%s %s %s %.1f]"), *One.Action.ToString(), *One.Verb.ToString(), *One.Subject.ToString(), One.Held);
			}
			const FString Tried = FString::Printf(TEXT(" (%.1f m away, %.1f m higher, shown:%s)"), FVector2D::Distance(FVector2D(Me->GetBodyLocation()) / 100, Spot), (Ground.Z - Me->GetBodyLocation().Z) / 100, *Can);
			SideNote += Tried;
			Slips = 0;
			if (++Side < 4)
			{
				At = FVector2D::ZeroVector;
				return;
			}
			Fault(FString::Printf(TEXT("%s: the key did not work on %s%s"), *Where, *Step.What.ToString(), *SideNote));
		}
		HoldKey(false);
		bKeyTried = true;
		Jobs1->UseThing(Handle);
	};

	switch (Step.Kind->Goal)
	{
	case ETaskGoal::Reach:
		if (Step.Vehicle.IsNone())
		{
			Walk();
		}
		else if (!Drive(Step.Vehicle, Run.Def->Id))
		{
			return;
		}
		Go(There, Where, DeltaSeconds);
		return;

	case ETaskGoal::Use:
		UseIt();
		return;

	case ETaskGoal::Carry:
		if (!Thing.Vehicle.IsNone() && !Step.bHomes)
		{
			if (Drive(Thing.Vehicle, Run.Def->Id))
			{
				Go(There, Where, DeltaSeconds);
			}
			return;
		}
		UseIt();
		return;

	case ETaskGoal::Bring:
	{
		// goes behind it with the speed of a walk or of a car
		const FTaskPlace* Goal = Data.Place(Step.To);
		const FVector2D To = Goal ? Goal->At : There + FVector2D(35, 0);
		if (!Handle)
		{
			return;
		}
		const double Left = FVector2D::Distance(Spot, To);
		if (Left > 400 && Step.Kind->Verb != TEXT("tow"))
		{
			Remark(FString::Printf(TEXT("%s: has to be moved %.0f m on foot"), *Where, Left));
		}
		Walk();
		const FVector2D Way = (To - Spot).GetSafeNormal();
		UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
		const FVector2D Behind = (Spot - Way * 1.5) * 100;
		FVector Ground;
		At = FVector2D::ZeroVector;
		if (Hub->IsJumping())
		{
			return;
		}
		if (!Hub->IsGroundLoaded(Behind) || !Hub->FindGround(Behind, Ground, Me.Get()))
		{
			Hub->JumpTo(Behind);
			return;
		}
		Me->SetActorLocation(Ground + FVector(0, 0, 100), false, nullptr, ETeleportType::None);
		Me->GetCharacterMovement()->Velocity = FVector(Way * (Step.Kind->Verb == TEXT("tow") ? 1400 : 300), 0);
		return;
	}

	case ETaskGoal::Stay:
		if (Handle)
		{
			UseIt();
			return;
		}
		Walk();
		Go(There, Where, DeltaSeconds);
		return;

	case ETaskGoal::Follow:
	case ETaskGoal::Catch:
		Walk();
		if (!On.bBegun || !Handle)
		{
			Go(There, Where, DeltaSeconds);
		}
		else if (FVector2D::Distance(At, Spot) > (Step.Kind->Goal == ETaskGoal::Catch ? 6 : 70) || FVector2D::Distance(At, Spot) < (Step.Kind->Goal == ETaskGoal::Catch ? 0 : 20) || !bGround)
		{
			Go(Spot + FVector2D(Step.Kind->Goal == ETaskGoal::Catch ? 2 : 45, 0), Where + TEXT(", on the way"), DeltaSeconds);
		}
		return;

	case ETaskGoal::Course:
		if (Step.Vehicle.IsNone() ? Run.Def->Vehicle.IsNone() || !Drive(Run.Def->Vehicle, Run.Def->Id) : !Drive(Step.Vehicle, Run.Def->Id))
		{
			if (!Step.Vehicle.IsNone())
			{
				return;
			}
			Walk();
		}
		if (On.Spots.IsValidIndex(On.Done))
		{
			Go(On.Spots[On.Done], FString::Printf(TEXT("%s, point %d of %d"), *Where, On.Done + 1, On.Spots.Num()), DeltaSeconds);
		}
		return;

	case ETaskGoal::Talk:
		Walk();
		if (Step.bHomes)
		{
			UseIt();
			return;
		}
		if (People->GetData()->FindPerson(Step.Person) == INDEX_NONE)
		{
			Fault(FString::Printf(TEXT("%s: the person %s does not exist"), *Name, *Step.Person.ToString()));
		}
		if (Go(There, Where, DeltaSeconds) && SincePut > 3 && FVector2D::Distance(FVector2D(People->GetPersonLocation(Step.Person)) / 100, There) < 40)
		{
			if (!People->CanMeet(Step.Person))
			{
				Remark(FString::Printf(TEXT("%s: %s cannot be met at this time"), *Where, *Step.Person.ToString()));
			}
			Jobs1->Talked(Step.Person);
		}
		else if (bGround && SincePut > 15)
		{
			Remark(FString::Printf(TEXT("%s: %s is not there at this time, a note is left"), *Where, *Step.Person.ToString()));
		}
		return;

	case ETaskGoal::Wait:
		Walk();
		if (Step.At.IsNone() || Go(There, Where, DeltaSeconds))
		{
			const int32 Wait = (Step.Until - World.Moment().MinuteOfDay() + 1440) % 1440;
			if (Wait > 0 && Wait < 1080 && Seconds - DoneBefore > 2)
			{
				DoneBefore = int32(Seconds);
				UHoamatTogetherSubsystem::Get(this)->SkipMinutes(Wait);
			}
		}
		return;

	case ETaskGoal::Hide:
		Walk();
		if (!Step.At.IsNone())
		{
			Go(There, Where, DeltaSeconds);
		}
		return;

	case ETaskGoal::Event:
		Remark(FString::Printf(TEXT("%s: waits for the event %s, sent by the test"), *Name, *Step.Event.ToString()));
		Jobs1->ReportEvent(Step.Event, Run.Cause.About, Me->GetActorLocation(), NAME_None);
		return;
	}
}

void UHoamatAllJobsTest::Drop()
{
	APawn* Body = Player()->GetPawn();
	Home = Body->GetActorLocation();
	SincePut = 0;
	Body->SetActorLocation(Home - FVector(0, 0, 8000), false, nullptr, ETeleportType::ResetPhysics);
}

bool UHoamatAllJobsTest::IsBack(const TCHAR* Who)
{
	SincePut += GetGameInstance()->GetWorld()->GetDeltaSeconds();
	const double Away = FVector::Distance(Player()->GetPawn()->GetActorLocation(), Home) / 100;
	const bool bBack = Away < 5 && SincePut > 1;
	if (!bBack && SincePut < 20)
	{
		return false;
	}
	bFallFault |= !bBack;
	Note(FString::Printf(TEXT("%s 80 m below the ground %s: %.1f m from the old place after %.1f s"), bBack ? TEXT("ok    ") : TEXT("BROKEN"), Who, Away, SincePut));
	return true;
}

bool UHoamatAllJobsTest::StandOnSlopes(float DeltaSeconds)
{
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FTaskPlace* Meadow = Tasks()->GetData().Place(TEXT("m_orchard"));
	if (!Meadow)
	{
		return true;
	}
	if (Slopes.IsEmpty())
	{
		if (!Go(Meadow->At, TEXT("the meadow"), DeltaSeconds))
		{
			return false;
		}
		// the spots that come nearest to these degrees
		static const float Wanted[] = { 20, 25, 28, 31, 34, 37, 40, 45 };
		Slopes.Init(FVector::ZeroVector, UE_ARRAY_COUNT(Wanted));
		for (int32 X = -100; X <= 100; X += 4)
		{
			for (int32 Y = -100; Y <= 100; Y += 4)
			{
				const FVector2D Spot = Meadow->At * 100 + FVector2D(X, Y) * 100;
				FVector East, West, South, North;
				FString On;
				if (!Hub->FindGround(Spot + FVector2D(80, 0), East, Me.Get(), &On) || !On.StartsWith(TEXT("Landscape")) || !Hub->FindGround(Spot - FVector2D(80, 0), West, Me.Get())
					|| !Hub->FindGround(Spot + FVector2D(0, 80), South, Me.Get()) || !Hub->FindGround(Spot - FVector2D(0, 80), North, Me.Get()))
				{
					continue;
				}
				const float Degrees = FMath::RadiansToDegrees(FMath::Atan(FVector2D((East.Z - West.Z) / 160, (South.Z - North.Z) / 160).Size()));
				for (int32 i = 0; i < Slopes.Num(); ++i)
				{
					if (FMath::Abs(Degrees - Wanted[i]) < FMath::Min(1.5, FMath::Abs(Slopes[i].Z - Wanted[i])))
					{
						Slopes[i] = FVector(Spot, Degrees);
					}
				}
			}
		}
		Side = 0;
		SincePut = -1;
		return false;
	}
	for (; Slopes.IsValidIndex(Side) && Slopes[Side].Z == 0; ++Side) {}
	if (!Slopes.IsValidIndex(Side))
	{
		Side = 0;
		At = FVector2D::ZeroVector;
		return true;
	}
	if (SincePut < 0)
	{
		SincePut = 0;
		bSlid = false;
		Hub->FindGround(FVector2D(Slopes[Side]), Put, Me.Get());
		Me->GetPersonMovement()->StopMovementImmediately();
		Me->PlaceFeet(Put, 0);
		return false;
	}
	SincePut += DeltaSeconds;
	bSlid |= Me->GetPersonMovement()->IsSliding();
	if (SincePut > 3)
	{
		const FHoamatGround& Ground = Me->GetPersonMovement()->GetGround();
		Note(FString::Printf(TEXT("       stands still for 3 s on %.0f degrees at (%.0f, %.0f, %.0f) cm, %s, wetness %.2f: %s, moved %.1f m"), Slopes[Side].Z, Put.X, Put.Y, Put.Z, *Ground.Kind.ToString(), Ground.Wetness, bSlid ? TEXT("SLIDES") : TEXT("stands"), FVector::Dist(Put, Me->GetBodyLocation()) / 100));
		++Side;
		SincePut = -1;
	}
	return false;
}

bool UHoamatAllJobsTest::JumpWhileLying(float DeltaSeconds)
{
	UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FTaskPlace* Away = Tasks()->GetData().Place(TEXT("a_bocce"));
	if (!Away)
	{
		return true;
	}
	SincePut += DeltaSeconds;
	switch (Side)
	{
	case 0:
		if (bHeldNext)
		{
			Me->Hold();	// as a vehicle does while he gets out
		}
		else
		{
			Me->FallOver(FVector(200, 0, 200), nullptr);
		}
		break;
	case 1:
		if (SincePut < 0.5f)
		{
			return false;
		}
		bLay = Me->IsDown() || Me->GetPersonState() == EHoamatPersonState::Held;
		Hub->JumpTo(Away->At * 100);
		break;
	case 2:
		if (Hub->IsJumping() && SincePut < 60)
		{
			return false;
		}
		break;
	default:
		if (SincePut < 3)
		{
			return false;
		}
		FVector Ground;
		const double Off = FVector2D::Distance(FVector2D(Me->GetActorLocation()) / 100, Away->At);
		const double Above = Hub->FindGround(FVector2D(Me->GetActorLocation()), Ground, Me.Get()) ? (Me->GetBodyLocation().Z - Ground.Z) / 100 : -1000;
		const bool bOk = bLay && Off < 5 && FMath::Abs(Above) < 0.5 && !Hub->IsJumping();
		bFallFault |= !bOk;
		Note(FString::Printf(TEXT("%s sent away while he %s: %s, 3 s later %.1f m from the place and %.1f m above the ground"), bOk ? TEXT("ok    ") : TEXT("BROKEN"), bHeldNext ? TEXT("gets out of a vehicle") : TEXT("lies"), bLay ? TEXT("so it was") : TEXT("BUT he stood"), Off, Above));
		Side = 0;
		SincePut = 0;
		At = FVector2D::ZeroVector;
		bHeldNext = !bHeldNext;
		return !bHeldNext;
	}
	++Side;
	SincePut = 0;
	return false;
}

void UHoamatAllJobsTest::Tick(float DeltaSeconds)
{
	Seconds += DeltaSeconds;
	UHoamatTasksSubsystem* Jobs1 = Tasks();
	switch (Phase)
	{
	case EPhase::WaitForGame:
		Me = Player() ? Cast<AHoamatPerson>(Player()->GetPawn()) : nullptr;
		if (Seconds > 4 && Me.IsValid() && Jobs1 && Jobs1->IsReady())
		{
			FString Only;
			FParse::Value(FCommandLine::Get(), TEXT("HoamatOnlyJobs="), Only, false);
			TArray<FString> Wanted;
			Only.ParseIntoArray(Wanted, TEXT(","));
			for (const FTaskDef& Def : Jobs1->GetData().Tasks)
			{
				if (Wanted.IsEmpty() || Wanted.Contains(Def.Id.ToString()))
				{
					Jobs.Add(Def.Id);
				}
			}
			Phase = EPhase::Fall;
			Still = 0;
			Seconds = 0;
			Drop();
		}
		else if (!bCarFell && Player() && Cast<AHoamatVehicle>(Player()->GetPawn()))
		{
			// first the fall in the vehicle
			if (Home.IsZero() && Seconds > 6)
			{
				Drop();
			}
			else if (!Home.IsZero() && IsBack(TEXT("in the vehicle")))
			{
				bCarFell = true;
			}
		}
		else if (Seconds > 8 && Seconds - Still > 5 && Player() && Cast<AHoamatVehicle>(Player()->GetPawn()))
		{
			// the game begins in the vehicle
			Still = Seconds;
			Player()->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Pressed, 1, 1));
			Player()->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Released, 0, 1));
		}
		else if (Seconds > 120)
		{
			Note(TEXT("FAIL the game has no player on foot or no tasks"));
			Finish();
		}
		return;

	case EPhase::Fall:
		if (IsBack(TEXT("on foot")))
		{
			Phase = EPhase::Stand;
			At = FVector2D::ZeroVector;
		}
		return;

	case EPhase::Stand:
		if (StandOnSlopes(DeltaSeconds))
		{
			RescuesBefore = UHoamatTogetherSubsystem::Get(this)->Rescues;
			Phase = EPhase::Lie;
			SincePut = 0;
		}
		return;

	case EPhase::Lie:
		if (JumpWhileLying(DeltaSeconds))
		{
			Phase = EPhase::Begin;
		}
		return;

	case EPhase::Begin:
		if (!Jobs.IsValidIndex(Index))
		{
			Finish();
			return;
		}
		Seconds = 0;
		Begin(Jobs[Index]);
		Phase = EPhase::Play;
		return;

	case EPhase::Rest:
		// things and vehicles go
		if (Seconds > 1)
		{
			Phase = EPhase::Begin;
		}
		return;

	default:
		break;
	}

	const FName Id = Jobs[Index];
	const FTaskRunner& Runner = Jobs1->GetRunner();
	const FTaskRun* Run = Runner.FindRun(Id);
	if (!Run)
	{
		const FTaskHistory* Past = Runner.GetHistory(Id);
		if (Past && Past->Done > 0)
		{
			Over(Id, true, FString());
		}
		else if (Past && Past->Failed > 0)
		{
			Over(Id, false, TEXT("failed at: ") + LastState);
		}
		else if (Seconds > 4)
		{
			Over(Id, false, TEXT("never began"));
		}
		return;
	}
	if (Run->bTurn)
	{
		// the middle talk of a story
		UHoamatPeopleSubsystem::Get(GetGameInstance()->GetWorld())->SetFlag(FName(*(Id.ToString() + TEXT("_path"))), TEXT("kind"));
		return;
	}
	const FTaskStep* Step = Runner.CurrentStep(*Run);
	const FString State = FString::Printf(TEXT("step %d%s %s %s %s, %d of %d"), Run->Index + 1, Run->bSecond ? TEXT(" of the second half") : TEXT(""), *Step->Do.ToString(), *Step->What.ToString(), *Step->At.ToString(), Run->Main.Done, Run->Main.Needed);
	Still = State == LastState ? Still + DeltaSeconds : 0;
	if (State != LastState)
	{
		if (Run->Main.Done == 0)
		{
			bKeyTried = false;
			Side = 0;
			Slips = 0;
			SideNote.Reset();
		}
		else if (bHeld)
		{
			bKeyTried = true;	// it worked
		}
		HoldKey(false);
		LastState = State;
	}
	const float Most = 60 * FMath::Max3(Step->MaxMinutes, Step->Kind->Minutes, 0.f) + 90 + (Step->Kind->Goal == ETaskGoal::Bring ? 400 : 0);
	if (Still > Most)
	{
		FString Around = FString::Printf(TEXT(". The player is at (%.0f, %.0f), %.1f m high"), Me->GetActorLocation().X / 100, Me->GetActorLocation().Y / 100, Me->GetActorLocation().Z / 100);
		for (const int32 Handle : Run->Main.Handles)
		{
			FVector2D Here;
			if (Handle > 0 && Tasks()->GetRunnerWorld().Where(Handle, Here))
			{
				Around += FString::Printf(TEXT(", a thing at (%.0f, %.0f)"), Here.X, Here.Y);
			}
		}
		if (const FHitResult& Wall = Me->GetCharacterMovement()->CurrentFloor.HitResult; Wall.GetActor())
		{
			Around += TEXT(", stands on ") + GetNameSafe(Wall.GetComponent());
		}
		Over(Id, false, TEXT("stuck at: ") + State + Around);
		return;
	}
	Act(*Run, *Step, Run->Main, DeltaSeconds);
}

#else

UHoamatTasksSubsystem* UHoamatAllJobsTest::Tasks() const { return nullptr; }

void UHoamatAllJobsTest::Tick(float DeltaSeconds)
{
	Note(TEXT("FAIL this build has no tasks, people or walking"));
	Finish();
}

#endif
