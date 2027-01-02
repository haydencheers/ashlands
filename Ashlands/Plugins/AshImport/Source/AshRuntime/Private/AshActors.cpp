#include "AshActors.h"
#include "AshOptions.h"
#include "AshRide.h"
#include "AshDrift.h"
#include "AshWear.h"
#include "AshStreet.h"

#include "AshFree.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshWerewolf.h"

#include "AshAssets.h"
#include "AshSound.h"
#include "AshSkeletonAnim.h"
#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshReference.h"
#include "AshStray.h"
#include "AshScripts.h"
#include "AshSoundGen.h"
#include "AshUnits.h"
#include "AshStorm.h"
#include "AshVoice.h"
#include "AshWanderComponent.h"

#include "Animation/AnimSequence.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/UObjectIterator.h"

#include "ash/esm/Actors.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"
#include "ash/nif/Flesh.h"
#include "ash/nif/Joints.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifMoving.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshActors, Log, All);

namespace
{
constexpr int32 kClipFps = 30;
constexpr float kFadeLoop = 0.3f, kFadeOnce = 0.15f;  // into a loop, and into a blow, which must not come late
constexpr float kMouthWide = 0.8f, kBlinkLong = 0.32f;  // how far a loud voice opens the mouth; seconds
constexpr float kPeopleNear = 1500.f;  // cm from the eye: further off nobody sees feet and glances
constexpr float kActorScale = AshConvert::DefaultUnitScale;
FString ActorsFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string ActorsUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

bool ActorsLoadNif(const UAshDataSubsystem& Data, const std::string& Model, ash::nif::NifFile& Out)
{
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifError NifErr;
	const std::string Path = ash::vfs::FileSystem::normalize("meshes/" + Model);
	if (!Data.Files().read(Path, Bytes, Err) || !Out.parse(Bytes.data(), Bytes.size(), NifErr)) return false;
	return true;
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Pose component

UAshPoseComponent::UAshPoseComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	IdleRate = FMath::FRandRange(0.93f, 1.07f);
}

FBoxSphereBounds UAshPoseComponent::CalcBounds(const FTransform& To) const
{
	const USkinnedAsset* Of = GetSkinnedAsset();
	const TArray<FTransform>& Bones = GetComponentSpaceTransforms();
	if (!Of || !bPosed || Bones.Num() < 2) return Super::CalcBounds(To);
	if (PadOf.Get() != Of)
	{
		PadOf = Of;
		const FReferenceSkeleton& Ref = Of->GetRefSkeleton();
		TArray<FTransform> At;
		FBox Built(ForceInit);
		for (int32 I = 0; I < Ref.GetNum(); ++I)
		{
			const int32 Up = Ref.GetParentIndex(I);
			At.Add(Up >= 0 ? Ref.GetRefBonePose()[I] * At[Up] : Ref.GetRefBonePose()[I]);
			Built += At.Last().GetLocation();
		}
		const FBox Flesh = Of->GetBounds().GetBox();
		Pad = FMath::Max(15.f, float(FMath::Max((Built.Min - Flesh.Min).GetMax(), (Flesh.Max - Built.Max).GetMax())));
	}
	FBox Now(ForceInit);
	for (const FTransform& B : Bones) Now += B.GetLocation();
	return FBoxSphereBounds(Now.ExpandBy(Pad)).TransformBy(To);
}

int32 UAshPoseComponent::BonesOutside(bool bEngine) const
{
	const FBox Box = (bEngine ? Super::CalcBounds(GetComponentTransform()) : Bounds).GetBox();
	int32 N = 0;
	for (const FTransform& B : GetComponentSpaceTransforms()) N += !Box.IsInsideOrOn(GetComponentTransform().TransformPosition(B.GetLocation()));
	return N;
}

void UAshPoseComponent::SetSkinnedAssetAndUpdate(USkinnedAsset* NewMesh, bool bReinitPose)
{
	bPosed = false;
	Super::SetSkinnedAssetAndUpdate(NewMesh, bReinitPose);
	if (NewMesh) Layers.Find(NewMesh->GetRefSkeleton());
	const USkeletalMesh* Own = Cast<USkeletalMesh>(NewMesh);
	Mouth = Own ? Own->FindMorphTargetAndIndex(TEXT("talk"), MouthAt) : nullptr;
	Eyes = Own ? Own->FindMorphTargetAndIndex(TEXT("blink"), EyesAt) : nullptr;
	BendAt.Reset();
	for (int32 At = INDEX_NONE; Own && Own->FindMorphTargetAndIndex(*FString::Printf(TEXT("bend%d"), BendAt.Num()), At); ) BendAt.Add(At);
	Bent.Init(0.f, BendAt.Num());
	ShowFace();
}

void UAshPoseComponent::ShowFace()
{
	ActiveMorphTargets.Reset();
	const USkeletalMesh* Own = Cast<USkeletalMesh>(GetSkinnedAsset());
	MorphTargetWeights.Init(0.f, Own ? Own->GetMorphTargets().Num() : 0);  // all of them: the card applies every weight, listed as active or not
	if (Mouth && Open > 0.f) { MorphTargetWeights[MouthAt] = Open; ActiveMorphTargets.Add(Mouth, MouthAt); }
	if (Eyes && Shut > 0.f) { MorphTargetWeights[EyesAt] = Shut; ActiveMorphTargets.Add(Eyes, EyesAt); }
	if (Own)
		for (int32 K = 0; K < BendAt.Num(); ++K)
			if (FMath::Abs(Bent[K]) > 0.001f) { MorphTargetWeights[BendAt[K]] = Bent[K]; ActiveMorphTargets.Add(Own->GetMorphTargets()[BendAt[K]], BendAt[K]); }
	MarkRenderDynamicDataDirty();
}

// The shapes of a creature at this moment of its movement; from one clip into the next as its bones go.
void UAshPoseComponent::Bend()
{
	if (BendAt.IsEmpty() || !Current || Current->Shapes != BendAt.Num()) return;
	const float F = FMath::Clamp(Time * kClipFps, 0.f, float(Current->Frames));
	const int32 A = FMath::FloorToInt(F), B = FMath::Min(A + 1, Current->Frames);
	const float Before = Fade > 0.f && BentFrom.Num() == Bent.Num() ? FMath::SmoothStep(0.f, 1.f, Fade / FadeLong) : 0.f;
	bool bNew = false;
	for (int32 K = 0; K < Bent.Num(); ++K)
	{
		float To = FMath::Lerp(Current->ShapeKeys[A * Current->Shapes + K], Current->ShapeKeys[B * Current->Shapes + K], F - A);
		if (Before > 0.f) To = FMath::Lerp(To, BentFrom[K], Before);
		bNew |= FMath::Abs(To - Bent[K]) > 0.0005f;
		Bent[K] = To;
	}
	if (bNew) ShowFace();
}

// Ash.HoldFace <mouth 0-1> <eyes 0-1>: every face held so, to look at; no numbers: as they are of themselves again.
static float GFaceHeld[2] = {-1.f, -1.f};
static FAutoConsoleCommand GAshHoldFaceCmd(TEXT("Ash.HoldFace"), TEXT("Ash.HoldFace <mouth 0-1> <eyes 0-1>: hold every face so; Ash.HoldFace alone lets them go"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
		for (int32 I = 0; I < 2; ++I) GFaceHeld[I] = Args.IsValidIndex(I) ? FMath::Clamp(FCString::Atof(*Args[I]), 0.f, 1.f) : -1.f;
	}));

// The mouth opens as the voice is loud (the original's heads hold one shape, from shut at the start of "Talk" to wide open
// at its end), and the eyes blink every few seconds.
void UAshPoseComponent::Face(float DeltaTime, bool bStill)
{
	if (!Mouth && !Eyes) return;
	const AActor* Me = GetOwner();
	const APawn* Player = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	const UAshCombatComponent* Fight = Me ? Me->FindComponentByClass<UAshCombatComponent>() : nullptr;
	const bool bShown = IsSeen() && Player && FVector::DistSquared(Player->GetActorLocation(), GetComponentLocation()) < FMath::Square(kPeopleNear) && !(Fight && Fight->IsDead());
	float NowOpen = 0.f, NowShut = 0.f;
	if (bShown)
	{
		const UGameInstance* GI = GetWorld()->GetGameInstance();
		const UAshVoiceSubsystem* Voice = GI ? GI->GetSubsystem<UAshVoiceSubsystem>() : nullptr;
		const UAshReferenceComponent* Who = Me ? Me->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		const float Want = Voice && Who && Mouth ? Voice->Loudness(Who) * kMouthWide : 0.f;
		NowOpen = FMath::FInterpTo(Open, Want, DeltaTime, Want > Open ? 30.f : 16.f);  // lips part faster than they close
		if (NowOpen < 0.01f) NowOpen = 0.f;
		if (!bStill && Eyes)
		{
			NextBlink -= DeltaTime;
			if (NextBlink < -kBlinkLong) NextBlink = FMath::FRand() < 0.15f ? 0.2f : FMath::FRandRange(2.f, 6.5f);  // now and then twice
			const float At = -NextBlink / kBlinkLong;
			if (At > 0.f) NowShut = At < 0.4f ? FMath::SmoothStep(0.f, 0.4f, At) : 1.f - FMath::SmoothStep(0.5f, 1.f, At);
		}
	}
	if (GFaceHeld[0] >= 0.f && bShown) NowOpen = GFaceHeld[0];
	if (GFaceHeld[1] >= 0.f && bShown) NowShut = GFaceHeld[1];
	if (NowOpen == Open && NowShut == Shut) return;
	Open = NowOpen;
	Shut = NowShut;
	ShowFace();
}

// Without a screen (tests) those near the player count as seen.
bool UAshPoseComponent::IsSeen() const
{
	if (FApp::CanEverRender()) return WasRecentlyRendered(0.25f);
	const APawn* P = GetWorld() ? UGameplayStatics::GetPlayerPawn(GetWorld(), 0) : nullptr;
	return bPerson && P && FVector::DistSquared(P->GetActorLocation(), GetComponentLocation()) < FMath::Square(kPeopleNear);
}

// Seconds from one pose to the next. Each new pose has every piece of the body bent again by the graphics card, some twenty of them, and in a
// town of a hundred and fifty people that took longer than all the rest of the picture. "Seen" counts whoever throws a shadow or meets a
// ray, so most of them: those far off, and those not on the screen themselves, move in larger steps.
static TAutoConsoleVariable<int32> CVarAshPoseAll(TEXT("Ash.PoseAll"), 0, TEXT("1: everyone takes a new pose every frame, however far away"));
float UAshPoseComponent::PoseEvery() const
{
	if (!FApp::CanEverRender() || CVarAshPoseAll.GetValueOnGameThread()) return 0.f;
	const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Eye || !GetOwner() || GetOwner() == UGameplayStatics::GetPlayerPawn(GetWorld(), 0)) return 0.f;
	const double Away = FVector::Dist(Eye->GetCameraLocation(), GetComponentLocation());
	const bool bOnScreen = GetWorld()->GetTimeSeconds() - GetLastRenderTimeOnScreen() < 0.3f;
	if (!bOnScreen) return Away < 1500.0 ? 1.f / 20.f : 1.f / 8.f;
	// Larger steps from 15 m on were seen, on cliff racers above all (the owner, 31 December).
	return Away < 8000.0 ? 0.f : 1.f / 30.f;
}

void UAshPoseComponent::Play(UAshClip* Clip, bool bLoop)
{
	// Only from a pose someone can see: an unseen actor's bones are stale.
	const bool bFade = Clip && Current && Base.Num() == Clip->Bones && IsSeen();
	if (bFade)
	{
		// The clip before goes on while it fades, unless it was itself still fading in: then from the pose as it is.
		Old = Fade > 0.f ? nullptr : Current;
		OldTime = Time;
		OldRate = Rate;
		FadeFrom = Base;
	}
	else Old = nullptr;
	Fade = FadeLong = bFade ? (bLoop ? kFadeLoop : kFadeOnce) : 0.f;
	BentFrom = Bent;
	Lies = FAshSlack();
	// From one gait into another with the same foot forward.
	const bool bInStep = Clip && Current && Clip->bGait && Current->bGait && Current->Length > 0.f && Clip != Current;
	Time = bInStep ? Time / Current->Length * Clip->Length : 0.f;
	Current = Clip;
	bLooping = bLoop;
	Rate = Clip && bLoop && !Clip->bGait ? IdleRate : 1.f;
	Pose();
}

void UAshPoseComponent::Seek(float Seconds)
{
	if (!Current) return;
	Fade = 0.f;  // posing (corpses, scripts) is immediate
	Time = FMath::Clamp(Seconds, 0.f, Current->Length);
	Pose();
}

void UAshPoseComponent::Sample(const UAshClip& Clip, float At, TArray<FTransform>& Out)
{
	const float F = FMath::Clamp(At * kClipFps, 0.f, float(Clip.Frames));
	const int32 A = FMath::FloorToInt(F), B = FMath::Min(A + 1, Clip.Frames);
	const float U = F - A;
	const FTransform* KA = &Clip.Keys[A * Clip.Bones];
	const FTransform* KB = &Clip.Keys[B * Clip.Bones];
	Out.SetNum(Clip.Bones);
	for (int32 I = 0; I < Clip.Bones; ++I) Out[I].Blend(KA[I], KB[I], U);
}

// A torch lay across the fist: the bone is turned for a shield (the owner, 30 December). Upright in the body's own axes, leaning a little forwards.
FQuat UAshPoseComponent::Upright(const UAshClip* Clip, FName Bone) const
{
	const int32 Index = GetBoneIndex(Bone);
	if (!Clip || Index == INDEX_NONE || Clip->Bones <= Index || Clip->Frames < 0 || Clip->Keys.Num() < Clip->Bones) return FQuat::Identity;
	const int32 Frame = Clip->Frames / 2;
	TArray<FTransform> At;
	At.Append(&Clip->Keys[Frame * Clip->Bones], Clip->Bones);
	const FQuat Lean(FVector::XAxisVector, FMath::DegreesToRadians(12.0));
	return Layers.InBody(At, Index).GetRotation().Inverse() * Lean;
}

