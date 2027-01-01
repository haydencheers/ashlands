#include "AshPoseLayers.h"
#include "ReferenceSkeleton.h"

void FAshPoseLayers::Find(const FReferenceSkeleton& Skeleton)
{
	*this = FAshPoseLayers();
	const int32 N = Skeleton.GetNum();
	Parents.SetNum(N);
	Lower.Init(true, N);
	for (int32 I = 0; I < N; ++I) Parents[I] = Skeleton.GetParentIndex(I);
	const auto Bone = [&Skeleton](const TCHAR* Name) { return Skeleton.FindBoneIndex(FName(Name)); };
	Pelvis = Bone(TEXT("Bip01 Pelvis"));
	Spine = Bone(TEXT("Bip01 Spine"));
	Neck = Bone(TEXT("Bip01 Neck"));
	Head = Bone(TEXT("Bip01 Head"));
	Side[0] = {Bone(TEXT("Bip01 L Thigh")), Bone(TEXT("Bip01 L Calf")), Bone(TEXT("Bip01 L Foot"))};
	Side[1] = {Bone(TEXT("Bip01 R Thigh")), Bone(TEXT("Bip01 R Calf")), Bone(TEXT("Bip01 R Foot"))};
	Arms[0] = {Bone(TEXT("Bip01 L UpperArm")), Bone(TEXT("Bip01 L Forearm")), Bone(TEXT("Bip01 L Hand"))};
	Arms[1] = {Bone(TEXT("Bip01 R UpperArm")), Bone(TEXT("Bip01 R Forearm")), Bone(TEXT("Bip01 R Hand"))};
	// Parents come before their children.
	for (int32 I = 0; I < N; ++I) Lower[I] = I != Spine && (Parents[I] == INDEX_NONE || Lower[Parents[I]]);
	const int32 Shoulder = Bone(TEXT("Bip01 L Clavicle"));
	LeftArm.Init(false, N);
	for (int32 I = 0; I < N; ++I) LeftArm[I] = Shoulder > 0 && (I == Shoulder || (Parents[I] != INDEX_NONE && LeftArm[Parents[I]]));
	for (FSide& S : Side)
		if (S.Thigh <= 0 || S.Calf <= 0 || Parents.IsValidIndex(S.Foot) == false || Parents[S.Foot] != S.Calf || Parents[S.Calf] != S.Thigh) S = FSide();
	if (HasFeet())
	{
		const TArray<FTransform>& Rest = Skeleton.GetRefBonePose();
		for (int32 I = 0; I < 2; ++I) FootAt[I] = InBody(Rest, Side[I].Foot).GetRotation();
		FootRest = float(0.5 * (InBody(Rest, Side[0].Foot).GetLocation().Z + InBody(Rest, Side[1].Foot).GetLocation().Z));
		Standing = float(InBody(Rest, Pelvis).GetLocation().Z) - FootRest;
	}
}

FTransform FAshPoseLayers::InBody(const TArray<FTransform>& Pose, int32 Bone) const
{
	FTransform T = Pose[Bone];
	for (int32 I = Parents[Bone]; I != INDEX_NONE; I = Parents[I]) T = T * Pose[I];
	return T;
}

void FAshPoseLayers::Turn(TArray<FTransform>& Pose, int32 Bone, const FQuat& By) const
{
	const FQuat Parent = InBody(Pose, Parents[Bone]).GetRotation();
	Pose[Bone].SetRotation((Parent.Inverse() * By * Parent * Pose[Bone].GetRotation()).GetNormalized());
}

float FAshPoseLayers::Upright(const TArray<FTransform>& Pose) const
{
	if (!HasFeet() || Standing <= 1.f) return 0.f;
	const double Low = FMath::Min(InBody(Pose, Side[0].Foot).GetLocation().Z, InBody(Pose, Side[1].Foot).GetLocation().Z);
	return FMath::Clamp((float(InBody(Pose, Pelvis).GetLocation().Z - Low) / Standing - 0.65f) / 0.15f, 0.f, 1.f);
}

