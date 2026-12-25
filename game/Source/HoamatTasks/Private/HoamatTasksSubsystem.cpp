#include "HoamatTasksSubsystem.h"

#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HoamatTasksPlayer.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TaskJson.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatTasks, Log, All);

namespace
{
	constexpr double UnitsPerMetre = 100;
	constexpr float RepairEvery = 2;

	FVector2D Metres(const FVector& In) { return FVector2D(In.X, In.Y) / UnitsPerMetre; }

	/** de, it or en */
	FName LanguageNow()
	{
		const FString Code = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
		return Code == TEXT("de") ? FName(TEXT("de")) : Code == TEXT("it") ? FName(TEXT("it")) : FName(TEXT("en"));
	}

	FName EventName(ETaskNews Kind)
	{
		switch (Kind)
		{
		case ETaskNews::Started: return TEXT("started");
		case ETaskNews::Step: return TEXT("step");
		case ETaskNews::Progress: return TEXT("progress");
		case ETaskNews::Again: return TEXT("again");
		case ETaskNews::SideOpen: return TEXT("side_open");
		case ETaskNews::SideDone: return TEXT("side_done");
		case ETaskNews::Turn: return TEXT("turn");
		case ETaskNews::Done: return TEXT("done");
		case ETaskNews::Failed: return TEXT("failed");
		case ETaskNews::Cancelled: return TEXT("cancelled");
		}
		return NAME_None;
	}

	FName PhaseName(EPolicePhase Phase)
	{
		switch (Phase)
		{
		case EPolicePhase::Calm: return TEXT("Calm");
		case EPolicePhase::Search: return TEXT("Search");
		case EPolicePhase::Chase: return TEXT("Chase");
		case EPolicePhase::Stop: return TEXT("Stop");
		case EPolicePhase::Held: return TEXT("Held");
		}
		return NAME_None;
	}

	/** All JSON files of a folder, in a fixed order */
	int32 ReadFolder(const FString& Folder, FTaskFiles& Out)
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Folder / TEXT("*.json")), true, false);
		Found.Sort();
		for (const FString& File : Found)
		{
			FString Content;
			if (FFileHelper::LoadFileToString(Content, *(Folder / File)))
			{
				Out.Emplace(File, Content);
			}
		}
		return Found.Num();
	}
}

FText IHoamatTasksGame::PersonName(FName Person) const
{
	// walter_telser becomes Walter Telser
	FString Out = Person.ToString();
	bool bFirst = true;
	for (TCHAR& Letter : Out)
	{
		if (Letter == TEXT('_'))
		{
			Letter = TEXT(' ');
			bFirst = true;
		}
		else if (Letter != 0)
		{
			Letter = bFirst ? FChar::ToUpper(Letter) : Letter;
			bFirst = false;
		}
	}
	return FText::FromString(Out);
}

UHoamatTasksSubsystem::UHoamatTasksSubsystem() = default;
UHoamatTasksSubsystem::UHoamatTasksSubsystem(FVTableHelper& Helper) : Super(Helper) {}
UHoamatTasksSubsystem::~UHoamatTasksSubsystem() = default;

UHoamatTasksSubsystem* UHoamatTasksSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* Found = WorldContext ? WorldContext->GetWorld() : nullptr;
	return Found ? Found->GetSubsystem<UHoamatTasksSubsystem>() : nullptr;
}

TStatId UHoamatTasksSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatTasksSubsystem, STATGROUP_Tickables);
}

void UHoamatTasksSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	StartTasks();
}