// On the bone of the shield a torch stood beside the fist, for that one lies on the forearm (the owner, 1 January 2027). The data says where the
// right hand holds a weapon; the left one closes at the same place, seen in a mirror.
void UAshPoseComponent::InLeftHand(UStaticMeshComponent* Torch, const UAshClip* Clip)
{
	static const FName Hand(TEXT("Left Hand"));
	if (!Torch || !GetSkinnedAsset()) return;
	const FReferenceSkeleton& Ref = GetSkinnedAsset()->GetRefSkeleton();
	const int32 Right = Ref.FindBoneIndex(TEXT("Right Hand"));
	FTransform Grip = FTransform::Identity;
	int32 At = Ref.FindBoneIndex(TEXT("Weapon Bone"));
	while (At != INDEX_NONE && At != Right) { Grip = Grip * Ref.GetRefBonePose()[At]; At = Ref.GetParentIndex(At); }
	const FVector Is = At == Right && Right != INDEX_NONE ? Grip.GetTranslation() : FVector::ZeroVector;
	if (Torch->GetAttachSocketName() != Hand) Torch->AttachToComponent(this, FAttachmentTransformRules::KeepRelativeTransform, Hand);
	Torch->SetRelativeLocationAndRotation(FVector(Is.X, Is.Y, -Is.Z), Clip ? Upright(Clip, Hand) : FQuat::Identity);
	UE_LOG(LogAshActors, Verbose, TEXT("The right hand grips at %s"), *Is.ToCompactString());
}

float UAshPoseComponent::Stand(const UAshClip* Clip)
{
	if (Clip) Stands = Clip;
	const USkeletalMesh* Of = Cast<USkeletalMesh>(GetSkinnedAsset());
	if (!Of) return 0.f;
	Sole = float(Of->GetImportedBounds().GetBox().Min.Z);
	const FSkeletalMeshRenderData* Made = Of->GetResourceForRendering();
	const FReferenceSkeleton& Ref = Of->GetRefSkeleton();
	if (!bPerson || !Stands || !Made || Made->LODRenderData.IsEmpty() || Stands->Bones != Ref.GetNum() || Stands->Keys.Num() < Stands->Bones) return Sole;
	static TMap<TWeakObjectPtr<const USkeletalMesh>, float> Known;
	if (const float* Had = Known.Find(Of)) return Sole = *Had;
	TArray<FTransform> At;
	At.Append(Stands->Keys.GetData(), Stands->Bones);
	const float Low = LowestFoot(At);
	// Anything far off is no foot.
	if (Low < MAX_flt && FMath::Abs(Low - Sole) < 30.f) Sole = Low;
	Known.Add(Of, Sole);
	UE_LOG(LogAshActors, Verbose, TEXT("%s: soles at %.1f, the model at rest ends at %.1f"), *GetNameSafe(GetOwner()), Sole, Of->GetImportedBounds().GetBox().Min.Z);
	return Sole;
}

// How low the skin of the feet comes in this pose; MAX_flt: no feet.
float UAshPoseComponent::LowestFoot(const TArray<FTransform>& At) const
{
	const USkeletalMesh* Of = Cast<USkeletalMesh>(GetSkinnedAsset());
	const FSkeletalMeshRenderData* Made = Of ? Of->GetResourceForRendering() : nullptr;
	if (!Made || Made->LODRenderData.IsEmpty() || At.Num() != Of->GetRefSkeleton().GetNum()) return MAX_flt;
	const FReferenceSkeleton& Ref = Of->GetRefSkeleton();
	const FSkeletalMeshLODRenderData& L = Made->LODRenderData.Last();  // the simplest: its corners are the original's, and they are where the surface is farthest out
	TArray<FMatrix44f> Now;
	TArray<bool> bFoot;
	for (int32 I = 0; I < Ref.GetNum(); ++I)
	{
		const FString Name = Ref.GetBoneName(I).ToString();
		bFoot.Add(Name.Contains(TEXT("Foot")) || Name.Contains(TEXT("Toe")));
		Now.Add(bFoot.Last() ? Of->GetRefBasesInvMatrix()[I] * FMatrix44f(Layers.InBody(At, I).ToMatrixWithScale()) : FMatrix44f::Identity);
	}
	float Low = MAX_flt;
	const auto& Skin = L.SkinWeightVertexBuffer;
	for (uint32 V = 0; V < L.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices(); ++V)
	{
		float Z = 0.f, Sum = 0.f;
		for (uint32 K = 0; K < 4; ++K)
			if (const float W = float(Skin.GetBoneWeight(V, K)); W > 0.f)
			{
				const int32 B = int32(Skin.GetBoneIndex(V, K));
				if (!bFoot.IsValidIndex(B) || !bFoot[B]) continue;
				Z += W * Now[B].TransformPosition(L.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(V)).Z;
				Sum += W;
			}
		if (Sum > 0.6f * 65535.f) Low = FMath::Min(Low, Z / Sum);
	}
	return Low;
}

TArray<FTransform> UAshPoseComponent::LieLocals() const
{
	TArray<FTransform> Out;
	if (Current && BoneSpaceTransforms.Num() == Current->Bones) Sample(*Current, Current->Length, Out);
	else Out = BoneSpaceTransforms;
	return Out;
}

void UAshPoseComponent::Lie(const FAshSlack& As)
{
	Lies = As;
	LiedAt = 0;
	Pose();
	LiedAt = GFrameCounter;
}

void UAshPoseComponent::Pose()
{
	if (!Current || !GetSkinnedAsset() || BoneSpaceTransforms.Num() != Current->Bones) return;
	// As a body was left, after its last movement: found again in a save or when its place is entered.
	if (!IsLimp() && !bLooping && Time >= Current->Length)
		if (const UAshReferenceState* State = GetOwner() ? UAshReferenceState::Get(this) : nullptr; State && State->Slack.Num())
			if (const UAshReferenceComponent* Who = GetOwner()->FindComponentByClass<UAshReferenceComponent>())
				if (const FAshSlack* Was = State->Slack.Find(Who->Key())) Lies = *Was;
	if (Lies.Turns.Num() == Current->Bones)
	{
		// Once a frame: the second time the picture took the bones for still, and whoever was dragged drew a trail (the owner, 31 December).
		if (LiedAt == GFrameCounter) return;
		Sample(*Current, Current->Length, Base);
		for (int32 I = 0; I < Current->Bones; ++I) Base[I].SetRotation(FQuat(Lies.Turns[I]));
		if (Base.IsValidIndex(Lies.RootBone))
		{
			const FReferenceSkeleton& Ref = GetSkinnedAsset()->GetRefSkeleton();
			const int32 First = Lies.RootBone, Before = Ref.GetParentIndex(First);
			Base[First].SetLocation(FVector(Lies.Root));
			// What the first joint hangs on goes with it, not the other way round: of people that is the pelvis, and on it hangs the piece between trunk
			// and legs, which stayed behind where the last movement had left it (the owner, 1 January 2027).
			if (Before > 0)
			{
				TArray<FTransform> Was;
				Sample(*Current, Current->Length, Was);
				FTransform Above = FTransform::Identity;
				for (int32 I = Ref.GetParentIndex(Before); I >= 0; I = Ref.GetParentIndex(I)) Above = Above * Base[I];
				const FTransform Now = Base[First] * Base[Before] * Above;  // where the first joint is to be
				Base[Before] = Was[First].Inverse() * Now * Above.Inverse();
				Base[First] = Was[First];
			}
		}
		SincePose = 0.f;
		BoneSpaceTransforms = Base;
		RefreshBoneTransforms();
		bPosed = true;
		Bend();
		return;
	}
	Sample(*Current, Time, Base);
	if (Under > 0.f && Gait && Gait->Bones == Current->Bones)
	{
		Sample(*Gait, StrideTime, Stride);
		Layers.Legs(Base, Stride, Under);
	}
	if (Holds > 0.f && Held && Held->Bones == Current->Bones)
	{
		Sample(*Held, Held->Length * HoldAt, Stride);
		Layers.Arm(Base, Stride, Holds, HoldShift);
	}
	if (Fade > 0.f && FadeFrom.Num() == Current->Bones)
	{
		if (Old && Old->Bones == Current->Bones)
		{
			// The arm that is held is held in the clip before as well: after a blow the shield sank and came up again (the owner, 30 December).
			Sample(*Old, OldTime, FadeFrom);
			if (Holds > 0.f && Held && Held->Bones == Current->Bones)
			{
				Sample(*Held, Held->Length * HoldAt, Stride);
				Layers.Arm(FadeFrom, Stride, Holds, HoldShift);
			}
		}
		const float Before = FMath::SmoothStep(0.f, 1.f, Fade / FadeLong);
		for (int32 I = 0; I < Current->Bones; ++I)
		{
			const FTransform New = Base[I];
			Base[I].Blend(New, FadeFrom[I], Before);
		}
	}
	SincePose = 0.f;
	BoneSpaceTransforms = Base;
	if (bLeans && (!Leans.IsNearlyZero(0.05) || LeanDown < -0.1f))
	{
		// About its middle, on the ground; beasts face -Y.
		const FQuat To = FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Leans.X)) * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-Leans.Y));
		const FVector Pivot(0.0, 0.0, Sole);
		const FTransform By(To, Pivot - To.RotateVector(Pivot) + FVector(0.0, 0.0, LeanDown / FMath::Max(0.01, GetComponentScale().Z)));
		const FReferenceSkeleton& Tree = GetSkinnedAsset()->GetRefSkeleton();
		for (int32 I = 0; I < BoneSpaceTransforms.Num(); ++I) if (Tree.GetParentIndex(I) == INDEX_NONE) BoneSpaceTransforms[I] = BoneSpaceTransforms[I] * By;
	}
	if (bPerson || Seat)
	{
		Layers.Look(BoneSpaceTransforms, Yaw, Pitch);
		if (Seat) Layers.Ride(BoneSpaceTransforms, *Seat);
		else Layers.Feet(BoneSpaceTransforms, Lift, Slope, Ground);
	}
	RefreshBoneTransforms();
	bPosed = true;
	Bend();
}

static TArray<TWeakObjectPtr<UStaticMeshComponent>> GRugs;

void AshRugs::Lay(UStaticMeshComponent* Piece)
{
	if (!Piece || !Piece->GetStaticMesh()) return;
	const FVector Size = Piece->GetStaticMesh()->GetBoundingBox().GetSize() * Piece->GetComponentScale().GetAbs();
	if (Size.Z > 8.0 || Size.X < 60.0 || Size.Y < 60.0 || Piece->GetUpVector().Z < 0.99) return;
	GRugs.RemoveAllSwap([](const TWeakObjectPtr<UStaticMeshComponent>& R) { return !R.IsValid(); });
	GRugs.Add(Piece);
}

float AshRugs::Top(const FVector& Under, float Highest)
{
	float Best = float(Under.Z);
	for (const TWeakObjectPtr<UStaticMeshComponent>& R : GRugs)
	{
		const UStaticMeshComponent* C = R.Get();
		if (!C || !C->IsVisible() || !C->GetStaticMesh() || !C->Bounds.GetBox().IsInsideXY(Under)) continue;
		const FBox Box = C->GetStaticMesh()->GetBoundingBox();
		const FVector In = C->GetComponentTransform().InverseTransformPosition(Under);
		if (In.X < Box.Min.X || In.X > Box.Max.X || In.Y < Box.Min.Y || In.Y > Box.Max.Y) continue;
		const float Z = float(C->GetComponentTransform().TransformPosition(FVector(In.X, In.Y, Box.Max.Z)).Z);
		if (Z > Best && Z < float(Under.Z) + Highest) Best = Z;
	}
	return Best;
}

