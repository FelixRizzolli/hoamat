#include "HoamatDestructionSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Level.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HoamatBreakStage.h"
#include "HoamatDestructionView.h"
#include "HoamatFireSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodyInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatDestruction, Log, All);

namespace
{
	constexpr double Cm = 100;
	/** Metres around the player in which vehicles and flying things break something */
	constexpr double MoverReach = 90;
	constexpr int32 MaxMovers = 48;
	constexpr int32 SoundsPerFrame = 5;

	FAutoConsoleCommandWithWorldAndArgs ExplodeHere(TEXT("Hoamat.Break.Explode"), TEXT("Explosion in front of the camera, strength 0..1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UHoamatDestructionSubsystem* Own = World->GetSubsystem<UHoamatDestructionSubsystem>();
			const APlayerController* Player = World->GetFirstPlayerController();
			if (Own && Player && Player->PlayerCameraManager)
			{
				const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
				FHitResult Hit;
				const FVector Far = Eye + Player->PlayerCameraManager->GetCameraRotation().Vector() * 6000;
				Own->Explode(World->LineTraceSingleByChannel(Hit, Eye, Far, ECC_Visibility) ? Hit.ImpactPoint : Far, Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.4f, Player->GetPawn());
			}
		}));

	FAutoConsoleCommandWithWorld RepairHere(TEXT("Hoamat.Break.RepairAll"), TEXT("Everything is whole again"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UHoamatDestructionSubsystem* Own = World->GetSubsystem<UHoamatDestructionSubsystem>())
			{
				FBreakCore& Core = Own->GetCore();
				for (int32 i = 0; i < Core.NumSlots(); ++i)
				{
					if (Core.IsLive(i) && Core.Get(i).Stage > 0)
					{
						Own->RepairThing(Core.Get(i).Id);
					}
				}
				Own->Sweep();
			}
		}));

	FAutoConsoleCommandWithWorld CountHere(TEXT("Hoamat.Break.Count"), TEXT("How much there is, and what it costs"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UHoamatDestructionSubsystem* Own = World->GetSubsystem<UHoamatDestructionSubsystem>())
			{
				const FHoamatDestructionCounts Now = Own->GetCounts();
				UE_LOG(LogHoamatDestruction, Display, TEXT("%d things, %d instances, %d pieces move, %d lie, %d small, %d solid, %d broken, %.3f ms"), Now.Things, Now.Instances, Now.Active, Now.Resting, Now.Small, Now.Solid, Now.Broken, Now.Milliseconds);
			}
		}));
}

UHoamatDestructionSubsystem* UHoamatDestructionSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatDestructionSubsystem>() : nullptr;
}

bool UHoamatDestructionSubsystem::DoesSupportWorldType(const EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void UHoamatDestructionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const FString Folder = FPaths::ProjectContentDir() / TEXT("Hoamat/Destruction");
	FString Breakables, Places;
	FFileHelper::LoadFileToString(Breakables, *(Folder / TEXT("breakables.json")));
	FFileHelper::LoadFileToString(Places, *(Folder / TEXT("safe_places.json")));
	Data.Load(Breakables, Places);
	// kinds of other topics: Content/Hoamat/<Topic>/breakables_<topic>.json
	TArray<FString> More;
	IFileManager::Get().FindFilesRecursive(More, *(FPaths::ProjectContentDir() / TEXT("Hoamat")), TEXT("breakables_*.json"), true, false);
	More.Sort();
	for (const FString& File : More)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *File);
		Data.AddKinds(Text, FPaths::GetCleanFilename(File));
	}
	for (const FString& Line : Data.Problems)
	{
		UE_LOG(LogHoamatDestruction, Warning, TEXT("%s"), *Line);
	}
	Core.Init(Data);
}

void UHoamatDestructionSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(Added);
	FWorldDelegates::LevelRemovedFromWorld.Remove(Removed);
	Super::Deinitialize();
}

void UHoamatDestructionSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FActorSpawnParameters How;
	How.ObjectFlags |= RF_Transient;
	View = InWorld.SpawnActor<AHoamatDestructionView>(How);
	View->Init(*this);
	// things that were registered before the world began
	for (int32 i = 0; i < Core.NumSlots(); ++i)
	{
		if (Core.IsLive(i))
		{
			View->Show(i);
		}
	}
	Added = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UHoamatDestructionSubsystem::OnLevelAdded);
	Removed = FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &UHoamatDestructionSubsystem::OnLevelRemoved);
	for (ULevel* Level : InWorld.GetLevels())
	{
		OnLevelAdded(Level, &InWorld);
	}
	FString Folder;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatBreakStage="), Folder))
	{
		InWorld.SpawnActor<AHoamatBreakStage>()->PlayScenes(Folder);
	}
}

void UHoamatDestructionSubsystem::SetGame(IHoamatDestructionGame* InGame)
{
	Game = InGame;
	CompareAll();
}

// --- things

int32 UHoamatDestructionSubsystem::Register(FName Kind, const FVector& Foot, float Yaw, float Stretch)
{
	const int64 Id = Neighbour().MakeId(Kind, Foot);
	const int32 Before = Core.Num();
	const int32 Thing = Core.Add(Kind, Id, Foot / Cm, Yaw, Stretch);
	if (Thing == INDEX_NONE)
	{
		UE_LOG(LogHoamatDestruction, Warning, TEXT("No kind %s in breakables.json"), *Kind.ToString());
		return INDEX_NONE;
	}
	if (Core.Num() != Before)
	{
		uint8 Stage = 0;
		float Blow = 0;
		if (Neighbour().Recall(Id, Stage, Blow) && Stage > 0)
		{
			Core.Restore(Thing, Stage, Blow);
			LayDown(Thing);
		}
	}
	return Thing;
}

