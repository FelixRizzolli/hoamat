#include "HoamatSculpt.h"

#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HoamatCharacter.h"
#include "HoamatCharacterData.h"
#include "HoamatCreatorItems.h"
#include "HoamatCreatorModel.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"

namespace
{
	/** Sliders that move the point less than this many pixels for their whole way are left alone */
	constexpr double LeastEffect = 4;
	/** ... on the face, seen from close, where the parts and their ways are small */
	constexpr double LeastOnFace = 2;
	/** ... or less than this part of what the strongest one does */
	constexpr double LeastShare = 0.25;
	/** Pixels of dragging for a value of 1, for a direction no slider moves the point in */
	constexpr double FixedRate = 220;
	/** How much a slider is held back, in pixels per value of 1 */
	constexpr double Damping = 3;
	/** How strong the tint is where the mouse is fully on a part */
	constexpr float Tint = 0.28f;

	FString Mirrored(const FString& Name)
	{
		if (Name.StartsWith(TEXT("FACIAL_L_")))
		{
			return TEXT("FACIAL_R_") + Name.RightChop(9);
		}
		return Name.EndsWith(TEXT("_l")) ? Name.LeftChop(2) + TEXT("_r") : Name;
	}

	bool ReadPlace(const TSharedPtr<FJsonValue>& Value, FHoamatSculptor::FRegion::FPoint& Out)
	{
		FString Name;
		if (Value->TryGetString(Name))
		{
			Out.Bone = *Name;
			return true;
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Offset = nullptr;
		if (!Value->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("bone"), Name))
		{
			return false;
		}
		Out.Bone = *Name;
		if ((*Object)->TryGetArrayField(TEXT("offset"), Offset) && Offset->Num() == 3)
		{
			Out.Offset = FVector3f((*Offset)[0]->AsNumber(), (*Offset)[1]->AsNumber(), (*Offset)[2]->AsNumber());
		}
		return true;
	}

	/** Where the ray meets the triangle, or a negative number. Both sides count. */
	float Meet(const FVector3f& Origin, const FVector3f& Along, const FVector3f& A, const FVector3f& B, const FVector3f& C, float& U, float& V)
	{
		const FVector3f AB = B - A;
		const FVector3f AC = C - A;
		const FVector3f P = FVector3f::CrossProduct(Along, AC);
		const float Det = FVector3f::DotProduct(AB, P);
		if (FMath::Abs(Det) < 1e-9f)
		{
			return -1;
		}
		const FVector3f T = Origin - A;
		U = FVector3f::DotProduct(T, P) / Det;
		if (U < 0 || U > 1)
		{
			return -1;
		}
		const FVector3f Q = FVector3f::CrossProduct(T, AB);
		V = FVector3f::DotProduct(Along, Q) / Det;
		if (V < 0 || U + V > 1)
		{
			return -1;
		}
		return FVector3f::DotProduct(AC, Q) / Det;
	}
}

FHoamatSculptor::FHoamatSculptor(TSharedRef<FHoamatCreatorModel> InModel) : Model(InModel)
{
	const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Catalog/Creator/sculpt.json");
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)
		|| !Root || !Root->TryGetArrayField(TEXT("regions"), List))
	{
		UE_LOG(LogTemp, Error, TEXT("Sculpting: cannot read %s"), *File);
		return;
	}
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const FJsonObject& Item = *Value->AsObject();
		FRegion& Region = Regions.AddDefaulted_GetRef();
		FString Name;
		Region.Id = *Item.GetStringField(TEXT("id"));
		Region.Radius = Item.GetNumberField(TEXT("radius"));
		Region.Across = Item.TryGetStringField(TEXT("across"), Name) ? FName(*Name) : NAME_None;
		Region.Up = Item.TryGetStringField(TEXT("up"), Name) ? FName(*Name) : NAME_None;
		Region.Depth = Item.TryGetStringField(TEXT("depth"), Name) ? FName(*Name) : NAME_None;
		for (const TSharedPtr<FJsonValue>& At : Item.GetArrayField(TEXT("at")))
		{
			const TArray<TSharedPtr<FJsonValue>>* Pipe = nullptr;
			TPair<FRegion::FPoint, FRegion::FPoint> Segment;
			if (At->TryGetArray(Pipe) && Pipe->Num() == 2)
			{
				if (!ReadPlace((*Pipe)[0], Segment.Key) || !ReadPlace((*Pipe)[1], Segment.Value))
				{
					continue;
				}
			}
			else if (ReadPlace(At, Segment.Key))
			{
				Segment.Value = Segment.Key;
			}
			else
			{
				continue;
			}
			Region.At.Add(Segment);
			// the same on the right side
			const FName Other(*Mirrored(Segment.Key.Bone.ToString()));
			TPair<FRegion::FPoint, FRegion::FPoint> Right = Segment;
			Right.Key.Bone = Other;
			Right.Value.Bone = *Mirrored(Segment.Value.Bone.ToString());
			Right.Key.Offset.X *= -1;
			Right.Value.Offset.X *= -1;
			if (Other != Segment.Key.Bone || Segment.Key.Offset.X != 0)
			{
				Region.At.Add(Right);
			}
		}
	}
}

