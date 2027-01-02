#include "AshCombatComponent.h"
#include "AshRide.h"
#include "AshSaddle.h"
#include "AshHold.h"
#include "AshLimp.h"
#include "AshPerks.h"
#include "AshDoors.h"
#include "AshSky.h"

#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshReference.h"
#include "AshCells.h"
#include "AshRefill.h"
#include "AshStray.h"
#include "AshVoice.h"
#include "AshWear.h"
#include "AshWerewolf.h"
#include "AshScripts.h"
#include "AshScripts.h"
#include "AshWanderComponent.h"

#include "AshActors.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectIterator.h"

#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/magic/Magic.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCombat, Log, All);

namespace
{
FString CombatUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

const ash::esm::WorldDatabase* CombatDb(const UObject* Ctx)
{
	const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
	const UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	const UAshScriptSubsystem* S = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return S ? S->World() : nullptr;
}

APawn* PlayerPawn(const UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}
}  // namespace

UAshCombatComponent::UAshCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.f;
}

TArray<UAshCombatComponent*> UAshCombatComponent::All(const UWorld* World)
{
	TArray<UAshCombatComponent*> Out;
	for (TObjectIterator<UAshCombatComponent> It; It; ++It)
		if (It->GetWorld() == World && It->GetOwner() && It->HasBegunPlay()) Out.Add(*It);
	return Out;
}

namespace
{
// Original units to cm, and the fastest a flyer or fish may close (the player sprints at 750).
constexpr float kActorUnit = 1.32f, FlyerTop = 650.f;

float CombatNow(const UObject* Context)
{
	const UWorld* W = Context->GetWorld();
	const UAshClockSubsystem* Clock = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshClockSubsystem>() : nullptr;
	return Clock ? Clock->GetDay() * 24.f + Clock->GetHour() : 0.f;
}
}  // namespace

void UAshCombatComponent::BeginPlay()
{
	Super::BeginPlay();
	AActor* Owner = GetOwner();
	Mesh = Owner ? Owner->FindComponentByClass<USkinnedMeshComponent>() : nullptr;
	Ref = Owner ? Owner->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	Placed = Ref && !Ref->PutAt.Equals(FTransform::Identity) ? Ref->PutAt : Owner->GetActorTransform();
	// Actors killed earlier stay dead when the cell loads again (UAshReferenceState), until those who come back are due.
	if (Ref)
		if (UAshReferenceState* RS = UAshReferenceState::Get(this))
			if (RespawnDue()) ForgetDeath(*RS);
	// And some are dead from the start: the data gives them no health at all (the taxman, Ralen Hlaalo, every "Corpse").
	const ash::esm::WorldDatabase* D = Ref ? CombatDb(this) : nullptr;
	const ash::esm::BaseObject* B = D ? D->findBase(TCHAR_TO_UTF8(*Ref->BaseId.ToString())) : nullptr;
	const bool bNeverLived = B && B->type == ash::esm::BaseType::Npc && B->actor && B->actor->stats.size == 52 && B->actor->stats.health == 0;
	if (Ref)
		if (const UAshReferenceState* RS = UAshReferenceState::Get(this); RS && (RS->Dead.Contains(Ref->Key()) || (bNeverLived && !RS->Health.Contains(Ref->Key()))))
		{
			bDead = true;
			State = EState::Dead;
			SetWanderActive(false);
			if (const FTransform* Lies = RS->Posed.Find(Ref->Key())) Owner->SetActorTransform(*Lies);  // where they fell
			for (int32 I = 0; I < Deaths.Num(); ++I) if (RS->Flags.Contains(FellFlag(I))) Death = Deaths[I];  // and as they fell (B-094)
			if (Mesh && Death) { AshAnim::Play(Mesh, Death, false); AshAnim::SeekEnd(Mesh, Death); }
			if (UCapsuleComponent* Cap = Owner->FindComponentByClass<UCapsuleComponent>()) Cap->SetCollisionResponseToAllChannels(ECR_Ignore);  // walked over, but still found by activation (bounds)
		}
	// Ticks slowly at peace (hostile scans), every frame while fighting.
	SetComponentTickInterval(0.25f);
}

// Whom the data brings back and after how long: AshRefill, spec/world.md.
bool UAshCombatComponent::RespawnDue() const
{
	return Ref && GetWorld() && AshRefill::Due(GetWorld()->GetGameInstance(), Ref->Key()) == AshRefill::EDue::Returns;
}

FString UAshCombatComponent::FellFlag(int32 How) const { return FString::Printf(TEXT("fell|%s|%d"), Ref ? *Ref->Key() : TEXT(""), How); }

void UAshCombatComponent::ForgetDeath(UAshReferenceState& RS)
{
	for (int32 I = 0; I < Deaths.Num(); ++I) RS.Flags.Remove(FellFlag(I));
	RS.Dead.Remove(Ref->Key());
	RS.Health.Remove(Ref->Key());
	RS.DiedAt.Remove(Ref->Key());
	RS.Posed.Remove(Ref->Key());
	RS.Slack.Remove(Ref->Key());
	AshStray::Forget(RS, Ref->Key());
	if (UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this)) Inv->ForgetHolder(Ref->Key());
	UE_LOG(LogAshCombat, Display, TEXT("%s is back"), *Ref->BaseId.ToString());
}

// A body whose time is up in a cell the player is still in: gone, and whoever is due where the data puts them. Never while the player
// could be watching either spot (a search is a window, and windows stop the clock). The summoned leave no body, watched or not.
void UAshCombatComponent::TryReturn()
{
	UAshReferenceState* RS = UAshReferenceState::Get(this);
	const APawn* P = PlayerPawn(GetWorld());
	if (!RS || !P || !Ref) return;
	UGameInstance* GI = GetWorld()->GetGameInstance();
	const FString Key = Ref->Key();
	const AshRefill::EDue What = AshRefill::Due(GI, Key);
	if (What == AshRefill::EDue::Nothing) return;
	if (!AshRefill::IsSummoned(Key) && Mesh->WasRecentlyRendered(1.f)) return;
	if (What == AshRefill::EDue::Goes)
	{
		if (!AshRefill::IsSummoned(Key) && FVector::Dist(P->GetActorLocation(), GetOwner()->GetActorLocation()) < 2000.f && CanSee(P)) return;
		AshRefill::Clear(GI, Key);
		GetOwner()->Destroy();
		return;
	}
	if (FVector::Dist(P->GetActorLocation(), Placed.GetLocation()) < 2000.f && CanSee(P)) return;
	if (What == AshRefill::EDue::Another)
	{
		const FString Cell = Ref->Cell;
		const int32 Num = Ref->RefNum;
		UWorld* W = GetWorld();
		GetOwner()->Destroy();
		FAshCellBuilder::BuildAgain(W, Cell, Num);  // the list is settled as it is read
		return;
	}
	ForgetDeath(*RS);
	GetOwner()->SetActorTransform(Placed);
	Stats.Reset();
	bWeaponChosen = false;
	bOut = bKnockedOut = bWasHit = bStruckFirst = bBegan = false;
	FriendHits = 0;
	Resurrect();
	AshDress(GetOwner());  // in their own clothes again
}

void UAshCombatComponent::BuildStats()
{
	if (Stats.IsValid()) return;
	Stats = MakeShared<ash::combat::Stats>();
	const ash::esm::WorldDatabase* D = CombatDb(this);
	const ash::esm::BaseObject* B = D && Ref ? D->findBase(TCHAR_TO_UTF8(*Ref->BaseId.ToString())) : nullptr;
	if (B) *Stats = ash::combat::statsFor(*D, *B);
	// Health carried over from an earlier visit (wounds stay, I).
	if (Ref)
		if (const UAshReferenceState* RS = UAshReferenceState::Get(this))
			if (const float* H = RS->Health.Find(Ref->Key())) Stats->health = *H;
	// And what scripts changed.
	if (Ref)
		if (const UAshReferenceState* RS = UAshReferenceState::Get(this))
			if (const TMap<FString, float>* Changed = RS->StatChanges.Find(Ref->Key()))
			{
				const TGuardValue<bool> Quiet(bRestoring, true);
				for (const auto& [Stat, Value] : *Changed) SetStatValue(Stat, Value);
			}
}

ash::combat::Stats& UAshCombatComponent::GetStats()
{
	BuildStats();
	return *Stats;
}

float UAshCombatComponent::Health() { return GetStats().health; }
float UAshCombatComponent::MaxHealth() { return GetStats().maxHealth; }

const FString& UAshCombatComponent::WeaponId()
{
	if (bWeaponChosen) return Weapon;
	bWeaponChosen = true;
	if (!UsesWeapons() || !Ref) return Weapon;
	// The melee weapon that does most in this actor's hands: its best attack, weighed by the skill with it (I).
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	const ash::esm::WorldDatabase* D = CombatDb(this);
	if (!Inv || !D) return Weapon;
	BuildStats();
	float Best = 0.f;
	for (const ash::items::ItemStack& S : Inv->InventoryOf(Ref).stacks())
	{
		const ash::esm::BaseObject* W = D->findItem(S.id);
		if (!W || !W->weapon || ash::combat::isRanged(W) || AshWear::Condition(GetWorld()->GetGameInstance(), CombatUtf8(S.id)) <= 0.f) continue;
		const ash::esm::WeaponData& WD = *W->weapon;
		const int32 Skill = ash::combat::weaponSkill(W);
		const float Practised = Stats.IsValid() && Skill >= 0 && Skill < ash::character::kSkillCount ? float(Stats->skills[Skill]) : 50.f;
		const float M = float(FMath::Max3(WD.chop[1], WD.slash[1], WD.thrust[1])) * (0.5f + Practised / 100.f);
		if (M > Best) { Best = M; Weapon = CombatUtf8(S.id); }
	}
	return Weapon;
}

bool UAshCombatComponent::RangedChoice(FString& OutLauncher, FString& OutAmmo)
{
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	const ash::esm::WorldDatabase* D = CombatDb(this);
	if (!UsesWeapons() || !Ref || !Inv || !D) return false;
	FString Bow, Crossbow, Thrown, Arrow, Bolt;
	for (const ash::items::ItemStack& S : Inv->InventoryOf(Ref).stacks())
	{
		const ash::esm::BaseObject* W = D->findItem(S.id);
		if (!W || !W->weapon || S.count <= 0) continue;
		switch (W->weapon->type)
		{
		case 9: Bow = CombatUtf8(S.id); break;
		case 10: Crossbow = CombatUtf8(S.id); break;
		case 11: Thrown = CombatUtf8(S.id); break;
		case 12: Arrow = CombatUtf8(S.id); break;
		case 13: Bolt = CombatUtf8(S.id); break;
		default: break;
		}
	}
	if (!Bow.IsEmpty() && !Arrow.IsEmpty()) { OutLauncher = Bow; OutAmmo = Arrow; return true; }
	if (!Crossbow.IsEmpty() && !Bolt.IsEmpty()) { OutLauncher = Crossbow; OutAmmo = Bolt; return true; }
	if (!Thrown.IsEmpty()) { OutLauncher = Thrown; OutAmmo.Reset(); return true; }
	return false;
}