// How fast they really move, whom they look at, and the ground under each foot.
void UAshPoseComponent::Live(float DeltaTime)
{
	if (Holding) Held = Holding;
	Holds = FMath::FInterpConstantTo(Holds, Holding ? 1.f : 0.f, DeltaTime, 2.5f);
	const AActor* Me = GetOwner();
	const FVector At = GetComponentLocation();
	const FVector Step = WasAt.IsZero() ? FVector::ZeroVector : At - WasAt;
	WasAt = At;
	if (!Me || DeltaTime <= 0.f) return;
	const FVector Ahead = -GetComponentQuat().GetAxisY();
	const float Now = float(Step.Size2D()) / DeltaTime * ((Step | Ahead) < 0.0 ? -1.f : 1.f);
	Pace = FMath::Abs(Now) > 1500.f ? 0.f : FMath::FInterpTo(Pace, Now, DeltaTime, 12.f);  // more than that is being moved, not walking

	// Legs under a blow, a spell or a flinch.
	const float Made = Gait ? Gait->Speed * float(GetComponentScale().Z) : 0.f;
	const bool bWalks = Made > 1.f && !bLooping && FMath::Abs(Pace) > 50.f && Layers.HasLegs() && Layers.Upright(Base.Num() == BoneSpaceTransforms.Num() ? Base : BoneSpaceTransforms) > 0.f;
	if (bWalks && Under <= 0.f) StrideTime = 0.f;
	Under = FMath::FInterpConstantTo(Under, bWalks ? 1.f : 0.f, DeltaTime, 6.f);
	if (Under > 0.f && Gait && Gait->Length > 0.f)
	{
		StrideTime = FMath::Fmod(StrideTime + DeltaTime * FMath::Clamp(Pace / Made, -1.5f, 1.8f), Gait->Length);
		if (StrideTime < 0.f) StrideTime += Gait->Length;
	}

	const APawn* Player = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	const float Up = Base.Num() == BoneSpaceTransforms.Num() ? Layers.Upright(Base) : 0.f;
	const bool bNear = Player && FVector::DistSquared(Player->GetActorLocation(), At) < FMath::Square(kPeopleNear);

	// The one they fight, or talk to; else the player now and then, when close by and not behind them.
	const UAshCombatComponent* Fight = Me->FindComponentByClass<UAshCombatComponent>();
	const AActor* Whom = Fight && Fight->IsFighting() ? Fight->GetTarget() : nullptr;
	if (!Whom && Player && Player != Me && FVector::DistSquared(Player->GetActorLocation(), At) < FMath::Square(500.f))
	{
		if (AshAnim::Talking(Me)) Whom = Player;
		else
		{
			if ((Attention -= DeltaTime) <= 0.f)
			{
				bAttends = !bAttends;
				Attention = bAttends ? FMath::FRandRange(3.f, 8.f) : FMath::FRandRange(2.f, 6.f);
			}
			if (bAttends) Whom = Player;
		}
	}
	float WantYaw = 0.f, WantPitch = 0.f;
	if (Whom && Layers.HasHead() && Up > 0.f && !(Fight && Fight->IsDead()))
	{
		FVector TheirEyes = Whom->GetActorLocation() + FVector(0, 0, Whom == Player ? 60.f : 0.f);
		if (const UAshPoseComponent* Other = Whom->FindComponentByClass<UAshPoseComponent>(); Other && Other->bPerson && Other->Layers.HasHead())
			TheirEyes = Other->GetBoneTransform(Other->Layers.Head).GetLocation();
		const FVector To = GetComponentTransform().InverseTransformPosition(TheirEyes) - Layers.InBody(Base, Layers.Head).GetLocation();
		const float Side = FMath::FindDeltaAngleDegrees(-90.f, float(To.Rotation().Yaw));
		if (FMath::Abs(Side) < 110.f)
		{
			WantYaw = FMath::Clamp(Side, -65.f, 65.f);
			WantPitch = FMath::Clamp(float(To.Rotation().Pitch), -30.f, 30.f);
		}
	}
	if (Me == Player && Player && Up > 0.f)  // the player's own body: where they look
	{
		const FRotator Looks = Player->GetControlRotation();
		const float Side = FMath::FindDeltaAngleDegrees(float(Ahead.Rotation().Yaw), float(Looks.Yaw));
		if (FMath::Abs(Side) < 115.f) { WantYaw = FMath::Clamp(Side, -70.f, 70.f); WantPitch = FMath::Clamp(FRotator::NormalizeAxis(float(Looks.Pitch)), -30.f, 35.f); }
	}
	// Quick at first and slowing, but never a snap.
	const auto Ease = [DeltaTime](float From, float To) { return From + FMath::Clamp(FMath::FInterpTo(From, To, DeltaTime, 5.f) - From, -200.f * DeltaTime, 200.f * DeltaTime); };
	Yaw = Ease(Yaw, WantYaw * Up);
	Pitch = Ease(Pitch, WantPitch * Up);

	const bool bStands = bNear && Up > 0.f && Layers.HasFeet() && !(Fight && Fight->IsDead());
	Ground = FMath::FInterpConstantTo(Ground, bStands ? Up : 0.f, DeltaTime, 4.f);
	if (!bStands) return;
	const float Tall = float(GetComponentScale().Z);
	const float Floor = float(At.Z) + (Stands ? Sole : float(GetSkinnedAsset()->GetBounds().GetBox().Min.Z)) * Tall;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshFeet), false, Me);
	for (int32 I = 0; I < 2; ++I)
	{
		const FVector Foot = GetComponentTransform().TransformPosition(Layers.InBody(Base, Layers.Side[I].Foot).GetLocation());
		FHitResult Hit;
		float Want = 0.f;
		FVector Lie = FVector::UpVector;
		if (GetWorld()->LineTraceSingleByChannel(Hit, FVector(Foot.X, Foot.Y, Floor + 45.f), FVector(Foot.X, Foot.Y, Floor - 45.f), ECC_Visibility, Q) && !Hit.bStartPenetrating)
		{
			Want = FMath::Clamp(AshRugs::Top(Hit.ImpactPoint, 8.f) - Floor, -30.f, 30.f) / Tall;
			if (Hit.ImpactNormal.Z > 0.7f) Lie = GetComponentQuat().UnrotateVector(Hit.ImpactNormal);
			// The toes may lie on what the ankle is beside: the edge of a rug, a low sill. The foot goes up with them; a stair is too high for that.
			const FVector Toes = Foot + GetComponentQuat().RotateVector(FVector(0, -17, 0)), Aside = GetComponentQuat().RotateVector(FVector(7, 0, 0));
			const float Tread = float(Hit.ImpactPoint.Z);
			for (const FVector& At2 : {Toes + Aside, Toes - Aside})
			{
				FHitResult Toe;
				if (Lie.Z < 0.99) break;
				float Top = AshRugs::Top(FVector(At2.X, At2.Y, Tread), 8.f);
				if (GetWorld()->LineTraceSingleByChannel(Toe, FVector(At2.X, At2.Y, Tread + 6.f), FVector(At2.X, At2.Y, Tread), ECC_Visibility, Q) && !Toe.bStartPenetrating) Top = FMath::Max(Top, float(Toe.ImpactPoint.Z));
				Want = FMath::Max(Want, FMath::Clamp(Top - Floor, -30.f, 30.f) / Tall);
			}
		}
		Lift[I] = FMath::FInterpTo(Lift[I], Want, DeltaTime, 14.f);
		Slope[I] = FMath::VInterpNormalRotationTo(Slope[I], Lie, DeltaTime, 240.f);
	}
}

void UAshPoseComponent::FireNotifies(float From, float To)
{
	const AActor* Owner = bSilent ? nullptr : GetOwner();
	const UAshSoundGenComponent* Gen = Owner ? Owner->FindComponentByClass<UAshSoundGenComponent>() : nullptr;
	if (!Gen) return;
	const UAshCombatComponent* Fight = Owner->FindComponentByClass<UAshCombatComponent>();
	for (const UAshClip::FNotify& N : Current->Notifies)
		if (N.Time >= From && N.Time < To)
			if (USoundBase* S = Gen->SoundFor(EAshSoundGen(N.Kind)))
			{
				// A looping idle moans every few seconds: outside a fight, leave each creature (and everyone) long gaps.
				const EAshSoundGen Kind = EAshSoundGen(N.Kind);
				const bool bCry = Kind == EAshSoundGen::Moan || Kind == EAshSoundGen::Roar || Kind == EAshSoundGen::Scream;
				if (bCry && bLooping && !(Fight && Fight->IsFighting()))
				{
					static double AnyoneNext = 0.0;
					const double Now = FPlatformTime::Seconds();
					if (Now < NextCry || Now < AnyoneNext) continue;
					NextCry = Now + FMath::FRandRange(12.f, 25.f);
					AnyoneNext = Now + 3.0;
				}
				// No two steps quite alike.
				const bool bStep = Kind == EAshSoundGen::LeftFoot || Kind == EAshSoundGen::RightFoot;
				UGameplayStatics::PlaySoundAtLocation(this, S, GetComponentLocation(), N.Volume * (bStep ? FMath::FRandRange(0.8f, 1.f) : 1.f),
					N.Pitch * (bStep ? FMath::FRandRange(0.93f, 1.07f) : bCry ? UAshVoiceSubsystem::CryPitch(Owner) : 1.f));
				// Through a puddle: the water with the step, for people near enough to hear it.
				if (bStep && bPerson && Owner)
					if (const APawn* Ear = UGameplayStatics::GetPlayerPawn(GetWorld(), 0); Ear && FVector::DistSquared(Ear->GetActorLocation(), GetComponentLocation()) < FMath::Square(1200.0))
						if (const UAshStormComponent* Storm = UAshStormComponent::Of(GetWorld()); Storm && Storm->PuddleAt(GetComponentLocation(), 1.f) > 0.15f)
							if (USoundBase* Wet = Gen->SoundFor(Kind == EAshSoundGen::LeftFoot ? EAshSoundGen::SwimLeft : EAshSoundGen::SwimRight))
								UGameplayStatics::PlaySoundAtLocation(this, Wet, GetComponentLocation(), N.Volume * 0.7f, 1.15f);
			}
}

bool UAshPoseComponent::bCountShakes = false;

void UAshPoseComponent::CountShakes(float DeltaTime)
{
	const AActor* Me = GetOwner();
	if (!Me) return;
	const FVector At = Me->GetActorLocation(), Step = At - ShakeAt;
	const float Yaw0 = float(Me->GetActorRotation().Yaw), Turn = FMath::FindDeltaAngleDegrees(ShakeYaw, Yaw0);
	const TCHAR* What = nullptr;
	if (Step.Size() > 0.5 && ShakeStep.Size() > 0.5 && Step.Size() < 100.0 && (Step.GetSafeNormal() | ShakeStep.GetSafeNormal()) < -0.2) What = TEXT("steps");
	else if (FMath::Abs(Turn) > 1.f && FMath::Abs(ShakeTurn) > 1.f && Turn * ShakeTurn < 0.f) What = TEXT("turns");
	else if (Step.Size() > 2.0 && ShakeStep.Size() > 2.0 && FVector::DotProduct(Step.GetSafeNormal(), ShakeStep.GetSafeNormal()) < 0.8) What = TEXT("swerves");
	SinceClip += DeltaTime;
	if (Current != ShakeClip) { if (SinceClip < 0.1f) What = TEXT("clips"); SinceClip = 0.f; ShakeClip = Current; }
	if (What) { ++Shakes; UE_LOG(LogAshActors, Display, TEXT("%s shakes: %s"), *Me->GetActorNameOrLabel(), What); }
	ShakeAt = At; ShakeStep = Step; ShakeYaw = Yaw0; ShakeTurn = Turn;
}

void UAshPoseComponent::Lean(float DeltaTime)
{
	const UWorld* W = GetWorld();
	const APawn* P = UGameplayStatics::GetPlayerPawn(W, 0);
	const USkeletalMesh* Mesh = Cast<USkeletalMesh>(GetSkinnedAsset());
	if (!P || !Mesh) return;
	const FVector At = GetComponentLocation();
	if ((LeanIn -= DeltaTime) <= 0.f)
	{
		LeanIn = FVector::DistSquared(P->GetActorLocation(), At) < FMath::Square(2500.0) ? 0.06f : 0.5f;
		const UAshCombatComponent* C = GetOwner() ? GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
		if (C && C->IsDead()) return;  // as it was when it fell
		const FVector Half = Mesh->GetImportedBounds().BoxExtent * GetComponentScale();
		const double Long = FMath::Clamp(Half.Y * 0.5, 30.0, 90.0), Wide = FMath::Clamp(Half.X * 0.6, 15.0, 60.0);
		const FVector Ahead = -GetComponentQuat().GetAxisY().GetSafeNormal2D(), Right = GetComponentQuat().GetAxisX().GetSafeNormal2D();
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshLean), false, GetOwner());
		Q.AddIgnoredActor(P);
		double Z[5];
		const FVector Off[5] = {FVector::ZeroVector, Ahead * Long, -Ahead * Long, Right * Wide, -Right * Wide};
		LeanTo = FVector2D::ZeroVector;
		LeanDownTo = 0.f;
		bool bHas[5];
		for (int32 I = 0; I < 5; ++I)
		{
			FHitResult G;
			bHas[I] = W->LineTraceSingleByChannel(G, At + Off[I] + FVector(0, 0, 90), At + Off[I] - FVector(0, 0, 170), ECC_Visibility, Q);
			Z[I] = bHas[I] ? G.ImpactPoint.Z : 0.0;
			bHas[I] = bHas[I] && bHas[0] && FMath::Abs(Z[I] - Z[0]) < 75.0;  // an edge, or a stone beside it, is no slope
		}
		// Each way by itself; where one end finds nothing fit, the other and the middle have to do.
		const auto Rise = [&](int32 Up, int32 Down, double Apart) { return bHas[Up] && bHas[Down] ? (Z[Up] - Z[Down]) / (2.0 * Apart) : bHas[Up] ? (Z[Up] - Z[0]) / Apart : bHas[Down] ? (Z[0] - Z[Down]) / Apart : 0.0; };
		const double Nose = FMath::RadiansToDegrees(FMath::Atan(Rise(1, 2, Long))), Side = FMath::RadiansToDegrees(FMath::Atan(Rise(3, 4, Wide)));
		LeanTo = FVector2D(FMath::Clamp(Nose, -28.0, 28.0), FMath::Clamp(Side, -18.0, 18.0));
		// Where it would have to lean more than it can, the lower foot is on the ground and the other in it. And it stands in a hollow, not over it.
		const double More = FMath::Tan(FMath::DegreesToRadians(FMath::Abs(Side - LeanTo.Y))) * Wide + FMath::Tan(FMath::DegreesToRadians(FMath::Abs(Nose - LeanTo.X))) * Long;
		double Sum = 0.0;
		int32 N = 0;
		for (int32 I = 1; I < 5; ++I) if (bHas[I]) { Sum += Z[I] - Z[0]; ++N; }
		LeanDownTo = float(FMath::Clamp(N == 4 ? Sum * 0.25 : 0.0, -14.0, 0.0) - FMath::Min(More, 20.0));
	}
	Leans = FMath::Vector2DInterpTo(Leans, LeanTo, DeltaTime, 7.f);
	LeanDown = FMath::FInterpTo(LeanDown, LeanDownTo, DeltaTime, 7.f);
}

void UAshPoseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bCountShakes) CountShakes(DeltaTime);
	if (!Current) return;
	// Menus stop the world, but not whoever is being talked to (and only actors: not the player's own arms).
	const AActor* Me = GetOwner();
	const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this);
	const bool bStill = Sc && Sc->IsMenuMode() && Me && Me->FindComponentByClass<UAshReferenceComponent>() && !AshAnim::Talking(Me);
	if (bPerson) Face(DeltaTime, bStill);  // a line once begun is heard to its end, menu or no menu
	if (bStill) return;
	if (bLeans) Lean(DeltaTime);
	const bool bEnded = Current->Length <= 0.f || (!bLooping && Time >= Current->Length);
	const bool bFading = Fade > 0.f;
	const bool bLives = bPerson && IsSeen();
	if (bLives) Live(DeltaTime);
	else WasAt = FVector::ZeroVector;
	if (bEnded && !bFading)
	{
		SincePose += DeltaTime;
		if (bLives && SincePose >= PoseEvery() && !(Me && Me->FindComponentByClass<UAshCombatComponent>() && Me->FindComponentByClass<UAshCombatComponent>()->IsDead() && Ground <= 0.f)) Pose();
		return;
	}
	Fade = FMath::Max(0.f, Fade - DeltaTime);
	if (Fade <= 0.f) Old = nullptr;
	if (Old && Old->Length > 0.f)
	{
		OldTime += DeltaTime * OldRate;
		OldTime = Old->bGait ? FMath::Fmod(OldTime, Old->Length) : FMath::Min(OldTime, Old->Length);
	}
	const float From = Time;
	if (!bEnded) Time += DeltaTime * Rate;
	if (ByClock && ByClock == Current && bLooping) Time = float(FMath::Fmod(GetWorld()->GetTimeSeconds(), double(Current->Length)));
	if (!bEnded && Time >= Current->Length)
	{
		FireNotifies(From, Current->Length + 0.001f);
		if (bLooping)
		{
			Time = FMath::Fmod(Time, Current->Length);
			FireNotifies(0.f, Time);
		}
		else
			Time = Current->Length;
	}
	else if (!bEnded)
		FireNotifies(From, Time);
	// Actors out of sight keep their clock but skip the pose (a fade still finishes, so it never sticks half way).
	SincePose += DeltaTime;
	const bool bLast = (bFading && Fade <= 0.f) || (!bEnded && !bLooping && Time >= Current->Length);  // how it is to stay
	if (bLast || ((bFading || IsSeen()) && SincePose >= PoseEvery())) Pose();
}