void UHoamatDestructionSubsystem::LayDown(int32 Thing)
{
	const FBreakKind& Kind = Core.KindOf(Thing);
	const FBreakThing& One = Core.Get(Thing);
	const double Long = Kind.Fall > 0 ? Kind.Fall : Kind.bKeepMesh ? Kind.Size.Z : 0;
	if (One.Stage != 2 || Kind.Broken != EBreakPose::Tilt || Long <= 0)
	{
		return;
	}
	// on rising ground or on a pavement it cannot lie flat. A flat thing only falls to one of its two sides.
	const float Blow = FMath::DegreesToRadians(One.BlowYaw - One.Yaw);
	const float Angle = FMath::DegreesToRadians(Kind.IsFlat() ? One.Yaw + (FMath::Sin(Blow) >= 0 ? 90 : -90) : One.BlowYaw);
	const FVector Foot = One.At * Cm, Up(0, 0, Long * Cm);
	const FVector Top = Foot + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * (Long * 0.8 * Cm);
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatDestruction), false, View);
	if (GetWorld()->LineTraceSingleByObjectType(Hit, Top + Up, Top - Up, FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		const double Rise = Hit.ImpactPoint.Z - Foot.Z - Kind.Pivot * Cm + (Kind.Fall > 0 ? 15 : 12);
		Core.SetLies(Thing, float(90 - FMath::RadiansToDegrees(FMath::Atan2(Rise, Long * 0.8 * Cm))));
	}
}

void UHoamatDestructionSubsystem::Join(int32 Thing)
{
	const FBreakKind& Kind = Core.KindOf(Thing);
	if (Kind.Slack == 0 && Kind.DownAfter == 0)
	{
		return;
	}
	const FBreakThing One = Core.Get(Thing);
	const float Angle = FMath::DegreesToRadians(One.Yaw);
	const FVector Half = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * (Kind.Size.X * One.Stretch / 2);
	TArray<int32> Near;
	for (const double Side : { 1.0, -1.0 })
	{
		const FVector End = One.At + Half * Side;
		Near.Reset();
		Core.Near(End, 0.4f, Near);
		for (const int32 Other : Near)
		{
			const FBreakThing& Next = Core.Get(Other);
			const FBreakKind& NextKind = Core.KindOf(Other);
			if (Other == Thing || NextKind.Repair != Kind.Repair || (NextKind.Slack == 0 && NextKind.DownAfter == 0) || FMath::Abs(Next.At.Z - One.At.Z) > 2.5)
			{
				continue;
			}
			// two rows side by side are not one: the ends have to meet
			const float NextAngle = FMath::DegreesToRadians(Next.Yaw);
			const FVector NextHalf = FVector(FMath::Cos(NextAngle), FMath::Sin(NextAngle), 0) * (NextKind.Size.X * Next.Stretch / 2);
			const double ToFront = FVector::Dist2D(Next.At + NextHalf, End), ToBack = FVector::Dist2D(Next.At - NextHalf, End);
			if (FMath::Min(ToFront, ToBack) < 0.7)
			{
				// the longer one says which way the row goes: posts at its end look back into it
				const bool bForward = Kind.Size.X >= NextKind.Size.X ? Side > 0 : ToBack < ToFront;
				bForward ? Core.Link(Thing, Other) : Core.Link(Other, Thing);
			}
		}
	}
}

int32 UHoamatDestructionSubsystem::AddThing(FName Kind, FVector Foot, float Yaw, float Stretch)
{
	const int32 Thing = Register(Kind, Foot, Yaw, Stretch);
	if (Thing != INDEX_NONE)
	{
		Join(Thing);
		if (View)
		{
			View->Show(Thing);
		}
	}
	return Thing;
}

TArray<int32> UHoamatDestructionSubsystem::AddRow(FName Kind, FName EndKind, FVector From, FVector To, bool bOnGround)
{
	TArray<int32> Out;
	const int32 Found = Data.FindKind(Kind);
	const FVector Way = (To - From).GetSafeNormal2D();
	const double Length = FVector::Dist2D(From, To);
	if (Found == INDEX_NONE || Length < 10)
	{
		return Out;
	}
	const double Section = Data.Kinds[Found].Size.X * Cm;
	const int32 Number = FMath::Max(1, FMath::RoundToInt32(Length / Section));
	const float Stretch = float(Length / Number / Section), Yaw = float(Way.Rotation().Yaw);
	const auto Foot = [&](double Along)
	{
		FVector At = From + (To - From) * (Along / Length);
		FHitResult Hit;
		if (bOnGround && GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 1500), At - FVector(0, 0, 3000), ECC_WorldStatic))
		{
			At.Z = Hit.ImpactPoint.Z;
		}
		return At;
	};
	const auto Put = [&](FName What, double Along, float Turn, float Wide)
	{
		const int32 Thing = Register(What, Foot(Along), Turn, Wide);
		if (Thing != INDEX_NONE)
		{
			if (Out.Num() > 0)
			{
				Core.Link(Out.Last(), Thing);
			}
			Out.Add(Thing);
			if (View)
			{
				View->Show(Thing);
			}
		}
	};
	if (!EndKind.IsNone())
	{
		Put(EndKind, -5, Yaw, 1);
	}
	for (int32 i = 0; i < Number; ++i)
	{
		Put(Kind, (i + 0.5) * Length / Number, Yaw, Stretch);
	}
	if (!EndKind.IsNone())
	{
		Put(EndKind, Length + 5, Yaw + 180, 1);
	}
	return Out;
}

