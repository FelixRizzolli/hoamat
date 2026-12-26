#include "HoamatTrafficSettings.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace HoamatTraffic
{
	namespace
	{
		template <int32 N>
		bool ReadList(const FJsonObject& Json, const TCHAR* Name, float (&Out)[N], FString& Error)
		{
			const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
			if (!Json.TryGetArrayField(Name, List) || List->Num() != N)
			{
				Error = FString::Printf(TEXT("traffic.json: %s needs %d numbers"), Name, N);
				return false;
			}
			for (int32 i = 0; i < N; ++i)
			{
				Out[i] = float((*List)[i]->AsNumber());
			}
			return true;
		}

		float Number(const FJsonObject& Json, const TCHAR* Name, float Default)
		{
			double Out = Default;
			Json.TryGetNumberField(Name, Out);
			return float(Out);
		}
	}

	FString DataFolder()
	{
		return FPaths::ProjectContentDir() / TEXT("Hoamat/Traffic");
	}

	bool ReadSettings(FSettings& Set, TMap<FString, FString>& Maps, FString& Error)
	{
		FString Text;
		TSharedPtr<FJsonObject> Json;
		const FString File = DataFolder() / TEXT("traffic.json");
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json)
		{
			Error = TEXT("cannot read ") + File;
			return false;
		}
		const TSharedPtr<FJsonObject>* Object;
		if (Json->TryGetObjectField(TEXT("maps"), Object))
		{
			for (const auto& Pair : (*Object)->Values)
			{
				Maps.Add(FString(Pair.Key), Pair.Value->AsString());
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Json->TryGetArrayField(TEXT("kinds"), List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				const FJsonObject& From = *Value->AsObject();
				FKind Kind;
				Kind.Name = *From.GetStringField(TEXT("name"));
				Kind.Length = Number(From, TEXT("length"), Kind.Length);
				Kind.Width = Number(From, TEXT("width"), Kind.Width);
				Kind.Height = Number(From, TEXT("height"), Kind.Height);
				Kind.Wheelbase = Number(From, TEXT("wheelbase"), Kind.Wheelbase);
				Kind.RearAxle = Number(From, TEXT("rearAxle"), Kind.RearAxle);
				Kind.TopSpeed = Number(From, TEXT("topSpeed"), 160) / 3.6f;
				Kind.Pull = Number(From, TEXT("pull"), Kind.Pull);
				Kind.Brake = Number(From, TEXT("brake"), Kind.Brake);
				Kind.Bends = Number(From, TEXT("bends"), Kind.Bends);
				Kind.Wet = Number(From, TEXT("wet"), Kind.Wet);
				Kind.bTwoWheels = Kind.Width < 1;
				const FString Roads = From.GetStringField(TEXT("roads"));
				From.TryGetBoolField(TEXT("calls"), Kind.bCalls);
				Kind.Roads = Roads == TEXT("bus") ? ERoads::Bus : Roads == TEXT("slow") ? ERoads::Slow : Roads == TEXT("rescue") ? ERoads::Rescue : ERoads::Car;
				if (!ReadList(From, TEXT("weekday"), Kind.Hours[0], Error) || !ReadList(From, TEXT("weekend"), Kind.Hours[1], Error)
					|| !ReadList(From, TEXT("months"), Kind.Months, Error) || !ReadList(From, TEXT("classes"), Kind.Classes, Error))
				{
					return false;
				}
				Set.Kinds.Add(Kind);
			}
		}
		if (Json->TryGetArrayField(TEXT("areas"), List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				const FJsonObject& From = *Value->AsObject();
				FBusyArea Area;
				Area.P = FVector2f(Number(From, TEXT("x"), 0), Number(From, TEXT("y"), 0));
				Area.Radius = Number(From, TEXT("radius"), 0);
				Area.Factor = Number(From, TEXT("factor"), 1);
				Set.Areas.Add(Area);
			}
		}
		const TSharedPtr<FJsonObject>* Hours;
		if (Set.Kinds.Num() == 0 || !ReadList(*Json, TEXT("flow"), Set.Flow, Error)
			|| !Json->TryGetObjectField(TEXT("flowHours"), Hours) || !ReadList(**Hours, TEXT("weekday"), Set.FlowHours[0], Error)
			|| !ReadList(**Hours, TEXT("weekend"), Set.FlowHours[1], Error)
			|| !Json->TryGetObjectField(TEXT("walkerHours"), Hours) || !ReadList(**Hours, TEXT("weekday"), Set.WalkerHours[0], Error)
			|| !ReadList(**Hours, TEXT("weekend"), Set.WalkerHours[1], Error))
		{
			Error = Error.IsEmpty() ? TEXT("traffic.json: kinds, flowHours or walkerHours are missing") : Error;
			return false;
		}
		if (Json->TryGetObjectField(TEXT("walkersPerKm"), Object))
		{
			const TCHAR* Names[] = { TEXT("pavement"), TEXT("verge"), TEXT("path"), TEXT("crossing"), TEXT("steps") };
			for (int32 i = 0; i < 5; ++i)
			{
				Set.WalkersPerKm[i] = Number(**Object, Names[i], 0);
			}
		}
		Set.MostVehicles = int32(Number(*Json, TEXT("mostVehicles"), Set.MostVehicles));
		Set.MostWalkers = int32(Number(*Json, TEXT("mostWalkers"), Set.MostWalkers));
		Set.VehicleRadius = Number(*Json, TEXT("vehicleRadius"), Set.VehicleRadius);
		Set.WalkerRadius = Number(*Json, TEXT("walkerRadius"), Set.WalkerRadius);
		Set.TownFactor = Number(*Json, TEXT("townFactor"), Set.TownFactor);
		Set.WalkerWet = Number(*Json, TEXT("walkerWet"), Set.WalkerWet);
		Set.Parked = Number(*Json, TEXT("parked"), Set.Parked);
		Set.HornAfter = Number(*Json, TEXT("hornAfter"), Set.HornAfter);
		return true;
	}

	bool ReadNetwork(const FString& Name, FNetwork& Net, FString& Error)
	{
		TArray64<uint8> Bytes;
		const FString File = DataFolder() / Name + TEXT(".lanes");
		if (!FFileHelper::LoadFileToArray(Bytes, *File))
		{
			Error = TEXT("cannot read ") + File;
			return false;
		}
		if (!Net.Load(Bytes.GetData(), Bytes.Num(), Error))
		{
			return false;
		}
		// bus stops are a file of their own and may be missing
		FString Text;
		TSharedPtr<FJsonObject> Json;
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (FFileHelper::LoadFileToString(Text, *(DataFolder() / Name + TEXT(".stops.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json && Json->TryGetArrayField(TEXT("stops"), List))
		{
			for (const TSharedPtr<FJsonValue>& Value : *List)
			{
				const TArray<TSharedPtr<FJsonValue>>& At = Value->AsObject()->GetArrayField(TEXT("at"));
				if (At.Num() == 3)
				{
					Net.AddStop(FVector3f(float(At[0]->AsNumber()), float(At[1]->AsNumber()), float(At[2]->AsNumber())));
				}
			}
		}
		return true;
	}
}
