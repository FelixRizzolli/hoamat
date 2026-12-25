#pragma once

#include "CoreMinimal.h"

class FJsonObject;

DECLARE_LOG_CATEGORY_EXTERN(LogHoamatSave, Log, All);

namespace HoamatData
{
	/** One of the files in Content/Hoamat/Save. Never null; an empty object and an error in the log when it is unreadable. */
	TSharedRef<FJsonObject> Load(const TCHAR* Name);
}
