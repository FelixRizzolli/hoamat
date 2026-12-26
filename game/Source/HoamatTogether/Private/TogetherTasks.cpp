#include "TogetherFade.h"
#include "TogetherLink.h"

#if WITH_HOAMAT_TASKS

#include "Algo/AnyOf.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTasksSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#if WITH_HOAMAT_SAVE
#include "HoamatDamage.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatStanding.h"
#endif
#if WITH_HOAMAT_DRIVING
#include "HoamatParking.h"
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatInteractable.h"
#include "HoamatPerson.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#endif

namespace
{
	/** Goods are moved so far at most to stand beside the road, m */
	constexpr float FarthestVerge = 16;
	/** So that a person fits between two stacks, m */
	constexpr float RoomBetween = 2.2f;
	/** A stranded car is put on the road; so far away from its place, m, and so far from the next one */
	constexpr float FarthestRoad = 40;
	constexpr float CarBetween = 7;
	/** Rise per metre: up to here one stands well, and from here on one slides on grass */
	constexpr float SteepStand = 0.4f;
	constexpr float SteepSlide = 0.7f;

	/** Near enough to use a thing from a vehicle, or while there are no hands for it, metres */
	constexpr float UseReach = 4;
	/** The same for unloading from a vehicle: doors often lie a few metres off the road or below it */
	constexpr float UnloadReach = 8;
	/** What a vehicle brings is unloaded at the nearest road; so far away at most, and the door is good enough if a road is so near, m */
	constexpr float FarthestUnload = 70;
	constexpr float RoadAtDoor = 7;
	/** A goat gets over what is lower than this, cm */
	constexpr float FenceJump = 160;
	/** Higher or lower than this is another street, m */
	constexpr float SameLevel = 1.5f;
	/** Standing still for that, m/s */
	constexpr float UseSpeed = 1;
	/** What is pushed, towed or herded moves along when the player is this near, metres */
	constexpr float PushReach = 5;
	/** A vehicle left behind stays if somebody could see it, metres */
	constexpr float OutOfSight = 150;

	/** Names of the vehicles in tasks and people, names.json */
	struct FVehicleNames
	{
		TMap<FName, FName> ToTask;
		TMap<FName, FName> Instead;

		FVehicleNames()
		{
			FString Text;
			TSharedPtr<FJsonObject> Json;
			const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Together/names.json");
			if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json)
			{
				UE_LOG(LogHoamatTogether, Error, TEXT("%s cannot be read"), *File);
				return;
			}
			Read(*Json, TEXT("vehicles"), ToTask);
			Read(*Json, TEXT("instead"), Instead);
		}

		static void Read(const FJsonObject& Json, const TCHAR* Field, TMap<FName, FName>& Out)
		{
			const TSharedPtr<FJsonObject>* Names = nullptr;
			if (Json.TryGetObjectField(Field, Names))
			{
				for (const auto& Pair : (*Names)->Values)
				{
					Out.Add(FName(*FString(Pair.Key)), FName(*Pair.Value->AsString()));
				}
			}
		}

		/** DA_Golf is golf_gti */
		FName Of(const AHoamatVehicle& Vehicle) const
		{
			const FName Key = Vehicle.Data ? FName(*Vehicle.Data->GetName().Replace(TEXT("DA_"), TEXT(""))) : NAME_None;
			const FName* Found = ToTask.Find(Key);
			return Found ? *Found : Key;
		}

		/** The data for a name of the tasks; another vehicle as long as the model does not exist */
		UHoamatVehicleData* Find(FName Wanted) const
		{
			const UHoamatVehicleCatalog* Catalog = LoadObject<UHoamatVehicleCatalog>(nullptr, TEXT("/Game/Hoamat/Vehicles/DA_VehicleCatalog.DA_VehicleCatalog"));
			if (!Catalog)
			{
				return nullptr;
			}
			const FName Other = Instead.FindRef(Wanted);
			UHoamatVehicleData* Second = nullptr;
			for (UHoamatVehicleData* Data : Catalog->Vehicles)
			{
				const FName Key = Data ? FName(*Data->GetName().Replace(TEXT("DA_"), TEXT(""))) : NAME_None;
				if (Data && ToTask.FindRef(Key) == Wanted)
				{
					return Data;
				}
				Second = Data && Key == Other ? Data : Second;
			}
			return Second;
		}
	};

	/** The model of a thing, things.json; null if it has none yet */
	UStaticMesh* ThingMesh(FName What)
	{
		static const TSharedPtr<FJsonObject> Meshes = []
		{
			FString Text;
			TSharedPtr<FJsonObject> Json;
			const TSharedPtr<FJsonObject>* Found = nullptr;
			const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Together/things.json");
			if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json || !Json->TryGetObjectField(TEXT("meshes"), Found))
			{
				UE_LOG(LogHoamatTogether, Error, TEXT("%s cannot be read"), *File);
				return TSharedPtr<FJsonObject>();
			}
			return *Found;
		}();
		FString Name;
		if (!Meshes || !Meshes->TryGetStringField(What.ToString(), Name))
		{
			return nullptr;
		}
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hoamat/World/JobThings/SM_Job_%s.SM_Job_%s"), *Name, *Name));
		if (!Mesh)
		{
			UE_LOG(LogHoamatTogether, Error, TEXT("The model SM_Job_%s of %s is missing"), *Name, *What.ToString());
		}
		return Mesh;
	}