void UHoamatDestructionSubsystem::PutOn(int32 Thing, int32 On)
{
	Core.PutOn(Thing, On);
}

void UHoamatDestructionSubsystem::SetCircuit(int32 Thing, int32 Circuit)
{
	Core.SetCircuit(Thing, Circuit);
}

void UHoamatDestructionSubsystem::RemoveThing(int32 Thing)
{
	Spans.Remove(Thing);
	if (Core.IsLive(Thing))
	{
		if (View)
		{
			View->Drop(Thing);
		}
		Core.Remove(Thing);
	}
}

// --- meshes of the maps

void UHoamatDestructionSubsystem::StackUp(const TArray<int32>& Things)
{
	TArray<int32> Near;
	for (const int32 Thing : Things)
	{
		if (!Core.IsLive(Thing) || Core.Get(Thing).Parent != INDEX_NONE || Core.KindOf(Thing).Mass > 60)
		{
			continue;
		}
		const FVector At = Core.Get(Thing).At;
		Near.Reset();
		Core.Near(At, 1.6f, Near);
		for (const int32 Below : Near)
		{
			const FBreakKind& Kind = Core.KindOf(Below);
			const FBreakThing& Table = Core.Get(Below);
			if (Below == Thing || Kind.bProtected || FMath::Abs(At.Z - Table.At.Z - Kind.Size.Z) > 0.06)
			{
				continue;
			}
			const FVector In = FRotator(0, Table.Yaw, 0).UnrotateVector(At - Table.At);
			if (FMath::Abs(In.X) < Kind.Size.X * Table.Stretch / 2 && FMath::Abs(In.Y) < Kind.Size.Y / 2)
			{
				Core.PutOn(Thing, Below);
				break;
			}
		}
	}
}

void UHoamatDestructionSubsystem::TieSpans()
{
	if (Spans.Num() == 0)
	{
		return;
	}
	TMap<FIntPoint, int32> Masts;
	for (int32 i = 0; i < Core.NumSlots(); ++i)
	{
		if (Core.IsLive(i) && Core.KindOf(i).CarriesWires())
		{
			Masts.Add(FIntPoint(FMath::FloorToInt32(Core.Get(i).At.X / 2), FMath::FloorToInt32(Core.Get(i).At.Y / 2)), i);
		}
	}
	for (TPair<int32, FSpan>& Span : Spans)
	{
		for (const bool bEnd : { false, true })
		{
			int32& Tied = bEnd ? Span.Value.End : Span.Value.Start;
			if (Tied != INDEX_NONE && Core.IsLive(Tied) && Core.KindOf(Tied).CarriesWires())
			{
				continue;
			}
			Tied = INDEX_NONE;
			const FVector At = (bEnd ? Span.Value.To : Span.Value.From) / Cm;
			for (int32 X = -1; X <= 1; ++X)
			{
				for (int32 Y = -1; Y <= 1; ++Y)
				{
					const int32* Found = Masts.Find(FIntPoint(FMath::FloorToInt32(At.X / 2) + X, FMath::FloorToInt32(At.Y / 2) + Y));
					if (Found && FVector::Dist2D(Core.Get(*Found).At, At) < 1.5)
					{
						Tied = *Found;
					}
				}
			}
			// a mast that lay already when the world was loaded
			if (Tied != INDEX_NONE && Core.Get(Tied).Stage == 2 && Core.Get(Span.Key).Stage < 2)
			{
				Torn.Add(Span.Key);
			}
		}
	}
}

int32 UHoamatDestructionSubsystem::AdoptMesh(UStaticMeshComponent* Mesh, TArray<TPair<UStaticMeshComponent*, int32>>& With)
{
	const FBreakMesh* Entry = Mesh->GetStaticMesh() ? Data.FindMesh(Mesh->GetStaticMesh()->GetName()) : nullptr;
	if (!Entry)
	{
		return 0;
	}
	UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(Mesh);
	const int32 Number = Many ? Many->GetInstanceCount() : 1;
	TArray<int32>& Own = OfLevel.FindOrAdd(Mesh->GetComponentLevel());
	int32 Sum = 0;
	for (int32 i = 0; i < Number; ++i)
	{
		const int32 Item = Many ? i : INDEX_NONE;
		if (Entry->bWith)
		{
			With.Add({ Mesh, Item });
			continue;
		}
		FTransform At = Mesh->GetComponentTransform();
		if (Many)
		{
			Many->GetInstanceTransform(i, At, true);
		}
		const FVector Origin = At.GetLocation() + FVector(0, 0, Entry->Up * Cm);
		FVector Foot = Origin, Half = FVector::ZeroVector;
		float Stretch = 1;
		if (Entry->bAlong)
		{
			const bool bAlongY = FMath::IsNearlyEqual(FMath::Abs(Entry->Yaw), 90.f, 1.f);
			Stretch = float(bAlongY ? At.GetScale3D().Y : At.GetScale3D().X);
			Half = At.GetUnitAxis(bAlongY ? EAxis::Y : EAxis::X) * (Data.Kinds[Data.FindKind(Entry->Kind)].Size.X * 0.5 * Stretch * Cm);
			Foot = Entry->bMiddle ? Origin : Origin + Half;
		}
		const int32 Thing = Register(Entry->Kind, Foot, float(At.Rotator().Yaw) + Entry->Yaw, Stretch);
		if (Thing != INDEX_NONE && Entry->bAlong)
		{
			Spans.Add(Thing, { Foot - Half, Foot + Half });
		}
		if (Thing != INDEX_NONE)
		{
			Join(Thing);
			View->SetOutside(Thing, Mesh, Item);
			View->Show(Thing);
			Own.Add(Thing);
			Sum += 1;
		}
	}
	return Sum;
}

