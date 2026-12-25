#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/** Short ways to read JSON for the files of this module */
namespace AnimalJson
{
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	inline void Read(const FJsonObject& From, const TCHAR* Field, float& To)
	{
		double Value = To;
		From.TryGetNumberField(Field, Value);
		To = float(Value);
	}
	inline void Read(const FJsonObject& From, const TCHAR* Field, int32& To)
	{
		double Value = To;
		From.TryGetNumberField(Field, Value);
		To = int32(Value);
	}
	inline void Read(const FJsonObject& From, const TCHAR* Field, bool& To) { From.TryGetBoolField(Field, To); }
	inline void Read(const FJsonObject& From, const TCHAR* Field, FName& To)
	{
		FString Value;
		if (From.TryGetStringField(Field, Value))
		{
			To = FName(*Value);
		}
	}
	inline const FValues* List(const FJsonObject& From, const TCHAR* Field)
	{
		const FValues* Found = nullptr;
		return From.TryGetArrayField(Field, Found) ? Found : nullptr;
	}
	/** [a, b] */
	inline bool Pair(const FJsonObject& From, const TCHAR* Field, float& A, float& B)
	{
		const FValues* Found = List(From, Field);
		if (!Found || Found->Num() < 2)
		{
			return false;
		}
		A = float((*Found)[0]->AsNumber());
		B = float((*Found)[1]->AsNumber());
		return true;
	}
	inline bool Point(const FJsonObject& From, const TCHAR* Field, FVector2D& To)
	{
		const FValues* Found = List(From, Field);
		if (!Found || Found->Num() < 2)
		{
			return false;
		}
		To = FVector2D((*Found)[0]->AsNumber(), (*Found)[1]->AsNumber());
		return true;
	}
}
