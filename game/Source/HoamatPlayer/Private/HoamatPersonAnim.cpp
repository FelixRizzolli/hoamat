#include "HoamatPersonAnim.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "TwoBoneIK.h"

namespace
{
	// the mesh looks along its Y axis, the person along X
	const FQuat ToMesh(FVector::UpVector, UE_HALF_PI);

	FVector MeshVector(const FVector& Person)
	{
		return ToMesh.RotateVector(Person);
	}

	FQuat MeshTurn(const FQuat& Person)
	{
		return ToMesh * Person * ToMesh.Inverse();
	}

	/** Turn around an axis seen from the person */
	FQuat Around(const FVector& PersonAxis, float Degrees)
	{
		return FQuat(MeshVector(PersonAxis), FMath::DegreesToRadians(Degrees));
	}

	enum EBone
	{
		Pelvis, Spine1, Spine2, Spine3, Spine4, Spine5, Neck1, Neck2, Head,
		ThighL, CalfL, FootL, ThighR, CalfR, FootR,
		UpperArmL, LowerArmL, HandL, UpperArmR, LowerArmR, HandR,
		BoneCount
	};

	const TCHAR* const BoneNames[BoneCount] = {
		TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"),
		TEXT("neck_01"), TEXT("neck_02"), TEXT("head"),
		TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"),
		TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")
	};

	/** Fingers of a hand, for closing it around a bar; a skeleton without them only turns the hand */
	const TCHAR* const FingerNames[5] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky"), TEXT("thumb") };

	/** The pose of one frame in mesh space, kept in step with the local pose */
	struct FBody
	{
		FCompactPose& Local;
		const FBoneContainer& Bones;
		TArray<FTransform, TInlineAllocator<128>> Mesh;

		explicit FBody(FCompactPose& Pose) : Local(Pose), Bones(Pose.GetBoneContainer())
		{
			Mesh.SetNum(Pose.GetNumBones());
			Refresh(0);
		}

		/** Parents come before their children */
		void Refresh(int32 From)
		{
			for (int32 Index = From; Index < Mesh.Num(); ++Index)
			{
				const FCompactPoseBoneIndex Bone(Index);
				const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
				Mesh[Index] = Parent.IsValid() ? Local[Bone] * Mesh[Parent.GetInt()] : Local[Bone];
			}
		}

		void Set(int32 Index, const FTransform& New)
		{
			const FCompactPoseBoneIndex Bone(Index);
			const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
			Local[Bone] = Parent.IsValid() ? New.GetRelativeTransform(Mesh[Parent.GetInt()]) : New;
			Local[Bone].NormalizeRotation();
			Refresh(Index);
		}

		void Turn(int32 Index, const FQuat& By)
		{
			if (Index != INDEX_NONE)
			{
				FTransform New = Mesh[Index];
				New.SetRotation((By * New.GetRotation()).GetNormalized());
				Set(Index, New);
			}
		}

		/** Bends a limb so that its end reaches the target. The hand or foot keeps the given turn. */
		void Reach(int32 Root, int32 Joint, int32 End, const FVector& Target, const FVector& Pole, const FQuat& EndTurn)
		{
			FTransform A = Mesh[Root];
			FTransform B = Mesh[Joint];
			FTransform C = Mesh[End];
			AnimationCore::SolveTwoBoneIK(A, B, C, Pole, Target, false, 1, 1);
			C.SetRotation(EndTurn);
			Set(Root, A);
			Set(Joint, B);
			Set(End, C);
		}
	};

	struct FHoamatPersonProxy : public FAnimInstanceProxy
	{
		using FAnimInstanceProxy::FAnimInstanceProxy;

		FHoamatBodyInput Input;
		int32 Index[BoneCount];
		/** Three bones for each finger of both hands */
		int32 Finger[2][5][3];
		/** Turns of pelvis and feet in the rest pose of the mesh */
		FQuat RestPelvis = FQuat::Identity;
		FQuat RestFoot[2] = { FQuat::Identity, FQuat::Identity };
		uint16 Serial = 0;
		bool bComplete = false;

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			Input = CastChecked<UHoamatPersonAnim>(Instance)->Input;
		}