AHoamatCharacter* FHoamatSculptor::Character() const
{
	return Model->GetCharacter();
}

/** The strength of every part at every point, from the bind pose */
void FHoamatSculptor::Weigh(FShaped& Mesh) const
{
	const FReferenceSkeleton& Skeleton = Mesh.Component->GetSkeletalMeshAsset()->GetRefSkeleton();
	TArray<FTransform> Rest;
	Rest.SetNum(Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		Rest[Bone] = Parent == INDEX_NONE ? Skeleton.GetRefBonePose()[Bone] : Skeleton.GetRefBonePose()[Bone] * Rest[Parent];
	}
	const TArray<FVector3f>& Base = Mesh.Source->Points;
	Mesh.Region.Init(INDEX_NONE, Base.Num());
	Mesh.Strength.SetNum(Regions.Num());
	TArray<float> Best;
	Best.Init(0, Base.Num());
	for (int32 Index = 0; Index < Regions.Num(); ++Index)
	{
		const FRegion& Region = Regions[Index];
		TArray<float>& Strength = Mesh.Strength[Index];
		Strength.Init(0, Base.Num());
		for (const TPair<FRegion::FPoint, FRegion::FPoint>& Segment : Region.At)
		{
			const int32 From = Skeleton.FindBoneIndex(Segment.Key.Bone);
			const int32 To = Skeleton.FindBoneIndex(Segment.Value.Bone);
			if (From == INDEX_NONE || To == INDEX_NONE)
			{
				continue;
			}
			const FVector3f A = FVector3f(Rest[From].GetTranslation()) + Segment.Key.Offset;
			const FVector3f B = FVector3f(Rest[To].GetTranslation()) + Segment.Value.Offset;
			for (int32 Point = 0; Point < Base.Num(); ++Point)
			{
				const float Far = FMath::PointDistToSegment(FVector(Base[Point]), FVector(A), FVector(B));
				Strength[Point] = FMath::Max(Strength[Point], 1 - Far / Region.Radius);
			}
		}
		for (int32 Point = 0; Point < Base.Num(); ++Point)
		{
			if (Strength[Point] > Best[Point])
			{
				Best[Point] = Strength[Point];
				Mesh.Region[Point] = int16(Index);
			}
		}
	}
}

