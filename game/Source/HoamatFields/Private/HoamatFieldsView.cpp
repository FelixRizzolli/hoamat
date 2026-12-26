#include "HoamatFieldsView.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformTime.h"
#include "HoamatFieldsCards.h"
#include "HoamatFieldsSubsystem.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Landscape.h"
#include "LandscapeProxy.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "StaticMeshResources.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogHoamatFields, Log, All);

namespace
{
	constexpr double Cm = 100;
	constexpr int32 Window = 4;

	TAutoConsoleVariable<int32> CVarStandIns(TEXT("Hoamat.Fields.StandIns"), 0, TEXT("What shows plants without a mesh: 0 nothing, 1 boxes for rows and posts, 2 also for trees. Before the map starts."));
	TAutoConsoleVariable<int32> CVarDetail(TEXT("Hoamat.Fields.Detail"), 2, TEXT("How far real plants and posts are drawn: 2 full, 1 less, 0 least. Before the map starts."));
	const TCHAR* const PlantFolder = TEXT("/Game/Hoamat/World/Plants/Meshes/");

	/** For slower graphics cards: cards take over earlier, posts end earlier. Cards and strips stay as far as before. */
	void Lighten(FFieldsCatalog& Catalog, int32 Detail)
	{
		if (Detail >= 2)
		{
			return;
		}
		FFieldsRings& Rings = Catalog.Rings;
		const bool bLeast = Detail <= 0;
		Rings.Solid = FMath::Min(Rings.Solid, bLeast ? 70.f : 100.f);
		Rings.SolidLeave = FMath::Min(Rings.SolidLeave, bLeast ? 85.f : 120.f);
		Rings.Near = FMath::Min(Rings.Near, bLeast ? 85.f : 120.f);
		Rings.NearLeave = FMath::Min(Rings.NearLeave, bLeast ? 100.f : 140.f);
		for (FFieldsType& Type : Catalog.Types)
		{
			Type.Far *= bLeast ? 0.35f : 0.6f;
		}
	}

	/** For a new season while the game runs */
	constexpr double DressMilliseconds = 0.7;
	constexpr int32 FilesPerFrame = 12;
	constexpr double SlowSeconds = 0.004;

	FString DataFolder() { return FPaths::ProjectContentDir() / TEXT("Hoamat/Fields/"); }

	int32 KeyOf(int32 Type, int32 Swap) { return Type * 8 + Swap + 1; }

	bool ReadPart(const FString& File, int64 At, int64 Size, TArray<uint8>& Out)
	{
		TUniquePtr<IFileHandle> Handle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File));
		Out.SetNumUninitialized(int32(Size));
		return Handle && Handle->Seek(At) && Handle->Read(Out.GetData(), Size);
	}

	bool Unpack(const TArray<uint8>& Packed, uint32 Full, TArray<uint8>& Out)
	{
		Out.SetNumUninitialized(int32(Full));
		return Full == 0 || FCompression::UncompressMemory(NAME_Zlib, Out.GetData(), Full, Packed.GetData(), Packed.Num());
	}

	template <class T>
	T* LoadIfThere(const TCHAR* Package)
	{
		return FPackageName::DoesPackageExist(Package) ? LoadObject<T>(nullptr, *(FString(Package) + TEXT(".") + FPackageName::GetShortName(Package))) : nullptr;
	}

	/** The cube of the engine in the size of the type */
	FTransform StandInFor(const FFieldsType& Type)
	{
		FVector Size(0.12, 0.12, 2.1);
		double Up = 0;
		switch (Type.Role)
		{
		case EFieldsRole::Plants:
			Size = FVector(Type.Length, Type.Width, Type.Height * 0.75);
			Up = Type.Height * 0.25;
			break;
		case EFieldsRole::Gate:
			Size = FVector(3.6, 0.08, 1.2);
			break;
		case EFieldsRole::Tree:
		case EFieldsRole::Shrub:
			Size = FVector(Type.Width * 0.6, Type.Width * 0.6, Type.Height);
			break;
		default:
			break;
		}
		return FTransform(FQuat::Identity, FVector(0, 0, (Up + Size.Z / 2) * Cm), Size);
	}

	/** Reads the points of a card mesh back. Needs bAllowCPUAccess in a packaged game. */
	/** Far cards wear another material in winter and spring; evergreens have none and keep theirs. Row of names: winter, spring */
	const TCHAR* const FarEndings[2][2] = { { TEXT("_Winter"), TEXT("_Bare") }, { TEXT("_Spring"), TEXT("_Blossom") } };

	FString FarMaterial(const FString& Name, int32 Dress, int32 Way, bool bTop)
	{
		const FString Asset = TEXT("MI_") + Name + TEXT("_Far") + FarEndings[Dress][Way] + (bTop ? TEXT("_Top") : TEXT(""));
		return FString(TEXT("/Game/Hoamat/World/Plants/Materials/")) + Asset;
	}

	/** SM_VineRow_Old_B -> SM_VineRow_ */
	FString FamilyOf(const FString& Name)
	{
		const int32 First = Name.Find(TEXT("_"));
		const int32 Second = First == INDEX_NONE ? INDEX_NONE : Name.Find(TEXT("_"), ESearchCase::CaseSensitive, ESearchDir::FromStart, First + 1);
		return Second == INDEX_NONE ? Name : Name.Left(Second + 1);
	}

	using FCardMaterials = TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>>;

	/** The far material of the plants with our own shading: dark between the rows, every field in its own tone. Without it the plant's own one. */
	UMaterialInterface* CardMaterial(UMaterialInterface* Of, UObject* Outer, FCardMaterials& Made)
	{
		if (const TObjectPtr<UMaterialInterface>* Old = Made.Find(Of))
		{
			return *Old;
		}
		UMaterialInterface* Parent = Of ? LoadIfThere<UMaterialInterface>(TEXT("/Game/Hoamat/Fields/M_FieldCards")) : nullptr;
		if (!Parent)
		{
			return Of;
		}
		UMaterialInstanceDynamic* New = UMaterialInstanceDynamic::Create(Parent, Outer);
		for (const TCHAR* Name : { TEXT("TexA"), TEXT("TexB"), TEXT("TexC") })
		{
			UTexture* Texture = nullptr;
			if (Of->GetTextureParameterValue(FHashedMaterialParameterInfo(Name), Texture) && Texture)
			{
				New->SetTextureParameterValue(Name, Texture);
			}
		}
		for (const TCHAR* Name : { TEXT("TintA"), TEXT("TintB"), TEXT("TintC") })
		{
			FLinearColor Colour;
			if (Of->GetVectorParameterValue(FHashedMaterialParameterInfo(Name), Colour))
			{
				New->SetVectorParameterValue(Name, Colour);
			}
		}
		for (const TCHAR* Name : { TEXT("From"), TEXT("To"), TEXT("Top"), TEXT("Cut"), TEXT("CutFar") })
		{
			float Value = 0;
			if (Of->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), Value))
			{
				New->SetScalarParameterValue(Name, Value);
			}
		}
		Made.Add(Of, New);
		return New;
	}

	void ReadCard(const UStaticMesh& Mesh, TArray<TObjectPtr<UMaterialInterface>>& Materials, FFieldsCard& Out, int32 Dress, UObject* Outer, FCardMaterials& Made)
	{
		const FStaticMeshRenderData* Data = Mesh.GetRenderData();
		if (!Data || Data->LODResources.Num() == 0)
		{
			return;
		}
		const FStaticMeshLODResources& Lod = Data->LODResources[0];
		const FPositionVertexBuffer& Points = Lod.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& Other = Lod.VertexBuffers.StaticMeshVertexBuffer;
		const FColorVertexBuffer& Colours = Lod.VertexBuffers.ColorVertexBuffer;
		const FIndexArrayView Index = Lod.IndexBuffer.GetArrayView();
		if (!Points.GetVertexData() || !Other.GetTangentData() || Index.Num() == 0 || Points.GetNumVertices() > 4000)
		{
			UE_LOG(LogHoamatFields, Warning, TEXT("%s cannot be read as a card"), *Mesh.GetName());
			return;
		}
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			FFieldsCard::FPart Part;
			UMaterialInterface* Material = Mesh.GetMaterial(Section.MaterialIndex);
			if (Material && Dress < 2 && Mesh.GetName().EndsWith(TEXT("_Far")))
			{
				for (int32 Way = 0; Way < 2; ++Way)
				{
					const FString Path = FarMaterial(Mesh.GetName().LeftChop(4), Dress, Way, Material->GetName().EndsWith(TEXT("_Top")));
					// loaded together with the meshes
					if (UMaterialInterface* Own = Cast<UMaterialInterface>(FSoftObjectPath(Path + TEXT(".") + FPackageName::GetShortName(Path)).ResolveObject()))
					{
						Material = Own;
						break;
					}
				}
			}
			Part.Material = Materials.AddUnique(Mesh.GetName().EndsWith(TEXT("_Far")) ? CardMaterial(Material, Outer, Made) : Material);
			TMap<uint32, uint32> Known;
			for (uint32 i = 0; i < Section.NumTriangles * 3; ++i)
			{
				const uint32 From = Index[Section.FirstIndex + i];
				if (const uint32* Old = Known.Find(From))
				{
					Part.Triangles.Add(*Old);
					continue;
				}
				FFieldsPoint Point = {};
				const FVector3f Place = Points.VertexPosition(From);
				const FVector4f Tangent = Other.VertexTangentX(From), Normal = Other.VertexTangentZ(From);
				const FVector2f UV0 = Other.GetVertexUV(From, 0), UV1 = Other.GetNumTexCoords() > 1 ? Other.GetVertexUV(From, 1) : FVector2f(0.5f, 1);
				Point.X = Place.X;
				Point.Y = Place.Y;
				Point.Z = Place.Z;
				Point.NX = Normal.X;
				Point.NY = Normal.Y;
				Point.NZ = Normal.Z;
				Point.TX = Tangent.X;
				Point.TY = Tangent.Y;
				Point.TZ = Tangent.Z;
				Point.TW = Normal.W;
				Point.U0 = UV0.X;
				Point.V0 = UV0.Y;
				Point.U1 = UV1.X;
				Point.V1 = UV1.Y;
				Point.Colour = Colours.GetNumVertices() > From ? Colours.VertexColor(From).DWColor() : 0xff000000u;
				Known.Add(From, uint32(Part.Points.Num()));
				Part.Triangles.Add(uint32(Part.Points.Num()));
				Part.Points.Add(Point);
			}
			if (Part.Points.Num() > 0)
			{
				Out.Parts.Add(MoveTemp(Part));
			}
		}
	}
}

