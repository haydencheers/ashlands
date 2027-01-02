#include "AshRide.h"
#include "AshTone.h"
#include "AshSound.h"
#include "AshSoundGen.h"
#include "AshVoice.h"
#include "Sound/SoundAttenuation.h"
#include "UObject/StrongObjectPtr.h"
#include "AshGamepad.h"
#include "AshOptions.h"

#include "AshActors.h"
#include "AshCombatComponent.h"
#include "AshBehind.h"
#include "AshCells.h"
#include "AshCombat.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "AshMessages.h"
#include "AshScripts.h"
#include "TimerManager.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshUnits.h"
#include "AshWorld.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AshWanderComponent.h"
#include "Engine/SkinnedAsset.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectIterator.h"

UAshRideComponent::UAshRideComponent() { PrimaryComponentTick.bCanEverTick = true; }

FAshSeat UAshRideComponent::SeatOf(const FString& Beast)
{
	FAshSeat S;
	if (Beast.Contains(TEXT("kagouti")))
	{
		S.Bone = TEXT("Bip01 Spine");
		S.Fore = -12.f;
		S.FootDown = 48.f;   // above its haunches
		S.FootFore = 20.f;
		S.HandUp = 26.f;
	}
	return S;
}

void UAshRideComponent::TakeMeasure()
{
	UAshPoseComponent* B = Back.Get();
	Under.Reset();
	Fit(B, Seat, &Under, &Hide);
	if (!B || !B->GetSkinnedAsset()) return;
	const FReferenceSkeleton& Bones = B->GetSkinnedAsset()->GetRefSkeleton();
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	HipsAt = Rest.GetLocation() + FVector(0.0, -Seat.Fore / B->GetComponentScale().Z, Seat.Up);
}

void UAshRideComponent::Mount(AActor* Beast)
{
	On = Beast;
	Back = Beast ? Beast->FindComponentByClass<UAshPoseComponent>() : nullptr;
	Rider = GetOwner()->FindComponentByClass<UAshPoseComponent>();
	if (!Back.IsValid() || !Rider.IsValid()) return;
	if (const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>()) Seat = SeatOf(R->BaseId.ToString());
	TakeMeasure();
	Where = FVector::ZeroVector;
	AddTickPrerequisiteComponent(Back.Get());
	Rider->AddTickPrerequisiteComponent(this);
	Rider->Seat = Seat;
}

void UAshRideComponent::Fit(const UAshPoseComponent* B, FAshSeat& Seat, TArray<FAshHideSpot>* Under, FAshHide* Kept)
{
	FAshHide Own;
	FAshHide& Hide = Kept ? *Kept : Own;
	const USkinnedAsset* Mesh = B ? B->GetSkinnedAsset() : nullptr;
	if (!Mesh || !Hide.Read(B)) { UE_LOG(LogTemp, Warning, TEXT("Ride: the shape of the beast cannot be read")); return; }
	const double Scale = B->GetComponentScale().Z;
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	const FVector Bone = Rest.GetLocation(), Mid = Bone - FVector(0.0, Seat.Fore / Scale, 0.0);
	// The back is highest anywhere under the seat. These spots of the hide carry the rider: before, behind, left, right and between.
	double Top = -1.0;
	for (const double Y : {-16.0, 0.0, 16.0}) for (const double X : {-9.0, 0.0, 9.0})
	{
		const FAshHideSpot S = Hide.Out(Mid + FVector(X, Y, 0.0) / Scale, FVector::UpVector);
		if (!S.IsValid()) return;
		Top = FMath::Max(Top, S.Far * Scale);
		if (Under) Under->Add(S);
	}
	constexpr double kSeat = 11.0 + UAshSaddleComponent::kThick;  // from the skin to between the hip joints
	Seat.Up = float((Top + kSeat) / Scale);
	const FVector Hips = Mid * Scale + FVector(0.0, 0.0, Top + kSeat);
	// How far out it is at most between these heights below the hips, along the leg.
	const auto Wide = [&](double From, double To, double Ahead)
	{
		double Most = 0.0;
		for (double Z = From; Z <= To; Z += 6.0) for (const double Y : {-8.0, 0.0, 8.0}) for (const double Way : {-1.0, 1.0})
			Most = FMath::Max(Most, Hide.Out(FVector(0.0, Hips.Y - Ahead + Y, Hips.Z - Z) / Scale, FVector(Way, 0.0, 0.0)).Far * Scale);
		return Most;
	};
	Seat.KneeClear = float(Wide(16.0, 34.0, 22.0) + 9.5);
	// Not round the beast's own thighs: the feet hang before or above them.
	Seat.FootOut = FMath::Min(float(Wide(34.0, Seat.FootDown + 8.0, Seat.FootFore) + 9.0), Seat.KneeClear + 12.f);
	UE_LOG(LogTemp, Display, TEXT("Ride: back %.0f cm over the bone, %.0f wide at the knee, %.0f at the foot"), Top, Seat.KneeClear, Seat.FootOut);
}

void UAshRideComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UAshPoseComponent *B = Back.Get(), *R = Rider.Get();
	if (bRiding)
	{
		if (!B || !On.IsValid()) { GetOff(); return; }
		Carry(DeltaTime);
		// Their body is there only while seen from behind, and is built anew with other clothes.
		const UAshBehindComponent* Own = GetOwner()->FindComponentByClass<UAshBehindComponent>();
		R = Own ? Own->GetBody() : nullptr;
	}
	if (!B || !R || !B->GetSkinnedAsset()) return;
	// They sit on the hide itself, not on a bone of it: the skin over the back is moved by several, and the gap went wider and narrower at each step (the owner).
	if (Under.Num() != 9) return;
	TArray<FMatrix44f> By;
	Hide.Bones(B, By);
	FVector Was[5] = {}, Is[5] = {};  // the middle, before, behind, left, right
	for (int32 I = 0; I < 9; ++I)
	{
		const FVector A = Hide.Rest(Under[I]), N = Hide.Now(Under[I], By);
		const int32 Row = I / 3, Col = I % 3;
		Was[0] += A / 9.0; Is[0] += N / 9.0;
		if (Row != 1) { Was[Row == 0 ? 1 : 2] += A / 3.0; Is[Row == 0 ? 1 : 2] += N / 3.0; }
		if (Col != 1) { Was[Col == 0 ? 3 : 4] += A / 3.0; Is[Col == 0 ? 3 : 4] += N / 3.0; }
	}
	const FQuat Turned = FRotationMatrix::MakeFromXY(Is[1] - Is[2], Is[4] - Is[3]).ToQuat() * FRotationMatrix::MakeFromXY(Was[1] - Was[2], Was[4] - Was[3]).ToQuat().Inverse();
	const FVector Here = Is[0] + Turned.RotateVector(HipsAt - Was[0]);
	const FQuat Tilts = FQuat::Slerp(FQuat::Identity, Turned, Seat.Tilt);
	// Only the lean is softened; the place is the hide's own, or one hovers.
	const float Soft = Where.IsZero() ? 1.f : 1.f - FMath::Exp(-DeltaTime * 22.f);
	Where = Here;
	Leans = FQuat::Slerp(Leans, Tilts, Soft).GetNormalized();
	const FTransform To = B->GetComponentTransform();
	R->Seat = Seat;
	R->SetWorldLocationAndRotation(To.TransformPosition(Where), To.GetRotation() * Leans);
}

