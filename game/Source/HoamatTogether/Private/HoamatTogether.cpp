#include "Dom/JsonObject.h"
#include "Internationalization/PolyglotTextData.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/** Gives the texts of modules that only bring English a German and an Italian form: Content/Hoamat/Together/text.json,
 *  namespace (for a string table its namespace), key, language. The English text has to be the one of the module. */
class FHoamatTogetherModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		const FString Path = FPaths::ProjectContentDir() / TEXT("Hoamat/Together/text.json");
		if (!FPaths::FileExists(Path))
		{
			return;	// no module with English texts only yet
		}
		FString Text;
		TSharedPtr<FJsonObject> File;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), File) || !File.IsValid())
		{
			UE_LOG(LogTemp, Error, TEXT("Cannot read %s"), *Path);
			return;
		}
		TArray<FPolyglotTextData> Texts;
		for (const auto& Space : File->Values)
		{
			for (const auto& Entry : Space.Value->AsObject()->Values)
			{
				const TSharedPtr<FJsonObject> Languages = Entry.Value->AsObject();
				FPolyglotTextData& One = Texts.Emplace_GetRef(ELocalizedTextSourceCategory::Game, FString(*Space.Key), FString(*Entry.Key), Languages->GetStringField(TEXT("en")), TEXT("en"));
				for (const TCHAR* Language : { TEXT("en"), TEXT("de"), TEXT("it") })
				{
					One.AddLocalizedString(Language, Languages->GetStringField(Language));
				}
			}
		}
		FTextLocalizationManager::Get().RegisterPolyglotTextData(Texts);
	}
};

IMPLEMENT_MODULE(FHoamatTogetherModule, HoamatTogether);