bool UHoamatTasksSubsystem::StartTasks(const FString& InFolder, const FString& InPeopleFolder)
{
	FString Folder = InFolder;
	FString PeopleFolder = InPeopleFolder;
	if (Folder.IsEmpty() && !FParse::Value(FCommandLine::Get(), TEXT("TasksData="), Folder))
	{
		Folder = FPaths::ProjectContentDir() / TEXT("Hoamat/Tasks");
	}
	if (PeopleFolder.IsEmpty() && !FParse::Value(FCommandLine::Get(), TEXT("PeopleData="), PeopleFolder))
	{
		PeopleFolder = FPaths::ProjectContentDir() / TEXT("Hoamat/People/Data");
	}
	bReady = false;
	// the running tasks point into the old data
	Runner.Load(nullptr);
	Police.Reset();
	Data = FTaskData();
	FTaskFiles Files;
	if (ReadFolder(Folder, Files) == 0 || ReadFolder(PeopleFolder, Files) == 0)
	{
		UE_LOG(LogHoamatTasks, Log, TEXT("No data in %s and %s, there are no tasks"), *Folder, *PeopleFolder);
		return false;
	}
	FString Economy, PoliceRules, RepairRules;
	for (const TPair<FString, FString>& File : Files)
	{
		Economy = File.Key == TEXT("economy.json") ? File.Value : Economy;
		PoliceRules = File.Key == TEXT("police.json") ? File.Value : PoliceRules;
		RepairRules = File.Key == TEXT("repair.json") ? File.Value : RepairRules;
		Data.AddFile(File.Key, File.Value);
	}
	Data.Finish();
	Money.Read(Economy, Data.Problems);
	Police.Read(PoliceRules, Data, Data.Problems);
	Repair.Read(RepairRules, Data, Data.Problems);
	for (const FString& Problem : Data.Problems)
	{
		UE_LOG(LogHoamatTasks, Warning, TEXT("%s"), *Problem);
	}
	StandIn = MakeUnique<FTestTaskWorld>();
	StandIn->Data = &Data;
	StandIn->SkipMinutes(9500 * 1440 + 600);
	Money.OnChanged = [this](FName Why, int32 Change) { OnMoney.Broadcast(Why, Change, Money.Balance()); };
	bReady = Data.Tasks.Num() > 0;
	Reconnect();
	RestoreState(nullptr);
	return bReady;
}

// --- neighbours

void UHoamatTasksSubsystem::Reconnect()
{
	if (!StandIn)
	{
		return;
	}
	const FHoamatTasksState Now = CaptureState();
	// the old neighbours take back what they have given
	Runner.Load(nullptr);
	Police.Reset();
	Runner.Init(Data, World ? *World : *StandIn, People ? *People : *StandIn, Money);
	Police.Init(Units ? *Units : *StandIn, Money);
	RestoreState(&Now);
}

void UHoamatTasksSubsystem::ConnectWorld(ITaskWorld* In)
{
	World = In;
	Reconnect();
}

void UHoamatTasksSubsystem::ConnectPeople(ITaskPeople* In)
{
	People = In;
	Reconnect();
}

void UHoamatTasksSubsystem::ConnectUnits(IPoliceUnits* In)
{
	Units = In;
	Reconnect();
}

void UHoamatTasksSubsystem::MoveStandIn(float Seconds)
{
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr)
	{
		StandIn->Me = Metres(Pawn->GetActorLocation());
		StandIn->MyVelocity = Metres(Pawn->GetVelocity());
#if ENABLE_DRAW_DEBUG
		if (!World)
		{
			for (const FTestTaskWorld::FThing& Thing : StandIn->Things)
			{
				const FVector At(Thing.At * UnitsPerMetre, Pawn->GetActorLocation().Z);
				DrawDebugCylinder(GetWorld(), At - FVector(0, 0, 100), At + FVector(0, 0, 200), 60, 12, FColor::Orange);
			}
		}
#endif
	}
	StandIn->Move(Seconds);
}

// --- every frame

void UHoamatTasksSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bReady || DeltaTime <= 0)
	{
		return;
	}
	MoveStandIn(DeltaTime);
	const ITaskWorld& Around = World ? *World : *StandIn;
	const FTaskMoment Moment = Around.Moment();
	const FVector2D Player = Around.Player();
	const FVector2D Step = Player - LastPlayer;
	// a jump is no speed: loaded, taken to the station
	Velocity = Step.Size() < 100 * DeltaTime ? FMath::Lerp(Velocity, Step / DeltaTime, FMath::Min(1.f, 8 * DeltaTime)) : FVector2D::ZeroVector;
	LastPlayer = Player;

	Money.SetTime(Moment.Minute);
	Runner.Tick(DeltaTime);
	PassTaskNews();

	FPoliceView View;
	View.Player = Player;
	View.Velocity = Velocity;
	View.Vehicle = Around.Vehicle();
	View.Minute = Moment.Minute;
	const int32 Clock = Moment.MinuteOfDay();
	View.bDark = Clock < 390 || Clock > 1200;
	Police.Tick(DeltaTime, View);
	PassPoliceNews();

	UntilRepair -= DeltaTime;
	if (UntilRepair <= 0)
	{
		UntilRepair = RepairEvery;
		Repair.Advance(Moment);
		Police.SetReputation(Repair.KnownAt(Player));
		PassRepairNews();
	}
}

