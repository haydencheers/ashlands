#include "AshFirstPerson.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshInventory.h"
#include "AshPlayer.h"
#include "AshWerewolf.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "ash/character/Character.h"
#include "ash/esm/Actors.h"

// The clip name suffix and attack group of a weapon (WPDT type, spec/esm.md).
void AshWeaponClips(const ash::esm::BaseObject* Weapon, FString& Suffix, FString& Group)
{
	Suffix = TEXT("hh");
	Group = TEXT("HandToHand");
	if (!Weapon || !Weapon->weapon) return;
	switch (Weapon->weapon->type)
	{
	case 2: case 4: case 8: Suffix = TEXT("2c"); Group = TEXT("WeaponTwoHand"); break;
	case 5: case 6: Suffix = TEXT("2w"); Group = TEXT("WeaponTwoWide"); break;
	case 9: Suffix = TEXT("bow"); Group = TEXT("BowAndArrow"); break;
	case 10: Suffix = TEXT("crossbow"); Group = TEXT("Crossbow"); break;
	case 11: Suffix = TEXT("1t"); Group = TEXT("ThrowWeapon"); break;
	default: Suffix = TEXT("1h"); Group = TEXT("WeaponOneHand"); break;
	}
}

UAshClip* UAshFirstPersonComponent::Find(const FString& Group, const FString& Range)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	if (!Assets) return nullptr;
	return Assets->Clip(TCHAR_TO_UTF8(*Skeleton), TCHAR_TO_UTF8(*Group), false, Range.IsEmpty() ? nullptr : TCHAR_TO_UTF8(*Range));
}

void UAshFirstPersonComponent::PlayOnce(UAshClip* Clip, bool bLoop)
{
	if (!Clip || Clip == Playing) return;
	Playing = Clip;
	Arms->Play(Clip, bLoop);
}

bool UAshFirstPersonComponent::Build(const ash::esm::BaseObject* Weapon)
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	UGameInstance* GI = P ? P->GetGameInstance() : nullptr;
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	UAshCharacterSubsystem* Character = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	const UAshInventorySubsystem* Inventory = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	if (!P || !P->Camera || !Assets || !Character || !Inventory) return false;

	// The player as an NPC record: race, sex and what is worn.
	const ash::character::Character& Pc = Character->Pc();
	ash::esm::BaseObject Me;
	Me.id = "player";
	Me.type = ash::esm::BaseType::Npc;
	Me.actor.emplace();
	Me.actor->race = Pc.race;
	if (Pc.female) Me.actor->flags |= ash::esm::kNpcFemale;
	FString Wanted = FString(UTF8_TO_TCHAR(Pc.race.c_str())) + (Pc.female ? TEXT("/f") : TEXT("/m"));
	for (const auto& [Slot, Id] : Inventory->Equipped)
	{
		if (Slot == TEXT("weapon")) continue;
		Me.actor->inventory.emplace_back(1, std::string(TCHAR_TO_UTF8(*Id)));
		Wanted += TEXT("/") + Id;
	}
	if (AshWerewolf::Is(GI))
	{
		Wanted = TEXT("werewolf");
		Me.type = ash::esm::BaseType::Creature;
		Weapon = nullptr;
	}
	if (Wanted != Look || !Arms)
	{
		Look = Wanted;
		if (Arms) Arms->DestroyComponent();
		if (Held) Held->DestroyComponent();
		Arms = nullptr;
		Held = nullptr;
		Playing = nullptr;
		HeldModel.Reset();
		const FAshActorAsset& Asset = Assets->FirstPersonArms(Me, Wanted);
		if (!Asset.Mesh) return false;
		Skeleton = UTF8_TO_TCHAR(Asset.Skeleton.c_str());
		Arms = NewObject<UAshPoseComponent>(P);
		Arms->bSilent = true;  // the player's own footsteps and swishes are played elsewhere
		Arms->SetSkinnedAssetAndUpdate(Asset.Mesh);
		Arms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Arms->SetCastShadow(false);
		Arms->SetBoundsScale(4.f);
		Arms->SetupAttachment(P->Camera);
		Arms->RegisterComponent();
		PlayOnce(Find(TEXT("Idle")), true);
		FollowEye();
	}
	const FString Model = Weapon ? FString(UTF8_TO_TCHAR(Weapon->model.c_str())) : FString();
	if (Arms && Model != HeldModel)
	{
		if (Held) Held->DestroyComponent();
		Held = nullptr;
		HeldModel = Model;
		if (UStaticMesh* Mesh = Weapon ? AshBow::Mesh(P, *Weapon) : nullptr)
		{
			Held = NewObject<UStaticMeshComponent>(P);
			Held->SetStaticMesh(Mesh);
			Held->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Held->SetCastShadow(false);
			Held->SetupAttachment(Arms, TEXT("Weapon Bone"));
			Held->RegisterComponent();
		}
	}
	if (!Held) Arrow.Update(nullptr, nullptr, nullptr, nullptr);
	return Arms != nullptr;
}