AHoamatFieldsView::AHoamatFieldsView()
{
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Static);
	for (FIntPoint& One : Painted)
	{
		One = FIntPoint(MAX_int32, MAX_int32);
	}
}

// --- begin and end

bool AHoamatFieldsView::Init(UHoamatFieldsSubsystem& InOwner)
{
	Owner = &InOwner;
	const FString Folder = DataFolder();
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *(Folder / TEXT("fields.json"))))
	{
		UE_LOG(LogHoamatFields, Log, TEXT("No fields.json, so there are no fields"));
		return false;
	}
	Catalog = MakeShared<FFieldsCatalog, ESPMode::ThreadSafe>();
	const bool bGood = Catalog->Load(Text);
	Lighten(*Catalog, CVarDetail.GetValueOnGameThread());
	for (const FString& Line : Catalog->Problems)
	{
		UE_LOG(LogHoamatFields, Warning, TEXT("%s"), *Line);
	}
	if (!bGood)
	{
		return false;
	}
	FindTerrain();
	// tiles outside the terrain would hang in the air
	FBox2D Land(ForceInit);
	for (TActorIterator<ALandscapeProxy> It(GetWorld()); It; ++It)
	{
		const FBox Box = It->GetComponentsBoundingBox(true);
		Land += FVector2D(Box.Min / Cm);
		Land += FVector2D(Box.Max / Cm);
	}
	Plan.Init(Catalog->Rings, Catalog->Budget);
	int32 Outside = 0;
	for (const FString& Name : Catalog->Places)
	{
		const FString File = Folder / Name + TEXT(".hfp");
		TArray<uint8> Head;
		FFieldsPack Pack;
		if (!ReadPart(File, 0, 8, Head) || !ReadPart(File, 0, FFieldsPack::HeadSize(Head), Head) || !Pack.ReadHead(Head))
		{
			UE_LOG(LogHoamatFields, Warning, TEXT("%s cannot be read"), *File);
			continue;
		}
		const int32 Place = Files.Add(File);
		for (const FFieldsPack::FEntry& Entry : Pack.Entries)
		{
			const FVector2D Middle((Entry.X + 0.5) * FFieldsTile::Size, (Entry.Z + 0.5) * FFieldsTile::Size);
			if (Land.bIsValid && !Land.IsInside(Middle))
			{
				Outside += 1;
				continue;
			}
			FTile Tile;
			Tile.Place = Place;
			Tile.Entry = Entry;
			const int32 Index = Tiles.Add(MoveTemp(Tile));
			Plan.AddTile(Entry.X, Entry.Z);
			At.Add(FIntPoint(Entry.X, Entry.Z), Index);
		}
	}
	UE_LOG(LogHoamatFields, Log, TEXT("%d tiles of fields in %d places, %d outside the terrain"), Tiles.Num(), Files.Num(), Outside);
	PlantValues = LoadIfThere<UMaterialParameterCollection>(TEXT("/Game/Hoamat/World/Plants/Materials/MPC_Plants"));
	GroundValues = LoadIfThere<UMaterialParameterCollection>(TEXT("/Game/Hoamat/Fields/MPC_HoamatFields"));
	GroundPicture = LoadIfThere<UTextureRenderTarget2D>(TEXT("/Game/Hoamat/Fields/RT_FieldGround"));
	if (GroundPicture)
	{
		UKismetRenderingLibrary::ClearRenderTarget2D(this, GroundPicture, FLinearColor::Black);
	}
	LookUp();
	return Tiles.Num() > 0;
}

void AHoamatFieldsView::Finish()
{
	for (FJob& Job : Jobs)
	{
		Job.Task.Wait();
	}
	if (Paint.IsValid())
	{
		Paint.Wait();
		Paint = {};
	}
	Jobs.Reset();
	Dressing.Reset();
	bLoads = false;
	for (const TSharedPtr<FStreamableHandle>& Handle : Loading)
	{
		Handle->CancelHandle();
	}
	Loading.Reset();
	if (GroundValues && GetWorld())
	{
		GetWorld()->GetParameterCollectionInstance(GroundValues)->SetVectorParameterValue(TEXT("FieldsWindow"), FLinearColor(0, 0, 0, 0));
	}
}

FVector AHoamatFieldsView::Viewer() const
{
	if (Eye.IsSet())
	{
		return Eye.GetValue();
	}
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	return Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : Player && Player->GetPawn() ? Player->GetPawn()->GetActorLocation() : FVector::ZeroVector;
}

// --- meshes and their season