void UHoamatDestructionSubsystem::AdoptWith(const TArray<TPair<UStaticMeshComponent*, int32>>& With)
{
	TArray<int32> Near;
	for (const TPair<UStaticMeshComponent*, int32>& One : With)
	{
		FTransform At = One.Key->GetComponentTransform();
		if (One.Value != INDEX_NONE)
		{
			CastChecked<UInstancedStaticMeshComponent>(One.Key)->GetInstanceTransform(One.Value, At, true);
		}
		const FBreakMesh* Entry = Data.FindMesh(One.Key->GetStaticMesh()->GetName());
		const float Reach = Entry && Entry->Reach > 0 ? Entry->Reach : 0.1f;
		Near.Reset();
		Core.Near(At.GetLocation() / Cm, Reach, Near);
		int32 Best = INDEX_NONE;
		double Closest = Reach;
		for (const int32 Thing : Near)
		{
			const double Away = FVector::Dist(Core.Get(Thing).At, At.GetLocation() / Cm);
			if (Away < Closest && (!Entry || Entry->Reach == 0 || Core.KindOf(Thing).Id == Entry->Kind))
			{
				Closest = Away;
				Best = Thing;
			}
		}
		if (Best != INDEX_NONE)
		{
			View->SetOutside(Best, One.Key, One.Value);
			View->Show(Best);
		}
	}
}

int32 UHoamatDestructionSubsystem::Adopt(AActor* Actor)
{
	int32 Sum = 0;
	if (Actor && View && Actor != View)
	{
		TArray<TPair<UStaticMeshComponent*, int32>> With;
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Actor);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			Sum += AdoptMesh(Mesh, With);
		}
		AdoptWith(With);
		TieSpans();
		StackUp(OfLevel.FindOrAdd(Actor->GetLevel()));
	}
	return Sum;
}

void UHoamatDestructionSubsystem::OnLevelAdded(ULevel* Level, UWorld* InWorld)
{
	if (!Level || InWorld != GetWorld() || !View)
	{
		return;
	}
	const double Begin = FPlatformTime::Seconds();
	TArray<TPair<UStaticMeshComponent*, int32>> With;
	int32 Sum = 0;
	TArray<TWeakObjectPtr<USpotLightComponent>> Found;
	for (AActor* Actor : Level->Actors)
	{
		if (!Actor || Actor == View)
		{
			continue;
		}
		if (Actor->ActorHasTag(TEXT("HoamatProps")))
		{
			TInlineComponentArray<USpotLightComponent*> Lights(Actor);
			for (USpotLightComponent* Light : Lights)
			{
				Found.Add(Light);
				// a level that was away for a while comes back as it was, but its lamps may be whole again by now
				if (Light->bHiddenInGame)
				{
					Light->SetHiddenInGame(false);
				}
			}
		}
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Actor);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			Sum += AdoptMesh(Mesh, With);
		}
	}
	AdoptWith(With);
	TieSpans();
	if (Found.Num() > 0)
	{
		LightsOf.Add(Level, MoveTemp(Found));
	}
	// the light of a lamp may be in another level than its post
	if (Sum > 0 || LightsOf.Contains(Level))
	{
		SwitchLights();
	}
	if (Sum > 0)
	{
		StackUp(OfLevel.FindOrAdd(Level));
		UE_LOG(LogHoamatDestruction, Log, TEXT("%s: %d things can break, %.1f ms"), *Level->GetOutermost()->GetName(), Sum, (FPlatformTime::Seconds() - Begin) * 1000);
	}
}

void UHoamatDestructionSubsystem::OnLevelRemoved(ULevel* Level, UWorld* InWorld)
{
	if (InWorld == GetWorld())
	{
		LightsOf.Remove(Level);
	}
	TArray<int32> Own;
	if (InWorld == GetWorld() && OfLevel.RemoveAndCopyValue(Level, Own))
	{
		for (const int32 Thing : Own)
		{
			RemoveThing(Thing);
		}
	}
}

void UHoamatDestructionSubsystem::SwitchLights()
{
	for (int32 i = 0; i < Core.NumSlots(); ++i)
	{
		if (Core.IsLive(i) && Core.KindOf(i).bLamp && !Core.IsLit(i))
		{
			SwitchLight(i);
		}
	}
}

void UHoamatDestructionSubsystem::SwitchLight(int32 Thing)
{
	// at the head of the lamp, and on an arm not far beside the post
	const FVector Foot = Core.Get(Thing).At * Cm;
	const bool bLit = Core.IsLit(Thing);
	for (const TPair<TObjectKey<ULevel>, TArray<TWeakObjectPtr<USpotLightComponent>>>& Level : LightsOf)
	{
		for (const TWeakObjectPtr<USpotLightComponent>& One : Level.Value)
		{
			USpotLightComponent* Light = One.Get();
			if (Light && FVector::DistSquared2D(Light->GetComponentLocation(), Foot) < FMath::Square(130.0) && FMath::Abs(Light->GetComponentLocation().Z - Foot.Z - 550) < 350)
			{
				// not SetVisibility: the sky turns all lamps on and off with that
				Light->SetHiddenInGame(!bLit);
			}
		}
	}
}

