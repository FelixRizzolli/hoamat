#include "HoamatCharacterAnim.h"

#include "AnimNode_RigLogic.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"

namespace
{
	struct FSourceNode : public FAnimNode_Base
	{
		// game thread data, copied in PreUpdate
		TMap<FName, FTransform> Leader;
		TMap<FName, float> Controls;
		const UAnimSequence* Sequence = nullptr;
		float Time = 0;

		virtual void Evaluate_AnyThread(FPoseContext& Output) override
		{
			Output.ResetToRefPose();
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			const FReferenceSkeleton& Reference = Bones.GetReferenceSkeleton();
			const USkeleton* Source = Sequence ? Sequence->GetSkeleton() : nullptr;

			for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
			{
				const FName Name = Reference.GetBoneName(Bones.MakeMeshPoseIndex(Index).GetInt());
				if (const FTransform* Copied = Leader.Find(Name))
				{
					Output.Pose[Index] = *Copied;
					continue;
				}
				// the root stays, so that walking is in place
				const int32 SourceIndex = Source && !Index.IsRootBone() ? Source->GetReferenceSkeleton().FindBoneIndex(Name) : INDEX_NONE;
				// the animation was made for a mannequin whose head hangs forward, so neck and head stay upright
				if (SourceIndex == INDEX_NONE || Name == TEXT("neck_01") || Name == TEXT("neck_02") || Name == TEXT("head"))
				{
					continue;
				}
				FTransform Animated;
				Sequence->GetBoneTransform(Animated, FSkeletonPoseBoneIndex(SourceIndex), FAnimExtractContext(double(Time)), false);
				const FTransform& SourceRest = Source->GetReferenceSkeleton().GetRefBonePose()[SourceIndex];
				Output.Pose[Index].SetRotation(Animated.GetRotation());
				if (Name == TEXT("pelvis"))
				{
					// keep the own leg length, take over the up and down movement
					const FVector Rest = Output.Pose[Index].GetTranslation();
					const double Scale = SourceRest.GetTranslation().Size() > 1 ? Rest.Size() / SourceRest.GetTranslation().Size() : 1;
					Output.Pose[Index].SetTranslation(Rest + (Animated.GetTranslation() - SourceRest.GetTranslation()) * Scale);
				}
			}
			for (const TPair<FName, float>& Control : Controls)
			{
				Output.Curve.Add(Control.Key, Control.Value);
			}
		}
	};

	struct FHoamatAnimProxy : public FAnimInstanceProxy
	{
		using FAnimInstanceProxy::FAnimInstanceProxy;

		FSourceNode Source;
		FAnimNode_RigLogic RigLogic;
		FHoamatPose Offsets;
		TMap<FName, FQuat> Turns;
		bool bFollower = false;
		uint16 CachedSerial = 0;

		virtual void Initialize(UAnimInstance* Instance) override
		{
			FAnimInstanceProxy::Initialize(Instance);
			RigLogic.AnimSequence.SetLinkNode(&Source);
			RigLogic.Initialize_AnyThread(FAnimationInitializeContext(this));
			CachedSerial = 0;
		}

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			UHoamatCharacterAnim* Anim = CastChecked<UHoamatCharacterAnim>(Instance);
			Offsets = Anim->Offsets;
			Source.Controls = Anim->Controls;
			Turns = Anim->IdleTurns;
			// a gaze that is set from outside is not disturbed
			bool bGaze = false;
			for (const TPair<FName, float>& Control : Anim->Controls)
			{
				bGaze |= Control.Value > 0 && Control.Key.ToString().Contains(TEXT("eyeLook"));
			}
			for (const TPair<FName, float>& Idle : Anim->IdleControls)
			{
				if (!bGaze || !Idle.Key.ToString().Contains(TEXT("eyeLook")))
				{
					float& Value = Source.Controls.FindOrAdd(Idle.Key);
					Value = FMath::Max(Value, Idle.Value);
				}
			}
			Source.Sequence = Anim->Sequence;
			Source.Time = Anim->Time;
			Source.Leader.Reset();
			bFollower = Anim->Leader != nullptr;
			const USkeletalMesh* Mesh = bFollower ? Anim->Leader->GetSkeletalMeshAsset() : nullptr;
			if (Mesh)
			{
				const TArray<FTransform> Pose = Anim->Leader->GetBoneSpaceTransforms();
				const FReferenceSkeleton& Reference = Mesh->GetRefSkeleton();
				for (int32 Bone = 0; Bone < Pose.Num(); ++Bone)
				{
					Source.Leader.Add(Reference.GetBoneName(Bone), Pose[Bone]);
				}
			}
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			if (CachedSerial != Bones.GetSerialNumber())
			{
				CachedSerial = Bones.GetSerialNumber();
				RigLogic.CacheBones_AnyThread(FAnimationCacheBonesContext(this));
			}
			RigLogic.Evaluate_AnyThread(Output);

			const FReferenceSkeleton& Reference = Bones.GetReferenceSkeleton();
			for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
			{
				const int32 MeshBone = Bones.MakeMeshPoseIndex(Index).GetInt();
				const FName Name = Reference.GetBoneName(MeshBone);
				// The rig writes shared bones as its own neutral values, which would undo the sliders:
				// whatever the body has, comes from the body, offsets included.
				FTransform& Bone = Output.Pose[Index];
				if (const FTransform* Copied = Source.Leader.Find(Name))
				{
					Bone = *Copied;
				}
				else if (Offsets.Moves.IsValidIndex(MeshBone))
				{
					Bone.SetTranslation(Bone.GetTranslation() + FVector(Offsets.Moves[MeshBone]));
					const FVector3f& Turn = Offsets.Turns[MeshBone];
					if (!Turn.IsNearlyZero())
					{
						Bone.SetRotation((Bone.GetRotation() * FQuat::MakeFromRotationVector(FVector(Turn))).GetNormalized());
					}
				}
			}
			if (Turns.Num())
			{
				// parents come before their children
				TArray<FQuat, TInlineAllocator<512>> Turned;
				Turned.Init(FQuat::Identity, Output.Pose.GetNumBones());
				for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
				{
					const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
					const FQuat Above = Parent.IsValid() ? Turned[Parent.GetInt()] : FQuat::Identity;
					FTransform& Bone = Output.Pose[Index];
					if (const FQuat* Turn = Turns.Find(Reference.GetBoneName(Bones.MakeMeshPoseIndex(Index).GetInt())))
					{
						Bone.SetRotation((Above.Inverse() * *Turn * Above * Bone.GetRotation()).GetNormalized());
					}
					Turned[Index.GetInt()] = Above * Bone.GetRotation();
				}
			}
			return true;
		}
	};
}

FAnimInstanceProxy* UHoamatCharacterAnim::CreateAnimInstanceProxy()
{
	return new FHoamatAnimProxy(this);
}