/** Brings the pick meshes to the shape and pose of the person now */
bool FHoamatSculptor::Update()
{
	AHoamatCharacter* Who = Character();
	const UHoamatCharacterData* Data = Who ? Who->GetData() : nullptr;
	if (!Data || !Who->GetFace()->GetSkeletalMeshAsset() || !Who->GetBody()->GetSkeletalMeshAsset())
	{
		return false;
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FShaped& Mesh = Meshes[Index];
		const FHoamatPickMesh* Source = Index ? &Data->PickBody : &Data->PickFace;
		const USkeletalMeshComponent* Component = Index ? Who->GetBody() : Who->GetFace();
		if (Source->Points.IsEmpty())
		{
			return false;
		}
		if (Mesh.Source != Source || Mesh.Component != Component)
		{
			Mesh.Source = Source;
			Mesh.Component = Component;
			Mesh.Revision = -1;
			Mesh.Frame = 0;
			Weigh(Mesh);
		}
		if (Mesh.Revision != Who->GetShapeRevision())
		{
			Mesh.Revision = Who->GetShapeRevision();
			Mesh.Frame = 0;
			Mesh.Morphed = Source->Points;
			for (const FHoamatPickMorph& Morph : Source->Morphs)
			{
				const float* Weight = Who->GetShape().Find(Morph.Morph);
				if (Weight && *Weight > 0)
				{
					for (int32 Point = 0; Point < Morph.Points.Num(); ++Point)
					{
						Mesh.Morphed[Morph.Points[Point]] += Morph.Moves[Point] * *Weight;
					}
				}
			}
		}
		if (Mesh.Frame != GFrameCounter)
		{
			Mesh.Frame = GFrameCounter;
			Component->CacheRefToLocalMatrices(Mesh.Bones);
			// bones that the drawn level of detail does not use keep an old pose or none, they go with their parent
			const FReferenceSkeleton& Skeleton = Component->GetSkeletalMeshAsset()->GetRefSkeleton();
			TBitArray<> Posed(Component->LeaderPoseComponent.IsValid(), Mesh.Bones.Num());
			for (const FBoneIndexType Bone : Component->FillComponentSpaceTransformsRequiredBones)
			{
				if (Posed.IsValidIndex(Bone))
				{
					Posed[Bone] = true;
				}
			}
			for (int32 Bone = 1; Bone < FMath::Min(Mesh.Bones.Num(), Skeleton.GetNum()); ++Bone)
			{
				if (!Posed[Bone] || Mesh.Bones[Bone].GetScaledAxis(EAxis::X).IsNearlyZero())
				{
					Mesh.Bones[Bone] = Mesh.Bones[Skeleton.GetParentIndex(Bone)];
				}
			}
			Mesh.Posed.SetNumUninitialized(Mesh.Morphed.Num());
			for (int32 Point = 0; Point < Mesh.Morphed.Num(); ++Point)
			{
				FVector3f Sum = FVector3f::ZeroVector;
				for (int32 Influence = Point * 4; Influence < Point * 4 + 4; ++Influence)
				{
					const uint8 Weight = Source->Weights[Influence];
					if (Weight && Mesh.Bones.IsValidIndex(Source->Bones[Influence]))
					{
						Sum += FVector3f(Mesh.Bones[Source->Bones[Influence]].TransformPosition(Mesh.Morphed[Point])) * (Weight / 255.0f);
					}
				}
				Mesh.Posed[Point] = Sum;
			}
		}
	}
	return true;
}

float FHoamatSculptor::Stretch()
{
	float Most = 0;
	if (Update())
	{
		for (const FShaped& Mesh : Meshes)
		{
			const TArray<uint16>& Triangles = Mesh.Source->Triangles;
			for (int32 Corner = 0; Corner < Triangles.Num(); ++Corner)
			{
				const int32 A = Triangles[Corner];
				const int32 B = Triangles[Corner % 3 == 2 ? Corner - 2 : Corner + 1];
				Most = FMath::Max(Most, FVector3f::Dist(Mesh.Posed[A], Mesh.Posed[B]) - FVector3f::Dist(Mesh.Morphed[A], Mesh.Morphed[B]));
			}
		}
	}
	return Most;
}

bool FHoamatSculptor::Projection(FMatrix& Matrix, FIntRect& Rect) const
{
	const AHoamatCharacter* Who = Character();
	const APlayerController* Player = Who ? UGameplayStatics::GetPlayerController(Who, 0) : nullptr;
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	FSceneViewProjectionData Data;
	if (!Local || !Local->ViewportClient || !Local->GetProjectionData(Local->ViewportClient->Viewport, Data))
	{
		return false;
	}
	Matrix = Data.ComputeViewProjectionMatrix();
	Rect = Data.GetConstrainedViewRect();
	return true;
}

FHoamatSculptor::FHit FHoamatSculptor::Pick(const FVector2D& Pixel)
{
	const double Start = FPlatformTime::Seconds();
	FHit Hit;
	FMatrix Matrix;
	FIntRect Rect;
	if (!Projection(Matrix, Rect) || !Update())
	{
		return Hit;
	}
	FVector Origin;
	FVector Along;
	FSceneView::DeprojectScreenToWorld(Pixel, Rect, Matrix.InverseFast(), Origin, Along);
	Hit.Distance = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FShaped& Mesh = Meshes[Index];
		const FTransform& ToWorld = Mesh.Component->GetComponentTransform();
		const FVector3f From(ToWorld.InverseTransformPosition(Origin));
		const FVector3f Way(ToWorld.InverseTransformVector(Along).GetSafeNormal());
		const TArray<uint16>& Triangles = Mesh.Source->Triangles;
		for (int32 Triangle = 0; Triangle < Triangles.Num(); Triangle += 3)
		{
			const FVector3f& A = Mesh.Posed[Triangles[Triangle]];
			const FVector3f& B = Mesh.Posed[Triangles[Triangle + 1]];
			const FVector3f& C = Mesh.Posed[Triangles[Triangle + 2]];
			float U = 0;
			float V = 0;
			const float Far = Meet(From, Way, A, B, C, U, V);
			if (Far > 0 && Far < Hit.Distance)
			{
				Hit.Distance = Far;
				Hit.Mesh = Index;
				Hit.Triangle = Triangle;
				Hit.Share = FVector3f(1 - U - V, U, V);
				Hit.Facing = FMath::Sign(FVector3f::DotProduct(FVector3f::CrossProduct(B - A, C - A), Way));
			}
		}
	}
	if (Hit.IsValid())
	{
		const FShaped& Mesh = Meshes[Hit.Mesh];
		float Strongest = 0;
		FVector3f Base = FVector3f::ZeroVector;
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const int32 Point = Mesh.Source->Triangles[Hit.Triangle + Corner];
			Base += Mesh.Source->Points[Point] * Hit.Share[Corner];
			Hit.Place += Mesh.Posed[Point] * Hit.Share[Corner];
			const int32 Region = Mesh.Region[Point];
			if (Region != INDEX_NONE && Mesh.Strength[Region][Point] * Hit.Share[Corner] > Strongest)
			{
				Strongest = Mesh.Strength[Region][Point] * Hit.Share[Corner];
				Hit.Region = Region;
			}
		}
		// +X is the left of the person
		Hit.bRight = Base.X < 0;
	}
	LastPickMs = (FPlatformTime::Seconds() - Start) * 1000;
	return Hit;
}