// --- breaking

bool UHoamatDestructionSubsystem::IsPlayer(const AActor* Actor) const
{
	const APawn* Pawn = Cast<APawn>(Actor);
	if (!Pawn && Actor)
	{
		Pawn = Actor->GetInstigator();
	}
	return Pawn && Pawn->IsPlayerControlled();
}

bool UHoamatDestructionSubsystem::HitAt(FVector Place, FVector Direction, float Kilonewtons, float Kilojoules, AActor* By)
{
	const int32 Thing = FindThing(Place, 35);
	if (Thing != INDEX_NONE)
	{
		HitThing(Thing, Place, Direction, Kilonewtons, Kilojoules, By);
	}
	return Thing != INDEX_NONE;
}

void UHoamatDestructionSubsystem::HitThing(int32 Thing, const FVector& Place, const FVector& Direction, float Kilonewtons, float Kilojoules, AActor* By)
{
	FBreakBlow Blow;
	Blow.At = Place / Cm;
	Blow.Dir = Direction.GetSafeNormal2D();
	Blow.Speed = 2.5f + FMath::Sqrt(Kilojoules) * 4;
	Blow.Force = Kilonewtons;
	Blow.Energy = Kilojoules;
	Blow.Cause = TEXT("Blow");
	Blow.bPlayer = IsPlayer(By);
	Culprit = By;
	Core.Hit(Thing, Blow);
}

void UHoamatDestructionSubsystem::Struck(const FHitResult& Hit, bool bShoved, AActor* By)
{
	if (!View || !Hit.GetComponent())
	{
		return;
	}
	const bool bOwnBox = Hit.GetActor() == View;
	const int32 Thing = View->ThingOf(Hit.GetComponent(), Hit.Item);
	// a blow on one of the own boxes has arrived as damage already
	if (Thing != INDEX_NONE && (!bOwnBox || bShoved))
	{
		HitThing(Thing, Hit.ImpactPoint, Hit.TraceEnd - Hit.TraceStart, bShoved ? 0.7f : 1.2f, 0.12f, By);
	}
}

void UHoamatDestructionSubsystem::Explode(FVector Place, float Strength, AActor* By)
{
	Culprit = By;
	Core.Explode(Place / Cm, Strength, IsPlayer(By));
	if (View)
	{
		View->Blast(Place / Cm, FMath::Clamp(Strength, 0.f, 1.f));
	}
	if (UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(this))
	{
		Fire->Ignite(Place, Strength, By);
	}
}

FVector UHoamatDestructionSubsystem::Viewer() const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return FVector::ZeroVector;
	}
	return Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : Player->GetPawn() ? Player->GetPawn()->GetActorLocation() : FVector::ZeroVector;
}

TArray<FVector> UHoamatDestructionSubsystem::GetJets() const
{
	TArray<FVector> Out;
	for (const TPair<int32, FVector>& Jet : View ? View->GetWater() : TArray<TPair<int32, FVector>>())
	{
		Out.Add(Jet.Value);
	}
	return Out;
}

void UHoamatDestructionSubsystem::EachVehicle(TFunctionRef<void(AActor*, const FVector&)> Do) const
{
	for (const FMoverKnown& Mover : Movers)
	{
		const UPrimitiveComponent* Body = Mover.Body.Get();
		if (Body && Mover.bVehicle)
		{
			Do(Body->GetOwner(), Body->GetComponentLocation());
		}
	}
}

void UHoamatDestructionSubsystem::FindMovers()
{
	Movers.Reset();
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Middle = Player && Player->GetPawn() ? Player->GetPawn()->GetActorLocation() : Viewer();
	FCollisionObjectQueryParams Kinds;
	Kinds.AddObjectTypesToQuery(ECC_Vehicle);
	Kinds.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatDestruction), false);
	Query.AddIgnoredActor(View);
	TArray<FOverlapResult> Found;
	GetWorld()->OverlapMultiByObjectType(Found, Middle, FQuat::Identity, Kinds, FCollisionShape::MakeSphere(float(MoverReach * Cm)), Query);
	TSet<UPrimitiveComponent*> Known;
	const APawn* Own = Player ? Player->GetPawn() : nullptr;
	if (UPrimitiveComponent* Body = Own ? Cast<UPrimitiveComponent>(Own->GetRootComponent()) : nullptr)
	{
		Known.Add(Body);
	}
	for (const FOverlapResult& One : Found)
	{
		if (One.GetComponent())
		{
			Known.Add(One.GetComponent());
		}
	}
	// the vehicle of the player first, then the vehicles from near to far, so also what he pulls, then what flies about
	TArray<TPair<double, UPrimitiveComponent*>> Order;
	for (UPrimitiveComponent* Body : Known)
	{
		if (Body->IsSimulatingPhysics())
		{
			const double Far = FVector::Dist(Body->GetComponentLocation(), Middle);
			Order.Add({ Own && Body->GetOwner() == Own ? -1 : Body->GetCollisionObjectType() == ECC_Vehicle ? Far : Far + 1e6, Body });
		}
	}
	Order.Sort([](const TPair<double, UPrimitiveComponent*>& A, const TPair<double, UPrimitiveComponent*>& B) { return A.Key < B.Key; });
	for (int32 i = 0; i < FMath::Min(Order.Num(), MaxMovers); ++i)
	{
		UPrimitiveComponent* Body = Order[i].Value;
		const FBox Box = Body->CalcLocalBounds().GetBox();
		FMoverKnown Mover;
		Mover.Body = Body;
		Mover.Half = Box.GetExtent() * Body->GetComponentScale().GetAbs();
		Mover.Middle = Box.GetCenter();
		Mover.bVehicle = Body->GetCollisionObjectType() == ECC_Vehicle;
		Movers.Add(Mover);
	}
	for (auto It = Speeds.CreateIterator(); It; ++It)
	{
		if (!It.Key().ResolveObjectPtr())
		{
			It.RemoveCurrent();
		}
	}
}