FText UHoamatTasksSubsystem::Words(const FString& In) const
{
	FString Out = In;
	const FString Mark = TEXT("{person:");
	for (int32 At = Out.Find(Mark); At >= 0; At = Out.Find(Mark))
	{
		const int32 End = Out.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		if (End < 0)
		{
			break;
		}
		const FName Person(*Out.Mid(At + Mark.Len(), End - At - Mark.Len()));
		Out = Out.Left(At) + Neighbour().PersonName(Person).ToString() + Out.Mid(End + 1);
	}
	return FText::FromString(Out);
}

void UHoamatTasksSubsystem::PassTaskNews()
{
	const TArray<FTaskNews> All = MoveTemp(Runner.News);
	Runner.News.Reset();
	const FName Language = LanguageNow();
	for (const FTaskNews& One : All)
	{
		const FTaskDef* Def = Data.Find(One.Task);
		FString Saying;
		if (One.Kind == ETaskNews::Failed || One.Kind == ETaskNews::Again)
		{
			const bool bOwn = One.Kind == ETaskNews::Failed && Def && !Def->Failed.IsEmpty() && (One.Reason == TEXT("time") || One.Reason == TEXT("damage"));
			const FTaskText* Reason = bOwn ? &Def->Failed : Data.Word(FName(*(TEXT("fail_") + One.Reason.ToString())));
			Saying = Reason ? Reason->In(Language) : FString();
		}
		else if (One.Kind == ETaskNews::Done && Def)
		{
			Saying = (One.Path == TEXT("mischief") && !Def->DoneMischief.IsEmpty() ? Def->DoneMischief : Def->Done).In(Language);
		}
		OnTask.Broadcast(One.Task, EventName(One.Kind), Words(Saying), One.Cents);
	}
}

void UHoamatTasksSubsystem::PassPoliceNews()
{
	const TArray<FPoliceNews> All = MoveTemp(Police.News);
	Police.News.Reset();
	for (const FPoliceNews& One : All)
	{
		const FTaskPlace* Place = Data.Place(One.Place);
		const FVector2D At = Place ? Place->At : One.At;
		switch (One.Kind)
		{
		case EPoliceNews::Step:
			OnAttention.Broadcast(One.Step, One.OldStep);
			break;
		case EPoliceNews::Phase:
			if (One.Phase == EPolicePhase::Held)
			{
				Neighbour().HoldPlayer(true);
			}
			break;
		case EPoliceNews::Scene:
		{
			// the first line of the fine names an amount in words, it only fits to that amount
			const uint32 Pick = One.Scene == TEXT("fine") ? (One.Cents == 14000 ? 0u : 1u) : uint32(ScenesPlayed++);
			const int32 Times = One.Scene.ToString().StartsWith(TEXT("hospital")) ? Police.HospitalVisits() : Police.Arrests();
			const FTaskText* Line = Data.Line(One.Scene, One.Step, Times, Pick);
			if (One.Scene == TEXT("arrest") || One.Scene == TEXT("ambulance"))
			{
				Runner.Interrupted(One.Scene == TEXT("arrest") ? TEXT("arrest") : TEXT("hospital"));
			}
			OnScene.Broadcast(One.Scene, Line ? FText::FromString(Line->In(LanguageNow())) : FText(), One.Seconds, One.Cents);
			break;
		}
		case EPoliceNews::Move:
			StandIn->Me = At;
			Neighbour().MovePlayer(At);
			break;
		case EPoliceNews::Skip:
			StandIn->SkipMinutes(One.Minutes);
			Neighbour().SkipMinutes(One.Minutes);
			break;
		case EPoliceNews::Confiscate:
			Neighbour().TakeForbiddenThings();
			break;
		case EPoliceNews::Towed:
			Neighbour().TowVehicle(One.Scene, At);
			break;
		case EPoliceNews::Released:
			Neighbour().HoldPlayer(false);
			break;
		case EPoliceNews::Deed:
			Neighbour().ReportDeed(One.Scene, One.At);
			break;
		case EPoliceNews::FireOut:
			Neighbour().FireIsOut(One.Id);
			break;
		case EPoliceNews::PickedUp:
			Neighbour().WasPickedUp(One.Id);
			break;
		}
	}
	PassTaskNews();
}