void UAshCombatComponent::DrinkWhenHurt()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextDrink || bCreature || !Ref || !Stats.IsValid()) return;
	NextDrink = Now + 1.0;  // looked at once a second
	const bool bHurt = Stats->health < 0.35f * Stats->maxHealth, bSpent = Stats->maxMagicka > 20.f && Stats->magicka < 0.2f * Stats->maxMagicka, bTired = Stats->fatigue < 0.2f * Stats->maxFatigue;
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	const ash::esm::WorldDatabase* D = CombatDb(this);
	if (!Inv || !Mg || !D) return;
	for (const ash::items::ItemStack& Stack : Inv->InventoryOf(Ref).stacks())
	{
		const ash::esm::BaseObject* B = D->findItem(Stack.id);
		if (!B || !B->potion || Stack.count <= 0) continue;
		// What they need; and in a fight whatever makes them better, once each.
		bool bHelps = false;
		for (const ash::esm::MagicEffect& E : B->potion->effects)
			bHelps |= (E.effect == 75 && bHurt) || (E.effect == 76 && bSpent) || (E.effect == 77 && bTired);
		if (!bHelps && Mg->UseOf(B->potion->effects, Stack.id, this, 1e6f) != 3) continue;
		const std::string Id = Stack.id;
		NextDrink = Now + 6.0;  // one at a time, while they last
		Mg->ActorDrinks(Ref, B->potion->effects, CombatUtf8(Id));
		Inv->InventoryOf(Ref).remove(Id, 1);
		UE_LOG(LogAshCombat, Display, TEXT("%s drinks %s"), *GetOwner()->GetActorNameOrLabel(), *CombatUtf8(Id));
		return;
	}
}

void UAshCombatComponent::DropLostWeapon()
{
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	if (!WeaponMesh || !Inv || !Ref || Inv->InventoryOf(Ref).count(TCHAR_TO_UTF8(*InHand)) > 0) return;
	WeaponMesh->DestroyComponent();
	WeaponMesh = nullptr;
}

void UAshCombatComponent::ShowWeapon()
{
	if (WeaponMesh || !Mesh || !UsesWeapons()) return;
	const ash::esm::WorldDatabase* D = CombatDb(this);
	InHand = bShooting && !Launcher.IsEmpty() ? Launcher : WeaponId();
	const FString& Id = InHand;
	const ash::esm::BaseObject* W = D && !Id.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Id)) : nullptr;
	if (!W) return;
	UStaticMesh* SM = AshBow::Mesh(this, *W);
	const FName Bone(TEXT("Weapon Bone"));
	if (!SM || Mesh->GetBoneIndex(Bone) == INDEX_NONE) return;
	WeaponMesh = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("HeldWeapon"));
	WeaponMesh->SetStaticMesh(SM);
	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WeaponMesh->SetupAttachment(Mesh, Bone);
	WeaponMesh->RegisterComponent();
}

void UAshCombatComponent::Nock()
{
	const ash::esm::WorldDatabase* D = bShooting && !bDead && WeaponMesh && InHand == Launcher ? CombatDb(this) : nullptr;
	const ash::esm::BaseObject* Bow = D ? D->findItem(TCHAR_TO_UTF8(*Launcher)) : nullptr;
	Nocked.Update(Bow ? WeaponMesh.Get() : nullptr, Bow, Bow && !Missile.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Missile)) : nullptr, Cast<UAshPoseComponent>(Mesh));
}

void UAshCombatComponent::SetWanderActive(bool bActive)
{
	UAshWanderComponent* W = GetOwner() ? GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr;
	if (!W) return;
	if (bActive) W->Resume();
	else W->SetComponentTickEnabled(false);
}

void UAshCombatComponent::Play(UObject* Anim, bool bLoop)
{
	if (!Mesh || !Anim) return;
	if (Anim == Playing && bLoop) return;
	Playing = Anim;
	AshAnim::Play(Mesh, Anim, bLoop);
	if (UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh); Pose && Anim == MoveClip()) Pose->Rate = PaceRate;
}

// A person runs as fast as the game's own rules make them, and so does a flyer (its clip covers far more ground).
// Creatures on the ground and fish go at their clip's pace; fish and flyers no faster than the player can.
void UAshCombatComponent::SetPace()
{
	const UAshWanderComponent* Wc = GetOwner()->FindComponentByClass<UAshWanderComponent>();
	const float Scale = float(GetOwner()->GetActorScale3D().Z);
	const float Clip = (Run ? RunSpeed : (Wc ? Wc->WalkSpeed : 150.f)) * Scale;
	Pace = Clip;
	if (const ash::esm::WorldDatabase* D = CombatDb(this))
	{
		const int32 Speed = Stats->attributes[ash::character::Speed];
		if (!bCreature) Pace = ash::combat::runSpeed(*D, Speed, Stats->skills[8]) * kActorUnit;
		else if (bFlies) Pace = FMath::Min(ash::combat::flySpeed(*D, Speed) * kActorUnit, FlyerTop);
		else if (bSwims) Pace = FMath::Min(Clip, FlyerTop);
	}
	if (bLaden) Pace = FMath::Min(Pace, (Wc ? Wc->WalkSpeed : 150.f) * Scale);  // as the player: no running
	PaceRate = Clip > 1.f ? FMath::Clamp(Pace / Clip, 0.5f, 2.f) : 1.f;
}

TOptional<float> UAshCombatComponent::GroundBelow(const FVector& At) const
{
	FHitResult TraceHit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshCombatGround), false, GetOwner());
	if (const APawn* P = PlayerPawn(GetWorld())) Params.AddIgnoredActor(P);
	const FVector From(At.X, At.Y, At.Z + 150.f), To(At.X, At.Y, At.Z - 600.f);
	if (GetWorld()->LineTraceSingleByChannel(TraceHit, From, To, ECC_Visibility, Params)) { GroundUpright = float(TraceHit.ImpactNormal.Z); return float(TraceHit.ImpactPoint.Z); }
	return {};
}

void UAshCombatComponent::Face(const FVector& Where, float DeltaTime, float Rate)
{
	AActor* Owner = GetOwner();
	FVector To = Where - Owner->GetActorLocation();
	To.Z = 0.f;
	if (To.IsNearlyZero()) return;
	const float Want = float(To.Rotation().Yaw) + ForwardYawOffset;
	const float Yaw = float(Owner->GetActorRotation().Yaw);
	const float Delta = FMath::FindDeltaAngleDegrees(Yaw, Want);
	// The turn gathers and slows instead of starting and stopping dead.
	Turning = FMath::FInterpConstantTo(Turning, FMath::Clamp(Delta * 9.f, -Rate, Rate), DeltaTime, Rate * 6.f);
	const float Step = FMath::Clamp(Turning * DeltaTime, -FMath::Abs(Delta), FMath::Abs(Delta));
	Owner->SetActorRotation(FRotator(0.f, Yaw + Step, 0.f));
}

// How long and wide a beast is, by its joints: the boxes of the models have much air in them.
void UAshCombatComponent::MeasureBody()
{
	const UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh);
	FAshLimpBody Joints;
	if (!bCreature || Snout > 0.f || !Pose || !Pose->bPosed || !Joints.Begin(*Pose)) return;
	const FBox Box = Joints.Extent(*Pose);
	Snout = FMath::Max(20.f, float(-Box.Min.Y) + 10.f);
	Girth = float(Box.GetExtent().X) * 0.8f;  // (wings and claws give way)
	// The joints end where a beak and horns begin, and a bite goes further still (the owner, 2 January 2027: a clannfear stood in one's face).
	const float Size = FMath::Max(0.01f, float(Pose->GetComponentScale().Y));
	FAshHide Hide;
	if (Hide.Read(Pose))
		for (const TObjectPtr<UObject>& A : Attacks)
			if (const UAshClip* Clip = Cast<UAshClip>(A))
			{
				Beak = FMath::Max(Beak, float(Hide.Ahead(*Clip, 0.f, 0.f, 45.0 / Size)) * Size);
				Lunge = FMath::Max(Lunge, float(Hide.Ahead(*Clip, 0.f, Clip->Length, 45.0 / Size)) * Size);
			}
	UE_LOG(LogAshCombat, Display, TEXT("%s reaches %.0f cm ahead, %.0f to each side; its hide %.0f, %.0f as it strikes; strikes from %.0f"), *GetOwner()->GetActorNameOrLabel(), Snout, Girth, Beak, Lunge, Reach());

}

FVector UAshCombatComponent::Nearest(const FVector& From) const
{
	FVector Origin, Extent;
	GetOwner()->GetActorBounds(true, Origin, Extent);
	const FVector Shell = FBox(Origin - Extent, Origin + Extent).GetClosestPointTo(From);
	if (Beak <= 0.f || !Mesh) return Shell;
	// One that stands off by the length of its head is hit on the head: blows went by its middle, and no sword reached it.
	const FVector Ahead = -Mesh->GetComponentQuat().GetAxisY().GetSafeNormal2D();
	const FVector Middle(GetOwner()->GetActorLocation().X, GetOwner()->GetActorLocation().Y, Origin.Z);
	const FVector Along = FMath::ClosestPointOnSegment(From, Middle, Middle + Ahead * Beak);
	return FVector::DistSquared(From, Along) < FVector::DistSquared(From, Shell) ? Along : Shell;
}

static constexpr float kWhoIsBitten = 34.f + 22.f;  // cm: half a person, and a little air

float UAshCombatComponent::Reach() const
{
	const ash::esm::WorldDatabase* D = CombatDb(this);
	const ash::esm::BaseObject* W = D && !Weapon.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Weapon)) : nullptr;
	const float R = W && W->weapon ? W->weapon->reach : 1.f;
	const float Scale = GetOwner() ? float(GetOwner()->GetActorScale3D().X) : 1.f;
	// A long beast strikes with its head: it halts at four fifths of this, and by then its head must not be in whom it bites (the owner, 31 December:
	// one saw a nix-hound from inside).
	const float Bites = Snout > 0.f ? FMath::Min((Snout + kWhoIsBitten) / 0.8f, 340.f) : 0.f;
	// What is low and short has neither arms nor a neck to make up for it: it comes close. A scrib struck from a metre away. (Rats and mudcrabs are longer than one thinks: 0.9 and 1.5 m before their middle.)
	if (bCreature && !bFlies && !bSwims && Weapon.IsEmpty() && Snout > 0.f && Snout < 60.f && BodyTop > 0.f && BodyTop < 80.f) return FMath::Max(Bites, 105.f);
	// The joints are not all of it: standing, its hide keeps some air before whom it fights, and as it strikes it comes to their skin and not through it.
	const float Shown = Lunge > 0.f ? FMath::Min(FMath::Max((Beak + 70.f) / 0.8f, (Lunge + 30.f) / 0.85f), 340.f) : 0.f;
	return FMath::Max3(Bites, Shown, ReachBase * R * FMath::Max(1.f, Scale));
}

bool UAshCombatComponent::CanSee(const AActor* Who) const
{
	if (!Who) return false;
	// From their eyes to the other's chest. It went from the hips, and a shopkeeper saw nothing over the counter (the owner, 1 January 2027).
	const auto Up = [](const UAshCombatComponent& Of, float Person) { return Of.bCreature ? Of.BodyTop > 0.f ? FMath::Clamp(Of.BodyTop * 0.8f, 25.f, 300.f) : 60.f : Person * float(Of.GetOwner()->GetActorScale3D().Z); };
	const UAshCombatComponent* Other = Who->FindComponentByClass<UAshCombatComponent>();
	const FVector From = GetOwner()->GetActorLocation() + FVector(0, 0, Up(*this, 155.f));
	const FVector To = Who->GetActorLocation() + FVector(0, 0, Other ? Up(*Other, 115.f) : 40.f);  // the player's place is in their middle
	FHitResult TraceHit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshCombatSight), false, GetOwner());
	Q.AddIgnoredActor(Who);
	return !GetWorld()->LineTraceSingleByChannel(TraceHit, From, To, ECC_Visibility, Q);
}