// Ash.Sit <person> [cm]: the player stands before someone, eye to eye, both in soft white light, to look at a face. Ash.Sit
// alone takes the light away.
static FAutoConsoleCommandWithWorldAndArgs GAshSitCmd(TEXT("Ash.Sit"), TEXT("Ash.Sit <person> [cm]: stand before someone in plain light, to look at their face; Ash.Sit alone: the light away"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) {
		static TWeakObjectPtr<AActor> Lamps;
		if (Lamps.IsValid()) Lamps->Destroy();
		ACharacter* Me = Cast<ACharacter>(UGameplayStatics::GetPlayerPawn(W, 0));
		if (Me) Me->SetActorEnableCollision(Args.IsEmpty());  // no wall pushes the eye aside while looking
		if (Me && Args.IsEmpty()) Me->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		UAshReferenceSubsystem* Refs = UAshReferenceSubsystem::Get(W);
		const TArray<UAshReferenceComponent*> Found = Args.Num() && Refs ? Refs->Find(FName(*Args[0])) : TArray<UAshReferenceComponent*>();
		AActor* Who = Found.Num() ? Found[0]->GetOwner() : nullptr;
		UAshPoseComponent* Body = Who ? Who->FindComponentByClass<UAshPoseComponent>() : nullptr;
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (!Body || !PC || !PC->GetPawn()) return;
		const float Far = Args.Num() > 1 ? FMath::Max(30.f, FCString::Atof(*Args[1])) : 60.f;
		const FVector Head = Body->GetBoneLocation(TEXT("Bip01 Head")) + FVector(0, 0, 8);
		const FVector Ahead = -Body->GetComponentQuat().GetAxisY().GetSafeNormal2D();
		FVector Eye;
		FRotator Dummy;
		PC->GetPlayerViewPoint(Eye, Dummy);
		PC->GetPawn()->SetActorLocation(PC->GetPawn()->GetActorLocation() + (Head + Ahead * Far - Eye), false, nullptr, ETeleportType::TeleportPhysics);
		if (Me)  // held at the height of their eyes, not the player's own
		{
			Me->GetCharacterMovement()->StopMovementImmediately();
			Me->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		}
		// A little down, so that the name in the middle of the screen stands below the chin.
		PC->SetControlRotation((-Ahead).Rotation() + FRotator(-14.f, 0.f, 0.f));
		Lamps = W->SpawnActor<AActor>();
		for (const FVector& From : {Ahead * 120.f + FVector(0, 0, 60) + FVector::CrossProduct(Ahead, FVector::UpVector) * 90.f, Ahead * 140.f + FVector(0, 0, 10) - FVector::CrossProduct(Ahead, FVector::UpVector) * 110.f})
		{
			USpotLightComponent* L = NewObject<USpotLightComponent>(Lamps.Get());
			L->SetMobility(EComponentMobility::Movable);
			if (!Lamps->GetRootComponent()) Lamps->SetRootComponent(L);
			L->IntensityUnits = ELightUnits::Candelas;
			L->Intensity = Lamps->GetRootComponent() == L ? 5.f : 2.f;
			L->SourceRadius = 25.f;
			L->AttenuationRadius = 500.f;
			L->OuterConeAngle = 40.f;
			L->RegisterComponent();
			L->SetWorldLocationAndRotation(Head + From, (-From).Rotation());
		}
	}));

// ---------------------------------------------------------------------------------------------
// Playing either kind of clip

void AshAnim::Play(USkinnedMeshComponent* Mesh, UObject* Clip, bool bLoop)
{
	if (UAshPoseComponent* P = Cast<UAshPoseComponent>(Mesh)) P->Play(Cast<UAshClip>(Clip), bLoop);
	else if (USkeletalMeshComponent* S = Cast<USkeletalMeshComponent>(Mesh))
		if (UAnimSequence* A = Cast<UAnimSequence>(Clip)) S->PlayAnimation(A, bLoop);
}

void AshAnim::SeekEnd(USkinnedMeshComponent* Mesh, UObject* Clip)
{
	if (UAshPoseComponent* P = Cast<UAshPoseComponent>(Mesh)) P->Seek(Length(Clip));
	else if (USkeletalMeshComponent* S = Cast<USkeletalMeshComponent>(Mesh)) S->SetPosition(Length(Clip), false);
}

void AshAnim::Seek(USkinnedMeshComponent* Mesh, float Seconds)
{
	if (UAshPoseComponent* P = Cast<UAshPoseComponent>(Mesh)) P->Seek(Seconds);
	else if (USkeletalMeshComponent* S = Cast<USkeletalMeshComponent>(Mesh)) S->SetPosition(Seconds, false);
}

bool AshAnim::Talking(const AActor* A)
{
	const UGameInstance* GI = A && A->GetWorld() ? A->GetWorld()->GetGameInstance() : nullptr;
	const UAshDialogueSubsystem* D = GI ? GI->GetSubsystem<UAshDialogueSubsystem>() : nullptr;
	return D && D->IsOpen() && D->CurrentSpeaker() && D->CurrentSpeaker()->GetOwner() == A;
}

float AshAnim::Position(const USkinnedMeshComponent* Mesh)
{
	if (const UAshPoseComponent* P = Cast<UAshPoseComponent>(Mesh)) return P->GetTime();
	const USkeletalMeshComponent* S = Cast<USkeletalMeshComponent>(Mesh);
	return S ? S->GetPosition() : 0.f;
}

float AshAnim::Length(const UObject* Clip)
{
	if (const UAshClip* C = Cast<UAshClip>(Clip)) return C->Length;
	const UAnimSequence* A = Cast<UAnimSequence>(Clip);
	return A ? A->GetPlayLength() : 0.f;
}

// ---------------------------------------------------------------------------------------------
// Skinned meshes

namespace
{
// Tangents for normal maps: the pack's own, or worked out from how the texture lies on the triangles.
void ActorTangents(const ash::nif::MeshPart& P, const FVector3f* At, const FVector3f* Normal, const FVector2f* UV, FVector3f* X, FVector3f* Y)
{
	const int32 N = int32(P.positions.size());
	if (P.tangents.size() == P.positions.size())
	{
		for (int32 I = 0; I < N; ++I)
		{
			const auto& T = P.tangents[size_t(I)];
			X[I] = AshConvert::Direction3f(T[0], T[1], T[2]).GetSafeNormal();
			Y[I] = FVector3f::CrossProduct(Normal[I], X[I]) * (T[3] < 0.f ? -1.f : 1.f);
		}
		return;
	}
	TArray<FVector3f> U, D;
	U.SetNumZeroed(N);
	D.SetNumZeroed(N);
	for (const auto& T : P.triangles)
	{
		if (int32(T[0]) >= N || int32(T[1]) >= N || int32(T[2]) >= N) continue;
		const FVector3f E1 = At[T[1]] - At[T[0]], E2 = At[T[2]] - At[T[0]];
		const FVector2f T1 = UV[T[1]] - UV[T[0]], T2 = UV[T[2]] - UV[T[0]];
		const float Det = T1.X * T2.Y - T2.X * T1.Y;
		if (FMath::Abs(Det) < 1e-12f) continue;
		const float Area = FVector3f::CrossProduct(E1, E2).Size();
		const FVector3f AlongU = ((E1 * T2.Y - E2 * T1.Y) / Det).GetSafeNormal() * Area, AlongV = ((E2 * T1.X - E1 * T2.X) / Det).GetSafeNormal() * Area;
		for (const auto K : T) { U[K] += AlongU; D[K] += AlongV; }
	}
	for (int32 I = 0; I < N; ++I)
	{
		X[I] = (U[I] - Normal[I] * (U[I] | Normal[I])).GetSafeNormal();
		if (X[I].IsNearlyZero()) { Normal[I].FindBestAxisVectors(X[I], Y[I]); D[I] = FVector3f::CrossProduct(Normal[I], X[I]); }
		Y[I] = FVector3f::CrossProduct(Normal[I], X[I]);
		if ((Y[I] | D[I]) < 0.f) Y[I] = -Y[I];
	}
}
}  // namespace