void UHoamatTasksSubsystem::PassRepairNews()
{
	const TArray<FRepairNews> All = MoveTemp(Repair.News);
	Repair.News.Reset();
	for (const FRepairNews& One : All)
	{
		if (One.Things.Num() > 0)
		{
			Neighbour().RepairThings(One.Things);
		}
		if (One.bComplaint)
		{
			TellDeed(One.Site);
		}
		OnRepair.Broadcast(One.Site, int32(One.Stage));
	}
}

void UHoamatTasksSubsystem::TellDeed(int32 Site)
{
	const FRepairSite* One = Repair.Find(Site);
	const FRepairKind* Rule = One ? Repair.Kind(One->Kind) : nullptr;
	if (Rule && !Rule->Deed.IsNone())
	{
		Neighbour().ReportDeed(Rule->Deed, One->At);
	}
}

// --- tasks

TArray<FHoamatTaskView> UHoamatTasksSubsystem::GetTasks() const
{
	TArray<FHoamatTaskView> Out;
	if (!bReady)
	{
		return Out;
	}
	for (const FTaskShown& One : Runner.Show(LanguageNow()))
	{
		FHoamatTaskView& View = Out.AddDefaulted_GetRef();
		View.Id = One.Id;
		View.bStory = One.bStory;
		View.bTracked = One.bTracked;
		View.Title = FText::FromString(One.Title);
		View.Step = Words(One.Step);
		View.Side = Words(One.Side);
		View.Done = One.Done;
		View.Needed = One.Needed;
		View.SecondsLeft = One.SecondsLeft;
		View.Damage = One.MaxDamage > 0 ? 100 * One.Damage / One.MaxDamage : -1;
		View.Marker = One.Marker;
		for (const FVector2D& At : One.Markers)
		{
			View.Locations.Add(At * UnitsPerMetre);
		}
	}
	return Out;
}

TArray<FHoamatTaskOffer> UHoamatTasksSubsystem::GetOffers(FName Person) const
{
	TArray<FHoamatTaskOffer> Out;
	if (!bReady)
	{
		return Out;
	}
	const FName Language = LanguageNow();
	for (const FName& Id : Runner.Offers(Person))
	{
		const FTaskDef* Def = Data.Find(Id);
		FHoamatTaskOffer& One = Out.AddDefaulted_GetRef();
		One.Id = Id;
		One.Giver = Runner.GiverOf(Id);
		One.Title = FText::FromString(Def->Title.In(Language));
		One.Pitch = FText::FromString(Def->Offer.In(Language));
		One.Cents = FMath::RoundToInt32(Def->Reward.Euro * 100);
	}
	return Out;
}

bool UHoamatTasksSubsystem::StartJob(FName Id)
{
	const bool bStarted = bReady && Runner.Start(Id);
	if (bStarted)
	{
		PassTaskNews();
	}
	return bStarted;
}

FText UHoamatTasksSubsystem::WhyNot(FName Id) const
{
	const TCHAR* Key = bReady ? Runner.WhyNot(Id) : nullptr;
	const FTaskText* Word = Key ? Data.Word(Key) : nullptr;
	return Word ? FText::FromString(Word->In(LanguageNow())) : FText();
}