void UAshCombatComponent::StartCombat(AActor* Who, bool bOrdered)
{
	if (bDead || !Who || Who == GetOwner()) return;
	if (const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this); Mg && State == EState::Peace && !bOrdered && Mg->HoldsPeace(Ref)) return;  // calmed, or under command
	bToldTo |= bOrdered;
	KnownTime = StoodSince = GetWorld()->GetTimeSeconds();
	KnownAt = Who->GetActorLocation();
	SearchFor = -1.f;
	BuildStats();
	Target = Who;
	if (State == EState::Peace)
	{
		bAggressor = true;  // until somebody knows better (TakeHit, AshAid)
		// Whoever goes for the player unprovoked can be killed without it being murder; a guard never can.
		if (const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this); Who == PlayerPawn(GetWorld()) && !bStruckFirst && !(Cb && Ref && Cb->IsGuard(*Ref))) bBegan = true;
		UE_LOG(LogAshCombat, Display, TEXT("%s fights %s (health %.0f/%.0f, weapon %s)"), *GetOwner()->GetActorNameOrLabel(),
			*Who->GetActorNameOrLabel(), Stats->health, Stats->maxHealth, WeaponId().IsEmpty() ? TEXT("none") : *WeaponId());
		SetWanderActive(false);
		ShowWeapon();
		SetPace();
		if (UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh)) Pose->Gait = Cast<UAshClip>(MoveClip());
		MeasureBody();
		UE_LOG(LogAshCombat, Display, TEXT("%s runs at %.0f cm/s"), *GetOwner()->GetActorNameOrLabel(), Pace);
		State = EState::Chase;
		// They draw first (or raise their fists), which takes as long as the movement.
		const int32 Held = bAfloat || bCreature ? -1 : Grip();
		if (SheatheFor <= 0.f && Draws.IsValidIndex(Held) && Draws[Held])
		{
			State = EState::Draw;
			Timer = FMath::Min(AshAnim::Length(Draws[Held]), 1.2f);
			Playing = nullptr;
			Play(Draws[Held], false);
			if (WeaponMesh) WeaponMesh->SetVisibility(false);
			++Drawn;
		}
		else if (WeaponMesh) WeaponMesh->SetVisibility(true);
		SheatheFor = 0.f;
		const AActor* Owner = GetOwner();
		if (const TOptional<float> G = GroundBelow(Owner->GetActorLocation()); G && !bAfloat) { FootOffset = float(Owner->GetActorLocation().Z) - *G; bFootMeasured = true; }
		// Whoever follows them by their AI package (a crew, a bodyguard) takes their side.
		for (UAshCombatComponent* C : All(GetWorld()))
			if (C != this && C->GetOwner() != Who && !C->IsDead() && !C->IsFighting() && !C->LetItBe())
				if (const UAshWanderComponent* Wc = C->GetOwner()->FindComponentByClass<UAshWanderComponent>(); Wc && Wc->Follows(Owner)) { C->StartCombat(Who); C->Defends(); }
	}
	SetComponentTickInterval(0.f);
}

int32 UAshCombatComponent::FriendlyHits() const { return IsFighting() && Target.Get() == PlayerPawn(GetWorld()) ? 0 : FriendHits; }

void UAshCombatComponent::Demoralize(AActor* From)
{
	if (bDead) return;
	if (State == EState::Peace) StartCombat(From);
	if (State != EState::Peace) { State = EState::Flee; FledFor = 0.f; LurkFor = -1.f; Playing = nullptr; }
}

void UAshCombatComponent::Rally()
{
	// Negative: will not turn to flight again this fight.
	if (bDead || State == EState::Peace) return;
	if (State == EState::Flee) { State = EState::Chase; Playing = nullptr; }
	FledFor = -1.f;
}

void UAshCombatComponent::Rearm()
{
	Weapon.Reset();
	bWeaponChosen = false;
	if (WeaponMesh) { WeaponMesh->DestroyComponent(); WeaponMesh = nullptr; }
	if (IsFighting()) ShowWeapon();
}

void UAshCombatComponent::CalmDown()
{
	FledFor = 0.f;
	if (State == EState::Flee) { State = EState::Chase; Playing = nullptr; }
}

void UAshCombatComponent::WearWeapon(float Amount)
{
	if (WeaponId().IsEmpty()) return;
	UGameInstance* GI = GetWorld()->GetGameInstance();
	Weapon = AshWear::DamageTheirs(GI, Ref, Weapon, Amount);
	if (AshWear::Condition(GI, Weapon) > 0.f) return;
	UE_LOG(LogAshCombat, Display, TEXT("%s breaks %s"), *GetOwner()->GetActorNameOrLabel(), *Weapon);
	Weapon.Reset();  // whatever else they have, or their fists
	bWeaponChosen = false;
	if (WeaponMesh) { WeaponMesh->DestroyComponent(); WeaponMesh = nullptr; }
	ShowWeapon();
}

bool UAshCombatComponent::LetItBe() const { return GetWorld()->GetTimeSeconds() < CalmUntil; }

void UAshCombatComponent::StopCombat()
{
	NextDrink = 0.0;
	if (bDead || State == EState::Peace) return;
	UE_LOG(LogAshCombat, Display, TEXT("%s stops fighting"), *GetOwner()->GetActorNameOrLabel());
	State = EState::Peace;
	Target.Reset();
	Playing = nullptr;
	Casting.Reset();
	bToldTo = bOut = bHitStanding = bAggressor = false;
	Forgiven = 0;
	SearchFor = -1.f;
	VainSince = 0.0;
	LurkFor = -1.f;
	SidleFor = 0.f;
	FledFor = 0.f;
	const int32 Held = bAfloat || bCreature ? -1 : Grip();
	if (Sheathes.IsValidIndex(Held) && Sheathes[Held])
	{
		SheatheFor = FMath::Min(AshAnim::Length(Sheathes[Held]), 1.2f);
		Play(Sheathes[Held], false);
		SetComponentTickInterval(0.f);
		++PutAway;
		return;
	}
	EndSheathe();
}

void UAshCombatComponent::EndSheathe()
{
	SheatheFor = 0.f;
	Playing = nullptr;
	if (WeaponMesh && Sheathes.Num()) { WeaponMesh->DestroyComponent(); WeaponMesh = nullptr; }
	SetWanderActive(true);
	SetComponentTickInterval(0.25f);
}

bool UAshCombatComponent::TakeHit(AActor* Attacker, float Damage, float FatigueDamage, bool bKnockdown)
{
	if (Ref && AshRide::IsMine(Ref)) return false;  // a mount is not lost (docs/plan-mounts.md)
	if (State == EState::Peace && Attacker && Attacker == PlayerPawn(GetWorld())) { ++FriendHits; bStruckFirst = true; }
	if (bDead) return false;
	BuildStats();
	bWasHit |= Attacker != nullptr;
	Stats->health -= Damage;
	if (Stats->fatigue > 0.f && FatigueDamage >= Stats->fatigue) bKnockedOut = bOut = true;
	Stats->fatigue = FMath::Max(0.f, Stats->fatigue - FatigueDamage);
	if (Ref)
		if (UAshReferenceState* RS = UAshReferenceState::Get(this)) RS->Health.Add(Ref->Key(), Stats->health);
	UE_LOG(LogAshCombat, Display, TEXT("%s hit for %.1f (fatigue %.1f): health %.1f/%.0f"), *GetOwner()->GetActorNameOrLabel(), Damage, FatigueDamage,
		Stats->health, Stats->maxHealth);
	if (Stats->health <= 0.f) { Kill(Attacker); return true; }
	// Hit back: the attacker becomes the target. Actors with a low Fight and Flee over 50 run instead (I).
	if (Attacker)
		if (UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this)) Mg->BreakCalm(Ref);
	// A companion lets a few blows of the player's pass, more so in the middle of a fight.
	const UAshWanderComponent* Going_ = GetOwner()->FindComponentByClass<UAshWanderComponent>();
	const bool bStray = Attacker && Attacker == PlayerPawn(GetWorld()) && Going_ && Going_->Follows(Attacker) && !(UAshCombatSubsystem::Get(this) && UAshCombatSubsystem::Get(this)->IsArresting(GetOwner())) && Target.Get() != Attacker && ++Forgiven <= 3;
	if (bStray && State != EState::Peace) ++FriendHits;  // at peace it has been counted
	// Meant for somebody else: a bandit's spell that caught another bandit set the two on each other (the owner, 2 January 2027; ours). Who goes for this one
	// has this one for a target.
	const UAshCombatComponent* Theirs = Attacker ? Attacker->FindComponentByClass<UAshCombatComponent>() : nullptr;
	const bool bAmiss = Theirs && Theirs->IsFighting() && Theirs->GetTarget() && Theirs->GetTarget() != GetOwner() && Target.Get() != Attacker;
	if (bAmiss) UE_LOG(LogAshCombat, Display, TEXT("%s was hit by mistake and lets it pass"), *GetOwner()->GetActorNameOrLabel());
	if (Attacker && !bStray && !bAmiss)
	{
		const bool bWasAtPeace = State == EState::Peace;
		StartCombat(Attacker);
		if (bWasAtPeace) Defends();
	}
	bHitStanding |= Attacker != nullptr;
	LurkFor = -1.f;  // found: on with it
	// Timid or badly hurt: run.
	if (Target.IsValid() && State != EState::Flee && State != EState::Dead && FledFor >= 0.f && ash::combat::shouldFlee(Stats->ai, Stats->health, Stats->maxHealth))
	{
		UE_LOG(LogAshCombat, Display, TEXT("%s flees"), *GetOwner()->GetActorNameOrLabel());
		State = EState::Flee;
		Playing = nullptr;
		return false;
	}
	if (State == EState::Stagger && Playing == Knockdown && Knockdown) return false;  // already lying there
	const bool bStagger = bKnockdown || Damage >= StaggerDamage * FMath::Max(1.f, Stats->maxHealth) || Stats->fatigue <= 0.f;
	if (bStagger && State != EState::Dead)
	{
		if (Hits.Num()) Hit = Hits[FMath::RandHelper(Hits.Num())];
		UObject* A = (bKnockdown || Stats->fatigue <= 0.f) && Knockdown ? Knockdown.Get() : Hit.Get();
		if (A)
		{
			Playing = nullptr;
			Play(A, false);
			Timer = AshAnim::Length(A);
			Playing = A;
			State = EState::Stagger;
		}
	}
	return false;
}

void UAshCombatComponent::Kill(AActor* By)
{
	if (bDead) return;
	BuildStats();
	Stats->health = 0.f;
	if (!Target.IsValid() && By && By != GetOwner()) Target = By;
	Die();
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->OnActorDied(this, By);
}

void UAshCombatComponent::Die()
{
	if (LeapFor > 0.f) { LeapFor = 0.f; GetOwner()->SetActorLocation(LeapTo); }  // nobody lies in the air
	SheatheFor = 0.f;
	bDead = true;
	State = EState::Dead;
	Fought = Target;  // their script may ask whom they fought when they fell
	Target.Reset();
	SetWanderActive(false);
	Playing = nullptr;
	if (Deaths.Num())
	{
		const int32 How = FMath::RandHelper(Deaths.Num());
		Death = Deaths[How];
		if (UAshReferenceState* RS = Ref ? UAshReferenceState::Get(this) : nullptr)
		{
			for (int32 I = 0; I < Deaths.Num(); ++I) RS->Flags.Remove(FellFlag(I));
			RS->Flags.Add(FellFlag(How));
		}
	}
	Play(Death ? Death.Get() : (Knockdown ? Knockdown.Get() : nullptr), false);
	AActor* Owner = GetOwner();
	const bool bLimp = AshHold::Collapse(Owner, Fought.Get());
	if (bFlies && !bLimp)
	{
		const FVector At = Owner->GetActorLocation(), Middle = At + FVector(0, 0, BodyMid);
		FHitResult Floor;
		if (GetWorld()->LineTraceSingleByChannel(Floor, Middle, Middle - FVector(0, 0, 10000.f), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshCorpse), false, Owner)))
			Owner->SetActorLocation(FVector(At.X, At.Y, Floor.ImpactPoint.Z));
	}
	if (UCapsuleComponent* Cap = Owner->FindComponentByClass<UCapsuleComponent>()) Cap->SetCollisionResponseToAllChannels(ECR_Ignore);  // walked over, but still found by activation (bounds)
	if (WeaponMesh) WeaponMesh->SetVisibility(false);
	if (Ref)
		if (UAshReferenceState* RS = UAshReferenceState::Get(this)) { RS->Dead.Add(Ref->Key()); RS->Health.Add(Ref->Key(), 0.f); RS->DiedAt.Add(Ref->Key(), CombatNow(this)); RS->Posed.Add(Ref->Key(), Owner->GetActorTransform()); }  // the body stays where it fell
	if (Ref)
		if (UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this)) Mg->SoulTrapped(Ref);
	UE_LOG(LogAshCombat, Display, TEXT("%s dies"), *Owner->GetActorNameOrLabel());
	SetComponentTickInterval(2.f);
}