static TArray<FString> GMine;  // the keys of the player's mounts, the last one ridden first
static bool GResume = false;    // they sat on it when the game was saved
static double GPressed = -1.0;
static TWeakObjectPtr<UAshReferenceComponent> GAsked;
static TWeakObjectPtr<AActor> GComing;
static bool GToldOnce = false; // how it is called, since this game was begun or loaded
static int32 GTries = 0;       // from how many sides it has tried already
static bool GAgain = false;    // it is to come from another one: nobody has called
static float GComingFor = 0.f, GFoot = 0.f;  // GFoot: its origin over the ground

static TSet<FString> GFresh;
bool AshRide::IsMine(const UAshReferenceComponent* R) { return R && !GMine.IsEmpty() && GMine.Contains(R->Key()); }

void AshRide::SetMine(const UAshReferenceComponent* R)
{
	if (!R || !R->GetOwner()) return;
	if (!GMine.Contains(R->Key()) || GFresh.Contains(R->Key()))
	{
		GFresh.Remove(R->Key());
		GMine.AddUnique(R->Key());
		// Its bags are empty: what its kind has on it when it is hunted is not for the taking.
		if (UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(R)) Inv->InventoryOf(R) = ash::items::Inventory();
	}
	// It has no quarrel with anybody any more.
	if (UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>()) { C->StopCombat(); C->SetComponentTickEnabled(false); }
	if (UAshWanderComponent* W = R->GetOwner()->FindComponentByClass<UAshWanderComponent>()) {
		W->SetComponentTickEnabled(false);  // it waits where it is left
		// Standing, not as its model lies in the file: nobody else sets it going any more.
		if (UAshPoseComponent* Pose = R->GetOwner()->FindComponentByClass<UAshPoseComponent>(); Pose && !Pose->Playing()) if (UAshClip* Idle = Cast<UAshClip>(W->Idle)) Pose->Play(Idle, true);
	}
	UAshSaddleComponent::PutOn(R->GetOwner());
}

static AAshPlayerCharacter* RidePlayer(const UObject* Context)
{
	return Context ? Cast<AAshPlayerCharacter>(UGameplayStatics::GetPlayerPawn(Context, 0)) : nullptr;
}

bool AshRide::Riding(const UObject* Context) { const AAshPlayerCharacter* P = RidePlayer(Context); return P && P->IsRiding(); }

static TWeakObjectPtr<UAshRideComponent> GRider;

bool AshRide::Ridden(const AActor* Beast)
{
	const AAshPlayerCharacter* P = RidePlayer(Beast);
	return Beast && ((P && P->IsRiding() && P->Ride->On == Beast) || (GRider.IsValid() && GRider->On == Beast));
}

// Its origin over the ground as it stands, by its own feet. It was measured from where it happened to be, and one left in the air stayed there for good (the
// owner, 2 January 2027).
static float FootOf(const AActor* Beast)
{
	const UAshPoseComponent* Pose = Beast ? Beast->FindComponentByClass<UAshPoseComponent>() : nullptr;
	const UAshWanderComponent* W = Beast ? Beast->FindComponentByClass<UAshWanderComponent>() : nullptr;
	const UAshClip* Stands = W ? Cast<UAshClip>(W->Idle) : nullptr;
	FAshHide Hide;
	return Pose && Stands && Hide.Read(Pose) ? float(-Hide.Lowest(*Stands) * Pose->GetComponentScale().Z) : 0.f;
}

// On the ground under it, however far that is.
static bool SetDown(AActor* Beast)
{
	FHitResult G;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideDown), false, Beast);
	if (const AAshPlayerCharacter* P = RidePlayer(Beast)) Q.AddIgnoredActor(P);
	const FVector At = Beast->GetActorLocation();
	if (!Beast->GetWorld()->LineTraceSingleByChannel(G, At + FVector(0, 0, 120), At - FVector(0, 0, 3000), ECC_Visibility, Q)) return false;
	const double To = G.ImpactPoint.Z + FootOf(Beast);
	if (FMath::Abs(To - At.Z) < 1.0) return false;
	if (USceneComponent* Root = Beast->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	Beast->SetActorLocation(FVector(At.X, At.Y, To), false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

// Does this one fight for its rider? Those that attack on sight in the wild do; a guar does not (the owner, 2 January 2027).
static bool Fierce(const ash::esm::BaseObject* Kind) { return Kind && Kind->actor && Kind->actor->ai.fight >= 80; }
static bool Stands(const UObject* Context, const FString& Key)
{
	FString Rest, Id;
	const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(Context);
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	return D && Key.Split(TEXT("#"), &Rest, &Id, ESearchCase::IgnoreCase, ESearchDir::FromEnd) && Fierce(D->findBase(TCHAR_TO_UTF8(*Id)));
}

// It goes for who goes for its rider, near by, and is a mount again when that is over.
static bool Defends(AActor* Beast, const AAshPlayerCharacter& P)
{
	UAshCombatComponent* Mine = Beast->FindComponentByClass<UAshCombatComponent>();
	const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>();
	if (!Mine || !R || !Stands(Beast, R->Key())) return false;
	if (Mine->IsFighting() && Mine->GetTarget() && Mine->GetTarget() != &P) return true;
	UAshCombatComponent* Foe = nullptr;
	double Near = 2500.0;
	for (UAshCombatComponent* C : UAshCombatComponent::All(P.GetWorld()))
		if (C != Mine && !C->IsDead() && C->IsFighting() && C->GetTarget() == &P && C->GetOwner())
			if (const double Far = FVector::Dist(C->GetOwner()->GetActorLocation(), P.GetActorLocation()); Far < Near && FVector::Dist(Beast->GetActorLocation(), P.GetActorLocation()) < 3500.0) { Near = Far; Foe = C; }
	if (Foe)
	{
		if (GComing == Beast) GComing.Reset();
		if (UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>()) Pose->Rate = 1.f;
		Mine->SetComponentTickEnabled(true);
		Mine->StartCombat(Foe->GetOwner(), true);
		UE_LOG(LogTemp, Display, TEXT("Ride: it goes for %s"), *Foe->GetOwner()->GetActorNameOrLabel());
		return Mine->IsFighting();
	}
	if (Mine->IsComponentTickEnabled())  // over
	{
		AshRide::SetMine(R);
		if (UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>())
			if (const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>()) { Pose->Play(Cast<UAshClip>(W->Idle), true); Pose->Rate = 1.f; }
		if (P.Ride) P.Ride->Keep(Beast);
	}
	return false;
}

static int32 GAnswers = 0;
int32 AshRide::Answers() { return GAnswers; }

// Its own cry, from where it is, heard farther than such a cry is: one turns to it (the owner, 2 January 2027).
static void Reply(AActor* Beast, float After)
{
	if (!Beast) return;
	FTimerHandle Later;
	Beast->GetWorld()->GetTimerManager().SetTimer(Later, FTimerDelegate::CreateLambda([Weak = TWeakObjectPtr<AActor>(Beast)]()
	{
		const UAshSoundGenComponent* Gen = Weak.IsValid() ? Weak->FindComponentByClass<UAshSoundGenComponent>() : nullptr;
		USoundBase* Cry = nullptr;
		if (Gen) for (const EAshSoundGen Kind : {EAshSoundGen::Roar, EAshSoundGen::Moan, EAshSoundGen::Scream}) if (!Cry) Cry = Gen->SoundFor(Kind);
		if (!Cry) return;
		static TStrongObjectPtr<USoundAttenuation> Far;
		if (!Far.IsValid())
		{
			Far.Reset(NewObject<USoundAttenuation>());
			AshShapeFalloff(Far->Attenuation, 700.f, 6000.f);
		}
		++GAnswers;
		UGameplayStatics::SpawnSoundAttached(Cry, Weak->GetRootComponent(), NAME_None, FVector(0, 0, 80), EAttachLocation::KeepRelativeOffset, false, 1.f, UAshVoiceSubsystem::CryPitch(Weak.Get()), 0.f, Far.Get());
	}), After, false);
}

TArray<AshRide::FSpot> AshRide::Spots(const UObject* Context)
{
	TArray<FSpot> Out;
	const AAshPlayerCharacter* P = RidePlayer(Context);
	const UAshReferenceState* State = UAshReferenceState::Get(Context);
	const UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(Context);
	if (!P || !State || GMine.IsEmpty()) return Out;
	TMap<FString, const AActor*> Near;
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == P->GetWorld() && It->IsRegistered() && It->GetOwner() && !It->IsDisabled() && IsMine(*It)) Near.Add(It->Key(), It->GetOwner());
	for (const FString& Key : GMine)
	{
		const FAshPlacement* Known = State->Moved.Find(Key);
		const AActor* Here = Near.FindRef(Key);
		if ((!Known && !Here) || (Here && P->IsRiding() && P->Ride->On.Get() == Here)) continue;
		const UAshReferenceComponent* R = Here ? Here->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		const FString Kind = Inv ? Inv->DisplayName(R ? R->BaseId.ToString() : Known->BaseId) : FString(TEXT("mount"));
		const FVector At = Here ? FVector(Here->GetActorLocation().X, -Here->GetActorLocation().Y, Here->GetActorLocation().Z) / AshConvert::DefaultUnitScale : Known->Position;
		Out.Add({TEXT("Your ") + Kind.ToLower(), At, Key});
	}
	return Out;
}

FString AshRide::HowToCall()
{
	return AshPad::Active() ? FString(TEXT("To call it: hold LT and press the right stick.")) : FString::Printf(TEXT("To call it: press %s."), *AshOptions::KeyName(TEXT("Call your mount")));
}

bool AshRide::GetOff(const UObject* Context)
{
	AAshPlayerCharacter* P = RidePlayer(Context);
	if (!P || !P->IsRiding()) return false;
	P->Ride->GetOff();
	// Told when one first leaves it, each time one plays.
	if (!GToldOnce)
	{
		GToldOnce = true;
		if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(P)) M->Show(TEXT("It waits here. ") + HowToCall());
	}
	return true;
}