void FAshPoseLayers::Arm(TArray<FTransform>& Pose, const TArray<FTransform>& Held, float Weight, const FVector& Shift) const
{
	if (Weight <= 0.f || Held.Num() != Pose.Num() || Pose.Num() != LeftArm.Num()) return;
	for (int32 I = 0; I < Pose.Num(); ++I)
		if (LeftArm[I])
		{
			const FTransform Was = Pose[I];
			Pose[I].Blend(Was, Held[I], Weight);
			if (!Shift.IsZero() && Parents[I] != INDEX_NONE && !LeftArm[Parents[I]]) Pose[I].AddToTranslation(InBody(Pose, Parents[I]).InverseTransformVector(Shift * Weight));
		}
}

void FAshPoseLayers::Legs(TArray<FTransform>& Pose, const TArray<FTransform>& Gait, float Weight) const
{
	if (!HasLegs() || Weight <= 0.f || Gait.Num() != Pose.Num() || Pose.Num() != Lower.Num()) return;
	const FQuat Chest = InBody(Pose, Spine).GetRotation();
	for (int32 I = 0; I < Pose.Num(); ++I)
	{
		if (!Lower[I]) continue;
		const FTransform Was = Pose[I];
		Pose[I].Blend(Was, Gait[I], Weight);
	}
	Pose[Spine].SetRotation((InBody(Pose, Parents[Spine]).GetRotation().Inverse() * Chest).GetNormalized());
}

void FAshPoseLayers::Look(TArray<FTransform>& Pose, float Yaw, float Pitch) const
{
	if (!HasHead() || Pose.Num() != Parents.Num() || (FMath::Abs(Yaw) < 0.1f && FMath::Abs(Pitch) < 0.1f)) return;
	// People face -Y (spec/nif.md §11 after conversion), so their right-hand axis lies along X. The neck does part of it.
	const auto By = [&](float Part) { return FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Yaw * Part)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Pitch * Part)); };
	const FQuat Was = InBody(Pose, Head).GetRotation();
	Turn(Pose, Neck, By(0.4f));
	Pose[Head].SetRotation((InBody(Pose, Parents[Head]).GetRotation().Inverse() * By(1.f) * Was).GetNormalized());
}

void FAshPoseLayers::Feet(TArray<FTransform>& Pose, const float Lift[2], const FVector Slope[2], float Weight) const
{
	if (!HasFeet() || Weight <= 0.f || Pose.Num() != Parents.Num()) return;
	FTransform Was[2];
	for (int32 I = 0; I < 2; ++I) Was[I] = InBody(Pose, Side[I].Foot);
	// The hips go down with the lower foot, so both legs reach.
	const double Sink = FMath::Min(Lift[0], Lift[1]) * Weight;
	{
		const FTransform Parent = InBody(Pose, Parents[Pelvis]);
		Pose[Pelvis].SetLocation(Parent.InverseTransformPosition(InBody(Pose, Pelvis).GetLocation() + FVector(0, 0, Sink)));
	}
	for (int32 I = 0; I < 2; ++I)
	{
		const FSide& S = Side[I];
		const FVector Hip = InBody(Pose, S.Thigh).GetLocation(), Knee = InBody(Pose, S.Calf).GetLocation(), Ankle = InBody(Pose, S.Foot).GetLocation();
		const double Upper = (Knee - Hip).Size(), Shin = (Ankle - Knee).Size();
		if (Upper < 1.0 || Shin < 1.0) continue;
		const FVector Goal = Was[I].GetLocation() + FVector(0, 0, Lift[I] * Weight);
		const FVector Line = Goal - Hip;
		// Never quite straight, never folded.
		const double Long = FMath::Clamp(Line.Size(), FMath::Abs(Upper - Shin) + 1.0, FMath::Max((Ankle - Hip).Size(), (Upper + Shin) * 0.995));
		const FVector Way = Line.GetSafeNormal();
		// The knee stays on the side it was on; one that was straight bends forwards.
		FVector Out = (Knee - Hip) - Way * ((Knee - Hip) | Way);
		if (Out.SizeSquared() < 1.0) Out = FVector(0, -1, 0) - Way * (FVector(0, -1, 0) | Way);
		Out.Normalize();
		const double Along = (Upper * Upper + Long * Long - Shin * Shin) / (2.0 * Long);
		const FVector NewKnee = Hip + Way * Along + Out * FMath::Sqrt(FMath::Max(0.0, Upper * Upper - Along * Along));
		Turn(Pose, S.Thigh, FQuat::FindBetweenVectors(Knee - Hip, NewKnee - Hip));
		const FVector KneeNow = InBody(Pose, S.Calf).GetLocation();
		Turn(Pose, S.Calf, FQuat::FindBetweenVectors(InBody(Pose, S.Foot).GetLocation() - KneeNow, Hip + Way * Long - KneeNow));
		// The sole lies on the slope while the foot is down, and keeps its own way while it is in the air.
		const float Down = FMath::Clamp(1.f - float(Was[I].GetLocation().Z - FootRest) / 12.f, 0.f, 1.f) * Weight;
		const FQuat Lie = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(FVector::UpVector, Slope[I]), Down);
		Pose[S.Foot].SetRotation((InBody(Pose, S.Calf).GetRotation().Inverse() * Lie * Was[I].GetRotation()).GetNormalized());
	}
}

