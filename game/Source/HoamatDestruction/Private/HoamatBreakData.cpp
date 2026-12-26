#include "HoamatBreakData.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	using FObject = TSharedPtr<FJsonObject>;
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	FObject Parse(const FString& Text)
	{
		FObject Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root))
		{
			Root.Reset();
		}
		return Root;
	}

	FString String(const FJsonObject& From, const TCHAR* Field)
	{
		FString Value;
		From.TryGetStringField(Field, Value);
		return Value;
	}

	FName Name(const FJsonObject& From, const TCHAR* Field)
	{
		return FName(*String(From, Field));
	}

	float Number(const FJsonObject& From, const TCHAR* Field, float Default = 0)
	{
		double Value = Default;
		From.TryGetNumberField(Field, Value);
		return float(Value);
	}

	int32 Int(const FJsonObject& From, const TCHAR* Field, int32 Default = 0)
	{
		return int32(Number(From, Field, float(Default)));
	}

	bool Bool(const FJsonObject& From, const TCHAR* Field, bool bDefault = false)
	{
		bool bValue = bDefault;
		From.TryGetBoolField(Field, bValue);
		return bValue;
	}

	FVector Vector(const FJsonObject& From, const TCHAR* Field, const FVector& Default)
	{
		const FValues* Found = nullptr;
		if (!From.TryGetArrayField(Field, Found) || Found->Num() != 3)
		{
			return Default;
		}
		return FVector((*Found)[0]->AsNumber(), (*Found)[1]->AsNumber(), (*Found)[2]->AsNumber());
	}

	const FValues& Array(const FJsonObject& From, const TCHAR* Field)
	{
		static const FValues None;
		const FValues* Found = nullptr;
		return From.TryGetArrayField(Field, Found) ? *Found : None;
	}

	double Volume(const FBreakPart& Part)
	{
		const double Box = Part.Size.X * Part.Size.Y * Part.Size.Z;
		return Part.Shape == EBreakShape::Box ? Box : Part.Shape == EBreakShape::Cylinder ? Box * 0.785 : Box * 0.524;
	}
}

bool FBreakData::Load(const FString& Breakables, const FString& SafePlaces)
{
	*this = FBreakData();
	const FObject Root = Parse(Breakables);
	const FObject* List = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("kinds"), List))
	{
		Problems.Add(TEXT("breakables.json cannot be read"));
		return false;
	}
	for (const auto& Entry : (*List)->Values)
	{
		ReadKind(FName(*Entry.Key), *Entry.Value->AsObject());
	}

	const FObject* Block = nullptr;
	if (Root->TryGetObjectField(TEXT("limits"), Block))
	{
		const FJsonObject& From = **Block;
		Limits.Active = FMath::Clamp(Int(From, TEXT("active"), Limits.Active), 8, 400);
		Limits.PerBreak = FMath::Clamp(Int(From, TEXT("per_break"), Limits.PerBreak), 1, Limits.Active);
		Limits.PerFrame = FMath::Clamp(Int(From, TEXT("per_frame"), Limits.PerFrame), 1, Limits.Active);
		Limits.Resting = FMath::Clamp(Int(From, TEXT("resting"), Limits.Resting), 8, 4000);
		Limits.Small = FMath::Clamp(Int(From, TEXT("small"), Limits.Small), 8, 4000);
		Limits.Solid = FMath::Clamp(Int(From, TEXT("solid"), Limits.Solid), 16, 1000);
		Limits.ActiveSeconds = Number(From, TEXT("active_seconds"), Limits.ActiveSeconds);
		Limits.RestSeconds = Number(From, TEXT("rest_seconds"), Limits.RestSeconds);
		Limits.Far = Number(From, TEXT("far"), Limits.Far);
	}

	ReadMeshes(*Root);

	if (const FObject Places = Parse(SafePlaces); Places.IsValid())
	{
		for (const TSharedPtr<FJsonValue>& Value : Array(*Places, TEXT("places")))
		{
			const FJsonObject& From = *Value->AsObject();
			FBreakSafePlace Place;
			Place.Id = Name(From, TEXT("id"));
			Place.At = Vector(From, TEXT("at"), FVector(0, 0, 0));
			Place.Radius = Number(From, TEXT("radius"), 15);
			Safe.Add(Place);
		}
	}
	else
	{
		Problems.Add(TEXT("safe_places.json cannot be read, churches are not safe"));
	}
	return Kinds.Num() > 0;
}