// A lit torch or lantern is carried in sight, weapon out or not (B-101): in the left hand, which holds it as the data has it, brought far enough
// into the picture to be seen. It hung in the air there without a hand (the owner, 31 December).
void UAshFirstPersonComponent::Carry(const ash::esm::BaseObject* Lit, float DeltaTime)
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	const FString Model = Lit ? FString(UTF8_TO_TCHAR(Lit->model.c_str())) : FString();
	if (Model != TorchModel || (Torch && Arms && Torch->GetAttachParent() != Arms))
	{
		if (Torch) Torch->DestroyComponent();
		Torch = nullptr;
		TorchModel = Model;
		if (UStaticMesh* Mesh = Lit && P && Arms ? UAshCombatSubsystem::ItemMesh(this, Model) : nullptr)
		{
			Torch = NewObject<UStaticMeshComponent>(P);
			Torch->SetStaticMesh(Mesh);
			Torch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Torch->SetCastShadow(false);
			Torch->SetupAttachment(Arms, TEXT("Left Hand"));  // in the fist: the bone of the shield lies on the forearm
			Torch->RegisterComponent();
		}
	}
	if (!Torch) return;
	// It hangs plumb whichever way one looks, swings with the steps and lags behind a turn.
	const float Steps = FMath::Min(1.f, float(P->GetVelocity().Size2D()) / 400.f);
	Swing += DeltaTime * (3.f + 5.f * Steps);
	const float View = float(P->GetControlRotation().Yaw);
	Lag = FMath::FInterpTo(Lag + FMath::FindDeltaAngleDegrees(View, SawYaw), 0.f, DeltaTime, 7.f);
	SawYaw = View;
	Torch->SetWorldRotation(FQuat(FRotator(0.f, View, 0.f)) * FQuat(FRotator((0.8f + 2.f * Steps) * FMath::Sin(Swing * 0.5f), 0.f, -4.f + FMath::Clamp(Lag, -12.f, 12.f) * 0.7f + (0.6f + 1.6f * Steps) * FMath::Sin(Swing))) * FQuat(FRotator(0.f, 90.f, 0.f)));
}

void UAshFirstPersonComponent::FollowEye()
{
	// The skeleton carries the eye point, and the clips move the body about it. The model faces 90 degrees away from
	// an Unreal camera.
	const FQuat Turn(FRotator(0.f, 90.f, 0.f));
	const FVector Eye = Arms->GetBoneIndex(TEXT("Camera")) != INDEX_NONE ? Arms->GetBoneLocationByName(TEXT("Camera"), EBoneSpaces::ComponentSpace) : FVector(0.f, 0.f, 165.f);
	// A shield held up is as wide as the view: it is held lower and to the left, so that one sees whom one guards against.
	Arms->SetRelativeLocationAndRotation(-Turn.RotateVector(Eye) + Guard * FVector(14.f, -24.f, -17.f), Turn);
}