bool FHoamatSculptor::ScreenOf(const FHit& Hit, FVector2D& Out)
{
	FMatrix Matrix;
	FIntRect Rect;
	if (!Hit.IsValid() || !Projection(Matrix, Rect) || !Update())
	{
		return false;
	}
	const FShaped& Mesh = Meshes[Hit.Mesh];
	FVector3f Place = FVector3f::ZeroVector;
	for (int32 Corner = 0; Corner < 3; ++Corner)
	{
		Place += Mesh.Posed[Mesh.Source->Triangles[Hit.Triangle + Corner]] * Hit.Share[Corner];
	}
	return FSceneView::ProjectWorldToScreen(Mesh.Component->GetComponentTransform().TransformPosition(FVector(Place)), Rect, Matrix, Out);
}

bool FHoamatSculptor::ScreenOfBone(FName Bone, FVector2D& Out) const
{
	FMatrix Matrix;
	FIntRect Rect;
	const AHoamatCharacter* Who = Character();
	if (!Who || !Projection(Matrix, Rect))
	{
		return false;
	}
	const USkeletalMeshComponent* Component = Who->GetFace()->GetBoneIndex(Bone) != INDEX_NONE ? Who->GetFace() : Who->GetBody();
	return FSceneView::ProjectWorldToScreen(Component->GetBoneLocation(Bone), Rect, Matrix, Out);
}

void FHoamatSculptor::Highlight(const FHit& Hit, bool bBothSides, TArray<FVector2D>& Points, TArray<float>& Strength,
	TArray<uint32>& Triangles)
{
	Points.Reset();
	Strength.Reset();
	Triangles.Reset();
	FMatrix Matrix;
	FIntRect Rect;
	if (!Hit.IsValid() || Hit.Region == INDEX_NONE || !Projection(Matrix, Rect) || !Update())
	{
		return;
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FShaped& Mesh = Meshes[Index];
		const TArray<float>& Of = Mesh.Strength[Hit.Region];
		const TArray<uint16>& Source = Mesh.Source->Triangles;
		const FTransform& ToWorld = Mesh.Component->GetComponentTransform();
		const APlayerController* Player = UGameplayStatics::GetPlayerController(Character(), 0);
		FVector Eye;
		FRotator Look;
		Player->GetPlayerViewPoint(Eye, Look);
		const FVector3f From(ToWorld.InverseTransformPosition(Eye));
		TMap<int32, uint32> Added;
		for (int32 Triangle = 0; Triangle < Source.Num(); Triangle += 3)
		{
			const int32 Corner[] = { Source[Triangle], Source[Triangle + 1], Source[Triangle + 2] };
			if (Of[Corner[0]] <= 0 && Of[Corner[1]] <= 0 && Of[Corner[2]] <= 0)
			{
				continue;
			}
			if (!bBothSides && (Mesh.Source->Points[Corner[0]].X < 0) != Hit.bRight)
			{
				continue;
			}
			const FVector3f& A = Mesh.Posed[Corner[0]];
			const FVector3f Normal = FVector3f::CrossProduct(Mesh.Posed[Corner[1]] - A, Mesh.Posed[Corner[2]] - A);
			if (FVector3f::DotProduct(Normal, A - From) * Hit.Facing <= 0)
			{
				continue;
			}
			for (const int32 Point : Corner)
			{
				const uint32* Found = Added.Find(Point);
				if (!Found)
				{
					FVector2D Screen = FVector2D::ZeroVector;
					FSceneView::ProjectWorldToScreen(ToWorld.TransformPosition(FVector(Mesh.Posed[Point])), Rect, Matrix, Screen);
					Found = &Added.Add(Point, Points.Add(Screen));
					// only the strongest part of a point lights up fully, so that neighbours do not bleed
					const bool bOwn = Mesh.Region[Point] == Hit.Region;
					Strength.Add(FMath::SmoothStep(0.0f, 0.6f, FMath::Max(Of[Point], 0.0f)) * (bOwn ? 1.0f : 0.25f));
				}
				Triangles.Add(*Found);
			}
		}
	}
}