void AHoamatFieldsView::LookUp()
{
	// asks the disk for every name once, while the map loads: about 70 ms that would be a hitch later
	const auto Look = [&](const FString& Text)
	{
		FString& Path = Found.FindOrAdd(FName(*Text), TEXT("?"));
		if (Path == TEXT("?"))
		{
			Path.Reset();
			for (const FString& Way : { Text, Text / Text, Text / TEXT("StaticMeshes") / Text })
			{
				if (FPackageName::DoesPackageExist(PlantFolder + Way))
				{
					Path = PlantFolder + Way + TEXT(".") + Text;
					break;
				}
			}
		}
		return !Path.IsEmpty();
	};
	Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	TSet<FString> Lists[3];
	const auto Want = [&](int32 Season, const FString& Text)
	{
		const FString* Path = Found.Find(FName(*Text));
		if (Path && !Path->IsEmpty())
		{
			Lists[Season].Add(*Path);
		}
	};
	for (const FFieldsType& Type : Catalog->Types)
	{
		Families.Add(FName(*FamilyOf(Type.Name.ToString())));
		TArray<FName> Names = { Type.Name };
		Names.Append(Type.Broken);
		for (const FName More : { Type.Winter, Type.StandIn })
		{
			if (!More.IsNone())
			{
				Names.Add(More);
			}
		}
		for (const FName Name : Names)
		{
			const FString Text = Name.ToString();
			Look(Text);
			const bool bFar = Look(Text + TEXT("_Far"));
			for (int32 i = 0; i < 3; ++i)
			{
				Want(i, Text);
				Want(i, Text + TEXT("_Far"));
			}
			if (Type.bSeasons)
			{
				Look(Text + TEXT("_Winter"));
				Look(Text + TEXT("_Spring"));
				Want(0, Text + TEXT("_Winter"));
				Want(1, Text + TEXT("_Spring"));
			}
			if (bFar)
			{
				for (int32 i = 0; i < 8; ++i)
				{
					const FString Path = FarMaterial(Text, i / 4, i / 2 % 2, i % 2 == 1);
					if (FPackageName::DoesPackageExist(Path))
					{
						Lists[i / 4].Add(Path + TEXT(".") + FPackageName::GetShortName(Path));
					}
				}
			}
		}
	}
	for (int32 i = 0; i < 3; ++i)
	{
		for (const FString& Path : Lists[i])
		{
			Wanted[i].Add(FSoftObjectPath(Path));
		}
	}
}

void AHoamatFieldsView::Dress(int32 NewDress)
{
	DressIs = NewDress;
	UE_LOG(LogHoamatFields, Log, TEXT("Loads %d plant meshes and materials for season %d"), Wanted[DressIs].Num(), DressIs);
	for (const TSharedPtr<FStreamableHandle>& Handle : Loading)
	{
		Handle->CancelHandle();
	}
	Loading.Reset();
	LoadNext = 0;
	bLoads = true;
	Dressing.Reset();
}

/** A new season with some work in every frame: asks for the files, waits, then reads one type after the other. What is drawn stays until all is there. */
void AHoamatFieldsView::DressOn(double Until)
{
	if (bLoads)
	{
		const TArray<FSoftObjectPath>& List = Wanted[DressIs];
		if (LoadNext < List.Num())
		{
			const int32 Number = FMath::Min(FilesPerFrame, List.Num() - LoadNext);
			if (const TSharedPtr<FStreamableHandle> Handle = Streamer.RequestAsyncLoad(TArray<FSoftObjectPath>(List.GetData() + LoadNext, Number)))
			{
				Loading.Add(Handle);
			}
			LoadNext += Number;
			return;
		}
		if (Loading.ContainsByPredicate([](const TSharedPtr<FStreamableHandle>& Handle) { return Handle->IsLoadingInProgress(); }))
		{
			return;
		}
		bLoads = false;
		Dressing = MakeUnique<FDressing>();
		// the numbers of the materials are in jobs that may still run, so the old ones keep their places
		Dressing->Cards = MakeShared<FFieldsCards, ESPMode::ThreadSafe>();
		Dressing->Locals = MakeShared<FLocals, ESPMode::ThreadSafe>();
		Dressing->Locals->bThere.SetNumZeroed(Catalog->Types.Num() * 8);
		Dressing->Locals->Local.SetNum(Catalog->Types.Num() * 8);
		return;
	}
	if (!Dressing)
	{
		return;
	}
	while (Dressing->Next < Catalog->Types.Num())
	{
		DressType(Dressing->Next++);
		if (FPlatformTime::Seconds() > Until)
		{
			return;
		}
	}
	Dressed();
}

void AHoamatFieldsView::DressType(int32 i)
{
	const TCHAR* const Endings[] = { TEXT("_Winter"), TEXT("_Spring"), TEXT("") };
	const auto Get = [&](const FString& Name) -> UStaticMesh*
	{
		const FString* Path = Found.Find(FName(*Name));
		return Path && !Path->IsEmpty() ? Cast<UStaticMesh>(FSoftObjectPath(*Path).ResolveObject()) : nullptr;
	};
	const auto InSeason = [&](FName Name, bool bSeasons) -> UStaticMesh*
	{
		UStaticMesh* Own = bSeasons && DressIs < 2 ? Get(Name.ToString() + Endings[DressIs]) : nullptr;
		return Own ? Own : Get(Name.ToString());
	};
	const FFieldsType& Type = Catalog->Types[i];
	TArray<FFieldsCard>& Cards = Dressing->Cards->Of.AddDefaulted_GetRef();
	for (int32 Swap = INDEX_NONE; Swap < Type.Broken.Num(); ++Swap)
	{
		FMesh One;
		FName Name = Swap == INDEX_NONE ? Type.Name : Type.Broken[Swap];
		if (Swap == INDEX_NONE && DressIs == 0 && !Type.Winter.IsNone() && Get(Type.Winter.ToString()))
		{
			Name = Type.Winter;
		}
		One.Mesh = InSeason(Name, Type.bSeasons);
		if (!One.Mesh && Swap == INDEX_NONE)
		{
			One.bStandIn = true;
			if (!Type.StandIn.IsNone())
			{
				Name = Type.StandIn;
				One.Mesh = InSeason(Name, Type.bSeasons);
			}
			// a relative of the same family is better than a hole
			for (int32 k = 0; k < Catalog->Types.Num() && !One.Mesh && (Type.Role == EFieldsRole::Plants || Type.Role == EFieldsRole::Tree || Type.Role == EFieldsRole::Shrub); ++k)
			{
				const FFieldsType& Other = Catalog->Types[k];
				if (Other.Role == Type.Role && Families[k] == Families[i] && (One.Mesh = InSeason(Other.Name, Other.bSeasons)) != nullptr)
				{
					Name = Other.Name;
					if (Type.Role != EFieldsRole::Plants && Type.Height > 0 && Other.Height > 0)
					{
						One.Local = FTransform(FQuat::Identity, FVector::ZeroVector, FVector(Type.Height / Other.Height));
					}
				}
			}
			const bool bTree = Type.Role == EFieldsRole::Tree || Type.Role == EFieldsRole::Shrub;
			if (!One.Mesh && CVarStandIns.GetValueOnGameThread() >= (bTree ? 2 : 1) && Type.Role != EFieldsRole::Wires && Type.Role != EFieldsRole::Net && Type.Role != EFieldsRole::SideNet)
			{
				One.Mesh = Cube;
				One.Local = StandInFor(Type);
			}
			Dressing->Missing += 1;
		}
		FFieldsCard& Card = Cards.AddDefaulted_GetRef();
		if (const UStaticMesh* Far = Get(Name.ToString() + TEXT("_Far")))
		{
			ReadCard(*Far, Materials, Card, DressIs, this, CardMaterials);
		}
		else if (One.Mesh && One.Mesh == Cube && Swap == INDEX_NONE && (Type.Role == EFieldsRole::Plants || Type.Role == EFieldsRole::Tree))
		{
			ReadCard(*Cube, Materials, Card, DressIs, this, CardMaterials);
		}
		if (One.bStandIn)
		{
			for (FFieldsCard::FPart& Part : Card.Parts)
			{
				for (FFieldsPoint& Point : Part.Points)
				{
					const FVector Place = One.Local.TransformPosition(FVector(Point.X, Point.Y, Point.Z));
					Point.X = float(Place.X);
					Point.Y = float(Place.Y);
					Point.Z = float(Place.Z);
				}
			}
		}
		if (One.Mesh)
		{
			const int32 Key = KeyOf(i, Swap);
			Dressing->Meshes.Add(Key, One);
			Dressing->Locals->bThere[Key] = true;
			Dressing->Locals->Local[Key] = One.Local;
		}
	}
}

