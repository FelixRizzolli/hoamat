#include "HoamatPeopleStandIns.h"

#include "Animation/AnimSequence.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatPeopleAnim.h"
#include "HoamatPeopleMath.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr float M = 100;
	/** Weather stays for this long at least */
	constexpr int32 WeatherHours = 6;

	/** Letters per line and distance in cm up to which speech bubbles are shown */
	constexpr int32 BubbleLine = 30;
	constexpr float BubbleDistance = 2500;

	FText InLines(const FText& Text)
	{
		TArray<FString> Words;
		Text.ToString().ParseIntoArrayWS(Words);
		FString Result;
		int32 Length = 0;
		for (const FString& Word : Words)
		{
			const bool bBreak = Length > 0 && Length + Word.Len() > BubbleLine;
			Result += Length == 0 ? TEXT("") : bBreak ? TEXT("\n") : TEXT(" ");
			Result += Word;
			Length = bBreak ? Word.Len() : Length + Word.Len() + 1;
		}
		return FText::FromString(Result);
	}

	/** Hats and things in the hands are left out beyond this */
	constexpr float DetailDistance = 4500;

	const FLinearColor& Pick(uint32 Key, int32 What, TConstArrayView<FLinearColor> From)
	{
		return From[FMath::Min(From.Num() - 1, int32(PeopleMath::Roll(Key, 40 + What) * From.Num()))];
	}

	FPeopleClothes PeopleClothes(const FPeoplePerson& Who, float Temperature)
	{
		static const FLinearColor Black(0.015f, 0.015f, 0.018f), White(0.75f, 0.75f, 0.72f), Grey(0.18f, 0.18f, 0.19f), Navy(0.015f, 0.03f, 0.09f), Jeans(0.05f, 0.1f, 0.22f),
			Beige(0.42f, 0.33f, 0.21f), Green(0.04f, 0.11f, 0.05f), Olive(0.12f, 0.12f, 0.05f), Wine(0.2f, 0.015f, 0.03f), Brown(0.12f, 0.06f, 0.03f), Sky(0.25f, 0.42f, 0.62f),
			Mustard(0.5f, 0.28f, 0.04f), Rose(0.55f, 0.25f, 0.25f), Orange(0.8f, 0.2f, 0.02f), Yellow(0.75f, 0.7f, 0.05f), Teal(0.03f, 0.2f, 0.2f), ApronBlue(0.02f, 0.06f, 0.28f);
		const uint32 Key = Who.Key;
		const float Chance = PeopleMath::Roll(Key, 31);
		const bool bWoman = Who.Gender == TEXT('f');
		FPeopleClothes C;
		C.Skin = Pick(Key, 0, { FLinearColor(0.58f, 0.34f, 0.24f), FLinearColor(0.52f, 0.29f, 0.19f), FLinearColor(0.62f, 0.39f, 0.29f), FLinearColor(0.42f, 0.22f, 0.13f) });
		C.Shoes = Pick(Key, 1, { Black, Brown, Grey, White, Navy });
		C.Trousers = Pick(Key, 2, { Jeans, Jeans, Navy, Black, Grey, Beige, Brown });
		C.Shirt = Pick(Key, 3, { White, Navy, Wine, Green, Sky, Grey, Mustard, Rose, Teal, Beige });
		C.Apron = ApronBlue;
		C.HatColour = Black;
		C.bShortSleeves = Temperature > 17 + 6 * Chance;
		C.bShortLegs = Temperature > (bWoman ? 16 : 25) + 5 * PeopleMath::Roll(Key, 32) && PeopleMath::Roll(Key, 33) < 0.6f;

		const FString Outfit = Who.Look.Outfit.ToString();
		using EHat = FPeopleClothes::EHat;
		if (Outfit == TEXT("work_farm") || Outfit == TEXT("work_cellar") || Outfit == TEXT("beekeeper"))
		{
			// the blue apron of the farmers and wine growers
			C.bApron = true;
			C.Shirt = Pick(Key, 3, { FLinearColor(0.3f, 0.03f, 0.03f), Sky, White, Grey, Green });
			C.Trousers = Pick(Key, 2, { Brown, Olive, Grey, Jeans });
			C.Shoes = Brown;
			C.bShortLegs = false;
			C.Hat = Outfit != TEXT("work_cellar") && !bWoman && Chance < 0.7f ? EHat::Farmer : bWoman && Chance < 0.4f ? EHat::Scarf : EHat::None;
			C.HatColour = bWoman ? Rose : Pick(Key, 4, { Beige, Green, Brown });
		}
		else if (Outfit == TEXT("work_plain") || Outfit == TEXT("work_vis") || Outfit == TEXT("work_forest"))
		{
			C.Trousers = Pick(Key, 2, { Navy, Grey, Olive, Black });
			C.Shirt = Outfit == TEXT("work_plain") ? Pick(Key, 3, { Navy, Grey, Wine, Green }) : Chance < 0.5f ? Orange : Yellow;
			C.bBands = Outfit != TEXT("work_plain");
			C.Shoes = Brown;
			C.bShortLegs = false;
			C.Hat = Outfit == TEXT("work_plain") ? (Chance < 0.25f ? EHat::Cap : EHat::None) : EHat::Helmet;
			C.HatColour = Outfit == TEXT("work_plain") ? Navy : Orange;
		}
		else if (Outfit == TEXT("kitchen"))
		{
			C.Shirt = White;
			C.Trousers = Grey;
			C.bApron = true;
			C.Apron = White;
			C.Hat = EHat::Cook;
			C.HatColour = White;
			C.bShortLegs = false;
		}
		else if (Outfit == TEXT("waiter") || Outfit == TEXT("shop"))
		{
			C.Shirt = Outfit == TEXT("shop") ? Pick(Key, 3, { White, Green, Sky }) : White;
			C.Trousers = Black;
			C.bApron = true;
			C.Apron = Outfit == TEXT("shop") ? Green : Black;
			C.bShortLegs = false;
		}
		else if (Outfit == TEXT("medical"))
		{
			C.Shirt = C.Trousers = Chance < 0.5f ? White : Teal;
			C.Shoes = White;
			C.bShortLegs = false;
		}
		else if (Outfit == TEXT("police") || Outfit == TEXT("uniform_bus") || Outfit == TEXT("post"))
		{
			C.Shirt = Outfit == TEXT("post") ? Mustard : Navy;
			C.Trousers = Outfit == TEXT("police") ? Grey : Navy;
			C.Shoes = Black;
			C.Hat = Outfit == TEXT("uniform_bus") ? EHat::None : EHat::Cap;
			C.HatColour = Navy;
			C.bShortLegs = false;
		}
		else if (Outfit == TEXT("priest") || Outfit == TEXT("suit"))
		{
			C.Shirt = C.Trousers = Outfit == TEXT("suit") ? Navy : Black;
			C.Shoes = Black;
			C.bShortSleeves = C.bShortLegs = false;
		}
		else if (Outfit == TEXT("office"))
		{
			C.Shirt = Pick(Key, 3, { White, Sky, Rose, Grey, Teal });
			C.Trousers = Pick(Key, 2, { Navy, Grey, Black, Beige });
			C.bShortLegs &= bWoman;
		}
		else if (Outfit == TEXT("tourist"))
		{
			C.Shirt = Pick(Key, 3, { Orange, Sky, Yellow, Wine, Teal });
			C.Trousers = Beige;
			C.bShortLegs = Temperature > 16;
			C.Hat = Chance < 0.4f ? EHat::Cap : EHat::None;
			C.HatColour = White;
		}
		else if (Outfit == TEXT("casual_old"))
		{
			C.Shirt = Pick(Key, 3, { Beige, Grey, Green, Wine, Navy, Sky });
			C.Trousers = Pick(Key, 2, { Brown, Grey, Navy, Beige });
			C.Shoes = Brown;
			C.bShortSleeves &= Chance < 0.3f;
			C.bShortLegs &= bWoman;
			C.bApron = !bWoman && Chance > 0.75f;
			C.Hat = !bWoman && Chance > 0.6f ? EHat::Farmer : EHat::None;
			C.HatColour = Pick(Key, 4, { Beige, Green, Grey });
		}
		else if (Outfit == TEXT("child"))
		{
			C.Shirt = Pick(Key, 3, { Orange, Sky, Yellow, Wine, Teal, Rose, White });
			C.bShortLegs = Temperature > 19;
		}

		FString Hair = Who.Look.Hair.ToString();
		static const TPair<const TCHAR*, FLinearColor> HairColours[] = { { TEXT("blond"), FLinearColor(0.42f, 0.27f, 0.1f) }, { TEXT("brown"), FLinearColor(0.09f, 0.045f, 0.02f) }, { TEXT("dark"), FLinearColor(0.02f, 0.013f, 0.01f) },
			{ TEXT("auburn"), FLinearColor(0.2f, 0.05f, 0.02f) }, { TEXT("grey"), FLinearColor(0.25f, 0.25f, 0.25f) }, { TEXT("silver"), FLinearColor(0.45f, 0.45f, 0.45f) }, { TEXT("white"), FLinearColor(0.65f, 0.65f, 0.63f) } };
		const bool bOld = Who.Born.GetYear() < 1962;
		C.Hair = bOld ? HairColours[4 + Key % 3].Value : HairColours[Key % 7 % 4].Value;
		for (const auto& Each : HairColours)
		{
			if (Hair.StartsWith(Each.Key))
			{
				C.Hair = Each.Value;
			}
		}
		const auto Has = [&Hair](const TCHAR* Word) { return Hair.Contains(Word); };
		const bool bNamed = Who.Look.Hair != NAME_None;
		C.bBeard = Has(TEXT("beard")) || Has(TEXT("moustache")) || (!bNamed && !bWoman && PeopleMath::Roll(Key, 35) < 0.3f);
		C.bBald = Has(TEXT("thin")) || Has(TEXT("ring")) || (!bNamed && !bWoman && bOld && PeopleMath::Roll(Key, 36) < 0.25f);
		C.bBun = Has(TEXT("bun")) || Has(TEXT("ponytail")) || Has(TEXT("plait")) || (!bNamed && bWoman && PeopleMath::Roll(Key, 37) < 0.35f);
		C.bLongHair = Has(TEXT("long")) || Has(TEXT("bob")) || Has(TEXT("curly")) || (!bNamed && bWoman && !C.bBun);
		return C;
	}
}

