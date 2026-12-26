// Buildings are levels of their own that lie on top of the map, so the map can be made new without them.
// Which ones is in Content/Hoamat/Together/levels.json; -HoamatLevels=/Game/A/L_One,/Game/B/L_Two adds more, -HoamatNoLevels leaves all out.
#include "TogetherLink.h"

#include "Dom/JsonObject.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "HoamatTogetherSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	class FLevelsLink final : public FTogetherLink
	{
	public:
		FLevelsLink(UHoamatTogetherSubsystem& InHub, const TArray<FString>& Names) : FTogetherLink(InHub)
		{
			for (const FString& Name : Names)
			{
				bool bFound = false;
				ULevelStreamingDynamic* Level = FPackageName::DoesPackageExist(Name)
					? ULevelStreamingDynamic::LoadLevelInstance(Hub.GetWorld(), Name, FVector::ZeroVector, FRotator::ZeroRotator, bFound) : nullptr;
				if (bFound && Level)
				{
					Levels.Add(Level);
				}
				else
				{
					UE_LOG(LogHoamatTogether, Warning, TEXT("There is no level %s"), *Name);
				}
			}
		}

		virtual FString Describe() const override
		{
			int32 Shown = 0;
			for (const TWeakObjectPtr<ULevelStreamingDynamic>& Level : Levels)
			{
				Shown += Level.IsValid() && Level->IsLevelVisible();
			}
			return FString::Printf(TEXT("levels: %d of %d are shown"), Shown, Levels.Num());
		}

	private:
		TArray<TWeakObjectPtr<ULevelStreamingDynamic>> Levels;
	};

	TArray<FString> ReadNames()
	{
		TArray<FString> Names;
		FString Text;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Hoamat/Together/levels.json");
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root || !Root->TryGetArrayField(TEXT("levels"), Rows))
		{
			UE_LOG(LogHoamatTogether, Error, TEXT("Cannot read %s"), *Path);
			return Names;
		}
		for (const TSharedPtr<FJsonValue>& Row : *Rows)
		{
			Names.Add(Row->AsObject()->GetStringField(TEXT("level")));
		}
		return Names;
	}
}

TUniquePtr<FTogetherLink> MakeLevelsLink(UHoamatTogetherSubsystem& Hub)
{
	// the small worlds of the tests have no towns
	if (FParse::Param(FCommandLine::Get(), TEXT("HoamatNoLevels")) || !Hub.GetWorld()->IsPartitionedWorld())
	{
		return nullptr;
	}
	TArray<FString> Names = ReadNames();
	FString Text;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatLevels="), Text, false))
	{
		TArray<FString> More;
		Text.ParseIntoArray(More, TEXT(","));
		Names.Append(More);
	}
	return Names.IsEmpty() ? nullptr : MakeUnique<FLevelsLink>(Hub, Names);
}
