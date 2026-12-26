#include "HoamatFieldsData.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* const RoleNames[] = { TEXT("plants"), TEXT("post"), TEXT("wires"), TEXT("net"), TEXT("sidenet"), TEXT("end"), TEXT("pole"), TEXT("gate"), TEXT("tree"), TEXT("shrub") };
	static_assert(sizeof(RoleNames) / sizeof(RoleNames[0]) == size_t(EFieldsRole::Count));
	static_assert(sizeof(FFieldsPacked) == 24);

	using FJson = TSharedPtr<FJsonObject>;

	void Number(const FJson& From, const TCHAR* Name, float& Out)
	{
		double Value = 0;
		if (From->TryGetNumberField(Name, Value))
		{
			Out = float(Value);
		}
	}

	void Number(const FJson& From, const TCHAR* Name, int32& Out)
	{
		double Value = 0;
		if (From->TryGetNumberField(Name, Value))
		{
			Out = int32(Value);
		}
	}

	FName Word(const FJson& From, const TCHAR* Name)
	{
		FString Value;
		return From->TryGetStringField(Name, Value) && !Value.IsEmpty() ? FName(*Value) : FName();
	}

	template <class T>
	T Take(const uint8* From)
	{
		T Out;
		FMemory::Memcpy(&Out, From, sizeof(T));
		return Out;
	}
}