void FBreakData::ReadMeshes(const FJsonObject& Root)
{
	for (const TSharedPtr<FJsonValue>& Value : Array(Root, TEXT("meshes")))
	{
		const FJsonObject& From = *Value->AsObject();
		FBreakMesh Mesh;
		Mesh.Name = String(From, TEXT("mesh"));
		Mesh.Kind = Name(From, TEXT("kind"));
		Mesh.Yaw = Number(From, TEXT("yaw"));
		Mesh.bWith = Bool(From, TEXT("with"));
		Mesh.bAlong = Bool(From, TEXT("along"));
		Mesh.bMiddle = Bool(From, TEXT("middle"));
		Mesh.Up = Number(From, TEXT("up"));
		Mesh.Reach = Number(From, TEXT("reach"));
		if (Mesh.Name.IsEmpty() || ((!Mesh.bWith || Mesh.Reach > 0) && FindKind(Mesh.Kind) == INDEX_NONE))
		{
			Problems.Add(TEXT("mesh ") + Mesh.Name + TEXT(": no kind ") + Mesh.Kind.ToString());
			continue;
		}
		Meshes.Add(Mesh);
	}
}

void FBreakData::AddKinds(const FString& Breakables, const FString& File)
{
	const FObject Root = Parse(Breakables);
	const FObject* List = nullptr;
	if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("kinds"), List))
	{
		Problems.Add(File + TEXT(" cannot be read"));
		return;
	}
	Folder = String(*Root, TEXT("mesh_folder"));
	for (const auto& Entry : (*List)->Values)
	{
		const FName Id(*Entry.Key);
		const FJsonObject& From = *Entry.Value->AsObject();
		const FName Like = Name(From, TEXT("like"));
		if (const int32 Old = FindKind(Id); Old != INDEX_NONE && From.HasField(TEXT("_change")))
		{
			ReadLooks(Kinds[Old], From);
			if (Array(From, TEXT("parts")).Num() > 0)
			{
				Kinds[Old].Parts.Reset();
				ReadParts(Kinds[Old], From);
			}
		}
		else if (Old != INDEX_NONE)
		{
			Problems.Add(File + TEXT(": there is already a kind ") + Id.ToString());
		}
		else if (Like.IsNone())
		{
			ReadKind(Id, From);
		}
		else if (const int32 Found = FindKind(Like); Found != INDEX_NONE)
		{
			FBreakKind Kind = Kinds[Found];
			Kind.Id = Id;
			Kind.bDrawn = Bool(From, TEXT("drawn"), Kind.bDrawn);
			ByName.Add(Id, Kinds.Num());
			Kinds.Add(Kind);
		}
		else
		{
			Problems.Add(File + TEXT(": ") + Id.ToString() + TEXT(" is like ") + Like.ToString() + TEXT(", which is not there"));
		}
	}
	ReadMeshes(*Root);
	Folder.Reset();
}