void UAshCombatComponent::Resurrect()
{
	if (!bDead) return;
	bDead = false;
	BuildStats();
	Stats->health = Stats->maxHealth;
	if (Ref)
		if (UAshReferenceState* RS = UAshReferenceState::Get(this)) { RS->Dead.Remove(Ref->Key()); RS->Health.Remove(Ref->Key()); RS->DiedAt.Remove(Ref->Key()); RS->Posed.Remove(Ref->Key()); RS->Slack.Remove(Ref->Key()); }
	if (UCapsuleComponent* Cap = GetOwner()->FindComponentByClass<UCapsuleComponent>()) { Cap->SetCollisionResponseToAllChannels(ECR_Block); Cap->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore); Cap->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore); }
	if (WeaponMesh) WeaponMesh->SetVisibility(true);
	State = EState::Peace;
	SetComponentTickEnabled(true);
	SetComponentTickInterval(0.25f);
	SetWanderActive(true);
}

void UAshCombatComponent::BeginAttack()
{
	VainSince = 0.0;
	// Creatures pick one of their attacks; NPCs pick chop, slash or thrust (I: evenly).
	const ash::esm::WorldDatabase* D = CombatDb(this);
	const ash::esm::BaseObject* W = D && !WeaponId().IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Weapon)) : nullptr;
	const TArray<TObjectPtr<UObject>>* Set = &Attacks;
	const TArray<float>* Times = &AttackHitTimes;
	if (!bCreature && !W) { Set = &HandToHand; Times = &HandToHandHitTimes; }
	else if (UsesWeapons() && W && ash::combat::isTwoHanded(W) && TwoHand.Num() && TwoHand[0]) { Set = &TwoHand; Times = &TwoHandHitTimes; }
	// Shooting has its own clip, by the launcher's kind (weapon types 9 bow, 10 crossbow, 11 thrown).
	int32 Kind = -1;
	if (bShooting && D)
		if (const ash::esm::BaseObject* L = D->findItem(TCHAR_TO_UTF8(*Launcher)); L && L->weapon) Kind = int32(L->weapon->type) - 9;
	const bool bShootClip = UsesWeapons() && ShootClips.IsValidIndex(Kind) && ShootClips[Kind];
	if (bShootClip) { Set = &ShootClips; Times = &ShootTimes; }
	TArray<int32> Choices;
	for (int32 I = 0; I < Set->Num(); ++I)
		if ((*Set)[I]) Choices.Add(I);
	AttackIndex = bShootClip ? Kind : Choices.Num() ? Choices[FMath::RandRange(0, Choices.Num() - 1)] : 0;
	UObject* A = Choices.Num() ? (*Set)[AttackIndex].Get() : nullptr;
	const float Len = A ? AshAnim::Length(A) : 0.8f;
	const float HitTime = Times->IsValidIndex(AttackIndex) ? (*Times)[AttackIndex] : -1.f;
	HitAt = HitTime >= 0.f ? HitTime : Len * 0.45f;
	Timer = Len;
	bLanded = false;
	Playing = nullptr;
	if (A) Play(A, false);
	State = EState::Windup;
	// They shot with the sword still in the hand: the bow is taken up for it, and the sword again when it comes to blows.
	if (WeaponMesh && !InHand.Equals(bShooting && !Launcher.IsEmpty() ? Launcher : WeaponId(), ESearchCase::IgnoreCase)) { WeaponMesh->DestroyComponent(); WeaponMesh = nullptr; }
	ShowWeapon();
	if (!bCreature && !bShooting)
		if (UAshVoiceSubsystem* V = GetWorld()->GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayVaried(Ref, TEXT("SwishM"), 0.6f);
	// Swinging tires (spec/rules.md).
	if (Stats.IsValid()) Stats->fatigue = FMath::Max(0.f, Stats->fatigue - ash::combat::swingFatigueCost(*Stats, W, 0.75f));
}

bool UAshCombatComponent::TryCast(float Distance)
{
	UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	const ash::esm::SpellData* Sp = Mg ? Mg->ChooseSpell(this, Distance) : nullptr;
	const FString Thing = Mg && (!Sp || FMath::FRand() < 0.3f) ? Mg->ChooseItem(this, Distance) : FString();
	if (!Sp && Thing.IsEmpty()) return false;
	CastIn = FMath::FRandRange(2.f, 4.f);
	Casting = Thing.IsEmpty() ? CombatUtf8(Sp->id) : TEXT("item:") + Thing;
	const float Len = CastClip ? AshAnim::Length(CastClip) : 1.f;
	HitAt = Len * 0.6f;
	Timer = Len;
	bLanded = false;
	Playing = nullptr;
	if (CastClip) Play(CastClip, false);
	State = EState::Windup;
	return true;
}

// With the breadth and the height of a body, over steps. Only a line at the height of the thigh was looked along, and one stepped back through a pipe
// that runs at the height of the head (the owner in Arkngthand, 31 December). Whoever is against a wall already feels with the thin line, or would never
// get off it.
bool UAshCombatComponent::Meets(const FVector& Dir, float Far, FHitResult& H) const
{
	const FVector Loc = GetOwner()->GetActorLocation();
	const float Ground = float(Loc.Z) - FootOffset, Tall = bCreature ? 0.f : FMath::Clamp(float(GetOwner()->GetActorScale3D().Z), 0.8f, 1.1f);
	const FCollisionQueryParams Q(SCENE_QUERY_STAT(AshBody), false, GetOwner());
	// From 62 cm, for a creature to 118 and for a person to the crown.
	const FVector Mid(Loc.X, Loc.Y, Ground + (bCreature ? 90.f : 62.f + (178.f * Tall - 62.f) * 0.5f));
	const FCollisionShape Body = bCreature ? FCollisionShape::MakeSphere(28.f) : FCollisionShape::MakeCapsule(24.f, (178.f * Tall - 62.f) * 0.5f);
	if (GetWorld()->SweepSingleByChannel(H, Mid, Mid + Dir * Far, FQuat::Identity, ECC_Visibility, Body, Q) && !H.bStartPenetrating) return H.ImpactNormal.Z < 0.7f;
	// The same for stools and chests, which are lower than that and no step either.
	if (!bCreature)
	{
		const FVector Shin(Loc.X, Loc.Y, Ground + 42.f);
		FHitResult Low, Lid;
		if (GetWorld()->SweepSingleByChannel(Low, Shin, Shin + Dir * Far, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(16.f), Q) && !Low.bStartPenetrating && Low.ImpactNormal.Z < 0.6f)
			if (const FVector On = Low.ImpactPoint + Dir * 6.f; GetWorld()->LineTraceSingleByChannel(Lid, FVector(On.X, On.Y, Ground + 130.f), FVector(On.X, On.Y, Ground), ECC_Visibility, Q)
				&& Lid.GetActor() == Low.GetActor() && Lid.ImpactPoint.Z - Ground > 44.f) { H = Low; return true; }
	}
	const FVector Chest(Loc.X, Loc.Y, Ground + 60.f);
	return GetWorld()->LineTraceSingleByChannel(H, Chest, Chest + Dir * Far, ECC_Visibility, Q);

}

// Whoever comes too near a wall with a shoulder is put a hand's breadth from it. The body itself meets nothing: only its middle was looked after,
// and arms and shoulders went through corners and leaning walls (the owner in Ashurnibibi, 30 December).
FVector UAshCombatComponent::OffWalls(const FVector& Next, const FVector& Dir, float Ground) const
{
	const float kWide = FMath::Clamp(Girth, 34.f, 80.f);  // a person's shoulders, or a beast's flanks
	const float Tall = Snout > 0.f ? FMath::Max(BodyTop, 40.f) : 1000.f;
	const FCollisionQueryParams Q(SCENE_QUERY_STAT(AshShoulders), false, GetOwner());
	FVector Push = FVector::ZeroVector;
	const FVector Side(-Dir.Y, Dir.X, 0.0);
	// The lowest for stools and chests beside the legs (a beast has a height of its own).
	for (const float Up : {Snout > 0.f ? FMath::Min(55.f, Tall * 0.45f) : 44.f, FMath::Min(55.f, Tall * 0.45f), FMath::Min(120.f, Tall * 0.85f)})
		for (const float Way : {-1.f, 1.f})
		{
			const FVector From(Next.X, Next.Y, Ground + Up);
			FHitResult H;
			if (GetWorld()->LineTraceSingleByChannel(H, From, From + Side * (Way * kWide), ECC_Visibility, Q) && !H.bStartPenetrating && FMath::Abs(H.ImpactNormal.Z) < 0.7f)
				if (const float In = kWide - H.Distance; In > FMath::Abs(float(Push | Side)) || (Push | Side) * Way > 0.0) Push -= Side * (Way * In);
		}
	Push = Push.GetClampedToMaxSize2D(6.0);  // a little each step, never a jump
	return Next + Push;
}

// Away from the attacker, turning aside from walls; after a while, or far enough, the fight is over.
// Whoever goes for the player on sight has not forgotten them for having run (the owner, 2 January 2027; ours).
bool UAshCombatComponent::Returns(const AActor* From) const
{
	const UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(this);
	return CS && From == PlayerPawn(GetWorld()) && Stats.IsValid() && CS->WouldAttackPlayer(*Stats, 0.f);
}

// Away from the fight, hurt: they keep their distance and get their breath back, run again from who comes near, and come back once they can stand it.
void UAshCombatComponent::Lurk(float DeltaTime, const AActor* From)
{
	LurkFor += DeltaTime;
	const float Max = FMath::Max(1.f, Stats->maxHealth), Enough = FMath::Min(0.55f, float(FMath::Min<int32>(Stats->ai.flee, 100)) * 0.004f + 0.15f);
	if (Stats->health < Max * Enough) Stats->health = FMath::Min(Max * Enough, Stats->health + Max * 0.015f * DeltaTime);
	const float Dist = float(FVector::Dist(From->GetActorLocation(), GetOwner()->GetActorLocation()));
	const bool bWell = Stats->health >= Max * (Enough - 0.01f) && LurkFor > 6.f;
	if (bWell || (Dist < 1100.f && CanSee(From)))
	{
		UE_LOG(LogAshCombat, Display, TEXT("%s %s"), *GetOwner()->GetActorNameOrLabel(), bWell ? TEXT("comes back") : TEXT("runs on"));
		LurkFor = -1.f;
		FledFor = 0.f;
		FleeWay = FVector::ZeroVector;
		Playing = nullptr;
		if (bWell)
		{
			State = EState::Chase;
			KnownTime = StoodSince = GetWorld()->GetTimeSeconds();  // they know where they left them
			VainSince = 0.0;
		}
		return;
	}
	Face(From->GetActorLocation(), DeltaTime, 180.f);
	Play(bFlies || bSwims ? MoveClip() : IdleClip(), true);
}

