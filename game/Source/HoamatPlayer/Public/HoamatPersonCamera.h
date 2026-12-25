#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "HoamatPlayerSettings.h"
#include "HoamatPersonCamera.generated.h"

class AHoamatPerson;

/** Camera of a person: over the shoulder or from the eyes, with a smooth change between them */
UCLASS()
class HOAMATPLAYER_API UHoamatPersonCamera : public UCameraComponent
{
	GENERATED_BODY()

public:
	UHoamatPersonCamera();

	void SetFirstPerson(bool bOn) { bFirstPerson = bOn; }
	bool IsFirstPerson() const { return bFirstPerson; }
	void SetLeftShoulder(bool bLeft) { bLeftShoulder = bLeft; }
	bool IsLeftShoulder() const { return bLeftShoulder; }

	/** Forgets where the camera was, after the person was moved to another place */
	void Cut() { bCut = true; }

	virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& Out) override;

private:
	bool bFirstPerson = false;
	bool bLeftShoulder = false;
	bool bCut = true;

	/** 0 over the shoulder, 1 from the eyes */
	float Inside = 0;
	float Shoulder = 1;
	float Distance = 0;
	float View = 0;
	float EyeHeight = 0;
	float PivotZ = 0;
	FVector HeadSway = FVector::ZeroVector;
};
