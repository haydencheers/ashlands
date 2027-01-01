#include "AshMoving.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshReference.h"
#include "AshSky.h"
#include "AshSound.h"
#include "AshUnits.h"
#include "ash/esm/WorldDatabase.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMoving, Log, All);

namespace
{
constexpr float kMovingFar = 9000.f;       // cm: further off nothing is seen to turn
constexpr float kMovingRarely = 0.5f;      // seconds between looks at how far the player is, from there

FString MovingPrefix(const UAshReferenceComponent& Ref) { return FString::Printf(TEXT("pose|%s|"), *Ref.Key()); }

FTransform MovingTransform(const ash::nif::Transform& T)
{
	return FTransform(AshConvert::Rotation(T.rotation), AshConvert::Position(T.translation, AshConvert::DefaultUnitScale), FVector(T.scale));
}
}

double UAshMovingComponent::Spent = 0.0;
int32 UAshMovingComponent::Steps = 0;

UAshMovingComponent::UAshMovingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UAshMovingComponent::Dress(AStaticMeshActor* A, const FAshMovingModel& Model)
{
	UAshMovingComponent* C = NewObject<UAshMovingComponent>(A, TEXT("Moving"));
	C->Model = &Model;
	const auto Hang = [A](UStaticMesh* Mesh, bool bSolid, bool bStill)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(A);
		M->SetMobility(bStill ? A->GetRootComponent()->Mobility.GetValue() : EComponentMobility::Movable);
		M->SetStaticMesh(Mesh);
		M->SetupAttachment(A->GetRootComponent());
		if (bSolid)
		{
			M->SetCollisionProfileName(A->GetStaticMeshComponent()->GetCollisionProfileName());
			M->SetVisibility(false);
			M->SetCastShadow(false);
		}
		else M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		A->AddInstanceComponent(M);
		M->RegisterComponent();
		return M;
	};
	for (const FAshMovingModel::FPiece& P : Model.Pieces)
	{
		if (P.Node < 0)
		{
			if (P.Solid) Hang(P.Solid, true, true);
			continue;  // what is seen of it is the root
		}
		FHung& H = C->Hung.AddDefaulted_GetRef();
		H.Node = P.Node;
		if (P.Seen) H.Seen = Hang(P.Seen, false, false);
		if (H.Seen.IsValid() && !Model.Moves.nodes[size_t(P.Node)].fade.keys.empty())
			for (int32 I = 0; I < H.Seen->GetNumMaterials(); ++I)
				if (UMaterialInstanceDynamic* Skin = H.Seen->CreateDynamicMaterialInstance(I)) H.Skins.Add(Skin);
		if (P.Solid) H.Solid = Hang(P.Solid, true, false);
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
}

void UAshMovingComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!Model) return;
	if (Model->Bend && Model->Bend->cycles)
	{
		// Each from another moment, or a street of banners would swing as one.
		Bend(Model->Bend->start, Model->Bend->length, true, FMath::FRand() * Model->Bend->length);
		SetComponentTickEnabled(false);
		return;
	}
	bHeard = Model->Bend && !Model->Moves.sounds.empty();
	FString Left = TEXT("idle");
	const UAshReferenceComponent* Ref = GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	const UAshReferenceState* State = UAshReferenceState::Get(this);
	if (Ref && State && Model->bPlays)
	{
		const FString Prefix = MovingPrefix(*Ref);
		for (const FString& F : State->Flags)
			if (F.StartsWith(Prefix)) { Left = F.RightChop(Prefix.Len()); break; }
	}
	if (Model->bPlays)
	{
		Start(Left, -1, false);
		// As it was left: at the end of what it did, without doing it again.
		if (!bLoops && !Model->bCloth) { At = To; bRunning = false; }
	}
	Pose();
	if (Ref && Ref->IsDisabled()) SetComponentTickEnabled(false);
	else if (!Model->bCycles && !bRunning) SetComponentTickEnabled(false);
}