void FBreakData::ReadKind(FName Id, const FJsonObject& From)
{
	const FString Where = Id.ToString();
	FBreakKind Kind;
	Kind.Id = Id;
	Kind.Repair = Name(From, TEXT("repair"));
	Kind.Material = Name(From, TEXT("material"));
	Kind.Mass = Number(From, TEXT("mass"));
	Kind.Force = Number(From, TEXT("force"));
	Kind.Energy = Number(From, TEXT("energy"));
	Kind.Size = Vector(From, TEXT("size"), FVector(0, 0, 0));
	Kind.bProtected = Bool(From, TEXT("protected"));
	Kind.bHard = Bool(From, TEXT("hard"));
	Kind.bBuilding = Bool(From, TEXT("building"));
	Kind.bLoose = Bool(From, TEXT("loose"));
	Kind.bPower = Bool(From, TEXT("power"));
	Kind.bDrawn = Bool(From, TEXT("drawn"), true);
	Kind.bLamp = Bool(From, TEXT("lamp"));
	Kind.LeanAt = Number(From, TEXT("lean_at"), Kind.LeanAt);
	Kind.Pivot = Number(From, TEXT("pivot"));
	Kind.Seconds = Number(From, TEXT("seconds"), Kind.Seconds);
	Kind.Fall = Number(From, TEXT("fall"));
	Kind.Slack = Int(From, TEXT("slack"));
	Kind.DownAfter = Int(From, TEXT("down_after"));
	Kind.DownMost = Int(From, TEXT("down_most"));
	Kind.Tangle = Number(From, TEXT("tangle"));
	Kind.Water = Number(From, TEXT("water"));
	Kind.Danger = Number(From, TEXT("danger"));
	Kind.Mesh = String(From, TEXT("mesh"));
	Kind.MeshLean = String(From, TEXT("mesh_lean"));
	Kind.MeshBroken = String(From, TEXT("mesh_broken"));
	Kind.bFallen = Bool(From, TEXT("mesh_fallen"));
	Kind.bKeepMesh = Bool(From, TEXT("keep_mesh"));
	Kind.Explodes = FMath::Clamp(Number(From, TEXT("explodes")), 0.f, 1.f);
	ReadLooks(Kind, From);

	const auto Pose = [&](const TCHAR* Field, EBreakPose& Out, float& Degrees)
	{
		const FObject* Block = nullptr;
		if (!From.TryGetObjectField(Field, Block))
		{
			return;
		}
		const FString How = String(**Block, TEXT("how"));
		Out = How == TEXT("tilt") ? EBreakPose::Tilt : How == TEXT("swing") ? EBreakPose::Swing : How == TEXT("hang") ? EBreakPose::Hang : EBreakPose::None;
		Degrees = Number(**Block, TEXT("degrees"));
		if (Out == EBreakPose::None)
		{
			Problems.Add(Where + TEXT(": does not know the pose ") + How);
		}
	};
	Pose(TEXT("lean"), Kind.Lean, Kind.LeanDegrees);
	Pose(TEXT("broken"), Kind.Broken, Kind.BrokenDegrees);

	const FObject* Small = nullptr;
	if (From.TryGetObjectField(TEXT("small"), Small))
	{
		for (const auto& Entry : (*Small)->Values)
		{
			Kind.Small.Add(FName(*Entry.Key), int32(Entry.Value->AsNumber()));
		}
	}

	ReadParts(Kind, From);

	if (Kind.Mass <= 0 || Kind.Force <= 0 || Kind.Energy <= 0 || Kind.Size.X <= 0 || Kind.Size.Y <= 0 || Kind.Size.Z <= 0)
	{
		Problems.Add(Where + TEXT(": mass, force, energy and size must be more than nothing"));
		return;
	}
	if (Kind.Material.IsNone() || Kind.Parts.Num() == 0)
	{
		Problems.Add(Where + TEXT(": has no material or no parts"));
	}
	if (Kind.DownAfter > 0 && Kind.DownMost <= 0)
	{
		Problems.Add(Where + TEXT(": would pull down the whole row, down_most is missing"));
		Kind.DownMost = 1;
	}
	ByName.Add(Id, Kinds.Num());
	Kinds.Add(Kind);
}

FString FBreakData::PathOf(const FString& Mesh) const
{
	return Mesh.IsEmpty() || Mesh.Contains(TEXT("/")) || Folder.IsEmpty() ? Mesh : Folder + TEXT("/") + Mesh + TEXT(".") + Mesh;
}

/** What an entry with "_change" may bring, too */
void FBreakData::ReadLooks(FBreakKind& Kind, const FJsonObject& From)
{
	const auto Take = [&](const TCHAR* Field, FString& To)
	{
		const FString Path = PathOf(String(From, Field));
		To = Path.IsEmpty() ? To : Path;
	};
	Take(TEXT("mesh"), Kind.Mesh);
	Take(TEXT("mesh_lean"), Kind.MeshLean);
	Take(TEXT("mesh_broken"), Kind.MeshBroken);
	Kind.bLeanLies |= Kind.MeshLean.Contains(TEXT("_Down"));
	Kind.TipForce = Number(From, TEXT("tip_force"), Kind.TipForce);
	const FObject* Flames = nullptr;
	if (From.TryGetObjectField(TEXT("fire"), Flames))
	{
		Kind.Fire = float(Vector(**Flames, TEXT("at"), FVector(0, 0, 0.3)).Z);
	}
	if (Kind.TipForce > 0 && Kind.Lean == EBreakPose::None)
	{
		Kind.Lean = EBreakPose::Tilt;
		Kind.LeanDegrees = 86;
	}
}

