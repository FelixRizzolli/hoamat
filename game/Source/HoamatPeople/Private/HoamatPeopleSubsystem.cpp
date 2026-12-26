#include "HoamatPeopleSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatPeopleLook.h"
#include "HoamatPeopleSettings.h"
#include "HoamatPeopleStandIns.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
	/** Added to half the angle of the camera: a person at the edge of the picture counts as seen */
	constexpr float ViewMargin = 8;

	/** Milliseconds per frame, see FPeopleSim::FrameLimit */
	constexpr float FrameLimit = 3;

	bool ShowsStandIns()
	{
#if !UE_BUILD_SHIPPING
		// the pictures of tools/test-people.ps1 need them
		if (FString(FCommandLine::Get()).Contains(TEXT("-PeopleLook")))
		{
			return true;
		}
#endif
		return GetDefault<UHoamatPeopleSettings>()->bShowStandIns;
	}
}

UHoamatPeopleSubsystem::UHoamatPeopleSubsystem() = default;
UHoamatPeopleSubsystem::~UHoamatPeopleSubsystem() = default;

UHoamatPeopleSubsystem* UHoamatPeopleSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UHoamatPeopleSubsystem>() : nullptr;
}

bool UHoamatPeopleSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatPeopleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatPeopleSubsystem, STATGROUP_Tickables);
}

void UHoamatPeopleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FString Folder;
#if !UE_BUILD_SHIPPING
	FParse::Value(FCommandLine::Get(), TEXT("PeopleData="), Folder);
#endif
	StartPeople(Folder);
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("PeopleLook")) || FString(FCommandLine::Get()).Contains(TEXT("-PeopleLook=")))
	{
		InWorld.SpawnActor<AHoamatPeopleLook>();
	}
#endif
}

void UHoamatPeopleSubsystem::Deinitialize()
{
	Sim.Reset();
	Super::Deinitialize();
}

bool UHoamatPeopleSubsystem::StartPeople(const FString& Folder)
{
	const UHoamatPeopleSettings* Settings = GetDefault<UHoamatPeopleSettings>();
	const FString From = Folder.IsEmpty() ? FPaths::ProjectContentDir() / Settings->DataFolder : Folder;
	Sim.Reset();
	if (Figures)
	{
		Figures->Destroy();
		Figures = nullptr;
	}
	TUniquePtr<FPeopleData> New = MakeUnique<FPeopleData>();
	TArray<FString> Problems;
	if (!FPaths::DirectoryExists(From) || !New->Load(From, Problems))
	{
		UE_LOG(LogHoamatPeople, Log, TEXT("No persons in %s"), *From);
		return false;
	}
	Data = MoveTemp(New);

	StandInWorld = MakeUnique<FStandInPeopleWorld>();
	StandInWorld->Seed = Settings->Seed;
	StandInWorld->Time = (Settings->StartTime - PeopleCalendar::DateOf(0)).GetTotalMinutes();
	StandInWorld->Speed = Settings->StandInClockSpeed;
	StandInWorld->GroundIn = GetWorld();
	StandInMovement = MakeUnique<FStandInPeopleMovement>();
	StandInMovement->World = StandInWorld.Get();
	StandInBodies = MakeUnique<FStandInPeopleBodies>();
	FActorSpawnParameters Always;
	Always.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Always.ObjectFlags |= RF_Transient;
	Figures = GetWorld()->SpawnActor<AHoamatStandInPeople>(Always);
	StandInBodies->Actor = Figures;
	if (!Bodies)
	{
		Figures->Load();
	}

	Sim = MakeUnique<FPeopleSim>();
	Sim->Init(*Data, *Settings, PeopleWorld ? *PeopleWorld : *StandInWorld, Movement ? *Movement : *StandInMovement,
		Bodies ? *Bodies : *StandInBodies, Settings->Seed);

	Sim->FrameLimit = FrameLimit;
	Sim->IsBlocked = [this](const FVector& From, const FVector& To)
	{
		FCollisionQueryParams Query(NAME_None, false);
		if (Figures)
		{
			Query.AddIgnoredActor(Figures);
		}
		return GetWorld()->LineTraceTestByObjectType(From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Query);
	};
	Sim->ConnectOffers(Offers);
	Sim->bOnlyAwaited = !Bodies && !ShowsStandIns();

	auto Name = [this](int32 Person) { return Data->Persons[Person].Id; };
	Sim->OnSaid.AddWeakLambda(this, [this, Name](const FPeopleLine& Line) { OnRemark.Broadcast(Name(Line.Person), GetPersonName(Name(Line.Person)), Line.Text); });
	Sim->OnTalk.AddWeakLambda(this, [this](const FPeopleTalk&) { OnTalkChanged.Broadcast(); });
	Sim->OnCrimeSeen.AddWeakLambda(this, [this](const FHoamatCrimeSeen& Seen) { OnCrimeSeen.Broadcast(Seen); });
	Sim->OnReaction.AddWeakLambda(this, [this, Name](int32 Person, EHoamatReaction Kind) { OnPersonReacted.Broadcast(Name(Person), Kind); });
	Sim->OnEvent.AddWeakLambda(this, [this, Name](int32 Person, FName Event, const FString& Value) { OnPersonEvent.Broadcast(Name(Person), Event, Value); });
	Sim->Mind.OnHookChanged.AddWeakLambda(this, [this](FName Hook, FName Old, FName New) { OnHookChanged.Broadcast(Hook, Old, New); });
	Sim->Mind.OnDeed.AddWeakLambda(this, [this](const FHoamatDeed& Deed)
	{
		// a copy: listeners may report the next one
		const FHoamatDeed Copy = Deed;
		DeedDone.Broadcast(Copy);
		OnDeed.Broadcast(Copy);
	});
	return true;
}