void UHoamatTasksSubsystem::ReportEvent(FName Event, FName About, FVector Location, FName Person, bool bByPlayer)
{
	if (bReady)
	{
		Runner.Happened(Event, About, FVector2D(Location) / 100, Person, bByPlayer);
		// it may have cancelled a job
		PassTaskNews();
	}
}

void UHoamatTasksSubsystem::CancelTask(FName Id)
{
	Runner.Cancel(Id);
	PassTaskNews();
}

void UHoamatTasksSubsystem::TrackTask(FName Id) { Runner.Track(Id); }
void UHoamatTasksSubsystem::UseThing(int32 Handle) { Runner.Use(Handle); }
void UHoamatTasksSubsystem::Talked(FName Person) { Runner.Talked(Person); }
void UHoamatTasksSubsystem::ReportImpact(float KilometresPerHour) { Runner.Bump(KilometresPerHour); }
void UHoamatTasksSubsystem::ReportVehicleLost(FName Vehicle) { Runner.VehicleLost(Vehicle); }

// --- police, fire, hospital

bool UHoamatTasksSubsystem::ReportOffence(FName Offence, FVector Location, float Severity, float Certainty, bool bCalled, bool bOfficerSaw)
{
	if (!bReady)
	{
		return false;
	}
	FPoliceReport In;
	In.Offence = Offence;
	In.At = Metres(Location);
	In.Severity = Severity;
	In.Certainty = Certainty;
	In.bCalled = bCalled;
	In.bOfficerSaw = bOfficerSaw;
	const int64 Minute = (World ? World->Moment() : StandIn->Moment()).Minute;
	// what he broke there is no secret any more
	for (const int32 Site : Repair.Witnessed(In.At, 60, Minute, 30, Certainty))
	{
		TellDeed(Site);
	}
	return Police.Report(In, Minute);
}

FHoamatAttentionView UHoamatTasksSubsystem::GetAttention() const
{
	FHoamatAttentionView Out;
	Out.Phase = PhaseName(Police.GetPhase());
	if (bReady && Police.Step() > 0)
	{
		Out.Step = Police.Step();
		Out.Fading = Police.Fading();
		Out.bSeen = Police.SeesPlayer();
		Out.SearchCentre = Police.LastSeen() * UnitsPerMetre;
		Out.SearchRadius = Police.SearchRadius() * float(UnitsPerMetre);
		Out.FineCents = Police.FineNow();
	}
	return Out;
}

void UHoamatTasksSubsystem::PlayerKnockedOut()
{
	if (bReady)
	{
		Police.KnockedOut((World ? *World : *StandIn).Player());
	}
}

void UHoamatTasksSubsystem::ReportFire(int32 Id, FVector Location, float Size, bool bNoticed)
{
	if (bReady)
	{
		Police.ReportFire(Id, Metres(Location), Size, bNoticed);
	}
}

bool UHoamatTasksSubsystem::ReportHurt(int32 Id, FVector Location, bool bChild, bool bNoticed)
{
	return bReady && Police.ReportHurt(Id, Metres(Location), bChild, bNoticed);
}

// --- repair

int32 UHoamatTasksSubsystem::ReportBroken(FName Kind, int64 Thing, FVector Location, bool bPlayerSeen, bool bByPlayer)
{
	if (!bReady)
	{
		return 0;
	}
	const FVector2D At = Metres(Location);
	const int32 Before = Repair.All().Num();
	const int32 Site = Repair.Broke(Kind, Thing, At, (World ? World->Moment() : StandIn->Moment()).Minute, bPlayerSeen, bByPlayer);
	// once for a place, not for every post
	if (bPlayerSeen && Repair.All().Num() > Before)
	{
		TellDeed(Site);
	}
	return Site;
}

