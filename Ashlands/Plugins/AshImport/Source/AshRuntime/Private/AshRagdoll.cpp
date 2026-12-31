#include "AshRagdoll.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/BodySetup.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshRagdoll, Log, All);

namespace
{
TSet<FAshRagdoll*> GRagdolls;  // all there are: none may outlive its world

void RagdollsEnd()
{
	for (FAshRagdoll* R : GRagdolls.Array()) R->End();
}

FQuat RagdollFrame(const FVector& X, const FVector& Z) { return FRotationMatrix::MakeFromXZ(X, Z).ToQuat(); }
}  // namespace

static TAutoConsoleVariable<float> CVarAshStiff(TEXT("Ash.Stiff"), 6.f, TEXT("How much the joints of the dead hold back"));
static TAutoConsoleVariable<float> CVarAshFelled(TEXT("Ash.Felled"), 1.8f, TEXT("How hard the fatal blow throws somebody over"));

bool FAshRagdoll::Make(UPrimitiveComponent& Owner, const TArray<FAshRagdollBone>& Bones)
{
	End();
	UWorld* W = Owner.GetWorld();
	FPhysScene* Scene = W ? W->GetPhysicsScene() : nullptr;
	if (!Scene || Bones.IsEmpty()) return false;
	static bool bWatches = false;
	if (!bWatches)
	{
		bWatches = true;
		FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld*, bool, bool) { RagdollsEnd(); });
	}
	for (int32 I = 0; I < Bones.Num(); ++I)
	{
		const FAshRagdollBone& B = Bones[I];
		UBodySetup* Shape = NewObject<UBodySetup>(GetTransientPackage(), NAME_None, RF_Transient);
		Shape->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		const FTransform Here(B.Turn, B.At);
		for (const FVector& End : B.Ends)
		{
			const FVector To = Here.InverseTransformPosition(End);
			const double Long = To.Size();
			FKSphylElem Rod;
			Rod.Radius = B.Thick;
			Rod.Length = float(FMath::Max(0.0, Long - B.Thick * 0.6));
			Rod.Center = To * 0.5;
			Rod.Rotation = (Long > 0.1 ? FQuat::FindBetweenNormals(FVector::UpVector, To / Long) : FQuat::Identity).Rotator();
			Shape->AggGeom.SphylElems.Add(Rod);
		}
		if (B.Ends.IsEmpty())
		{
			FKSphereElem Ball;
			Ball.Radius = B.Thick;
			Shape->AggGeom.SphereElems.Add(Ball);
		}
		Shapes.Emplace(Shape);
		TUniquePtr<FBodyInstance> P = MakeUnique<FBodyInstance>();
		P->bSimulatePhysics = true;
		P->bEnableGravity = true;
		P->bStartAwake = true;
		P->bUseCCD = true;  // floors and land are thin shells
		P->InstanceBodyIndex = I;  // so that the engine does not move the component with it
		P->bOverrideMass = true;
		P->SetMassOverride(B.Mass);
		P->LinearDamping = 0.15f;
		P->AngularDamping = 1.2f;
		P->SetObjectType(ECC_PhysicsBody);
		P->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		P->SetResponseToAllChannels(ECR_Ignore);
		P->SetResponseToChannel(ECC_WorldStatic, ECR_Block);
		P->InitBody(Shape, Here, &Owner, Scene, FInitBodySpawnParams(false, false));
		P->SetPositionSolverIterationCount(24);
		P->SetVelocitySolverIterationCount(6);
		P->SetProjectionSolverIterationCount(2);
		P->SetMaxDepenetrationVelocity(150.f);
		if (!P->IsValidBodyInstance()) { UE_LOG(LogAshRagdoll, Warning, TEXT("A piece of a body could not be made")); End(); return false; }
		Pieces.Add(MoveTemp(P));
		Last.Add(Here);
	}
	for (int32 I = 0; I < Bones.Num(); ++I)
	{
		const FAshRagdollBone& B = Bones[I];
		if (B.Parent < 0) continue;
		const FAshRagdollBone& P = Bones[B.Parent];
		const FAshJointRange& R = B.Range;
		// The ranges are not the same to both sides, the engine's are: so the joint is turned to the middle of them.
		const FVector Mid = B.ToFront * FMath::DegreesToRadians(0.5 * (R.Front + R.Back)) + B.ToSide * FMath::DegreesToRadians(0.5 * (R.Out + R.In));
		const float Fore = FMath::Max(4.f, 0.5f * (R.Front - R.Back)), Wide = FMath::Max(4.f, 0.5f * (R.Out - R.In)), Twist = FMath::Max(4.f, R.Twist);
		// Its X is what the engine twists about, Z swings first and Y second. A hinge twists about its pin.
		const FQuat Frame = B.bHinge ? RagdollFrame(B.ToFront, B.Along) : RagdollFrame(B.Along, B.ToFront);
		FConstraintInstance* C = FConstraintInstance::Alloc();
		C->SetRefFrame(EConstraintFrame::Frame1, FTransform(B.Stand.Inverse() * Frame, FVector::ZeroVector));
		C->SetRefFrame(EConstraintFrame::Frame2, FTransform(B.StandBefore.Inverse() * FQuat::MakeFromRotationVector(Mid) * Frame, FTransform(P.Turn, P.At).InverseTransformPosition(B.At)));
		C->SetLinearXMotion(LCM_Locked);
		C->SetLinearYMotion(LCM_Locked);
		C->SetLinearZMotion(LCM_Locked);
		if (B.bHinge)
		{
			C->SetAngularTwistLimit(ACM_Limited, Fore);
			C->SetAngularSwing1Limit(ACM_Limited, 8.f);
			C->SetAngularSwing2Limit(ACM_Limited, 8.f);
		}
		else
		{
			C->SetAngularTwistLimit(ACM_Limited, FMath::Min(Twist, 170.f));
			C->SetAngularSwing1Limit(ACM_Limited, FMath::Min(Fore, 170.f));
			C->SetAngularSwing2Limit(ACM_Limited, FMath::Min(Wide, 170.f));
		}
		C->SetDisableCollision(true);
		C->ProfileInstance.ConeLimit.bSoftConstraint = false;
		C->ProfileInstance.TwistLimit.bSoftConstraint = false;
		C->EnableProjection();
		// Joints are not oiled: a little of what muscles and sinews hold back, or everybody crumples onto their own knees.
		C->SetAngularDriveMode(EAngularDriveMode::TwistAndSwing);
		C->SetAngularVelocityDriveTwistAndSwing(true, true);
		C->SetAngularDriveAccelerationMode(true);
		C->SetAngularDriveParams(0.f, CVarAshStiff.GetValueOnGameThread(), 0.f);
		C->InitConstraint(Pieces[I].Get(), Pieces[B.Parent].Get(), 1.f, &Owner);
		Joints.Add(C);
		JointsOf.Add(I);
	}
	GRagdolls.Add(this);
	Held = -1;
	Down = Still = 0.f;
	return true;
}