void UHoamatDestructionSubsystem::DriveMovers(float DeltaSeconds)
{
	TArray<FBreakContact> Contacts;
	Drives += 1;
	for (const FMoverKnown& Known : Movers)
	{
		UPrimitiveComponent* Body = Known.Body.Get();
		if (!Body || !Body->IsSimulatingPhysics())
		{
			continue;
		}
		FVector Velocity = Body->GetPhysicsLinearVelocity();
		// after a long frame physics may have met a thing first: it is asked again with the speed from before the crash
		FSpeed& Last = Speeds.FindOrAdd(Body);
		const FVector After = Velocity, Place = Body->GetComponentLocation();
		// not one that was put somewhere else
		const bool bCrashed = Last.Drive == Drives - 1 && Last.Velocity.Size2D() - After.Size2D() > FMath::Max(150.0, 3000.0 * DeltaSeconds)
			&& FVector::Dist(Place, Last.At) < Last.Velocity.Size() * DeltaSeconds * 1.2 + 20;
		if (bCrashed)
		{
			Velocity = Last.Velocity;
		}
		Last = { After, Place, Drives };
		bool bLeans = false;
		if (Velocity.SizeSquared2D() < FMath::Square(60.0))
		{
			const AHoamatBreakDummy* Dummy = Cast<AHoamatBreakDummy>(Body->GetOwner());
			const float Throttle = !Known.bVehicle ? 0 : Dummy ? (Dummy->Kilonewtons > 0 ? 1.f : 0.f) : Neighbour().Throttle(Body->GetOwner());
			if (FMath::Abs(Throttle) > 0.3f)
			{
				bLeans = true;
				Velocity = Body->GetForwardVector() * (Throttle > 0 ? 60 : -60);
			}
			else if (Velocity.SizeSquared2D() < FMath::Square(25.0))
			{
				continue;
			}
		}
		FBreakMover Mover;
		Mover.Key = int32(Body->GetUniqueID());
		Mover.At = Body->GetComponentTransform().TransformPosition(Known.Middle) / Cm;
		Mover.Yaw = float(Body->GetComponentRotation().Yaw);
		Mover.Half = Known.Half / Cm;
		// on a slope the upper or the lower edge goes ahead of the middle of the front
		const double Lean = FMath::Abs(Body->GetForwardVector().Z);
		Mover.Half.X = Mover.Half.X * FMath::Sqrt(1 - FMath::Min(1.0, Lean * Lean)) + Mover.Half.Z * Lean;
		Mover.Velocity = Velocity / Cm;
		Mover.Mass = Body->GetMass();
		if (Known.bVehicle)
		{
			Mover.Cause = TEXT("Vehicle");
			// what the tyres can push, and what its front stands
			Mover.Push = 0.45f * Mover.Mass * 9.81f / 1000;
			Mover.Crush = FMath::Clamp(0.17f * Mover.Mass, 60.f, 650.f);
		}
		else
		{
			Mover.Cause = TEXT("Thrown");
			Mover.Crush = 60;
			Mover.Stiff = 3000;
		}
		AActor* Actor = Body->GetOwner();
		Mover.bPlayer = IsPlayer(Actor);
		Contacts.Reset();
		const int32 Before = Core.News.Num();
		Core.Drive(Mover, DeltaSeconds, Contacts);
		if (Contacts.Num() == 0)
		{
			continue;
		}
		if (Core.News.Num() != Before)
		{
			Culprit = Actor;
		}
		if (bCrashed)
		{
			// what gives way does not stop it like a wall
			if (!Contacts.ContainsByPredicate([](const FBreakContact& Contact) { return !Contact.bHeld; }) || Contacts.ContainsByPredicate([](const FBreakContact& Contact) { return Contact.bHeld; }))
			{
				continue;
			}
			Body->SetPhysicsLinearVelocity(FVector(Velocity.X, Velocity.Y, After.Z));
		}
		if (!bLeans)
		{
			Last.Velocity = Mover.Velocity * Cm;
		}
		const FVector Middle = Body->GetCenterOfMass();
		for (const FBreakContact& Contact : Contacts)
		{
			if (Contact.bHeld)
			{
				continue;
			}
			// it must be gone before physics comes to it
			if (Core.Get(Contact.Thing).Stage == 2)
			{
				View->NoLongerSolid(Contact.Thing);
				View->Show(Contact.Thing);
			}
			if (bLeans)
			{
				continue;
			}
			// beside the middle the blow also turns the vehicle, but not as much as if it were stiff, and it does not lift it
			FVector At = FMath::Lerp(Middle, Contact.At * Cm, 0.3);
			At.Z = Middle.Z;
			Body->AddImpulseAtLocation(-Contact.Dir * (Mover.Mass * Contact.Lost / 3.6f * Cm), At);
			if (Known.bVehicle && Contact.Lost > 1.5f)
			{
				Neighbour().VehicleHit(Actor, Contact.At * Cm, -Contact.Dir, Contact.Lost);
			}
		}
	}
}