void UAshCombatComponent::Retreat(float DeltaTime, const AActor* From)
{
	AActor* Owner = GetOwner();
	const FVector Loc = Owner->GetActorLocation();
	const UAshWanderComponent* Wc = Owner->FindComponentByClass<UAshWanderComponent>();
	FledFor += DeltaTime;
	const double Now = GetWorld()->GetTimeSeconds();
	if (LurkFor >= 0.f) { Lurk(DeltaTime, From); return; }
	if (FledFor > 12.f || FVector::Dist(Loc, From->GetActorLocation()) > 2500.f)
	{
		if (Returns(From)) { LurkFor = 0.f; Playing = nullptr; }
		else StopCombat();
		return;
	}
	const FVector Away = (Loc - From->GetActorLocation()).GetSafeNormal2D();
	const float Speed = Pace;
	if (bFlies || bSwims)
	{
		Play(MoveClip(), true);
		Face(Loc + Away * 200.f, DeltaTime, 360.f);
		MoveFree(Loc + Away * 500.f + FVector(0, 0, bFlies ? 200.f : 0.f), Speed, DeltaTime);  // wings take it up as well
		return;
	}
	if (bAfloat || (bHasWater && bCanSwim && GroundBelow(Loc) && Deep(*GroundBelow(Loc))))
	{
		bAfloat = true;
		Play(MoveClip(), true);
		Swim(Loc + Away * 500.f, FMath::Min(Speed * 0.55f, 260.f), DeltaTime);
		return;
	}
	const float Ground = float(Loc.Z) - FootOffset;
	// How far it is open that way, up to four metres; 0: not one step.
	auto Room = [&](const FVector& Dir)
	{
		FHitResult H;
		const float Far = Meets(Dir, 400.f, H) ? H.Distance : 400.f;
		if (Far < 45.f) return 0.f;
		const TOptional<float> G = GroundBelow(Loc + Dir * 50.f);
		return G && !Deep(*G) && FMath::Abs(*G - Ground) < 60.f ? Far : 0.f;
	};
	// A way out is chosen for its room and for leading away, and kept: chosen anew every frame, they went to and fro (D140).
	FleeKeep -= DeltaTime;
	if (FleeWay.IsZero() || FleeKeep <= 0.f || Room(FleeWay) <= 0.f)
	{
		const FVector Before = FleeWay;
		float Best = 0.f;
		FleeWay = FVector::ZeroVector;
		for (int32 I = 0; I < 16; ++I)
		{
			const FVector Dir = Away.RotateAngleAxis(I * 22.5f, FVector::UpVector);
			const float Open = Room(Dir);
			if (Open <= 0.f) continue;
			const float Score = Open / 400.f * 0.8f + float(Dir | Away) + (Before.IsZero() ? 0.f : 0.5f * float(Dir | Before)) + 2.f;
			if (Score > Best) { Best = Score; FleeWay = Dir; }
		}
		FleeKeep = 0.8f;
		if (FleeWay.IsZero() || (FVector::Dist2D(Loc, From->GetActorLocation()) < 200.f && (FleeWay | Away) < -0.8f))
		{
			// Cornered: turn and fight.
			FleeWay = FVector::ZeroVector;
			State = EState::Chase;
			FledFor = -20.f;
			return;
		}
	}
	Course = Course.IsZero() || Now - TurnedAt > 0.25 ? FleeWay : FMath::VInterpNormalRotationTo(Course, FleeWay, DeltaTime, 540.f);
	TurnedAt = Now;
	// Along a wall rather than against it.
	FVector Dir = Course;
	FHitResult Wall;
	if (Meets(Dir, 22.f, Wall))
	{
		const FVector Out = Wall.ImpactNormal.GetSafeNormal2D();
		if ((Dir | Out) < 0.0) Dir -= Out * (Dir | Out);
		if (Dir.Size2D() < 0.3 || (Dir = Dir.GetSafeNormal2D(), Meets(Dir, 22.f, Wall))) { FleeKeep = 0.f; Face(Loc + FleeWay * 200.f, DeltaTime, 540.f); Course = FleeWay; return; }
	}
	const FVector Next = OffWalls(Loc + Dir * Speed * DeltaTime, Dir, Ground);
	const TOptional<float> G = GroundBelow(Next);
	Play(Run ? Run.Get() : (Wc ? Wc->Walk.Get() : nullptr), true);
	Face(Loc + Dir * 200.f, DeltaTime, 540.f);
	if (G && FMath::Abs(*G - Ground) < 60.f)
		Owner->SetActorLocation(FVector(Next.X, Next.Y, AshSmoothZ(float(Loc.Z), *G + FootOffset, DeltaTime, GroundUpright)), true);
	// else it turns on the spot, within half a second, to the way chosen
}

void UAshCombatComponent::LandAttack()
{
	bLanded = true;
	AActor* T = Target.Get();
	if (!T || !Stats.IsValid()) return;
	if (!Casting.IsEmpty())
	{
		const ash::esm::WorldDatabase* Db = CombatDb(this);
		UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
		if (FString Thing = Casting; Mg && Thing.RemoveFromStart(TEXT("item:"))) Mg->ActorUse(this, Thing, T);
		else if (const ash::esm::SpellData* Sp = Db ? Db->findSpell(TCHAR_TO_UTF8(*Casting)) : nullptr; Sp && Mg) Mg->ActorCast(this, *Sp, T);
		Casting.Reset();
		return;
	}
	if (bShooting)
	{
		UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
		if (!Inv || !Ref || !Inv->InventoryOf(Ref).remove(TCHAR_TO_UTF8(*(Missile.IsEmpty() ? Launcher : Missile).ToLower()), 1)) return;
		const FVector From = GetOwner()->GetActorLocation() + FVector(0, 0, 120.f);
		// Aim at the middle of the target, a little high for the drop.
		const float Far = float(FVector::Dist(From, T->GetActorLocation()));
		const float Flight = Far / 3200.f;
		const FVector At = T->GetActorLocation() + FVector(0, 0, 150.f * Flight * Flight) + FMath::VRand() * Far * 0.02f;
		if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->Shoot(GetOwner(), From, At - From, 0.7f, Launcher, Missile);
		return;
	}
	const FVector To = T->GetActorLocation() - GetOwner()->GetActorLocation();
	if (FVector(To.X, To.Y, 0.f).Size() > Reach() * 1.35f) { UE_LOG(LogAshCombat, Verbose, TEXT("%s misses (out of reach)"), *GetOwner()->GetActorNameOrLabel()); return; }
	const ash::esm::WorldDatabase* D = CombatDb(this);
	const ash::esm::BaseObject* W = D && !Weapon.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Weapon)) : nullptr;
	const ash::combat::AttackType Type = ash::combat::AttackType(FMath::Clamp(AttackIndex, 0, 2));
	UAshCombatComponent* Foe = T->FindComponentByClass<UAshCombatComponent>();
	UAshCombatSubsystem* Fight = UAshCombatSubsystem::Get(this);
	const int32 VictimAgility = Foe ? Foe->GetStats().attributes[ash::character::Agility] : Fight ? Fight->PlayerStats().attributes[ash::character::Agility] : 50;
	ash::combat::Hit H = ash::combat::meleeHit(*Stats, UsesWeapons() ? W : nullptr, Type, FMath::FRandRange(0.5f, 1.f), bCreature ? AttackIndex : 0, VictimAgility);
	if (bCreature && W)  // with a weapon, but never weaker for it
		if (const ash::combat::Hit Own = ash::combat::meleeHit(*Stats, nullptr, Type, FMath::FRandRange(0.5f, 1.f), AttackIndex, VictimAgility); Own.damage > H.damage) H = Own;
	if (W)
	{
		H.damage *= AshWear::Factor(GetWorld()->GetGameInstance(), Weapon);
		WearWeapon(1.f);
	}
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->DeliverHit(GetOwner(), T, H.damage, H.fatigueDamage, H.knockdown, W, nullptr, H.handToHand && !AshWerewolf::Is(GetWorld()->GetGameInstance(), Ref));
}

void UAshCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh) return;
	if (Ref && Ref->IsDisabled()) return;
	Nock();
	UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(this);
	// Menus, conversations and message boxes stop the fight, as they stop time in the original.
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	if (bDead) { TryReturn(); return; }
	Breathe(DeltaTime);
	if (bDead) return;
	// At peace this ticks four times a second; the first tick of a fight still brings that quarter second, and a cliff racer went
	// all of it, 1.7 m, in one frame (D33).
	if (State != EState::Peace) DeltaTime = FMath::Min(DeltaTime, GetWorld()->GetDeltaSeconds());

	// Fatigue comes back whether fighting or not.
	if (Stats.IsValid())
		Stats->fatigue = FMath::Min(Stats->maxFatigue, Stats->fatigue + ash::combat::fatigueRegenPerSecond(*Stats) * DeltaTime);

	if (State == EState::Peace)
	{
		if (SheatheFor > 0.f)
		{
			if ((SheatheFor -= DeltaTime) <= 0.f) EndSheathe();
			else if (WeaponMesh && SheatheFor < 0.45f * AshAnim::Length(Playing)) WeaponMesh->SetVisibility(false);
		}
		// Hostile creatures and NPCs (AIDT Fight high enough, I) go for the player on sight.
		APawn* P = PlayerPawn(GetWorld());
		if (!P || !CS || CS->IsPlayerDead()) return;
		BuildStats();
		const float Dist = float(FVector::Dist(P->GetActorLocation(), Owner->GetActorLocation()));
		if (GetWorld()->GetTimeSeconds() < CalmUntil) return;  // gave up a moment ago
		if (Dist < SightRange && CS->WouldAttackPlayer(*Stats, Dist) && CS->Notices(Owner) && CanSee(P)) { ListenFor = 0.f; StartCombat(P); return; }
		if (ListenFor > 0.f) Listen(DeltaTime);
		return;
	}

	if (WeaponMesh && !WeaponMesh->IsVisible() && (State != EState::Draw || Timer < 0.55f * AshAnim::Length(Playing))) WeaponMesh->SetVisibility(true);  // in the hand by now
	if (Leap(DeltaTime)) return;
	AActor* T = Target.Get();
	const bool bTargetGone = !T || (CS && T == PlayerPawn(GetWorld()) && CS->IsPlayerDead())
		|| (T->FindComponentByClass<UAshCombatComponent>() && T->FindComponentByClass<UAshCombatComponent>()->IsDead());
	if (bTargetGone || FVector::Dist(T->GetActorLocation(), Owner->GetActorLocation()) > GiveUpRange * (Returns(T) ? 1.5f : 1.f)) { StopCombat(); return; }  // one of three was forgotten while another was run after

	DrinkWhenHurt();
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bHuntsPlayer = CS && T == PlayerPawn(GetWorld()) && !bToldTo;
	// Whether they still know where the player is: seen, or so near that they hear them. For a moment after, they guess right.
	if (bHuntsPlayer && (LookTick -= DeltaTime) <= 0.f)
	{
		LookTick = 0.25f;
		if (CS->Notices(Owner) && (FVector::Dist(T->GetActorLocation(), Owner->GetActorLocation()) < 350.f || CanSee(T))) KnownTime = Now;
	}
	if (!bHuntsPlayer || Now - KnownTime < 3.0) { KnownAt = T->GetActorLocation(); SearchFor = -1.f; }

	// In vain: whoever sees them now and then from below, and loses them again, began to be patient anew each time and never let them be. So, over all of
	// it: 40 seconds without coming nearer, without a blow or a shot, while they stay about where they are.
	if (bHuntsPlayer && !bFlies && State != EState::Flee)
	{
		const FVector There = T->GetActorLocation();
		const float Off = float(FVector::Dist(There, Owner->GetActorLocation()));
		if (VainSince <= 0.0 || Off < VainNear - 60.f || FVector::Dist(There, VainAt) > 600.0) { VainSince = Now; VainNear = Off; VainAt = There; }
		if (Now - VainSince > 40.0)
		{
			UE_LOG(LogAshCombat, Display, TEXT("%s lets them be: there is no way"), *Owner->GetActorNameOrLabel());
			StopCombat();
			CalmUntil = Now + 15.0;
			return;
		}
	}
	else VainSince = 0.0;

	if (EvadeFor > 0.f && (State == EState::Chase || State == EState::Recover))
	{
		EvadeFor -= DeltaTime;
		Face(T->GetActorLocation(), DeltaTime);
		if (Sidle(SidleWay, DeltaTime * 3.4f)) return;
		EvadeFor = 0.f;
	}
	switch (State)
	{
		case EState::Draw:
			Face(T->GetActorLocation(), DeltaTime);
			if ((Timer -= DeltaTime) <= 0.f) { State = EState::Chase; Playing = nullptr; }
			return;
		case EState::Stagger:
			// Out of fatigue: knocked out, down until some comes back.
			if (bOut && Stats.IsValid() && Stats->fatigue < 0.1f * Stats->maxFatigue)
			{
				Timer = FMath::Max(FMath::Min(Timer, Timer - DeltaTime), 0.4f);
				if (Timer <= 0.4f && KnockOut) Play(KnockOut, true);  // breathing, once they have fallen
				return;
			}
			if ((Timer -= DeltaTime) <= 0.f) { bOut = false; State = EState::Chase; Playing = nullptr; }
			return;
		case EState::Windup:
			Face(T->GetActorLocation(), DeltaTime, 180.f);
			// A blow follows a target that steps back (but a shot or spell is loosed where one stands).
			if (!bShooting && Casting.IsEmpty() && FVector::Dist2D(T->GetActorLocation(), Owner->GetActorLocation()) > Reach() * 0.9f) Approach(T, DeltaTime);
			Timer -= DeltaTime;
			if (!bLanded && Playing && AshAnim::Position(Mesh) >= HitAt) LandAttack();
			else if (!bLanded && !Playing && Timer <= 0.4f) LandAttack();
			if (Timer <= 0.f)
			{
				State = EState::Recover;
				Timer = AttackPause + FMath::FRandRange(0.f, AttackPause);
				Playing = nullptr;
				Play(IdleClip(), true);
				ChooseFooting();
			}
			return;
		case EState::Recover:
			Face(T->GetActorLocation(), DeltaTime);
			SidleFor -= DeltaTime;
			if (SidleFor > 0.f && !Sidle(SidleWay, DeltaTime)) SidleFor = 0.f;  // no room: not again next frame
			if (SidleFor > 0.f) {}
			else if (FVector::Dist2D(T->GetActorLocation(), Owner->GetActorLocation()) > Reach() * 0.9f && Approach(T, DeltaTime))
				Legs(true);
			else
				Legs(false);
			if ((Timer -= DeltaTime) <= 0.f) State = EState::Chase;
			return;
		case EState::Flee:
			Retreat(DeltaTime, T);
			return;
		default: break;
	}
	CastIn -= DeltaTime;
	if (bHuntsPlayer && Now - KnownTime >= 3.0) { Search(T, DeltaTime); return; }

	// Chase: run to the target, round what is in the way; attack once in reach and facing it.
	const FVector Loc = Owner->GetActorLocation();
	FVector To = T->GetActorLocation() - Loc;
	To.Z = 0.f;
	const float Dist = float(To.Size());
	const FVector Steer = Path.Next(Owner, T->GetActorLocation(), T, DeltaTime);
	const float Level = float(Loc.Z) + (bFlies || bSwims ? BodyMid : 0.f);
	const bool bInReach = Dist <= Reach() * 0.9f && FMath::Abs(float(T->GetActorLocation().Z) - Level) < 180.f;
	Face(bInReach ? T->GetActorLocation() : Steer, DeltaTime);
	const float Want = float(To.Rotation().Yaw) + ForwardYawOffset;
	const bool bFacing = FMath::Abs(FMath::FindDeltaAngleDegrees(float(Owner->GetActorRotation().Yaw), Want)) < 30.f;
	if (bInReach || FVector::Dist(Loc, StoodAt) > 60.f) { StoodAt = Loc; StoodSince = Now; bHitStanding = false; }
	// Someone who shoots or casts wants room for it.
	if (SidleFor > 0.f && KeepsDistance(Dist))
	{
		SidleFor -= DeltaTime;
		Face(T->GetActorLocation(), DeltaTime);
		if (Sidle(SidleWay, DeltaTime)) return;
		SidleFor = 0.f;
	}
	else if (Dist < 420.f && Now > NextBack && KeepsDistance(Dist))
	{
		NextBack = Now + 5.0;
		SidleFor = 1.8f;
		SidleWay = FVector(-1.f, 0.f, 0.f);
		return;
	}
	if (bInReach)
	{
		bShooting = false;
		if (bFacing && !(CastIn <= 0.f && FMath::RandBool() && TryCast(Dist))) BeginAttack();
		return;
	}
	// Out of reach: a spell, or a shot, if it can see.
	if (CastIn <= 0.f && bFacing && CanSee(T))
	{
		if (TryCast(Dist)) return;
		CastIn = 1.f;
	}
	if (Dist > 500.f && Dist < 2500.f && bFacing && CanSee(T) && RangedChoice(Launcher, Missile))
	{
		bShooting = true;
		BeginAttack();
		return;
	}
	const bool bGoes = Approach(T, DeltaTime);
	// No way to them (a rock, the air, deep water): they do not run on the spot, they take cover from what hits them there, and
	// after a while they let it be.
	const double Stood = Now - StoodSince;
	if (Stood > 6.0 && bHitStanding && !bFlies)
	{
		UE_LOG(LogAshCombat, Display, TEXT("%s takes cover"), *Owner->GetActorNameOrLabel());
		State = EState::Flee;
		FledFor = 0.f;
		Playing = nullptr;
		StoodSince = Now;
		bHitStanding = false;
		return;
	}
	if (Stood > 20.0 && !bToldTo)
	{
		StopCombat();
		CalmUntil = Now + 15.0;
		return;
	}
	Legs(bGoes && Stood < 0.8);
}

bool UAshCombatComponent::KeepsDistance(float Distance)
{
	FString Bow, Arrow;
	if (RangedChoice(Bow, Arrow)) return true;
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	return !bCreature && Mg && Stats->skills[10] > 40 && Mg->ChooseSpell(this, FMath::Max(Distance, 400.f)) != nullptr;  // destruction: a caster by trade
}

// Between two blows a person moves round their foe, or gives ground when hurt. Beasts come straight on, mostly.
void UAshCombatComponent::ChooseFooting()
{
	SidleFor = 0.f;
	if (bFlies || bSwims || FMath::FRand() > (bCreature ? 0.2f : 0.65f)) return;
	SidleFor = FMath::FRandRange(0.5f, 1.1f);
	const bool bHurt = Stats->health < 0.5f * Stats->maxHealth;
	const float Side = FMath::RandBool() ? 1.f : -1.f;
	SidleWay = FMath::FRand() < (bHurt ? 0.6f : 0.25f) ? FVector(-1.f, 0.f, 0.f) : FVector(0.f, Side, 0.f);
}

void UAshCombatComponent::Stun()
{
	if (bDead || State == EState::Stagger || State == EState::Dead || State == EState::Peace || !Hits.Num()) return;
	Hit = Hits[FMath::RandHelper(Hits.Num())];
	if (!Hit) return;
	Playing = nullptr;
	Play(Hit, false);
	Timer = FMath::Max(0.6f, AshAnim::Length(Hit));
	Playing = Hit;
	State = EState::Stagger;
}

void UAshCombatComponent::Slow(float Seconds) { SlowUntil = GetWorld()->GetTimeSeconds() + Seconds; }

static int32 GNewEars = 0;
int32 UAshCombatComponent::NewEars() { const int32 N = GNewEars; GNewEars = 0; return N; }

bool UAshCombatComponent::Hear(const FVector& At)
{
	const UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(this);
	if (State != EState::Peace || bDead || bAfloat || bFlies || bSwims || !CS || CS->IsPlayerDead() || GetWorld()->GetTimeSeconds() < CalmUntil) return false;
	// Whoever a script has sent somewhere goes on, and so does whoever follows somebody.
	if (const UAshWanderComponent* Wc = GetOwner()->FindComponentByClass<UAshWanderComponent>(); Wc && Wc->PackageCode() > 0) return false;
	BuildStats();
	if (!Stats.IsValid() || !CS->WouldAttackPlayer(*Stats, 0.f)) return false;
	if (ListenFor <= 0.f)
	{
		++GNewEars;
		UE_LOG(LogAshCombat, Display, TEXT("%s hears something and comes to look"), *GetOwner()->GetActorNameOrLabel());
		SetWanderActive(false);
		SetPace();
		if (const TOptional<float> G = GroundBelow(GetOwner()->GetActorLocation())) { FootOffset = float(GetOwner()->GetActorLocation().Z) - *G; bFootMeasured = true; }
		Playing = nullptr;
		SetComponentTickInterval(0.f);
	}
	ListenAt = At;
	ListenFor = 10.f;
	LookRound = 0.8f;  // first the head goes up
	return true;
}

void UAshCombatComponent::Listen(float DeltaTime)
{
	if ((ListenFor -= DeltaTime) <= 0.f) { EndListening(); return; }
	Face(ListenAt, DeltaTime, 200.f);
	const UAshWanderComponent* Wc = GetOwner()->FindComponentByClass<UAshWanderComponent>();
	if (LookRound > 0.f) { LookRound -= DeltaTime; Play(Wc && Wc->Idle ? Wc->Idle.Get() : Peaceful.Get(), true); return; }
	const float Full = Pace;
	Pace = FMath::Min(Pace, (Wc ? Wc->WalkSpeed : 150.f) * float(GetOwner()->GetActorScale3D().Z) * 1.2f);  // they walk: it may have been a rat
	const bool bGoes = FVector::Dist2D(ListenAt, GetOwner()->GetActorLocation()) > 110.0 && Approach(nullptr, DeltaTime, &ListenAt);
	Pace = Full;
	Play(bGoes && Wc && Wc->Walk ? Wc->Walk.Get() : Wc && Wc->Idle ? Wc->Idle.Get() : Peaceful.Get(), true);
	if (!bGoes) LookRound = 1.5f;
}

void UAshCombatComponent::EndListening()
{
	ListenFor = LookRound = 0.f;
	if (State != EState::Peace) return;
	Playing = nullptr;
	SetComponentTickInterval(0.25f);
	SetWanderActive(true);
}

void UAshCombatComponent::Evade()
{
	if (bCreature || bDead || bAfloat || EvadeFor > 0.f || !Stats.IsValid() || (State != EState::Chase && State != EState::Recover)) return;
	const float Cost = ash::combat::dodgeFatigueCost(*Stats);
	// One time in fifty for who never ran, one in three for a master.
	if (Stats->fatigue < Cost * 2.f || FMath::FRand() > 0.02f + 0.003f * float(Stats->skills[8])) return;
	Stats->fatigue -= Cost;
	EvadeFor = 0.32f;
	SidleWay = FMath::RandBool() ? FVector(-1.f, 0.f, 0.f) : FVector(0.f, FMath::RandBool() ? 1.f : -1.f, 0.f);
	++Evaded;
}