void UHoamatPeopleSubsystem::Reconnect()
{
	if (Sim)
	{
		Sim->bOnlyAwaited = !Bodies && !ShowsStandIns();
		Sim->Connect(PeopleWorld ? *PeopleWorld : *StandInWorld, Movement ? *Movement : *StandInMovement, Bodies ? *Bodies : *StandInBodies);
	}
}

void UHoamatPeopleSubsystem::ConnectWorld(IPeopleWorld* InWorld)
{
	PeopleWorld = InWorld;
	if (StandInMovement)
	{
		StandInMovement->World = InWorld ? InWorld : StandInWorld.Get();
	}
	Reconnect();
}

void UHoamatPeopleSubsystem::ConnectMovement(IPeopleMovement* InMovement)
{
	Movement = InMovement;
	Reconnect();
}

void UHoamatPeopleSubsystem::ConnectBodies(IPeopleBodies* InBodies)
{
	Bodies = InBodies;
	Reconnect();
}

IPeopleBodies* UHoamatPeopleSubsystem::GetStandInBodies() const
{
	return StandInBodies.Get();
}

void UHoamatPeopleSubsystem::ConnectOffers(IPeopleOffers* InOffers)
{
	Offers = InOffers;
	if (Sim) { Sim->ConnectOffers(InOffers); }
}

FPeopleView UHoamatPeopleSubsystem::MakeView() const
{
	if (TestView)
	{
		return *TestView;
	}
	FPeopleView View;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return View;
	}
	FRotator Direction;
	Player->GetPlayerViewPoint(View.Eye, Direction);
	View.Direction = Direction.Vector();
	const float Half = (Player->PlayerCameraManager ? Player->PlayerCameraManager->GetFOVAngle() : 90) / 2 + ViewMargin;
	View.Cosine = FMath::Cos(FMath::DegreesToRadians(FMath::Min(Half, 180.f)));
	View.Player = View.Eye;
	if (const APawn* Pawn = Player->GetPawn())
	{
		// the feet, for a character as well as for a vehicle
		View.Player = Pawn->GetActorLocation() - FVector(0, 0, Pawn->GetSimpleCollisionHalfHeight());
		View.Velocity = Pawn->GetVelocity();
		View.bInVehicle = PlayerInVehicle.Get(!Pawn->IsA<ACharacter>());
	}
	return View;
}

void UHoamatPeopleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (Sim)
	{
		if (!PeopleWorld)
		{
			StandInWorld->Time += DeltaTime * StandInWorld->Speed / 60;
		}
		if (Figures)
		{
			const IPeopleWorld& Any = PeopleWorld ? *PeopleWorld : *StandInWorld;
			Figures->Temperature = Any.WeatherAt(int32(Any.Now())).Temperature;
		}
		Sim->Tick(DeltaTime, MakeView());
		if (Sim->Stats.Milliseconds > 5)
		{
			UE_LOG(LogHoamatPeople, Display, TEXT("Long step: %.1f ms, bodies %.1f ms of it, %d appeared so far%s"), Sim->Stats.Milliseconds, Sim->Stats.BodiesMilliseconds,
				Sim->Stats.Appeared, Sim->IsStarting() ? TEXT(", still planning") : TEXT(""));
		}
	}
}

void UHoamatPeopleSubsystem::ReportHorn(FVector Location, bool bByPlayer)
{
	if (Sim) { Sim->Horn(Location, bByPlayer); }
}