#if WITH_HOAMAT_PLAYER
	/** What the key does, verbs.json */
	FText VerbText(FName Verb)
	{
		static const TSharedPtr<FJsonObject> Verbs = []
		{
			FString Text;
			TSharedPtr<FJsonObject> Json;
			const TSharedPtr<FJsonObject>* Found = nullptr;
			const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Together/verbs.json");
			if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json || !Json->TryGetObjectField(TEXT("verbs"), Found))
			{
				UE_LOG(LogHoamatTogether, Error, TEXT("%s cannot be read"), *File);
				return TSharedPtr<FJsonObject>();
			}
			return *Found;
		}();
		const TSharedPtr<FJsonObject>* Words = nullptr;
		FString Out;
		if (Verbs && Verbs->TryGetObjectField(Verb.ToString(), Words) && !(*Words)->TryGetStringField(FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName(), Out))
		{
			(*Words)->TryGetStringField(TEXT("en"), Out);
		}
		return FText::FromString(Out);
	}
#endif

	class FTasksLink final : public FTogetherLink, public ITaskWorld, public IHoamatTasksGame
	{
	public:
		FTasksLink(UHoamatTogetherSubsystem& InHub, UHoamatTasksSubsystem& InTasks) : FTogetherLink(InHub), Tasks(&InTasks)
		{
			InTasks.ConnectWorld(this);
			InTasks.ConnectGame(this);
			Hub.ForVehicles([this](AHoamatVehicle& Vehicle) { Watch(Vehicle); });
		}

		virtual ~FTasksLink() override
		{
			if (Tasks.IsValid())
			{
				Tasks->ConnectWorld(nullptr);
				Tasks->ConnectGame(nullptr);
			}
		}

		virtual FString Describe() const override
		{
			return FString::Printf(TEXT("tasks: %d known, %d things in the world, %d vehicles lent"), Tasks.IsValid() ? Tasks->GetData().Tasks.Num() : 0, Things.Num(), Lent.Num());
		}

		virtual void Tick(float DeltaTime) override
		{
			if (!Tasks.IsValid())
			{
				return;
			}
			MoveThings(DeltaTime);
		}

		virtual void TickSlow() override
		{
#if WITH_HOAMAT_SAVE
			if (UHoamatStandingSubsystem* Standing = UHoamatStandingSubsystem::Get(&Hub); Standing && Tasks.IsValid() && Tasks->IsReady())
			{
				const FHoamatPolice& Police = Tasks->GetPolice();
				// only changes: the attention may come from a saved game or from somebody else
				if (Police.GetAttention() != Attention)
				{
					Attention = Police.GetAttention();
					Standing->SetAttention(Attention);
				}
				if (Police.SeesPlayer())
				{
					const APawn* Pawn = Hub.PlayerPawn();
					Standing->SetSeen(Pawn ? Pawn->GetActorLocation() : FVector(Police.LastSeen() * 100, 0), 0);
				}
			}
			if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(&Hub); Save && Tasks.IsValid())
			{
				Save->BlockAutoSave(TEXT("tasks"), !Tasks->CanSave());
			}
#endif
			for (int32 i = Return.Num() - 1; i >= 0; --i)
			{
				AHoamatVehicle* Vehicle = Return[i].Get();
				const bool bFree = Vehicle && !Vehicle->GetController();
				if (!Vehicle || (bFree && FVector2D::Distance(FVector2D(Vehicle->GetActorLocation()) / 100, Hub.PlayerPlace()) > OutOfSight))
				{
					if (Vehicle)
					{
						Vehicle->Destroy();
					}
					Return.RemoveAt(i);
				}
			}
		}

		// --- ITaskWorld

		virtual FTaskMoment Moment() const override
		{
			static const FName Seasons[] = { TEXT("winter"), TEXT("spring"), TEXT("summer"), TEXT("autumn") };
			const APawn* Pawn = Hub.PlayerPawn();
			const FDateTime Now = Hub.Now();
			const FTogetherWeather Weather = Hub.Weather(Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector);
			FTaskMoment Out;
			Out.Minute = int64((Now - FDateTime(2000, 1, 1)).GetTotalMinutes());
			Out.Season = Seasons[Now.GetMonth() % 12 / 3];
			Out.Weather = Weather.Kind;
			Out.Temperature = Weather.Celsius;
			return Out;
		}

		virtual FVector2D Player() const override { return Hub.PlayerPlace(); }

		virtual FName Vehicle() const override
		{
			const AHoamatVehicle* Driven = Cast<AHoamatVehicle>(Hub.PlayerPawn());
			if (!Driven)
			{
				return NAME_None;
			}
			// a vehicle that stands in for another one counts as that one
			for (const TPair<FName, FLent>& One : Lent)
			{
				if (One.Value.Vehicle == Driven)
				{
					return One.Value.Name;
				}
			}
			return Names.Of(*Driven);
		}

		virtual bool IsSeenByPolice() const override { return Tasks.IsValid() && Tasks->GetPolice().SeesPlayer(); }

		virtual int32 Place(const FTaskProp& Prop) override
		{
			FThing& Thing = Things.Add(++LastThing);
			Thing.Prop = Prop;
			Thing.At = Prop.At;
			Show(Thing, LastThing);
			return LastThing;
		}

		virtual bool Where(int32 Handle, FVector2D& Out) const override
		{
			const FThing* Thing = Things.Find(Handle);
			Out = Thing ? Thing->At : Out;
			return Thing != nullptr;
		}

		virtual void Remove(int32 Handle) override
		{
			FThing Thing;
			if (Things.RemoveAndCopyValue(Handle, Thing) && Thing.Actor.IsValid())
			{
				// it may be in the middle of telling that it was used
				Thing.Actor->SetLifeSpan(0.01f);
			}
		}

		virtual void LendVehicle(FName Task, FName Wanted, const FVector2D& Near) override
		{
			TakeVehicleBack(Task);
			const FName Tag = TogetherLentTag(Task, Wanted);
			if (Hub.GetWorld()->bIsTearingDown)
			{
				return;
			}
			for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
			{
				if (It->Tags.Contains(Tag))
				{
					Lent.Add(Task, { *It, Wanted });	// from a saved game
					return;
				}
			}
			FVector Ground;
			FRotator Facing = FRotator::ZeroRotator;
			UHoamatVehicleData* Data = Names.Find(Wanted);
			const EHoamatParking Found = Data ? TogetherFindParking(*Hub.GetWorld(), *Data, Near * 100, Ground, Facing) : EHoamatParking::None;
			if (Found == EHoamatParking::None)
			{
				UE_LOG(LogHoamatTogether, Warning, TEXT("No %s for %s: %s"), *Wanted.ToString(), *Task.ToString(), Data ? TEXT("no free place") : TEXT("no such vehicle"));
				return;
			}
			if (Found != EHoamatParking::Good)
			{
				UE_LOG(LogHoamatTogether, Warning, TEXT("%s for %s stands %.0f m away%s"), *Wanted.ToString(), *Task.ToString(), FVector2D::Distance(FVector2D(Ground), Near * 100) / 100,
					Found == EHoamatParking::Road ? TEXT(", on the road, its door or its way may be blocked") : Found == EHoamatParking::Unwanted ? TEXT(", NO GOOD PLACE: on a lane or without a way to the road") : TEXT(""));
			}
			UE_LOG(LogHoamatTogether, Log, TEXT("%s for %s stands at %s, facing %.0f"), *Wanted.ToString(), *Task.ToString(), *Ground.ToCompactString(), Facing.Yaw);
			const FTransform At(Facing, Ground + FVector(0, 0, Data->BoxCentre.Z + 10));
			AHoamatVehicle* New = Hub.GetWorld()->SpawnActorDeferred<AHoamatVehicle>(AHoamatVehicle::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			New->Data = Data;
			New->FinishSpawning(At);
			New->PlaceOnGround(Ground, Facing);
			New->SetHandbrake(true);
			New->Tags.Add(Tag);
			Lent.Add(Task, { New, Wanted });
		}

		virtual void TakeVehicleBack(FName Task) override
		{
			FLent One;
			if (Lent.RemoveAndCopyValue(Task, One) && One.Vehicle.IsValid())
			{
				One.Vehicle->Tags.Remove(TogetherLentTag(Task, One.Name));
				Return.Add(One.Vehicle);
			}
		}

		virtual void ReportCrime(const FTaskCrime& Crime, const FVector2D& At) override
		{
			// HoamatPeople decides who sees it; until it is there only the radio hears of it
			const APawn* Pawn = Hub.PlayerPawn();
			Hub.ReportDeed(Crime.What.IsNone() ? FName(TEXT("nuisance")) : Crime.What, Pawn ? Pawn->GetActorLocation() : FVector(At * 100, 0));
		}

		// --- IHoamatTasksGame

		virtual void MovePlayer(const FVector2D& To) override
		{
			Hub.Fade().Begin([this, To] { Hub.JumpTo(To * 100); });
		}

		virtual void SkipMinutes(int32 Minutes) override
		{
			FText Line;
#if WITH_HOAMAT_UI
			Line = UHoamatUiSubsystem::TimeLine(Minutes, Hub.Now() + FTimespan::FromMinutes(Minutes));
#endif
			Hub.Fade().Begin([this, Minutes] { Hub.SkipMinutes(Minutes); }, Line);
		}

		virtual void HoldPlayer(bool bHeld) override
		{
			APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			if (!Player || bHeld == bHolding)
			{
				return;
			}
			bHolding = bHeld;
			if (bHeld)
			{
				Player->DisableInput(Player);
				if (AHoamatVehicle* Driven = Cast<AHoamatVehicle>(Player->GetPawn()))
				{
					Driven->SetThrottle(0);
					Driven->SetSteering(0);
					Driven->SetHandbrake(true);
				}
			}
			else
			{
				Player->EnableInput(Player);
				if (AHoamatVehicle* Driven = Cast<AHoamatVehicle>(Player->GetPawn()))
				{
					Driven->SetHandbrake(false);
				}
			}
		}

		virtual void TowVehicle(FName Name, const FVector2D& To) override
		{
			AHoamatVehicle* Best = nullptr;
			double Nearest = 20000;
			for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
			{
				const double Far = FVector2D::Distance(FVector2D(It->GetActorLocation()) / 100, Hub.PlayerPlace());
				if (Names.Of(**It) == Name && Far < Nearest)
				{
					Best = *It;
					Nearest = Far;
				}
			}
			FVector Ground;
			// the yard may not be loaded; then it stays where it is
			if (Best && Hub.FindGround(To * 100, Ground, Best))
			{
				Best->PlaceOnGround(Ground, FRotator(0, Best->GetActorRotation().Yaw, 0));
			}
		}

		virtual void ReportDeed(FName What, const FVector2D& At) override { Hub.ReportDeed(What, FVector(At * 100, 0)); }

		virtual void RepairThings(const TArray<int64>& Ids) override
		{
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* Damage = UHoamatDamageSubsystem::Get(&Hub))
			{
				for (const int64 Id : Ids)
				{
					Damage->Repair(Id);
				}
			}
#endif
		}

	private:
		/** Of the police, as it was passed on last */
		float Attention = 0;
		struct FThing
		{
			FTaskProp Prop;
			/** Metres */
			FVector2D At = FVector2D::ZeroVector;
			TWeakObjectPtr<AActor> Actor;
			int32 CoursePoint = 0;
			float Used = 0;
			bool bOnGround = false;
			/** A good place near the given one has been looked for */
			bool bPlaced = false;
			/** It goes along a wall: 1 to its right, -1 to its left */
			int32 Side = 0;
		};
		struct FLent
		{
			TWeakObjectPtr<AHoamatVehicle> Vehicle;
			FName Name;
		};

		TWeakObjectPtr<UHoamatTasksSubsystem> Tasks;
		FVehicleNames Names;
		TMap<int32, FThing> Things;
		int32 LastThing = 0;
		TMap<FName, FLent> Lent;
		/** To be taken away when nobody looks */
		TArray<TWeakObjectPtr<AHoamatVehicle>> Return;
		bool bHolding = false;

		void Watch(AHoamatVehicle& Vehicle)
		{
#if WITH_HOAMAT_DRIVING
			struct FArgs { AHoamatVehicle* Vehicle; FHoamatImpact Impact; };
			Hub.Listen<FArgs>(Vehicle.OnImpact, [this](const FArgs& In)
			{
				if (Tasks.IsValid() && In.Vehicle && In.Vehicle == Hub.PlayerPawn())
				{
					Tasks->ReportImpact(In.Impact.Strength);
				}
			});
#endif
		}

		/** Its model, or a plain shape while there is none */
		void Show(FThing& Thing, int32 Handle) const
		{
			if (Hub.GetWorld()->bIsTearingDown)
			{
				return;	// the other links let go now, and the jobs lay out their things again after each
			}
			const bool bAlive = Thing.Prop.Behaviour == TEXT("visitor") || Thing.Prop.Behaviour == TEXT("lead") || Thing.Prop.Behaviour == TEXT("flee");
			AActor* New = Hub.GetWorld()->SpawnActor<AActor>();
			New->Tags.Add(TogetherThingTag(Handle));
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(New, TEXT("Thing"));
			Mesh->SetMobility(EComponentMobility::Movable);
			if (UStaticMesh* Model = ThingMesh(Thing.Prop.What))
			{
				Mesh->SetStaticMesh(Model);
				Mesh->SetRelativeRotation(FRotator(0, (Handle * 67) % 360, 0));
			}
			else
			{
				Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, bAlive ? TEXT("/Engine/BasicShapes/Cylinder.Cylinder") : TEXT("/Engine/BasicShapes/Cube.Cube")));
				Mesh->SetRelativeScale3D(bAlive ? FVector(0.4, 0.4, 1.6) : FVector(0.5));
			}
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			New->SetRootComponent(Mesh);
			Mesh->RegisterComponent();