bool FHoamatSculptor::BeginDrag(const FHit& Hit, const FVector2D& Pixel)
{
	Sliders.Reset();
	FMatrix Matrix;
	FIntRect Rect;
	if (!Hit.IsValid() || Hit.Region == INDEX_NONE || !Projection(Matrix, Rect) || !Update())
	{
		return false;
	}
	const FRegion& Region = Regions[Hit.Region];
	const FShaped& Mesh = Meshes[Hit.Mesh];
	const FTransform& ToWorld = Mesh.Component->GetComponentTransform();
	bDragRight = Hit.bRight;
	DragFrom = Pixel;
	Meant = 0;

	// the points around the grabbed one, the nearer the more they count
	const float Reach = Hit.Mesh ? 4.0f : 0.6f;
	Least = Hit.Mesh ? LeastEffect : LeastOnFace;
	TMap<int32, float> Around;
	for (int32 Point = 0; Point < Mesh.Posed.Num(); ++Point)
	{
		const float Far = FVector3f::Dist(Mesh.Posed[Point], Hit.Place);
		if (Far < Reach)
		{
			Around.Add(Point, 1 - Far / Reach);
		}
	}
	for (int32 Corner = 0; Corner < 3; ++Corner)
	{
		Around.FindOrAdd(Mesh.Source->Triangles[Hit.Triangle + Corner]) += Hit.Share[Corner];
	}
	float Total = 0;
	for (const TPair<int32, float>& Point : Around)
	{
		Total += Point.Value;
	}
	FVector2D At = FVector2D::ZeroVector;
	FSceneView::ProjectWorldToScreen(ToWorld.TransformPosition(FVector(Hit.Place)), Rect, Matrix, At);

	// +1 where dragging to the right leads away from the middle of the person
	FVector2D Middle = FVector2D::ZeroVector;
	FSceneView::ProjectWorldToScreen(ToWorld.TransformPosition(FVector(0, Hit.Place.Y, Hit.Place.Z)), Rect, Matrix, Middle);
	DragOutward = At.X >= Middle.X ? 1 : -1;

	// how far the point goes on the screen for one end of a slider
	const auto Effect = [&](const FString& End) -> FVector2D
	{
		TArray<FString, TInlineAllocator<3>> Names = { End };
		if (Model->IsSymmetric())
		{
			Names.Append({ End + TEXT("_l"), End + TEXT("_r") });
		}
		else
		{
			Names.Add(End + (bDragRight ? TEXT("_r") : TEXT("_l")));
		}
		FVector3f Move = FVector3f::ZeroVector;
		for (const FHoamatPickMorph& Morph : Mesh.Source->Morphs)
		{
			if (!Names.Contains(Morph.Morph.ToString()))
			{
				continue;
			}
			for (int32 Index = 0; Index < Morph.Points.Num(); ++Index)
			{
				const int32 Point = Morph.Points[Index];
				if (const float* Share = Around.Find(Point))
				{
					for (int32 Influence = Point * 4; Influence < Point * 4 + 4; ++Influence)
					{
						const uint8 Weight = Mesh.Source->Weights[Influence];
						if (Weight && Mesh.Bones.IsValidIndex(Mesh.Source->Bones[Influence]))
						{
							Move += FVector3f(Mesh.Bones[Mesh.Source->Bones[Influence]].TransformVector(Morph.Full[Index]))
								* (Weight / 255.0f * *Share / Total);
						}
					}
				}
			}
		}
		FVector2D To = At;
		FSceneView::ProjectWorldToScreen(ToWorld.TransformPosition(FVector(Hit.Place + Move)), Rect, Matrix, To);
		return To - At;
	};

	const FName Names[] = { Region.Across, Region.Up, Region.Depth };
	double Strongest = 0;
	for (int32 Role = 0; Role < 3; ++Role)
	{
		const FHoamatEntry* Entry = Names[Role].IsNone() ? nullptr : FHoamatCatalog::Get().Find(Names[Role]);
		if (!Entry || !FHoamatCreatorModel::Allowed(Entry->People, Model->PersonId()))
		{
			continue;
		}
		if (FSlider* Same = Sliders.FindByPredicate([Entry](const FSlider& S) { return S.Entry == Entry; }))
		{
			Same->Roles |= 1 << Role;
			continue;
		}
		FSlider& Slider = Sliders.AddDefaulted_GetRef();
		Slider.Entry = Entry;
		Slider.Start = Slider.Value = Model->GetSide(*Entry, bDragRight && !Model->IsSymmetric());
		Slider.High = Entry->Max > 0 ? Effect(Entry->Id.ToString() + TEXT("_high")) / Entry->Max : FVector2D::ZeroVector;
		Slider.Low = Entry->Min < 0 ? Effect(Entry->Id.ToString() + TEXT("_low")) / Entry->Min : FVector2D::ZeroVector;
		Slider.Roles = 1 << Role;
		Strongest = FMath::Max3(Strongest, Slider.High.Size(), Slider.Low.Size());
	}
	for (FSlider& Slider : Sliders)
	{
		Slider.bSolved = FMath::Max(Slider.High.Size(), Slider.Low.Size()) >= FMath::Max(Least, LeastShare * Strongest);
	}
	// seen from the side, sideways on the screen is the depth of the person
	FVector Eye;
	FRotator Look;
	UGameplayStatics::GetPlayerController(Character(), 0)->GetPlayerViewPoint(Eye, Look);
	const FVector Right = ToWorld.InverseTransformVectorNoScale(FRotationMatrix(Look).GetUnitAxis(EAxis::Y));
	bFromSide = FMath::Abs(Right.Y) > FMath::Abs(Right.X)
		&& Sliders.ContainsByPredicate([](const FSlider& S) { return (S.Roles & 4) != 0; });
	return Sliders.Num() > 0;
}