FPeopleWeather FStandInPeopleWorld::WeatherAt(int32 Minute) const
{
	if (const FPeopleWeather* Real = Minute <= Time ? RealByHour.Find(Minute / 60) : nullptr)
	{
		return *Real;
	}
	const FDateTime Date = PeopleCalendar::DateOf(Minute / PeopleCalendar::MinutesPerDay);
	const int32 Season = PeopleCalendar::Season(Date);
	const float Chance = PeopleMath::Roll(Seed, 77, Minute / 60 / WeatherHours);
	FPeopleWeather Result;
	Result.Kind = Chance < 0.45f ? EHoamatPeopleWeather::Clear : Chance < 0.78f ? EHoamatPeopleWeather::Cloudy
		: Season == 3 ? (Chance < 0.88f ? EHoamatPeopleWeather::Fog : EHoamatPeopleWeather::Snow)
		: Chance < 0.95f ? EHoamatPeopleWeather::Rain : EHoamatPeopleWeather::Storm;
	// coldest in January and before sunrise
	const float Year = FMath::Cos(2 * UE_PI * (Date.GetDayOfYear() - 20) / 365.f);
	const float Day = FMath::Cos(2 * UE_PI * (Minute % PeopleCalendar::MinutesPerDay - 300) / float(PeopleCalendar::MinutesPerDay));
	Result.Temperature = 12.5f - 11 * Year - 5 * Day - (Result.IsBad() ? 3 : 0);
	return Result;
}