USkeletalMesh* UAshAssetSubsystem::BuildSkinnedMesh(const std::vector<ash::nif::SkinnedModel>& Given)
{
	if (Given.empty()) return nullptr;
	std::vector<ash::nif::SkinnedModel> Levels = Given;
	if (AshOptions::RoundBodies())
	{
		const double T0 = FPlatformTime::Seconds();
		for (ash::nif::SkinnedModel& M : Levels) ash::nif::softenJoints(M);
		// Near by each edge is cut twice, some steps off once, and far away it is as it was. What a beast's own movements do to its shape is known for one level only.
		const bool bBends = std::any_of(Levels[0].parts.begin(), Levels[0].parts.end(), [](const ash::nif::ModelPart& P) { return !P.mesh.bends.empty(); });
		if (Levels.size() == 1 && !bBends)
		{
			ash::nif::SkinnedModel Once = Levels[0];
			if (ash::nif::roundFlesh(Once))
			{
				ash::nif::SkinnedModel Twice = Once;
				if (ash::nif::roundFlesh(Twice)) Levels.insert(Levels.begin(), std::move(Twice));
				Levels.insert(Levels.end() - 1, std::move(Once));
			}
		}
		else for (ash::nif::SkinnedModel& M : Levels) ash::nif::roundFlesh(M);
		static double All = 0;
		static int32 Many = 0;
		All += FPlatformTime::Seconds() - T0;
		UE_LOG(LogAshActors, Verbose, TEXT("Rounder bodies: %d so far, %.1f ms each"), ++Many, All * 1000.0 / Many);
	}
	const ash::nif::SkinnedModel& Model = Levels[0];
	// Unreal needs one root: "AshRoot" (identity) parents the file's roots, so model bone i is bone i + 1.
	FReferenceSkeleton RefSkel;
	{
		FReferenceSkeletonModifier Mod(RefSkel, nullptr);
		Mod.Add(FMeshBoneInfo(TEXT("AshRoot"), TEXT("AshRoot"), INDEX_NONE), FTransform::Identity);
		for (const ash::nif::SkelBone& B : Model.bones)
		{
			const ash::nif::Transform Local = B.parent >= 0 ? Model.bones[size_t(B.parent)].refPose.inverse() * B.refPose : B.refPose;
			const FString Name = ActorsFromUtf8(B.name);
			Mod.Add(FMeshBoneInfo(FName(*Name), Name, B.parent + 1),
				FTransform(AshConvert::Rotation(Local.rotation), AshConvert::Position(Local.translation, kActorScale), FVector(Local.scale)));
		}
	}
	const int32 NumBones = RefSkel.GetNum();
	if (NumBones > 255) return nullptr;

	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(this, NAME_None, RF_Transient);
	Mesh->SetRefSkeleton(RefSkel);
	Mesh->CalculateInvRefMatrices();
	Mesh->NeverStream = true;
	Mesh->SetHasVertexColors(true);
	Mesh->AllocateResourceForRendering();
	TArray<FSkeletalMaterial> SkinMaterials;
	FBox Box(ForceInit);
	TArray<FMorphTargetLODModel> Shapes[2];  // the mouth, the eyes
	TArray<FMorphTargetLODModel> Bends;      // what a creature's movements do to it, of its first level
	for (size_t Level = 0; Level < Levels.size(); ++Level)
	{
	TArray<FVector3f> Positions, Normals, TangentsX, TangentsY;
	TArray<FVector2f> UVs, SecondUVs;
	bool bSecond = false;
	TArray<FColor> Colors;
	TArray<FSkinWeightInfo> Weights;
	TArray<uint32> Indices;
	struct FSectionRange { uint32 BaseIndex, Triangles, BaseVertex, Vertices; };
	TArray<FSectionRange> Ranges;
	TArray<int32> Slots;
	FMorphTargetLODModel Moves[2];
	for (const ash::nif::ModelPart& MP : Levels[Level].parts)
	{
		const ash::nif::MeshPart& P = MP.mesh;
		if (P.triangles.empty() || P.positions.empty() || MP.weights.size() != P.positions.size()) continue;
		const bool bNormals = P.normals.size() == P.positions.size();
		const bool bColors = P.colors.size() == P.positions.size();
		const bool bUV = !P.uvSets.empty() && P.uvSets[0].size() == P.positions.size();
		const uint32 BaseVertex = uint32(Positions.Num()), BaseIndex = uint32(Indices.Num());
		for (size_t I = 0; I < P.positions.size(); ++I)
		{
			const auto& V = P.positions[I];
			const FVector3f Pos = AshConvert::Position3f(V[0], V[1], V[2], kActorScale);
			Positions.Add(Pos);
			Box += FVector(Pos);
			Normals.Add(bNormals ? AshConvert::Direction3f(P.normals[I][0], P.normals[I][1], P.normals[I][2]).GetSafeNormal() : FVector3f::UpVector);
			FVector2f UV = bUV ? FVector2f(P.uvSets[0][I][0], P.uvSets[0][I][1]) : FVector2f::ZeroVector;
			if (!FMath::IsFinite(UV.X) || !FMath::IsFinite(UV.Y)) UV = FVector2f::ZeroVector;
			UVs.Add(UV);
			SecondUVs.Add(P.uvSets.size() > 1 && P.uvSets[1].size() == P.positions.size() ? FVector2f(P.uvSets[1][I][0], P.uvSets[1][I][1]) : UV);
			bSecond |= P.material.darkUv || P.material.glowUv;
			Colors.Add(bColors ? FLinearColor(P.colors[I][0], P.colors[I][1], P.colors[I][2], P.colors[I][3]).ToFColor(false) : FColor::White);

			// The four strongest influences, in bytes that sum to 255.
			auto Influences = MP.weights[I];
			std::sort(Influences.begin(), Influences.end(), [](const auto& A, const auto& B) { return A.second > B.second; });
			if (Influences.size() > 4) Influences.resize(4);
			float Sum = 0.f;
			for (const auto& [Bone, W] : Influences) Sum += W;
			FSkinWeightInfo& Info = Weights.AddZeroed_GetRef();
			int32 Left = 255;
			for (size_t K = 1; K < Influences.size(); ++K)
			{
				const int32 Byte = Sum > 0.f ? FMath::Clamp(FMath::RoundToInt(Influences[K].second / Sum * 255.f), 0, Left) : 0;
				Left -= Byte;
				Info.InfluenceBones[K] = FBoneIndexType(Influences[K].first + 1);
				Info.InfluenceWeights[K] = uint16(Byte * 257);
			}
			Info.InfluenceBones[0] = Influences.empty() ? 0 : FBoneIndexType(Influences[0].first + 1);
			Info.InfluenceWeights[0] = uint16(Left * 257);
		}
		for (const auto& T : P.triangles)
		{
			if (T[0] == T[1] || T[1] == T[2] || T[0] == T[2]) continue;
			if (T[0] >= P.positions.size() || T[1] >= P.positions.size() || T[2] >= P.positions.size()) continue;
			Indices.Append({BaseVertex + T[0], BaseVertex + T[1], BaseVertex + T[2]});
		}
		if (uint32(Indices.Num()) == BaseIndex) continue;
		TangentsX.SetNumZeroed(Positions.Num());
		TangentsY.SetNumZeroed(Positions.Num());
		ActorTangents(P, &Positions[BaseVertex], &Normals[BaseVertex], &UVs[BaseVertex], &TangentsX[BaseVertex], &TangentsY[BaseVertex]);
		for (int32 K = 0; K < 2; ++K)
		{
			const ash::nif::MeshPart::Shape& F = K == 0 ? P.talk : P.blink;
			if (F.moves.size() != P.positions.size()) continue;
			const int32 Before = Moves[K].Vertices.Num();
			for (size_t I = 0; I < F.moves.size(); ++I)
			{
				FMorphTargetDelta D;
				D.PositionDelta = AshConvert::Position3f(F.moves[I][0], F.moves[I][1], F.moves[I][2], kActorScale);
				if (F.normals.size() == F.moves.size()) D.TangentZDelta = AshConvert::Direction3f(F.normals[I][0], F.normals[I][1], F.normals[I][2]);
				D.SourceIdx = BaseVertex + uint32(I);
				if (D.PositionDelta.SizeSquared() > 1e-6f || D.TangentZDelta.SizeSquared() > 1e-4f) Moves[K].Vertices.Add(D);
			}
			if (Moves[K].Vertices.Num() > Before) Moves[K].SectionIndices.Add(Ranges.Num());
		}
		if (Level == 0)
			for (const ash::nif::MeshPart::Bend& F : P.bends)
			{
				FMorphTargetLODModel& To = Bends.AddDefaulted_GetRef();
				if (F.moves.size() != P.positions.size()) continue;
				for (size_t I = 0; I < F.moves.size(); ++I)
				{
					FMorphTargetDelta D;
					D.PositionDelta = AshConvert::Position3f(F.moves[I][0], F.moves[I][1], F.moves[I][2], kActorScale);
					D.SourceIdx = BaseVertex + uint32(I);
					if (D.PositionDelta.SizeSquared() > 1e-6f) To.Vertices.Add(D);
				}
				To.SectionIndices.Add(Ranges.Num());
			}
		Ranges.Add({BaseIndex, (uint32(Indices.Num()) - BaseIndex) / 3, BaseVertex, uint32(P.positions.size())});
		UMaterialInterface* Skin = P.packMaterial.empty() ? Material(P.material) : Materials.FindRef(ActorsFromUtf8(P.packMaterial)).Get();
		int32 Slot = Level == 0 ? INDEX_NONE : SkinMaterials.IndexOfByPredicate([Skin](const FSkeletalMaterial& M) { return M.MaterialInterface == Skin; });
		if (Slot == INDEX_NONE)
		{
			Slot = SkinMaterials.Add(FSkeletalMaterial(Skin, FName(*FString::Printf(TEXT("slot%d"), SkinMaterials.Num()))));
			SkinMaterials[Slot].UVChannelData = FMeshUVChannelInfo(1.f);
		}
		Slots.Add(Slot);
	}
	if (Ranges.IsEmpty())
	{
		if (Level == 0) return nullptr;
		break;
	}
	for (int32 K = 0; K < 2; ++K)
	{
		Moves[K].NumVertices = Moves[K].Vertices.Num();
		Moves[K].NumBaseMeshVerts = Positions.Num();
		Shapes[K].Add(MoveTemp(Moves[K]));
	}
	if (Level == 0) for (FMorphTargetLODModel& B : Bends) { B.NumVertices = B.Vertices.Num(); B.NumBaseMeshVerts = Positions.Num(); }

	// A person fills a third of the height at some 6 m, and an eighth at 16 (I).
	constexpr float kSizes[] = {1.f, 0.33f, 0.12f, 0.05f, 0.03f, 0.02f, 0.01f, 0.005f};
	FSkeletalMeshLODInfo& LODInfo = Mesh->AddLODInfo();
	LODInfo.ScreenSize = kSizes[FMath::Min<size_t>(Level, UE_ARRAY_COUNT(kSizes) - 1)];
	LODInfo.LODHysteresis = 0.02f;

	FSkeletalMeshLODRenderData* LOD = new FSkeletalMeshLODRenderData();
	Mesh->GetResourceForRendering()->LODRenderData.Add(LOD);
	const int32 NumVerts = Positions.Num();
	LOD->StaticVertexBuffers.PositionVertexBuffer.Init(NumVerts, true);
	LOD->StaticVertexBuffers.StaticMeshVertexBuffer.Init(NumVerts, bSecond ? 2 : 1, true);
	LOD->StaticVertexBuffers.ColorVertexBuffer.Init(NumVerts, true);
	for (int32 I = 0; I < NumVerts; ++I)
	{
		LOD->StaticVertexBuffers.PositionVertexBuffer.VertexPosition(I) = Positions[I];
		LOD->StaticVertexBuffers.StaticMeshVertexBuffer.SetVertexTangents(I, TangentsX[I], TangentsY[I], Normals[I]);
		LOD->StaticVertexBuffers.StaticMeshVertexBuffer.SetVertexUV(I, 0, UVs[I]);
		if (bSecond) LOD->StaticVertexBuffers.StaticMeshVertexBuffer.SetVertexUV(I, 1, SecondUVs[I]);
		LOD->StaticVertexBuffers.ColorVertexBuffer.VertexColor(I) = Colors[I];
	}
	LOD->SkinWeightVertexBuffer.SetMaxBoneInfluences(4);
	LOD->SkinWeightVertexBuffer.SetNeedsCPUAccess(true);
	LOD->SkinWeightVertexBuffer = Weights;
	LOD->MultiSizeIndexContainer.RebuildIndexBuffer(sizeof(uint32), Indices);

	for (int32 S = 0; S < Ranges.Num(); ++S)
	{
		FSkelMeshRenderSection& Section = *new (LOD->RenderSections) FSkelMeshRenderSection();
		Section.MaterialIndex = uint16(Slots[S]);
		Section.BaseIndex = Ranges[S].BaseIndex;
		Section.NumTriangles = Ranges[S].Triangles;
		Section.BaseVertexIndex = Ranges[S].BaseVertex;
		Section.NumVertices = Ranges[S].Vertices;
		Section.MaxBoneInfluences = 4;
		Section.bCastShadow = true;
		for (int32 B = 0; B < NumBones; ++B) Section.BoneMap.Add(FBoneIndexType(B));
		Section.DuplicatedVerticesBuffer.Init(Section.NumVertices, TMap<int32, TArray<int32>>());
	}
	for (int32 B = 0; B < NumBones; ++B)
	{
		LOD->ActiveBoneIndices.Add(FBoneIndexType(B));
		LOD->RequiredBones.Add(FBoneIndexType(B));
	}
	}  // levels
	Mesh->SetMaterials(SkinMaterials);
	Mesh->SetImportedBounds(FBoxSphereBounds(Box));
	TArray<UMorphTarget*> Faces;
	for (int32 K = 0; K < 2; ++K)
	{
		if (!Shapes[K].ContainsByPredicate([](const FMorphTargetLODModel& M) { return M.Vertices.Num() > 0; })) continue;
		UMorphTarget* T = NewObject<UMorphTarget>(Mesh, K == 0 ? TEXT("talk") : TEXT("blink"), RF_Transient);
		T->BaseSkelMesh = Mesh;
		T->GetMorphLODModels() = MoveTemp(Shapes[K]);
		Faces.Add(T);
	}
	for (int32 K = 0; K < Bends.Num(); ++K)
	{
		UMorphTarget* T = NewObject<UMorphTarget>(Mesh, *FString::Printf(TEXT("bend%d"), K), RF_Transient);
		T->BaseSkelMesh = Mesh;
		T->GetMorphLODModels().Add(MoveTemp(Bends[K]));
		Faces.Add(T);
	}
	if (Faces.Num())
	{
		Mesh->SetMorphTargets(Faces);
		Mesh->InitMorphTargets();
	}
	USkeleton* Skel = NewObject<USkeleton>(this, NAME_None, RF_Transient);
	Skel->MergeAllBonesToBoneTree(Mesh);
	Mesh->SetSkeleton(Skel);
	Mesh->InitResources();
	return Mesh;
}

// ---------------------------------------------------------------------------------------------
// Clips (the importer's ImportClip, sampled into memory)

void UAshAssetSubsystem::SetBiped(const std::string& SkeletonModel)
{
	BipedSkeletons.Add(ActorsFromUtf8(ash::vfs::FileSystem::normalize(SkeletonModel)));
}

bool UAshAssetSubsystem::HasOwnClip(const std::string& SkeletonModel, const std::string& ClipName)
{
	const FSkeletonAnim* Own = LoadAnim(SkeletonModel);
	return Own && Own->Anim.findClip(ClipName);
}

const FSkeletonAnim* UAshAssetSubsystem::LoadAnim(const std::string& SkeletonModel)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !Data->IsOwned()) return nullptr;
	// Animation file: same folder, "x" + skeleton file name, .kf (spec/nif.md §12.1). Parsed once per skeleton.
	const std::string Norm = ash::vfs::FileSystem::normalize(SkeletonModel);
	std::shared_ptr<FSkeletonAnim>& Source = SkeletonAnims.FindOrAdd(ActorsFromUtf8(Norm));
	if (!Source)
	{
		Source = std::make_shared<FSkeletonAnim>();
		const size_t Slash = Norm.find_last_of('/');
		const std::string Dir = Slash == std::string::npos ? "" : Norm.substr(0, Slash + 1);
		std::string File = Slash == std::string::npos ? Norm : Norm.substr(Slash + 1);
		if (const size_t Dot = File.find_last_of('.'); Dot != std::string::npos) File.resize(Dot);
		ash::nif::NifFile Kf, Skel;
		// Someone built like a person may have no clips of their own at all (the profane liches of Tribunal): they move as people do.
		const bool bOwn = ActorsLoadNif(*Data, Dir + "x" + File + ".kf", Kf);
		if ((bOwn || BipedSkeletons.Contains(ActorsFromUtf8(Norm))) && ActorsLoadNif(*Data, Norm, Skel))
		{
			if (bOwn) Source->Anim = ash::nif::extractAnimation(Kf);
			ash::nif::SkinnedModelBuilder B;
			B.setSkeleton(Skel, Norm);
			B.addMeshes(Skel, {}, Norm);
			Source->Rest = B.build();
			for (ash::nif::ModelPart& P : Source->Rest.parts)
				for (ash::nif::MeshPart::Bend& Bend : P.mesh.bends) { Bend.moves.clear(); Source->Bends.push_back(std::move(Bend)); }
			Source->Rest.parts.clear();
		}
	}
	return Source.get();
}