void UAshMovingComponent::Play(UAshReferenceState& State, const UAshReferenceComponent& Ref, const FString& Group, int32 When, int32 Loops)
{
	UAshMovingComponent* C = Ref.GetOwner() ? Ref.GetOwner()->FindComponentByClass<UAshMovingComponent>() : nullptr;
	if (Ref.GetOwner() && (!C || !C->Model || !C->Model->bPlays || !C->Model->Moves.findClip(TCHAR_TO_UTF8(*Group)))) return;
	if (C) C->bTold = true;
	const FString Prefix = MovingPrefix(Ref);
	const FString Mark = Prefix + Group.ToLower();
	// How a banner hangs is not worth remembering: its script says it anew many times a second.
	if (Loops < 0 && !(C && C->Bends()) && !State.Flags.Contains(Mark))
	{
		// Remembered with the switches of scripts, which are saved: a door a lever opened stays open.
		for (auto It = State.Flags.CreateIterator(); It; ++It) if (It->StartsWith(Prefix)) It.RemoveCurrent();
		if (!Group.Equals(TEXT("idle"), ESearchCase::IgnoreCase)) State.Flags.Add(Mark);
	}
	if (!C) return;
	if (C->bRunning && When == 0) { C->Next = Group.ToLower(); C->NextLoops = Loops; return; }
	C->Start(Group.ToLower(), Loops, When == 2);
}

void UAshMovingComponent::Start(const FString& Name, int32 Loops, bool bFromLoop)
{
	const ash::nif::AnimClip* Clip = Model->Moves.findClip(TCHAR_TO_UTF8(*Name));
	if (!Clip) return;
	Next.Reset();
	Now = Name;
	LoopsLeft = Loops;
	bTail = false;
	From = Clip->start;
	To = Clip->stop;
	// Between its loop marks it goes round; an idle without marks goes round whole; the rest stops at its end.
	bLoops = false;
	if (Clip->loopStart >= 0.f && Clip->loopStop - Clip->loopStart > 0.02f) bLoops = true;
	else if ((Name == TEXT("idle") || Loops > 0) && To - From > 0.02f) bLoops = true;
	At = bFromLoop && Clip->loopStart >= 0.f ? Clip->loopStart : From;
	bRunning = To - From > (Model->Bend ? 0.1f : 0.02f);
	if (!bRunning) At = To;
	if (Model->Bend)
	{
		SetComponentTickIntervalAndCooldown(0.f);  // it may be asleep until the end of what went before
		float A = bRunning ? At : From, B = To;
		// The first time from its beginning to where it turns back; what goes round comes after (Finish).
		const bool bMarks = bLoops && Clip->loopStart >= 0.f && Clip->loopStop - Clip->loopStart > 0.02f;
		if (bMarks) B = Clip->loopStop;
		Bend(A, B - A, bLoops && !bMarks);
		// What only stands still is looked at again after a while: the weather may have changed.
		if (!bRunning && Model->bCloth && !bTold) { From = At = 0.f; To = FMath::FRandRange(1.f, 4.f); bRunning = true; bLoops = false; }
	}
	const UAshReferenceComponent* Ref = GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	if (HasBegunPlay() && !(Ref && Ref->IsDisabled())) SetComponentTickEnabled(true);
}

void UAshMovingComponent::Finish()
{
	// At the mark where it turns back: round again between the marks, or on to its end if something else is to follow. It went back to its very beginning, and
	// in a gale a banner fell from flying to hanging straight down every two seconds (the owner, 1 January 2027).
	const ash::nif::AnimClip* Of = bLoops && !bTail ? Model->Moves.findClip(TCHAR_TO_UTF8(*Now)) : nullptr;
	if (Of && Of->loopStart >= 0.f && Of->loopStop - Of->loopStart > 0.02f)
	{
		const bool bFree = Model->bCloth && !bTold;
		const FString Then = !Next.IsEmpty() ? Next : bFree ? ByWeather() : Now;
		const bool bDone = Next.IsEmpty() && !bFree && LoopsLeft > 0 && --LoopsLeft == 0;
		if (Then == Now && !bDone)
		{
			if (!Next.IsEmpty()) { LoopsLeft = NextLoops; Next.Reset(); }
			const float Past = FMath::Clamp(At - Of->loopStop, 0.f, Of->loopStop - Of->loopStart - 0.01f);
			At = Of->loopStart + Past;
			if (Model->Bend) Bend(Of->loopStart, Of->loopStop - Of->loopStart, true, Past);
			return;
		}
		bTail = true;
		if (Then != Now) { Next = Then; NextLoops = Next.IsEmpty() ? 1 : FMath::Max(1, NextLoops); }
		if (To - Of->loopStop > 0.02f)
		{
			At = Of->loopStop;
			if (Model->Bend) Bend(Of->loopStop, To - Of->loopStop, false);
			return;
		}
	}
	if (!Next.IsEmpty()) { const FString Then = Next; Start(Then, NextLoops, false); return; }
	if (Model->bCloth && !bTold) { Start(ByWeather(), 1, false); return; }
	const bool bOver = bTail || (bLoops && LoopsLeft > 0 && --LoopsLeft == 0);
	if (!bLoops) { At = To; bRunning = false; return; }
	if (bOver)
	{
		At = To;
		bRunning = false;
		if (Now != TEXT("idle")) Start(TEXT("idle"), -1, false);
		return;
	}
	const ash::nif::AnimClip* Clip = Model->Moves.findClip(TCHAR_TO_UTF8(*Now));
	float A = From, B = To;
	if (Clip) ash::nif::clipLoopRange(*Clip, A, B);
	At = A;
	if (Model->Bend) Bend(A, B - A, true);
}