float FStandInPeopleWorld::Ground(const FVector2D& At, float Height) const
{
	const UWorld* In = GroundIn.Get();
	FHitResult Hit;
	FCollisionQueryParams Query(NAME_None, false);
	if (Ignored.IsValid())
	{
		Query.AddIgnoredActor(Ignored.Get());
	}
	// first close by, so that nobody lands on a roof; then anywhere
	if (In && (In->LineTraceSingleByObjectType(Hit, FVector(At, Height + 200), FVector(At, Height - 400), FCollisionObjectQueryParams(ECC_WorldStatic), Query)
		|| In->LineTraceSingleByObjectType(Hit, FVector(At, Height + 60000), FVector(At, Height - 60000), FCollisionObjectQueryParams(ECC_WorldStatic), Query)))
	{
		return Hit.ImpactPoint.Z;
	}
	return Height;
}

bool FStandInPeopleMovement::Start(const FPeopleTrip& Trip)
{
	static const float Speeds[] = { 0, 4, 10, 8 };
	FRunning& R = Trips.FindOrAdd(Trip.Person);
	R = FRunning();
	R.Trip = Trip;
	R.Speed = (Trip.Way == EPeopleWay::Walk ? Trip.WalkSpeed : Speeds[int32(Trip.Way)]) * M;
	const float Need = FVector::Dist2D(Trip.From, Trip.To) / R.Speed;
	R.Wait = FMath::Max(0.f, Trip.ArriveIn - Need);
	// the late hurry a little
	R.Speed *= Need > 0 && Trip.ArriveIn > 0 ? FMath::Clamp(Need / Trip.ArriveIn, 1.f, 1.33f) : 1;
	R.Move.State = EPeopleMove::Waiting;
	R.Move.Position = Trip.From;
	R.Move.Yaw = PeopleMath::YawTo(Trip.From, Trip.To);
	if (BrokenShare > 0 && PeopleMath::Roll(5, ++Started) < BrokenShare)
	{
		R.Speed = 0;
	}
	return true;
}

FPeopleMove FStandInPeopleMovement::Get(int32 Person) const
{
	const FRunning* R = Trips.Find(Person);
	return R ? R->Move : FPeopleMove();
}

void FStandInPeopleMovement::Tick(float Seconds)
{
	for (TPair<int32, FRunning>& Pair : Trips)
	{
		FRunning& R = Pair.Value;
		if (R.Move.State == EPeopleMove::Arrived || (R.Wait -= Seconds) > 0)
		{
			continue;
		}
		R.Move.State = EPeopleMove::Moving;
		R.Move.Speed = R.Speed;
		R.Move.bInVehicle = R.Trip.Way == EPeopleWay::Drive || R.Trip.Way == EPeopleWay::Ride;
		const FVector2D To = FVector2D(R.Trip.To) - FVector2D(R.Move.Position);
		const float Step = R.Speed * Seconds;
		if (To.Size() <= Step + 1)
		{
			R.Move.State = EPeopleMove::Arrived;
			R.Move.Speed = 0;
			R.Move.bInVehicle = false;
			R.Move.Position = R.Trip.To;
			continue;
		}
		const FVector2D New = FVector2D(R.Move.Position) + To.GetSafeNormal() * Step;
		R.Move.Position = FVector(New, World ? World->Ground(New, R.Move.Position.Z) : R.Move.Position.Z);
	}
}

AHoamatStandInPeople::AHoamatStandInPeople()
{
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	static const TCHAR* const Names[ShapeCount] = { TEXT("Cylinder"), TEXT("Sphere"), TEXT("Cube"), TEXT("Cone") };
	for (const TCHAR* Name : Names)
	{
		UInstancedStaticMeshComponent* Shape = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Shape->SetupAttachment(RootComponent);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetNumCustomDataFloats(3);
		Shape->bDisableCollision = true;
		Shapes.Add(Shape);
	}
}