void FHoamatSculptor::Drag(const FVector2D& Pixel)
{
	if (!IsDragging())
	{
		return;
	}
	const FVector2D Wanted = Pixel - DragFrom;
	const auto Moved = [](const FSlider& S, double Value) { return (Value > 0 ? S.High : S.Low) * Value; };
	// which way the drag goes is settled once it is long enough to tell
	int32 Going = Meant;
	if (!Going)
	{
		Going = FMath::Abs(Wanted.X) >= FMath::Abs(Wanted.Y) ? (bFromSide ? 4 : 1) : 2;
		Meant = Wanted.Size() > 8 ? Going : 0;
	}
	const int32 Axis = Going == 2 ? 1 : 0;
	for (FSlider& Slider : Sliders)
	{
		Slider.Value = Slider.Start;
	}
	Sliders.StableSort([Going](const FSlider& A, const FSlider& B) { return (A.Roles & Going) > (B.Roles & Going); });
	// the slider meant for this way may move nothing that can be seen on it, the belly seen from the front
	// for one; then it goes at a fixed rate
	FSlider* Lead = Sliders.Num() && (Sliders[0].Roles & Going) ? &Sliders[0] : nullptr;
	const bool bByRate = Lead && FMath::Max(FMath::Abs(Lead->High[Axis]), FMath::Abs(Lead->Low[Axis])) < Least;
	if (bByRate)
	{
		Lead->Value += (Axis ? -Wanted.Y : DragOutward * Wanted.X) / FixedRate;
	}
	// one slider after the other takes up what is still missing, a few times round
	for (int32 Round = 0; !bByRate && Round < 12; ++Round)
	{
		for (FSlider& Slider : Sliders)
		{
			if (!Slider.bSolved)
			{
				continue;
			}
			FVector2D Missing = Wanted;
			for (const FSlider& Other : Sliders)
			{
				if (&Other != &Slider && Other.bSolved)
				{
					Missing -= Moved(Other, Other.Value) - Moved(Other, Other.Start);
				}
			}
			const FVector2D Target = Missing + Moved(Slider, Slider.Start);
			// the slider of the other direction is held back hard, depth only comes in where the two do not reach
			const double Held = Slider.Roles & Going ? 0 : Slider.Roles & 3 ? 0.8 : 0.3;
			double Best = TNumericLimits<double>::Max();
			// each half of the slider is a straight line of its own
			for (const bool bHigh : { false, true })
			{
				const FVector2D& Way = bHigh ? Slider.High : Slider.Low;
				const double From = bHigh ? 0 : Slider.Entry->Min;
				const double To = bHigh ? Slider.Entry->Max : 0;
				const double Weight = FMath::Square(Damping + Held * Way.Size());
				const double Value = FMath::Clamp((FVector2D::DotProduct(Way, Target) + Weight * Slider.Start)
					/ (Way.SizeSquared() + Weight), FMath::Min(From, To), FMath::Max(From, To));
				const double Off = (Way * Value - Target).SizeSquared() + Weight * FMath::Square(Value - Slider.Start);
				if (Off < Best)
				{
					Best = Off;
					Slider.Value = Value;
				}
			}
		}
	}
	TArray<TPair<const FHoamatEntry*, float>> Values;
	for (FSlider& Slider : Sliders)
	{
		Slider.Value = FMath::Clamp(Slider.Value, Slider.Entry->Min, Slider.Entry->Max);
		if (!FMath::IsNearlyEqual(Slider.Value, Slider.Start, 0.001f)
			|| !FMath::IsNearlyEqual(Slider.Value, Model->GetSide(*Slider.Entry, bDragRight && !Model->IsSymmetric()), 0.001f))
		{
			Values.Emplace(Slider.Entry, Slider.Value);
		}
	}
	if (Values.Num())
	{
		Model->SetSides(Values, bDragRight);
	}
}