void FAshRagdoll::End()
{
	for (int32 I = 0; I < Pieces.Num(); ++I) Last[I] = FTransform(Turn(I), At(I));
	for (FConstraintInstance* C : Joints)
	{
		C->TermConstraint();
		FConstraintInstance::Free(C);
	}
	Joints.Reset();
	JointsOf.Reset();
	for (const TUniquePtr<FBodyInstance>& P : Pieces) P->TermBody();
	Pieces.Reset();
	Shapes.Reset();
	GRagdolls.Remove(this);
}

FVector FAshRagdoll::At(int32 J) const { return Pieces.IsValidIndex(J) ? Pieces[J]->GetUnrealWorldTransform().GetLocation() : Last.IsValidIndex(J) ? Last[J].GetLocation() : FVector::ZeroVector; }
FQuat FAshRagdoll::Turn(int32 J) const { return Pieces.IsValidIndex(J) ? Pieces[J]->GetUnrealWorldTransform().GetRotation() : Last.IsValidIndex(J) ? Last[J].GetRotation() : FQuat::Identity; }

void FAshRagdoll::Tell(const TArray<FString>& Names) const
{
	for (int32 I = 0; I < Joints.Num(); ++I)
	{
		const FConstraintInstance& C = *Joints[I];
		const int32 J = JointsOf[I];
		const FTransform A = C.GetRefFrame(EConstraintFrame::Frame1) * Pieces[J]->GetUnrealWorldTransform();
		UE_LOG(LogAshRagdoll, Display, TEXT("%-22s twist %4.0f of %3.0f, swing %4.0f of %3.0f and %4.0f of %3.0f; thick %.0f, %.1f kg, at %s"), *Names[J], FMath::RadiansToDegrees(C.GetCurrentTwist()), C.GetAngularTwistLimit(),
			FMath::RadiansToDegrees(C.GetCurrentSwing1()), C.GetAngularSwing1Limit(), FMath::RadiansToDegrees(C.GetCurrentSwing2()), C.GetAngularSwing2Limit(), Shapes[J]->AggGeom.SphylElems.Num() ? Shapes[J]->AggGeom.SphylElems[0].Radius : 0.f,
			Pieces[J]->GetMassOverride(), *A.GetLocation().ToCompactString());
	}
}

void FAshRagdoll::Push(const FVector& Speed)
{
	double Low = DBL_MAX, High = -DBL_MAX;
	for (int32 I = 0; I < Pieces.Num(); ++I) { Low = FMath::Min(Low, At(I).Z); High = FMath::Max(High, At(I).Z); }
	if (Tall <= 0.f) Tall = float(High - Low);
	for (int32 I = 0; I < Pieces.Num(); ++I) Pieces[I]->SetLinearVelocity(Speed * CVarAshFelled.GetValueOnGameThread() * FMath::GetMappedRangeValueClamped(FVector2D(Low, High + 1.0), FVector2D(0.0, 1.0), At(I).Z), false);
}

