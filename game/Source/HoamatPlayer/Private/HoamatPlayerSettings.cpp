#include "HoamatPlayerSettings.h"

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

class FHoamatPlayerModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		LOCTABLE_FROMFILE_GAME("HoamatPlayer", "HoamatPlayer", "Hoamat/Player/texts.csv");
	}

	virtual void ShutdownModule() override
	{
		FStringTableRegistry::Get().UnregisterStringTable(TEXT("HoamatPlayer"));
	}
};

IMPLEMENT_MODULE(FHoamatPlayerModule, HoamatPlayer);

FText HoamatPlayerText(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return FText::GetEmpty();
	}
	// the other languages stand in the columns after the English text
	const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	const FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(TEXT("HoamatPlayer"));
	const FString Text = Table ? Table->GetMetaData(Key, *Language) : FString();
	return Text.IsEmpty() ? FText::FromStringTable(TEXT("HoamatPlayer"), Key) : FText::FromString(Text);
}

FHoamatStance FHoamatStance::Mix(const FHoamatStance& A, const FHoamatStance& B, float Alpha)
{
	FHoamatStance Out;
	Out.Pelvis = FMath::Lerp(A.Pelvis, B.Pelvis, Alpha);
	Out.PelvisTurn = FQuat::Slerp(A.PelvisTurn.Quaternion(), B.PelvisTurn.Quaternion(), Alpha).Rotator();
	Out.Spine = FMath::Lerp(A.Spine, B.Spine, Alpha);
	Out.Neck = FMath::Lerp(A.Neck, B.Neck, Alpha);
	Out.HandL = FMath::Lerp(A.HandL, B.HandL, Alpha);
	Out.HandR = FMath::Lerp(A.HandR, B.HandR, Alpha);
	Out.FootL = FMath::Lerp(A.FootL, B.FootL, Alpha);
	Out.FootR = FMath::Lerp(A.FootR, B.FootR, Alpha);
	Out.FootPitch = FMath::Lerp(A.FootPitch, B.FootPitch, Alpha);
	Out.KneesOut = FMath::Lerp(A.KneesOut, B.KneesOut, Alpha);
	Out.ElbowsOut = FMath::Lerp(A.ElbowsOut, B.ElbowsOut, Alpha);
	Out.Hands = FMath::Lerp(A.Hands, B.Hands, Alpha);
	Out.Grip = FMath::Lerp(A.Grip, B.Grip, Alpha);
	// a pose that grips nothing has no direction of its own
	Out.BarL = B.Grip > 0 ? B.BarL : A.BarL;
	Out.BarR = B.Grip > 0 ? B.BarR : A.BarR;
	return Out;
}

bool FHoamatPlayerSettings::Read(const TCHAR* File, const UStruct* Type, void* Out)
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("Hoamat/Player") / File;
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogTemp, Error, TEXT("Cannot read %s"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	FText Reason;
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("%s is not valid JSON: %s"), *Path, *Reader->GetErrorMessage());
		return false;
	}
	if (!FJsonObjectConverter::JsonObjectToUStruct(Json.ToSharedRef(), Type, Out, 0, 0, false, &Reason))
	{
		UE_LOG(LogTemp, Error, TEXT("%s does not fit: %s"), *Path, *Reason.ToString());
		return false;
	}
	return true;
}

const FHoamatPlayerSettings& FHoamatPlayerSettings::Get()
{
	static const FHoamatPlayerSettings Settings = []
	{
		FHoamatPlayerSettings New;
		Read(TEXT("player.json"), StaticStruct(), &New);
		return New;
	}();
	return Settings;
}

const FHoamatGroundKind* FHoamatPlayerSettings::FindGround(FName Id) const
{
	return Ground.FindByPredicate([Id](const FHoamatGroundKind& Kind) { return Kind.Id == Id; });
}

const FHoamatStance& FHoamatPlayerSettings::Stance(FName Id) const
{
	static const FHoamatStance Standing;
	const FHoamatStance* Found = Stances.Find(Id);
	return Found ? *Found : Standing;
}