bool FFieldsCatalog::Load(const FString& Text)
{
	*this = FFieldsCatalog();
	FJson Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		Problems.Add(TEXT("fields.json cannot be read"));
		return false;
	}
	const FJson* Part = nullptr;
	if (Root->TryGetObjectField(TEXT("rings"), Part))
	{
		Number(*Part, TEXT("near"), Rings.Near);
		Number(*Part, TEXT("near_leave"), Rings.NearLeave);
		Number(*Part, TEXT("cells"), Rings.Cells);
		Number(*Part, TEXT("cells_leave"), Rings.CellsLeave);
		Number(*Part, TEXT("cards"), Rings.Cards);
		Number(*Part, TEXT("cards_leave"), Rings.CardsLeave);
		Number(*Part, TEXT("far"), Rings.Far);
		Number(*Part, TEXT("far_leave"), Rings.FarLeave);
		Number(*Part, TEXT("solid"), Rings.Solid);
		Number(*Part, TEXT("solid_leave"), Rings.SolidLeave);
		Number(*Part, TEXT("ground"), Rings.Ground);
	}
	if (!(Rings.Solid < Rings.SolidLeave && Rings.SolidLeave <= Rings.Near && Rings.Near < Rings.NearLeave && Rings.NearLeave < Rings.Cells
		&& Rings.Cells < Rings.CellsLeave && Rings.CellsLeave < Rings.Cards && Rings.Cards < Rings.CardsLeave && Rings.CardsLeave < Rings.Far && Rings.Far < Rings.FarLeave))
	{
		Problems.Add(TEXT("rings: every distance has to be larger than the one before it"));
		Rings = FFieldsRings();
	}
	if (Root->TryGetObjectField(TEXT("budget"), Part))
	{
		Number(*Part, TEXT("apply_ms"), Budget.ApplyMilliseconds);
		Number(*Part, TEXT("ground_ms"), Budget.GroundMilliseconds);
		Number(*Part, TEXT("jobs"), Budget.Jobs);
		Number(*Part, TEXT("reads"), Budget.Reads);
		Number(*Part, TEXT("instances_per_step"), Budget.InstancesPerStep);
		Number(*Part, TEXT("things_per_frame"), Budget.ThingsPerFrame);
	}
	if (Root->TryGetObjectField(TEXT("roles"), Part))
	{
		for (int32 i = 0; i < int32(EFieldsRole::Count); ++i)
		{
			const FJson* One = nullptr;
			if (!(*Part)->TryGetObjectField(RoleNames[i], One))
			{
				Problems.Add(FString(TEXT("roles: no ")) + RoleNames[i]);
				continue;
			}
			FFieldsRoleRule& Rule = Rules[i];
			Number(*One, TEXT("lean"), Rule.Lean);
			Number(*One, TEXT("broken"), Rule.Broken);
			Number(*One, TEXT("drop"), Rule.Drop);
			Number(*One, TEXT("seconds"), Rule.Seconds);
			(*One)->TryGetBoolField(TEXT("swap"), Rule.bSwap);
			(*One)->TryGetBoolField(TEXT("hide"), Rule.bHide);
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Root->TryGetArrayField(TEXT("types"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const FJson One = Value->AsObject();
			FFieldsType Type;
			Type.Name = Word(One, TEXT("name"));
			Type.StandIn = Word(One, TEXT("standin"));
			Type.Winter = Word(One, TEXT("winter"));
			Number(One, TEXT("length"), Type.Length);
			Number(One, TEXT("height"), Type.Height);
			Number(One, TEXT("width"), Type.Width);
			Number(One, TEXT("far"), Type.Far);
			One->TryGetBoolField(TEXT("start"), Type.bStart);
			One->TryGetBoolField(TEXT("seasons"), Type.bSeasons);
			const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
			if (One->TryGetArrayField(TEXT("broken"), Names))
			{
				for (const TSharedPtr<FJsonValue>& Name : *Names)
				{
					Type.Broken.Add(FName(*Name->AsString()));
				}
			}
			const FString Role = Word(One, TEXT("role")).ToString();
			int32 Found = INDEX_NONE;
			for (int32 i = 0; i < int32(EFieldsRole::Count); ++i)
			{
				if (Role == RoleNames[i])
				{
					Found = i;
				}
			}
			if (Found == INDEX_NONE)
			{
				Problems.Add(FString(TEXT("types: unknown role of ")) + Type.Name.ToString());
				Found = 0;
			}
			Type.Role = EFieldsRole(Found);
			// the place in the list is the number in the tile files, so nothing may be left out
			Types.Add(Type);
		}
	}
	if (Root->TryGetArrayField(TEXT("kinds"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			FFieldsKind Kind;
			Kind.Name = Word(Value->AsObject(), TEXT("name"));
			Kind.Thing = Word(Value->AsObject(), TEXT("thing"));
			Kinds.Add(Kind);
		}
	}
	if (Root->TryGetArrayField(TEXT("trees"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			FTrunk Trunk;
			Number(Value->AsObject(), TEXT("to"), Trunk.To);
			Trunk.Thing = Word(Value->AsObject(), TEXT("thing"));
			Trunks.Add(Trunk);
		}
	}
	if (Root->TryGetArrayField(TEXT("places"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			Places.Add(Value->AsString());
		}
	}
	if (Types.Num() == 0 || Kinds.Num() == 0)
	{
		Problems.Add(TEXT("fields.json has no types or no kinds"));
		return false;
	}
	return true;
}

FName FFieldsCatalog::ThingOf(int32 Kind, float Trunk) const
{
	if (!Kinds[Kind].Thing.IsNone())
	{
		return Kinds[Kind].Thing;
	}
	for (const FTrunk& One : Trunks)
	{
		if (Trunk <= One.To)
		{
			return One.Thing;
		}
	}
	return FName();
}

// --- tile

FVector FFieldsTile::PlaceOf(const FFieldsPacked& One) const
{
	constexpr double Step = (Size + 2 * Rim) / 65536;
	return FVector(X * Size - Rim + One.X * Step, Z * Size - Rim + One.Z * Step, One.Height);
}

bool FFieldsTile::Read(const TArray<uint8>& Bytes, const FFieldsCatalog& Catalog, FString& Problem)
{
	constexpr int64 Head = 24, PerGroup = 32;
	const int64 Num = Bytes.Num();
	const uint8* Data = Bytes.GetData();
	if (Num < Head || FMemory::Memcmp(Data, "HFI1", 4) != 0 || Take<uint32>(Data + 4) != 1)
	{
		Problem = TEXT("this is no tile of fields");
		return false;
	}
	X = Take<int32>(Data + 8);
	Z = Take<int32>(Data + 12);
	const int64 NumAll = Take<uint32>(Data + 16), NumGroups = Take<uint32>(Data + 20);
	if (Num != Head + NumAll * int64(sizeof(FFieldsPacked)) + NumGroups * PerGroup)
	{
		Problem = TEXT("the size of the tile is wrong");
		return false;
	}
	All.SetNum(int32(NumAll));
	if (NumAll > 0)
	{
		FMemory::Memcpy(All.GetData(), Data + Head, NumAll * sizeof(FFieldsPacked));
	}
	Groups.SetNum(int32(NumGroups));
	const uint8* From = Data + Head + NumAll * int64(sizeof(FFieldsPacked));
	for (int32 i = 0; i < NumGroups; ++i, From += PerGroup)
	{
		FFieldsGroup& Group = Groups[i];
		Group.First = Take<uint32>(From);
		Group.Count = Take<uint16>(From + 4);
		Group.Kind = From[6];
		Group.Field = Take<uint32>(From + 8);
		Group.Row = Take<uint16>(From + 12);
		Group.Section = Take<int16>(From + 14);
		const uint32 Prev = Take<uint32>(From + 16), Next = Take<uint32>(From + 20);
		// 4 is this tile itself
		Group.Prev = Prev < NumGroups && From[24] == 4 ? int32(Prev) : INDEX_NONE;
		Group.Next = Next < NumGroups && From[25] == 4 ? int32(Next) : INDEX_NONE;
		if (int64(Group.First) + Group.Count > NumAll || Group.Count == 0 || Group.Kind >= Catalog.Kinds.Num())
		{
			Problem = TEXT("a group of the tile is wrong");
			return false;
		}
		int32 Best = INDEX_NONE;
		for (int32 k = 0; k < Group.Count; ++k)
		{
			const FFieldsPacked& One = All[int32(Group.First) + k];
			if (One.Type >= Catalog.Types.Num())
			{
				Problem = TEXT("the tile has a type that fields.json does not know");
				return false;
			}
			// the plants are in the middle of the section and know its length
			if (Best == INDEX_NONE || (Catalog.Types[One.Type].Role == EFieldsRole::Plants && Catalog.Types[All[Best].Type].Role != EFieldsRole::Plants))
			{
				Best = int32(Group.First) + k;
			}
		}
		const FFieldsPacked& Main = All[Best];
		const FFieldsType& Type = Catalog.Types[Main.Type];
		Group.Foot = PlaceOf(Main);
		Group.Yaw = YawOf(Main);
		Group.Length = Type.Length * Main.ScaleX / 128.f;
		if (Type.bStart)
		{
			const float Angle = FMath::DegreesToRadians(Group.Yaw);
			Group.Foot = Group.Foot + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * (Group.Length / 2);
		}
		if (Type.Role == EFieldsRole::Tree)
		{
			// young ones are thinner for their height
			const float Height = Type.Height * Main.ScaleZ / 128.f;
			Group.Trunk = Height / (Height < 8 ? 45.f : 35.f) * 100;
		}
		const int32 CellX = FMath::Clamp(int32((Group.Foot.X - X * Size) / CellSize), 0, 3), CellZ = FMath::Clamp(int32((Group.Foot.Y - Z * Size) / CellSize), 0, 3);
		Group.Cell = uint8(CellZ * 4 + CellX);
		OfCell[Group.Cell].Add(i);
	}
	// sections are turned by half a turn at random in the file; what breaks needs one direction for the whole row
	for (FFieldsGroup& Group : Groups)
	{
		if (Group.Section < 0)
		{
			continue;
		}
		const int32 Other = Group.Next != INDEX_NONE ? Group.Next : Group.Prev;
		if (Other == INDEX_NONE)
		{
			continue;
		}
		const FVector Way = (Groups[Other].Foot - Group.Foot) * (Group.Next != INDEX_NONE ? 1 : -1);
		const float Angle = FMath::DegreesToRadians(Group.Yaw);
		if (Way.X * FMath::Cos(Angle) + Way.Y * FMath::Sin(Angle) < 0)
		{
			Group.Yaw = Group.Yaw >= 180 ? Group.Yaw - 180 : Group.Yaw + 180;
		}
	}
	return true;
}

// --- pack

int64 FFieldsPack::HeadSize(const TArray<uint8>& First)
{
	if (First.Num() < 8 || FMemory::Memcmp(First.GetData(), "HFP1", 4) != 0)
	{
		return 0;
	}
	return 8 + 32 * int64(Take<uint32>(First.GetData() + 4));
}

bool FFieldsPack::ReadHead(const TArray<uint8>& Head)
{
	const int64 Need = HeadSize(Head);
	if (Need == 0 || Head.Num() < Need)
	{
		return false;
	}
	Entries.SetNum(int32((Need - 8) / 32));
	const uint8* From = Head.GetData() + 8;
	for (FEntry& One : Entries)
	{
		One.X = Take<int32>(From);
		One.Z = Take<int32>(From + 4);
		FPart* const Parts[] = { &One.Rows, &One.Ground };
		for (int32 i = 0; i < 2; ++i)
		{
			Parts[i]->At = Take<uint32>(From + 8 + i * 12);
			Parts[i]->Packed = Take<uint32>(From + 12 + i * 12);
			Parts[i]->Full = Take<uint32>(From + 16 + i * 12);
		}
		From += 32;
	}
	return true;
}