void AHoamatStandInPeople::Load()
{
	bLoaded = true;
	static const TCHAR* const Names[ShapeCount] = { TEXT("Cylinder"), TEXT("Sphere"), TEXT("Cube"), TEXT("Cone") };
	UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hoamat/People/M_PeopleParts.M_PeopleParts"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	for (int32 i = 0; i < ShapeCount; ++i)
	{
		Shapes[i]->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Names[i], Names[i])));
		if (Paint)
		{
			Shapes[i]->SetMaterial(0, Paint);
		}
	}
	const FString Folder = TEXT("/Game/Characters/Mannequins/");
	const auto Find = [&Folder](const TCHAR* Path, auto*& Out)
	{
		using T = std::remove_reference_t<decltype(*Out)>;
		const FString Name = FPaths::GetBaseFilename(Path);
		Out = LoadObject<T>(nullptr, *(Folder + Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		return Out != nullptr;
	};
	Cloth = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hoamat/People/M_PeopleClothes.M_PeopleClothes"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	USkeletalMesh* Found[2] = {};
	UAnimSequence* Moves[3] = {};
	const bool bAll = Cloth && Find(TEXT("Meshes/SKM_Manny_Simple"), Found[0]) && Find(TEXT("Meshes/SKM_Quinn_Simple"), Found[1]) && Find(TEXT("Anims/Unarmed/MM_Idle"), Moves[0])
		&& Find(TEXT("Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd"), Moves[1]) && Find(TEXT("Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd"), Moves[2]);
	if (!bAll)
	{
		UE_LOG(LogHoamatPeople, Display, TEXT("The mannequin or M_PeopleClothes is missing (tools/get-mannequin.ps1, tools/make-people-materials.ps1): everybody is a simple doll."));
		return;
	}
	for (int32 i = 0; i < 3; ++i)
	{
		Clips[i] = Moves[i];
		FTransform From, To;
		Moves[i]->GetBoneTransform(From, FSkeletonPoseBoneIndex(0), FAnimExtractContext(0.0), false);
		Moves[i]->GetBoneTransform(To, FSkeletonPoseBoneIndex(0), FAnimExtractContext(double(Moves[i]->GetPlayLength())), false);
		const float Speed = FVector::Dist2D(From.GetLocation(), To.GetLocation()) / FMath::Max(0.1f, Moves[i]->GetPlayLength());
		ClipSpeed[i] = Speed > 20 ? Speed : ClipSpeed[i];
	}
	for (int32 i = 0; i < 2; ++i)
	{
		Meshes[i] = Found[i];
		const FReferenceSkeleton& Bones = Found[i]->GetRefSkeleton();
		const auto At = [&Bones](const TCHAR* Name)
		{
			FTransform Out = FTransform::Identity;
			for (int32 Bone = Bones.FindBoneIndex(Name); Bone != INDEX_NONE; Bone = Bones.GetParentIndex(Bone))
			{
				Out = Out * Bones.GetRefBonePose()[Bone];
			}
			return Out;
		};
		FMeasures& R = Measures[i];
		R.Shoulder = FMath::Abs(At(TEXT("upperarm_l")).GetLocation().X);
		R.Elbow = FMath::Abs(At(TEXT("lowerarm_l")).GetLocation().X);
		R.Wrist = FMath::Abs(At(TEXT("hand_l")).GetLocation().X);
		R.Ankle = At(TEXT("foot_l")).GetLocation().Z;
		R.Knee = At(TEXT("calf_l")).GetLocation().Z;
		R.Hips = At(TEXT("pelvis")).GetLocation().Z;
		R.Chest = At(TEXT("spine_04")).GetLocation().Z;
		R.Neck = At(TEXT("neck_01")).GetLocation().Z;
		R.HeadAtRest = At(TEXT("head"));
		R.Head = R.HeadAtRest.GetLocation().Z;
		R.HeadFront = R.HeadAtRest.GetLocation().Y;
		UE_LOG(LogHoamatPeople, Display, TEXT("Mannequin %d: shoulder %.0f elbow %.0f wrist %.0f, ankle %.0f knee %.0f hips %.0f chest %.0f neck %.0f head %.0f front %.0f; walks %.0f, runs %.0f cm/s"),
			i, R.Shoulder, R.Elbow, R.Wrist, R.Ankle, R.Knee, R.Hips, R.Chest, R.Neck, R.Head, R.HeadFront, ClipSpeed[1], ClipSpeed[2]);
	}
}

USkeletalMeshComponent* AHoamatStandInPeople::Dress(const FFigure& F, int32 Sex)
{
	USkeletalMeshComponent* Body = nullptr;
	if (Spare.Num() > 0)
	{
		Body = Spare.Pop(EAllowShrinking::No);
	}
	else
	{
		Body = NewObject<USkeletalMeshComponent>(this);
		Body->SetupAttachment(RootComponent);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetGenerateOverlapEvents(false);
		Body->SetCanEverAffectNavigation(false);
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		Body->bEnableUpdateRateOptimizations = true;
		Body->bDisableClothSimulation = true;
		Body->SetAnimInstanceClass(UHoamatPeopleAnim::StaticClass());
		Body->RegisterComponent();
	}
	if (Body->GetSkeletalMeshAsset() != Meshes[Sex])
	{
		Body->SetSkeletalMeshAsset(Meshes[Sex]);
	}
	UMaterialInstanceDynamic* Paint = Cast<UMaterialInstanceDynamic>(Body->GetMaterial(0));
	if (!Paint)
	{
		Paint = UMaterialInstanceDynamic::Create(Cloth, Body);
	}
	for (int32 i = 0; i < Body->GetNumMaterials(); ++i)
	{
		Body->SetMaterial(i, Paint);
	}
	const FPeopleClothes& C = F.Clothes;
	const FMeasures& R = Measures[Sex];
	const auto Set = [Paint](const TCHAR* Name, float X, float Y, float Z, float W) { Paint->SetVectorParameterValue(Name, FLinearColor(X, Y, Z, W)); };
	Paint->SetVectorParameterValue(TEXT("Shirt"), C.Shirt);
	Paint->SetVectorParameterValue(TEXT("Trousers"), C.Trousers);
	Paint->SetVectorParameterValue(TEXT("Shoes"), C.Shoes);
	Paint->SetVectorParameterValue(TEXT("Skin"), C.Skin);
	Paint->SetVectorParameterValue(TEXT("Hair"), C.Hair);
	Paint->SetVectorParameterValue(TEXT("Apron"), C.Apron);
	// borders: sleeve, legs, shoes, belt
	Set(TEXT("Cut"), C.bShortSleeves ? (R.Shoulder + R.Elbow) / 2 + 3 : R.Wrist - 1, C.bShortLegs ? R.Knee - 2 : R.Ankle, R.Ankle + 2, R.Hips + 3);
	// where arms begin, collar, apron from and to
	Set(TEXT("Body"), R.Shoulder + 7, R.Neck + 2, C.bApron ? R.Knee + 3 : 1000, R.Chest + 4);
	// head: height and front of the skull, how low the hair hangs, beard
	Set(TEXT("Face"), R.Head, R.HeadFront, C.bBald ? 1000 : C.bLongHair ? -14 : 0, C.bBeard ? 1 : 0);
	Paint->SetScalarParameterValue(TEXT("Bands"), C.bBands ? 1 : 0);
	Body->SetRelativeScale3D(FVector(F.Size * F.Broad, F.Size * F.Broad, F.Size));
	Body->SetVisibility(true);
	Body->SetComponentTickEnabled(true);
	return Body;
}

void AHoamatStandInPeople::Show(int32 Person, const FPeoplePerson& Who, const FVector& Feet, float Yaw)
{
	if (!bLoaded)
	{
		Load();
	}
	FFigure& F = Figures.Add(Person);
	F.Feet = Feet;
	F.Yaw = Yaw;
	F.Key = Who.Key;
	F.Size = Who.Look.Height / 1.8f;
	F.Time = PeopleMath::Roll(Who.Key, 3) * 60;
	// children never get the body of an adult
	F.bChild = Who.Look.Height < 1.5f || Who.Look.Outfit == TEXT("child");
	const FString Build = Who.Look.Build.ToString();
	F.Broad = Build == TEXT("stout") ? 1.1f : Build == TEXT("slim") ? 0.94f : 1;
	F.Clothes = PeopleClothes(Who, Temperature);
	F.Stance = PeoplePoses::Of(FName(), FName(), 0, F.Size, 0, false);
	if (Meshes[0] && !F.bChild)
	{
		F.Body = Dress(F, Who.Gender == TEXT('f') ? 1 : 0);
	}
}

void AHoamatStandInPeople::Hide(int32 Person)
{
	if (const FFigure* F = Figures.Find(Person))
	{
		if (F->Bubble.IsValid())
		{
			F->Bubble->DestroyComponent();
		}
		if (USkeletalMeshComponent* Body = F->Body.Get())
		{
			Body->SetVisibility(false);
			Body->SetComponentTickEnabled(false);
			Spare.Add(Body);
		}
		Figures.Remove(Person);
	}
}

int32 AHoamatStandInPeople::NumMannequins() const
{
	int32 Count = 0;
	for (const TPair<int32, FFigure>& Pair : Figures)
	{
		Count += Pair.Value.Body.IsValid();
	}
	return Count;
}

void AHoamatStandInPeople::Move(int32 Person, const FVector& Feet, float Yaw, float Speed, bool bInVehicle)
{
	if (FFigure* F = Figures.Find(Person))
	{
		F->Feet = Feet;
		F->Yaw = Yaw;
		F->Speed = Speed;
		F->bHidden = bInVehicle;
	}
}

void AHoamatStandInPeople::Pose(int32 Person, FName Gesture, FName SpotKind)
{
	if (FFigure* F = Figures.Find(Person))
	{
		F->Gesture = Gesture;
		F->SpotKind = SpotKind;
	}
}

void AHoamatStandInPeople::SetSeat(int32 Person, float Height)
{
	if (FFigure* F = Figures.Find(Person))
	{
		F->Seat = Height;
	}
}

void AHoamatStandInPeople::Look(int32 Person, const FVector* Point)
{
	if (FFigure* F = Figures.Find(Person))
	{
		F->Look = Point ? TOptional<FVector>(*Point) : TOptional<FVector>();
	}
}

void AHoamatStandInPeople::Say(int32 Person, const FPeopleLine& Line)
{
	FFigure* F = Figures.Find(Person);
	if (!F)
	{
		return;
	}
	if (!F->Bubble.IsValid())
	{
		UTextRenderComponent* Bubble = NewObject<UTextRenderComponent>(this);
		Bubble->SetupAttachment(RootComponent);
		Bubble->SetHorizontalAlignment(EHTA_Center);
		Bubble->SetVerticalAlignment(EVRTA_TextBottom);
		Bubble->SetCastShadow(false);
		Bubble->SetTextRenderColor(FColor::White);
		Bubble->RegisterComponent();
		F->Bubble = Bubble;
	}
	F->Bubble->SetText(InLines(Line.Text));
	F->BubbleLeft = Line.bInTalk ? 0 : Line.Seconds;
}

void AHoamatStandInPeople::AddLimb(const FVector& From, const FVector& To, float Width, const FLinearColor& Colour, float Depth, const FVector& Front)
{
	// the shapes of the engine are 1 m wide and high
	const FQuat Turn = FRotationMatrix::MakeFromZX(To - From, Front).ToQuat();
	Add(Cylinder, FTransform(Turn, (From + To) / 2, FVector(Depth > 0 ? Depth : Width, Width, FVector::Dist(From, To)) / 100), Colour);
}

void AHoamatStandInPeople::DrawDoll(const FFigure& F, FVector OutHands[2], FTransform& OutHead)
{
	const FPeopleStance& S = F.Stance;
	const FPeopleClothes& C = F.Clothes;
	const FTransform World(FRotator(0, F.Yaw, 0), F.Feet, FVector(F.Size));
	const auto At = [&World](const FVector& V) { return World.TransformPosition(V); };
	const FVector Front = World.TransformVectorNoScale(FVector::ForwardVector);
	const float Size = F.Size;
	const auto Ball = [this, &World, Size](const FVector& Place, const FVector& Wide, const FLinearColor& Colour) { Add(Sphere, FTransform(World.GetRotation(), Place, Wide * Size / 100), Colour); };

	const float Swing = FMath::Sin(2 * UE_PI * F.Steps);
	const float Stride = F.Walk * (1 - S.Legs) * (F.Run > 0.5f ? 40 : 26);
	const FVector Hips = FMath::Lerp(FVector(0, 0, 92 - F.Walk * 3 * FMath::Abs(Swing)), S.Hips, S.Legs);
	const FVector Up = FRotator(S.HipsPitch - S.Spine * 0.7f, 0, 0).RotateVector(FVector::UpVector);
	const FVector Chest = Hips + Up * 40;
	const FVector Neck = Hips + Up * 54;
	AddLimb(At(Hips), At(Chest), 29 * Size, C.Shirt, 20 * Size, Front);
	Ball(At(Chest), FVector(21, 34, 26), C.Shirt);
	Ball(At(Hips), FVector(22, 31, 22), C.Trousers);
	for (int32 i = 0; i < 2; ++i)
	{
		const float Out = i == 0 ? -1 : 1;
		const float Step = Swing * -Out;
		// the foot in the air is the one that swings forward
		const float Lift = FMath::Max(0.f, FMath::Cos(2 * UE_PI * F.Steps) * -Out) * Stride * 0.4f;
		const FVector Root = Hips + FVector(0, Out * 9, -2);
		FVector Foot = FMath::Lerp(FVector(Step * Stride, Out * 10, 9 + Lift), S.Foot[i], S.Legs);
		const FVector Knee = PeoplePoses::Joint(Root, Foot, 41.5f, 41.5f, FVector(1, Out * S.KneesOut, 0.2f));
		AddLimb(At(Root), At(Knee), 14 * Size, C.Trousers);
		AddLimb(At(Knee), At(Foot), 11 * Size, C.bShortLegs ? C.Skin : C.Trousers);
		Ball(At(Knee), FVector(13), C.bShortLegs ? C.Skin : C.Trousers);
		Ball(At(Foot + FVector(4, 0, -4)), FVector(25, 10, 10), C.Shoes);

		const FVector Shoulder = Chest + FVector(0, Out * 17, 6);
		const FVector Hangs = Shoulder + FVector(-Step * Stride * 0.8f + 2, Out * 6, -52);
		FVector Hand = FMath::Lerp(Hangs, Hips + S.Hand[i], S.Arm[i]);
		const FVector Elbow = PeoplePoses::Joint(Shoulder, Hand, 28, 27, FVector(-0.6f, Out * S.ElbowsOut, -0.6f));
		AddLimb(At(Shoulder), At(Elbow), 9.5f * Size, C.Shirt);
		AddLimb(At(Elbow), At(Hand), 8 * Size, C.bShortSleeves ? C.Skin : C.Shirt);
		Ball(At(Hand), FVector(9), C.Skin);
		OutHands[i] = At(Hand);
	}
	// small persons have larger heads for their size
	const float Large = F.bChild ? FMath::GetMappedRangeValueClamped(FVector2f(0.5f, 0.85f), FVector2f(1.5f, 1.12f), Size) : 1;
	const FVector Head = At(Neck + Up * 11 * Large);
	AddLimb(At(Chest), Head, 9 * Size, C.Skin);
	const FQuat Turned = FRotator(F.LookPitch - S.Neck * (1 - 0.6f * F.LookOn), F.Yaw + F.LookYaw, 0).Quaternion();
	const float Wide = Size * Large;
	Add(Sphere, FTransform(Turned, Head, FVector(0.2f, 0.17f, 0.235f) * Wide), C.Skin);
	Add(Sphere, FTransform(Turned, Head + Turned.RotateVector(FVector(10.5f, 0, -1)) * Wide, FVector(0.04f, 0.03f, 0.035f) * Wide), C.Skin);
	if (!C.bBald)
	{
		Add(Sphere, FTransform(Turned, Head + Turned.RotateVector(FVector(-2.5f, 0, 2.5f)) * Wide, FVector(0.2f, 0.19f, 0.23f) * Wide), C.Hair);
	}
	OutHead = FTransform(Turned, Head, FVector(Wide));
}

void AHoamatStandInPeople::DrawHat(const FFigure& F, const FTransform& Head)
{
	const FPeopleClothes& C = F.Clothes;
	const auto Put = [this, &Head](EShape Shape, const FVector& At, const FVector& Wide, const FLinearColor& Colour)
	{
		Add(Shape, FTransform(Head.GetRotation(), Head.TransformPosition(At), Wide * Head.GetScale3D() / 100), Colour);
	};
	switch (C.Hat)
	{
	case FPeopleClothes::EHat::Farmer:
		Put(Cylinder, FVector(-1, 0, 8), FVector(33, 31, 1.2f), C.HatColour);
		Put(Cylinder, FVector(-1, 0, 13), FVector(20, 18, 10), C.HatColour);
		break;
	case FPeopleClothes::EHat::Cap:
		Put(Sphere, FVector(-1, 0, 8), FVector(22, 19, 14), C.HatColour);
		Put(Cylinder, FVector(10, 0, 7.5f), FVector(14, 15, 1), C.HatColour);
		break;
	case FPeopleClothes::EHat::Cook:
		Put(Cylinder, FVector(-1, 0, 14), FVector(20, 18, 13), C.HatColour);
		Put(Sphere, FVector(-1, 0, 21), FVector(25, 24, 10), C.HatColour);
		break;
	case FPeopleClothes::EHat::Helmet:
		Put(Sphere, FVector(-1, 0, 7), FVector(25, 22, 20), C.HatColour);
		Put(Cylinder, FVector(2, 0, 7), FVector(30, 24, 1), C.HatColour);
		break;
	case FPeopleClothes::EHat::Scarf:
		Put(Sphere, FVector(-3, 0, 3), FVector(22, 20.5f, 25), C.HatColour);
		break;
	default:
		if (C.bBun)
		{
			Put(Sphere, FVector(-12, 0, 5), FVector(9), C.Hair);
		}
	}
}

void AHoamatStandInPeople::DrawProp(const FFigure& F, const FVector Hands[2])
{
	static const FLinearColor Wood(0.32f, 0.19f, 0.09f), Metal(0.25f, 0.26f, 0.28f), Dark(0.02f, 0.02f, 0.025f), Red(0.25f, 0.01f, 0.03f), Paper(0.7f, 0.66f, 0.55f);
	const FQuat Facing = FRotator(0, F.Yaw, 0).Quaternion();
	const FVector Front = Facing.GetForwardVector();
	const FVector& Hand = Hands[1];
	const FVector Middle = (Hands[0] + Hands[1]) / 2;
	const FVector Stick = (Hands[1] - Hands[0]).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
	switch (PeoplePoses::PropOf(F.Gesture, F.SpotKind))
	{
	case EPeopleProp::Glass:
	{
		// tips when it is at the mouth
		const float High = FMath::Clamp((Hand.Z - F.Feet.Z) / F.Size - F.Stance.Hips.Z - 35, 0.f, 20.f) / 20;
		const FQuat Tilt = Facing * FRotator(High * 60, 0, 0).Quaternion();
		Add(Cylinder, FTransform(Tilt, Hand + Front * 5 + FVector(0, 0, 4), FVector(0.06f, 0.06f, 0.11f)), F.Key % 2 ? Red : Paper);
		break;
	}
	case EPeopleProp::Phone:
		Add(Cube, FTransform(Facing, Hand + FVector(0, 0, 5), FVector(0.08f, 0.012f, 0.15f)), Dark);
		break;
	case EPeopleProp::Book:
		Add(Cube, FTransform(Facing * FRotator(35, 0, 0).Quaternion(), Middle + Front * 4 + FVector(0, 0, 3), FVector(0.2f, 0.3f, 0.015f)), Paper);
		break;
	case EPeopleProp::Broom:
	case EPeopleProp::Hoe:
	{
		const bool bBroom = F.Gesture == TEXT("sweep");
		const FVector End = Hands[1] + Stick * FMath::Min(150.f, FMath::Max(10.f, float(Hands[1].Z - F.Feet.Z - 3) / FMath::Max(0.3f, float(-Stick.Z))));
		AddLimb(Hands[0] - Stick * 25, End, 3, Wood);
		Add(Cube, FTransform(Facing, End, bBroom ? FVector(0.07f, 0.38f, 0.1f) : FVector(0.16f, 0.14f, 0.02f)), bBroom ? Red : Metal);
		break;
	}
	case EPeopleProp::Hammer:
	{
		const FVector Along = Facing.RotateVector(FVector(0.6f, 0, 0.8f));
		AddLimb(Hand - Along * 6, Hand + Along * 22, 2.6f, Wood);
		Add(Cube, FTransform(Facing * FRotator(-35, 0, 0).Quaternion(), Hand + Along * 22, FVector(0.12f, 0.035f, 0.035f)), Metal);
		break;
	}
	case EPeopleProp::Box:
		Add(Cube, FTransform(Facing, Middle + Front * 10 + FVector(0, 0, 2), FVector(0.3f, 0.36f, 0.2f)), Wood);
		break;
	case EPeopleProp::Umbrella:
	{
		const FVector Top = FVector(FMath::Lerp(Hand, F.Feet, 0.25f).X, FMath::Lerp(Hand, F.Feet, 0.25f).Y, F.Feet.Z + 200 * F.Size);
		AddLimb(Hand - FVector(0, 0, 10), Top, 1.6f, Metal);
		Add(Cone, FTransform(Facing, Top - FVector(0, 0, 8), FVector(1.05f, 1.05f, 0.22f)), F.Clothes.Trousers.Equals(Dark, 0.05f) ? Red : Dark);
		break;
	}
	default:
		break;
	}
}

void AHoamatStandInPeople::Update()
{
	if (!bLoaded)
	{
		return;
	}
	const double Began = FPlatformTime::Seconds();
	const float Seconds = GetWorld()->GetDeltaSeconds();
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	for (TArray<FPart>& List : Parts)
	{
		List.Reset();
	}
	const float Quick = 1 - FMath::Exp(-7 * Seconds);
	for (TPair<int32, FFigure>& Pair : Figures)
	{
		FFigure& F = Pair.Value;
		USkeletalMeshComponent* Body = F.Body.Get();
		if (Body && Body->IsVisible() == F.bHidden)
		{
			Body->SetVisibility(!F.bHidden);
		}
		if (F.bHidden)
		{
			if (F.Bubble.IsValid())
			{
				F.Bubble->SetVisibility(false);
			}
			continue;
		}
		const float Distance = FVector::Dist(Eye, F.Feet);
		const bool bMoving = F.Speed > 15;
		F.Time += Seconds;
		F.Walk = FMath::FInterpTo(F.Walk, bMoving ? 1.f : 0.f, Seconds, 9);
		F.Run = FMath::FInterpTo(F.Run, F.Speed > 240 * F.Size ? 1.f : 0.f, Seconds, 9);
		F.Stance.MixTo(PeoplePoses::Of(F.Gesture, F.SpotKind, F.Time, F.Size, F.Seat, bMoving), Quick);

		float Yaw = 0;
		float Pitch = 0;
		const FVector Head = F.Feet + FVector(0, 0, (F.Stance.Legs * (F.Stance.Hips.Z - 94) + 165) * F.Size);
		if (F.Look)
		{
			// the head turns by 80 degrees at most
			const FRotator To = (*F.Look - Head).Rotation();
			Yaw = FMath::Clamp(FMath::FindDeltaAngleDegrees(F.Yaw, float(To.Yaw)), -80.f, 80.f);
			Pitch = FMath::Clamp(float(FRotator::NormalizeAxis(To.Pitch)), -35.f, 35.f);
		}
		F.LookYaw = FMath::FInterpTo(F.LookYaw, Yaw, Seconds, 6);
		F.LookPitch = FMath::FInterpTo(F.LookPitch, Pitch, Seconds, 6);
		F.LookOn = FMath::FInterpTo(F.LookOn, F.Look ? 1.f : 0.f, Seconds, 6);

		FVector Hands[2];
		FTransform Skull;
		if (Body)
		{
			const FTransform World(FRotator(0, F.Yaw - 90, 0), F.Feet, FVector(F.Size * F.Broad, F.Size * F.Broad, F.Size));
			Body->SetWorldTransform(World);
			UHoamatPeopleAnim* Anim = Cast<UHoamatPeopleAnim>(Body->GetAnimInstance());
			if (Anim)
			{
				const UAnimSequence* Gait = F.Run > 0.5f ? Clips[2] : Clips[1];
				F.Steps = FMath::Frac(F.Steps + Seconds * F.Speed / (F.Size * ClipSpeed[F.Run > 0.5f ? 2 : 1] * Gait->GetPlayLength()));
				FPeopleBodyInput& In = Anim->Input;
				In.Clips[0] = { Clips[0], FMath::Fmod(F.Time, Clips[0]->GetPlayLength()), 1 - F.Walk };
				In.Clips[1] = { Clips[1], F.Steps * Clips[1]->GetPlayLength(), F.Walk * (1 - F.Run) };
				In.Clips[2] = { Clips[2], F.Steps * Clips[2]->GetPlayLength(), F.Walk * F.Run };
				In.Stance = F.Stance;
				In.LookYaw = F.LookYaw;
				In.LookPitch = F.LookPitch;
				In.LookOn = F.LookOn;
			}
			if (Distance < DetailDistance)
			{
				// places of the last computed pose, moved along with the person
				static const FName HandNames[2] = { TEXT("hand_l"), TEXT("hand_r") }, FingerNames[2] = { TEXT("middle_01_l"), TEXT("middle_01_r") };
				for (int32 i = 0; i < 2; ++i)
				{
					Hands[i] = World.TransformPosition((Body->GetSocketTransform(HandNames[i], RTS_Component).GetLocation() + Body->GetSocketTransform(FingerNames[i], RTS_Component).GetLocation()) / 2);
				}
				const FMeasures& R = Measures[Body->GetSkeletalMeshAsset() == Meshes[1]];
				const FTransform Bone = Body->GetSocketTransform(TEXT("head"), RTS_Component);
				// middle of the skull, seen from the bone in the pose at rest
				const FVector Middle = Bone.TransformPosition(R.HeadAtRest.InverseTransformPosition(R.HeadAtRest.GetLocation() + FVector(0, 1.5f, 8)));
				const FQuat Turn = Bone.GetRotation() * R.HeadAtRest.GetRotation().Inverse() * FQuat(FVector::UpVector, UE_HALF_PI);
				Skull = FTransform(World.GetRotation() * Turn, World.TransformPosition(Middle), FVector(F.Size));
			}
		}
		else
		{
			F.Steps = FMath::Frac(F.Steps + Seconds * F.Speed / (F.Size * (F.Run > 0.5f ? 260 : 125)));
			DrawDoll(F, Hands, Skull);
		}
		if (Distance < DetailDistance)
		{
			F.Skull = Skull;
			DrawHat(F, Skull);
			DrawProp(F, Hands);
		}

		if (F.Bubble.IsValid())
		{
			F.BubbleLeft -= Seconds;
			const FVector Above = Head + FVector(0, 0, 32);
			const bool bShow = F.BubbleLeft > 0 && Distance < BubbleDistance;
			F.Bubble->SetVisibility(bShow);
			if (bShow && Player && Player->PlayerCameraManager)
			{
				// about the same size on the screen from everywhere, and never larger than the figure
				F.Bubble->SetWorldSize(FMath::Clamp(Distance * 0.022f, 3.f, 18.f));
				// parallel to the picture, so that lines are straight; a dark board behind keeps the words readable everywhere
				const FQuat Turn = (Player->PlayerCameraManager->GetCameraRotation().Quaternion() * FRotator(0, 180, 0).Quaternion());
				F.Bubble->SetWorldLocationAndRotation(Above, Turn);
				const FVector Words = F.Bubble->GetTextWorldSize();
				const float Edge = F.Bubble->WorldSize * 0.4f;
				Add(Cube, FTransform(Turn, Above + Turn.RotateVector(FVector(-1.5f, 0, Words.Z / 2)), FVector(0.01f, (Words.Y + 2 * Edge) / 100, (Words.Z + 2 * Edge) / 100)), FLinearColor(0.012f, 0.014f, 0.018f));
			}
		}
	}

	TArray<FTransform> Places;
	for (int32 i = 0; i < ShapeCount; ++i)
	{
		UInstancedStaticMeshComponent* Shape = Shapes[i];
		// what is too much now stays there with no size
		const int32 Count = FMath::Max(Parts[i].Num(), Shape->GetInstanceCount());
		Places.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Count);
		for (int32 k = 0; k < Parts[i].Num(); ++k)
		{
			Places[k] = Parts[i][k].At;
		}
		if (Count == 0)
		{
			continue;
		}
		if (Count > Shape->GetInstanceCount())
		{
			TArray<FTransform> New;
			New.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Count - Shape->GetInstanceCount());
			Shape->AddInstances(New, false, true);
			Painted[i].SetNumZeroed(Count);
		}
		for (int32 k = 0; k < Parts[i].Num(); ++k)
		{
			const FLinearColor& Colour = Parts[i][k].Colour;
			if (Painted[i][k] != Colour)
			{
				Painted[i][k] = Colour;
				Shape->SetCustomData(k, MakeArrayView(&Colour.R, 3), false);
			}
		}
		Shape->BatchUpdateInstancesTransforms(0, Places, true, true);
	}
	LastMilliseconds = float(FPlatformTime::Seconds() - Began) * 1000;
}
