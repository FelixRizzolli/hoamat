#include "HoamatPeopleAnim.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"

namespace
{
	/** The mesh looks along its Y axis, the person along X */
	FVector ToMesh(const FVector& V)
	{
		return FVector(-V.Y, V.X, V.Z);
	}

	FQuat Around(const FVector& PersonAxis, float Degrees)
	{
		return FQuat(ToMesh(PersonAxis), FMath::DegreesToRadians(Degrees));
	}

	enum EBone
	{
		Pelvis, Spine1, Spine2, Spine3, Spine4, Spine5, Neck1, Neck2, Head,
		ThighL, CalfL, FootL, ThighR, CalfR, FootR, UpperArmL, LowerArmL, HandL, UpperArmR, LowerArmR, HandR, BoneCount
	};

	const TCHAR* const BoneNames[BoneCount] = {
		TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), TEXT("neck_01"), TEXT("neck_02"), TEXT("head"),
		TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"),
		TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")
	};

	/** Changes a pose bone by bone. Places in the mesh are computed when they are asked for, children follow by themselves. */
	struct FBody
	{
		FCompactPose& Pose;
		const FBoneContainer& Bones;

		explicit FBody(FCompactPose& InPose) : Pose(InPose), Bones(InPose.GetBoneContainer()) {}

		FTransform At(int32 Bone) const
		{
			FTransform Out = FTransform::Identity;
			for (FCompactPoseBoneIndex Index(Bone); Index.IsValid(); Index = Bones.GetParentBoneIndex(Index))
			{
				Out = Out * Pose[Index];
			}
			return Out;
		}

		FTransform ParentOf(int32 Bone) const
		{
			const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(FCompactPoseBoneIndex(Bone));
			return Parent.IsValid() ? At(Parent.GetInt()) : FTransform::Identity;
		}

		void SetTurn(int32 Bone, const FQuat& Turn)
		{
			Pose[FCompactPoseBoneIndex(Bone)].SetRotation((ParentOf(Bone).GetRotation().Inverse() * Turn).GetNormalized());
		}

		void Turn(int32 Bone, const FQuat& By)
		{
			SetTurn(Bone, By * At(Bone).GetRotation());
		}

		void Limb(const int32* Three, FVector Target, const FVector& Pole)
		{
			const FVector A = At(Three[0]).GetLocation();
			const FVector B = At(Three[1]).GetLocation();
			const FVector C = At(Three[2]).GetLocation();
			const FVector Joint = PeoplePoses::Joint(A, Target, FVector::Dist(A, B), FVector::Dist(B, C), Pole);
			Turn(Three[0], FQuat::FindBetweenVectors(B - A, Joint - A));
			Turn(Three[1], FQuat::FindBetweenVectors(At(Three[2]).GetLocation() - Joint, Target - Joint));
		}
	};

	struct FHoamatPeopleProxy : public FAnimInstanceProxy
	{
		using FAnimInstanceProxy::FAnimInstanceProxy;

		FPeopleBodyInput Input;
		int32 Index[BoneCount];
		FQuat RestPelvis = FQuat::Identity;
		FQuat RestHead = FQuat::Identity;
		FQuat RestFoot[2] = { FQuat::Identity, FQuat::Identity };
		uint16 Serial = 0;
		bool bComplete = false;

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			Input = CastChecked<UHoamatPeopleAnim>(Instance)->Input;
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
				bComplete &= Index[Bone] != INDEX_NONE;
			}
			if (bComplete)
			{
				FCompactPose Rest;
				Rest.SetBoneContainer(&Bones);
				Rest.ResetToRefPose();
				const FBody Body(Rest);
				RestPelvis = Body.At(Index[Pelvis]).GetRotation();
				RestHead = Body.At(Index[Head]).GetRotation();
				RestFoot[0] = Body.At(Index[FootL]).GetRotation();
				RestFoot[1] = Body.At(Index[FootR]).GetRotation();
			}
		}

		void Mix(FPoseContext& Output) const
		{
			Output.ResetToRefPose();
			float Total = 0;
			for (const FPeopleClip& Each : Input.Clips)
			{
				if (!Each.Clip || Each.Weight < 0.01f)
				{
					continue;
				}
				FCompactPose Pose;
				Pose.SetBoneContainer(&Output.Pose.GetBoneContainer());
				FBlendedCurve Curve;
				Curve.InitFrom(Output.Curve);
				UE::Anim::FStackAttributeContainer Attributes;
				FAnimationPoseData Data(Pose, Curve, Attributes);
				Each.Clip->GetAnimationPose(Data, FAnimExtractContext(double(Each.Time)));
				Total += Each.Weight;
				// the root stays: the person is moved from outside
				for (int32 Bone = 1; Bone < Pose.GetNumBones(); ++Bone)
				{
					const FCompactPoseBoneIndex At(Bone);
					if (Total == Each.Weight)
					{
						Output.Pose[At] = Pose[At];
					}
					else
					{
						Output.Pose[At].BlendWith(Pose[At], Each.Weight / Total);
					}
				}
			}
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			Mix(Output);
			FindBones(Output.Pose);
			if (bComplete)
			{
				Shape(Output.Pose);
			}
			return true;
		}

		void Shape(FCompactPose& Pose) const
		{
			FBody Body(Pose);
			const FPeopleStance& S = Input.Stance;
			const FVector Right = FVector::RightVector;

			// hips: a turn forward around the right side is positive in this space
			const FQuat Lean = Around(Right, -S.HipsPitch);
			FTransform Hips = Body.At(Index[Pelvis]);
			const FTransform Root = Body.ParentOf(Index[Pelvis]);
			Hips.SetTranslation(FMath::Lerp(Hips.GetTranslation(), ToMesh(S.Hips), S.Legs));
			const FQuat Standing = FQuat::Slerp(FQuat::Identity, Lean, 1 - S.Legs) * Hips.GetRotation();
			FVector Feet[2] = { Body.At(Index[FootL]).GetLocation(), Body.At(Index[FootR]).GetLocation() };
			const FQuat FeetTurn[2] = { Body.At(Index[FootL]).GetRotation(), Body.At(Index[FootR]).GetRotation() };
			Hips.SetRotation(FQuat::Slerp(Standing, Lean * RestPelvis, S.Legs));
			FTransform& Local = Pose[FCompactPoseBoneIndex(Index[Pelvis])];
			Local.SetLocation(Root.InverseTransformPosition(Hips.GetLocation()));
			Body.SetTurn(Index[Pelvis], Hips.GetRotation());

			const FQuat Bend = Around(Right, S.Spine / 5) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw * 0.25f / 5));
			for (int32 Bone = Spine1; Bone <= Spine5; ++Bone)
			{
				Body.Turn(Index[Bone], Bend);
			}
			if (Input.LookOn > 0.01f)
			{
				// first straight ahead, whatever clip and back do; the look comes on top
				const FVector Now = (Body.At(Index[Head]).GetRotation() * RestHead.Inverse()).RotateVector(ToMesh(FVector::ForwardVector));
				const FVector Ahead = FQuat(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw * 0.25f)).RotateVector(ToMesh(FVector::ForwardVector));
				const FQuat Part = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Now, Ahead), Input.LookOn / 3);
				for (int32 Bone = Neck1; Bone <= Head; ++Bone)
				{
					Body.Turn(Index[Bone], Part);
				}
			}
			const FVector LookSide = FQuat(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw)).RotateVector(ToMesh(Right));
			const FQuat Nod = FQuat(LookSide, FMath::DegreesToRadians((S.Neck * (1 - 0.6f * Input.LookOn) - Input.LookPitch - S.Spine * 0.5f * (1 - Input.LookOn)) / 3)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Input.LookYaw * 0.75f / 3));
			for (int32 Bone = Neck1; Bone <= Head; ++Bone)
			{
				Body.Turn(Index[Bone], Nod);
			}

			for (int32 i = 0; i < 2; ++i)
			{
				const float Out = i == 0 ? -1 : 1;
				if (S.Legs > 0.01f || FMath::Abs(S.HipsPitch) > 0.5f)
				{
					const int32* Leg = &Index[i == 0 ? ThighL : ThighR];
					const FVector Knee = Lean.RotateVector(ToMesh(FVector(1, Out * S.KneesOut, 0.3f)));
					Body.Limb(Leg, FMath::Lerp(Feet[i], ToMesh(S.Foot[i]), S.Legs), Knee);
					// lying, the toes point up
					const FQuat Flat = Around(Right, FMath::Min(0.f, 60 - S.HipsPitch) * 2.5f) * RestFoot[i];
					Body.SetTurn(Leg[2], FQuat::Slerp(FeetTurn[i], Flat, S.Legs));
				}
				if (S.Arm[i] > 0.01f)
				{
					const int32* Arm = &Index[i == 0 ? UpperArmL : UpperArmR];
					const FVector Now = Body.At(Arm[2]).GetLocation();
					const FVector Middle = (Body.At(Arm[0]).GetLocation() + Now) / 2;
					const FVector Bent = (Body.At(Arm[1]).GetLocation() - Middle).GetSafeNormal();
					const FVector Elbow = ToMesh(FVector(-0.6f, Out * S.ElbowsOut, -0.6f)).GetSafeNormal();
					Body.Limb(Arm, FMath::Lerp(Now, Hips.GetLocation() + ToMesh(S.Hand[i]), S.Arm[i]), FMath::Lerp(Bent, Elbow, S.Arm[i]));
				}
			}
		}
	};
}

FAnimInstanceProxy* UHoamatPeopleAnim::CreateAnimInstanceProxy()
{
	return new FHoamatPeopleProxy(this);
}