UAshClip* UAshAssetSubsystem::Clip(const std::string& SkeletonModel, const char* ClipName, bool bWhole, const char* Sub, float* OutSpeed, float* OutHitTime)
{
	const FString Key = ActorsFromUtf8(ash::vfs::FileSystem::normalize(SkeletonModel)) + TEXT("/") + ActorsFromUtf8(ClipName) + TEXT("_") + ActorsFromUtf8(Sub ? Sub : "") + (bWhole ? TEXT("_w") : TEXT(""));
	if (const TObjectPtr<UAshClip>* Found = Clips.Find(Key))
	{
		const FVector2f Info = ClipInfo.FindRef(Key);
		if (OutSpeed) *OutSpeed = Info.X;
		if (OutHitTime) *OutHitTime = Info.Y;
		return *Found;
	}
	Clips.Add(Key, nullptr);
	ClipInfo.Add(Key, FVector2f(0.f, -1.f));
	if (OutSpeed) *OutSpeed = 0.f;
	if (OutHitTime) *OutHitTime = -1.f;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !Data->IsOwned()) return nullptr;

	const std::string Norm = ash::vfs::FileSystem::normalize(SkeletonModel);
	const FSkeletonAnim* Source = LoadAnim(Norm);
	if (!Source || Source->Rest.bones.empty()) return nullptr;
	const ash::nif::Animation* Use = &Source->Anim;
	if (BipedSkeletons.Contains(ActorsFromUtf8(Norm)) && !Use->findClip(ClipName))
		if (const FSkeletonAnim* People = LoadAnim("base_anim.nif")) Use = &People->Anim;
	const ash::nif::Animation& Anim = *Use;
	const ash::nif::SkinnedModel& Rest = Source->Rest;

	float T0 = -1.f, T1 = -1.f, THit = -1.f;
	const FString Group = ActorsFromUtf8(ClipName);
	if (Sub && FString(Sub).Contains(TEXT("|")))
	{
		// A stretch between two keys of a group: "<from>|<to>".
		FString From, To;
		ActorsFromUtf8(Sub).Split(TEXT("|"), &From, &To);
		for (const ash::nif::AnimEvent& E : Anim.events)
		{
			if (!ActorsFromUtf8(E.group).Equals(Group, ESearchCase::IgnoreCase)) continue;
			const FString Ev = ActorsFromUtf8(E.event);
			if (T0 < 0.f && Ev.Equals(From, ESearchCase::IgnoreCase)) T0 = E.time;
			else if (T0 >= 0.f && Ev.Equals(To, ESearchCase::IgnoreCase)) { T1 = E.time; break; }
		}
	}
	else if (Sub)
	{
		// Attack inside a weapon group (spec/nif.md §12.1): "<Sub> Start" .. "<Sub> Small Follow Stop".
		const FString S = ActorsFromUtf8(Sub);
		for (const ash::nif::AnimEvent& E : Anim.events)
		{
			if (!ActorsFromUtf8(E.group).Equals(Group, ESearchCase::IgnoreCase)) continue;
			const FString Ev = ActorsFromUtf8(E.event);
			if (T0 < 0.f && Ev.Equals(S + TEXT(" Start"), ESearchCase::IgnoreCase)) T0 = E.time;
			else if (T0 >= 0.f && THit < 0.f && (Ev.Equals(S + TEXT(" Hit"), ESearchCase::IgnoreCase) || Ev.Equals(S + TEXT(" Release"), ESearchCase::IgnoreCase))) THit = E.time;
			else if (T0 >= 0.f && (Ev.Equals(S + TEXT(" Small Follow Stop"), ESearchCase::IgnoreCase) || Ev.Equals(S + TEXT(" Follow Stop"), ESearchCase::IgnoreCase) || Ev.Equals(S + TEXT(" Stop"), ESearchCase::IgnoreCase))) { T1 = E.time; break; }
		}
	}
	else
	{
		const ash::nif::AnimClip* Found = Anim.findClip(ClipName);
		if (!Found) return nullptr;
		ash::nif::clipLoopRange(*Found, T0, T1);
		if (bWhole) { T0 = Found->start; T1 = Found->stop; }
		for (const ash::nif::AnimEvent& E : Anim.events)
			if (E.time >= T0 && E.time <= T1 && ActorsFromUtf8(E.group).Equals(Group, ESearchCase::IgnoreCase) && ActorsFromUtf8(E.event).Equals(TEXT("Hit"), ESearchCase::IgnoreCase)) { THit = E.time; break; }
	}
	if (T0 < 0.f || T1 <= T0) return nullptr;

	// Root motion (spec/nif.md §12.4): removed linearly, so the clip plays in place and code moves the actor.
	std::vector<std::string> Names;
	std::vector<int> Parents;
	for (const auto& Bone : Rest.bones) { Names.push_back(Bone.name); Parents.push_back(Bone.parent); }
	const int RootBone = ash::nif::rootMotionBone(Anim, Names, Parents);
	ash::nif::Vec3 Drift{0, 0, 0}, RootStart{0, 0, 0};
	// Not every one goes at an even pace: a cliff racer's body is as much as metres before or behind the even line, and was thrown to and fro (the owner,
	// 30 December). What strays that far is no sway of the hips; there the way itself is taken out, point by point.
	bool bUneven = false;
	if (RootBone >= 0)
	{
		const ash::nif::AnimTrack& Way = *Anim.findTrack(Names[size_t(RootBone)]);
		Drift = ash::nif::trackDisplacement(Way, T0, T1);
		const ash::nif::Transform& At0 = Rest.bones[size_t(RootBone)].local;
		const ash::nif::Vec3 First = ash::nif::sampleTrack(Way, T0, At0).translation;
		for (int32 I = 1; I < 32 && std::hypot(Drift[0], Drift[1]) > 50.f; ++I)
		{
			const float U = I / 32.f;
			const ash::nif::Vec3 P = ash::nif::sampleTrack(Way, T0 + (T1 - T0) * U, At0).translation;
			bUneven |= std::hypot(P[0] - First[0] - Drift[0] * U, P[1] - First[1] - Drift[1] * U) > 20.f;
		}
		if (bUneven) RootStart = First;
	}
	// A dance goes about, and comes back to where it began: in the file it begins at its edge, half a metre to the front and the side of its middle, and the
	// dancers of Suran stepped over the edge of their platforms (the owner, 1 January 2027). It goes about the place where they stand.
	ash::nif::Vec3 Middle{0, 0, 0};
	if (RootBone >= 0 && bWhole && !bUneven && Use == &Source->Anim && BipedSkeletons.Contains(ActorsFromUtf8(Norm)) && !Use->findClip("Idle"))
	{
		const ash::nif::AnimTrack& Way = *Anim.findTrack(Names[size_t(RootBone)]);
		const ash::nif::Transform& At0 = Rest.bones[size_t(RootBone)].local;
		float Low[2] = {1e9f, 1e9f}, High[2] = {-1e9f, -1e9f};
		for (int32 I = 0; I <= 128; ++I)
		{
			const ash::nif::Vec3 P = ash::nif::sampleTrack(Way, T0 + (T1 - T0) * (I / 128.f), At0).translation;
			for (int K = 0; K < 2; ++K) { Low[K] = FMath::Min(Low[K], P[size_t(K)]); High[K] = FMath::Max(High[K], P[size_t(K)]); }
		}
		for (int K = 0; K < 2; ++K) Middle[size_t(K)] = 0.5f * (Low[K] + High[K]);
	}

	UAshClip* Out = NewObject<UAshClip>(this);
	Out->Length = T1 - T0;
	Out->Begins = T0;
	Out->Frames = FMath::Max(1, FMath::CeilToInt((T1 - T0) * kClipFps));
	Out->Bones = int32(Rest.bones.size()) + 1;
	Out->Keys.Init(FTransform::Identity, (Out->Frames + 1) * Out->Bones);
	for (int32 B = 0; B < int32(Rest.bones.size()); ++B)
	{
		const ash::nif::Transform& RestLocal = Rest.bones[size_t(B)].local;
		const ash::nif::AnimTrack* Track = Anim.findTrack(Rest.bones[size_t(B)].name);
		for (int32 F = 0; F <= Out->Frames; ++F)
		{
			const float T = FMath::Min(T0 + float(F) / kClipFps, T1);
			ash::nif::Transform L = Track ? ash::nif::sampleTrack(*Track, T, RestLocal) : RestLocal;
			if (B == RootBone)
			{
				const float U = (T - T0) / (T1 - T0);
				// Horizontal only: the height change is the animation itself (a death drops the pelvis to the ground).
				for (int K = 0; K < 2; ++K) L.translation[size_t(K)] = bUneven ? RootStart[size_t(K)] : L.translation[size_t(K)] - Drift[size_t(K)] * U - Middle[size_t(K)];
			}
			// What the file switches off is made too small to see, with all that hangs on it: the robe of a bonelord when it dies.
			bool bShown = true;
			for (const auto& K : Rest.bones[size_t(B)].shown) if (K.time <= T + 1e-3f) bShown = K.visible != 0; else break;
			Out->Keys[F * Out->Bones + B + 1] = FTransform(AshConvert::Rotation(L.rotation), AshConvert::Position(L.translation, kActorScale), FVector(bShown ? L.scale : 1e-4f));
		}
	}
	// The shapes of a creature go by the same time line.
	if (Use == &Source->Anim)
	{
		Out->Shapes = int32(Source->Bends.size());
		Out->ShapeKeys.SetNum((Out->Frames + 1) * Out->Shapes);
		for (int32 F = 0; F <= Out->Frames; ++F)
			for (int32 K = 0; K < Out->Shapes; ++K)
			{
				const ash::nif::MeshPart::Bend& Bend = Source->Bends[size_t(K)];
				float T = FMath::Min(T0 + float(F) / kClipFps, T1);
				if (Bend.cycles && Bend.stop > Bend.start) T = Bend.start + FMath::Fmod(T, Bend.stop - Bend.start);
				Out->ShapeKeys[F * Out->Shapes + K] = ash::nif::sampleKeys(Bend.keys, T, 0.f);
			}
	}
	// SoundGen text keys (spec/nif.md §12.1). One exactly at the loop end belongs to the start (I).
	for (const ash::nif::AnimEvent& E : Anim.events)
	{
		const std::optional<ash::nif::SoundGenEvent> SG = ash::nif::parseSoundGenEvent(E);
		if (!SG) continue;
		float T = E.time - T0;
		if (FMath::IsNearlyEqual(E.time, T1, 1e-3f)) T = 0.f;
		else if (E.time < T0 || E.time >= T1) continue;
		Out->Notifies.Add({T, uint8(SG->type), SG->volume, SG->pitch});
	}
	const FVector2f Info(std::sqrt(Drift[0] * Drift[0] + Drift[1] * Drift[1]) / (T1 - T0) * kActorScale, THit >= 0.f ? THit - T0 : -1.f);
	ClipInfo.Add(Key, Info);
	Out->Named = Group;
	Out->Root = RootBone + 1;
	{
		float Begins = -1.f, On = -1.f, InHand = -1.f;
		for (const ash::nif::AnimEvent& E : Anim.events)
		{
			if (!ActorsFromUtf8(E.group).Equals(Group, ESearchCase::IgnoreCase)) continue;
			const FString Ev = ActorsFromUtf8(E.event).ToLower();
			if (Begins < 0.f) Begins = E.time;
			if (Ev == TEXT("equip attach")) InHand = E.time - Begins;
			// A bow gets its arrow from the quiver for each shot. A crossbow has no such mark: it is loaded when it is taken up, and again after a shot.
			if (Ev == TEXT("shoot attach") || Ev == TEXT("shoot follow attach")) On = E.time - Begins;
			if (Ev == TEXT("shoot release")) { Out->Loaded.Add(FVector2f(On >= 0.f ? On : InHand, E.time - Begins)); On = -1.f; }
		}
		if (On >= 0.f) Out->Loaded.Add(FVector2f(On, 1e6f));
		if (Begins >= 0.f) Out->Since = FMath::Max(0.f, T0 - Begins);
	}
	Out->Speed = Info.X;
	Out->bGait = !Sub && (Group.StartsWith(TEXT("Walk")) || Group.StartsWith(TEXT("Run")) || Group.StartsWith(TEXT("Sneak")));
	if (OutSpeed) *OutSpeed = Info.X;
	if (OutHitTime) *OutHitTime = Info.Y;
	Clips.Add(Key, Out);
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Actor assets

const FAshActorAsset& UAshAssetSubsystem::Actor(const ash::esm::BaseObject& Base, const FString& Variant)
{
	const FString Key = ActorsFromUtf8(ash::esm::toLowerAscii(Base.id)) + Variant;
	if (const FAshActorAsset* Found = Actors.Find(Key)) return *Found;
	FAshActorAsset& Out = Actors.Add(Key);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	const ash::esm::WorldDatabase* Db = Records();
	if (!Data || !Data->IsOwned() || !Db) return Out;

	ash::nif::SkinnedModelBuilder Builder;
	if (Base.type == ash::esm::BaseType::Npc)
	{
		Out.Look = std::make_shared<ash::esm::NpcLook>(ash::esm::resolveNpc(*Db, Base));
		Out.Skeleton = Out.Look->skeleton;
		// Race height and weight (I): height along z, weight along x and y.
		Out.Scale = FVector(Out.Look->weight, Out.Look->weight, Out.Look->height);
		Out.Mesh = BuildPerson(*Out.Look, Out.bPacked);
		return Out;
	}
	else
	{
		ash::nif::NifFile Nif;
		if (Base.model.empty() || !ActorsLoadNif(*Data, Base.model, Nif)) return Out;
		Out.Skeleton = Base.model;
		Builder.setSkeleton(Nif, Base.model);
		Builder.addMeshes(Nif, {}, Base.model);
		if (Base.actor) Out.Scale = FVector(Base.actor->scale);
	}
	Out.Mesh = BuildSkinnedMesh({Builder.build()});
	return Out;
}

USkeletalMesh* UAshAssetSubsystem::BuildPerson(const ash::esm::NpcLook& Look, bool& bPacked)
{
	bPacked = false;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	ash::nif::NifFile SkelNif;
	if (!Data || !ActorsLoadNif(*Data, Look.skeleton, SkelNif)) return nullptr;
	std::vector<ash::nif::SkinnedModelBuilder> Builders(1);
	Builders[0].setSkeleton(SkelNif, Look.skeleton);
	for (const ash::esm::ActorPart& Part : Look.parts)
	{
		ash::nif::NifFile PartNif;
		if (!ActorsLoadNif(*Data, Part.model, PartNif)) continue;
		ash::nif::SkinnedModelBuilder::AddOptions O;
		O.attachBone = Part.node;
		O.mirrorX = Part.left;
		O.shapePrefix = std::string("Tri ") + Part.node;
		// An art pack's mesh hangs where the original's did, or bends with the bones the original bends with.
		std::vector<std::vector<ash::nif::MeshPart>> Bound;
		const std::vector<std::vector<ash::nif::MeshPart>>* Own = &PackBodyPart(Part.model);
		if (!Own->empty())
		{
			const std::vector<ash::nif::MeshPart> Original = ash::nif::extractMeshes(PartNif);
			const bool bBends = std::any_of(Original.begin(), Original.end(), [](const ash::nif::MeshPart& M) { return M.skinned && !M.hidden; });
			std::string Why;
			for (const auto& Level : *Own) for (const ash::nif::MeshPart& M : Level) if (Why.empty() && !M.skinned && bBends) Why = "the original bends with the body, and this has no bones";
			const bool bBinds = std::any_of(Own->begin(), Own->end(), [](const auto& Level) { return std::any_of(Level.begin(), Level.end(), [](const ash::nif::MeshPart& M) { return M.skinned; }); });
			if (bBinds && Why.empty())
			{
				ash::nif::SkinnedModel Bones = ash::nif::SkinnedModelBuilder(Builders[0]).build();
				Bound = *Own;
				for (auto& Level : Bound)
					for (ash::nif::MeshPart& M : Level)
					{
						if (Why.empty() && M.skinned) ash::nif::bindLike(M, Original, Why);
						for (const std::string& Bone : M.skin.boneNames) if (Why.empty() && Bones.findBone(Bone) < 0) Why = "the skeleton has no bone '" + Bone + "'";
					}
				Own = &Bound;
			}
			// One file can hold several slots (both hands and the chest): one the pack leaves out stays the original's.
			const auto Has = [&O](const std::vector<ash::nif::MeshPart>& Parts)
			{
				return std::any_of(Parts.begin(), Parts.end(), [&O](const ash::nif::MeshPart& M) { return M.skinned && ash::esm::toLowerAscii(M.name).rfind(ash::esm::toLowerAscii(O.shapePrefix), 0) == 0; });
			};
			if (Why.empty() && Has(Original) && !Own->empty() && !Has((*Own)[0])) Own = nullptr;
			if (!Why.empty())
			{
				UE_LOG(LogAshActors, Warning, TEXT("Pack body part for %s: %s; the original is used"), *ActorsFromUtf8(Part.model), *ActorsFromUtf8(Why));
				Own = nullptr;
			}
		}
		const bool bOwn = Own && !Own->empty();
		bPacked = bPacked || bOwn;
		while (bOwn && Builders.size() < Own->size()) Builders.push_back(ash::nif::SkinnedModelBuilder(Builders.back()));
		for (size_t L = 0; L < Builders.size(); ++L)
			if (bOwn) Builders[L].addParts((*Own)[FMath::Min(L, Own->size() - 1)], O, Part.model);
			else Builders[L].addMeshes(PartNif, O, Part.model);
	}
	std::vector<ash::nif::SkinnedModel> Levels;
	for (const ash::nif::SkinnedModelBuilder& B : Builders) Levels.push_back(B.build());
	return BuildSkinnedMesh(Levels);
}

