#pragma once

#include "CoreMinimal.h"

class AHoamatCreatorMode;
class FHoamatCreatorModel;
class SHoamatCreatorWidget;
class SWidget;
struct FHoamatEntry;

/**
 * Runs the creator by itself. Every input goes in as a Slate application event, the same way as from a real
 * mouse, keyboard or gamepad, so hit testing, focus and navigation are part of the test.
 *   -HoamatCreatorTest=<report.txt>    checks, exit code 1 if one fails
 *   -HoamatCreatorShots=<folder>       pictures of every page and dialog
 *   -HoamatCreatorSculpt=<folder>      only the sculpting checks, with pictures before, during and after each drag
 */
class FHoamatCreatorDriver
{
public:
	/** Null if the command line asks for neither */
	static TSharedPtr<FHoamatCreatorDriver> FromCommandLine();
	/** An empty save slot of its own */
	static FString FreshSaveSlot();

	void Start(AHoamatCreatorMode& InMode, TSharedRef<FHoamatCreatorModel> InModel, TSharedRef<SHoamatCreatorWidget> InWidget);
	void Tick();

private:
	struct FStep
	{
		int32 Wait;
		TFunction<void()> Do;
	};

	FString ReportFile;
	FString ShotFolder;
	FString SculptFolder;
	AHoamatCreatorMode* Mode = nullptr;
	TSharedPtr<FHoamatCreatorModel> Model;
	TSharedPtr<SHoamatCreatorWidget> Widget;

	TArray<FStep> Steps;
	int32 Next = 0;
	int32 Frames = 0;
	TArray<FString> Report;
	int32 Failed = 0;
	FVector2D Cursor = FVector2D::ZeroVector;

	void Add(TFunction<void()> Do, int32 Wait = 4) { Steps.Add({ Wait, MoveTemp(Do) }); }
	void Check(bool bOk, const FString& What);
	void Note(const FString& What) { Report.Add(What); }

	// input
	FVector2D CentreOf(const FString& Id);
	void MouseMove(const FVector2D& To);
	void MouseDown(const FVector2D& At, const FKey& Button = EKeys::LeftMouseButton);
	void MouseUp(const FVector2D& At, const FKey& Button = EKeys::LeftMouseButton);
	void Click(const FString& Id);
	void Press(const FKey& Key, bool bControl = false);
	void Analog(const FKey& Key, float Value);
	void Wheel(const FVector2D& At, float Delta);

	void BuildTest();
	void BuildShots();
	/** Sculpting with the mouse on the person, front and side */
	void BuildSculpt();
	void Finish();
};
