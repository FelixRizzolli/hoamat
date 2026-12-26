#include "HoamatSkyData.h"

#include "HoamatSkyLog.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	TSharedPtr<FJsonObject> ReadFile(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json)
		{
			UE_LOG(LogHoamatSky, Error, TEXT("Cannot read %s"), *Path);
			return nullptr;
		}
		return Json;
	}

	template <typename StructType>
	bool ReadList(const FString& Path, const TCHAR* Field, TArray<StructType>& Out)
	{
		const TSharedPtr<FJsonObject> Json = ReadFile(Path);
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Json || !Json->TryGetArrayField(Field, Values) || !FJsonObjectConverter::JsonArrayToUStruct(*Values, &Out))
		{
			UE_LOG(LogHoamatSky, Error, TEXT("%s: no valid list %s"), *Path, Field);
			return false;
		}
		return Out.Num() > 0;
	}
}

bool FHoamatSkyData::Load(const FString& Folder)
{
	const TSharedPtr<FJsonObject> LightJson = ReadFile(Folder / TEXT("look.json"));
	if (!LightJson || !FJsonObjectConverter::JsonObjectToUStruct(LightJson.ToSharedRef(), &Light))
	{
		return false;
	}
	if (const TSharedPtr<FJsonObject> Mountains = ReadFile(Folder / TEXT("horizon.json")))
	{
		for (const TSharedPtr<FJsonValue>& Value : Mountains->GetArrayField(TEXT("Montan")))
		{
			Horizon.Add(Value->AsNumber());
		}
	}
	return ReadList(Folder / TEXT("presets.json"), TEXT("presets"), Presets) && ReadList(Folder / TEXT("quality.json"), TEXT("levels"), Qualities);
}

float FHoamatSkyData::HorizonAt(float Azimuth) const
{
	if (Horizon.IsEmpty())
	{
		return 0;
	}
	const float Place = FMath::Fmod(Azimuth + 360, 360.f) / 360 * Horizon.Num();
	const int32 First = FMath::FloorToInt32(Place);
	return FMath::Lerp(Horizon[First % Horizon.Num()], Horizon[(First + 1) % Horizon.Num()], Place - First);
}