bool AshRide::GetOn(UAshReferenceComponent* R)
{
	AAshPlayerCharacter* P = RidePlayer(R);
	if (!P || !R) return false;
	if (!P->Ride)
	{
		P->Ride = NewObject<UAshRideComponent>(P, TEXT("Ride"));
		P->AddInstanceComponent(P->Ride);
		P->Ride->RegisterComponent();
	}
	if (!P->Ride->GetOn(R->GetOwner())) return false;
	if (P->IsRiding() && GMine.Remove(R->Key()) > 0) GMine.Insert(R->Key(), 0);
	if (GComing == R->GetOwner()) GComing.Reset();
	return true;
}

float AshRide::Room(const UAshReferenceComponent* R)
{
	const FString Id = R ? R->BaseId.ToString() : FString();
	return Id.Contains(TEXT("kagouti")) ? 100.f : Id.Contains(TEXT("alit")) ? 150.f : 400.f;
}

float AshRide::Carries(const UAshReferenceComponent* R)
{
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(R);
	float Sum = 0.f;
	if (Inv && R)
		for (const ash::items::ItemStack& S : Inv->InventoryOf(R).stacks())
			if (const ash::esm::BaseObject* B = Inv->ItemRecord(FString(UTF8_TO_TCHAR(S.id.c_str())))) Sum += (B->item ? B->item->weight : B->light ? B->light->weight : 0.f) * S.count;
	return Sum;
}

void AshRide::OpenBags(const UObject* Context, UAshReferenceComponent* R)
{
	if (UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(Context); Inv && R) Inv->OpenContainer(R);
}

bool AshRide::Press(const UObject* Context, float Reach)
{
	GPressed = -1.0;
	const AAshPlayerCharacter* P = RidePlayer(Context);
	UAshReferenceComponent* R = nullptr;
	if (P && P->IsRiding()) R = P->Ride->On.IsValid() ? P->Ride->On->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	else if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(Context); Sc && P) R = Sc->FindActivationTarget(Cast<APlayerController>(P->GetController()), Reach);
	if (!IsMine(R)) return false;
	GAsked = R;
	GPressed = P->GetWorld()->GetRealTimeSeconds();
	FTimerHandle Later;
	P->GetWorld()->GetTimerManager().SetTimer(Later, FTimerDelegate::CreateLambda([Weak = TWeakObjectPtr<const AAshPlayerCharacter>(P), When = GPressed]()
	{
		if (GPressed != When || !Weak.IsValid()) return;
		GPressed = -1.0;
		OpenBags(Weak.Get(), GAsked.Get());
	}), 0.35f, false);
	return true;
}

bool AshRide::Release(const UObject* Context)
{
	if (GPressed < 0.0) return false;
	GPressed = -1.0;
	if (!GetOff(Context)) if (UAshReferenceComponent* R = GAsked.Get()) GetOn(R);
	return true;
}

TArray<FString> AshRide::Keep(const UObject* Context)
{
	TArray<FString> Out = GMine;
	if (const AAshPlayerCharacter* P = RidePlayer(Context); P && P->IsRiding() && P->Ride->On.IsValid())
	{
		P->Ride->Keep(P->Ride->On.Get());
		Out.Add(TEXT("!rides"));
	}
	return Out;
}

void AshRide::Begin(const TArray<FString>& Kept)
{
	GMine = Kept;
	GResume = GMine.Remove(TEXT("!rides")) > 0;
	GComing.Reset();
	GToldOnce = false;
	GPressed = -1.0;
}

const TCHAR* const AshRide::kSaddle = TEXT("ash_saddle");
static TWeakObjectPtr<UAshReferenceComponent> GSaddling;

void AshRide::AddThings(ash::esm::WorldDatabase& Db)
{
	// It lies about folded, as a hide does: the original has no saddle.
	ash::esm::BaseObject S;
	S.type = ash::esm::BaseType::Misc;
	S.id = TCHAR_TO_UTF8(kSaddle);
	S.name = "Saddle";
	if (const ash::esm::BaseObject* Hide = Db.findItem("ingred_guar_hide_01")) { S.model = Hide->model; S.icon = Hide->icon; }
	S.item.emplace();
	S.item->weight = 12.f;
	S.item->value = 150;
	S.misc.emplace();
	Db.addOwn(std::move(S));
}

bool AshRide::Sells(const ash::esm::BaseObject* Who)
{
	if (!Who || !Who->actor || Who->actor->creature) return false;
	if (ash::esm::toLowerAscii(Who->actor->cls) == "herder") return true;
	// Farmers who keep guar: by Pelagiad, at Vos, Gnisis and Bal Isra.
	static const char* const Farmers[] = {"llovyn andus", "ulvil llothas", "abishpulu shand", "gaden folvyn"};
	for (const char* F : Farmers) if (ash::esm::toLowerAscii(Who->id) == F) return true;
	return false;
}

const TCHAR* const AshRide::kTopic = TEXT("beasts to ride");