void FHoamatSculptor::EndDrag()
{
	Sliders.Reset();
}

TArray<const FHoamatEntry*> FHoamatSculptor::Dragged() const
{
	TArray<const FSlider*> Sorted;
	for (const FSlider& Slider : Sliders)
	{
		Sorted.Add(&Slider);
	}
	Sorted.StableSort([](const FSlider& A, const FSlider& B) { return FMath::Abs(A.Value - A.Start) > FMath::Abs(B.Value - B.Start); });
	TArray<const FHoamatEntry*> Out;
	for (const FSlider* Slider : Sorted)
	{
		Out.Add(Slider->Entry);
	}
	return Out;
}

float FHoamatSculptor::ValueOf(const FHoamatEntry& Entry) const
{
	return Model->GetSide(Entry, bDragRight && !Model->IsSymmetric());
}

// ---------------------------------------------------------------------------- the widget

void SHoamatSculptArea::Construct(const FArguments& Args, TSharedRef<FHoamatCreatorModel> InModel)
{
	Model = InModel;
	Sculptor.Emplace(InModel);
	OnTurn = Args._OnTurn;
	OnTilt = Args._OnTilt;
	OnZoom = Args._OnZoom;
	OnChanged = Args._OnChanged;
}

void SHoamatSculptArea::SetOn(bool bNew)
{
	StopDrag();
	bOn = bNew;
	Hover = FHoamatSculptor::FHit();
}

FVector2D SHoamatSculptArea::PixelOf(const FVector2D& ScreenPlace) const
{
	const FGeometry& Geometry = GetTickSpaceGeometry();
	FVector2D Size(1, 1);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Size);
	}
	const FVector2D Area = Geometry.GetAbsoluteSize();
	return Area.X > 0 && Area.Y > 0 ? (ScreenPlace - FVector2D(Geometry.GetAbsolutePosition())) * Size / Area : FVector2D::ZeroVector;
}

FVector2D SHoamatSculptArea::ToScreen(const FVector2D& Pixel) const
{
	const FGeometry& Geometry = GetTickSpaceGeometry();
	FVector2D Size(1, 1);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Size);
	}
	return FVector2D(Geometry.GetAbsolutePosition()) + Pixel * FVector2D(Geometry.GetAbsoluteSize()) / Size;
}

void SHoamatSculptArea::StopDrag()
{
	if (Sculptor->IsDragging())
	{
		Sculptor->EndDrag();
		Model->EndGesture();
	}
	bTurning = false;
}

void SHoamatSculptArea::Tick(const FGeometry& Geometry, const double Time, const float DeltaTime)
{
	Points.Reset();
	Triangles.Reset();
	if (!bOn || bTurning || Model->IsComparing() || (!bOver && !Sculptor->IsDragging()))
	{
		Hover = FHoamatSculptor::FHit();
		return;
	}
	if (!Sculptor->IsDragging())
	{
		Hover = Sculptor->Pick(PixelOf(Mouse));
	}
	Sculptor->Highlight(Sculptor->IsDragging() ? Grabbed : Hover, Model->IsSymmetric(), Points, Strength, Triangles);
}