void UHoamatPeopleSubsystem::ReportVehicle(FVector Location, FVector Velocity, bool bByPlayer)
{
	if (Sim) { Sim->Vehicle(Location, Velocity, bByPlayer); }
}

void UHoamatPeopleSubsystem::ReportHit(FName Person, FVector Velocity, bool bByPlayer, bool bByVehicle)
{
	if (Sim) { Sim->Hit(Data->FindPerson(Person), Velocity, bByPlayer, bByVehicle); }
}

void UHoamatPeopleSubsystem::ReportDanger(FVector Location, float RadiusInMetres)
{
	if (Sim) { Sim->Danger(Location, RadiusInMetres * 100); }
}

void UHoamatPeopleSubsystem::ReportCrash(FVector Location, float Strength, bool bByPlayer)
{
	if (Sim) { Sim->Crash(Location, Strength, bByPlayer); }
}

void UHoamatPeopleSubsystem::ReportCrime(const FHoamatCrime& Crime)
{
	if (Sim) { Sim->Crime(Crime); }
}

IHoamatDeeds* IHoamatDeeds::Get(const UWorld* World)
{
	UHoamatPeopleSubsystem* People = World ? World->GetSubsystem<UHoamatPeopleSubsystem>() : nullptr;
	return People && People->GetSim() ? People : nullptr;
}

double UHoamatPeopleSubsystem::Clock() const
{
	return PeopleWorld ? PeopleWorld->Now() : StandInWorld ? StandInWorld->Now() : 0;
}

void UHoamatPeopleSubsystem::ReportDeed(FName What, const FVector& Location, FName Person)
{
	if (Sim) { Sim->Deed(What, Location, Data->FindPerson(Person)); }
}

const TArray<FHoamatDeed>& UHoamatPeopleSubsystem::GetDeeds() const
{
	static const TArray<FHoamatDeed> None;
	return Sim ? Sim->Mind.Deeds() : None;
}

const FHoamatDeed* UHoamatPeopleSubsystem::FindDeed(FName What, float WithinDays, bool bOnlySeen) const
{
	return Sim ? Sim->Mind.FindDeed(What, int32(Clock() - WithinDays * PeopleCalendar::MinutesPerDay), bOnlySeen) : nullptr;
}

int32 UHoamatPeopleSubsystem::MinutesSince(const FHoamatDeed& Deed) const
{
	return int32(Clock()) - Deed.Minute;
}

bool UHoamatPeopleSubsystem::CanBeHurt(FName Person) const
{
	return Sim && Sim->CanBeHurt(Data->FindPerson(Person));
}

FName UHoamatPeopleSubsystem::FindTalkPartner(FVector From, FVector Direction) const
{
	const int32 Person = Sim ? Sim->FindPartner(From, Direction) : INDEX_NONE;
	return Person >= 0 ? Data->Persons[Person].Id : FName();
}

bool UHoamatPeopleSubsystem::StartTalk(FName Person)
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	return Index >= 0 && Sim->StartTalk(Index);
}

void UHoamatPeopleSubsystem::ChooseAnswer(int32 Answer)
{
	if (Sim) { Sim->Choose(Answer); }
}

void UHoamatPeopleSubsystem::ContinueTalk()
{
	if (Sim) { Sim->Continue(); }
}

void UHoamatPeopleSubsystem::EndTalk()
{
	if (Sim) { Sim->EndTalk(); }
}

FHoamatTalkView UHoamatPeopleSubsystem::GetTalk() const
{
	FHoamatTalkView Result;
	if (Sim && Sim->Talk().IsOpen())
	{
		const FPeopleTalk& Talk = Sim->Talk();
		Result.Person = Data->Persons[Talk.Person].Id;
		Result.Name = GetPersonName(Result.Person);
		Result.Text = Talk.Line.Text;
		Result.Spoken = Talk.Line.Spoken;
		Result.Language = Talk.Line.Language;
		Result.Voice = Talk.Line.Voice;
		Result.Mood = Talk.Line.Mood;
		for (const FPeopleOption& Option : Talk.Options)
		{
			Result.Answers.Add(Option.Text);
		}
	}
	return Result;
}

bool UHoamatPeopleSubsystem::CanMeet(FName Person) const
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	return Index >= 0 && Sim->CanBeMet(Index);
}

FText UHoamatPeopleSubsystem::GetPersonName(FName Person) const
{
	const int32 Index = Data ? Data->FindPerson(Person) : INDEX_NONE;
	return Index >= 0 ? FText::FromString(Data->Persons[Index].First + TEXT(" ") + Data->Persons[Index].Last) : FText::GetEmpty();
}