bool UAshCombatComponent::Sidle(const FVector& Way, float DeltaTime)
{
	AActor* Owner = GetOwner();
	const FVector Loc = Owner->GetActorLocation();
	const FRotationMatrix Mine(FRotator(0.f, Owner->GetActorRotation().Yaw - ForwardYawOffset, 0.f));
	const FVector Dir = (Mine.GetUnitAxis(EAxis::X) * Way.X + Mine.GetUnitAxis(EAxis::Y) * Way.Y).GetSafeNormal2D();
	const float Ground = float(Loc.Z) - FootOffset;
	FHitResult Wall;
	if (Meets(Dir, 40.f, Wall)) return false;
	const UAshWanderComponent* Wc = Owner->FindComponentByClass<UAshWanderComponent>();
	const FVector Next = OffWalls(Loc + Dir * (Wc ? Wc->WalkSpeed : 150.f) * float(Owner->GetActorScale3D().Z) * DeltaTime, Dir, Ground);
	const TOptional<float> G = GroundBelow(FVector(Next.X, Next.Y, Loc.Z));
	if (!G || FMath::Abs(*G - Ground) > 40.f) return false;  // no step into the air
	const int32 Clip = Grip() * 3 + (Way.X < 0.f ? 0 : Way.Y < 0.f ? 1 : 2);
	UObject* Steps = Sidles.IsValidIndex(Clip) && Sidles[Clip] ? Sidles[Clip].Get() : Wc ? Wc->Walk.Get() : nullptr;
	if (Steps) Play(Steps, true);
	Owner->SetActorLocation(FVector(Next.X, Next.Y, AshSmoothZ(float(Loc.Z), *G + FootOffset, DeltaTime, GroundUpright)), true);
	return true;
}

void UAshCombatComponent::Search(const AActor* T, float DeltaTime)
{
	AActor* Owner = GetOwner();
	const double Now = GetWorld()->GetTimeSeconds();
	if (SearchFor < 0.f)
	{
		const UAshCombatSubsystem* Dark = UAshCombatSubsystem::Get(this);
		SearchFor = T == PlayerPawn(GetWorld()) && Dark && Dark->GetLit() < 0.3f && AshPerks::Has(GetWorld()->GetGameInstance(), AshPerks::Sneak, 100) ? 7.f : 14.f;
		SearchAt = KnownAt;
		LookRound = 0.f;
		UE_LOG(LogAshCombat, Display, TEXT("%s has lost them and searches"), *Owner->GetActorNameOrLabel());
	}
	if ((SearchFor -= DeltaTime) <= 0.f)
	{
		UE_LOG(LogAshCombat, Display, TEXT("%s gives up the search"), *Owner->GetActorNameOrLabel());
		StopCombat();
		CalmUntil = Now + 2.0;
		return;
	}
	if (LookRound > 0.f)
	{
		LookRound -= DeltaTime;
		Face(SearchAt, DeltaTime, 120.f);  // towards where they will look next
		Play(IdleClip(), true);
		return;
	}
	Face(SearchAt, DeltaTime);
	if (FVector::Dist2D(SearchAt, Owner->GetActorLocation()) > 90.f && Approach(T, DeltaTime, &SearchAt)) { Play(MoveClip(), true); return; }
	LookRound = 1.6f;
	SearchAt = KnownAt + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(250.f, 600.f);
}

int32 UAshCombatComponent::Grip()
{
	const ash::esm::WorldDatabase* D = CombatDb(this);
	const ash::esm::BaseObject* W = D && !WeaponId().IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Weapon)) : nullptr;
	if (!W || !W->weapon) return 0;
	const int32 Type = int32(W->weapon->type);
	return Type == 5 || Type == 6 ? 3 : Type == 2 || Type == 4 || Type == 8 ? 2 : 1;
}

UObject* UAshCombatComponent::IdleClip()
{
	if (bAfloat && SwimIdle) return SwimIdle;
	if (!bCreature && ArmedIdles.IsValidIndex(Grip()) && ArmedIdles[Grip()]) return ArmedIdles[Grip()];
	if (UObject* Armed = bCreature ? nullptr : (WeaponId().IsEmpty() ? IdleHandToHand.Get() : IdleOneHand.Get())) return Armed;
	const UAshWanderComponent* Wc = GetOwner()->FindComponentByClass<UAshWanderComponent>();
	return Wc ? Wc->Idle.Get() : Peaceful.Get();
}

UObject* UAshCombatComponent::MoveClip()
{
	if (bAfloat && SwimMove) return SwimMove;
	if (!bCreature && ArmedRuns.IsValidIndex(Grip()) && ArmedRuns[Grip()]) return ArmedRuns[Grip()];
	const UAshWanderComponent* Wc = GetOwner()->FindComponentByClass<UAshWanderComponent>();
	return Run ? Run.Get() : (Wc ? Wc->Walk.Get() : nullptr);
}

bool UAshCombatComponent::Drift(const FVector& Goal, float Speed, float DeltaTime)
{
	Face(Goal, DeltaTime, 90.f);
	return MoveFree(Goal, Speed, DeltaTime);
}

void UAshCombatComponent::Legs(bool bGoes)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (bGoes != bRan && (Now - RanSince > 0.25 || Now < RanSince)) { bRan = bGoes; RanSince = Now; }
	Play(bRan ? MoveClip() : IdleClip(), true);
}

void UAshCombatComponent::Breathe(float DeltaTime)
{
	if (bCreature || !bHasWater) return;
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	const bool bUnder = GetOwner()->GetActorLocation().Z + BodyTop - 15.f < WaterLevel && !(Mg && Mg->Total(ash::magic::fx::WaterBreathing, Ref) > 0.f);
	const ash::esm::WorldDatabase* D = CombatDb(this);
	if (!bUnder || !bHadAir || !D)
	{
		bHadAir |= !bUnder;
		Air = D ? D->gameFloat("fHoldBreathTime", 20.f) : 20.f;
		DrownIn = 1.f;
		return;
	}
	if ((Air -= DeltaTime) > 0.f || (DrownIn -= DeltaTime) > 0.f) return;
	DrownIn = 1.f;
	UE_LOG(LogAshCombat, Display, TEXT("%s is drowning"), *GetOwner()->GetActorNameOrLabel());
	TakeHit(nullptr, D->gameFloat("fSuffocationDamage", 3.f), 0.f, false);
}

bool UAshCombatComponent::Swim(const FVector& Goal, float Speed, float DeltaTime)
{
	AActor* Owner = GetOwner();
	const FVector Loc = Owner->GetActorLocation();
	const float Top = WaterLevel - BodyTop * 0.72f;  // the feet, with the head out
	FVector Dir = Goal - Loc;
	Dir.Z = 0.f;
	const float Far = float(Dir.Size());
	Dir = Far > 1.f ? Dir / Far : FVector::ZeroVector;
	const bool bDives = Goal.Z < Top - 70.f && Air > 7.f && Far < 1200.f;
	const float Want = bDives ? float(Goal.Z) : Top;
	if (Far > 10.f) Face(Loc + Dir * 200.f, DeltaTime, 240.f);
	if (UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh)) Pose->Rate = 1.f;
	FVector Next = Loc + Dir * FMath::Min(Speed * DeltaTime, Far);
	FHitResult Wall;
	const FVector Chest(Loc.X, Loc.Y, Loc.Z + BodyTop * 0.5f);
	bool bWall = Far > 10.f && GetWorld()->LineTraceSingleByChannel(Wall, Chest, Chest + Dir * 60.f, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshSwim), false, Owner)) && Wall.ImpactNormal.Z < 0.6f;
	if (bWall)
	{
		// A bank no higher than one can climb out on is no wall; along any other.
		FHitResult Bank;
		const FVector Over = Loc + Dir * 90.f;
		if (GetWorld()->LineTraceSingleByChannel(Bank, FVector(Over.X, Over.Y, WaterLevel + 160.f), FVector(Over.X, Over.Y, WaterLevel - 300.f), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshSwimBank), false, Owner))
			&& Bank.ImpactPoint.Z < WaterLevel + 90.f && !Bank.bStartPenetrating) bWall = false;
		else
		{
			const FVector Out = Wall.ImpactNormal.GetSafeNormal2D(), Along = Dir - Out * (Dir | Out);
			Next = Loc + (Wall.Distance > 25.f ? Along : Out * 0.3f) * Speed * DeltaTime;
		}
	}
	// Out of the air into it falls fast; within it one rises and sinks slowly.
	Next.Z = FMath::FInterpConstantTo(float(Loc.Z), Want, DeltaTime, Loc.Z > Top + 30.f ? 450.f : Speed * 0.7f);
	const TOptional<float> G = GroundBelow(FVector(Next.X, Next.Y, FMath::Max(Next.Z, Loc.Z)));
	if (G && Next.Z < *G + FootOffset) Next.Z = FMath::FInterpConstantTo(float(Loc.Z), *G + FootOffset, DeltaTime, 250.f);
	if (G && *G > Top + 12.f && Next.Z <= *G + FootOffset + 5.f) { bAfloat = false; Playing = nullptr; }  // ground under the feet
	Owner->SetActorLocation(Next);
	return !bWall && Far > 10.f;
}

bool UAshCombatComponent::MoveFree(const FVector& Goal, float Speed, float DeltaTime)
{
	AActor* Owner = GetOwner();
	const FVector Loc = Owner->GetActorLocation();
	FVector Want = Goal - Loc;
	const float Far = float(Want.Size());
	if (Far < 10.f) return false;
	Want /= Far;
	// It banks round rather than snapping, and slows for a sharp turn so it does not circle its mark.
	Heading = Heading.IsZero() ? Want : FMath::VInterpNormalRotationTo(Heading, Want, DeltaTime, Far < 300.f ? 360.f : 150.f);
	FVector Step = Heading * FMath::Min(Speed * DeltaTime * FMath::Max(0.3f, float(Heading | Want)), Far);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshCombatFree), false, Owner);
	if (const APawn* P = PlayerPawn(GetWorld())) Q.AddIgnoredActor(P);
	const FVector Centre = Loc + FVector(0, 0, BodyMid);
	// Under the land all the same (it began there, or a save has it there): up and out. Land is nowhere above anything.
	if (bFlies)
		if (const UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this))
		{
			TArray<FHitResult> All;
			GetWorld()->LineTraceMultiByObjectType(All, Centre + FVector(0, 0, 2500), Centre, FCollisionObjectQueryParams(ECC_WorldStatic), Q);
			for (const FHitResult& H : All)
				if (const UStaticMeshComponent* L = Cast<UStaticMeshComponent>(H.GetComponent()); L && Assets->IsLand(L->GetStaticMesh()))
				{
					Owner->SetActorLocation(Loc + FVector(0, 0, FMath::Min(double(H.ImpactPoint.Z - Centre.Z) + 60.0, double(Speed * DeltaTime) * 3.0)));
					return true;
				}
		}
	// Wings want room; where there is none at all it squeezes through as its body does.
	float Room = bFlies ? FMath::Clamp(Girth * 0.7f, 30.f, 75.f) : 30.f;
	FVector Free = FVector::ZeroVector;  // out of what it touches already
	auto Blocked = [&](const FVector& By, FHitResult& Out)
	{
		// Its middle goes through nothing, whatever the rest touches.
		FHitResult Ray;
		const bool bRay = GetWorld()->LineTraceSingleByChannel(Ray, Centre, Centre + By + By.GetSafeNormal() * 10.f, ECC_Visibility, Q) && !Ray.bStartPenetrating;
		if (!GetWorld()->SweepSingleByChannel(Out, Centre, Centre + By + By.GetSafeNormal() * 10.f, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Room), Q))
			return false;
		if (!Out.bStartPenetrating) return true;
		// In the ground or a wall with its wings already: away from it and along it is free, deeper in is not. Taken for free altogether, a cliff racer
		// went through a hillside (the owner, 2 January 2027).
		if (bRay) { Out = Ray; return true; }
		Out.ImpactNormal = Out.Normal;
		Free = Out.Normal * FMath::Min(double(Out.PenetrationDepth), double(Speed * DeltaTime) * 0.5);
		return (By | Out.Normal) < -0.02 * By.Size();
	};
	FHitResult Wall;
	if (Blocked(Step, Wall))
	{
		const FVector Straight = Step;
		Step = FVector::VectorPlaneProject(Step, Wall.ImpactNormal);
		if (Blocked(Step, Wall))
		{
			if (Room <= 30.f) return false;
			Room = 30.f;
			Step = Straight;
			if (Blocked(Step, Wall))
			{
				Step = FVector::VectorPlaneProject(Step, Wall.ImpactNormal);
				if (Blocked(Step, Wall)) return false;
			}
		}
	}
	if (bFlies && !Free.IsZero())
		if (FHitResult Other; !GetWorld()->LineTraceSingleByChannel(Other, Centre + Step, Centre + Step + Free + Free.GetSafeNormal() * 10.f, ECC_Visibility, Q)) Step += Free;
	FVector Next = Loc + Step;
	if (bSwims)
	{
		// Never out of the water: under the surface, and not into the shallows.
		Next.Z = FMath::Min(Next.Z, FMath::Max(Loc.Z, double(WaterLevel - BodyTop)));
		if (Next.Z + BodyTop > WaterLevel) Next.Z = FMath::Max(double(WaterLevel - BodyTop), Loc.Z - Speed * DeltaTime);
		FHitResult Bed;
		if (GetWorld()->LineTraceSingleByChannel(Bed, FVector(Next.X, Next.Y, WaterLevel), FVector(Next.X, Next.Y, WaterLevel - 5000.f), ECC_Visibility, Q)
			&& Bed.ImpactPoint.Z > WaterLevel - (BodyTop - BodyMid) * 2.f - 10.f) return false;
	}
	Owner->SetActorLocation(Next);
	return true;
}