TArray<FHoamatRepairView> UHoamatTasksSubsystem::GetRepairs() const
{
	TArray<FHoamatRepairView> Out;
	const FName Language = LanguageNow();
	for (const FRepairSite& Site : Repair.All())
	{
		const FRepairKind* Kind = Repair.Kind(Site.Kind);
		const FRepairCrew* Crew = Kind ? Repair.Crew(Kind->Crew) : nullptr;
		if (!Crew)
		{
			continue;
		}
		FHoamatRepairView& One = Out.AddDefaulted_GetRef();
		One.Site = Site.Id;
		One.Kind = Site.Kind;
		One.Name = FText::FromString(Kind->Name.In(Language));
		One.Stage = int32(Site.Stage);
		One.Location = Site.At * UnitsPerMetre;
		One.Vehicle = Crew->Vehicle;
		One.Prop = Crew->Prop;
		One.Cents = Repair.CostOf(Site.Id);
	}
	return Out;
}

bool UHoamatTasksSubsystem::PayForRepair(int32 Site)
{
	const int32 Cents = Repair.CostOf(Site);
	if (Cents <= 0 || !Money.Spend(TEXT("damage"), Cents))
	{
		return false;
	}
	Repair.SetPaid(Site);
	return true;
}

// --- save

FHoamatTasksState UHoamatTasksSubsystem::CaptureState() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	const TSharedRef<FJsonObject> Parts[] = { MakeShared<FJsonObject>(), MakeShared<FJsonObject>(), MakeShared<FJsonObject>(), MakeShared<FJsonObject>() };
	Runner.Save(*Parts[0]);
	Money.Save(*Parts[1]);
	Police.Save(*Parts[2]);
	Repair.Save(*Parts[3]);
	Root->SetNumberField(TEXT("version"), 1);
	Root->SetObjectField(TEXT("tasks"), Parts[0]);
	Root->SetObjectField(TEXT("money"), Parts[1]);
	Root->SetObjectField(TEXT("police"), Parts[2]);
	Root->SetObjectField(TEXT("repair"), Parts[3]);
	FHoamatTasksState Out;
	Out.Json = TaskJson::Write(Root);
	return Out;
}

void UHoamatTasksSubsystem::RestoreState(const FHoamatTasksState* State)
{
	if (!StandIn)
	{
		return;
	}
	const TaskJson::FObject Root = State ? TaskJson::Parse(State->Json) : TaskJson::FObject();
	const auto Part = [&Root](const TCHAR* Field) { return Root.IsValid() ? TaskJson::Object(*Root, Field) : TaskJson::FObject(); };
	const int64 Minute = (World ? World->Moment() : StandIn->Moment()).Minute;
	Money.SetTime(Minute);
	Money.Load(Part(TEXT("money")).Get());
	Police.Load(Part(TEXT("police")).Get());
	Repair.Load(Part(TEXT("repair")).Get(), Minute);
	Runner.Load(Part(TEXT("tasks")).Get());
	LastPlayer = (World ? *World : *StandIn).Player();
	Velocity = FVector2D::ZeroVector;
	UntilRepair = 0;
}

// --- console, for trying things out

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommandWithWorldAndArgs StartCommand(TEXT("Hoamat.Tasks.Start"), TEXT("Starts a job by its id; without an id it lists the jobs possible now"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(InWorld);
			if (!Tasks)
			{
				return;
			}
			if (Args.Num() > 0)
			{
				const bool bStarted = Tasks->StartJob(FName(*Args[0]));
				UE_LOG(LogHoamatTasks, Display, TEXT("%s: %s"), *Args[0], bStarted ? TEXT("started") : *Tasks->WhyNot(FName(*Args[0])).ToString());
				return;
			}
			for (const FHoamatTaskOffer& Offer : Tasks->GetOffers(NAME_None))
			{
				UE_LOG(LogHoamatTasks, Display, TEXT("%s: %s, %d cents"), *Offer.Id.ToString(), *Offer.Title.ToString(), Offer.Cents);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs OffenceCommand(TEXT("Hoamat.Tasks.Offence"), TEXT("Reports an offence at the place of the player, for example Robbery 8"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(InWorld);
			const APlayerController* Controller = InWorld ? InWorld->GetFirstPlayerController() : nullptr;
			const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
			if (Tasks && Pawn && Args.Num() > 0)
			{
				Tasks->ReportOffence(FName(*Args[0]), Pawn->GetActorLocation(), Args.Num() > 1 ? FCString::Atof(*Args[1]) : 5, 1, true, false);
			}
		}));
}
#endif