void UHoamatDestructionSubsystem::PassNews()
{
	const FVector Eye = Viewer() / Cm;
	int32 Sounds = 0;
	float Widest = 0;
	FVector Where = FVector::ZeroVector;
	// what is told may call back, so the list is taken first
	const TArray<FBreakNews> All = MoveTemp(Core.News);
	Core.News.Reset();
	for (const FBreakNews& One : All)
	{
		if (!Core.IsLive(One.Thing))
		{
			continue;
		}
		const FBreakThing Thing = Core.Get(One.Thing);
		const FBreakKind& Kind = Core.KindOf(One.Thing);
		const FVector Place = Thing.At * Cm;
		const float Distance = float(FVector::Dist(Thing.At, Eye));
		const auto Sound = [&](FName Material, float Strength)
		{
			if (Distance < 250 && Sounds < SoundsPerFrame)
			{
				Sounds += 1;
				Neighbour().PlayImpact(Material, One.At * Cm, Strength);
			}
		};
		switch (One.What)
		{
		case EBreakNews::Stage:
		{
			if (Kind.Explodes > 0 && One.Stage == 2)
			{
				Later.Add({ Place + FVector(0, 0, 30), Kind.Explodes, true });
			}
			if (Kind.Fire > 0 && One.Old == 0 && One.Cause != TEXT("Fire"))
			{
				Later.Add({ Place + FVector(0, 0, 30), 0.8f, false });
			}
			if (One.Stage == 2 && Spans.Num() > 0 && Kind.CarriesWires())
			{
				for (const TPair<int32, FSpan>& Span : Spans)
				{
					if (Span.Value.Start == One.Thing || Span.Value.End == One.Thing)
					{
						Torn.Add(Span.Key);
					}
				}
			}
			if (One.Stage == 2)
			{
				NumBroken += 1;
				View->NoLongerSolid(One.Thing);
				LayDown(One.Thing);
			}
			View->Show(One.Thing);
			View->SpawnPieces(One.Thing, One, Distance);
			View->ThrowSmall(One.Thing, One, One.Stage == 2 ? (One.Old == 1 ? 0.7f : 1.f) : One.Cause == TEXT("Pull") ? 0.12f : 0.4f, Distance);
			Sound(Kind.Material, One.Cause == TEXT("Pull") ? One.Strength * 0.4f : One.Strength);
			const bool bCrew = One.Stage == 2 && !Kind.Repair.IsNone();
			Neighbour().Remember(Thing.Id, Place, One.Stage, Thing.BlowYaw, bCrew);
			if (bCrew)
			{
				Neighbour().Broken(Kind.Repair, Thing.Id, Place, One.bPlayer);
			}
			if (Kind.Danger > Widest && One.Cause != TEXT("Pull"))
			{
				Widest = Kind.Danger;
				Where = Place;
			}
			OnBroke.Broadcast(Kind.Id, Thing.Id, Place, One.Stage, One.bPlayer);
			break;
		}
		case EBreakNews::Knock:
			Sound(Kind.Material, One.Strength);
			View->ThrowSmall(One.Thing, One, 0.1f, Distance);
			break;
		case EBreakNews::Thud:
			Sound(Kind.Material, One.Strength);
			View->ThrowSmall(One.Thing, One, 0.5f, Distance);
			break;
		case EBreakNews::Repaired:
			View->Show(One.Thing);
			OnBroke.Broadcast(Kind.Id, Thing.Id, Place, 0, false);
			break;
		case EBreakNews::Burnt:
			View->Show(One.Thing);
			Neighbour().Remember(Thing.Id, Place, 3, Thing.BlowYaw, !Kind.Repair.IsNone());
			OnBroke.Broadcast(Kind.Id, Thing.Id, Place, 3, One.bPlayer);
			break;
		case EBreakNews::Dark:
		case EBreakNews::Light:
			SwitchLight(One.Thing);
			Neighbour().LampChanged(Thing.Id, Place, One.What == EBreakNews::Light);
			break;
		case EBreakNews::WaterOn:
		case EBreakNews::WaterOff:
			View->SetWater(One.Thing, One.What == EBreakNews::WaterOn);
			Neighbour().PlayLasting(FName(*FString::Printf(TEXT("Break%lld"), Thing.Id)), TEXT("Fountain"), Place, One.What == EBreakNews::WaterOn);
			break;
		}
	}
	if (Widest > 0)
	{
		Neighbour().Danger(Where, Widest * Cm, Culprit.Get());
	}
}

