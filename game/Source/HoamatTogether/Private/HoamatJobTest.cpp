#include "HoamatJobTest.h"

#include "Engine/GameInstance.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HoamatParking.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TogetherLink.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "UnrealClient.h"
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_DESTRUCTION
#include "HoamatDestructionSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatSaveSubsystem.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif
#include "Framework/Application/SlateApplication.h"
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleData.h"
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatInteractor.h"
#include "HoamatPerson.h"
#endif

namespace
{
	const FName Job = TEXT("apple_run");
	const FName Vehicle = TEXT("fendt");
	const FName Giver = TEXT("erwin_mitterer");
}

bool UHoamatJobTest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatJobTest="), Unused);
}

TStatId UHoamatJobTest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatJobTest, STATGROUP_Tickables);
}

void UHoamatJobTest::Note(const FString& What)
{
	Report.Add(What);
	UE_LOG(LogHoamatTogether, Display, TEXT("JOB %s"), *What);
}

void UHoamatJobTest::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Note((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
}

void UHoamatJobTest::Do(TFunction<void()> Work)
{
	Steps.Add({ FString(), [Work] { Work(); return true; }, 0 });
}

void UHoamatJobTest::Wait(float Seconds)
{
	Steps.Add({ TEXT("waiting"), [this, Seconds] { return StepTime >= Seconds; }, Seconds * 20 + 10 });
}

void UHoamatJobTest::Until(const FString& Name, float Timeout, TFunction<bool()> Condition)
{
	Steps.Add({ Name, [this, Name, Condition]
	{
		if (!Condition())
		{
			return false;
		}
		Check(true, FString::Printf(TEXT("%s, after %.1f s"), *Name, StepTime));
		return true;
	}, Timeout });
}

void UHoamatJobTest::Shoot(const FString& Name) const
{
	if (FApp::CanEverRender())
	{
		FScreenshotRequest::RequestScreenshot(FPaths::GetPath(ReportFile) / Name + TEXT(".png"), true, false);
	}
}

void UHoamatJobTest::Picture(const FString& Name)
{
	Do([this, Name] { Shoot(Name); });
	Wait(0.5f);
}

void UHoamatJobTest::Finish()
{
	Steps.Reset();
	if (const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this))
	{
		Check(Hub->Rescues == 0, FString::Printf(TEXT("the player fell through the ground %d times"), Hub->Rescues));
	}
	Note(FString::Printf(TEXT("%d checks failed"), Failed));
	FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void UHoamatJobTest::Tick(float DeltaSeconds)
{
	StepTime += DeltaSeconds;
	const FStep Step = Steps[Next];
	if (!Step.Do())
	{
		if (StepTime > Step.Timeout && FPlatformTime::Seconds() - StepStart > Step.Timeout)
		{
			// what comes after it needs this one
			Check(false, FString::Printf(TEXT("%s: not in %.0f s"), *Step.Name, Step.Timeout));
			Finish();
		}
		return;
	}
	++Next;
	StepTime = 0;
	StepStart = FPlatformTime::Seconds();
	if (Next >= Steps.Num())
	{
		Finish();
	}
}

void UHoamatJobTest::Key(FName Name, bool bDown) const
{
	if (APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController())
	{
		const FKey Pressed(Name);
		if (Name != TEXT("W"))
		{
			const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
			UE_LOG(LogHoamatTogether, Log, TEXT("KEY test %s %s in frame %llu, last frame %.0f ms, %s, input %s, focus %s"), *Name.ToString(), bDown ? TEXT("down") : TEXT("up"), GFrameCounter,
				FApp::GetDeltaTime() * 1000, *GetNameSafe(Player->GetPawn()), Player->InputEnabled() ? TEXT("on") : TEXT("off"), Focus ? *Focus->GetTypeAsString() : TEXT("nowhere"));
		}
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(Pressed, bDown ? IE_Pressed : IE_Released, bDown ? 1 : 0, 1));
	}
}

void UHoamatJobTest::Tap(FName Name)
{
	Do([this, Name] { Key(Name, true); });
	Wait(0.1f);
	Do([this, Name] { Key(Name, false); });
}

