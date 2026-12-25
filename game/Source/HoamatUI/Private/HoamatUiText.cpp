#include "HoamatUiText.h"

#include "Dom/JsonObject.h"
#include "HoamatUiLog.h"
#include "InputCoreTypes.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/PolyglotTextData.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY(LogHoamatUi);

namespace
{
	const TCHAR* Space = TEXT("HoamatUI");
	constexpr double FeetPerMetre = 3.28084;
	constexpr double MilesPerKm = 0.621371;
	TMap<FString, FString> English;
	bool bImperial = false;
}

FString HoamatUi::DataFile(const TCHAR* Name)
{
	return FPaths::ProjectContentDir() / TEXT("Hoamat") / Name;
}

TSharedPtr<FJsonObject> HoamatUi::LoadJson(const TCHAR* Name)
{
	FString Content;
	TSharedPtr<FJsonObject> Out;
	const FString File = DataFile(Name);
	if (!FFileHelper::LoadFileToString(Content, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), Out) || !Out)
	{
		UE_LOG(LogHoamatUi, Error, TEXT("Cannot read %s"), *File);
		return MakeShared<FJsonObject>();
	}
	return Out;
}

void HoamatUi::LoadTexts()
{
	TArray<FPolyglotTextData> Texts;
	const TSharedPtr<FJsonObject> File = LoadJson(TEXT("UI/text.json"));
	for (const auto& Entry : File->Values)
	{
		const TSharedPtr<FJsonObject>* Languages;
		if (!Entry.Value->TryGetObject(Languages))
		{
			continue;
		}
		const FString Key(*Entry.Key);
		const FString Native = (*Languages)->GetStringField(TEXT("en"));
		English.Add(Key, Native);
		FPolyglotTextData& Text = Texts.Emplace_GetRef(ELocalizedTextSourceCategory::Game, Space, Key, Native, TEXT("en"));
		for (const TCHAR* Language : { TEXT("en"), TEXT("de"), TEXT("it") })
		{
			Text.AddLocalizedString(Language, (*Languages)->GetStringField(Language));
		}
	}
	FTextLocalizationManager::Get().RegisterPolyglotTextData(Texts);
}

bool HoamatUi::HasText(const FString& Key)
{
	return English.Contains(Key);
}

FText HoamatUi::T(const FString& Key)
{
	const FString* Native = English.Find(Key);
	if (!Native)
	{
		UE_LOG(LogHoamatUi, Error, TEXT("No text %s"), *Key);
		return FText::AsCultureInvariant(Key);
	}
	return FText::AsLocalizable_Advanced(Space, *Key, **Native);
}

FText HoamatUi::T(const FString& Key, const FText& A)
{
	return FText::Format(T(Key), A);
}

FText HoamatUi::T(const FString& Key, const FText& A, const FText& B)
{
	return FText::Format(T(Key), A, B);
}

FText HoamatUi::Number(double Value, int32 Decimals)
{
	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = Options.MaximumFractionalDigits = Decimals;
	return FText::AsNumber(Value, &Options);
}

FText HoamatUi::Money(double Euros)
{
	return FText::AsCurrency(Euros, TEXT("EUR"));
}

FText HoamatUi::Duration(double Seconds)
{
	const int32 Minutes = FMath::FloorToInt32(Seconds / 60);
	return Minutes < 60 ? T(TEXT("common.minutes"), FText::AsNumber(Minutes))
		: T(TEXT("common.hours"), FText::AsNumber(Minutes / 60), FText::AsNumber(Minutes % 60));
}

FText HoamatUi::Date(const FDateTime& When)
{
	return FText::AsDateTime(When, EDateTimeStyle::Medium, EDateTimeStyle::Short);
}

void HoamatUi::SetImperial(bool bOn)
{
	bImperial = bOn;
}

bool HoamatUi::IsImperial()
{
	return bImperial;
}

FText HoamatUi::Distance(double Metres)
{
	const double Value = Metres / 1000 * (bImperial ? MilesPerKm : 1);
	return T(bImperial ? TEXT("unit.miles") : TEXT("common.km"), Number(Value, 1));
}

FText HoamatUi::Height(double Metres)
{
	return T(bImperial ? TEXT("unit.feet") : TEXT("common.m"), Number(FMath::RoundToDouble(Metres * (bImperial ? FeetPerMetre : 1))));
}

FText HoamatUi::HeightAboveSea(double Metres)
{
	return T(bImperial ? TEXT("unit.feet_above") : TEXT("common.metres_above"), Number(FMath::RoundToDouble(Metres * (bImperial ? FeetPerMetre : 1))));
}

double HoamatUi::SpeedValue(double Kmh)
{
	return Kmh * (bImperial ? MilesPerKm : 1);
}

FText HoamatUi::Speed(double Kmh)
{
	return T(bImperial ? TEXT("unit.mph") : TEXT("unit.kmh"), Number(SpeedValue(Kmh)));
}

FString HoamatUi::Language()
{
	const FString Name = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	return Name == TEXT("de") || Name == TEXT("it") ? Name : FString(TEXT("en"));
}

FText HoamatUi::KeyName(const FKey& Key)
{
	if (!Key.IsValid())
	{
		return T(TEXT("bind.empty"));
	}
	const FString Named = TEXT("key.") + Key.GetFName().ToString();
	return HasText(Named) ? T(Named) : Key.GetDisplayName(false);
}