// Who keeps beasts says how it is done; who meets travellers says where the next of them is. The words are ours.
void AshRide::AddTalk(ash::dialogue::DialogueDatabase& To)
{
	int32 Count = 0;
	const auto Say = [&](const char* Actor, const char* Class, const char* Cell, const char* Text, const char* Result = "")
	{
		ash::dialogue::Response R;
		R.id = "ash_ride_" + std::to_string(++Count);
		R.actor = Actor;
		R.cls = Class;
		R.cell = Cell;
		R.text = Text;
		R.result = Result;
		To.addOwn(TCHAR_TO_UTF8(kTopic), std::move(R));
	};
	static const char* const kHow = "You want to ride? Then begin with a guar. Mine are broken in and come with a saddle. A guar runs no faster than you do, but it does not tire, and it carries more than three men. "
		"If it is speed you want, you need a wild one: an alit, or a kagouti, if you are brave. Nobody sells you those. Buy a saddle from me and take it out to where they live. Keep the beast still, "
		"with a spell that paralyzes or calms it, or with your fists until it lies there. Then put the saddle on, quickly. The sick ones will not bear it. And once a beast is yours, call it, and it comes.";
	for (const char* Who : {"llovyn andus", "ulvil llothas", "abishpulu shand", "gaden folvyn"}) Say(Who, "", "", kHow);
	Say("", "Herder", "", kHow);
	struct FPlace { const char *Cell, *Text, *Result; };
	static const FPlace Places[] = {
		{"Seyda Neen", "Tired of walking already? Farmers and herders sell guar that carry a rider. The nearest I know of is Llovyn Andus. He keeps his just east of Pelagiad, north of here.", "ShowMap \"Pelagiad\""},
		{"Pelagiad", "You have not far to go for that. Llovyn Andus keeps guar a little east of town, and sells them saddled. Ask him how the wild ones are caught, too.", "ShowMap \"Pelagiad\""},
		{"Balmora", "There is no stable in Balmora. The herder Glonagoth at Hla Oad has guar, to the southwest, and Llovyn Andus by Pelagiad, to the south. They sell them saddled.", "ShowMap \"Hla Oad\""},
		{"Vivec", "Not in the cantons! But on the plantations just north of the city they herd guar, and Fevasa Saryon or Irvama Othrelas will sell you one that bears a saddle.", ""},
		{"Suran", "The plantations west of here have herders: Irvama Othrelas, and Fevasa Saryon further on. They sell guar that bear a saddle.", ""},
		{"Ald-ruhn", "Ask for Tuundir in the Ald Skar Inn. He is a herder, and sells guar that bear a saddle. Out here people ride wilder things as well, those who can catch them.", ""},
		{"Gnisis", "Abishpulu Shand keeps guar on his land here, and sells them saddled.", ""},
		{"Vos", "Ulvil Llothas has guar on his farm here. He will sell you one, with a saddle.", ""},
		{"Hla Oad", "Glonagoth herds guar right outside. He sells them saddled.", ""},
	};
	static const char* const Tellers[] = {"Publican", "Trader Service", "Trader", "Merchant", "Pawnbroker", "Caravaner", "Shipmaster", "Guild Guide", "Scout", "Hunter", "Commoner", "Farmer", "Guard"};
	for (const FPlace& P : Places) for (const char* T : Tellers) Say("", T, P.Cell, P.Text, P.Result);
	for (const char* T : Tellers)
		if (FCStringAnsi::Strcmp(T, "Guard") != 0 && FCStringAnsi::Strcmp(T, "Commoner") != 0)
			Say("", T, "", "People ride guar, if they can pay for one. Any herder sells them, and some farmers. There are herders by Hla Oad, in the plantations between Pelagiad and Suran, in Ald-ruhn, and in every camp of the Ashlanders. Ask one of them about the wild ones. They know how it is done.");
}

void AshRide::Give(const UObject* Context, const FString& Beast)
{
	UAshReferenceState* State = UAshReferenceState::Get(Context);
	if (!State) return;
	FAshPlacement P;
	P.BaseId = Beast.ToLower();
	P.Cell = TEXT("-9000,-9000");  // nowhere yet: it is called from there
	P.Origin = TEXT("made");
	P.RefNum = State->NextRefNum++;
	const FString Key = FString::Printf(TEXT("%s#%d#%s"), *P.Origin, P.RefNum, *P.BaseId);
	State->Moved.Add(Key, P);
	GMine.Insert(Key, 0);
	GFresh.Add(Key);
}

bool AshRide::CanSaddle(const UAshReferenceComponent* R, bool* bStill)
{
	if (bStill) *bStill = false;
	const AActor* A = R ? R->GetOwner() : nullptr;
	if (!A || R->IsDisabled() || IsMine(R)) return false;
	const FString Id = R->BaseId.ToString().ToLower();
	static const TCHAR* const Kinds[] = {TEXT("guar"), TEXT("guar_feral"), TEXT("kagouti"), TEXT("kagouti_mating"), TEXT("kagouti_hrk"), TEXT("alit")};
	bool bKind = false;
	for (const TCHAR* K : Kinds) bKind |= Id == K;
	const UAshCombatComponent* C = A->FindComponentByClass<UAshCombatComponent>();
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(R);
	if (!bKind || !C || C->IsDead() || !Inv || Inv->PlayerInventory().have(TCHAR_TO_UTF8(kSaddle)) < 1) return false;
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(R);
	const bool bHeld = A->CustomTimeDilation <= 0.01f || C->IsOut() || (Mg && Mg->HoldsPeace(R));
	if (bStill) *bStill = bHeld;
	return true;
}

bool AshRide::Saddle(UAshReferenceComponent* R)
{
	bool bStill = false;
	if (!CanSaddle(R, &bStill)) return false;
	const auto Say = [](const UObject* Context, const TCHAR* Words) { if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(Context)) M->Show(Words); return true; };
	if (!bStill) return Say(R, TEXT("It does not keep still for that."));
	if (GSaddling.IsValid()) return true;
	GSaddling = R;
	Say(R, TEXT("You put the saddle on."));
	FTimerHandle Later;
	R->GetWorld()->GetTimerManager().SetTimer(Later, FTimerDelegate::CreateLambda([Say]()
	{
		UAshReferenceComponent* B = GSaddling.Get();
		GSaddling.Reset();
		const AAshPlayerCharacter* P = RidePlayer(B);
		if (!B || !P) return;
		bool bHeld = false;
		const bool bCan = CanSaddle(B, &bHeld);
		if (!bCan || !bHeld || FVector::Dist(P->GetActorLocation(), B->GetOwner()->GetActorLocation()) > 450.0) { Say(P, TEXT("It has shaken the saddle off.")); return; }
		UAshInventorySubsystem::Get(P)->PlayerInventory().remove(TCHAR_TO_UTF8(kSaddle), 1);
		// Wild ones come and go by lists, and others take their place: from now on it is one of its own.
		const FVector At = B->GetOwner()->GetActorLocation();
		const float Faces = float(B->GetOwner()->GetActorRotation().Yaw);
		const FString Kind = B->BaseId.ToString();
		B->SetDisabled(true);
		Give(P, Kind);
		UAshReferenceState* State = UAshReferenceState::Get(P);
		FAshPlacement& To = State->Moved.FindChecked(GMine[0]);
		To.Position = FVector(At.X, -At.Y, At.Z) / AshConvert::DefaultUnitScale;
		To.Cell = FAshCellBuilder::CellLabel(P->GetWorld(), To.Position, false);
		FAshCellBuilder::Spawn(P->GetWorld(), GMine[0], To);
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
			if (It->GetWorld() == P->GetWorld() && It->IsRegistered() && It->GetOwner() && It->Key() == GMine[0]) { It->GetOwner()->SetActorRotation(FRotator(0.f, Faces, 0.f)); SetMine(*It); break; }
		Say(P, *(TEXT("It is yours. ") + HowToCall()));
	}), 2.5f, false);
	return true;
}