void UAshAssetSubsystem::DressAgain()
{
	const double T0 = FPlatformTime::Seconds();
	TMap<USkinnedAsset*, USkeletalMesh*> New;
	for (auto& [Key, A] : Actors)
	{
		if (!A.Look || !A.Mesh) continue;
		bool bNow = false;
		for (const ash::esm::ActorPart& P : A.Look->parts) bNow = bNow || !PackBodyPart(P.model).empty();
		if (!bNow && !A.bPacked) continue;
		USkeletalMesh* Mesh = BuildPerson(*A.Look, A.bPacked);
		if (!Mesh) continue;
		New.Add(A.Mesh, Mesh);
		A.Mesh = Mesh;
	}
	if (New.IsEmpty()) return;
	int32 Seen = 0;
	for (TObjectIterator<UAshPoseComponent> It; It; ++It)
	{
		USkeletalMesh** Mesh = It->IsTemplate() ? nullptr : New.Find(It->GetSkinnedAsset());
		if (!Mesh) continue;
		const float At = It->GetTime();
		It->SetSkinnedAssetAndUpdate(*Mesh);
		It->Seek(At);
		++Seen;
	}
	UE_LOG(LogAshActors, Display, TEXT("Art packs: %d kinds of people put together again, %d in sight, in %.2f s"), New.Num(), Seen, FPlatformTime::Seconds() - T0);
}

const FAshActorAsset& UAshAssetSubsystem::FirstPersonArms(const ash::esm::BaseObject& Who, const FString& Key)
{
	const FString Name = TEXT("1st:") + Key.ToLower();
	if (const FAshActorAsset* Found = Actors.Find(Name)) return *Found;
	FAshActorAsset& Out = Actors.Add(Name);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	const ash::esm::WorldDatabase* Db = Records();
	if (!Data || !Data->IsOwned() || !Db) return Out;
	if (Who.type == ash::esm::BaseType::Creature)
	{
		// The werewolf: one model of claws on bones and movements of its own (Bloodmoon).
		ash::nif::NifFile Bones, Claws;
		if (!ActorsLoadNif(*Data, "wolf\\skin.1st.nif", Bones) || !ActorsLoadNif(*Data, "a\\a_wolf_1st.nif", Claws)) return Out;
		ash::nif::SkinnedModelBuilder Builder;
		Builder.setSkeleton(Bones, "wolf\\skin.1st.nif");
		Builder.addMeshes(Claws, {}, "a\\a_wolf_1st.nif");
		Out.Skeleton = "wolf\\skin.1st.nif";
		Out.Mesh = BuildSkinnedMesh({Builder.build()});
		return Out;
	}
	Out.Look = std::make_shared<ash::esm::NpcLook>(ash::esm::resolveFirstPerson(*Db, Who));
	if (Out.Look->parts.empty()) return Out;
	Out.Skeleton = Out.Look->skeleton;
	Out.Mesh = BuildPerson(*Out.Look, Out.bPacked);
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Spawning

// What an actor was doing: the last order a script gave them, else their record's own package.
static void AshResumeOrder(UWorld* World, AActor* A, const ash::esm::BaseObject& Who, const FString& Key)
{
	UAshWanderComponent* W = A->FindComponentByClass<UAshWanderComponent>();
	const UGameInstance* GI = World->GetGameInstance();
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!W) return;
	FString Order;
	if (const FString* Kept = State ? State->Orders.Find(Key) : nullptr)
		Order = *Kept;
	else if (W->Round.Num() > 1) return;  // they walk their round
	else if (Who.actor && Who.actor->package)
	{
		const auto& P = *Who.actor;
		const FString To = FString::Printf(TEXT("%f %f %f"), P.packageTo[0] * kActorScale, -P.packageTo[1] * kActorScale, P.packageTo[2] * kActorScale);
		const FString Whom = ActorsFromUtf8(P.packageWho);
		if (P.package == 'T') Order = TEXT("T ") + To;
		else if (P.package == 'F') Order = FString::Printf(TEXT("F %d %s %s"), int32(P.packageHours), *To, *Whom);
		else Order = TEXT("E ") + To + TEXT(" ") + Whom;
	}
	FString EndCell;  // "F ... player@Pelagiad, Halfway Tavern"
	if (FString Rest; Order.Split(TEXT("@"), &Rest, &EndCell)) Order = Rest;
	TArray<FString> Parts;
	Order.ParseIntoArrayWS(Parts);
	if (Parts.Num() < 2) return;
	auto At = [&Parts](int32 I) { return Parts.IsValidIndex(I) ? FCString::Atof(*Parts[I]) : 0.f; };
	auto Named = [&](int32 From) -> AActor* {
		const FString Id = Parts.IsValidIndex(From) ? FString::Join(TArray<FString>(Parts.GetData() + From, Parts.Num() - From), TEXT(" ")).ToLower() : FString();
		if (Id.IsEmpty() || Id == TEXT("player")) return UGameplayStatics::GetPlayerPawn(World, 0);
		UAshReferenceSubsystem* Refs = UAshReferenceSubsystem::Get(World);
		const TArray<UAshReferenceComponent*> Found = Refs ? Refs->Find(FName(*Id)) : TArray<UAshReferenceComponent*>();
		return Found.Num() ? Found[0]->GetOwner() : nullptr;
	};
	if (Parts[0] == TEXT("W")) W->AiWander(At(1), At(2));
	else if (Parts[0] == TEXT("T")) W->AiTravel(FVector(At(1), At(2), At(3)));
	else if (Parts[0] == TEXT("F"))
	{
		AActor* Whom = Named(5);
		W->AiFollow(Whom, At(1) * 120.f, FVector(At(2), At(3), At(4)), EndCell);
		// A cell's people appear one by one: the one followed may come after the follower.
		if (!Whom && Parts.Num() > 5) W->Leader = FName(*FString::Join(TArray<FString>(Parts.GetData() + 5, Parts.Num() - 5), TEXT(" ")).ToLower());
	}
	else if (Parts[0] == TEXT("E")) W->AiEscort(Named(4), FVector(At(1), At(2), At(3)));
}

TArray<FString> AshOutfit(UAshReferenceComponent& Who)
{
	TArray<FString> Out;
	UGameInstance* GI = Who.GetWorld() ? Who.GetWorld()->GetGameInstance() : nullptr;
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(&Who);
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	const ash::esm::BaseObject* Me = D ? D->findBase(TCHAR_TO_UTF8(*Who.BaseId.ToString())) : nullptr;
	if (!Inv || !Me || !Me->actor) return Out;
	const auto Race = D->races().find(ash::esm::toLowerAscii(Me->actor->race));
	const bool bBeast = Race != D->races().end() && (Race->second.flags & 0x2);
	const UAshReferenceState* State = UAshReferenceState::Get(&Who);
	struct FBest { float Good = -1.f; FString Id; };
	TMap<int32, FBest> Places;
	for (const ash::items::ItemStack& S : Inv->InventoryOf(&Who).stacks())
	{
		const ash::esm::BaseObject* B = D->findItem(S.id);
		if (!B || !B->wearable || S.count <= 0) continue;
		const ash::esm::WearableData& W = *B->wearable;
		if (!W.armor && (W.type == 8 || W.type == 9)) continue;  // rings and amulets do not show
		if (bBeast && (W.armor ? W.type == 5 : W.type == 1)) continue;
		if (bBeast && W.armor && W.type == 0 && std::any_of(W.parts.begin(), W.parts.end(), [](const ash::esm::WearablePart& P) { return P.slot == 0; })) continue;
		const FString Id = ActorsFromUtf8(S.id);
		const float Whole = AshWear::Condition(GI, Id);
		if (W.armor && Whole <= 0.f) continue;
		// A bracer takes the place of the gauntlet of that hand.
		const int32 Place = (W.armor ? 100 : 0) + (W.armor && W.type >= 9 ? W.type - 3 : W.type);
		float Good = W.armor ? float(W.armorRating) * (0.5f + 0.5f * Whole) : float(B->item ? B->item->value : 0);
		if (State && State->Flags.Contains(FString::Printf(TEXT("told|%s|%s"), *Who.Key(), *ActorsFromUtf8(std::string(ash::items::kindOf(S.id)))))) Good = 1e6f + Good;  // a script told them to
		FBest& Best = Places.FindOrAdd(Place);
		if (Good > Best.Good) Best = {Good, Id};
	}
	Places.KeySort(TLess<int32>());
	for (const auto& [Place, Best] : Places) Out.Add(Best.Id);
	return Out;
}

void AshDress(AActor* A)
{

	const UAshReferenceComponent* RC = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UAshPoseComponent* Mesh = A ? A->FindComponentByClass<UAshPoseComponent>() : nullptr;
	UAshAssetSubsystem* Assets = A ? UAshAssetSubsystem::Get(A->GetWorld()) : nullptr;
	const ash::esm::WorldDatabase* Db = Assets ? Assets->Records() : nullptr;
	if (!RC || !Mesh || !Db || AshWerewolf::IsKey(A->GetWorld()->GetGameInstance(), RC->Key())) return;
	const ash::esm::BaseObject* Who = Db->findBase(TCHAR_TO_UTF8(*RC->BaseId.ToString()));
	if (!Who || Who->type != ash::esm::BaseType::Npc || !Who->actor) return;
	// The body of the record, in what they put on.
	ash::esm::BaseObject Dressed = *Who;
	FString Gone = TEXT("#");
	auto& Items = Dressed.actor->inventory;
	Items.clear();
	for (const FString& Id : AshOutfit(*const_cast<UAshReferenceComponent*>(RC)))
	{
		Items.emplace_back(1, std::string(ash::items::kindOf(std::string(TCHAR_TO_UTF8(*Id)))));
		Gone += TEXT("|") + ActorsFromUtf8(Items.back().second);
	}
	if (AshStreet::HasTorch(A))
	{
		const auto Shield = [Db](const std::string& Id)
		{
			const ash::esm::BaseObject* B = Db->findBase(Id);
			for (int32 Deep = 0; B && B->leveled && !B->leveled->entries.empty() && Deep < 8; ++Deep) B = Db->findBase(B->leveled->entries[0].id);
			return B && B->wearable && B->wearable->armor && B->wearable->type == 8;
		};
		const size_t Before = Items.size();
		Items.erase(std::remove_if(Items.begin(), Items.end(), [&](const std::pair<int32_t, std::string>& Entry) { return Shield(Entry.second); }), Items.end());
		if (Items.size() != Before) Gone += TEXT("|the shield");
	}
	const FAshActorAsset& Asset = Assets->Actor(Dressed, Gone);
	if (!Asset.Mesh || Mesh->GetSkinnedAsset() == Asset.Mesh) return;
	const float At = Mesh->GetTime();
	Mesh->SetSkinnedAssetAndUpdate(Asset.Mesh);
	Mesh->Stand();
	Mesh->Seek(At);
	UE_LOG(LogAshActors, Display, TEXT("%s wears %s"), *RC->BaseId.ToString(), *Gone.RightChop(2));
}