void AHoamatFieldsView::Dressed()
{
	Meshes = MoveTemp(Dressing->Meshes);
	Kept.Reset();
	for (const TPair<int32, FMesh>& One : Meshes)
	{
		Kept.AddUnique(One.Value.Mesh);
	}
	const int32 Missing = Dressing->Missing;
	if (StripMaterial == INDEX_NONE)
	{
		UMaterialInterface* Own = LoadIfThere<UMaterialInterface>(TEXT("/Game/Hoamat/Fields/M_FieldStrips"));
		StripMaterial = Materials.Add(Own ? Own : UMaterial::GetDefaultMaterial(MD_Surface));
		bStrips = Own || CVarStandIns.GetValueOnGameThread() > 0;
	}
	CardsOf = Dressing->Cards;
	Locals = Dressing->Locals;
	Dressing.Reset();
	// meshes and materials are held by their lists now
	Loading.Reset();
	if (Missing > 0)
	{
		UE_LOG(LogHoamatFields, Log, TEXT("%d types of plants have no mesh yet (Hoamat.Fields.StandIns shows boxes)"), Missing);
	}
	bDressed = true;
	Plan.RenewAll();
}

void AHoamatFieldsView::Tint(float Season)
{
	const int32 NewDress = Season < 0.5f || Season >= 3.5f ? 0 : Season < 1.5f ? 1 : 2;
	if (NewDress != DressIs)
	{
		Dress(NewDress);
	}
	if (GroundValues)
	{
		GetWorld()->GetParameterCollectionInstance(GroundValues)->SetScalarParameterValue(TEXT("Season"), Season);
	}
	if (PlantValues)
	{
		UMaterialParameterCollectionInstance* Values = GetWorld()->GetParameterCollectionInstance(PlantValues);
		// asked twice a second; the plants have their own gusts and want the steady wind
		const FVector2D Blows = Owner->Neighbour().GetWind(Viewer());
		Wind = bWind ? FMath::Lerp(Wind, Blows, 0.025) : Blows;
		bWind = true;
		Values->SetScalarParameterValue(TEXT("Season"), Season);
		Values->SetScalarParameterValue(TEXT("WindX"), float(Wind.X));
		Values->SetScalarParameterValue(TEXT("WindY"), float(Wind.Y));
	}
}

// --- frame

void AHoamatFieldsView::Step(float DeltaSeconds, float Season)
{
	const double Begin = FPlatformTime::Seconds();
	const FVector Now = Viewer();
	if (Now.IsZero())
	{
		return;
	}
	SinceTint += DeltaSeconds;
	if (SinceTint > 0.5f)
	{
		SinceTint = 0;
		Tint(Season);
	}
	const double Tinted = FPlatformTime::Seconds();
	// before anything is there, a loading screen hides it
	DressOn(Tinted + (bDressed ? DressMilliseconds : 5) / 1000);
	const double DressedAt = FPlatformTime::Seconds();
	if (!bDressed)
	{
		LastEye = Now;
		return;
	}
	// a jump is no speed
	const FVector Moved = (Now - LastEye) / FMath::Max(0.001f, DeltaSeconds);
	LastEye = Now;
	Speed = FMath::Lerp(Speed, Moved.Size2D() < 12000 ? Moved : FVector::ZeroVector, FMath::Min(1.f, DeltaSeconds * 3));

	Collect();
	const double Until = Begin + Catalog->Budget.ApplyMilliseconds / 1000;
	while (FPlatformTime::Seconds() < Until && ApplyOne())
	{
	}
	const double Applied = FPlatformTime::Seconds();
	SincePlan += DeltaSeconds;
	if (SincePlan > 0.04f)
	{
		SincePlan = 0;
		TArray<FFieldsOrder> Orders;
		Plan.Update(Now / Cm, (Now + Speed * 1.5) / Cm, Orders);
		Follow(Orders);
	}
	const double Planned = FPlatformTime::Seconds();
	ReadGround(FPlatformTime::Seconds() + Catalog->Budget.GroundMilliseconds / 1000);
	const double Grounded = FPlatformTime::Seconds();
	SinceThings += DeltaSeconds;
	if (SinceThings > 0.1f)
	{
		SinceThings = 0;
		MindThings();
	}
	AddThings(Catalog->Budget.ThingsPerFrame);
	const double Minded = FPlatformTime::Seconds();
	Animate(DeltaSeconds);
	PaintGround();
	const double End = FPlatformTime::Seconds();
	if (End - Begin > SlowSeconds)
	{
		UE_LOG(LogHoamatFields, Log, TEXT("HOAMAT slow frame of the fields, ms: season %.2f, meshes of the season %.2f, new parts %.2f, plan %.2f, ground %.2f, things %.2f, rest %.2f"), (Tinted - Begin) * 1000, (DressedAt - Tinted) * 1000,
			(Applied - DressedAt) * 1000, (Planned - Applied) * 1000, (Grounded - Planned) * 1000, (Minded - Grounded) * 1000, (End - Minded) * 1000);
	}
}

void AHoamatFieldsView::Follow(TArray<FFieldsOrder>& Orders)
{
	for (const FFieldsOrder& Order : Orders)
	{
		FTile& Tile = Tiles[Order.Tile];
		switch (Order.What)
		{
		case FFieldsOrder::EWhat::Read:
			LaunchRead(Order);
			break;
		case FFieldsOrder::EWhat::Build:
			LaunchBuild(Order);
			break;
		case FFieldsOrder::EWhat::Ground:
			GroundQueue.Add(Order.Tile);
			break;
		case FFieldsOrder::EWhat::Drop:
		{
			FPart Old;
			if (Tile.Parts.RemoveAndCopyValue(Order.Part, Old))
			{
				Discard(Old);
			}
			break;
		}
		case FFieldsOrder::EWhat::Unload:
			for (TPair<int32, FPart>& Part : Tile.Parts)
			{
				Discard(Part.Value);
			}
			Tile.Parts.Reset();
			Tile.Data.Reset();
			Tile.Ground.Reset();
			Tile.PackedGround.Empty();
			Tile.Classes.Empty();
			if (GroundQueue.Num() > 0 && GroundQueue[0] == Order.Tile)
			{
				GroundNext = 0;
			}
			GroundQueue.Remove(Order.Tile);
			break;
		}
	}
}

// --- jobs

void AHoamatFieldsView::LaunchRead(const FFieldsOrder& Order)
{
	const FTile& Tile = Tiles[Order.Tile];
	FJob Job;
	Job.Order = Order;
	Job.Task = UE::Tasks::Launch(TEXT("HoamatFieldsRead"), [File = Files[Tile.Place], Entry = Tile.Entry, List = Catalog]
	{
		TShared<FResult> Out = MakeShared<FResult, ESPMode::ThreadSafe>();
		Out->Tile = MakeShared<FFieldsTile, ESPMode::ThreadSafe>();
		Out->Tile->X = Entry.X;
		Out->Tile->Z = Entry.Z;
		Out->bGood = true;
		TArray<uint8> Packed, Full;
		if (Entry.Rows.Full > 0)
		{
			FString Problem = TEXT("cannot be unpacked");
			Out->bGood = ReadPart(File, Entry.Rows.At, Entry.Rows.Packed, Packed) && Unpack(Packed, Entry.Rows.Full, Full) && Out->Tile->Read(Full, *List, Problem);
			if (!Out->bGood)
			{
				UE_LOG(LogHoamatFields, Warning, TEXT("%s, tile %d %d: %s"), *File, Entry.X, Entry.Z, *Problem);
			}
		}
		if (Entry.Ground.Full > 0)
		{
			ReadPart(File, Entry.Ground.At, Entry.Ground.Packed, Out->PackedGround);
		}
		return Out;
	}, UE::Tasks::ETaskPriority::BackgroundNormal);
	Jobs.Add(MoveTemp(Job));
}