bool AshRide::Call(const UObject* Context)
{
	AAshPlayerCharacter* P = RidePlayer(Context);
	if (!P || P->IsRiding()) return false;
	UWorld* W = P->GetWorld();
	const auto Say = [Context](const TCHAR* Words) { if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(Context)) M->Show(Words); return false; };
	if (GMine.IsEmpty()) return Say(TEXT("You have no mount."));
	if (!GAgain) { GTries = 0; AshTone::Whistle(P->GetGameInstance()); }
	if (!FAshCellBuilder::IsExteriorUrl(W)) return Say(TEXT("It cannot hear you in here."));
	if (P->IsSwimming()) return Say(TEXT("Not from the water."));
	if (const UAshCombatSubsystem* C = UAshCombatSubsystem::Get(Context); C && C->AnyoneFighting() && !Stands(Context, GMine[0])) return Say(TEXT("It will not come while there is a fight."));
	UAshReferenceState* State = UAshReferenceState::Get(Context);
	if (!State) return false;
	const FVector Me = P->GetActorLocation();
	AActor* Beast = nullptr;
	for (TObjectIterator<UAshReferenceComponent> It; It && !Beast; ++It)
		if (It->GetWorld() == W && It->IsRegistered() && It->GetOwner() && !It->IsDisabled() && It->Key() == GMine[0]) Beast = It->GetOwner();
	if (Beast && FVector::Dist(Beast->GetActorLocation(), Me) < 350.0) { Reply(Beast, 0.95f); return true; }  // it is here
	if (!Beast || GAgain || FVector::Dist(Beast->GetActorLocation(), Me) > 4500.0)
	{
		const FAshPlacement* Known = State->Moved.Find(GMine[0]);
		if (!Known && !Beast) return Say(TEXT("It does not come."));
		// From out of sight, where there is ground it can stand on and a way to here.
		const float View = float(P->GetControlRotation().Yaw);
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideCall), false, P);
		TOptional<FVector> From;
		for (const float Far : {2600.f, 1900.f, 1200.f, 600.f})
			for (float Way : {180.f, 150.f, -150.f, 120.f, -120.f, 90.f, -90.f, 50.f, -50.f, 0.f})
			{
				if (From) break;
				Way += 75.f * GTries;
				const FVector At = Me + FRotator(0.f, View + Way, 0.f).Vector() * Far;
				FHitResult G, Wall;
				if (!W->LineTraceSingleByChannel(G, At + FVector(0, 0, 900), At - FVector(0, 0, 1500), ECC_Visibility, Q) || G.ImpactNormal.Z < 0.75f) continue;
				if (P->HasWater() && P->GetWaterLevel() - G.ImpactPoint.Z > 60.f) continue;
				if (FMath::Abs(G.ImpactPoint.Z - Me.Z) > Far * 0.45f) continue;
				if (W->OverlapBlockingTestByChannel(G.ImpactPoint + FVector(0, 0, 160), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(60.f, 120.f), Q)) continue;
				if (Far > 700.f && W->SweepSingleByChannel(Wall, G.ImpactPoint + FVector(0, 0, 170), Me + FVector(0, 0, 60), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(40.f), Q)) continue;
				From = G.ImpactPoint;
			}
		if (!From) return Say(TEXT("There is no way to you for it here."));
		FAshPlacement To;
		if (Known) To = *Known;
		else if (const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>()) { To.BaseId = R->BaseId.ToString(); To.Origin = R->Cell; To.RefNum = R->RefNum; }
		To.Position = FVector(From->X, -From->Y, From->Z) / AshConvert::DefaultUnitScale;
		To.Cell = FAshCellBuilder::CellLabel(W, To.Position, true);
		State->Moved.Add(GMine[0], To);
		if (Beast) Beast->Destroy();
		FAshCellBuilder::Spawn(W, GMine[0], To);
		Beast = nullptr;
		for (TObjectIterator<UAshReferenceComponent> It; It && !Beast; ++It)
			if (It->GetWorld() == W && It->IsRegistered() && It->GetOwner() && !It->GetOwner()->IsActorBeingDestroyed() && It->Key() == GMine[0]) Beast = It->GetOwner();
		if (!Beast) return Say(TEXT("It does not come."));
		SetMine(Beast->FindComponentByClass<UAshReferenceComponent>());
	}
	GComing = Beast;
	GComingFor = 0.f;
	if (!GAgain) Reply(Beast, 0.95f);  // (when the whistle has been heard)
	{
		GFoot = FootOf(Beast);
		if (USceneComponent* Root = Beast->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	}
	UE_LOG(LogTemp, Display, TEXT("Ride: %s comes, from %.0f m"), *GMine[0], FVector::Dist(Beast->GetActorLocation(), Me) / 100.0);
	return true;
}

void AshRide::Tick(AActor* Beast, float DeltaTime)
{
	AAshPlayerCharacter* P = RidePlayer(Beast);
	if (!P) return;
	if (GResume && !GMine.IsEmpty())
		if (UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>(); R && R->Key() == GMine[0] && P->GetWorld()->GetTimeSeconds() > 0.5)
		{
			GResume = false;
			if (FVector::Dist(Beast->GetActorLocation(), P->GetActorLocation()) < 600.0) GetOn(R);
		}
	// One that waits stands on the ground: land may come after it, and saves have some that hung in the air.
	static TMap<TWeakObjectPtr<AActor>, double> Looked;
	if (const double Now = P->GetWorld()->GetTimeSeconds(); !(P->IsRiding() && P->Ride->On == Beast))
		if (double& Last = Looked.FindOrAdd(Beast, -10.0); Now - Last > 1.0 || Now < Last) { Last = Now; if (!Defends(Beast, *P) && GComing != Beast) SetDown(Beast); }
	if (GComing != Beast) return;
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(Beast); Sc && Sc->IsMenuMode()) return;
	GComingFor += DeltaTime;
	const FVector At = Beast->GetActorLocation(), To = P->GetActorLocation() - At;
	UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>();
	UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>();
	if (To.Size2D() > 320.0 && GComingFor < 14.f && W && Pose)
	{
		// Straight here, a little aside of what stands in the way: the place it comes from was chosen for that. (By the paths laid for people it went round the
		// whole farm.)
		const float Made = FMath::Max(300.f, W->RunSpeed * float(Pose->GetComponentScale().Z)), Runs = Made * 1.25f;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideComes), false, Beast);
		Q.AddIgnoredActor(P);
		FVector Dir = To.GetSafeNormal2D();
		for (const float Aside : {0.f, 35.f, -35.f, 70.f, -70.f})
		{
			const FVector Try = Dir.RotateAngleAxis(Aside, FVector::UpVector);
			FHitResult Wall;
			if (Beast->GetWorld()->SweepSingleByChannel(Wall, At + FVector(0, 0, 130), At + FVector(0, 0, 130) + Try * 260.0, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(45.f), Q) && Wall.ImpactNormal.Z < 0.6f) continue;
			Dir = Try;
			break;
		}
		FVector Next = At + Dir * Runs * DeltaTime;
		FHitResult G;
		if (Beast->GetWorld()->LineTraceSingleByChannel(G, Next + FVector(0, 0, 200), Next - FVector(0, 0, 500), ECC_Visibility, Q)) Next.Z = FMath::FInterpTo(float(At.Z), float(G.ImpactPoint.Z) + GFoot, DeltaTime, 14.f);
		const float Yaw = float(Beast->GetActorRotation().Yaw), Want = float(Dir.Rotation().Yaw) + 90.f;
		Beast->SetActorLocationAndRotation(Next, FRotator(0.f, Yaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(Yaw, Want), -360.f * DeltaTime, 360.f * DeltaTime), 0.f));
		if (UAshClip* Run = Cast<UAshClip>(W->Run); Run && Pose->Playing() != Run) { Pose->Play(Run, true); Pose->Rate = Runs / Made; }
		return;
	}
	if (To.Size2D() > 700.0)  // something was in its way
	{
		const bool bMore = GTries < 2;
		UE_LOG(LogTemp, Display, TEXT("Ride: stuck %.0f m away, %s"), To.Size2D() / 100.0, bMore ? TEXT("tries from elsewhere") : TEXT("gives up"));
		if (bMore)
		{
			++GTries;
			TGuardValue<bool> Guard(GAgain, true);
			Call(P);
			return;
		}
		if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(P)) M->Show(TEXT("It finds no way to you. Try it from open ground."));
	}
	GComing.Reset();
	if (Pose && W) { Pose->Play(Cast<UAshClip>(W->Idle), true); Pose->Rate = 1.f; }
	if (P->Ride) P->Ride->Keep(Beast);
}

