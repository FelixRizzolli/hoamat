#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HoamatEventCatcher.generated.h"

/** Receives one dynamic event and passes on its parameters as they lie in memory */
UCLASS(Transient)
class UHoamatEventCatcher : public UObject
{
	GENERATED_BODY()

public:
	TFunction<void(void*)> Do;

	virtual void ProcessEvent(UFunction* Function, void* Parms) override
	{
		if (Do && Function->GetFName() == GET_FUNCTION_NAME_CHECKED(UHoamatEventCatcher, Caught))
		{
			Do(Parms);
			return;
		}
		Super::ProcessEvent(Function, Parms);
	}

	/** Only a name to bind to */
	UFUNCTION()
	void Caught() {}
};