void FAshPoseLayers::Reach(TArray<FTransform>& Pose, int32 Upper, int32 Lower_, int32 End, const FVector& Goal, const FVector& Out) const
{
	const FVector A = InBody(Pose, Upper).GetLocation(), B = InBody(Pose, Lower_).GetLocation(), C = InBody(Pose, End).GetLocation();
	const double Long1 = (B - A).Size(), Long2 = (C - B).Size();
	if (Long1 < 1.0 || Long2 < 1.0) return;
	const FVector Line = Goal - A, Way = Line.GetSafeNormal();
	const double Far = FMath::Clamp(Line.Size(), FMath::Abs(Long1 - Long2) + 1.0, (Long1 + Long2) * 0.995);
	const FVector Side_ = (Out - Way * (Out | Way)).GetSafeNormal();
	const double Along = (Long1 * Long1 + Far * Far - Long2 * Long2) / (2.0 * Far);
	const FVector Joint = A + Way * Along + Side_ * FMath::Sqrt(FMath::Max(0.0, Long1 * Long1 - Along * Along));
	Turn(Pose, Upper, FQuat::FindBetweenVectors(B - A, Joint - A));
	const FVector Now = InBody(Pose, Lower_).GetLocation();
	Turn(Pose, Lower_, FQuat::FindBetweenVectors(InBody(Pose, End).GetLocation() - Now, A + Way * Far - Now));
}

void FAshPoseLayers::Ride(TArray<FTransform>& Pose, const FAshSeat& Seat) const
{
	if (!HasFeet() || Pose.Num() != Parents.Num()) return;
	Pose[0].AddToTranslation(-InBody(Pose, Pelvis).GetLocation());
	Turn(Pose, Spine, FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Seat.Lean)));
	const auto Set = [&](int32 Bone, const FQuat& To) { Pose[Bone].SetRotation((InBody(Pose, Parents[Bone]).GetRotation().Inverse() * To).GetNormalized()); };
	for (int32 I = 0; I < 2; ++I)
	{
		// People face -Y.
		const double Way = InBody(Pose, Side[I].Thigh).GetLocation().X < 0.0 ? -1.0 : 1.0;
		const FVector Goal(Way * Seat.FootOut, -Seat.FootFore, -Seat.FootDown);
		const TArray<FTransform> Was = Pose;
		for (float Out = Seat.KneeOut; ; Out += 0.5f)
		{
			Reach(Pose, Side[I].Thigh, Side[I].Calf, Side[I].Foot, Goal, FVector(Way * Out, -Seat.KneeFore, 0.35));
			if (Out > 6.f || InBody(Pose, Side[I].Calf).GetLocation().X * Way >= Seat.KneeClear) break;
			Pose = Was;
		}
		// The feet point ahead and a little outwards, the heels down.
		Set(Side[I].Foot, FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Way * 14.0)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-10.0)) * FootAt[I]);
		if (Arms[I].Thigh > 0 && Arms[I].Calf > 0 && Arms[I].Foot > 0)
			Reach(Pose, Arms[I].Thigh, Arms[I].Calf, Arms[I].Foot, FVector(Way * Seat.HandOut, -Seat.HandFore, Seat.HandUp), FVector(Way * 0.7, 0.3, -1.0));
	}
}
