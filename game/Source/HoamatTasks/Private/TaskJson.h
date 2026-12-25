#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HoamatTaskData.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/** Short ways to read and write JSON for the files of this module */
namespace TaskJson
{
	using FObject = TSharedPtr<FJsonObject>;
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	inline FObject Parse(const FString& Text)
	{
		FObject Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root))
		{
			Root.Reset();
		}
		return Root;
	}

	inline FString Write(const TSharedRef<FJsonObject>& Object)
	{
		FString Text;
		const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Object, Writer);
		return Text;
	}

	inline FString String(const FJsonObject& From, const TCHAR* Field)
	{
		FString Value;
		From.TryGetStringField(Field, Value);
		return Value;
	}

	inline FName Name(const FJsonObject& From, const TCHAR* Field)
	{
		return FName(*String(From, Field));
	}

	inline double Double(const FJsonObject& From, const TCHAR* Field, double Default = 0)
	{
		double Value = Default;
		From.TryGetNumberField(Field, Value);
		return Value;
	}

	inline float Number(const FJsonObject& From, const TCHAR* Field, float Default = 0)
	{
		return float(Double(From, Field, Default));
	}

	inline int32 Int(const FJsonObject& From, const TCHAR* Field, int32 Default = 0)
	{
		return int32(Double(From, Field, Default));
	}

	inline bool Bool(const FJsonObject& From, const TCHAR* Field, bool bDefault = false)
	{
		bool bValue = bDefault;
		From.TryGetBoolField(Field, bValue);
		return bValue;
	}

	inline FObject Object(const FJsonObject& From, const TCHAR* Field)
	{
		const FObject* Found = nullptr;
		return From.TryGetObjectField(Field, Found) ? *Found : FObject();
	}

	inline const FValues& Array(const FJsonObject& From, const TCHAR* Field)
	{
		static const FValues None;
		const FValues* Found = nullptr;
		return From.TryGetArrayField(Field, Found) ? *Found : None;
	}

	inline TArray<FName> Names(const FJsonObject& From, const TCHAR* Field)
	{
		TArray<FName> Out;
		for (const TSharedPtr<FJsonValue>& Value : Array(From, Field))
		{
			Out.Add(FName(*Value->AsString()));
		}
		return Out;
	}

	inline FTaskText Text(const FJsonObject& From)
	{
		FTaskText Out;
		From.TryGetStringField(TEXT("de"), Out.De);
		From.TryGetStringField(TEXT("it"), Out.It);
		From.TryGetStringField(TEXT("en"), Out.En);
		From.TryGetStringField(TEXT("dialect"), Out.Dialect);
		return Out;
	}

	inline FTaskText Text(const FJsonObject& From, const TCHAR* Field)
	{
		const FObject Found = Object(From, Field);
		return Found.IsValid() ? Text(*Found) : FTaskText();
	}

	/** "HH:MM" in minutes, -1 if it is none */
	inline int32 Time(const FString& Value)
	{
		if (Value.Len() != 5 || Value[2] != TEXT(':'))
		{
			return -1;
		}
		return FCString::Atoi(*Value.Left(2)) * 60 + FCString::Atoi(*Value.Right(2));
	}

	inline FVector2D Point(const FValues& Values)
	{
		return Values.Num() >= 2 ? FVector2D(Values[0]->AsNumber(), Values[1]->AsNumber()) : FVector2D::ZeroVector;
	}

	inline TSharedPtr<FJsonValue> Value(const FString& In) { return MakeShared<FJsonValueString>(In); }
	inline TSharedPtr<FJsonValue> Value(double In) { return MakeShared<FJsonValueNumber>(In); }
	inline TSharedPtr<FJsonValue> Value(const TSharedPtr<FJsonObject>& In) { return MakeShared<FJsonValueObject>(In); }

	inline FValues Values(const FVector2D& In)
	{
		FValues Out;
		Out.Add(Value(double(In.X)));
		Out.Add(Value(double(In.Y)));
		return Out;
	}

	inline void SetName(FJsonObject& To, const TCHAR* Field, FName In)
	{
		if (!In.IsNone())
		{
			To.SetStringField(Field, In.ToString());
		}
	}
}