namespace
{
// How a beast carries. Run: cm a second; nought: as fast as the rider would run themselves.
struct FMount { float Run = 0.f, TurnSlow = 190.f, TurnFast = 95.f, Haste = 420.f; };
FMount MountOf(const AActor* Beast)
{
	FMount M;
	const UAshReferenceComponent* R = Beast ? Beast->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (R && R->BaseId.ToString().Contains(TEXT("kagouti"))) { M.Run = 1050.f; M.Haste = 700.f; }
	else if (R && R->BaseId.ToString().Contains(TEXT("alit"))) M.Run = 750.f;
	return M;
}
constexpr float kRideRadius = 48.f, kRideHalf = 125.f, kTooDeep = 110.f;  // cm
}

bool UAshRideComponent::GetOn(AActor* Beast)
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	if (!P || !Beast || bRiding) return false;
	const auto Say = [this](const TCHAR* Words) { if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(this)) M->Show(Words); return true; };
	if (!FAshCellBuilder::IsUnderSky(GetWorld())) return Say(TEXT("Not in here."));
	UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>();
	if (!Pose) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideRoom), false, P);
	Q.AddIgnoredActor(Beast);
	FHitResult G;
	const FVector At = Beast->GetActorLocation();
	if (!GetWorld()->LineTraceSingleByChannel(G, At + FVector(0, 0, 150), At - FVector(0, 0, 400), ECC_Visibility, Q)) return false;
	if (GetWorld()->OverlapBlockingTestByChannel(G.ImpactPoint + FVector(0, 0, kRideHalf + 30.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(kRideRadius, kRideHalf - 20.f), Q)) return Say(TEXT("There is no room to ride here."));
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this); C && C->IsWeaponReady()) C->ToggleWeapon();
	if (P->bIsCrouched) P->SetSneaking(false);
	On = Beast;
	Back = Pose;
	Foot = FootOf(Beast);
	Seat = SeatOf(Beast->FindComponentByClass<UAshReferenceComponent>() ? Beast->FindComponentByClass<UAshReferenceComponent>()->BaseId.ToString() : FString());
	TakeMeasure();
	Where = FVector::ZeroVector;
	Yaw = float(Beast->GetActorRotation().Yaw) - 90.f;
	Speed = Pitch = 0.f;
	if (UActorComponent* C = Beast->FindComponentByClass<UAshWanderComponent>()) C->SetComponentTickEnabled(false);
	if (UActorComponent* C = Beast->FindComponentByClass<UAshCombatComponent>()) C->SetComponentTickEnabled(false);
	Beast->SetActorEnableCollision(false);
	if (USceneComponent* Root = Beast->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	UCapsuleComponent* Body = P->GetCapsuleComponent();
	WasRadius = Body->GetUnscaledCapsuleRadius();
	WasHalf = Body->GetUnscaledCapsuleHalfHeight();
	Body->SetCapsuleSize(kRideRadius, kRideHalf);
	P->SetActorLocation(G.ImpactPoint + FVector(0, 0, kRideHalf + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
	P->GetCharacterMovement()->StopMovementImmediately();
	P->GetCharacterMovement()->MaxStepHeight = 60.f;
	// The eye over the seat as it is over the hips of who stands.
	const FReferenceSkeleton& Bones = Pose->GetSkinnedAsset()->GetRefSkeleton();
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	const float Hips = float((Rest.GetLocation().Z + Seat.Up) * Pose->GetComponentScale().Z + Foot);
	P->SetEye(Hips + 68.f - kRideHalf, 190.f);
	AddTickPrerequisiteComponent(Pose);
	AddTickPrerequisiteComponent(P->GetCharacterMovement());
	bRiding = true;
	bWasBehind = P->IsBehind();
	P->SetBehind(true);  // one wants to see it; the view can be changed as always
	UE_LOG(LogTemp, Display, TEXT("Ride: on %s, hips %.0f cm up"), *Beast->GetActorNameOrLabel(), Hips);
	return true;
}

void UAshRideComponent::GetOff()
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	if (!P || !bRiding) return;
	bRiding = false;
	AActor* Beast = On.Get();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (UAshPoseComponent* Pose = Back.Get()) RemoveTickPrerequisiteComponent(Pose);
	RemoveTickPrerequisiteComponent(P->GetCharacterMovement());
	// Beside it: to the left first, else wherever there is room.
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideOff), false, P);
	if (Beast) Q.AddIgnoredActor(Beast);
	FVector To = Feet;
	for (const float Way : {-90.f, 90.f, -135.f, 135.f, 180.f, 0.f})
	{
		const FVector Dir = FRotator(0.f, Yaw + Way, 0.f).Vector();
		const FVector Side = Feet + Dir * (FMath::Abs(Way) == 90.f ? 115.f : 230.f);
		FHitResult G, Wall;
		if (GetWorld()->SweepSingleByChannel(Wall, Feet + FVector(0, 0, 110), Side + FVector(0, 0, 110), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(28.f), Q)) continue;
		if (!GetWorld()->LineTraceSingleByChannel(G, Side + FVector(0, 0, 150), Side - FVector(0, 0, 200), ECC_Visibility, Q)) continue;
		if (GetWorld()->OverlapBlockingTestByChannel(G.ImpactPoint + FVector(0, 0, WasHalf + 6.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(WasRadius, WasHalf - 4.f), Q)) continue;
		To = G.ImpactPoint;
		break;
	}
	P->GetCapsuleComponent()->SetCapsuleSize(WasRadius, WasHalf);
	P->SetActorLocation(To + FVector(0, 0, WasHalf + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
	P->GetCharacterMovement()->StopMovementImmediately();
	P->GetCharacterMovement()->MaxStepHeight = 45.f;
	P->SetEye(75.f, 0.f);
	P->SetBehind(bWasBehind);
	if (const UAshBehindComponent* Own = P->FindComponentByClass<UAshBehindComponent>(); Own && Own->GetBody()) Own->GetBody()->Seat.Reset();
	if (Beast)
	{
		Beast->SetActorEnableCollision(true);
		Beast->SetActorRotation(FRotator(0.f, Yaw + 90.f, 0.f));
		SetDown(Beast);
		if (const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>(); W && Back.IsValid()) { Back->Play(Cast<UAshClip>(W->Idle), true); Back->Rate = 1.f; }
		Keep(Beast);
	}
	On.Reset();
	Back.Reset();
}

void UAshRideComponent::Keep(AActor* Beast) const
{
	const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>();
	UAshReferenceState* State = UAshReferenceState::Get(this);
	if (!R || !State) return;
	AAshWorldStreamer::Crossed(Beast);
	FAshPlacement Now;
	if (const FAshPlacement* Was = State->Moved.Find(R->Key())) Now = *Was;
	else { Now.BaseId = R->BaseId.ToString(); Now.Origin = R->Cell; Now.RefNum = R->RefNum; }
	const FVector At = Beast->GetActorLocation();
	Now.Position = FVector(At.X, -At.Y, At.Z) / AshConvert::DefaultUnitScale;
	Now.Cell = FAshCellBuilder::CellLabel(GetWorld(), Now.Position, true);
	State->Moved.Add(R->Key(), Now);
}

void UAshRideComponent::Steer(float DeltaTime, const FVector2D& In, bool bRun, float OwnRun)
{
	AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	AActor* Beast = On.Get();
	const UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this);
	if (!Beast || (C && (C->IsDown() || C->IsPlayerDead()))) { GetOff(); return; }
	UCharacterMovementComponent* M = P->GetCharacterMovement();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (P->HasWater() && P->GetWaterLevel() - Feet.Z > kTooDeep + 60.f) { GetOff(); return; }  // it does not swim with one on its back
	const FMount How = MountOf(Beast);
	const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>();
	const float Walk = W && W->WalkSpeed > 1.f ? W->WalkSpeed * 1.15f : 220.f;
	const float Top = bRun ? (How.Run > 0.f ? How.Run : OwnRun) : Walk;
	const float Push = FMath::Min(1.f, float(In.Size()));
	// It goes where its head points, and turns that towards where one wants to go: on the spot quickly, at a run in an arc.
	float Goal = 0.f;
	if (Push > 0.1f)
	{
		const float Want = float(P->GetControlRotation().Yaw) + FMath::RadiansToDegrees(FMath::Atan2(float(In.Y), float(In.X)));
		const float Off = FMath::FindDeltaAngleDegrees(Yaw, Want), Rate = FMath::GetMappedRangeValueClamped(FVector2f(150.f, 700.f), FVector2f(How.TurnSlow, How.TurnFast), Speed);
		Yaw = FRotator::NormalizeAxis(Yaw + FMath::Clamp(Off, -Rate * DeltaTime, Rate * DeltaTime));
		Goal = Top * Push * (FMath::Abs(Off) > 100.f ? 0.f : FMath::GetMappedRangeValueClamped(FVector2f(20.f, 100.f), FVector2f(1.f, 0.3f), FMath::Abs(Off)));
	}
	const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector();
	Said = FMath::Max(0.f, Said - DeltaTime);
	if (P->HasWater() && Goal > 0.f)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideWater), false, P);
		FHitResult G;
		const FVector Next = Feet + Ahead * (110.f + Speed * 0.35f);
		if (GetWorld()->LineTraceSingleByChannel(G, Next + FVector(0, 0, 250), Next - FVector(0, 0, 1500), ECC_Visibility, Q) && P->GetWaterLevel() - G.ImpactPoint.Z > kTooDeep)
		{
			Goal = 0.f;
			Speed = FMath::Min(Speed, 260.f);
			if (Said <= 0.f) { Said = 10.f; if (UAshMessageSubsystem* Words = UAshMessageSubsystem::Get(this)) Words->Show(TEXT("It will not go into deep water.")); }
		}
	}
	// What stopped one stops its legs as well.
	const float Real = float(M->Velocity.Size2D());
	if (Speed > 200.f && Real < Speed * 0.4f) Speed = FMath::FInterpTo(Speed, Real, DeltaTime, 10.f);
	Speed = FMath::FInterpConstantTo(Speed, Goal, DeltaTime, Goal > Speed ? How.Haste : 900.f);
	M->MaxWalkSpeed = FMath::Max(Speed, 1.f);
	M->MaxAcceleration = 6000.f;
	if (Speed > 5.f) P->AddMovementInput(Ahead, 1.f);
}