#if WITH_HOAMAT_PLAYER
			if (IsUsed(Thing))
			{
				UHoamatInteractable* Use = NewObject<UHoamatInteractable>(New, TEXT("Use"));
				Use->Kind = TEXT("job");
				Use->Verb = VerbText(Thing.Prop.Verb);
				Use->Subject = FText::FromString(Tasks->GetData().Thing(Thing.Prop.What).Name.In(*FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName()));
				Use->HoldSeconds = Thing.Prop.Seconds;
				Use->bMoves = true;	// it is only put on the ground when that is loaded
				Use->SetupAttachment(Mesh);
				Use->SetRelativeLocation(FVector(0, 0, Mesh->GetStaticMesh()->GetBoundingBox().GetCenter().Z));
				Use->RegisterComponent();
				Use->OnUsed.AddWeakLambda(Tasks.Get(), [Jobs = Tasks.Get(), Handle](UHoamatInteractable&, AHoamatPerson&) { Jobs->UseThing(Handle); });
			}
#endif
			Thing.Actor = New;
			Put(Thing);
		}

		/** What is pushed, towed or herded has to be brought there instead */
		static bool IsUsed(const FThing& Thing)
		{
			const FName How = Thing.Prop.Behaviour;
			return How != TEXT("push") && How != TEXT("tow") && How != TEXT("herd");
		}

		/**
		 * Goods to load or unload stand on the verge or in the yard, not where the cars drive. And everything that is
		 * used stands where a person can stand beside it: on a steep meadow he would slide away.
		 */
		void FindStand(FThing& Thing) const
		{
			const FName Verb = Thing.Prop.Verb;
			const bool bUnload = Verb == TEXT("unload") && ComesByVehicle(Thing);
			if (Thing.bPlaced || !Hub.IsGroundLoaded(Thing.At * 100, bUnload ? FarthestUnload * 100 + 1000 : 3000))
			{
				return;
			}
			Thing.bPlaced = true;
			if (Thing.Prop.Behaviour == TEXT("tow"))
			{
				FindRoad(Thing);
				return;
			}
			if (Thing.Prop.Behaviour != TEXT("spot"))
			{
				return;
			}
			if (bUnload)
			{
				FindUnload(Thing);
			}
			const bool bGoods = Verb == TEXT("load") || Verb == TEXT("unload") || Verb == TEXT("take");
			const bool bOnRoad = bGoods && IsRoad(Thing, Thing.At);
			const float Here = Steepness(Thing, Thing.At);
			if (!bOnRoad && Here <= SteepStand)
			{
				return;
			}
			// the nearest good place, or else the least steep one
			FVector2D Best = Thing.At;
			float Least = bOnRoad ? UE_BIG_NUMBER : Here;
			for (float Away = 1; Away <= FarthestVerge && Least > SteepStand; Away += Away < 4 ? 1 : 3)
			{
				for (int32 Angle = 0; Angle < 360; Angle += 30)
				{
					const FVector2D Side(FRotator(0, Angle, 0).Vector());
					const FVector2D Spot = Thing.At + Side * Away;
					// also the metre behind it is no road, so that it does not stand on the kerb
					if (bGoods && (IsRoad(Thing, Spot) || IsRoad(Thing, Spot + Side)))
					{
						continue;
					}
					const bool bTaken = Algo::AnyOf(Things, [&](const TPair<int32, FThing>& Other) { return &Other.Value != &Thing && FVector2D::Distance(Other.Value.At, Spot) < RoomBetween; });
					const float Steep = bTaken ? UE_BIG_NUMBER : Steepness(Thing, Spot);
					if (Steep < Least)
					{
						Least = Steep;
						Best = Spot;
						if (Steep <= SteepStand)
						{
							break;
						}
					}
				}
			}
			Thing.At = Best;
			if (Least > SteepSlide)
			{
				UE_LOG(LogHoamatTogether, Warning, TEXT("%s of %s at (%.0f, %.0f): no place beside the road where one can stand"), *Thing.Prop.What.ToString(), *Thing.Prop.Task.ToString(), Thing.At.X, Thing.At.Y);
			}
		}

		/** The job has lent a vehicle to bring it. What is carried by hand goes to the door. */
		bool ComesByVehicle(const FThing& Thing) const
		{
			const FTaskDef* Def = Tasks->GetData().Tasks.FindByPredicate([&Thing](const FTaskDef& One) { return One.Id == Thing.Prop.Task; });
			return Def && !Def->Vehicle.IsNone();
		}

		/** Many doors lie in a yard, below a wall or behind the house. A driver unloads at the road in front, so the place moves there. */
		void FindUnload(FThing& Thing) const
		{
			FVector Door;
			if (!Hub.FindGround(Thing.At * 100, Door, Thing.Actor.Get()))
			{
				return;
			}
			const FVector2D From = Thing.At;
			for (float Away = 0; Away <= FarthestUnload; Away += Away < 20 ? 1 : 2)
			{
				const int32 Turn = Away > 20 ? 10 : 20;
				for (int32 Angle = 0; Angle < 360; Angle += Away > 0 ? Turn : 360)
				{
					const FVector2D Lane = From + FVector2D(FRotator(0, Angle, 0).Vector()) * Away;
					FVector Street;
					if (!IsRoad(Thing, Lane) || !Hub.FindGround(Lane * 100, Street, Thing.Actor.Get()))
					{
						continue;
					}
					if (Away <= RoadAtDoor && FMath::Abs(Street.Z - Door.Z) < SameLevel * 100)
					{
						return;
					}
					FVector2D Verge;
					if (FindVerge(Thing, Lane, Street.Z, Verge))
					{
						Thing.At = Verge;
						UE_LOG(LogHoamatTogether, Log, TEXT("%s of %s is unloaded at the road, %.0f m from the door"), *Thing.Prop.What.ToString(), *Thing.Prop.Task.ToString(), FVector2D::Distance(From, Verge));
						return;
					}
				}
			}
			UE_LOG(LogHoamatTogether, Log, TEXT("%s of %s at (%.0f, %.0f): no road in %.0f m, it is unloaded there"), *Thing.Prop.What.ToString(), *Thing.Prop.Task.ToString(), From.X, From.Y, FarthestUnload);
		}

		/** Level ground beside a road that is wide enough for a vehicle */
		bool FindVerge(const FThing& Thing, const FVector2D& Lane, double Height, FVector2D& Out) const
		{
			for (int32 Angle = 0; Angle < 360; Angle += 45)
			{
				const FVector2D Side(FRotator(0, Angle, 0).Vector());
				float Edge = 0;
				while (Edge < 6 && IsRoad(Thing, Lane + Side * (Edge + 0.5)))
				{
					Edge += 0.5f;
				}
				const FVector2D Spot = Lane + Side * (Edge + 1.5);
				FVector Ground;
				if (Edge >= 6 || IsRoad(Thing, Spot) || IsRoad(Thing, Spot + Side) || !IsRoad(Thing, Lane + Side * (Edge - 1.5)) || !IsRoad(Thing, Lane + Side * (Edge - 3))
					|| !Hub.FindGround(Spot * 100, Ground, Thing.Actor.Get()) || FMath::Abs(Ground.Z - Height) > 60 || Steepness(Thing, Spot) > SteepStand)
				{
					continue;
				}
				if (!Algo::AnyOf(Things, [&](const TPair<int32, FThing>& Other) { return &Other.Value != &Thing && FVector2D::Distance(Other.Value.At, Spot) < RoomBetween; }))
				{
					Out = Spot;
					return true;
				}
			}
			return false;
		}

		/** Goats and wheelbarrows go round posts and along walls. Over a fence a goat jumps. */
		FVector2D WayRound(FThing& Thing, const FVector2D& Step) const
		{
			FVector Ground;
			if (!Hub.FindGround(Thing.At * 100, Ground, Thing.Actor.Get()))
			{
				return Step;
			}
			FCollisionQueryParams Query(NAME_None, false, Thing.Actor.Get());
			Query.AddIgnoredActor(Hub.PlayerPawn());
			const double Far = Step.Size();
			const auto IsFree = [&](const FVector2D& Try, float Height)
			{
				FVector Next;
				if (!Hub.FindGround((Thing.At + Try) * 100, Next, Thing.Actor.Get()))
				{
					return false;
				}
				const FVector From = Ground + FVector(0, 0, Height);
				// what stands there is not its ground
				Next.Z = FMath::Clamp(Next.Z, Ground.Z - Far * 150, Ground.Z + Far * 150);
				// a little ahead, so that it turns before it touches
				const FVector To = From + (Next + FVector(0, 0, Height) - From) * ((Far + 0.4) / Far);
				FHitResult Hit;
				return !Hub.GetWorld()->SweepSingleByObjectType(Hit, From, To, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(25), Query) || Hit.bStartPenetrating;
			};
			if (IsFree(Step, 70) || (Thing.Prop.Behaviour == TEXT("herd") && IsFree(Step, FenceJump)))
			{
				Thing.Side = 0;
				return Step;
			}
			// first on the side where it went before, so that it gets round a corner
			const int32 First = Thing.Side == 0 ? 1 : Thing.Side;
			for (const int32 Side : { First, -First })
			{
				for (const int32 Angle : { 30, 60, 90, 120, 150 })
				{
					const FVector2D Try = Step.GetRotated(Side * Angle);
					if (IsFree(Try, 70))
					{
						Thing.Side = Side;
						return Try;
					}
				}
			}
			return FVector2D::ZeroVector;
		}

		/** One side of a car ends at the edge of the road, and on the other side there is room for a car */
		bool IsEdge(const FThing& Thing, const FVector2D& Spot) const
		{
			for (int32 Angle = 0; Angle < 360; Angle += 45)
			{
				const FVector2D Side(FRotator(0, Angle, 0).Vector());
				if (!IsRoad(Thing, Spot + Side * 1.6) && IsRoad(Thing, Spot - Side * 1.6) && IsRoad(Thing, Spot - Side * 3.2))
				{
					return true;
				}
			}
			return false;
		}

		/** What is towed has broken down on the road, not in a garden or below a wall */
		void FindRoad(FThing& Thing) const
		{
			// at the edge, so that others get past; in the middle only if there is no such place
			for (const bool bEdge : { true, false })
			{
				for (float Away = 0; Away <= FarthestRoad; Away += 1)
				{
					for (int32 Angle = 0; Angle < 360; Angle += Away > 0 ? 20 : 360)
					{
						const FVector2D Spot = Thing.At + FVector2D(FRotator(0, Angle, 0).Vector()) * Away;
						const bool bTaken = Algo::AnyOf(Things, [&](const TPair<int32, FThing>& Other) { return &Other.Value != &Thing && FVector2D::Distance(Other.Value.At, Spot) < CarBetween; });
						if (!bTaken && IsRoad(Thing, Spot) && (!bEdge || IsEdge(Thing, Spot)) && Steepness(Thing, Spot) <= SteepStand)
						{
							Thing.At = Spot;
							return;
						}
					}
				}
			}
			UE_LOG(LogHoamatTogether, Warning, TEXT("%s of %s at (%.0f, %.0f): no road near for it"), *Thing.Prop.What.ToString(), *Thing.Prop.Task.ToString(), Thing.At.X, Thing.At.Y);
		}

		/** Rise per metre in the steepest direction around a place */
		float Steepness(const FThing& Thing, const FVector2D& Metres) const
		{
			FVector Middle;
			if (!Hub.FindGround(Metres * 100, Middle, Thing.Actor.Get()))
			{
				return UE_BIG_NUMBER;
			}
			FVector2D Rise = FVector2D::ZeroVector;
			for (const FVector2D& Side : { FVector2D(1, 0), FVector2D(-1, 0), FVector2D(0, 1), FVector2D(0, -1) })
			{
				FVector Edge;
				if (!Hub.FindGround(Metres * 100 + Side * 110, Edge, Thing.Actor.Get()))
				{
					return UE_BIG_NUMBER;
				}
				double& Along = Side.X != 0 ? Rise.X : Rise.Y;
				Along = FMath::Max(Along, FMath::Abs(Edge.Z - Middle.Z) / 110);
			}
			return Rise.Size();
		}

		bool IsRoad(const FThing& Thing, const FVector2D& Metres) const
		{
			FVector Ground;
			FString Surface;
			return Hub.FindGround(Metres * 100, Ground, Thing.Actor.Get(), &Surface) && (Surface.StartsWith(TEXT("SM_Road")) || Surface.StartsWith(TEXT("SM_Bridge")));
		}

		void Put(FThing& Thing) const
		{
			FVector Ground;
			AActor* Actor = Thing.Actor.Get();
			if (!Actor)
			{
				return;
			}
			FindStand(Thing);
			Thing.bOnGround = Hub.FindGround(Thing.At * 100, Ground, Actor);
			const UStaticMeshComponent* Shape = Actor->FindComponentByClass<UStaticMeshComponent>();
			const float Half = Shape && Shape->GetStaticMesh() ? -Shape->GetStaticMesh()->GetBoundingBox().Min.Z * Actor->GetActorScale3D().Z : 0;
			Actor->SetActorLocation(Thing.bOnGround ? Ground + FVector(0, 0, Half) : FVector(Thing.At * 100, Actor->GetActorLocation().Z));
			Actor->SetActorHiddenInGame(!Thing.bOnGround);
#if WITH_HOAMAT_PLAYER
			if (UHoamatInteractable* Use = Actor->FindComponentByClass<UHoamatInteractable>())
			{
				Use->bEnabled = Thing.bOnGround;
			}
#endif
		}

		/** Nobody unloads through a house */
		bool IsHouseBetween(const APawn& Pawn, const FThing& Thing) const
		{
			const AActor* Actor = Thing.Actor.Get();
			if (!Actor)
			{
				return false;
			}
			TArray<FHitResult> Hits;
			FCollisionQueryParams Query(NAME_None, false, &Pawn);
			Query.AddIgnoredActor(Actor);
			Hub.GetWorld()->LineTraceMultiByObjectType(Hits, Pawn.GetActorLocation() + FVector(0, 0, 100), Actor->GetActorLocation() + FVector(0, 0, 100), FCollisionObjectQueryParams(ECC_WorldStatic), Query);
			return Hits.ContainsByPredicate([](const FHitResult& Hit)
			{
				const UStaticMeshComponent* Part = Cast<UStaticMeshComponent>(Hit.GetComponent());
				const FString Mesh = Part ? GetNameSafe(Part->GetStaticMesh()) : FString();
				return Mesh.StartsWith(TEXT("SM_World_b_")) || Mesh.StartsWith(TEXT("SM_World_l_"));
			});
		}

		void MoveThings(float Seconds)
		{
			const FVector2D Me = Hub.PlayerPlace();
			const APawn* Pawn = Hub.PlayerPawn();
			const FVector2D Speed = Pawn ? FVector2D(Pawn->GetVelocity()) / 100 : FVector2D::ZeroVector;
			int32 Used = 0;
#if WITH_HOAMAT_PLAYER
			const bool bHands = Cast<AHoamatPerson>(Pawn) != nullptr;	// then it is used with the key
#else
			const bool bHands = false;
#endif
			for (TPair<int32, FThing>& Pair : Things)
			{
				FThing& Thing = Pair.Value;
				const FName How = Thing.Prop.Behaviour;
				const double Far = FVector2D::Distance(Me, Thing.At);
				FVector2D To = Thing.At;
				float Pace = 0;
				if (How == TEXT("flee") || How == TEXT("lead"))
				{
					const FTaskCourse* Course = Tasks->GetData().Courses.Find(Thing.Prop.Course);
					To = Course && Course->Points.Num() > 0 ? Course->Points[Thing.CoursePoint % Course->Points.Num()] : Thing.Prop.To;
					Thing.CoursePoint += FVector2D::Distance(Thing.At, To) < 3 ? 1 : 0;
					// who flees is a little slower than the player; who leads goes on by himself
					Pace = How == TEXT("lead") ? 7 : Far < 80 ? 9 : 0;
				}
				else if (How == TEXT("visitor"))
				{
					To = Thing.Prop.To;
					Pace = 1.4f;
				}
				else if (Far < PushReach && Speed.Size() > 0.2)
				{
					// push, tow, herd: goes where the player goes
					if (How == TEXT("push") || How == TEXT("tow") || How == TEXT("herd"))
					{
						To = Thing.At + Speed.GetSafeNormal() * 10;
						Pace = FMath::Min(Speed.Size(), How == TEXT("tow") ? 14.0 : 3.0);
					}
				}
				const double Way = FVector2D::Distance(Thing.At, To);
				if (Pace > 0 && Way > 0.1)
				{
					const FVector2D Step = (To - Thing.At) * FMath::Min(1.0, Pace * Seconds / Way);
					Thing.At += How == TEXT("herd") || How == TEXT("push") ? WayRound(Thing, Step) : Step;
					Put(Thing);
				}
				else if ((!Thing.bOnGround || !Thing.bPlaced) && Far < 400)
				{
					// the place has been loaded in the meantime
					Put(Thing);
				}
				// in a vehicle: standing beside it for as long as the use takes
				const bool bUses = Pawn && !bHands && IsUsed(Thing) && Far < (Thing.Prop.Verb == TEXT("unload") ? UnloadReach : UseReach) && Speed.Size() < UseSpeed && !IsHouseBetween(*Pawn, Thing);
				Thing.Used = bUses ? Thing.Used + Seconds : 0;
				if (Thing.Used > FMath::Max(0.5f, Thing.Prop.Seconds))
				{
					Thing.Used = 0;
					Used = Pair.Key;
				}
			}
			if (Used)
			{
				Tasks->UseThing(Used);
			}
		}

	};
}