void UHoamatDestructionSubsystem::Tick(float DeltaSeconds)
{
	const double Begin = FPlatformTime::Seconds();
	SinceMovers += DeltaSeconds;
	if (SinceMovers > 0.12f)
	{
		SinceMovers = 0;
		FindMovers();
	}
	DriveMovers(DeltaSeconds);
	const TArray<int32> Wires = MoveTemp(Torn);
	Torn.Reset();
	for (const int32 Wire : Wires)
	{
		if (Core.IsLive(Wire) && Core.Get(Wire).Stage < 2)
		{
			const FBreakKind& Kind = Core.KindOf(Wire);
			HitThing(Wire, Core.Get(Wire).At * Cm, FVector(0, 0, -1), 4 * Kind.Force, 4 * Kind.Energy, Culprit.Get());
		}
	}
	const TArray<FLater> Now = MoveTemp(Later);
	Later.Reset();
	for (const FLater& One : Now)
	{
		if (One.bExplodes)
		{
			Neighbour().PlayExplosion(One.Place, One.Strength);
			Neighbour().Danger(One.Place, 6000, Culprit.Get());
			Explode(One.Place, One.Strength, Culprit.Get());
		}
		else if (UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(this))
		{
			Fire->Ignite(One.Place, One.Strength, Culprit.Get());
		}
	}
	Core.Tick(DeltaSeconds);
	PassNews();

	SinceSolid += DeltaSeconds;
	if (SinceSolid > 0.1f)
	{
		SinceSolid = 0;
		TArray<TPair<FVector, float>> Around;
		const APlayerController* Player = GetWorld()->GetFirstPlayerController();
		if (Player && Player->GetPawn())
		{
			Around.Add({ Player->GetPawn()->GetActorLocation() / Cm, 7.f });
		}
		for (const FMoverKnown& Mover : Movers)
		{
			if (const UPrimitiveComponent* Body = Mover.Body.Get())
			{
				const FVector Velocity = Body->GetPhysicsLinearVelocity() / Cm;
				const float Speed = float(Velocity.Size2D());
				if (Mover.bVehicle || Speed > 1)
				{
					// where it will be until the boxes are placed again
					Around.Add({ Body->GetComponentLocation() / Cm + Velocity * 0.2, float(Mover.Half.Size2D() / Cm) + 1.5f + Speed * 0.25f });
				}
			}
		}
		View->MakeSolid(Around);
	}
	View->Animate(DeltaSeconds);
	LastMilliseconds = float((FPlatformTime::Seconds() - Begin) * 1000);
}

// --- over time

void UHoamatDestructionSubsystem::RepairThing(int64 Id)
{
	Neighbour().Forget(Id);
	const int32 Thing = Core.FindById(Id);
	if (Thing == INDEX_NONE)
	{
		OnBroke.Broadcast(NAME_None, Id, FVector::ZeroVector, 0, false);
		return;
	}
	const int32 Before = Core.News.Num();
	Core.Repair(Thing);
	// what came back with it is whole for the damage list, too
	for (int32 i = Before; i < Core.News.Num(); ++i)
	{
		if (Core.News[i].What == EBreakNews::Repaired && Core.News[i].Thing != Thing)
		{
			Neighbour().Forget(Core.Get(Core.News[i].Thing).Id);
		}
	}
}

void UHoamatDestructionSubsystem::CompareAll()
{
	if (View)
	{
		View->Sweep();
	}
	Core.News.Reset();
	for (int32 i = 0; i < Core.NumSlots(); ++i)
	{
		if (!Core.IsLive(i))
		{
			continue;
		}
		uint8 Stage = 0;
		float Yaw = 0;
		Neighbour().Recall(Core.Get(i).Id, Stage, Yaw);
		if (Stage != Core.Get(i).Saved())
		{
			Core.Restore(i, Stage, Yaw);
			LayDown(i);
			if (View)
			{
				View->NoLongerSolid(i);
				View->SetWater(i, false);
				View->Show(i);
			}
			if (Core.KindOf(i).bLamp)
			{
				SwitchLight(i);
			}
		}
	}
	OnCompared.Broadcast();
}

void UHoamatDestructionSubsystem::Sweep()
{
	if (View)
	{
		View->Sweep();
	}
}

// --- looking

int32 UHoamatDestructionSubsystem::FindThing(FVector Place, float Radius) const
{
	TArray<int32> Near;
	const FVector At = Place / Cm;
	const_cast<FBreakCore&>(Core).Near(At, Radius / float(Cm), Near);
	int32 Best = INDEX_NONE;
	double Closest = UE_BIG_NUMBER;
	for (const int32 Thing : Near)
	{
		const FBreakThing& One = Core.Get(Thing);
		const double Height = Core.KindOf(Thing).Size.Z;
		const double Off = FMath::Max3(0.0, One.At.Z - At.Z, At.Z - One.At.Z - Height);
		const double Distance = FVector::DistSquared2D(One.At, At) + 9 * Off * Off + (One.Stage == 2 ? 4 : 0);
		if (Off < Radius / Cm + 0.2 && Distance < Closest)
		{
			Closest = Distance;
			Best = Thing;
		}
	}
	return Best;
}

int32 UHoamatDestructionSubsystem::GetStage(int32 Thing) const
{
	return Core.IsLive(Thing) ? Core.Get(Thing).Stage : INDEX_NONE;
}

int32 UHoamatDestructionSubsystem::NumHanging() const
{
	return View ? View->NumHanging() : 0;
}

FHoamatDestructionCounts UHoamatDestructionSubsystem::GetCounts() const
{
	FHoamatDestructionCounts Out;
	Out.Things = Core.Num();
	Out.Broken = NumBroken;
	Out.Milliseconds = LastMilliseconds;
	if (View)
	{
		Out.Instances = View->NumInstances();
		Out.Active = View->NumActive();
		Out.Resting = View->NumResting();
		Out.Small = View->NumSmall();
		Out.Solid = View->NumSolid();
	}
	return Out;
}