// As the script OutsideBanner has it (a gale in thunder, ash and blight; else a breeze or nothing), and a blizzard blows too. In a room
// nothing stirs.
FString UAshMovingComponent::ByWeather() const
{
	if (!FAshCellBuilder::IsUnderSky(GetWorld())) return TEXT("idle");
	int32 Weather = 0;
	for (TActorIterator<AAshSky> It(GetWorld()); It; ++It) { Weather = It->GetWeather(); break; }
	if (Weather >= 5 && Weather != int32(EAshWeather::Snow)) return TEXT("idle3");
	return FMath::FRand() < 0.37f ? TEXT("idle") : TEXT("idle2");
}

// Four numbers for the material: when it began, from where in the table and how far, as shares of it, and whether it goes round. The
// time is the world's, which the graphics card counts too.
void UAshMovingComponent::Bend(float Start, float Length, bool bRound, float Ahead)
{
	UStaticMeshComponent* M = Cast<UStaticMeshComponent>(GetOwner()->GetRootComponent());
	const ash::nif::Bending& B = *Model->Bend;
	if (Length < 0.1f) Length = 0.f;  // "Idle" of a banner is one thirtieth of a second: it hangs, it does not tremble
	RoundAt = Start;
	RoundFor = Length;
	bAround = bRound;
	RoundFrom = GetWorld()->GetTimeSeconds() - Ahead;
	if (!M) return;
	M->SetCustomPrimitiveDataVector4(0, FVector4(RoundFrom, (Start - B.start) / B.length, FMath::Max(0.f, Length) / B.length, bRound ? 1.0 : 0.0));
}

void UAshMovingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Model) return;
	const double T0 = FPlatformTime::Seconds();
	const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	const bool bFar = P && FVector::DistSquared(P->GetActorLocation(), GetOwner()->GetActorLocation()) > FMath::Square(kMovingFar);
	const bool bClip = bRunning;
	Clock += DeltaTime;
	if (bRunning)
	{
		const float Was = At;
		At += DeltaTime;
		if (!bFar)
			for (const ash::nif::AnimEvent& E : Model->Moves.sounds)
				if (E.time >= Was && E.time < At && E.time < To + 0.001f)
					if (const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records())
						if (const ash::esm::SoundData* S = Db->findSound(E.event))
							if (USoundBase* Wave = AshSoundAsset(this, UTF8_TO_TCHAR(S->file.c_str()), false, S->volume / 255.f))
								UGameplayStatics::PlaySoundAtLocation(this, Wave, GetOwner()->GetActorLocation());
		float End = To;
		const ash::nif::AnimClip* Clip = bLoops && !bTail ? Model->Moves.findClip(TCHAR_TO_UTF8(*Now)) : nullptr;
		if (Clip && Clip->loopStart >= 0.f && Clip->loopStop - Clip->loopStart > 0.02f) End = Clip->loopStop;
		if (At >= End) Finish();
	}
	if (Model->Bend)
	{
		// The graphics card does the rest: wake when this is over.
		float End = To;
		const ash::nif::AnimClip* Clip = bLoops && !bTail ? Model->Moves.findClip(TCHAR_TO_UTF8(*Now)) : nullptr;
		if (Clip && Clip->loopStart >= 0.f && Clip->loopStop - Clip->loopStart > 0.02f) End = Clip->loopStop;
		if (!bRunning) SetComponentTickEnabled(false);
		else SetComponentTickInterval(bHeard && !bFar ? 0.1f : FMath::Max(0.001f, End - At));
		Spent += FPlatformTime::Seconds() - T0;
		++Steps;
		return;
	}
	// What a script moves is walked on and into, seen or not; what only turns for ever need not turn unseen.
	if (!bFar || bClip) Pose();
	SetComponentTickInterval(bFar && !bRunning ? kMovingRarely : 0.f);
	if (!Model->bCycles && !bRunning) SetComponentTickEnabled(false);
	Spent += FPlatformTime::Seconds() - T0;
	++Steps;
}