void AHoamatFieldsView::LaunchBuild(const FFieldsOrder& Order)
{
	const FTile& Tile = Tiles[Order.Tile];
	const TShared<const FFieldsWounds> Broken = MakeShared<FFieldsWounds, ESPMode::ThreadSafe>(Wounds.Within(Tile.Entry.X * FFieldsTile::Size - 8, Tile.Entry.Z * FFieldsTile::Size - 8, FFieldsTile::Size + 16));
	FJob Job;
	Job.Order = Order;
	Job.Task = UE::Tasks::Launch(TEXT("HoamatFieldsBuild"), [Order, Broken, List = Catalog, Data = Tile.Data, Ground = Tile.Ground, Cards = CardsOf, Known = Locals, Strips = StripMaterial]
	{
		TShared<FResult> Out = MakeShared<FResult, ESPMode::ThreadSafe>();
		Out->bGood = true;
		if (Order.Show != EFieldsShow::Near)
		{
			FFieldsMerged Merged;
			if (Order.Show == EFieldsShow::Strips)
			{
				FFieldsMerger::Strips(*List, *Data, *Broken, *Cards, Strips, Merged);
			}
			else
			{
				FFieldsMerger::Cards(*List, *Data, Ground.Get(), *Broken, *Cards, Order.Part == FFieldsPlan::Whole ? INDEX_NONE : Order.Part, Merged);
			}
			Out->Middle = Merged.Middle;
			Out->Triangles = Merged.NumTriangles();
			Out->Cards = UHoamatFieldsCards::Prepare(Merged);
			return Out;
		}
		const FFieldsPose Pose(*List, *Data, Ground.Get());
		TMap<int32, int32> BatchOf;
		for (const int32 Index : Data->OfCell[Order.Part])
		{
			const FFieldsGroup& Group = Data->Groups[Index];
			const FFieldsWound* Hurt = Broken->Find(Group.Foot);
			const FFieldsWound Wound = Hurt ? *Hurt : FFieldsWound();
			Out->FirstRef.Add(Index, Out->Refs.Num());
			const FFieldsType& Leads = List->Types[Data->All[int32(Group.First)].Type];
			const float Tone = Leads.Role == EFieldsRole::Tree ? 0.f : FFieldsTone::Number(Group.Field, Leads.Height > 3) / 255.f, Kind = FFieldsTone::Kind(Group.Field);
			for (int32 i = 0; i < Group.Count; ++i)
			{
				FRef& Ref = Out->Refs.AddDefaulted_GetRef();
				FFieldsPut Put;
				if (!Pose.Of(int32(Group.First) + i, Wound, Wound.Stage, 1, Put) || Put.bHidden)
				{
					continue;
				}
				int32 Key = KeyOf(Put.Type, Put.Swap);
				if (!Known->bThere[Key])
				{
					Key = KeyOf(Put.Type, INDEX_NONE);
					if (!Known->bThere[Key])
					{
						continue;
					}
				}
				int32* Known2 = BatchOf.Find(Key);
				const int32 Number = Known2 ? *Known2 : BatchOf.Add(Key, Out->Batches.AddDefaulted());
				FBatch& Batch = Out->Batches[Number];
				Batch.Key = Key;
				Ref.Batch = Number;
				Ref.Item = Batch.At.Add(Known->Local[Key] * FTransform(Put.Turn, Put.At * Cm, Put.Scale));
				Batch.Data.Append({ Put.Along, Put.Across, Put.Random, Tone, Kind });
			}
		}
		return Out;
	}, UE::Tasks::ETaskPriority::BackgroundNormal);
	Jobs.Add(MoveTemp(Job));
}

void AHoamatFieldsView::Collect()
{
	for (int32 i = 0; i < Jobs.Num();)
	{
		if (!Jobs[i].Task.IsCompleted())
		{
			++i;
			continue;
		}
		const TShared<FResult> Result = Jobs[i].Task.GetResult();
		const FFieldsOrder Order = Jobs[i].Order;
		Jobs.RemoveAt(i);
		if (Order.What == FFieldsOrder::EWhat::Read)
		{
			FTile& Tile = Tiles[Order.Tile];
			if (Result->bGood)
			{
				Tile.Data = Result->Tile;
				Tile.PackedGround = MoveTemp(Result->PackedGround);
				TArray<IHoamatFieldsGame::FBroken> Broken;
				Owner->Neighbour().FindBroken(FVector((Tile.Entry.X + 0.5) * FFieldsTile::Size, (Tile.Entry.Z + 0.5) * FFieldsTile::Size, 0) * Cm, float(FFieldsTile::Size * 0.75 * Cm), Broken);
				for (const IHoamatFieldsGame::FBroken& One : Broken)
				{
					FFieldsWound Wound;
					Wound.Stage = uint8(One.Stage);
					Wound.Yaw = One.Yaw;
					Wounds.Set(One.Foot / Cm, Wound);
				}
			}
			Plan.ReadDone(Order.Tile, Result->bGood);
			continue;
		}
		FApply& Apply = Applies.AddDefaulted_GetRef();
		Apply.Result = Result;
		Apply.Order = Order;
	}
}

bool AHoamatFieldsView::ApplyOne()
{
	// the old ones go first, so that nothing is drawn twice for long
	for (int32 i = 0; i < 3 && Garbage.Num() > 0; ++i)
	{
		if (UPrimitiveComponent* Old = Garbage.Pop(EAllowShrinking::No))
		{
			Old->DestroyComponent();
		}
	}
	if (Applies.Num() == 0)
	{
		return Garbage.Num() > 0;
	}
	FApply& Apply = Applies[0];
	FResult& Result = *Apply.Result;
	if (Apply.Next < Result.Batches.Num())
	{
		const FBatch& Batch = Result.Batches[Apply.Next];
		Apply.Part.Meshes.Add(MakeMeshes(Batch.Key, Batch.At, Batch.Data));
		Apply.Part.Keys.Add(Batch.Key);
		Apply.Next += 1;
		if (Apply.Next < Result.Batches.Num())
		{
			return true;
		}
	}
	if (Result.Cards.IsValid() && Result.Triangles > 0 && (bStrips || Apply.Order.Show != EFieldsShow::Strips))
	{
		UHoamatFieldsCards* New = NewObject<UHoamatFieldsCards>(this);
		New->Init(Result.Cards, Materials);
		New->SetMobility(EComponentMobility::Static);
		New->SetupAttachment(Root);
		New->SetRelativeLocation(Result.Middle * Cm);
		New->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		New->SetCanEverAffectNavigation(false);
		New->bAffectDistanceFieldLighting = false;
		New->bVisibleInRayTracing = false;
		New->CastShadow = Apply.Order.Show == EFieldsShow::Cards;
		New->RegisterComponent();
		Apply.Part.Cards = New;
		Apply.Part.Triangles = Result.Triangles;
	}
	Apply.Part.Refs = MoveTemp(Result.Refs);
	Apply.Part.FirstRef = MoveTemp(Result.FirstRef);
	FPart Part = MoveTemp(Apply.Part);
	const FFieldsOrder Order = Apply.Order;
	Applies.RemoveAt(0);
	if (Plan.BuildDone(Order.Tile, Order.Part, Order.Show))
	{
		Show(Order, Part);
	}
	else
	{
		Discard(Part);
	}
	return true;
}

void AHoamatFieldsView::Show(const FFieldsOrder& Order, FPart& New)
{
	New.Serial = NextSerial++;
	FPart Old;
	TMap<int32, FPart>& Parts = Tiles[Order.Tile].Parts;
	if (Parts.RemoveAndCopyValue(Order.Part, Old))
	{
		Discard(Old);
	}
	Parts.Add(Order.Part, MoveTemp(New));
}

void AHoamatFieldsView::Discard(FPart& Part)
{
	for (UInstancedStaticMeshComponent* Mesh : Part.Meshes)
	{
		if (Mesh)
		{
			Garbage.Add(Mesh);
		}
	}
	if (Part.Cards)
	{
		Garbage.Add(Part.Cards);
	}
	Part = FPart();
}