void UHoamatJobTest::PickAnswer(int32 Index) const
{
	const auto Press = [](const FKey& Pressed)
	{
		const FKeyEvent Event(Pressed, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	};
	// a new step of a talk begins at the first answer
	for (int32 i = 0; i < Index; ++i)
	{
		Press(EKeys::Down);
	}
	Press(EKeys::Enter);
}

APawn* UHoamatJobTest::Pawn() const
{
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	return Player ? Player->GetPawn() : nullptr;
}

AHoamatVehicle* UHoamatJobTest::Car() const
{
	return Cast<AHoamatVehicle>(Pawn());
}

UHoamatTasksSubsystem* UHoamatJobTest::Tasks() const
{
#if WITH_HOAMAT_TASKS
	return UHoamatTasksSubsystem::Get(GetGameInstance()->GetWorld());
#else
	return nullptr;
#endif
}

AHoamatVehicle* UHoamatJobTest::Tractor() const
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

#if WITH_HOAMAT_TASKS && WITH_HOAMAT_PLAYER

bool UHoamatJobTest::FindJob(FHoamatTaskView& Out) const
{
	for (const FHoamatTaskView& One : Tasks()->GetTasks())
	{
		if (One.Id == Job)
		{
			Out = One;
			return true;
		}
	}
	return false;
}

bool UHoamatJobTest::Put(const FVector2D& Centimetres, float Beside)
{
	UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FVector2D To = Centimetres + FVector2D(Beside, 0);
	if (bPlaced || !Pawn())
	{
		return bPlaced;
	}
	if (!Sent.Equals(To, 1))
	{
		Sent = To;
		Hub->JumpTo(To);
		return false;
	}
	bPlaced = !Hub->IsJumping();
	Sent = bPlaced ? FVector2D::ZeroVector : Sent;
	return bPlaced;
}

void UHoamatJobTest::Look(const FVector& At) const
{
	APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	if (Player && Pawn())
	{
		const FRotator To = (At - Pawn()->GetActorLocation()).Rotation();
		Player->SetControlRotation(FRotator(-25, To.Yaw, 0));
		Pawn()->SetActorRotation(FRotator(0, To.Yaw, 0));
	}
}

/** One load of crates with the key: walks up to it, sees the word for it, holds the key, and it is on the vehicle */
void UHoamatJobTest::Load()
{
	Do([this]
	{
		FHoamatTaskView View;
		bPlaced = false;
		if (FindJob(View) && View.Locations.Num() > 0)
		{
			Goal = View.Locations[0];
			Before = View.Done;
		}
	});
	// the marker is what a player follows; it moves when the crates get their place
	const auto Follow = [this]
	{
		FHoamatTaskView View;
		Goal = FindJob(View) && View.Locations.Num() > 0 ? View.Locations[0] : Goal;
	};
	Until(TEXT("stands 3 m from the crates"), 90, [this, Follow] { Follow(); return Put(Goal, 300); });
	Wait(1);
	Do([this, Follow] { Follow(); Tries = 1; bKey = false; });
	// walks up to them, from the next side if he does not get there
	Until(TEXT("walked up to the crates, and the key offers to load them"), 45, [this, Since = MakeShared<double>(0), Began = MakeShared<int32>(0)]
	{
		const double Now = GetGameInstance()->GetWorld()->GetTimeSeconds();
		const AHoamatPerson* Person = Cast<AHoamatPerson>(Pawn());
		UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
		if (!Person)
		{
			return false;
		}
		if (*Began != Tries)
		{
			*Began = Tries;
			*Since = Now;
		}
		FVector Ground;
		Hub->FindGround(Goal, Ground, Pawn());
		const float Far = FVector2D::Distance(FVector2D(Person->GetBodyLocation()), Goal) / 100;
		FString Can;
		for (const FHoamatPrompt& One : Person->GetInteractor()->GetPrompts())
		{
			Can += One.Action == TEXT("IA_Use") && One.Held >= 0 ? One.Verb.ToString() + TEXT(" ") + One.Subject.ToString() : FString();
		}
		const bool bThere = !Can.IsEmpty() && Far < 2;
		const bool bGiveUp = Now - *Since > 7;
		if (Tries > 4)
		{
			return false;
		}
		if (!bThere && !bGiveUp)
		{
			Look(Ground);
			if (bKey != Now - *Since > 0.7)
			{
				bKey = !bKey;
				Key(TEXT("W"), bKey);
			}
			return false;
		}
		Key(TEXT("W"), false);
		bKey = false;
		FString On;
		FVector Feet;
		Hub->FindGround(FVector2D(Person->GetBodyLocation()), Feet, Person, &On);
		Note(FString::Printf(TEXT("     %s from side %d after %.1f s: %.1f m away and %.1f m higher, standing on %s"), bThere ? *Can : TEXT("NO OFFER"), Tries, Now - *Since, Far, (Person->GetBodyLocation().Z - Ground.Z) / 100, *On));
		static const FVector2D Sides[] = { { 0, 0 }, { -600, 0 }, { -300, 300 }, { -300, -300 } };
		if (!bThere)
		{
			if (Tries < UE_ARRAY_COUNT(Sides))
			{
				bPlaced = false;
				Put(Goal + Sides[Tries], 300);
			}
			++Tries;
		}
		return bThere;
	});
	Wait(0.4f);
	if (Loads == 0)
	{
		Picture(TEXT("2_crates"));
		// standing there must not be enough for a person, and a short press neither
		Tap(TEXT("E"));
		Wait(3);
		Do([this]
		{
			FHoamatTaskView View;
			Check(FindJob(View) && View.Done == Before, TEXT("standing there and a short press load nothing"));
		});
	}
	Do([this] { Key(TEXT("E"), true); });
	Until(TEXT("the crates are loaded with the key held"), 8, [this]
	{
		FHoamatTaskView View;
		return FindJob(View) && (View.Done > Before || View.Marker == TEXT("goal"));
	});
	Do([this]
	{
		Key(TEXT("E"), false);
		FHoamatTaskView View;
		FindJob(View);
		Note(FString::Printf(TEXT("     %s, %d of %d"), *View.Step.ToString(), View.Done, View.Needed));
	});
	Wait(0.3f);
	++Loads;
}

/** Goes to the giver, talks to him with the key, takes the job among his answers and says yes */
void UHoamatJobTest::Talk()
{
#if WITH_HOAMAT_PEOPLE
	const auto People = [this] { return UHoamatPeopleSubsystem::Get(GetGameInstance()->GetWorld()); };
	// He may be asleep, behind a closed door or in a house: then later again. Nobody appears in sight or, outdoors, closer
	// than 25 m, and indoors only from nearby: so by turns at some distance and near him, looking away.
	Do([this] { NextAnswer = 0; Tries = 0; });
	Until(TEXT("the giver of the job is there"), 240, [this, People]
	{
		const FVector Him = People()->GetPersonLocation(Giver);
		if (People()->FindTalkPartner(Him - FVector(100, 0, 0), FVector::ForwardVector) == Giver)
		{
			return true;
		}
		if (StepTime >= NextAnswer)
		{
			NextAnswer = StepTime + 8;
			const bool bMeet = People()->CanMeet(Giver);
			const int32 Has = Tasks()->GetOffers(Giver).Num();
			UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
			Note(FString::Printf(TEXT("     %s: %s, %d jobs, %.0f m away"), *Hub->Now().ToString(), bMeet ? TEXT("can be met") : TEXT("cannot be met"), Has, FVector::Dist2D(Him, Pawn()->GetActorLocation()) / 100));
			if (!bMeet || Has == 0)
			{
				Hub->SkipMinutes(35);
				Tries = 0;
				return false;
			}
			Goal = FVector2D(Him) + FVector2D(Tries++ % 2 ? 1000 : 7000, 0);
			bPlaced = false;
		}
		if (Tries > 0 && !bPlaced && Put(Goal, 0))
		{
			Look(Pawn()->GetActorLocation() * 2 - Him);
		}
		return false;
	});
	Do([this] { bPlaced = false; });
	Until(TEXT("is 5 m from the giver"), 90, [this, People] { return Put(FVector2D(People()->GetPersonLocation(Giver)), 500); });
	Wait(1);
	// he may be at work and walk about: follow him until the display says that one can talk to him
	Do([this] { bKey = false; });
	Until(TEXT("walked up to him, and the prompt is there"), 40, [this, People]
	{
		const AHoamatPerson* Me = Cast<AHoamatPerson>(Pawn());
		if (!Me)
		{
			return false;
		}
		const FVector Him = People()->GetPersonLocation(Giver);
		const float Far = FVector::Dist2D(Him, Me->GetBodyLocation()) / 100;
		for (const FHoamatPrompt& One : Me->GetInteractor()->GetPrompts())
		{
			if (One.Action == TEXT("IA_Use") && One.Subject.ToString() == People()->GetPersonName(Giver).ToString())
			{
				Key(TEXT("W"), false);
				Note(FString::Printf(TEXT("     the prompt says: %s %s, %.1f m away"), *One.Verb.ToString(), *One.Subject.ToString(), Far));
				return true;
			}
		}
		Look(Him);
		if (bKey != Far > 1.4f)
		{
			bKey = !bKey;
			Key(TEXT("W"), bKey);
		}
		return false;
	});
	Do([this] { Shoot(TEXT("0_giver")); });
	Tap(TEXT("E"));
	// he may have walked on in the same moment; then a player follows and presses again, and the report says so
	Do([this] { Tries = 1; bKey = false; });
	Until(TEXT("the key opens the talk with him"), 12, [this, People, Next = MakeShared<double>(0), Down = MakeShared<bool>(false)]
	{
		const double Now = GetGameInstance()->GetWorld()->GetTimeSeconds();
		const AHoamatPerson* Me = Cast<AHoamatPerson>(Pawn());
		if (People()->GetTalk().Person == Giver)
		{
			Key(TEXT("W"), false);
			Note(FString::Printf(TEXT("     the talk is open after %d presses"), Tries));
			return true;
		}
		if (*Next == 0)
		{
			*Next = Now + 1;
		}
		if (*Down && Now > *Next - 0.8)
		{
			*Down = false;
			Key(TEXT("E"), false);
		}
		if (!Me || Now < *Next)
		{
			return false;
		}
		const FVector Him = People()->GetPersonLocation(Giver);
		const float Far = FVector::Dist2D(Him, Me->GetBodyLocation()) / 100;
		Look(Him);
		const bool bPrompt = Me->GetInteractor()->GetPrompts().ContainsByPredicate([](const FHoamatPrompt& One) { return One.Action == TEXT("IA_Use"); });
		if (bKey != (!bPrompt && Far > 1.4f))
		{
			bKey = !bKey;
			Key(TEXT("W"), bKey);
		}
		if (bPrompt)
		{
			Note(FString::Printf(TEXT("     press %d had no effect; he is %.1f m away"), Tries, Far));
			++Tries;
			*Next = Now + 1;
			*Down = true;
			Key(TEXT("E"), true);
		}
		return false;
	});
	Wait(1);
	Picture(TEXT("0_talk"));
	Do([this] { NextAnswer = 0; });
	// only with keys of the keyboard in the window
	Until(TEXT("the job is among the answers and is chosen in the window"), 40, [this, People]
	{
		if (StepTime < NextAnswer)
		{
			return false;
		}
		NextAnswer = StepTime + 1;
		FString Title;
		for (const FHoamatTaskOffer& One : Tasks()->GetOffers(Giver))
		{
			Title = One.Id == Job ? One.Title.ToString() : Title;
		}
		const FHoamatTalkView Now = People()->GetTalk();
		Note(FString::Printf(TEXT("     %s: %s [%s]"), *Now.Name.ToString(), *Now.Text.ToString(), *FString::JoinBy(Now.Answers, TEXT(" | "), [](const FText& One) { return One.ToString(); })));
		const int32 Found = Title.IsEmpty() ? INDEX_NONE : Now.Answers.IndexOfByPredicate([&Title](const FText& One) { return One.ToString().Contains(Title); });
		// small talk first; the job may come at the end
		PickAnswer(FMath::Max(Found, 0));
		return Found != INDEX_NONE;
	});
	Wait(1);
	Do([this, People]
	{
		const FHoamatTalkView Now = People()->GetTalk();
		Note(FString::Printf(TEXT("     %s: %s [%s]"), *Now.Name.ToString(), *Now.Text.ToString(), *FString::JoinBy(Now.Answers, TEXT(" | "), [](const FText& One) { return One.ToString(); })));
		Check(Now.Answers.Num() == 2, TEXT("he tells about the job and asks for a yes or no"));
	});
	Picture(TEXT("0_talk_job"));
	Do([this] { PickAnswer(0); });
	Wait(0.5f);
	Do([this]
	{
		FHoamatTaskView View;
		Check(FindJob(View), FString::Printf(TEXT("the job begins with the yes, at %s %s"), *UHoamatTogetherSubsystem::Get(this)->Now().ToString(), *Tasks()->WhyNot(Job).ToString()));
	});
#endif
}

bool UHoamatJobTest::LendNext()
{
#if WITH_HOAMAT_PEOPLE
	const FTaskData& Data = Tasks()->GetData();
	while (Lending < Data.Tasks.Num() && Data.Tasks[Lending].Vehicle.IsNone())
	{
		++Lending;
	}
	if (Lending >= Data.Tasks.Num())
	{
		return true;
	}
	const FTaskDef& Def = Data.Tasks[Lending];
	const auto Done = [this] { ++Lending; bPlaced = false; PlacedAt = 0; };
	if (Def.Giver.IsNone())
	{
		Note(FString::Printf(TEXT("     %s: %s, nobody gives it, not looked at"), *Def.Id.ToString(), *Def.Vehicle.ToString()));
		Done();
		return false;
	}
	const FVector2D Near = FVector2D(UHoamatPeopleSubsystem::Get(GetGameInstance()->GetWorld())->GetPersonLocation(Def.Giver)) + FVector2D(150, 0);
	const double Now = FPlatformTime::Seconds();
	if (PlacedAt == 0)
	{
		PlacedAt = Now;
	}
	// the map around him needs real time, not that of the game
	UWorldPartitionSubsystem* Map = GetGameInstance()->GetWorld()->GetSubsystem<UWorldPartitionSubsystem>();
	const bool bHere = Put(Near, 0) && Now - PlacedAt > 1.5 && (!Map || Map->IsAllStreamingCompleted());
	if (!bHere && Now - PlacedAt < 30)
	{
		return false;
	}

	FString Text;
	TSharedPtr<FJsonObject> Names;
	FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Together/names.json")));
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Names);
	const UHoamatVehicleData* Car = nullptr;
	const auto Load = [](const FString& Name) { return LoadObject<UHoamatVehicleData>(nullptr, *FString::Printf(TEXT("/Game/Hoamat/Vehicles/%s/DA_%s.DA_%s"), *Name, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet); };
	if (Names)
	{
		for (const auto& One : Names->GetObjectField(TEXT("vehicles"))->Values)
		{
			if (!Car && One.Value->AsString() == Def.Vehicle.ToString())
			{
				Car = Load(FString(*One.Key));
			}
		}
		FString Instead;
		if (!Car && Names->GetObjectField(TEXT("instead"))->TryGetStringField(Def.Vehicle.ToString(), Instead))
		{
			Car = Load(Instead);
		}
	}
	const FString What = FString::Printf(TEXT("%s: %s beside %s"), *Def.Id.ToString(), *Def.Vehicle.ToString(), *Def.Giver.ToString());
	if (!Car || !bHere)
	{
		Check(false, What + (Car ? TEXT(", the map is not there after 30 s") : TEXT(", no such vehicle")));
		Done();
		return false;
	}
	FVector Ground(Near, 0);
	FRotator Facing;
	const double Began = FPlatformTime::Seconds();
	const EHoamatParking Found = TogetherFindParking(*GetGameInstance()->GetWorld(), *Car, Near, Ground, Facing);
	const TCHAR* Kinds[] = { TEXT("NO PLACE"), TEXT("good"), TEXT("FURTHER AWAY"), TEXT("ONLY ON THE ROAD"), TEXT("ONLY THE OLD CHOICE") };
	const bool bFallback = Found == EHoamatParking::Road || Found == EHoamatParking::Unwanted;
	const double Took = (FPlatformTime::Seconds() - Began) * 1000;
	const bool bOnLane = Found != EHoamatParking::None && TogetherIsOnLane(*GetGameInstance()->GetWorld(), *Car, FTransform(Facing, Ground + Facing.RotateVector(FVector(Car->BoxCentre.X, Car->BoxCentre.Y, 0))));
	Check(Found != EHoamatParking::None && !bFallback && !bOnLane, FString::Printf(TEXT("%s: %s, fallback %s, %.0f m away, %s, %.1f ms"), *What, Kinds[int32(Found)], bFallback ? TEXT("YES") : TEXT("no"), FVector2D::Distance(FVector2D(Ground), Near) / 100,
		bOnLane ? TEXT("IN THE WAY OF THE TRAFFIC") : TEXT("beside the lanes"), Took));
	if (bFallback || bOnLane)
	{
		Note(FString::Printf(TEXT("     the giver is at %s at %s, the vehicle at %s, facing %.0f"), *Near.ToString(), *UHoamatTogetherSubsystem::Get(this)->Now().ToString(), *Ground.ToCompactString(), Facing.Yaw));
	}
	Done();
	return false;
#else
	return true;
#endif
}

/** The marks on the maps and in the notebook, then all crates */
void UHoamatJobTest::LoadAll()
{
#if WITH_HOAMAT_UI
	Do([this]
	{
		// the job on the maps and in the notebook, and picked there
		UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(this);
		FHoamatTaskView View;
		const FHoamatUiTarget* Target = Ui && FindJob(View) ? Ui->GetTargets().FindByPredicate([](const FHoamatUiTarget& One) { return One.Id == Job; }) : nullptr;
		Check(Target && Target->Places.Num() > 0 && Target->Places == View.Locations && !Target->Step.IsEmpty(),
			FString::Printf(TEXT("the maps show where to go: %d places, \"%s\""), Target ? Target->Places.Num() : 0, Target ? *Target->Step.ToString() : TEXT("")));
		const FHoamatUiTask* Row = Ui ? Ui->GetOpenTasks().FindByPredicate([](const FHoamatUiTask& One) { return One.Id == Job; }) : nullptr;
		Check(Row && !Row->Title.IsEmpty() && !Row->Person.IsEmpty() && !Row->Place.IsEmpty() && Row->Euros > 0,
			FString::Printf(TEXT("the notebook has it: %s, %s, %s, %.0f euro, %d of %d"), Row ? *Row->Title.ToString() : TEXT("-"), Row ? *Row->Person.ToString() : TEXT("-"), Row ? *Row->Place.ToString() : TEXT("-"), Row ? Row->Euros : 0, Row ? Row->Done : 0, Row ? Row->Needed : 0));
		if (Ui)
		{
			Ui->OnTaskPicked.Broadcast(Job);
		}
	});
	Wait(0.3f);
	Do([this]
	{
		UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(this);
		const FHoamatUiTask* Row = Ui ? Ui->GetOpenTasks().FindByPredicate([](const FHoamatUiTask& One) { return One.Id == Job; }) : nullptr;
		Check(Row && Row->bTracked && !Ui->GetTargets().IsEmpty() && Ui->GetTargets().Last().Id == Job, TEXT("picked in the notebook, the display points to it"));
	});
	if (FApp::CanEverRender())
	{
		for (const TPair<const TCHAR*, EHoamatScreen>& One : { MakeTuple(TEXT("1_map"), EHoamatScreen::Map), MakeTuple(TEXT("1_notebook"), EHoamatScreen::Notebook) })
		{
			Do([this, Screen = One.Value] { UHoamatUiSubsystem::Get(this)->Open(Screen); });
			Wait(1.5f);
			Picture(One.Key);
			Do([this] { UHoamatUiSubsystem::Get(this)->CloseAll(); });
			Wait(0.5f);
		}
	}
#endif
	Picture(TEXT("1_start"));
	// 40 crates, five at once
	for (int32 i = 0; i < 8; ++i)
	{
		Load();
	}
	Until(TEXT("everything is loaded, now to the fruit cooperative"), 5, [this] { FHoamatTaskView View; return FindJob(View) && View.Marker == TEXT("goal"); });
#if WITH_HOAMAT_UI
	if (FApp::CanEverRender())
	{
		// now the target is far away
		Do([this] { UHoamatUiSubsystem::Get(this)->Open(EHoamatScreen::Map); });
		Wait(1.5f);
		Picture(TEXT("2_map_goal"));
		Do([this] { UHoamatUiSubsystem::Get(this)->CloseAll(); });
		Wait(0.5f);
	}
#endif
}

/** Drives along the road with W held, for so long, or until it is so many metres from its start */
void UHoamatJobTest::Steer(float Seconds, float Metres)
{
	// a driver keeps to the road
	Do([this] { Origin = Pawn() ? Pawn()->GetActorLocation() : FVector::ZeroVector; });
	Until(TEXT("finds the road and steers along it"), Seconds + 16, [this, Seconds, Metres, Down = MakeShared<FName>(), OnRoad = MakeShared<int32>(0), All = MakeShared<int32>(0)]
	{
		const AHoamatVehicle* Now = Car();
		const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
		const auto IsRoad = [&](const FVector2D& At)
		{
			FVector Ground;
			FString On;
			return Hub->FindGround(At, Ground, Now, &On) && (On.StartsWith(TEXT("SM_Road")) || On.StartsWith(TEXT("SM_Bridge")));
		};
		const bool bOver = StepTime >= Seconds || (Metres > 0 && Now && FVector::Dist2D(Now->GetActorLocation(), Origin) > Metres * 100);
		FName Wanted;
		if (Now && !bOver)
		{
			const FVector2D At(Now->GetActorLocation());
			// once he is on it he should stay there
			*OnRoad += IsRoad(At) ? 1 : 0;
			*All += *OnRoad > 0 ? 1 : 0;
			bool bAhead = false;
			for (const int32 Angle : { 0, 8, -8, 16, -16, 28, -28, 42, -42, 60, -60, 80, -80 })
			{
				const FVector2D Way(FRotator(0, Now->GetActorRotation().Yaw + Angle, 0).Vector());
				const FVector2D Side(-Way.Y, Way.X);
				if (IsRoad(At + Way * 900 + Side * 130) && IsRoad(At + Way * 900 - Side * 130))
				{
					Wanted = Angle > 4 ? FName(TEXT("D")) : Angle < -4 ? FName(TEXT("A")) : NAME_None;
					bAhead = true;
					break;
				}
			}
			for (float Away = 2; Away < 60 && !bAhead; Away += 2)
			{
				for (int32 Angle = 0; Angle < 360 && !bAhead; Angle += 15)
				{
					const FVector2D Way(FRotator(0, Angle, 0).Vector());
					if (IsRoad(At + Way * Away * 100))
					{
						bAhead = true;
						const float Turn = FRotator::NormalizeAxis(Angle - Now->GetActorRotation().Yaw);
						Wanted = Turn > 8 ? FName(TEXT("D")) : Turn < -8 ? FName(TEXT("A")) : NAME_None;
					}
				}
			}
		}
		if (Wanted != *Down)
		{
			if (!Down->IsNone())
			{
				Key(*Down, false);
			}
			if (!Wanted.IsNone())
			{
				Key(Wanted, true);
			}
			*Down = Wanted;
		}
		if (!bOver)
		{
			return false;
		}
		const int32 Part = *All ? *OnRoad * 100 / *All : 0;
		Check(Part > 60, FString::Printf(TEXT("since it was on the road for the first time it was there for %d %% of the time"), Part));
		return true;
	});
}

/** The end of the short test: stops, gets out, saves, breaks a lamp, loads, and all is as it was saved */
void UHoamatJobTest::EndShort()
{
	Do([this]
	{
		Key(TEXT("W"), false);
		Key(TEXT("SpaceBar"), true);
		const double Far = Car() ? FVector::Dist2D(Car()->GetActorLocation(), Origin) / 100 : 0;
		Check(Far > 190, FString::Printf(TEXT("it came %.0f m far"), Far));
	});
	Until(TEXT("it stops"), 20, [this] { return Car() && Car()->GetVelocity().Size() < 20; });
	Do([this] { Key(TEXT("SpaceBar"), false); });
	Wait(0.5f);
	Tap(TEXT("F"));
	Until(TEXT("the player gets out"), 15, [this] { return Cast<AHoamatPerson>(Pawn()) != nullptr; });
#if WITH_HOAMAT_SAVE && WITH_HOAMAT_DESTRUCTION
	const auto Save = [this] { return UHoamatSaveSubsystem::Get(this); };
	const auto Break = [this] { return UHoamatDestructionSubsystem::Get(GetGameInstance()->GetWorld()); };
	Wait(1);
	Until(TEXT("it is safe to save"), 30, [Save] { return Save()->IsSafe() && Save()->CanSave(); });
	Do([this, Save]
	{
		Origin = Pawn()->GetActorLocation();
		Stood = Tractor() ? Tractor()->GetActorTransform() : FTransform::Identity;
		Slot = Save()->SaveNew(TEXT("short"));
	});
	Wait(0.5f);
	Do([Save] { Save()->Flush(); });
	Wait(0.5f);
	Do([this, Save, Break]
	{
		FHoamatSlotInfo Info;
		Check(Save()->FindSlot(Slot, Info), TEXT("the game is saved"));
		// the nearest lamp of the map that stands
		const FBreakCore& Core = Break()->GetCore();
		const FVector Here = Pawn()->GetActorLocation() / 100;
		int32 Lamp = INDEX_NONE;
		for (int32 i = 0; i < Core.NumSlots(); ++i)
		{
			if (Core.IsLive(i) && Core.KindOf(i).bLamp && Core.Get(i).Stage == 0 && (Lamp == INDEX_NONE || FVector::DistSquared(Core.Get(i).At, Here) < FVector::DistSquared(Core.Get(Lamp).At, Here)))
			{
				Lamp = i;
			}
		}
		if (Lamp == INDEX_NONE)
		{
			Check(false, TEXT("there is no lamp on the loaded map"));
			return;
		}
		LampId = Core.Get(Lamp).Id;
		const FVector Foot = Core.Get(Lamp).At * 100;
		Break()->HitAt(Foot + FVector(0, 0, 60), FVector(1, 0, 0), 500, 60, Pawn());
		Note(FString::Printf(TEXT("     hits %s, %.0f m away"), *Core.KindOf(Lamp).Id.ToString(), FVector::Dist(Core.Get(Lamp).At, Here)));
	});
	Wait(1);
	const auto Stage = [this, Break]
	{
		const int32 Thing = Break()->GetCore().FindById(LampId);
		return Thing == INDEX_NONE ? -1 : int32(Break()->GetCore().Get(Thing).Stage);
	};
	// away from there, so that loading has to bring him back
	Do([this] { Key(TEXT("W"), true); });
	Wait(3);
	Do([this] { Key(TEXT("W"), false); });
	Wait(0.5f);
	Do([this, Save, Stage]
	{
		const double Off = FVector::Dist2D(Pawn()->GetActorLocation(), Origin) / 100;
		Check(Off > 3, FString::Printf(TEXT("the player walks away, %.1f m"), Off));
		Check(Stage() == 2, FString::Printf(TEXT("the lamp is broken: stage %d"), Stage()));
		Save()->LoadSlot(Slot);
	});
	Wait(0.5f);
	Until(TEXT("the game is loaded"), 60, [this, Save] { return !Save()->IsLoading() && Pawn(); });
	Wait(2);
	Do([this, Stage]
	{
		Check(Stage() == 0, FString::Printf(TEXT("the lamp stands again: stage %d"), Stage()));
		const double Off = Pawn() ? FVector::Dist2D(Pawn()->GetActorLocation(), Origin) / 100 : -1;
		Check(Cast<AHoamatPerson>(Pawn()) && Off < 3, FString::Printf(TEXT("the player is on foot where he saved, %.1f m away"), Off));
		const double CarOff = Tractor() ? FVector::Dist2D(Tractor()->GetActorLocation(), Stood.GetLocation()) / 100 : -1;
		Check(Tractor() && CarOff < 3, FString::Printf(TEXT("the lent tractor is there, %.1f m away from where it was"), CarOff));
		FHoamatTaskView View;
		Check(FindJob(View), TEXT("the job goes on"));
		Alive(TEXT("after loading"));
	});
#else
	Do([this] { Check(false, TEXT("needs HoamatSave and HoamatDestruction")); });
#endif
}

/** Traffic, people and animals have to be there, so that a test without them is not green */
void UHoamatJobTest::Alive(const TCHAR* When)
{
	UWorld* World = GetGameInstance()->GetWorld();
	int32 Cars = 0, Animals = 0, Awake = 0;
#if WITH_HOAMAT_TRAFFIC
	if (const UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World); Traffic && Pawn())
	{
		TArray<FHoamatTrafficVehicle> Near;
		Traffic->GetVehicles(Pawn()->GetActorLocation(), 100000, Near);
		Cars = Near.Num();
	}
#endif
#if WITH_HOAMAT_ANIMALS
	const UHoamatAnimalsSubsystem* Fauna = UHoamatAnimalsSubsystem::Get(World);
	Animals = Fauna ? Fauna->GetCore().Count() : 0;
#endif
#if WITH_HOAMAT_PEOPLE
	const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(World);
	for (int32 i = 0; People && People->GetData() && i < People->GetData()->Persons.Num(); ++i)
	{
		Awake += People->CanMeet(People->GetData()->Persons[i].Id) ? 1 : 0;
	}
#endif
	Check(Cars > 0 && Animals > 0 && Awake > 0, FString::Printf(TEXT("%s: %d vehicles of the traffic, %d animals, %d persons who can be met"), When, Cars, Animals, Awake));
}

void UHoamatJobTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatJobTest="), ReportFile);
	bShort = FParse::Param(FCommandLine::Get(), TEXT("HoamatShort"));
#if WITH_HOAMAT_SAVE
	if (bShort)
	{
		// the saves of the player are not touched
		Collection.InitializeDependency<UHoamatSaveSubsystem>();
		const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::GetPath(ReportFile) / TEXT("saves"));
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
		GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->UseForTest(Folder, FHoamatSaveFormat());
	}
#endif
	StepStart = FPlatformTime::Seconds();

	Until(TEXT("the player has a body and the jobs are there"), 180, [this] { return Pawn() && Tasks() && Tasks()->IsReady() && UHoamatTogetherSubsystem::Get(this); });
	Wait(5);
	Do([this]
	{
		// an autumn morning
		UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
		const FDateTime Now = Hub->Now();
		FDateTime To(Now.GetYear(), 10, 5, 10, 0, 0);
		To = To < Now ? FDateTime(Now.GetYear() + 1, 10, 5, 10, 0, 0) : To;
		Hub->SkipMinutes(FMath::RoundToInt32((To - Now).GetTotalMinutes()));
		if (Car())
		{
			Key(TEXT("F"), true);
		}
	});
	Wait(0.1f);
	Do([this] { Key(TEXT("F"), false); });
	Until(TEXT("the player is on foot"), 15, [this] { return Cast<AHoamatPerson>(Pawn()) != nullptr; });
	Wait(1.5f);
	if (FParse::Param(FCommandLine::Get(), TEXT("HoamatLending")))
	{
		Until(TEXT("all jobs were looked at"), 900, [this] { return LendNext(); });
		return;
	}
	Do([this] { Money = Tasks()->GetMoney(); });