// Who finds no way stands for a moment before trying again, longer each time: trying every frame, they went and stood by turns (D140).
bool UAshCombatComponent::Approach(const AActor* T, float DeltaTime, const FVector* Spot)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < HaltUntil && HaltUntil - Now < 5.0) return false;
	const bool bGoes = ApproachNow(T, DeltaTime, Spot);
	if (bGoes)
	{
		if (WentSince <= 0.0) WentSince = Now;
		if (Now - WentSince > 0.5) HaltFor = 0.35f;
	}
	else
	{
		HaltUntil = Now + HaltFor;
		HaltFor = FMath::Min(HaltFor * 1.6f, 1.5f);
		WentSince = 0.0;
	}
	return bGoes;
}

bool UAshCombatComponent::ApproachNow(const AActor* T, float DeltaTime, const FVector* Spot)
{
	AActor* Owner = GetOwner();
	const UAshWanderComponent* Wc = Owner->FindComponentByClass<UAshWanderComponent>();
	const FVector Loc = Owner->GetActorLocation(), At = Spot ? *Spot : T->GetActorLocation();
	const float Dist = float(FVector::Dist2D(At, Loc));
	const FVector Steer = bHasWater && bCanSwim && Loc.Z < WaterLevel - BodyTop * 0.6f ? At : Path.Next(Owner, At, Spot ? nullptr : T, DeltaTime);  // in the water straight on
	const float Speed = Pace;
	// Into a run over a few steps.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - WentAt > 0.25) Going = 0.35f;
	WentAt = Now;
	Going = FMath::FInterpConstantTo(Going, 1.f, DeltaTime, 2.5f);
	if (UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh); Pose && Playing && Playing == MoveClip()) Pose->Rate = FMath::Max(0.45f, PaceRate * Going);
	if (bFlies || bSwims)
	{
		// Straight at it while in sight, else by the way round; the body level with the target's chest.
		FVector Goal = !Spot && CanSee(T) ? At - (At - Loc).GetSafeNormal2D() * FMath::Min(Dist, Reach() * 0.85f) : Steer;
		Goal.Z = At.Z + 60.f - BodyMid;
		return MoveFree(Goal, Speed, DeltaTime);
	}
	if (bHasWater)
	{
		const FVector Before = Loc + (Steer - Loc).GetSafeNormal2D() * 60.f;  // on the way they go, not towards the other: that may lead over a bridge
		const TOptional<float> Here = GroundBelow(Loc), Front = GroundBelow(Before);
		const bool bIn = bAfloat || (Here && Deep(*Here) && Loc.Z < WaterLevel);
		if (bIn || (Front ? Deep(*Front) : Loc.Z < WaterLevel + 30.f))
		{
			if (bCanSwim)
			{
				bAfloat = true;
				Swim(Spot ? At : At - (At - Loc).GetSafeNormal2D() * FMath::Min(Dist, Reach() * 0.7f), FMath::Min(Speed * 0.55f, 260.f), DeltaTime);
				return true;
			}
			if (!bIn) return false;  // it stays on the shore
		}
	}
	FVector Dir = Steer - Loc;
	Dir.Z = 0.f;
	const float Ahead = float(Dir.Size());
	if (Ahead < 1.f) return false;
	Dir /= Ahead;
	const float Stride = FMath::Min(Speed * Going * DeltaTime, Path.IsDirect() ? FMath::Max(0.f, Dist - (Spot ? 0.f : Reach() * 0.8f)) : Ahead);
	if (!bFootMeasured) { if (const TOptional<float> G0 = GroundBelow(Loc)) { FootOffset = float(Loc.Z) - *G0; bFootMeasured = true; } }
	float Ground = float(Loc.Z) - FootOffset;
	// The height lags behind on stairs: judge steps from the floor itself.
	if (const TOptional<float> Here = GroundBelow(Loc); Here && FMath::Abs(*Here - Ground) < 60.f) Ground = *Here;
	if (LedgeAhead(Dir, Ground) && TryLeap(Dir, Ground, At)) return true;
	// A shut door in the way is opened.
	FHitResult Way;
	const FVector Chest(Loc.X, Loc.Y, Ground + 60.f);
	const FCollisionQueryParams NotMe(SCENE_QUERY_STAT(AshChaseDoor), false, Owner);
	const float Nose = FMath::Clamp(Snout * 0.8f, 45.f, 85.f);  // so near a wall its middle may come; a longer one would not get round corners
	bool bMeets = GetWorld()->LineTraceSingleByChannel(Way, Chest, Chest + Dir * (Nose + 45.f), ECC_Visibility, NotMe);
	// A stool or a chest: below that line, and no step. Its foot would do, but what stands on a stair must not stop anybody: only what is higher than
	// a knee where it is met, and not met from within.
	if (!bMeets && !bCreature)
	{
		FHitResult Low;
		const FVector Shin(Loc.X, Loc.Y, Ground + 42.f);
		if (GetWorld()->SweepSingleByChannel(Low, Shin, Shin + Dir * (Nose + 20.f), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(16.f), NotMe) && !Low.bStartPenetrating && Low.ImpactNormal.Z < 0.6f)
		{
			const FVector On = Low.ImpactPoint + Dir * 6.f;
			FHitResult Lid;
			if (GetWorld()->LineTraceSingleByChannel(Lid, FVector(On.X, On.Y, Ground + 130.f), FVector(On.X, On.Y, Ground), ECC_Visibility, NotMe) && Lid.GetActor() == Low.GetActor() && Lid.ImpactPoint.Z - Ground > 44.f)
			{
				bMeets = true;
				Way = Low;
			}
		}
	}
	// What hangs at the height of a person's head: a pipe across the room.
	if (FHitResult Over; !bMeets && !bCreature && GetWorld()->LineTraceSingleByChannel(Over, Chest + FVector(0, 0, 95.f), Chest + FVector(0, 0, 95.f) + Dir * 90.f, ECC_Visibility, NotMe))
	{
		bMeets = true;
		Way = Over;
	}
	if (bMeets)
	{
		if (UAshDoorComponent::OpenForWalker(Way.GetActor(), Loc)) return false;
		// Against a wall: slide along it, or stand if it is square on, rather than run into it.
		const FVector Out = Way.ImpactNormal.GetSafeNormal2D();
		if (Way.Distance < (bSliding ? Nose + 35.f : Nose) && Way.ImpactNormal.Z < 0.6f && (Dir | Out) < 0.f)
		{
			bSliding = true;
			Dir -= Out * (Dir | Out);
			if (Dir.Size() < 0.35f) return false;
			Dir.Normalize();
		}
		else bSliding = false;
	}
	else bSliding = false;
	Course = Course.IsZero() || Now - TurnedAt > 0.25 ? Dir : FMath::VInterpNormalRotationTo(Course, Dir, DeltaTime, 540.f);
	TurnedAt = Now;
	Dir = Course;
	const FVector Next = OffWalls(Loc + Dir * Stride, Dir, Ground);
	const TOptional<float> G = GroundBelow(FVector(Next.X, Next.Y, Loc.Z));
	// Up a step, or down to whatever floor there is: never level out over a drop. (Far above its feet: flying.)
	if (G && *G - Ground < 60.f)
		Owner->SetActorLocation(FVector(Next.X, Next.Y, AshSmoothZ(float(Loc.Z), *G + FootOffset, DeltaTime, GroundUpright)), true);
	else if (G || FootOffset > 150.f) Owner->SetActorLocation(FVector(Next.X, Next.Y, Loc.Z), true);
	else return false;
	return true;
}

bool UAshCombatComponent::GetStatValue(const FString& Name, float& Out)
{
	BuildStats();
	const FString N = Name.ToLower();
	if (N == TEXT("health")) { Out = Stats->health; return true; }
	if (N == TEXT("level")) { Out = float(Stats->level); return true; }
	if (N == TEXT("fight")) { Out = float(Stats->ai.fight); return true; }
	if (N == TEXT("flee")) { Out = float(Stats->ai.flee); return true; }
	if (N == TEXT("alarm")) { Out = float(Stats->ai.alarm); return true; }
	if (N == TEXT("hello")) { Out = float(Stats->ai.hello); return true; }
	if (N == TEXT("magicka")) { Out = Stats->magicka; return true; }
	if (N == TEXT("fatigue")) { Out = Stats->fatigue; return true; }
	for (int32 I = 0; I < ash::character::AttributeCount; ++I)
		if (N == CombatUtf8(std::string(ash::character::attributeName(I))).ToLower()) { Out = float(Stats->attributes[I]); return true; }
	for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		if (N == CombatUtf8(std::string(ash::character::skillName(I))).ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT(""))) { Out = float(Stats->skills[I]); return true; }
	return false;
}

bool UAshCombatComponent::SetStatValue(const FString& Name, float Value)
{
	BuildStats();
	const FString N = Name.ToLower();
	if (!bRestoring && Ref && N != TEXT("health") && N != TEXT("magicka") && N != TEXT("fatigue"))
		if (UAshReferenceState* RS = UAshReferenceState::Get(this)) RS->StatChanges.FindOrAdd(Ref->Key()).Add(N, Value);
	if (N == TEXT("health"))
	{
		Stats->maxHealth = FMath::Max(Stats->maxHealth, Value);  // a script may set it above what it was
		Stats->health = Value;
		if (Ref) if (UAshReferenceState* RS = UAshReferenceState::Get(this)) RS->Health.Add(Ref->Key(), Value);
		if (Value <= 0.f) Kill();
		return true;
	}
	if (N == TEXT("magicka")) { Stats->magicka = Value; return true; }
	const uint8 Setting = uint8(FMath::Clamp(Value, 0.f, 100.f));
	if (N == TEXT("fight")) { Stats->ai.fight = Setting; return true; }
	if (N == TEXT("flee")) { Stats->ai.flee = Setting; return true; }
	if (N == TEXT("alarm")) { Stats->ai.alarm = Setting; return true; }
	if (N == TEXT("hello")) { Stats->ai.hello = Setting; return true; }
	if (N == TEXT("level")) { Stats->level = int32(Value); return true; }
	if (N == TEXT("fatigue")) { Stats->fatigue = Value; return true; }
	for (int32 I = 0; I < ash::character::AttributeCount; ++I)
		if (N == CombatUtf8(std::string(ash::character::attributeName(I))).ToLower()) { Stats->attributes[I] = int32(Value); return true; }
	for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		if (N == CombatUtf8(std::string(ash::character::skillName(I))).ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT(""))) { Stats->skills[I] = int32(Value); return true; }
	return false;
}