		void FindBones(FCompactPose& Pose)
		{
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			if (Serial == Bones.GetSerialNumber())
			{
				return;
			}
			Serial = Bones.GetSerialNumber();
			bComplete = true;
			for (int32 Bone = 0; Bone < BoneCount; ++Bone)
			{
				const int32 MeshBone = Bones.GetReferenceSkeleton().FindBoneIndex(BoneNames[Bone]);
				Index[Bone] = MeshBone == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBone)).GetInt();
				// skeletons may have fewer bones in spine and neck
				const bool bOptional = Bone == Spine4 || Bone == Spine5 || Bone == Neck2;
				bComplete &= bOptional || Index[Bone] != INDEX_NONE;
			}
			for (int32 Bone = 0; Bone < 30; ++Bone)
			{
				const FString Name = FString::Printf(TEXT("%s_%02d_%s"), FingerNames[Bone / 3 % 5], Bone % 3 + 1, Bone < 15 ? TEXT("l") : TEXT("r"));
				const int32 MeshBone = Bones.GetReferenceSkeleton().FindBoneIndex(*Name);
				Finger[Bone / 15][Bone / 3 % 5][Bone % 3] = MeshBone == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBone)).GetInt();
			}
			if (bComplete)
			{
				FCompactPose Rest;
				Rest.SetBoneContainer(&Bones);
				Rest.ResetToRefPose();
				const FBody Body(Rest);
				RestPelvis = Body.Mesh[Index[Pelvis]].GetRotation();
				RestFoot[0] = Body.Mesh[Index[FootL]].GetRotation();
				RestFoot[1] = Body.Mesh[Index[FootR]].GetRotation();
			}
		}

		void MixClips(FPoseContext& Output) const
		{
			Output.ResetToRefPose();
			const int32 Count = Output.Pose.GetNumBones();
			TArray<FTransform, TInlineAllocator<128>> Sum;
			float Total = 0;
			for (const FHoamatClipSample& Sample : Input.Clips)
			{
				if (!Sample.Clip || Sample.Weight < 0.001f)
				{
					continue;
				}
				FCompactPose Pose;
				Pose.SetBoneContainer(&Output.Pose.GetBoneContainer());
				FBlendedCurve Curve;
				Curve.InitFrom(Output.Curve);
				UE::Anim::FStackAttributeContainer Attributes;
				FAnimationPoseData Data(Pose, Curve, Attributes);
				Sample.Clip->GetAnimationPose(Data, FAnimExtractContext(double(Sample.Time)));

				if (Sum.IsEmpty())
				{
					Sum.Init(FTransform(FQuat(0, 0, 0, 0), FVector::ZeroVector, FVector::ZeroVector), Count);
				}
				for (int32 Bone = 0; Bone < Count; ++Bone)
				{
					Sum[Bone].AccumulateWithShortestRotation(Pose[FCompactPoseBoneIndex(Bone)], ScalarRegister(Sample.Weight));
				}
				Total += Sample.Weight;
			}
			if (Total <= 0)
			{
				return;
			}
			// the root stays, the capsule moves the person
			for (int32 Bone = 1; Bone < Count; ++Bone)
			{
				FTransform& Out = Output.Pose[FCompactPoseBoneIndex(Bone)];
				FQuat Turn = Sum[Bone].GetRotation();
				Turn.Normalize();
				Out = FTransform(Turn, Sum[Bone].GetTranslation() / Total, Out.GetScale3D());
			}
		}

		/** Puts the action clip over the walking: everything above the hips, the rest if the person stands */
		void AddAction(FPoseContext& Output) const
		{
			if (!Input.Action || Input.ActionWeight < 0.001f || !bComplete)
			{
				return;
			}
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			FCompactPose Pose;
			Pose.SetBoneContainer(&Bones);
			FBlendedCurve Curve;
			Curve.InitFrom(Output.Curve);
			UE::Anim::FStackAttributeContainer Attributes;
			FAnimationPoseData Data(Pose, Curve, Attributes);
			Input.Action->GetAnimationPose(Data, FAnimExtractContext(double(Input.ActionTime)));
			TArray<bool, TInlineAllocator<128>> Upper;
			Upper.SetNumZeroed(Pose.GetNumBones());
			for (int32 Bone = 1; Bone < Upper.Num(); ++Bone)
			{
				const int32 Parent = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(Bone)).GetInt();
				Upper[Bone] = Bone == Index[Spine1] || (Parent != INDEX_NONE && Upper[Parent]);
				const float Weight = Input.ActionWeight * (Upper[Bone] ? 1 : 1 - Input.Moving);
				const FCompactPoseBoneIndex At(Bone);
				if (Weight > 0.001f)
				{
					Output.Pose[At].BlendWith(Pose[At], Weight);
				}
			}
		}

		void MoveLimb(FBody& Body, EBone Root, const FVector& Target, const FVector& StancePole, float Weight, const FQuat& EndTurn, const FVector& Bias = FVector::ZeroVector) const
		{
			const FVector Joint = Body.Mesh[Index[Root + 1]].GetTranslation();
			const FVector Hip = Body.Mesh[Index[Root]].GetTranslation();
			// without a stance the joint bends the way it is bent already
			const FVector Middle = (Hip + Target) / 2;
			const FVector Current = Middle + ((Joint - Middle).GetSafeNormal() + Bias).GetSafeNormal() * 60;
			const FVector Pole = FMath::Lerp(Current, (Hip + Target) / 2 + StancePole * 60, Weight);
			Body.Reach(Index[Root], Index[Root + 1], Index[Root + 2], Target, Pole, EndTurn);
		}

		/** Direction of the straight fingers when the hand holds the bar: away from the shoulder, across the bar */
		FVector GripFront(const FBody& Body, int32 Hand, const FVector& Bar, const FVector& Thumb) const
		{
			const FVector Shoulder = Body.Mesh[Index[Hand == 0 ? UpperArmL : UpperArmR]].GetTranslation();
			return FVector::VectorPlaneProject(Bar - Shoulder, Thumb).GetSafeNormal();
		}

		/** Lays the palm on the bar and closes the fingers */
		void CloseHand(FBody& Body, int32 Hand, const FVector& Thumb, const FVector& Front, const FVector& Palm, float Weight) const
		{
			const int32 End = Index[Hand == 0 ? HandL : HandR];
			const int32* First = Finger[Hand][0];
			const int32* Last = Finger[Hand][3];
			const int32 Middle = Finger[Hand][1][0];
			if (*First == INDEX_NONE || *Last == INDEX_NONE || Middle == INDEX_NONE)
			{
				return;
			}
			const FVector Straight = Body.Mesh[Middle].GetTranslation() - Body.Mesh[End].GetTranslation();
			const FVector Across = Body.Mesh[*First].GetTranslation() - Body.Mesh[*Last].GetTranslation();
			const FQuat Now = FRotationMatrix::MakeFromXY(Straight, Across).ToQuat();
			const FQuat Wanted = FRotationMatrix::MakeFromXY(Front, Thumb).ToQuat();
			Body.Turn(End, FQuat::Slerp(FQuat::Identity, Wanted * Now.Inverse(), Weight));

			const FVector Axis = FVector::CrossProduct(Front, Palm).GetSafeNormal();
			const float Degrees[3] = { 50, 70, 40 };
			for (int32 Each = 0; Each < 4; ++Each)
			{
				for (int32 Part = 0; Part < 3; ++Part)
				{
					Body.Turn(Finger[Hand][Each][Part], FQuat(Axis, FMath::DegreesToRadians(Weight * Degrees[Part])));
				}
			}
			// the thumb goes around the other side of the bar
			const FVector Ways[2] = { Palm * 0.8 + Front * 0.5 + Thumb * 0.3, Front * 0.85 + Palm * 0.45 };
			for (int32 Part = 0; Part < 2; ++Part)
			{
				const int32 Bone = Finger[Hand][4][Part];
				const int32 Next = Finger[Hand][4][Part + 1];
				if (Bone != INDEX_NONE && Next != INDEX_NONE)
				{
					const FVector Points = (Body.Mesh[Next].GetTranslation() - Body.Mesh[Bone].GetTranslation()).GetSafeNormal();
					Body.Turn(Bone, FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Points, Ways[Part].GetSafeNormal()), Weight));
				}
			}
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			MixClips(Output);
			FindBones(Output.Pose);
			AddAction(Output);
			if (bComplete)
			{
				Shape(Output.Pose);
			}
			if (Input.HeldWeight > 0)
			{
				const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
				for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
				{
					const int32 MeshBone = Bones.MakeMeshPoseIndex(Bone).GetInt();
					if (Input.Held.IsValidIndex(MeshBone))
					{
						Output.Pose[Bone].BlendWith(Input.Held[MeshBone], Input.HeldWeight);
					}
				}
			}
			return true;
		}

		void Shape(FCompactPose& Pose) const
		{
			FBody Body(Pose);
			const FHoamatStance& Stance = Input.Stance;
			const float Weight = FMath::Clamp(Input.StanceWeight, 0.f, 1.f);
			const EBone Feet[2] = { FootL, FootR };
			const EBone Hands[2] = { HandL, HandR };
			const FTransform OldFoot[2] = { Body.Mesh[Index[FootL]], Body.Mesh[Index[FootR]] };

			// hips
			const FQuat PelvisTurn = MeshTurn(Stance.PelvisTurn.Quaternion());
			FTransform Hips = Body.Mesh[Index[Pelvis]];
			Hips.SetTranslation(FMath::Lerp(Hips.GetTranslation() + MeshVector(Input.PelvisMove), MeshVector(Stance.Pelvis), Weight));
			Hips.SetRotation(FQuat::Slerp(Hips.GetRotation(), PelvisTurn * RestPelvis, Weight));
			const FQuat Lean = Around(FVector::RightVector, Input.LeanForward * 0.4f) * Around(FVector::ForwardVector, -Input.LeanRight * 0.4f);
			Hips.SetRotation(Lean * Hips.GetRotation());
			Body.Set(Index[Pelvis], Hips);

			// spine and neck, bent around the axis of the hips
			const FQuat Hip = FQuat::Slerp(FQuat::Identity, PelvisTurn, Weight);
			const FVector Side = Hip.RotateVector(MeshVector(FVector::RightVector));
			const FVector Front = Hip.RotateVector(MeshVector(FVector::ForwardVector));
			const float Bend = Input.Spine + Input.LeanForward * 0.6f + Stance.Spine * Weight;
			const int32 SpineBones = Index[Spine5] == INDEX_NONE ? 3 : 5;
			for (int32 Bone = 0; Bone < SpineBones; ++Bone)
			{
				const FQuat Twist(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw * 0.25f / SpineBones));
				const FQuat Forward(Side, FMath::DegreesToRadians(Bend / SpineBones));
				const FQuat Sideways(Front, FMath::DegreesToRadians(-Input.LeanRight * 0.6f / SpineBones));
				Body.Turn(Index[Spine1 + Bone], Twist * Sideways * Forward);
			}
			const int32 NeckBones = Index[Neck2] == INDEX_NONE ? 2 : 3;
			for (const EBone Bone : { Neck1, Neck2, Head })
			{
				const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw * 0.75f / NeckBones));
				const FVector Axis = FQuat(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw)).RotateVector(Side);
				// the head stays level when the body bends
				const float Nod = Stance.Neck * Weight - Input.LookPitch - (Input.Spine + Input.LeanForward) * 0.7f;
				Body.Turn(Index[Bone], FQuat(Axis, FMath::DegreesToRadians(Nod / NeckBones)) * Yaw);
			}

			// legs
			for (int32 Foot = 0; Foot < 2; ++Foot)
			{
				const float Out = Foot == 0 ? -1 : 1;
				const FVector Wanted = MeshVector(Foot == 0 ? Stance.FootL : Stance.FootR);
				const FVector Ground = OldFoot[Foot].GetTranslation() + FVector(0, 0, Input.FootLift[Foot]);
				const FVector Target = FMath::Lerp(Ground, Wanted, Weight);
				const FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector, MeshVector(Input.FootNormal[Foot]).GetSafeNormal());
				const FQuat Flat = Around(FVector::RightVector, Stance.FootPitch) * RestFoot[Foot];
				const FQuat Turn = FQuat::Slerp(Tilt * OldFoot[Foot].GetRotation(), Flat, Weight).GetNormalized();
				const FVector Pole = Hip.RotateVector(MeshVector(FVector(1, Out * Stance.KneesOut, 0.2).GetSafeNormal()));
				// a knee never bends backwards, also when the hips went down below it
				MoveLimb(Body, EBone(Feet[Foot] - 2), Target, Pole, Weight, Turn, Front * 2);
			}

			// arms
			const float StanceArms = Weight * FMath::Clamp(Stance.Hands, 0.f, 1.f);
			const float ArmWeight = FMath::Max(StanceArms, Input.HandWeight);
			for (int32 Hand = 0; Hand < 2 && ArmWeight > 0.001f; ++Hand)
			{
				const float Out = Hand == 0 ? -1 : 1;
				const int32 Lower = Index[Hands[Hand] - 1];
				const int32 End = Index[Hands[Hand]];
				const FQuat InArm = Body.Mesh[Lower].GetRotation().Inverse() * Body.Mesh[End].GetRotation();
				const float Carries = Input.HandWeight / ArmWeight;
				FVector Holds = MeshVector(Hand == 0 ? Stance.HandL : Stance.HandR);
				const float Grip = Stance.Grip * StanceArms * (1 - Carries);
				const FVector Thumb = MeshVector(Hand == 0 ? Stance.BarL : Stance.BarR).GetSafeNormal();
				const FVector Reaches = GripFront(Body, Hand, Holds, Thumb);
				// the axes of a mesh follow the left hand, so the palm lies on the other side for each hand
				const FVector Palm = FVector::CrossProduct(Reaches, Thumb) * Out;
				Holds -= (Reaches * 7.5 + Palm * 3) * Stance.Grip;
				const FVector Target = FMath::Lerp(Body.Mesh[End].GetTranslation(), FMath::Lerp(Holds, MeshVector(Input.HandTarget[Hand]), Carries), ArmWeight);
				const FVector Pole = Hip.RotateVector(MeshVector(FVector(-0.6, Out * FMath::Lerp(Stance.ElbowsOut, 0.5f, Input.HandWeight / ArmWeight), -0.6).GetSafeNormal()));
				MoveLimb(Body, EBone(Hands[Hand] - 2), Target, Pole, ArmWeight, Body.Mesh[End].GetRotation());
				// the hand goes along with the lower arm
				FTransform Along = Body.Mesh[End];
				Along.SetRotation((Body.Mesh[Lower].GetRotation() * InArm).GetNormalized());
				Body.Set(End, Along);
				if (Grip > 0.001f)
				{
					CloseHand(Body, Hand, Thumb, Reaches, Palm, Grip);
				}
			}
		}
	};
}

FAnimInstanceProxy* UHoamatPersonAnim::CreateAnimInstanceProxy()
{
	return new FHoamatPersonProxy(this);
}