#if WITH_HOAMAT_PEOPLE
	Talk();
#else
	Do([this]
	{
		// a talk with the giver does this as soon as HoamatPeople is there
		Check(Tasks()->StartJob(Job), FString::Printf(TEXT("the job begins at %s %s"), *UHoamatTogetherSubsystem::Get(this)->Now().ToString(), *Tasks()->WhyNot(Job).ToString()));
	});
#endif
	Wait(1);
	Do([this] { Check(Tractor() != nullptr, TEXT("the tractor is lent")); });
	Do([this]
	{
		if (const AHoamatVehicle* Now = Tractor())
		{
			Lent = Now->GetActorTransform();
			const FTransform Middle(Lent.Rotator(), Lent.GetLocation() - FVector(0, 0, Now->Data->BoxCentre.Z));
			Check(!TogetherIsOnLane(*GetGameInstance()->GetWorld(), *Now->Data, Middle), FString::Printf(TEXT("it is not in the way of the traffic, at %s"), *Lent.GetLocation().ToCompactString()));
		}
	});
	if (bShort)
	{
		Do([this] { Alive(TEXT("at the start")); });
	}
	else
	{
		LoadAll();
	}
	Do([this] { bPlaced = false; });
	Until(TEXT("stands beside the tractor"), 60, [this] { return Tractor() && Put(FVector2D(Tractor()->GetActorLocation()), 230); });
	Wait(1);
	Do([this] { Stood = Tractor() ? Tractor()->GetActorTransform() : FTransform::Identity; });
	Wait(2);
	// across a wall it rocks, and then one cannot get in
	Do([this]
	{
		const FTransform Now = Tractor() ? Tractor()->GetActorTransform() : FTransform::Identity;
		const FRotator Lies = Now.Rotator();
		const double Turned = FMath::RadiansToDegrees(Now.GetRotation().AngularDistance(Stood.GetRotation()));
		const double Moved = FVector::Dist(Now.GetLocation(), Stood.GetLocation());
		const double Since = FVector::Dist2D(Now.GetLocation(), Lent.GetLocation());
		Check(Tractor() && Since < 20, FString::Printf(TEXT("nobody has moved it since it was lent, %.0f cm"), Since));
		Check(Tractor() && Turned < 0.2 && Moved < 1, FString::Printf(TEXT("the lent tractor stands still: pitch %.1f, roll %.1f degrees, in 2 s turned %.2f degrees and moved %.1f cm"), Lies.Pitch, Lies.Roll, Turned, Moved));
	});
	Wait(1);
	Do([this] { if (Tractor()) { Look(Tractor()->GetActorLocation()); } });
	Wait(0.7f);
	Picture(TEXT("3_tractor"));
	Tap(TEXT("F"));
	Until(TEXT("sits in the lent tractor"), 15, [this] { return Car() && Car() == Tractor(); });
	Wait(1);
	Do([this]
	{
		// what could hold it: things that touch it, and the first thing ahead
		if (AHoamatVehicle* Now = Car())
		{
			const FTransform At = Now->GetActorTransform();
			const FVector Half = Now->Data->BoxSize / 2;
			FCollisionQueryParams Others(NAME_None, false, Now);
			Others.AddIgnoredActors(TArray<AActor*>{ Now });
			TArray<FOverlapResult> Near;
			GetGameInstance()->GetWorld()->OverlapMultiByObjectType(Near, At.GetLocation(), At.GetRotation(), FCollisionObjectQueryParams::AllObjects, FCollisionShape::MakeBox(Half + FVector(5)), Others);
			for (const FOverlapResult& One : Near)
			{
				Note(FString::Printf(TEXT("     touches %s %s"), *GetNameSafe(One.GetActor()), *GetNameSafe(One.GetComponent())));
			}
			FHitResult Hit;
			const FVector To = At.GetLocation() + At.GetUnitAxis(EAxis::X) * 3000;
			const bool bHit = GetGameInstance()->GetWorld()->SweepSingleByObjectType(Hit, At.GetLocation() + FVector(0, 0, 30), To + FVector(0, 0, 30), At.GetRotation(), FCollisionObjectQueryParams::AllObjects, FCollisionShape::MakeBox(FVector(10, Half.Y, 40)), Others);
			Note(bHit ? FString::Printf(TEXT("     ahead %.1f m: %s %s"), Hit.Distance / 100, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent())) : FString(TEXT("     nothing ahead for 30 m")));
		}
	});
	Do([this] { Key(TEXT("W"), true); });
	Steer(bShort ? 60 : 14, bShort ? 200 : 0);
	for (int32 i = 0; i < 2; ++i)
	{
		Wait(0.5f);
		Do([this]
		{
			if (const AHoamatVehicle* Now = Car())
			{
				const FHoamatVehicleTelemetry& Is = Now->GetTelemetry();
				Note(FString::Printf(TEXT("     at %s: %.0f km/h, throttle %.2f, brake %.2f, handbrake %d, gear %d, %.0f rpm, %d wheels on the ground"), *Now->GetActorLocation().ToCompactString(),
					Now->GetVelocity().Size() * 0.036, Is.Throttle, Is.Brake, Is.bHandbrake, Is.Gear, Is.RPM, Now->GetWheelsOnGround()));
			}
		});
	}
	Do([this] { Check(Car() && Car()->GetVelocity().Size() > 100, FString::Printf(TEXT("it drives, %.0f km/h"), Car() ? Car()->GetVelocity().Size() * 0.036 : 0.)); });
	Picture(TEXT("4_drives"));
	if (bShort)
	{
		EndShort();
		return;
	}
	Do([this]
	{
		Key(TEXT("W"), false);
		FHoamatTaskView View;
		bPlaced = false;
		Goal = FindJob(View) && View.Locations.Num() > 0 ? View.Locations[0] : FVector2D::ZeroVector;
	});
	// first there, so that the ground is loaded and the crates have their place; then where a driver would stop
	Until(TEXT("the tractor is at the fruit cooperative"), 90, [this] { return Put(Goal, 1200); });
	Wait(1);
	Do([this]
	{
		FHoamatTaskView View;
		Goal = FindJob(View) && View.Locations.Num() > 0 ? View.Locations[0] : Goal;
		UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
		FVector2D Best = Goal + FVector2D(700, 0);
		double Least = UE_BIG_NUMBER;
		for (int32 Angle = 0; Angle < 360; Angle += 30)
		{
			const FVector2D Stop = Goal + FVector2D(FRotator(0, Angle, 0).Vector()) * 700;
			FVector Middle, Edge;
			double Uneven = Hub->FindGround(Stop, Middle, Pawn()) ? 0 : UE_BIG_NUMBER;
			for (int32 Side = 0; Side < 360; Side += 45)
			{
				Uneven = Hub->FindGround(Stop + FVector2D(FRotator(0, Side, 0).Vector()) * 250, Edge, Pawn()) ? FMath::Max(Uneven, FMath::Abs(Edge.Z - Middle.Z)) : UE_BIG_NUMBER;
			}
			if (Uneven < Least)
			{
				Least = Uneven;
				Best = Stop;
			}
		}
		Note(FString::Printf(TEXT("     stops at %s, 7 m from the crates at %s, uneven %.0f cm"), *Best.ToString(), *Goal.ToString(), Least));
		Goal = Best;
		bPlaced = false;
	});
	Until(TEXT("the tractor stops beside the road, 7 m from the place"), 30, [this] { return Put(Goal, 0); });
	// a wall of a house between them: then nothing is unloaded
	Do([this]
	{
		Key(TEXT("SpaceBar"), true);
		FHoamatTaskView View;
		const FVector2D Crates = FindJob(View) && View.Locations.Num() > 0 ? View.Locations[0] : Goal;
		const FVector From = Pawn()->GetActorLocation();
		const FVector2D Way = Crates - FVector2D(From);
		UStaticMesh* Cube = DuplicateObject<UStaticMesh>(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")), GetTransientPackage(), TEXT("SM_World_b_Test"));
		AStaticMeshActor* New = GetGameInstance()->GetWorld()->SpawnActor<AStaticMeshActor>(FVector(FVector2D(From) + Way * 0.72, From.Z + 100), FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)), 0));
		New->SetMobility(EComponentMobility::Movable);
		New->GetStaticMeshComponent()->SetStaticMesh(Cube);
		New->GetStaticMeshComponent()->SetCollisionObjectType(ECC_WorldStatic);
		New->SetActorScale3D(FVector(0.1, 8, 6));
		Wall = New;
	});
	Wait(6);
	Do([this]
	{
		FHoamatTaskView View;
		const bool bStill = FindJob(View);
		Check(bStill, FString::Printf(TEXT("behind the wall of a house nothing is unloaded, %.1f m away"), View.Locations.Num() > 0 ? FVector2D::Distance(View.Locations[0], FVector2D(Pawn()->GetActorLocation())) / 100 : -1.));
		if (Wall.IsValid())
		{
			Wall->Destroy();
		}
	});
	Picture(TEXT("5_there"));
	Until(TEXT("the crates are unloaded by standing there, and the job is done"), 20, [this] { FHoamatTaskView View; return !FindJob(View); });
	Do([this]
	{
		Key(TEXT("SpaceBar"), false);
		Check(Tasks()->GetMoney() > Money, FString::Printf(TEXT("it is paid, %.2f euro"), (Tasks()->GetMoney() - Money) / 100.));
	});
