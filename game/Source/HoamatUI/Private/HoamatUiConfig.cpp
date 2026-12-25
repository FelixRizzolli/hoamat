#include "HoamatUiConfig.h"

#include "Dom/JsonObject.h"
#include "HoamatUiText.h"

const FHoamatUiConfig& FHoamatUiConfig::Get()
{
	static const FHoamatUiConfig Config = []
	{
		FHoamatUiConfig Out;
		const TSharedPtr<FJsonObject> Data = HoamatUi::LoadJson(TEXT("UI/ui.json"));
		Data->TryGetStringField(TEXT("vehicleCatalog"), Out.Catalog);
		Data->TryGetStringField(TEXT("titleMap"), Out.TitleMap);
		Data->TryGetStringField(TEXT("creatorMap"), Out.CreatorMap);
		Data->TryGetBoolField(TEXT("creator"), Out.bCreator);
		const TSharedPtr<FJsonObject>* Kinds;
		if (Data->TryGetObjectField(TEXT("vehicleKinds"), Kinds))
		{
			for (const auto& Kind : (*Kinds)->Values)
			{
				Out.Kinds.Add(FName(*Kind.Key), Kind.Value->AsString());
			}
		}
		TArray<FString> Places;
		Data->TryGetStringArrayField(TEXT("startPlaces"), Places);
		for (const FString& Place : Places)
		{
			Out.StartPlaces.Emplace(*Place);
		}
		Data->TryGetNumberField(TEXT("messageSeconds"), Out.MessageSeconds);
		Data->TryGetNumberField(TEXT("rememberedMessages"), Out.RememberedMessages);
		Data->TryGetNumberField(TEXT("hiddenAfterSeconds"), Out.HiddenAfterSeconds);
		Data->TryGetNumberField(TEXT("arrivalMetres"), Out.ArrivalMetres);
		Data->TryGetNumberField(TEXT("lostRouteMetres"), Out.LostRouteMetres);
		Data->TryGetNumberField(TEXT("holdSeconds"), Out.HoldSeconds);
		Data->TryGetNumberField(TEXT("damageShownFrom"), Out.DamageShownFrom);
		Data->TryGetNumberField(TEXT("steepPercent"), Out.SteepPercent);
		Data->TryGetNumberField(TEXT("minimapScale"), Out.MinimapScale);
		Data->TryGetNumberField(TEXT("photoRadiusMetres"), Out.PhotoRadiusMetres);
		Data->TryGetNumberField(TEXT("photoSpeedMetres"), Out.PhotoSpeedMetres);
		return Out;
	}();
	return Config;
}

FString FHoamatUiConfig::KindOf(FName Vehicle) const
{
	const FString* Kind = Kinds.Find(Vehicle);
	return Kind ? *Kind : TEXT("car");
}