void FBreakData::ReadParts(FBreakKind& Kind, const FJsonObject& From)
{
	for (const TSharedPtr<FJsonValue>& Value : Array(From, TEXT("parts")))
	{
		ReadPart(Kind, *Value->AsObject());
	}
	double Sum = 0;
	for (const FBreakPart& Part : Kind.Parts)
	{
		Sum += Part.Mass > 0 ? Part.Mass : Volume(Part);
	}
	for (FBreakPart& Part : Kind.Parts)
	{
		Part.Share = Sum > 0 ? float((Part.Mass > 0 ? Part.Mass : Volume(Part)) / Sum) : 0;
	}
}

void FBreakData::ReadPart(FBreakKind& Kind, const FJsonObject& From)
{
	FBreakPart Part;
	const FString Shape = String(From, TEXT("shape")), Look = String(From, TEXT("look"));
	Part.Shape = Shape == TEXT("cylinder") ? EBreakShape::Cylinder : Shape == TEXT("ball") ? EBreakShape::Ball : EBreakShape::Box;
	Part.Look = Look == TEXT("glass") ? EBreakLook::Glass : Look == TEXT("leaves") ? EBreakLook::Leaves : EBreakLook::Solid;
	Part.Size = Vector(From, TEXT("size"), Part.Size);
	Part.At = Vector(From, TEXT("at"), Part.At);
	Part.Turn = Vector(From, TEXT("turn"), Part.Turn);
	Part.Colour = Vector(From, TEXT("colour"), Part.Colour);
	Part.Comes = FMath::Clamp(Int(From, TEXT("comes"), 2), 0, 2);
	Part.From = FMath::Clamp(Int(From, TEXT("from")), 0, 2);
	Part.Split = FMath::Clamp(Int(From, TEXT("split"), 1), 1, 8);
	Part.bFixed = Bool(From, TEXT("fixed"));
	Part.bCloth = Bool(From, TEXT("cloth"));
	Part.Mass = Number(From, TEXT("mass"));
	Part.Mesh = PathOf(String(From, TEXT("mesh")));
	// a mesh cannot be cut
	Part.Split = Part.Mesh.IsEmpty() ? Part.Split : 1;

	// a wall of stones or a field of tiles in one line
	const FVector Grid = Vector(From, TEXT("grid"), FVector(1, 1, 1));
	const FVector Step = Vector(From, TEXT("step"), Part.Size);
	const float Upper = Number(From, TEXT("upper"), 0);
	const int32 NumX = FMath::Max(1, int32(Grid.X)), NumY = FMath::Max(1, int32(Grid.Y)), NumZ = FMath::Max(1, int32(Grid.Z));
	const FVector Middle = Part.At;
	for (int32 z = 0; z < NumZ; ++z)
	{
		for (int32 y = 0; y < NumY; ++y)
		{
			for (int32 x = 0; x < NumX; ++x)
			{
				FBreakPart One = Part;
				One.At = Middle + FVector((x - (NumX - 1) * 0.5) * Step.X, (y - (NumY - 1) * 0.5) * Step.Y, (z - (NumZ - 1) * 0.5) * Step.Z);
				// the upper share comes off first
				if (Upper > 0 && Part.Comes == 2 && z >= NumZ * (1 - Upper))
				{
					One.Comes = 1;
				}
				Kind.Parts.Add(One);
			}
		}
	}
}

int32 FBreakData::FindKind(FName Id) const
{
	const int32* Found = ByName.Find(Id);
	return Found ? *Found : INDEX_NONE;
}

const FBreakMesh* FBreakData::FindMesh(const FString& MeshName) const
{
	const FBreakMesh* Best = nullptr;
	for (const FBreakMesh& One : Meshes)
	{
		if (MeshName.StartsWith(One.Name) && (!Best || One.Name.Len() > Best->Name.Len()))
		{
			Best = &One;
		}
	}
	return Best;
}