#if WITH_HOAMAT_UI
	Wait(0.3f);
	Do([this]
	{
		UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(this);
		const FHoamatUiTask* Row = Ui ? Ui->GetFinishedTasks().FindByPredicate([](const FHoamatUiTask& One) { return One.Id == Job; }) : nullptr;
		Check(Row && !Row->Title.IsEmpty() && !Row->bFailed && Row->When > FDateTime(2000, 1, 2),
			FString::Printf(TEXT("the notebook has it among the finished ones: %s, %s"), Row ? *Row->Title.ToString() : TEXT("-"), Row ? *Row->When.ToString() : TEXT("-")));
		Check(Ui && !Ui->GetTargets().ContainsByPredicate([](const FHoamatUiTarget& One) { return One.Id == Job; }), TEXT("its place is gone from the maps"));
	});
#endif
	Picture(TEXT("6_paid"));
}

#else

bool UHoamatJobTest::FindJob(FHoamatTaskView&) const { return false; }
bool UHoamatJobTest::Put(const FVector2D&, float) { return false; }
void UHoamatJobTest::Look(const FVector&) const {}
void UHoamatJobTest::Load() {}
void UHoamatJobTest::Talk() {}
bool UHoamatJobTest::LendNext() { return true; }

void UHoamatJobTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatJobTest="), ReportFile);
	Do([this] { Check(false, TEXT("needs HoamatTasks and HoamatPlayer")); });
}

#endif
