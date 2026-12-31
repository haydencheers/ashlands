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
static TAutoConsoleVariable<float> CVarAshBeastStiff(TEXT("Ash.BeastStiff"), 45.f, TEXT("How strongly the legs of dead beasts keep their shape: without it they fold up under it"));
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
		if (B.bBeast) C->SetOrientationDriveTwistAndSwing(true, true);
		C->SetAngularDriveParams(B.bBeast ? CVarAshBeastStiff.GetValueOnGameThread() : 0.f, CVarAshStiff.GetValueOnGameThread(), 0.f);
		C->InitConstraint(Pieces[I].Get(), Pieces[B.Parent].Get(), 1.f, &Owner);
		Joints.Add(C);
		JointsOf.Add(I);
	}
	Floats.Reset();
	Thick.Reset();
	for (const FAshRagdollBone& B : Bones) { Floats.Add(B.Floats); Thick.Add(B.Thick); }
	Stand = Bones[0].Stand;
	bBeast = Bones[0].bBeast;
	bWet = bOver = false;
	Stiff = CVarAshBeastStiff.GetValueOnGameThread();
	Side = FMath::RandBool() ? 1.f : -1.f;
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
	// What goes on four legs does not fall over by itself: low and broad, it would sit down on them.
	if (bBeast)
	{
		const FVector Ahead = (Turn(0) * Stand.Inverse()).RotateVector(FVector(0, -1, 0));
		if (const double To = (Ahead ^ FVector::UpVector) | Speed; FMath::Abs(To) > 10.0) Side = To > 0.0 ? 1.f : -1.f;  // away from the blow
		if (Tall < 110.f) Roll(10.f, 130.f);
		else Roll(FMath::Min(3.f, 420.f / Tall), 40.f);
	}
}

double FAshRagdoll::Lean() const { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((Turn(0) * Stand.Inverse()).GetUpVector().Z, -1.0, 1.0))); }

void FAshRagdoll::Roll(float Fast, float Hop)
{
	const FVector Spin = (Turn(0) * Stand.Inverse()).RotateVector(FVector(0, -1, 0)).GetSafeNormal2D() * (Fast * Side), Middle = At(0);
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		Pieces[I]->SetLinearVelocity((Spin ^ (At(I) - Middle)) + FVector(0, 0, Hop), true);
		Pieces[I]->SetAngularVelocityInRadians(Spin, true);
	}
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

void FAshRagdoll::Step(float Seconds, float Surface)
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
	// In water each piece is borne up by as much of it as is under, and held back.
	int32 Under = 0;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		const double In = FMath::Clamp((Surface - At(I).Z + Thick[I]) / (2.0 * Thick[I]), 0.0, 1.0);
		if (In <= 0.0) continue;
		++Under;
		const FVector V = Pieces[I]->GetUnrealWorldVelocity();
		Pieces[I]->AddForce(FVector(0, 0, 980.0 * Floats[I] * In) - V * (I == Held ? 0.0 : 1.4 * In), false, true);
	}
	bWet = Under * 2 > Pieces.Num();
	Wildest = FMath::Max(Wildest, float(Fastest));
	Since += Seconds;
	if (int32(Since * 2.f) != int32((Since - Seconds) * 2.f)) UE_LOG(LogAshRagdoll, Verbose, TEXT("%.1f s: hips at %.0f, water %.0f, %d of %d under, tall %.0f, lean %.0f, fastest %.0f, down %.1f, awake %d"), Since, At(0).Z, Surface, Under, Pieces.Num(), Tall, Lean(), Wildest, Down, Pieces[0]->IsInstanceAwake());
	if (int32(Since * 2.f) != int32((Since - Seconds) * 2.f)) Wildest = 0.f;
	if (Held >= 0)
	{
		// Towards the hand, no faster than one drags; the rest comes along by its joints.
		const FVector To = (HandAt - At(Held)) * 10.0;
		Pieces[Held]->SetLinearVelocity(To.GetClampedToMaxSize(430.0), false);
		Heavy(0.5f, 2.5f);
		Down = Still = 0.f;
		return;
	}
	if (bWet)
	{
		// Afloat, or on the bottom: still when it neither rises nor sinks any more.
		Down = FMath::Abs(Falls) < 7.0 ? Down + Seconds : 0.f;
		const float Calm = FMath::Clamp((Down - 1.5f) / 3.f, 0.f, 1.f);
		Heavy(FMath::Lerp(0.4f, 6.f, Calm), FMath::Lerp(2.5f, 10.f, Calm));
		Still = Down > 2.f && Fastest < FMath::Lerp(5.0, 25.0, double(Calm)) ? Still + Seconds : 0.f;
		return;
	}
	// A beast goes over onto its side, steadily: pushes alone left the stocky ones sitting on their legs.
	// (Held there until it lies: let go at once, the legs sprang back and set a rat on its feet again.)
	const double Leans = bBeast ? Lean() : 0.0;
	const bool bTips = bBeast && Leans < 88.0 && Since < 5.f;
	bOver |= Leans > 60.0;
	if (bTips)
	{
		const FVector Axis = (Turn(0) * Stand.Inverse()).RotateVector(FVector(0, -1, 0)).GetSafeNormal2D() * Side, Middle = At(0);
		const double Most = FMath::Min(110.0, 4600.0 / FMath::Max(40.f, Tall)), Turns = Pieces[0]->GetUnrealWorldAngularVelocityInRadians() | Axis;
		const double By = Most * FMath::Clamp((3.2 - Turns) / 2.0, 0.0, 1.0) * FMath::Clamp((92.0 - Leans) / 30.0, 0.0, 1.0);
		for (int32 I = 0; I < Pieces.Num(); ++I) Pieces[I]->AddForce((Axis ^ (At(I) - Middle)).GetClampedToMaxSize(90.0) * By, false, true);
		if (!bOver) Down = 0.f;
	}
	// Who has come down on their heels and sits there in balance tips over.
	if (!bBeast && Nudges < 3 && Tall > 100.f && Down > 0.7f * (Nudges + 1))
	{
		double Low = DBL_MAX, High = -DBL_MAX;
		for (int32 I = 0; I < Pieces.Num(); ++I) { Low = FMath::Min(Low, At(I).Z); High = FMath::Max(High, At(I).Z); }
		++Nudges;
		if (High - Low > 0.36 * Tall) { Push(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 110.0); Down = 0.7f * Nudges; }
	}
	// Once it is down it comes to rest within some seconds: on a slope something always gives.
	Down = Falls < 60.0 ? Down + Seconds : 0.f;
	const float Calm = FMath::Clamp((Down - 1.6f) / 2.5f, 0.f, 1.f);
	// Down, a beast's legs give way: stiff, they would prop it up half way over.
	if (bBeast)
		if (const float Now = CVarAshBeastStiff.GetValueOnGameThread() * FMath::GetMappedRangeValueClamped(FVector2f(0.2f, 1.f), FVector2f(1.f, 0.1f), bOver ? 1.f : Down); FMath::Abs(Now - Stiff) > 2.f)
		{
			Stiff = Now;
			for (FConstraintInstance* C : Joints) C->SetAngularDriveParams(Stiff, CVarAshStiff.GetValueOnGameThread(), 0.f);
		}
	Heavy(FMath::Lerp(0.15f, 9.f, Calm * Calm), FMath::Lerp(1.2f, 14.f, Calm * Calm));
	Still = Fastest < FMath::Lerp(6.0, 45.0, double(Calm)) ? Still + Seconds : 0.f;  // (some always tremble a little: contacts and joints pull against each other)
}