UInstancedStaticMeshComponent* AHoamatFieldsView::MakeMeshes(int32 Key, const TArray<FTransform>& Where, const TArray<float>& Values)
{
	const FMesh* Known = Meshes.Find(Key);
	if (!Known || Where.Num() == 0)
	{
		// the season has changed while it was built; it is made again
		return nullptr;
	}
	const FFieldsType& Type = Catalog->Types[Key / 8];
	UInstancedStaticMeshComponent* Out = NewObject<UInstancedStaticMeshComponent>(this);
	Out->SetMobility(EComponentMobility::Static);
	Out->SetupAttachment(Root);
	Out->SetStaticMesh(Known->Mesh);
	Out->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Out->SetCanEverAffectNavigation(false);
	Out->SetGenerateOverlapEvents(false);
	Out->bAffectDistanceFieldLighting = false;
	Out->bVisibleInRayTracing = false;
	Out->bReceivesDecals = false;
	Out->bUseGpuLodSelection = true;
	Out->CastShadow = Type.Role != EFieldsRole::Wires;
	if (Type.Far > 0)
	{
		Out->SetCullDistances(int32(Type.Far * 80), int32(Type.Far * 100));
	}
	Out->SetNumCustomDataFloats(5);
	Out->PreAllocateInstancesMemory(Where.Num());
	// all before it is registered: the renderer gets it once
	Out->AddInstances(Where, false, true, false);
	Out->SetCustomData(0, Where.Num() - 1, MakeArrayView(Values), false);
	Out->RegisterComponent();
	return Out;
}

// --- ground

void AHoamatFieldsView::FindTerrain()
{
	for (TActorIterator<ALandscapeProxy> It(GetWorld()); It; ++It)
	{
		if (!Terrain.IsValid() || It->IsA<ALandscape>())
		{
			Terrain = *It;
		}
	}
	if (Terrain.IsValid())
	{
		TerrainOrigin = Terrain->LandscapeActorToWorld().GetLocation() / Cm;
		TerrainStep = Terrain->LandscapeActorToWorld().GetScale3D().X / Cm;
	}
}

float AHoamatFieldsView::HeightOf(const FVector& Metres) const
{
	const FVector Place = Metres * Cm;
	if (const ALandscapeProxy* Land = Terrain.Get())
	{
		const TOptional<float> Height = Land->GetHeightAtLocation(Place);
		return Height.IsSet() ? Height.GetValue() / float(Cm) : NAN;
	}
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Place.X, Place.Y, 400000), FVector(Place.X, Place.Y, -10000), FCollisionObjectQueryParams(ECC_WorldStatic)) ? float(Hit.ImpactPoint.Z / Cm) : NAN;
}

void AHoamatFieldsView::ReadGround(double Until)
{
	while (GroundQueue.Num() > 0)
	{
		const int32 Index = GroundQueue[0];
		FTile& Tile = Tiles[Index];
		if (!Tile.Ground.IsValid())
		{
			Tile.Ground = MakeShared<FFieldsGround, ESPMode::ThreadSafe>();
			Tile.Ground->Init(Tile.Entry.X * FFieldsTile::Size, Tile.Entry.Z * FFieldsTile::Size, TerrainOrigin, TerrainStep);
			GroundNext = 0;
		}
		for (; GroundNext < Tile.Ground->Num(); ++GroundNext)
		{
			if (GroundNext % 32 == 0 && FPlatformTime::Seconds() > Until)
			{
				return;
			}
			// a hair inside, or the last corner of the terrain belongs to nobody
			Tile.Ground->Set(GroundNext, HeightOf(Tile.Ground->PointOf(GroundNext) + FVector(0.001, 0.001, 0)));
		}
		GroundQueue.RemoveAt(0);
		GroundNext = 0;
		Plan.GroundDone(Index);
	}
}

float AHoamatFieldsView::CheckGround() const
{
	float Worst = 0;
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		if (!Plan.HasGround(i) || !Tiles[i].Data.IsValid())
		{
			continue;
		}
		for (int32 k = 0; k < Tiles[i].Data->Groups.Num(); k += 7)
		{
			const FVector Foot = Tiles[i].Data->Groups[k].Foot;
			float Own = 0;
			const float Real = HeightOf(Foot);
			if (Tiles[i].Ground->At(Foot.X, Foot.Y, Own) && FMath::IsFinite(Real))
			{
				Worst = FMath::Max(Worst, FMath::Abs(Own - Real));
			}
		}
	}
	return Worst;
}

// --- what can break

void AHoamatFieldsView::MindThings()
{
	const FVector Here = LastEye / Cm;
	const FFieldsRings& Rings = Catalog->Rings;
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		FTile& Tile = Tiles[i];
		if (!Tile.Data.IsValid() && Tile.Things.Num() == 0)
		{
			continue;
		}
		const bool bNear = Tile.Data.IsValid() && Plan.HasGround(i) && Plan.DistanceTo(i, FFieldsPlan::Whole, Here) < Rings.Solid;
		for (int32 Cell = 0; Cell < FFieldsTile::Cells; ++Cell)
		{
			TMap<int32, int32>* Known = Tile.Things.Find(Cell);
			if (!Known)
			{
				if (bNear && Plan.ShownOf(i, Cell) == EFieldsShow::Near && Plan.DistanceTo(i, Cell, Here) < Rings.Solid)
				{
					Tile.Things.Add(Cell);
					for (const int32 Group : Tile.Data->OfCell[Cell])
					{
						ToAdd.Add({ i, Group });
					}
				}
			}
			else if (!Tile.Data.IsValid() || Plan.DistanceTo(i, Cell, Here) > Rings.SolidLeave)
			{
				for (const TPair<int32, int32>& Thing : *Known)
				{
					ToRemove.Add(Thing.Value);
				}
				Tile.Things.Remove(Cell);
			}
		}
	}
}

bool AHoamatFieldsView::IsDrawn(const FFieldsTile& Data, const FFieldsGroup& Group) const
{
	for (uint32 i = Group.First; i < Group.First + Group.Count; ++i)
	{
		if (Meshes.Contains(KeyOf(Data.All[i].Type, INDEX_NONE)))
		{
			return true;
		}
	}
	return false;
}

void AHoamatFieldsView::AddThings(int32 Number)
{
	IHoamatFieldsGame& Game = Owner->Neighbour();
	// first out, then in: the same section has the same number again
	while (ToRemove.Num() > 0 && Number > 0)
	{
		Game.RemoveThing(ToRemove.Pop(EAllowShrinking::No));
		NumThings -= 1;
		Number -= 1;
	}
	int32 Done = 0;
	for (; Done < ToAdd.Num() && Number > 0; ++Done)
	{
		const FPending One = ToAdd[Done];
		FTile& Tile = Tiles[One.Tile];
		if (!Tile.Data.IsValid() || !Plan.HasGround(One.Tile))
		{
			continue;
		}
		const FFieldsGroup& Group = Tile.Data->Groups[One.Group];
		TMap<int32, int32>* Known = Tile.Things.Find(Group.Cell);
		FVector Foot;
		const FName Kind = Catalog->ThingOf(Group.Kind, Group.Trunk);
		if (!Known || Known->Contains(One.Group) || Kind.IsNone() || !IsDrawn(*Tile.Data, Group) || !FFieldsPose(*Catalog, *Tile.Data, Tile.Ground.Get()).FootOf(One.Group, Foot))
		{
			continue;
		}
		IHoamatFieldsGame::FState State;
		const int32 Thing = Game.AddThing(Kind, Foot * Cm, Group.Yaw, Group.Length, State);
		Number -= 1;
		if (Thing == INDEX_NONE)
		{
			continue;
		}
		Known->Add(One.Group, Thing);
		ById.Add(State.Id, One);
		NumThings += 1;
		const FFieldsWound* Old = Wounds.Find(Group.Foot);
		if (State.Stage != (Old ? Old->Stage : 0))
		{
			FFieldsWound Wound;
			Wound.Stage = uint8(State.Stage);
			Wound.Yaw = State.Yaw;
			Changed(Foot * Cm, Wound);
		}
	}
	ToAdd.RemoveAt(0, Done, EAllowShrinking::No);
}

bool AHoamatFieldsView::ChangedById(int64 Id, const FFieldsWound& Wound)
{
	if (const FPending* One = ById.Find(Id))
	{
		const FTile& Tile = Tiles[One->Tile];
		if (Tile.Data.IsValid())
		{
			const FVector Foot = Tile.Data->Groups[One->Group].Foot * Cm;
			BrokenAt.Add(Id, Foot);
			Changed(Foot, Wound);
			return true;
		}
	}
	if (const FVector* Foot = BrokenAt.Find(Id))
	{
		Changed(FVector(*Foot), Wound);
		return true;
	}
	return false;
}