void UAshMovingComponent::Pose()
{
	if (Model->Bend) return;
	const std::vector<ash::nif::Transform> Gone = ash::nif::movedBy(Model->Moves, At, Clock);
	const std::vector<float> There = ash::nif::seenAs(Model->Moves, At, Clock);
	for (FHung& H : Hung)
	{
		const float Shown = There[size_t(H.Node)];
		if (UStaticMeshComponent* M = H.Seen.Get(); M && Shown != H.Shown)
		{
			H.Shown = Shown;
			M->SetVisibility(Shown > 0.004f);
			for (const auto& Skin : H.Skins) if (Skin.IsValid()) Skin->SetScalarParameterValue(TEXT("Alpha"), Shown);
		}
		const FTransform T = MovingTransform(Gone[size_t(H.Node)]);
		if (UStaticMeshComponent* M = H.Seen.Get()) M->SetRelativeTransform(T);
		if (UStaticMeshComponent* M = H.Solid.Get()) M->SetRelativeTransform(T);
	}
}

bool UAshMovingComponent::Touches(const AActor& Who) const
{
	const FBox Body = Who.GetComponentsBoundingBox(false);
	for (const FHung& H : Hung)
		if (const UStaticMeshComponent* M = H.Seen.IsValid() ? H.Seen.Get() : H.Solid.Get(); M && M->Bounds.GetBox().Intersect(Body)) return true;
	return false;
}

FIntPoint UAshMovingComponent::Seen() const
{
	FIntPoint Out(0, 0);
	for (const FHung& H : Hung) if (H.Seen.IsValid()) { ++Out.Y; Out.X += H.Seen->IsVisible() ? 1 : 0; }
	return Out;
}

float UAshMovingComponent::Furthest() const
{
	double Out = 0.0;
	if (Model && Model->Bend)
	{
		const ash::nif::Bending& B = *Model->Bend;
		const float Gone = FMath::Max(0.f, float(GetWorld()->GetTimeSeconds() - RoundFrom));
		return B.furthest(RoundAt + (RoundFor <= 0.f ? 0.f : bAround ? FMath::Fmod(Gone, RoundFor) : FMath::Min(Gone, RoundFor))) * AshConvert::DefaultUnitScale;  // as the material reckons
	}
	for (const FHung& H : Hung)
		if (const UStaticMeshComponent* M = H.Seen.IsValid() ? H.Seen.Get() : H.Solid.Get())
		{
			const FTransform T = M->GetRelativeTransform();
			Out = FMath::Max3(Out, T.GetLocation().Size(), FMath::RadiansToDegrees(T.GetRotation().AngularDistance(FQuat::Identity)));
		}
	return float(Out);
}

// What the moving things cost: twice, some seconds apart.
static FAutoConsoleCommandWithWorld GAshMovingCmd(TEXT("Ash.Moving"), TEXT("Log how many things move by themselves here, and what they have cost since the last time"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		static uint64 Frame = 0;
		int32 All = 0, Pieces = 0;
		for (TObjectIterator<UAshMovingComponent> It; It; ++It)
			if (It->GetWorld() == World && It->IsRegistered()) { ++All; TArray<UStaticMeshComponent*> M; It->GetOwner()->GetComponents(M); Pieces += M.Num(); }
		const uint64 Frames = FMath::Max<uint64>(1, GFrameCounter - Frame);
		UE_LOG(LogAshMoving, Display, TEXT("Moving: %d things in %d pieces; %.3f ms a frame over %llu frames, %.1f steps a frame"), All, Pieces,
			UAshMovingComponent::Spent * 1000.0 / Frames, Frames, double(UAshMovingComponent::Steps) / Frames);
		Frame = GFrameCounter;
		UAshMovingComponent::Spent = 0.0;
		UAshMovingComponent::Steps = 0;
	}));