void UAshRideComponent::Carry(float DeltaTime)
{
	const AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	AActor* Beast = On.Get();
	UAshPoseComponent* Pose = Back.Get();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FQuat Turn(FRotator(0.f, Yaw + 90.f, 0.f));  // (it leans with the slope by itself: UAshPoseComponent::Lean)
	Beast->SetActorLocationAndRotation(Feet + FVector(0, 0, Foot), Turn, false, nullptr, ETeleportType::None);
	const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>();
	if (!W || !Pose) return;
	const float Real = float(P->GetVelocity().Size2D()), Size = float(Pose->GetComponentScale().Z);
	UAshClip *Gait = Cast<UAshClip>(W->Idle), *Walk = Cast<UAshClip>(W->Walk), *Run = Cast<UAshClip>(W->Run);
	float Rate = 1.f;
	if (Real > 25.f && Walk)
	{
		const bool bRuns = Run && Real > FMath::Lerp(W->WalkSpeed, W->RunSpeed, Pose->Playing() == Run ? 0.35f : 0.5f) * Size;
		Gait = bRuns ? Run : Walk;
		const float Made = (bRuns ? W->RunSpeed : W->WalkSpeed) * Size;
		Rate = Made > 1.f ? FMath::Clamp(Real / Made, 0.5f, 1.9f) : 1.f;
	}
	if (Gait && Pose->Playing() != Gait) Pose->Play(Gait, true);
	Pose->Rate = Rate;
	if ((CellIn -= DeltaTime) <= 0.f) { CellIn = 0.5f; AAshWorldStreamer::Crossed(Beast); }
}

static AActor* RideNearest(UWorld* W, const FString& Id)
{
	const APawn* P = UGameplayStatics::GetPlayerPawn(W, 0);
	AActor* Best = nullptr;
	for (TObjectIterator<UAshReferenceComponent> It; It && P; ++It)
		if (It->GetWorld() == W && It->IsRegistered() && It->GetOwner() && It->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase) && It->GetOwner()->FindComponentByClass<UAshPoseComponent>())
			if (!Best || FVector::DistSquared(It->GetOwner()->GetActorLocation(), P->GetActorLocation()) < FVector::DistSquared(Best->GetActorLocation(), P->GetActorLocation())) Best = It->GetOwner();
	return Best;
}

// Ash.Rider <person>, <beast>: the nearest of both, one on the other, neither with a will of their own. To look at.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderCmd(TEXT("Ash.Rider"), TEXT("Ash.Rider <person>, <beast>: put one on the other, to look at"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		FString Who, What;
		if (!W || !FString::Join(Args, TEXT(" ")).Split(TEXT(","), &Who, &What)) return;
		AActor *Person = RideNearest(W, Who.TrimStartAndEnd()), *Beast = RideNearest(W, What.TrimStartAndEnd());
		if (!Person || !Beast) { UE_LOG(LogTemp, Warning, TEXT("Ash.Rider: nobody of that name here")); return; }
		for (AActor* A : {Person, Beast})
		{
			if (UActorComponent* C = A->FindComponentByClass<UAshWanderComponent>()) C->SetComponentTickEnabled(false);
			if (UActorComponent* C = A->FindComponentByClass<UAshCombatComponent>()) C->SetComponentTickEnabled(false);
		}
		Person->SetActorEnableCollision(false);
		UAshSaddleComponent::PutOn(Beast);
		UAshRideComponent* R = NewObject<UAshRideComponent>(Person);
		Person->AddInstanceComponent(R);
		R->RegisterComponent();
		R->Mount(Beast);
		GRider = R;
	}));