void AHoamatFieldsView::Changed(const FVector& Place, const FFieldsWound& Wound)
{
	const FVector Foot = Place / Cm;
	const FFieldsWound* Known = Wounds.Find(Foot);
	const uint8 Old = Known ? Known->Stage : 0;
	if (Old == Wound.Stage)
	{
		return;
	}
	Wounds.Set(Foot, Wound);
	const FIntPoint Middle(FMath::FloorToInt32(Foot.X / FFieldsTile::Size), FMath::FloorToInt32(Foot.Y / FFieldsTile::Size));
	TArray<int32> Near;
	for (int32 i = 0; i < 9; ++i)
	{
		At.MultiFind(Middle + FIntPoint(i % 3 - 1, i / 3 - 1), Near);
	}
	for (const int32 Index : Near)
	{
		FTile& Tile = Tiles[Index];
		if (!Tile.Data.IsValid())
		{
			continue;
		}
		for (int32 Cell = 0; Cell < FFieldsTile::Cells; ++Cell)
		{
			if (Plan.DistanceTo(Index, Cell, Foot) > 9)
			{
				continue;
			}
			for (const int32 Group : Tile.Data->OfCell[Cell])
			{
				const FVector& Other = Tile.Data->Groups[Group].Foot;
				if (FMath::Abs(Other.X - Foot.X) > 0.2 || FMath::Abs(Other.Y - Foot.Y) > 0.2)
				{
					continue;
				}
				Plan.Renew(Index, FFieldsPlan::Whole);
				const FPart* Part = Tile.Parts.Find(Cell);
				if (!Part || Plan.ShownOf(Index, Cell) != EFieldsShow::Near || Wound.Stage == 0)
				{
					// whole again, or only cards: built once more in the background
					Plan.Renew(Index, Cell);
					return;
				}
				if (Plan.IsBuilding(Index, Cell))
				{
					Plan.Renew(Index, Cell);
				}
				FMoving Move;
				Move.Tile = Index;
				Move.Part = Cell;
				Move.Group = Group;
				Move.Serial = Part->Serial;
				Move.Wound = Wound;
				Move.Old = Old;
				Move.Seconds = FFieldsPose(*Catalog, *Tile.Data, Tile.Ground.Get()).Seconds(Group);
				Moving.RemoveAll([&](const FMoving& One) { return One.Tile == Index && One.Group == Group; });
				Moving.Add(Move);
				return;
			}
		}
	}
}

bool AHoamatFieldsView::Place(FTile& Tile, int32 PartIndex, int32 GroupIndex, const FFieldsWound& Wound, uint8 Old, float Progress)
{
	FPart* Part = Tile.Parts.Find(PartIndex);
	const int32* First = Part ? Part->FirstRef.Find(GroupIndex) : nullptr;
	if (!First || !Tile.Data.IsValid())
	{
		return false;
	}
	const FFieldsPose Pose(*Catalog, *Tile.Data, Tile.Ground.Get());
	const FFieldsGroup& Group = Tile.Data->Groups[GroupIndex];
	for (int32 i = 0; i < Group.Count; ++i)
	{
		FRef& Ref = Part->Refs[*First + i];
		FFieldsPut Put;
		if (Ref.Batch == INDEX_NONE || !Pose.Of(int32(Group.First) + i, Wound, Old, Progress, Put) || !Part->Meshes[Ref.Batch])
		{
			continue;
		}
		int32 Key = KeyOf(Put.Type, Put.Swap);
		if (!Meshes.Contains(Key))
		{
			Key = KeyOf(Put.Type, INDEX_NONE);
			Put.Scale.Z *= 0.25;
		}
		const FMesh* Mesh = Meshes.Find(Key);
		const FTransform Where = Mesh ? Mesh->Local * FTransform(Put.Turn, Put.At * Cm, Put.Scale) : FTransform::Identity;
		const FFieldsType& Leads = Catalog->Types[Tile.Data->All[int32(Group.First)].Type];
		const float Values[] = { Put.Along, Put.Across, Put.Random, Leads.Role == EFieldsRole::Tree ? 0.f : FFieldsTone::Number(Group.Field, Leads.Height > 3) / 255.f, float(FFieldsTone::Kind(Group.Field)) };
		if (Put.bHidden || !Mesh || Key != Part->Keys[Ref.Batch])
		{
			// a scale of zero hides it, and the numbers of the others stay
			UInstancedStaticMeshComponent* Before = Part->Meshes[Ref.Batch];
			FTransform Gone;
			Before->GetInstanceTransform(Ref.Item, Gone, true);
			Gone.SetScale3D(FVector::ZeroVector);
			Before->UpdateInstanceTransform(Ref.Item, Gone, true, true, true);
			Ref = FRef();
			if (Put.bHidden || !Mesh)
			{
				continue;
			}
			Ref.Batch = Part->Keys.Find(Key);
			if (Ref.Batch == INDEX_NONE)
			{
				Ref.Batch = Part->Keys.Add(Key);
				Part->Meshes.Add(MakeMeshes(Key, { Where }, TArray<float>(Values, UE_ARRAY_COUNT(Values))));
				Ref.Item = 0;
				continue;
			}
			if (UInstancedStaticMeshComponent* Now = Part->Meshes[Ref.Batch])
			{
				Ref.Item = Now->AddInstance(Where, true);
				Now->SetCustomData(Ref.Item, MakeArrayView(Values), true);
			}
			continue;
		}
		UInstancedStaticMeshComponent* Now = Part->Meshes[Ref.Batch];
		Now->UpdateInstanceTransform(Ref.Item, Where, true, true, false);
		Now->SetCustomData(Ref.Item, MakeArrayView(Values), true);
	}
	return true;
}

void AHoamatFieldsView::Animate(float DeltaSeconds)
{
	for (int32 i = 0; i < Moving.Num();)
	{
		FMoving& One = Moving[i];
		FTile& Tile = Tiles[One.Tile];
		const FPart* Part = Tile.Parts.Find(One.Part);
		// built anew in the meantime: then it lies already
		bool bEnd = !Part || Part->Serial != One.Serial;
		if (!bEnd)
		{
			One.Time += DeltaSeconds;
			const float Progress = FMath::Min(1.f, One.Time / FMath::Max(0.05f, One.Seconds));
			bEnd = !Place(Tile, One.Part, One.Group, One.Wound, One.Old, Progress) || Progress >= 1;
		}
		if (bEnd)
		{
			Moving.RemoveAtSwap(i);
			continue;
		}
		++i;
	}
}

void AHoamatFieldsView::CompareAll()
{
	Wounds.Reset();
	BrokenAt.Reset();
	Moving.Reset();
	for (const FTile& Tile : Tiles)
	{
		if (!Tile.Data.IsValid())
		{
			continue;
		}
		TArray<IHoamatFieldsGame::FBroken> Broken;
		Owner->Neighbour().FindBroken(FVector((Tile.Entry.X + 0.5) * FFieldsTile::Size, (Tile.Entry.Z + 0.5) * FFieldsTile::Size, 0) * Cm, float(FFieldsTile::Size * 0.75 * Cm), Broken);
		for (const IHoamatFieldsGame::FBroken& One : Broken)
		{
			FFieldsWound Wound;
			Wound.Stage = uint8(One.Stage);
			Wound.Yaw = One.Yaw;
			Wounds.Set(One.Foot / Cm, Wound);
		}
	}
	Plan.RenewAll();
}

bool AHoamatFieldsView::FindThing(FName Kind, FVector& Foot, float& Yaw) const
{
	double Best = UE_BIG_NUMBER;
	for (const FTile& Tile : Tiles)
	{
		for (const TPair<int32, TMap<int32, int32>>& Cell : Tile.Things)
		{
			for (const TPair<int32, int32>& Thing : Cell.Value)
			{
				const FFieldsGroup& Group = Tile.Data->Groups[Thing.Key];
				const double Distance = FVector::DistSquared2D(Group.Foot * Cm, LastEye);
				if (Distance < Best && Catalog->ThingOf(Group.Kind, Group.Trunk) == Kind && FFieldsPose(*Catalog, *Tile.Data, Tile.Ground.Get()).FootOf(Thing.Key, Foot))
				{
					Best = Distance;
					Foot *= Cm;
					Yaw = Group.Yaw;
				}
			}
		}
	}
	return Best < UE_BIG_NUMBER;
}