int32 SHoamatSculptArea::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle&, bool) const
{
	FVector2D Size(1, 1);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Size);
	}
	const FVector2D ToLocal = FVector2D(Geometry.GetLocalSize()) / Size;
	if (Triangles.Num())
	{
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("WhiteBrush"));
		const FLinearColor Colour = HoamatTheme::Accent();
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(Points.Num());
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			FColor At = Colour.ToFColor(true);
			At.A = uint8(255 * Tint * Strength[Index]);
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),
				FVector2f(Points[Index] * ToLocal), FVector2f(0.5f, 0.5f), At));
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer + 1, Handle, Vertices, Triangles, nullptr, 0, 0);
	}
	if (Sculptor->IsDragging())
	{
		// name and value of what the drag changes, beside the mouse
		const TArray<const FHoamatEntry*> Entries = Sculptor->Dragged();
		const FSlateFontInfo Font = HoamatTheme::Font(15, "Bold");
		const FVector2D At = Geometry.AbsoluteToLocal(Mouse) + FVector2D(28, -12);
		for (int32 Index = 0; Index < FMath::Min(Entries.Num(), 2); ++Index)
		{
			const FHoamatEntry& Entry = *Entries[Index];
			const int32 Shown = FMath::RoundToInt32(100 * Sculptor->ValueOf(Entry));
			const FString Text = FString::Printf(TEXT("%s  %s%d"), *FHoamatCatalog::Text(Entry.Label, Model->GetLanguage()),
				Shown > 0 ? TEXT("+") : TEXT(""), Shown);
			const FVector2D Line = At + FVector2D(0, Index * 30);
			FSlateDrawElement::MakeBox(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2D(250, 28), FSlateLayoutTransform(Line)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, HoamatTheme::Panel());
			FSlateDrawElement::MakeText(Out, Layer + 3, Geometry.ToPaintGeometry(FVector2D(240, 26), FSlateLayoutTransform(Line + FVector2D(10, 3))),
				Text, Font, ESlateDrawEffect::None, HoamatTheme::Text());
		}
	}
	return Layer + 4;
}

FReply SHoamatSculptArea::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Mouse = Last = Event.GetScreenSpacePosition();
	if (Sculptor->IsDragging() || bTurning)
	{
		return FReply::Handled();
	}
	if (bOn && Event.GetEffectingButton() == EKeys::LeftMouseButton && !Model->IsComparing())
	{
		const FHoamatSculptor::FHit Hit = Sculptor->Pick(PixelOf(Mouse));
		if (Sculptor->BeginDrag(Hit, PixelOf(Mouse)))
		{
			Grabbed = Hit;
			Model->BeginGesture();
			return FReply::Handled().CaptureMouse(AsShared());
		}
	}
	bTurning = true;
	return FReply::Handled().CaptureMouse(AsShared());
}

FReply SHoamatSculptArea::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Mouse = Event.GetScreenSpacePosition();
	bOver = true;
	if (Sculptor->IsDragging())
	{
		Sculptor->Drag(PixelOf(Mouse));
		const TArray<const FHoamatEntry*> Entries = Sculptor->Dragged();
		if (Entries.Num() && !Mouse.Equals(Last, 0.5))
		{
			OnChanged.ExecuteIfBound(Entries[0]);
		}
		return FReply::Handled();
	}
	if (!bTurning || !HasMouseCapture())
	{
		return FReply::Unhandled();
	}
	OnTurn.ExecuteIfBound(Mouse.X - Last.X);
	OnTilt.ExecuteIfBound(Mouse.Y - Last.Y);
	Last = Mouse;
	return FReply::Handled();
}

FReply SHoamatSculptArea::OnMouseButtonUp(const FGeometry&, const FPointerEvent&)
{
	StopDrag();
	return FReply::Handled().ReleaseMouseCapture();
}

void SHoamatSculptArea::OnMouseLeave(const FPointerEvent& Event)
{
	SLeafWidget::OnMouseLeave(Event);
	bOver = false;
}

void SHoamatSculptArea::OnMouseCaptureLost(const FCaptureLostEvent&)
{
	StopDrag();
}

FReply SHoamatSculptArea::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	OnZoom.ExecuteIfBound(Event.GetWheelDelta());
	return FReply::Handled();
}

FCursorReply SHoamatSculptArea::OnCursorQuery(const FGeometry&, const FPointerEvent&) const
{
	if (Sculptor->IsDragging() || (Hover.IsValid() && Hover.Region != INDEX_NONE))
	{
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}
	return FCursorReply::Cursor(bTurning ? EMouseCursor::GrabHandClosed : EMouseCursor::GrabHand);
}