AActor* AshSpawnActor(UWorld* World, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const ash::esm::Cell& CH,
	const FString& CellName)
{
	using ash::esm::BaseType;
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	const ash::esm::WorldDatabase* Db = Assets ? Assets->Records() : nullptr;
	if (!Db) return nullptr;
	const ash::esm::BaseObject* Who = Base.type == BaseType::LeveledCreature ? ash::esm::resolveLeveledCreature(*Db, Base) : &Base;
	if (!Who || (Who->type != BaseType::Npc && Who->type != BaseType::Creature)) return nullptr;
	// A werewolf wears the beast's body; everything else about them stays their own.
	const ash::esm::BaseObject* Look = Who;
	if (AshWerewolf::IsKey(World->GetGameInstance(), FString::Printf(TEXT("%s#%d#%s"), *CellName, int32(Ref.refNum), *ActorsFromUtf8(ash::esm::toLowerAscii(Ref.baseId)))))
		if (const ash::esm::BaseObject* Beast = Db->findBase("bm_werewolf_default")) Look = Beast;
	const FAshActorAsset& Asset = Assets->Actor(*Look);
	if (!Asset.Mesh) return nullptr;
	const FString Skel = ActorsFromUtf8(Asset.Skeleton);
	const std::string& S = Asset.Skeleton;
	if (Look->type == BaseType::Creature && Look->actor && (Look->actor->flags & 0x1)) Assets->SetBiped(S);
	if (Look->type == BaseType::Npc && !Look->model.empty()) Assets->SetBiped(S);  // a person with a skeleton of their own: the dancers in Suran have one movement in theirs

	FActorSpawnParameters Params;
	Params.bNoFail = true;
	AActor* A = World->SpawnActor<AActor>(Params);
	UAshPoseComponent* Mesh = NewObject<UAshPoseComponent>(A, TEXT("Body"));
	A->SetRootComponent(Mesh);
	Mesh->bPerson = Look->type == BaseType::Npc;
	Mesh->SetSkinnedAssetAndUpdate(Asset.Mesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	A->AddInstanceComponent(Mesh);
	Mesh->RegisterComponent();
	const FVector Scale = Asset.Scale * Ref.scale;
	A->SetActorTransform(FTransform(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)), AshConvert::Position(Ref.pos, kActorScale), Scale));

	// Rest on whatever is under the stored position: up to 100 units above it, 1000 below. Swimming (0x10) and flying
	// (0x20) creatures keep their stored height (spec/esm.md §4.2).
	// What flies, and what only swims. Goblins and pack rats swim and walk (0x50): they are at home on the ground.
	const bool bAirOrWater = Who->type == BaseType::Creature && Who->actor && ((Who->actor->flags & 0x20) || (Who->actor->flags & 0x70) == 0x10);
	if (!bAirOrWater && Look->type == BaseType::Creature)
	{
		const FVector Size = Asset.Mesh->GetImportedBounds().GetBox().GetSize();
		Mesh->bLeans = Size.Y > Size.Z * 0.95;  // who goes upright stays so
	}
	if (!bAirOrWater)
	{
		const FVector At = A->GetActorLocation();
		FHitResult Hit;
		FCollisionQueryParams Query(NAME_None, false, A);
		if (World->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 100.f * kActorScale), At - FVector(0, 0, 1000.f * kActorScale), ECC_Visibility, Query))
		{
			const float MinZ = Mesh->Stand(Cast<UAshClip>(Assets->Clip(S, "Idle"))) * float(Scale.Z);
			A->SetActorLocation(FVector(At.X, At.Y, Hit.Location.Z - MinZ));
		}
	}

	if (!bAirOrWater) AshFree::Free(A, 30.f, FMath::Clamp(float(Asset.Mesh->GetImportedBounds().GetBox().GetSize().Z * Scale.Z), 60.f, 180.f), false);

	// A component begins play as soon as it is registered here, and wander and combat read the reference and sounds
	// when they do: those two go on first.
	UAshReferenceComponent* RC = NewObject<UAshReferenceComponent>(A, TEXT("Reference"));
	RC->BaseId = FName(*ActorsFromUtf8(ash::esm::toLowerAscii(Ref.baseId)));
	if (!Base.script.empty()) RC->Script = FName(*ActorsFromUtf8(ash::esm::toLowerAscii(Base.script)));
	RC->Cell = CellName;
	RC->RefNum = int32(Ref.refNum);
	RC->bPersistent = Ref.persistent;
	AshStray::Return(*A, *RC);  // before anything looks at where they stand
	A->AddInstanceComponent(RC);
	RC->RegisterComponent();

	// Footsteps and creature sounds (spec/esm.md §4.9, §4.11).
	TArray<TObjectPtr<USoundBase>> Sounds;
	Sounds.SetNum(int32(EAshSoundGen::Count));
	auto Sound = [&](const std::string& Id) -> USoundBase* {
		const ash::esm::SoundData* SD = Db->findSound(Id);
		return SD ? AshSoundAsset(A, ActorsFromUtf8(SD->file)) : nullptr;
	};
	if (Look->type == BaseType::Npc)
	{
		const ash::esm::FootstepClass FC = ash::esm::npcFootstepClass(*Db, *Who);
		Sounds[int32(EAshSoundGen::LeftFoot)] = Sound(ash::esm::footstepSound(FC, true));
		Sounds[int32(EAshSoundGen::RightFoot)] = Sound(ash::esm::footstepSound(FC, false));
		Sounds[int32(EAshSoundGen::SwimLeft)] = Sound("FootWaterLeft");
		Sounds[int32(EAshSoundGen::SwimRight)] = Sound("FootWaterRight");
	}
	else
	{
		const bool bFlies = Who->actor && (Who->actor->flags & 0x20);
		for (int32 I = 0; I < int32(EAshSoundGen::Count); ++I)
		{
			if (bFlies && (I == int32(EAshSoundGen::LeftFoot) || I == int32(EAshSoundGen::RightFoot))) continue;
			if (const ash::esm::SoundData* SD = Db->findCreatureSound(*Look, ash::esm::SoundGenType(I))) Sounds[I] = AshSoundAsset(A, ActorsFromUtf8(SD->file));
		}
	}
	UAshSoundGenComponent* G = NewObject<UAshSoundGenComponent>(A, TEXT("SoundGen"));
	G->Sounds = Sounds;
	A->AddInstanceComponent(G);
	G->RegisterComponent();

	UObject* Idle = Assets->Clip(S, "Idle");
	// Whose own file has no plain standing but another idle: that is how they stand. The dancers dance, and had stood with arms stretched out (the owner, 1 January 2027).
	bool bOwnWay = false;
	if (Look->type == BaseType::Npc && !Look->model.empty() && !Assets->HasOwnClip(S, "Idle"))
		for (int32 I = 2; I <= 9; ++I)
			if (const std::string Own = "Idle" + std::to_string(I); Assets->HasOwnClip(S, Own)) { if (UAshClip* Theirs = Assets->Clip(S, Own.c_str(), true)) { Idle = Theirs; bOwnWay = true; } break; }
	float WalkSpeed = 0.f;
	UObject* Walk = Assets->Clip(S, "WalkForward", false, nullptr, &WalkSpeed);
	Mesh->Play(Cast<UAshClip>(Idle), true);
	if (bOwnWay) Mesh->ByClock = Cast<UAshClip>(Idle);
	// Loop the idle from a random point so neighbours do not move in step. Dancers do: all by the same clock.
	Mesh->Seek(bOwnWay ? float(FMath::Fmod(World->GetTimeSeconds(), double(FMath::Max(0.1f, AshAnim::Length(Idle))))) : FMath::FRandRange(0.f, AshAnim::Length(Idle)));

	if (Idle && !bAirOrWater)
	{
		UAshWanderComponent* W = NewObject<UAshWanderComponent>(A, TEXT("Wander"));
		W->Idle = Idle;
		W->bInStep = bOwnWay;
		W->Walk = Walk;
		W->WalkSpeed = WalkSpeed;
		W->Run = Assets->Clip(S, "RunForward", false, nullptr, &W->RunSpeed);
		W->Sneak = Assets->Clip(S, "SneakForward", false, nullptr, &W->SneakSpeed);
		W->TurnLeft = Assets->Clip(S, "TurnLeft");
		W->TurnRight = Assets->Clip(S, "TurnRight");
		for (int32 I = 0; I < 8; ++I)
		{
			UAshClip* Way = Assets->Clip(S, TCHAR_TO_UTF8(*FString::Printf(TEXT("Idle%d"), I + 2)), true);
			// Women have two of their own in the data, of the ninety-seven.
			if (Look->type == BaseType::Npc && Look->actor && (Look->actor->flags & ash::esm::kNpcFemale) && S == "base_anim.nif")
				if (UAshClip* Hers = Assets->Clip("base_anim_female.nif", TCHAR_TO_UTF8(*FString::Printf(TEXT("Idle%d"), I + 2)), true); Hers && Way && Hers->Bones == Way->Bones) Way = Hers;
			W->IdleVariants.Add(Way);
			W->IdleChances.Add(!bOwnWay && Who->actor && Who->actor->wanders ? Who->actor->idleChances[I] : 0);
		}
		W->WanderDistance = Who->actor && Who->actor->wanders ? float(Who->actor->wanderDistance) * kActorScale : 0.f;
		// Water: exteriors at height 0; interiors with the water flag (0x2) at their stored height (spec/esm.md).
		if (!CH.isInterior() || ((CH.flags & 0x2) && CH.waterHeight))
		{
			W->bHasWaterLevel = true;
			W->WaterLevel = (CH.isInterior() ? *CH.waterHeight : 0.f) * kActorScale;
		}
		if (Who->actor && Who->actor->round.size() > 1)
		{
			for (const auto& To : Who->actor->round) W->Round.Add(FVector(To[0] * kActorScale, -To[1] * kActorScale, To[2] * kActorScale));
			W->bRests = Who->actor->wanders;
		}
		A->AddInstanceComponent(W);
		W->RegisterComponent();
		AshResumeOrder(World, A, *Who, RC->Key());
	}
	if (Idle)
	{
		UAshCombatComponent* C = NewObject<UAshCombatComponent>(A, TEXT("Combat"));
		C->Peaceful = Idle;
		const uint32 CreaFlags = Who->type == BaseType::Creature && Who->actor ? Who->actor->flags : 0;
		C->bFlies = (CreaFlags & 0x20) != 0;
		C->bSwims = (CreaFlags & 0x70) == 0x10 && (!CH.isInterior() || ((CH.flags & 0x2) && CH.waterHeight));
		C->bHasWater = !CH.isInterior() || ((CH.flags & 0x2) && CH.waterHeight);
		if (C->bHasWater) C->WaterLevel = (CH.isInterior() ? *CH.waterHeight : 0.f) * kActorScale;
		C->bCanSwim = Who->type != BaseType::Creature || (CreaFlags & 0x10);
		if (C->bCanSwim && C->bHasWater)
		{
			C->SwimMove = Assets->Clip(S, "SwimRunForward", true);
			if (!C->SwimMove) C->SwimMove = Assets->Clip(S, "SwimWalkForward", true);
			C->SwimIdle = Assets->Clip(S, "IdleSwim", true);
		}
		const FBox Body = Asset.Mesh->GetImportedBounds().GetBox();
		C->BodyMid = float(Body.GetCenter().Z * Scale.Z);
		C->BodyTop = float(Body.Max.Z * Scale.Z);
		if (C->bSwims) C->Run = Assets->Clip(S, "SwimRunForward", false, nullptr, &C->RunSpeed);
		if (!C->Run) C->Run = Assets->Clip(S, "RunForward", false, nullptr, &C->RunSpeed);
		if (!C->Run && (C->bFlies || C->bSwims)) C->Run = Assets->Clip(S, "WalkForward", false, nullptr, &C->RunSpeed);
		C->Hit = Assets->Clip(S, "Hit1", true);
		C->Death = Assets->Clip(S, "Death1", true);
		C->Knockdown = Assets->Clip(S, "Knockdown", true);
		C->KnockOut = Assets->Clip(S, "KnockOut");
		for (int32 I = 1; I <= 5; ++I)
		{
			if (UObject* H = Assets->Clip(S, TCHAR_TO_UTF8(*FString::Printf(TEXT("Hit%d"), I)), true)) C->Hits.Add(H);
			if (UObject* Dies = Assets->Clip(S, TCHAR_TO_UTF8(*FString::Printf(TEXT("Death%d"), I)), true)) C->Deaths.Add(Dies);
		}
		static const char* const Subs[3] = {"Chop", "Slash", "Thrust"};
		for (int32 I = 0; I < 3; ++I)
		{
			float Hit = -1.f;
			UObject* Attack = Assets->Clip(S, TCHAR_TO_UTF8(*FString::Printf(TEXT("Attack%d"), I + 1)), true, nullptr, nullptr, &Hit);
			if (!Attack) Attack = Assets->Clip(S, "WeaponOneHand", true, Subs[I], nullptr, &Hit);
			C->Attacks.Add(Attack);
			C->AttackHitTimes.Add(Hit);
			C->HandToHand.Add(Assets->Clip(S, "HandToHand", true, Subs[I], nullptr, &Hit));
			C->HandToHandHitTimes.Add(Hit);
			C->TwoHand.Add(Assets->Clip(S, "WeaponTwoHand", true, Subs[I], nullptr, &Hit));
			C->TwoHandHitTimes.Add(Hit);
		}
		for (const char* Group : {"BowAndArrow", "Crossbow", "ThrowWeapon"})
		{
			float Release = -1.f;
			C->ShootClips.Add(Assets->Clip(S, Group, false, "Shoot", nullptr, &Release));
			C->ShootTimes.Add(Release);
		}
		C->CastClip = Assets->Clip(S, "SpellCast", true, "Target Start|Target Stop");
		C->IdleOneHand = Assets->Clip(S, "Idle1h");
		C->TorchClip = Cast<UAshClip>(Assets->Clip(S, "Torch"));
		if (Look->type == BaseType::Npc)
			for (const char* Held : {"hh", "1h", "2c", "2w"})
			{
				C->ArmedRuns.Add(Assets->Clip(S, (std::string("RunForward") + Held).c_str()));
				C->ArmedIdles.Add(Assets->Clip(S, (std::string("Idle") + Held).c_str()));
			}
		if (Look->type == BaseType::Npc)
		{
			for (const char* Group : {"HandToHand", "WeaponOneHand", "WeaponTwoHand", "WeaponTwoWide"})
			{
				C->Draws.Add(Assets->Clip(S, Group, true, "Equip Start|Equip Stop"));
				C->Sheathes.Add(Assets->Clip(S, Group, true, "Unequip Start|Unequip Stop"));
			}
			for (const char* Way : {"Jump", "Jumphh", "Jump1h", "Jump2c", "Jump2w"}) C->Jumps.Add(Assets->Clip(S, Way, true));
		}
		C->IdleHandToHand = Assets->Clip(S, "Idlehh");
		C->IdleTwoHand = Assets->Clip(S, "Idle2c");
		C->bCreature = Who->type == BaseType::Creature;
		C->bArms = (CreaFlags & 0x04) != 0 && Asset.Mesh->GetRefSkeleton().FindBoneIndex(TEXT("Weapon Bone")) != INDEX_NONE;
		if (Look->type == BaseType::Npc)
			for (const char* Held : {"hh", "1h", "2c", "2w"})
				for (const char* Way : {"WalkBack", "WalkLeft", "WalkRight"}) C->Sidles.Add(Assets->Clip(S, (std::string(Way) + Held).c_str()));
		A->AddInstanceComponent(C);
		C->RegisterComponent();
		if ((C->bFlies || C->bSwims) && Who->actor && Who->actor->wanders && Who->actor->wanderDistance > 0)
		{
			UAshDriftComponent* Fr = NewObject<UAshDriftComponent>(A, TEXT("Drift"));
			float Pace = 0.f;
			Fr->Idle = Idle;
			Fr->Move = C->bSwims ? Assets->Clip(S, "SwimWalkForward", true, nullptr, &Pace) : nullptr;
			if (!Fr->Move) { Pace = WalkSpeed; Fr->Move = Walk; }
			Fr->Speed = FMath::Clamp(Pace * float(Scale.Z), 60.f, 260.f);
			Fr->Round = FMath::Min(float(Who->actor->wanderDistance) * kActorScale, 3000.f);
			A->AddInstanceComponent(Fr);
			Fr->RegisterComponent();
		}
	}

	// Blocks the player (docs/importer.md "Player"), sized from the mesh bounds; ignores sight and camera traces.
	const FBox B = Asset.Mesh->GetImportedBounds().GetBox();
	const FVector Ext = B.GetExtent();
	UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(A, TEXT("Collision"));
	const float Radius = FMath::Clamp(float(FMath::Min(Ext.X, Ext.Y)) * 0.8f, 28.f, 250.f);
	Capsule->InitCapsuleSize(Radius, FMath::Max(Radius, float(Ext.Z)));
	Capsule->SetupAttachment(Mesh);
	Capsule->SetRelativeLocation(B.GetCenter());
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Capsule->SetCollisionObjectType(ECC_Pawn);
	Capsule->SetCollisionResponseToAllChannels(ECR_Block);
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetCanEverAffectNavigation(false);
	A->AddInstanceComponent(Capsule);
	Capsule->RegisterComponent();

	AshDress(A);  // in the best they have
	if (AshRide::IsMine(RC)) AshRide::SetMine(RC);  // saddled, and waiting
	return A;
}