// Ash.RiderGait idle|walk|run|left|right [speed]: what the beast does, on the spot.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderGaitCmd(TEXT("Ash.RiderGait"), TEXT("Ash.RiderGait idle|walk|run|left|right [speed]: what the beast under the rider does, on the spot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		AActor* A = GRider.IsValid() ? GRider->On.Get() : nullptr;
		const UAshWanderComponent* C = A ? A->FindComponentByClass<UAshWanderComponent>() : nullptr;
		UAshPoseComponent* Pose = A ? A->FindComponentByClass<UAshPoseComponent>() : nullptr;
		if (!C || !Pose || Args.IsEmpty()) return;
		UObject* Clip = Args[0] == TEXT("walk") ? C->Walk.Get() : Args[0] == TEXT("run") ? C->Run.Get() : Args[0] == TEXT("left") ? C->TurnLeft.Get() : Args[0] == TEXT("right") ? C->TurnRight.Get() : C->Idle.Get();
		Pose->Play(Cast<UAshClip>(Clip), true);
		Pose->Rate = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
	}));

// Ash.RiderSeat <name> <number> ...: one of the seat's measures.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderSeatCmd(TEXT("Ash.RiderSeat"), TEXT("Ash.RiderSeat <fore|up|footout|footfore|footdown|kneeout|kneefore|handout|handfore|handup|lean|tilt> <number> ...: how they sit"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (!GRider.IsValid()) return;
		FAshSeat& S = GRider->Seat;
		const TPair<const TCHAR*, float*> All[] = {{TEXT("fore"), &S.Fore}, {TEXT("up"), &S.Up}, {TEXT("footout"), &S.FootOut}, {TEXT("footfore"), &S.FootFore}, {TEXT("footdown"), &S.FootDown},
			{TEXT("kneeout"), &S.KneeOut}, {TEXT("kneefore"), &S.KneeFore}, {TEXT("kneeclear"), &S.KneeClear}, {TEXT("handout"), &S.HandOut}, {TEXT("handfore"), &S.HandFore}, {TEXT("handup"), &S.HandUp}, {TEXT("lean"), &S.Lean}, {TEXT("tilt"), &S.Tilt}};
		for (int32 I = 0; I + 1 < Args.Num(); I += 2)
			for (const auto& [Name, Value] : All) if (Args[I] == Name) *Value = FCString::Atof(*Args[I + 1]);
	}));

// Ash.Mine <beast>: the nearest of them is the player's from now on, and can be ridden. Until they can be bought and caught (docs/plan-mounts.md).
static FAutoConsoleCommandWithWorldAndArgs GAshMineCmd(TEXT("Ash.Mine"), TEXT("Ash.Mine <beast>: the nearest guar, kagouti or alit is yours to ride"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (const AActor* A = W ? RideNearest(W, FString::Join(Args, TEXT(" "))) : nullptr) AshRide::SetMine(A->FindComponentByClass<UAshReferenceComponent>());
	}));

// Ash.Mount [guar|kagouti|alit]: one of your own, before you.
static FAutoConsoleCommandWithWorldAndArgs GAshMountCmd(TEXT("Ash.Mount"), TEXT("Ash.Mount [guar|kagouti|alit]: one of your own stands before you"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		const FString Kind = Args.IsEmpty() ? TEXT("guar") : Args[0];
		GEngine->Exec(W, *FString::Printf(TEXT("Ash.Run PlaceAtPC \"%s\" 1 220 0"), *Kind));
		GEngine->Exec(W, *FString::Printf(TEXT("Ash.Mine %s"), *Kind));
	}));

// Ash.Wild [kagouti|alit|guar]: a wild one some way before you, to be caught.
static FAutoConsoleCommandWithWorldAndArgs GAshWildCmd(TEXT("Ash.Wild"), TEXT("Ash.Wild [kagouti|alit|guar]: a wild one ten metres before you, to catch"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (W) GEngine->Exec(W, *FString::Printf(TEXT("Ash.Run PlaceAtPC \"%s\" 1 760 0"), Args.IsEmpty() ? TEXT("kagouti") : *Args[0]));
	}));

// Ash.SaddleKit: a saddle, and what keeps a beast still.
static FAutoConsoleCommandWithWorldAndArgs GAshSaddleKitCmd(TEXT("Ash.SaddleKit"), TEXT("Ash.SaddleKit: a saddle, five scrolls each that hold a beast and make it obey, and the spells that calm and paralyze"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		for (const TCHAR* Line : {TEXT("Player->AddItem \"ash_saddle\" 1"), TEXT("Player->AddItem \"sc_psychicprison\" 5"), TEXT("Player->AddItem \"sc_lesserdomination\" 5"),
				TEXT("Player->AddSpell \"calm creature\""), TEXT("Player->AddSpell \"paralysis\"")})
			GEngine->Exec(W, *FString::Printf(TEXT("Ash.Run %s"), Line));
		if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(W)) M->Show(TEXT("A saddle, and scrolls and spells to keep a beast still."));
	}));

// Ash.Lift <cm>: who stands or rides here is so much higher at once (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshLiftCmd(TEXT("Ash.Lift"), TEXT("Ash.Lift <cm>: you, and what you ride, that much higher at once (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (APawn* P = UGameplayStatics::GetPlayerPawn(W, 0); P && Args.Num()) P->SetActorLocation(P->GetActorLocation() + FVector(0, 0, FCString::Atod(*Args[0])), false, nullptr, ETeleportType::TeleportPhysics);
	}));

// Ash.ToSlope <degrees>: to the nearest open ground that is about so steep (tests, pictures).
static FAutoConsoleCommandWithWorldAndArgs GAshToSlopeCmd(TEXT("Ash.ToSlope"), TEXT("Ash.ToSlope <degrees>: to the nearest open ground about so steep (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		APawn* P = UGameplayStatics::GetPlayerPawn(W, 0);
		if (!P || !Args.Num()) return;
		const double Want = FCString::Atod(*Args[0]);
		FCollisionQueryParams Q(NAME_None, false, P);
		const auto Ground = [&](const FVector2D& At, FHitResult& G) { return W->LineTraceSingleByChannel(G, FVector(At, P->GetActorLocation().Z + 4000), FVector(At, P->GetActorLocation().Z - 4000), ECC_Visibility, Q); };
		for (double Far = 300; Far < 9000; Far += 300)
			for (int32 I = 0; I < 24; ++I)
			{
				const FVector2D At = FVector2D(P->GetActorLocation()) + FVector2D(FMath::Cos(I * PI / 12), FMath::Sin(I * PI / 12)) * Far;
				FHitResult G, N;
				bool bEven = Ground(At, G);
				for (const FVector2D Off : {FVector2D(300, 0), FVector2D(-300, 0), FVector2D(0, 300), FVector2D(0, -300)}) bEven = bEven && Ground(At + Off, N) && (N.ImpactNormal | G.ImpactNormal) > 0.985;
				if (!bEven || FMath::Abs(FMath::RadiansToDegrees(FMath::Acos(G.ImpactNormal.Z)) - Want) > 4.0) continue;
				P->SetActorLocation(G.ImpactPoint + FVector(0, 0, 110), false, nullptr, ETeleportType::TeleportPhysics);
				return;
			}
		UE_LOG(LogTemp, Warning, TEXT("Ash.ToSlope: none near"));
	}));