// The hand's strength is the weight of what it holds: a paw of a kilo does not pull a body along.
void FAshRagdoll::Hold(int32 Joint, const FVector& Hand)
{
	if (!Pieces.IsValidIndex(Joint)) return;
	Held = Joint;
	HandAt = Hand;
	Own = Pieces[Joint]->GetMassOverride();
	Pieces[Joint]->SetMassOverride(90.f);
	Pieces[Joint]->UpdateMassProperties();
	Wake();
}

void FAshRagdoll::LetGo()
{
	if (Pieces.IsValidIndex(Held))
	{
		Pieces[Held]->SetMassOverride(Own);
		Pieces[Held]->UpdateMassProperties();
		Pieces[Held]->SetLinearVelocity(Pieces[Held]->GetUnrealWorldVelocity() * 0.4, false);
	}
	Held = -1;
	Down = Still = 0.f;
	Nudges = 3;
	Wake();
}

void FAshRagdoll::Lift(int32 J, double By)
{
	if (!Pieces.IsValidIndex(J)) return;
	FTransform To = Pieces[J]->GetUnrealWorldTransform();
	To.AddToTranslation(FVector(0, 0, By));
	Pieces[J]->SetBodyTransform(To, ETeleportType::TeleportPhysics);
	FVector V = Pieces[J]->GetUnrealWorldVelocity();
	if (V.Z < 0.0) { V.Z = 0.0; Pieces[J]->SetLinearVelocity(V, false); }
}

void FAshRagdoll::Wake() { for (const TUniquePtr<FBodyInstance>& P : Pieces) P->WakeInstance(); }

void FAshRagdoll::Heavy(float Slow, float Turns)
{
	for (const TUniquePtr<FBodyInstance>& P : Pieces)
		if (P->LinearDamping != Slow || P->AngularDamping != Turns)
		{
			P->LinearDamping = Slow;
			P->AngularDamping = Turns;
			P->UpdateDampingProperties();
		}
}

void FAshRagdoll::Halt(bool bHalt)
{
	if (bHalt == bHalted) return;
	bHalted = bHalt;
	if (bHalt) { Speeds.Reset(); Spins.Reset(); }
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		FBodyInstance& P = *Pieces[I];
		if (bHalt)
		{
			Speeds.Add(P.GetUnrealWorldVelocity());
			Spins.Add(P.GetUnrealWorldAngularVelocityInRadians());
			P.SetInstanceSimulatePhysics(false);
		}
		else
		{
			P.SetInstanceSimulatePhysics(true);
			if (Speeds.IsValidIndex(I)) { P.SetLinearVelocity(Speeds[I], false); P.SetAngularVelocityInRadians(Spins[I], false); }
		}
	}
}

void FAshRagdoll::Step(float Seconds)
{
	if (!IsMade() || Seconds <= 0.f) return;
	Halt(false);
	double Fastest = 0.0, Falls = 0.0;
	for (const TUniquePtr<FBodyInstance>& P : Pieces)
	{
		const FVector V = P->GetUnrealWorldVelocity();
		Fastest = FMath::Max(Fastest, V.Size());
		Falls += -V.Z / Pieces.Num();
	}
	if (Held >= 0)
	{
		// Towards the hand, no faster than one drags; the rest comes along by its joints.
		const FVector To = (HandAt - At(Held)) * 10.0;
		Pieces[Held]->SetLinearVelocity(To.GetClampedToMaxSize(430.0), false);
		Heavy(0.5f, 2.5f);
		Down = Still = 0.f;
		return;
	}
	// Who has come down on their heels and sits there in balance tips over.
	if (Nudges < 3 && Tall > 100.f && Down > 0.7f * (Nudges + 1))
	{
		double Low = DBL_MAX, High = -DBL_MAX;
		for (int32 I = 0; I < Pieces.Num(); ++I) { Low = FMath::Min(Low, At(I).Z); High = FMath::Max(High, At(I).Z); }
		++Nudges;
		if (High - Low > 0.36 * Tall) { Push(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 110.0); Down = 0.7f * Nudges; }
	}
	// Once it is down it comes to rest within some seconds: on a slope something always gives.
	Down = Falls < 60.0 ? Down + Seconds : 0.f;
	const float Calm = FMath::Clamp((Down - 1.6f) / 2.5f, 0.f, 1.f);
	Heavy(FMath::Lerp(0.15f, 9.f, Calm * Calm), FMath::Lerp(1.2f, 14.f, Calm * Calm));
	Still = Fastest < FMath::Lerp(6.0, 45.0, double(Calm)) ? Still + Seconds : 0.f;  // (some always tremble a little: contacts and joints pull against each other)
}