// Where the shield is while it is only carried: right, forwards, up of where it is held up (cm).
static FVector GShieldEdge(-30.f, 12.f, -20.f);
static FAutoConsoleCommand GAshShieldEdgeCmd(TEXT("Ash.ShieldEdge"), TEXT("Ash.ShieldEdge <right> <forwards> <up>: where the shield is carried before one's own eyes, cm from where it is held up (to look at it)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num() > 2) GShieldEdge = FVector(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2])); }));

// The same for a torch or lantern: from where the movement of the data has the hand, which is at the very edge of the picture.
static FVector GLightEdge(4.f, 0.f, 8.f);
constexpr float kLanternUp = 13.f;  // a lantern hangs below the hand, a torch stands above it
static FAutoConsoleCommand GAshLightEdgeCmd(TEXT("Ash.LightEdge"), TEXT("Ash.LightEdge <right> <forwards> <up>: where a torch or lantern is carried before one's own eyes, cm from where the data has it (to look at it)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num() > 2) GLightEdge = FVector(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2])); }));

// The left arm holds a light in sight, or the rim of the shield in the lower left corner while the weapon is out (the owner's wishes). A weapon for both
// hands needs that arm, and so do fists when they strike. Who parries with a light in that hand raises it a little and keeps hold of it.
void UAshFirstPersonComponent::CarryLeft(const FAshArmsState& State, float DeltaTime)
{
	const UAshInventorySubsystem* Worn = UAshInventorySubsystem::Get(this);
	const int32 Type = State.Weapon && State.Weapon->weapon ? State.Weapon->weapon->type : -1;
	const bool bOneHand = Type < 0 ? State.WindUp < 0.f && State.Swing < 0.f : Type == 0 || Type == 1 || Type == 3 || Type == 7 || Type == 11;
	const bool bPerson = Skeleton.Contains(TEXT("base_anim"));
	const bool bShield = Worn && Worn->Equipped.Contains(TEXT("armor8")) && !State.Torch && bPerson && bOneHand && State.bReady;
	UAshClip* Wants = !bPerson ? nullptr : State.Torch ? Find(TEXT("Torch")) : bShield ? Find(TEXT("Shield"), TEXT("Block Start|Block Hit")) : nullptr;
	if (Wants && Wants != LeftDoes) { LeftDoes = Wants; Carried = 0.f; }
	Carried = LeftDoes ? FMath::FInterpConstantTo(Carried, Wants ? 1.f : 0.f, DeltaTime, 5.f) : 0.f;
	Raised = FMath::FInterpTo(Raised, State.Torch && State.bBlocking ? 1.f : 0.f, DeltaTime, 12.f);
	const bool bLight = LeftDoes && LeftDoes->Named.Equals(TEXT("Torch"), ESearchCase::IgnoreCase);
	const bool bHangs = Torch && Torch->GetStaticMesh() && Torch->GetStaticMesh()->GetBoundingBox().Max.Z < 12.0;
	const FVector Off = bLight ? GLightEdge + FVector(bHangs ? -4.f : 0.f, 0.f, bHangs ? kLanternUp : 0.f) + Raised * FVector(4.f, 0.f, 6.f) : GShieldEdge * (1.f - Guard);
	Arms->Hold(LeftDoes, FMath::SmoothStep(0.f, 1.f, Carried), FVector(Off.X, -Off.Y, Off.Z));
	Carry(State.Torch, DeltaTime);
}

void UAshFirstPersonComponent::Update(const FAshArmsState& State, float DeltaTime)
{
	const UAshInventorySubsystem* Worn = UAshInventorySubsystem::Get(this);
	Guard = FMath::FInterpTo(Guard, State.bBlocking && State.bReady && Worn && Worn->Equipped.Contains(TEXT("armor8")) ? 1.f : 0.f, DeltaTime, 16.f);
	if (State.Cast >= 0.f && Build(nullptr))
	{
		Arms->SetVisibility(true, true);
		if (State.Torch || Torch) CarryLeft(State, DeltaTime);
		if (UAshClip* Clip = Find(TEXT("SpellCast"), FString::Printf(TEXT("%s Start|%s Stop"), State.CastWay, State.CastWay)))
		{
			PlayOnce(Clip, false);
			Arms->Seek(FMath::Clamp(State.Cast, 0.f, 1.f) * Clip->Length);
			LastCast = Clip;
		}
		EquipLeft = 0.f;
		FollowEye();
		return;
	}
	// At a lock or a trap: the pick or the probe in the hand, moved as the data has it (B-101).
	if (State.Tool && Build(State.Tool))
	{
		Arms->SetVisibility(true, true);
		if (State.Torch || Torch) CarryLeft(State, DeltaTime);
		if (UAshClip* Clip = Find(TEXT("PickProbe"), TEXT("Start|Stop")))
		{
			PlayOnce(Clip, false);
			Arms->Seek(FMath::Clamp(State.Work, 0.f, 1.f) * Clip->Length);
		}
		EquipLeft = 0.f;
		FollowEye();
		return;
	}
	if (!State.bReady && State.Torch && Build(nullptr))
	{
		// Nothing in the right hand: that arm hangs, out of the picture.
		Arms->SetVisibility(true, true);
		CarryLeft(State, DeltaTime);
		PlayOnce(Find(TEXT("Idle")), true);
		bWasReady = false;
		FollowEye();
		return;
	}
	if (!State.bReady)
	{
		if (Torch) Carry(nullptr, DeltaTime);
		if (Arms) Arms->SetVisibility(false, true);
		bWasReady = false;
		return;
	}
	if (!Build(State.Weapon)) return;
	Arms->SetVisibility(true, true);
	CarryLeft(State, DeltaTime);
	FString Suffix, Group;
	AshWeaponClips(State.Weapon, Suffix, Group);
	const bool bShoots = State.Weapon && State.Weapon->weapon && State.Weapon->weapon->type >= 9;
	const TCHAR* Sub = bShoots ? TEXT("Shoot") : State.Attack == 1 ? TEXT("Slash") : State.Attack == 2 ? TEXT("Thrust") : TEXT("Chop");
	auto Range = [Sub](const TCHAR* From, const TCHAR* To) { return FString::Printf(TEXT("%s %s|%s %s"), Sub, From, Sub, To); };
	auto Scrub = [this](UAshClip* Clip, float U) {
		if (!Clip) return;
		PlayOnce(Clip, false);
		Arms->Seek(FMath::Clamp(U, 0.f, 1.f) * Clip->Length);
	};

	if (!bWasReady)
	{
		bWasReady = true;
		if (UAshClip* Draw = Find(Group, TEXT("Equip Start|Equip Stop")))
		{
			Playing = nullptr;
			PlayOnce(Draw, false);
			EquipLeft = Draw->Length;
		}
	}
	if (State.WindUp >= 0.f)
	{
		EquipLeft = 0.f;
		Scrub(Find(Group, Range(TEXT("Start"), TEXT("Max Attack"))), State.WindUp);
	}
	else if (State.Swing >= 0.f)
	{
		EquipLeft = 0.f;
		if (bShoots)
		{
			if (State.Swing < State.HitAt) Scrub(Find(Group, Range(TEXT("Max Attack"), TEXT("Release"))), State.Swing / State.HitAt);
			else Scrub(Find(Group, Range(TEXT("Follow Start"), TEXT("Follow Stop"))), (State.Swing - State.HitAt) / (State.SwingEnd - State.HitAt));
		}
		else if (State.Swing < State.HitAt) Scrub(Find(Group, Range(TEXT("Max Attack"), TEXT("Hit"))), State.Swing / State.HitAt);
		else Scrub(Find(Group, Range(TEXT("Small Follow Start"), TEXT("Small Follow Stop"))), (State.Swing - State.HitAt) / (State.SwingEnd - State.HitAt));
	}
	else if (State.bBlocking)
	{
		EquipLeft = 0.f;
		Scrub(Find(TEXT("Shield"), TEXT("Block Start|Block Hit")), 1.f);
	}
	else if ((EquipLeft -= DeltaTime) <= 0.f)
	{
		// Standing, walking or running, by how the player moves relative to where they look.
		const AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
		const FVector V = P->Camera->GetComponentRotation().UnrotateVector(P->GetVelocity());
		UAshClip* Clip = nullptr;
		if (V.Size2D() > 20.f)
		{
			const TCHAR* Way = FMath::Abs(V.X) >= FMath::Abs(V.Y) ? (V.X >= 0.f ? TEXT("Forward") : TEXT("Back")) : (V.Y >= 0.f ? TEXT("Right") : TEXT("Left"));
			Clip = Find(FString(V.Size2D() > 320.f ? TEXT("Run") : TEXT("Walk")) + Way + Suffix);
		}
		if (!Clip) Clip = Find(TEXT("Idle") + Suffix);
		PlayOnce(Clip, true);
	}
	FollowEye();
	Arrow.Update(Held, State.Weapon, State.Ammo, Arms);
}

FString UAshFirstPersonComponent::Showing() const
{
	return Arms && Arms->IsVisible() ? Skeleton + TEXT(" ") + (Playing ? Playing->Named : FString(TEXT("still"))) : FString(TEXT("none"));
}

float UAshFirstPersonComponent::LightFromHand() const
{
	return Torch && Arms && Torch->IsVisible() ? float(FVector::Dist(Torch->GetComponentLocation(), Arms->GetBoneLocationByName(TEXT("Left Hand"), EBoneSpaces::WorldSpace))) : -1.f;
}