FVector UHoamatPeopleSubsystem::GetPersonLocation(FName Person) const
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	return Index >= 0 ? Sim->PositionOf(Index) : FVector::ZeroVector;
}

float UHoamatPeopleSubsystem::GetOpinion(FName Person) const
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	return Index >= 0 ? Sim->Mind.OpinionOf(Index) : 0;
}

float UHoamatPeopleSubsystem::GetTownOpinion(FName Town) const
{
	return Sim ? Sim->Mind.TownOpinion(Data->Towns.IndexOfByKey(Town)) : 0;
}

void UHoamatPeopleSubsystem::ChangeOpinion(FName Person, float Change)
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	if (Index >= 0)
	{
		Sim->Mind.Judge(Index, Change);
	}
}

void UHoamatPeopleSubsystem::ChangeTownOpinion(FName Person, float Change)
{
	const int32 Index = Sim ? Data->FindPerson(Person) : INDEX_NONE;
	if (Index >= 0)
	{
		Sim->Mind.JudgeTown(Data->Persons[Index].Town, Change);
	}
}

bool UHoamatPeopleSubsystem::IsHoliday() const
{
	FPeopleContext Today;
	if (Data)
	{
		Data->SetDay(Today, FMath::FloorToInt32(Clock() / PeopleCalendar::MinutesPerDay));
	}
	return Today.bPublicHoliday;
}

FString UHoamatPeopleSubsystem::GetFlag(FName Flag) const
{
	return Sim ? Sim->Mind.Flags.FindRef(Flag) : FString();
}

void UHoamatPeopleSubsystem::SetFlag(FName Flag, const FString& Value)
{
	if (Sim && Value.IsEmpty())
	{
		Sim->Mind.Flags.Remove(Flag);
	}
	else if (Sim)
	{
		Sim->Mind.Flags.Add(Flag, Value);
	}
}

FName UHoamatPeopleSubsystem::GetHookState(FName Hook) const
{
	return Sim ? Sim->Mind.HookState(Hook) : FName();
}

bool UHoamatPeopleSubsystem::SetHookState(FName Hook, FName State)
{
	return Sim && Sim->Mind.SetHook(Hook, State);
}

FHoamatPeopleState UHoamatPeopleSubsystem::CaptureState() const
{
	FHoamatPeopleState State;
	if (Sim)
	{
		State.Seed = GetDefault<UHoamatPeopleSettings>()->Seed;
		Sim->Mind.Save(State);
	}
	return State;
}

void UHoamatPeopleSubsystem::RestoreState(const FHoamatPeopleState* State)
{
	if (Sim)
	{
		Sim->Mind.Load(State ? *State : FHoamatPeopleState());
		// the clock was set by its own system before or will be right after; both lead to the right places
		Sim->Resync();
	}
}

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommandWithWorld StatsCommand(TEXT("Hoamat.People.Stats"), TEXT("Logs what the people system does"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(World);
			if (const FPeopleSim* Sim = People ? People->GetSim() : nullptr)
			{
				const FPeopleStats& S = Sim->Stats;
				UE_LOG(LogHoamatPeople, Display, TEXT("%d known, %d bodies, %d near, %d appeared, %d held back, %d seen, %d reactions, %d stuck, %.3f ms, longest %.3f ms, longest sight %.3f ms"),
					S.Known, S.Bodies, S.Near, S.Appeared, S.HeldBack, S.SeenPops, S.Reactions, S.Stuck, S.Milliseconds, S.LongestMilliseconds, S.LongestSightMilliseconds);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs WhereCommand(TEXT("Hoamat.People.Where"), TEXT("Logs where a person is: Hoamat.People.Where <id>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(World);
			const int32 Person = People && People->GetSim() && Args.Num() > 0 ? People->GetData()->FindPerson(FName(*Args[0])) : INDEX_NONE;
			if (Person < 0)
			{
				return;
			}
			const FPeopleSim& Sim = *People->GetSim();
			const int32 Place = Sim.PlaceOf(Person), Activity = Sim.ActivityOf(Person);
			UE_LOG(LogHoamatPeople, Display, TEXT("%s: %s, %s, %s, opinion %.0f"), *Args[0],
				Place >= 0 ? *People->GetData()->Places[Place].Id.ToString() : TEXT("on the way"),
				Activity >= 0 ? *People->GetData()->Activities[Activity].Id.ToString() : TEXT("-"),
				*Sim.PositionOf(Person).ToCompactString(), Sim.Mind.OpinionOf(Person));
		}));
}
#endif