bool TogetherIsOnLane(const UWorld& World, const UHoamatVehicleData& Data, const FTransform& Middle)
{
#if WITH_HOAMAT_TRAFFIC
	if (const UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(&World))
	{
		for (const double Along : { -1., -0.5, 0., 0.5, 1. })
		{
			for (const double Aside : { -1., 0., 1. })
			{
				if (Traffic->IsOnLane(Middle.TransformPosition(FVector(Along * Data.BoxSize.X / 2, Aside * Data.BoxSize.Y / 2, 0))))
				{
					return true;
				}
			}
		}
	}
#endif
	return false;
}

EHoamatParking TogetherFindParking(const UWorld& World, const UHoamatVehicleData& Data, const FVector2D& Near, FVector& Ground, FRotator& Facing)
{
	FHoamatParkingWish Wish;
	Wish.Near = FVector(Near, 0);
	// even ground with a free way ahead is most often a road, and there the traffic would drive into it
	TArray<FVector> Taken;
	Wish.Allowed = [&World, &Data, &Taken](const FTransform& Stand)
	{
		return !Taken.ContainsByPredicate([&Stand](const FVector& One) { return FVector::Dist2D(One, Stand.GetLocation()) < 200; }) && !TogetherIsOnLane(World, Data, FTransform(Stand.GetRotation(), Stand.TransformPosition(FVector(Data.BoxCentre.X, Data.BoxCentre.Y, 0))));
	};
	Wish.Slope = 0.12;
#if WITH_HOAMAT_TRAFFIC
	if (const UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(&World); Traffic && Traffic->IsRunning())
	{
		// beside a road there is often a bank that nobody gets down
		Wish.Road = [Traffic](const FVector& At) { return Traffic->IsOnLane(At, 120); };
	}
#endif
#if !UE_BUILD_SHIPPING
	// -HoamatLendPlace=3: as if the two best places were occupied, as the traffic does it now and then
	int32 Place = 1;
	FParse::Value(FCommandLine::Get(), TEXT("HoamatLendPlace="), Place);
	for (int32 i = 1; i < Place; ++i)
	{
		const EHoamatParking Kind = FHoamatParking::Find(World, Data, Wish, Ground, Facing);
		if (Kind == EHoamatParking::None || Kind == EHoamatParking::Unwanted)
		{
			UE_LOG(LogHoamatTogether, Display, TEXT("Lending: there are only %d good places"), i - 1);
			break;
		}
		const auto Height = [&](double X, double Y)
		{
			const FVector At = Ground + Facing.RotateVector(FVector(X, Y, 0));
			FHitResult Hit;
			return World.LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 300), At - FVector(0, 0, 300), FCollisionObjectQueryParams(ECC_WorldStatic)) ? Hit.ImpactPoint.Z : Ground.Z;
		};
		UE_LOG(LogHoamatTogether, Display, TEXT("Lending: place %d taken: %s, facing %.0f, kind %d, ground rises %.1f degrees ahead and %.1f to the left"), i, *Ground.ToCompactString(), Facing.Yaw, int32(Kind),
			FMath::RadiansToDegrees(FMath::Atan2(Height(120, 0) - Height(-120, 0), 240.)), FMath::RadiansToDegrees(FMath::Atan2(Height(0, -90) - Height(0, 90), 180.)));
		Taken.Add(Ground);
	}
#endif
	return FHoamatParking::Find(World, Data, Wish, Ground, Facing);
}

TUniquePtr<FTogetherLink> MakeTasksLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub);
	if (!Tasks || !Tasks->IsReady())
	{
		return nullptr;
	}
	return MakeUnique<FTasksLink>(Hub, *Tasks);
}

#else

TUniquePtr<FTogetherLink> MakeTasksLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