// --- ground classes

const TArray<uint8>& AHoamatFieldsView::ClassesOf(FTile& Tile)
{
	if (Tile.Classes.Num() == 0 && Tile.PackedGround.Num() > 0 && !Unpack(Tile.PackedGround, Tile.Entry.Ground.Full, Tile.Classes))
	{
		Tile.Classes.Empty();
		Tile.PackedGround.Empty();
	}
	return Tile.Classes;
}

int32 AHoamatFieldsView::GroundAt(const FVector& Place) const
{
	const FVector Metres = Place / Cm;
	const FIntPoint Where(FMath::FloorToInt32(Metres.X / FFieldsTile::Size), FMath::FloorToInt32(Metres.Y / FFieldsTile::Size));
	TArray<int32> Here;
	At.MultiFind(Where, Here);
	int32 Out = 0;
	for (const int32 Index : Here)
	{
		const TArray<uint8>& Classes = const_cast<AHoamatFieldsView*>(this)->ClassesOf(const_cast<FTile&>(Tiles[Index]));
		if (Classes.Num() == FFieldsTile::GroundSize * FFieldsTile::GroundSize)
		{
			const int32 X = FMath::Clamp(int32((Metres.X - Where.X * FFieldsTile::Size) * 2), 0, FFieldsTile::GroundSize - 1), Y = FMath::Clamp(int32((Metres.Y - Where.Y * FFieldsTile::Size) * 2), 0, FFieldsTile::GroundSize - 1);
			Out = FMath::Max(Out, int32(Classes[Y * FFieldsTile::GroundSize + X]));
		}
	}
	return Out;
}

void AHoamatFieldsView::StartPaint(const TArray<int32>& Here, const FIntPoint& Where)
{
	TArray<TPair<uint32, TArray<uint8>>> Packed;
	for (const int32 Index : Here)
	{
		if (Tiles[Index].PackedGround.Num() > 0)
		{
			Packed.Emplace(Tiles[Index].Entry.Ground.Full, Tiles[Index].PackedGround);
		}
	}
	PaintsAt = Where;
	Paint = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Packed = MoveTemp(Packed)]()
	{
		constexpr int32 Size = FFieldsTile::GroundSize;
		// red: open soil, green: grass between the rows, blue: field without rows
		const FColor Colours[] = { FColor(0, 0, 0, 255), FColor(255, 0, 0, 255), FColor(0, 255, 0, 255), FColor(20, 200, 35, 255), FColor(0, 0, 255, 255), FColor(120, 135, 0, 255) };
		TSharedPtr<TArray<FColor>> Pixels = MakeShared<TArray<FColor>>();
		Pixels->Init(Colours[0], Size * Size);
		TArray<uint8> Classes;
		for (const TPair<uint32, TArray<uint8>>& One : Packed)
		{
			if (!Unpack(One.Value, One.Key, Classes))
			{
				continue;
			}
			for (int32 k = 0; k < Classes.Num() && k < Pixels->Num(); ++k)
			{
				if (Classes[k] > 0 && Classes[k] < UE_ARRAY_COUNT(Colours))
				{
					(*Pixels)[k] = Colours[Classes[k]];
				}
			}
		}
		return Pixels;
	}, UE::Tasks::ETaskPriority::BackgroundNormal);
}

void AHoamatFieldsView::PaintGround()
{
	if (!GroundPicture || !GroundValues)
	{
		return;
	}
	const FVector Here = LastEye / Cm;
	// the 4 x 4 tiles around the viewer; each has its fixed place in the picture, so only new ones are painted
	const FIntPoint First(FMath::RoundToInt32(Here.X / FFieldsTile::Size) - Window / 2, FMath::RoundToInt32(Here.Y / FFieldsTile::Size) - Window / 2);
	const auto FieldOf = [](const FIntPoint& Where) { return FIntPoint(((Where.X % Window) + Window) % Window, ((Where.Y % Window) + Window) % Window); };
	if (Paint.IsValid() && Paint.IsCompleted())
	{
		const TSharedPtr<TArray<FColor>> Pixels = Paint.GetResult();
		const FIntPoint Where = PaintsAt;
		Paint = {};
		// the viewer may be somewhere else by now
		const FIntPoint Off = Where - First;
		FTextureRenderTargetResource* Target = GroundPicture->GameThread_GetRenderTargetResource();
		if (Target && Off.X >= 0 && Off.Y >= 0 && Off.X < Window && Off.Y < Window)
		{
			const FIntPoint Field = FieldOf(Where);
			ENQUEUE_RENDER_COMMAND(HoamatFieldsGround)([Target, Pixels, Field](FRHICommandListImmediate& List)
			{
				constexpr uint32 Size = FFieldsTile::GroundSize;
				FRHITexture* Texture = Target->GetRenderTargetTexture();
				if (!Texture || Texture->GetFormat() != PF_B8G8R8A8 || Texture->GetSizeX() < Size * Window || Texture->GetSizeY() < Size * Window)
				{
					return;
				}
				List.Transition(FRHITransitionInfo(Texture, ERHIAccess::Unknown, ERHIAccess::CopyDest));
				List.UpdateTexture2D(Texture, 0, FUpdateTextureRegion2D(Field.X * Size, Field.Y * Size, 0, 0, Size, Size), Size * sizeof(FColor), reinterpret_cast<const uint8*>(Pixels->GetData()));
				List.Transition(FRHITransitionInfo(Texture, ERHIAccess::CopyDest, ERHIAccess::SRVMask));
			});
			Painted[Field.Y * Window + Field.X] = Where;
		}
	}
	for (int32 i = 0; i < Window * Window && !Paint.IsValid(); ++i)
	{
		const FIntPoint Where = First + FIntPoint(i % Window, i / Window), Field = FieldOf(Where);
		if (Painted[Field.Y * Window + Field.X] == Where)
		{
			continue;
		}
		TArray<int32> Tiles2;
		At.MultiFind(Where, Tiles2);
		bool bWait = false;
		for (const int32 Index : Tiles2)
		{
			bWait |= !Plan.IsRead(Index) && !Plan.IsBad(Index);
		}
		if (!bWait)
		{
			StartPaint(Tiles2, Where);
		}
	}
	bool bAny = false;
	for (const FIntPoint& One : Painted)
	{
		bAny |= One.X != MAX_int32;
	}
	GetWorld()->GetParameterCollectionInstance(GroundValues)->SetVectorParameterValue(TEXT("FieldsWindow"), FLinearColor(float(LastEye.X), float(LastEye.Y), Catalog->Rings.Ground * float(Cm), bAny ? 1.f : 0.f));
}

// --- looking

bool AHoamatFieldsView::IsSettled() const
{
	return bDressed && !bLoads && !Dressing && Plan.IsSettled() && Applies.Num() == 0 && Jobs.Num() == 0 && ToAdd.Num() == 0;
}

void AHoamatFieldsView::Count(FHoamatFieldsCounts& Out) const
{
	for (const FTile& Tile : Tiles)
	{
		Out.Tiles += Tile.Data.IsValid() ? 1 : 0;
		for (const TPair<int32, FPart>& Part : Tile.Parts)
		{
			for (const UInstancedStaticMeshComponent* Mesh : Part.Value.Meshes)
			{
				Out.Meshes += Mesh ? Mesh->GetInstanceCount() : 0;
				Out.MeshGroups += Mesh ? 1 : 0;
			}
			Out.CardGroups += Part.Value.Cards ? 1 : 0;
			Out.CardTriangles += Part.Value.Triangles;
		}
	}
	Out.Things = NumThings;
	Out.Broken = Wounds.Num();
}
