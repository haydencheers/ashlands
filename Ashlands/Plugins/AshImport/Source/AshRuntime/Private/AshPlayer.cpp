#include "AshPlayer.h"
#include "AshRide.h"
#include "ash/world/LandEdges.h"
#include "AshUnits.h"

#include "Misc/ScopeExit.h"
#include "AshStorm.h"
#include "AshSky.h"
#include "AshWerewolf.h"
#include "AshReference.h"
#include "AshUnits.h"
#include "AshScripts.h"
#include "TimerManager.h"
#include "AshGamepad.h"
#include "AshHandy.h"
#include "AshOptions.h"
#include "AshRules.h"
#include "AshHold.h"
#include "AshPerks.h"
#include "AshVoice.h"
#include "AshQuickKeys.h"
#include "AshWheel.h"
#include "AshMessages.h"
#include "AshMap.h"
#include "AshMagic.h"
#include "AshSpellShow.h"
#include "AshServices.h"
#include "Components/PointLightComponent.h"
#include "AshAssets.h"
#include "AshCells.h"
#include "AshLook.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "AshSave.h"
#include "AshSound.h"
#include "ash/combat/Combat.h"
#include "ash/combat/Crime.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/Actors.h"

#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshCharacter.h"
#include "AshFade.h"
#include "AshCombat.h"
#include "AshScripts.h"
#include "Engine/GameInstance.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "InputCoreTypes.h"
#include "AshSoundGen.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/CapsuleComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPlayer, Log, All);

AAshPlayerCharacter::AAshPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	// About 1.8 m tall; eyes at about 1.65 m (I: a remaster choice, close to an average NPC at scale 1).
	GetCapsuleComponent()->InitCapsuleSize(34.f, 90.f);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 75.f));
	Camera->bUsePawnControlRotation = true;
	bUseControllerRotationYaw = true;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->MaxWalkSpeed = WalkSpeed;
	M->MaxFlySpeed = FlySpeed;
	M->JumpZVelocity = 450.f;
	M->AirControl = 0.3f;
	M->MaxStepHeight = 45.f;  // the wander component's step limit too
	M->SetWalkableFloorAngle(50.f);
	M->BrakingDecelerationFlying = 4000.f;
	M->GetNavAgentPropertiesRef().bCanCrouch = true;
	M->SetCrouchedHalfHeight(62.f);
}

void AAshPlayerCharacter::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	Input->BindAxisKey(EKeys::MouseX, this, &AAshPlayerCharacter::LookYaw);
	Input->BindAxisKey(EKeys::MouseY, this, &AAshPlayerCharacter::LookPitch);
	Input->BindKey(AshOptions::Key(TEXT("Run")), IE_Pressed, this, &AAshPlayerCharacter::RunPressed);
	Input->BindKey(AshOptions::Key(TEXT("Run")), IE_Released, this, &AAshPlayerCharacter::RunReleased);
	Input->BindKey(AshOptions::Key(TEXT("Jump")), IE_Pressed, this, &AAshPlayerCharacter::JumpPressed);
	Input->BindKey(AshOptions::Key(TEXT("Jump")), IE_Released, this, &ACharacter::StopJumping);
	Input->BindKey(EKeys::F10, IE_Pressed, this, &AAshPlayerCharacter::ToggleFly);  // development; F is Ready Item
	Input->BindKey(AshOptions::Key(TEXT("Quick save")), IE_Pressed, this, &AAshPlayerCharacter::QuickSave);
	Input->BindKey(AshOptions::Key(TEXT("Quick load")), IE_Pressed, this, &AAshPlayerCharacter::QuickLoad);
	Input->BindKey(AshOptions::Key(TEXT("Game menu")), IE_Pressed, this, &AAshPlayerCharacter::OpenGameMenu);
	Input->BindKey(AshOptions::Key(TEXT("Cast")), IE_Pressed, this, &AAshPlayerCharacter::CastPressed);
	Input->BindKey(AshOptions::Key(TEXT("Magic")), IE_Pressed, this, &AAshPlayerCharacter::OpenMagicMenu);
	Input->BindKey(AshOptions::Key(TEXT("Journal")), IE_Pressed, this, &AAshPlayerCharacter::ToggleJournal);
	Input->BindKey(AshOptions::Key(TEXT("Map")), IE_Pressed, this, &AAshPlayerCharacter::ToggleMap);
	// Xbox controller (AshGamepad.h; A is bound with E in AshDoors.cpp).
	Input->BindKey(AshOptions::Key(TEXT("Pad jump")), IE_Pressed, this, &AAshPlayerCharacter::JumpPressed);
	Input->BindKey(AshOptions::Key(TEXT("Pad jump")), IE_Released, this, &ACharacter::StopJumping);
	Input->BindKey(AshOptions::Key(TEXT("Pad ready weapon")), IE_Pressed, this, &AAshPlayerCharacter::ReadyWeaponPressed);
	Input->BindKey(AshOptions::Key(TEXT("Pad character menu")), IE_Pressed, this, &AAshPlayerCharacter::OpenCharacterMenu);
	Input->BindKey(AshOptions::Key(TEXT("Pad attack")), IE_Pressed, this, &AAshPlayerCharacter::AttackPressed);
	Input->BindKey(AshOptions::Key(TEXT("Pad attack")), IE_Released, this, &AAshPlayerCharacter::AttackReleased);
	Input->BindKey(AshOptions::Key(TEXT("Pad block")), IE_Pressed, this, &AAshPlayerCharacter::BlockPressed);
	Input->BindKey(AshOptions::Key(TEXT("Pad block")), IE_Released, this, &AAshPlayerCharacter::BlockReleased);
	Input->BindKey(AshOptions::Key(TEXT("Pad cast")), IE_Pressed, this, &AAshPlayerCharacter::CastPressed);
	Input->BindKey(AshOptions::Key(TEXT("Pad journal")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<5>);
	Input->BindKey(AshOptions::Key(TEXT("Pad always run")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<6>);
	Input->BindKey(AshOptions::Key(TEXT("Next weapon")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<1>);
	Input->BindKey(AshOptions::Key(TEXT("Previous weapon")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<2>);
	Input->BindKey(AshOptions::Key(TEXT("Next spell")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<3>);
	Input->BindKey(AshOptions::Key(TEXT("Previous spell")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<4>);
	Input->BindKey(AshOptions::Key(TEXT("Hide the display")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<5>);
	Input->BindKey(AshOptions::Key(TEXT("Take a picture")), IE_Pressed, this, &AAshPlayerCharacter::HandyKey<6>);
	Input->BindKey(AshOptions::Key(TEXT("Always run")), IE_Pressed, this, &AAshPlayerCharacter::ToggleRun);    // always run
	Input->BindKey(AshOptions::Key(TEXT("Walk on by itself")), IE_Pressed, this, &AAshPlayerCharacter::ToggleAutoMove);
	Input->BindKey(AshOptions::Key(TEXT("View")), IE_Pressed, this, &AAshPlayerCharacter::ToggleView);
	Input->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AAshPlayerCharacter::ZoomIn);
	Input->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AAshPlayerCharacter::ZoomOut);
	Input->BindKey(AshOptions::Key(TEXT("Pad sneak")), IE_Pressed, this, &AAshPlayerCharacter::ToggleSneak);
	Input->BindKey(AshOptions::Key(TEXT("Pad map and view")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<7>);
	Input->BindKey(AshOptions::Key(TEXT("Pad map and view")), IE_Released, this, &AAshPlayerCharacter::ViewReleased);
	Input->BindKey(AshOptions::Key(TEXT("Pad game menu")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<8>);
	Input->BindKey(AshOptions::Key(TEXT("Pad next weapon")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<1>);
	Input->BindKey(AshOptions::Key(TEXT("Pad next spell")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<2>);
	Input->BindKey(AshOptions::Key(TEXT("Pad rest")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<3>);
	Input->BindKey(AshOptions::Key(TEXT("Pad quick wheel")), IE_Pressed, this, &AAshPlayerCharacter::PadKey<4>);
	Input->BindKey(AshOptions::Key(TEXT("Call your mount")), IE_Pressed, this, &AAshPlayerCharacter::CallMount);
	Input->BindKey(AshOptions::Key(TEXT("Quick wheel")), IE_Pressed, this, &AAshPlayerCharacter::OpenWheel);
	Input->BindKey(AshOptions::Key(TEXT("Character")), IE_Pressed, this, &AAshPlayerCharacter::ToggleSheet);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 1")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<1>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 2")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<2>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 3")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<3>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 4")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<4>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 5")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<5>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 6")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<6>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 7")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<7>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 8")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<8>);
	Input->BindKey(AshOptions::Key(TEXT("Quick key 9")), IE_Pressed, this, &AAshPlayerCharacter::QuickKey<9>);
	Input->BindKey(AshOptions::Key(TEXT("Ready weapon")), IE_Pressed, this, &AAshPlayerCharacter::ReadyWeaponPressed);
	Input->BindKey(AshOptions::Key(TEXT("Attack")), IE_Pressed, this, &AAshPlayerCharacter::AttackPressed);
	Input->BindKey(AshOptions::Key(TEXT("Attack")), IE_Released, this, &AAshPlayerCharacter::AttackReleased);
	Input->BindKey(AshOptions::Key(TEXT("Sneak")), IE_Pressed, this, &AAshPlayerCharacter::SneakPressed);
	Input->BindKey(AshOptions::Key(TEXT("Sneak")), IE_Released, this, &AAshPlayerCharacter::SneakReleased);
	Input->BindKey(AshOptions::Key(TEXT("Block")), IE_Pressed, this, &AAshPlayerCharacter::BlockPressed);
	Input->BindKey(AshOptions::Key(TEXT("Block")), IE_Released, this, &AAshPlayerCharacter::BlockReleased);
	Input->BindKey(AshOptions::Key(TEXT("Inventory")), IE_Pressed, this, &AAshPlayerCharacter::ToggleInventory);
	Input->BindKey(AshOptions::Key(TEXT("Inventory, second key")), IE_Pressed, this, &AAshPlayerCharacter::ToggleInventory);
}

void AAshPlayerCharacter::Rebind()
{
	if (!InputComponent) return;
	InputComponent->KeyBindings.Reset();
	InputComponent->AxisKeyBindings.Reset();
	SetupPlayerInputComponent(InputComponent);
}

void AAshPlayerCharacter::OpenGameMenu() { if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(this)) S->OpenMenu(); }
void AAshPlayerCharacter::QuickSave() { if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(this)) S->QuickSave(); }
void AAshPlayerCharacter::QuickLoad() { if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(this)) S->QuickLoad(); }

static bool GRunsOn = false, GRunByKey = false;

void AAshPlayerCharacter::ToggleRun() { GRunByKey = false; SetRun(!bRun); }
void AAshPlayerCharacter::RunPressed() { SetRun(GRunByKey = true); }

constexpr float kDodgeFor = 0.32f, kDodgeSpeed = 800.f;  // s, cm/s at its beginning: some two metres
void AAshPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	SetSneaking(false);  // a new place, a new pawn: it stands
	if (const UAshCombatSubsystem* Combat = UAshCombatSubsystem::Get(this)) Breath = FMath::Clamp(Combat->Air, 0.f, kBreathSeconds);
	bRun = GRunsOn;
	// A key let go while the place loaded tells nobody.
	if (const FKey By = AshOptions::Key(TEXT("Run")); bRun && GRunByKey && FSlateApplication::IsInitialized() && (By == EKeys::LeftShift || By == EKeys::RightShift) && !FSlateApplication::Get().GetModifierKeys().IsShiftDown()) SetRun(false);
	bBehind = AshOptions::Behind();
	WantAway = AshOptions::BehindAway();
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bViewSwitch) bBehind = false;
	// Waking on the prison ship is a new game: the opening scripts unlock the interface as they go.
	if (GetWorld() && (GetWorld()->GetMapName().Contains(TEXT("imperial_prison_ship")) || FAshCellBuilder::UrlCell(GetWorld()) == TEXT("imperial_prison_ship")))
		if (const UAshSaveSubsystem* Sv = UAshSaveSubsystem::Get(this); !Sv || !Sv->IsLoading())
			if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this)) Ch->BeginNewGame();
	// Footsteps are chosen as they fall (Step); swimming uses "Swim Left/Right".
	SoundSet = NewObject<UAshSoundSet>(this);
	SoundSet->Sounds.SetNum(int32(EAshSoundGen::Count));
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	auto Own = [&](const std::string& Id) -> USoundBase* {
		const ash::esm::SoundData* SD = Db ? Db->findSound(Id) : nullptr;
		return SD ? AshSoundAsset(this, FString(UTF8_TO_TCHAR(SD->file.c_str())), false, SD->volume / 255.f) : nullptr;
	};
	SoundSet->Sounds[int32(EAshSoundGen::SwimLeft)] = Own("Swim Left");
	SoundSet->Sounds[int32(EAshSoundGen::SwimRight)] = Own("Swim Right");
	SoundSet->Sounds[int32(EAshSoundGen::Land)] = Own("DefaultLand");
	SoundSet->Splash = Own("DefaultLandWater");
	// The water's look is one for all places: whoever left the last one under water left it as seen from below, flat and dull.
	if (UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this)) Assets->LookFromUnderWater(false);
	// Water level: the top of the level's water plane (tagged "AshWater" by the importer).
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		if (It->ActorHasTag(TEXT("AshWater")))
		{
			FVector Origin, Extent;
			It->GetActorBounds(false, Origin, Extent);
			It->SetActorEnableCollision(false);  // levels imported before the water profile fix
			bHasWater = true;
			WaterLevel = float(Origin.Z + Extent.Z);
			break;
		}
}

// Player sounds (remaster rules, I): a step every stride (75 cm walking, 120 cm running) on the ground, wading
// steps when the feet are under water, a swim stroke every 0.9 s while swimming and moving, and a landing sound
// (or a splash into water) after a fall of more than 300 cm/s. Non-spatial, so they sit in the listener's head.
// Each place has a player character of its own: whoever ran into a door runs on behind it.

void AAshPlayerCharacter::SetRun(bool b) { bRun = GRunsOn = b; }

void AAshPlayerCharacter::PlayOwnSound(USoundBase* Sound, float Volume, float Pitch)
{
	if (!Sound) return;
	UGameplayStatics::PlaySound2D(this, Sound, Volume * FMath::FRandRange(0.8f, 1.f), Pitch * FMath::FRandRange(0.93f, 1.07f));  // no two quite alike
	UE_LOG(LogAshPlayer, Verbose, TEXT("Sound %s"), *Sound->GetName());
}

void AAshPlayerCharacter::UpdateSounds(float DeltaTime)
{
	if (!SoundSet || bDevFly) return;
	const float Speed = float(GetVelocity().Size2D());
	if (bSwimming)
	{
		StrideDistance = 0.f;
		StrokeTime = Speed > 40.f ? StrokeTime + DeltaTime : 0.65f;  // the first stroke comes soon after starting
		if (StrokeTime >= 0.9f)
		{
			StrokeTime = 0.f;
			PlayOwnSound(SoundSet->SoundFor(bLeftNext ? EAshSoundGen::SwimLeft : EAshSoundGen::SwimRight), 0.5f);
			bLeftNext = !bLeftNext;
		}
		return;
	}
	if (!GetCharacterMovement()->IsMovingOnGround() || Speed < 20.f) { StrideDistance = 0.f; return; }
	StrideDistance += Speed * DeltaTime;
	const float Stride = Speed > (WalkSpeed + RunSpeed) * 0.5f ? 120.f : 75.f;
	if (StrideDistance < Stride) return;
	StrideDistance = 0.f;
	const float FeetZ = float(GetActorLocation().Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const bool bWading = bHasWater && FeetZ < WaterLevel;
	Step(bWading);
}

// Left and right by turns, by what is on the feet as for everyone else (spec/esm.md §4.11). The data has no step for mud:
// it gets the water one, slower and so thicker (remaster rule, I).
namespace { constexpr int32 kSneakSkill = 19; }

void AAshPlayerCharacter::Step(bool bWading)
{
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	if (!Db) return;
	const bool bMud = !bWading && InMire();
	// Rain that stands on the ground: the step of the boots, and the water with it, lighter than when one wades.
	const UAshStormComponent* Storm = bWading || bMud ? nullptr : UAshStormComponent::Of(GetWorld());
	const FVector Feet = GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const bool bPuddle = Storm && Storm->PuddleAt(Feet, float(GetCharacterMovement()->CurrentFloor.HitResult.ImpactNormal.Z)) > 0.15f;
	if (bPuddle)
		if (const ash::esm::SoundData* Wet = Db->findSound(bLeftNext ? "FootWaterLeft" : "FootWaterRight"))
			PlayOwnSound(AshSoundAsset(this, FString(UTF8_TO_TCHAR(Wet->file.c_str())), false, Wet->volume / 255.f), 0.32f, 1.15f);
	const UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	const FString* Boots = Inv ? Inv->Equipped.Find(TEXT("armor5")) : nullptr;
	const std::string Id = bWading || bMud ? (bLeftNext ? "FootWaterLeft" : "FootWaterRight")
		: ash::esm::footstepSound(ash::esm::bootsFootstepClass(*Db, Boots ? Db->findBase(TCHAR_TO_UTF8(**Boots)) : nullptr), bLeftNext);
	if (const ash::esm::SoundData* SD = Db->findSound(Id))
		PlayOwnSound(AshSoundAsset(this, FString(UTF8_TO_TCHAR(SD->file.c_str())), false, SD->volume / 255.f), 0.45f, bMud ? 0.75f : 1.f);
	LastStep = FString(UTF8_TO_TCHAR(Id.c_str())) + (bMud ? TEXT(" in mud") : bPuddle ? TEXT(" in a puddle") : TEXT(""));
	bLeftNext = !bLeftNext;
	if (UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this))
		Cb->MakeNoise(ash::combat::stepReach(Cb->PlayerStats().skills[kSneakSkill], bIsCrouched, bRun, HeavyShare()) * (bWading ? 1.3f : 1.f) * (AshPerks::Has(GetGameInstance(), AshPerks::Sneak, 50) ? 0.5f : 1.f)
			* (AshPerks::Has(GetGameInstance(), AshPerks::LightArmor, 25) && AshPerks::FullSuit(GetGameInstance(), AshPerks::LightArmor) ? 0.67f : 1.f));
}

// How much of what they wear is heavy armour, 0 to 1, medium counting half.
float AAshPlayerCharacter::HeavyShare() const
{
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	const UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	if (!Db || !Inv) return 0.f;
	float Sum = 0.f;
	for (const auto& [Slot, Id] : Inv->Equipped)
		if (Slot.StartsWith(TEXT("armor")))
			if (const ash::esm::BaseObject* B = Db->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable)
			{
				const int32 Kind = ash::combat::armorSkill(*Db, *B);
				Sum += Kind == 3 ? 1.f : Kind == 2 ? (AshPerks::Has(GetGameInstance(), AshPerks::MediumArmor, 25) ? 0.25f : 0.5f) : 0.f;
			}
	return FMath::Clamp(Sum / 7.f, 0.f, 1.f);
}

bool AAshPlayerCharacter::InMire() const
{
	constexpr float kMudTop = 17.f * AshConvert::DefaultUnitScale;  // the mud's surface in the pool's model (O)
	const AActor* On = GetCharacterMovement()->CurrentFloor.HitResult.GetActor();
	const UAshReferenceComponent* R = On ? On->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (!R || !R->Script.ToString().Equals(TEXT("sound_mud_bubbles"), ESearchCase::IgnoreCase)) return false;
	const FVector Feet = GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	return On->GetActorTransform().InverseTransformPosition(Feet).Z < kMudTop;
}

namespace { constexpr int32 kAthleticsSkill = 8, kAcrobaticsSkill = 20; }  // SKIL order

void AAshPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	const float Fall = -float(GetCharacterMovement()->Velocity.Z);
	UE_LOG(LogAshPlayer, Verbose, TEXT("Landed at %.0f cm/s"), Fall);
	if (SoundSet && !bDevFly && Fall > 300.f) PlayOwnSound(SoundSet->SoundFor(EAshSoundGen::Land), 0.7f);
	if (!bDevFly && Fall > 300.f) if (UAshCombatSubsystem* Loud = UAshCombatSubsystem::Get(this)) Loud->MakeNoise(FMath::Min(2500.f, Fall * 1.6f));
	UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this);
	UAshCombatSubsystem* Combat = UAshCombatSubsystem::Get(this);
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	if (bDevFly || !Ch || Fall <= 300.f) return;
	const float Skill = float(Ch->Pc().skills[kAcrobaticsSkill]);
	Ch->Practice(kAcrobaticsSkill, 1);  // a fall
	if (Mg && Mg->Movement().bSlowFall) return;
	// By the height fallen, not the speed at the end, which a slope or ledge struck on the way takes off.
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Sc->World() || !Combat) return;
	const float Height = FMath::Max(0.f, FallTop - float(GetActorLocation().Z));
	if (Height < 1000.f && AshPerks::Has(GetGameInstance(), AshPerks::Acrobatics, 50)) return;
	const float Hurt = ash::combat::fallDamage(*Sc->World(), Height / AshConvert::DefaultUnitScale, int32(Skill)) * (AshPerks::Has(GetGameInstance(), AshPerks::Acrobatics, 25) ? 0.75f : 1.f)
		* (AshPerks::Has(GetGameInstance(), AshPerks::HeavyArmor, 75) && AshPerks::FullSuit(GetGameInstance(), AshPerks::HeavyArmor) ? 0.5f : 1.f);
	if (Hurt <= 0.f) return;
	UE_LOG(LogAshPlayer, Display, TEXT("Fell %.0f cm: %.1f damage"), Height, Hurt);
	Combat->HurtPlayer(Hurt);
}

void AAshPlayerCharacter::ToggleFly()
{
	bDevFly = !bDevFly;
	bSwimming = false;
	GetCharacterMovement()->SetMovementMode(bDevFly ? MOVE_Flying : MOVE_Falling);
	SetActorEnableCollision(!bDevFly);  // flying passes through everything, as the old spectator did
	UE_LOG(LogAshPlayer, Display, TEXT("Flying %s"), bDevFly ? TEXT("on") : TEXT("off"));
}

// Swimming (remaster rules, I): flying movement with no gravity once the water is chest high. W swims where the
// camera looks (so looking down dives), Space rises, and the swimmer floats up to the surface without input but
// cannot leave the water upwards unless the ground is underfoot (wading out up a slope). The camera tints when
// it is below the surface.
void AAshPlayerCharacter::UpdateSwimming(FVector2D In, float InUp)
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	const float Depth = WaterLevel - float(GetActorLocation().Z);  // capsule centre below the surface
	if (!bSwimming && Depth > SwimEnterDepth)
	{
		bSwimming = true;
		if (SoundSet && M->Velocity.Z < -300.f) PlayOwnSound(SoundSet->Splash, 0.7f);
		M->SetMovementMode(MOVE_Flying);
		M->Velocity *= 0.3f;  // the splash takes the speed out of a fall
		UE_LOG(LogAshPlayer, Verbose, TEXT("Swimming at depth %.0f"), Depth);
	}
	else if (bSwimming && Depth < SwimExitDepth)
	{
		bSwimming = false;
		M->SetMovementMode(MOVE_Falling);
		UE_LOG(LogAshPlayer, Verbose, TEXT("Left the water"));
	}
	if (bSwimming)
	{
		M->MaxFlySpeed = SwimSpeed * SwimShare * (bRun ? 1.5f : 1.f) * (AshPerks::Has(GetGameInstance(), AshPerks::Athletics, 25) ? 1.2f : 1.f);
		M->BrakingDecelerationFlying = 600.f;
		const FRotator View = GetControlRotation();
		AddMovementInput(View.Vector(), In.X);
		AddMovementInput(FRotationMatrix(View).GetUnitAxis(EAxis::Y), In.Y);
		const bool bJump = bPressedJump;
		if (bJump || InUp > 0.f) AddMovementInput(FVector::UpVector, 1.f);
		else if (Depth > SwimEnterDepth + 5.f && In.X <= 0.f) AddMovementInput(FVector::UpVector, 0.35f);  // float up
		// Hold at the surface: no rising past it in open water.
		if (Depth < SwimEnterDepth && M->Velocity.Z > 0.f)
		{
			FHitResult Floor;
			const FVector Feet = GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			const bool bGround = GetWorld()->LineTraceSingleByChannel(Floor, Feet, Feet - FVector(0, 0, 40.f), ECC_Visibility, FCollisionQueryParams(NAME_None, false, this));
			if (!bGround) M->Velocity.Z = 0.f;
		}
	}
	// Underwater tint on the camera.
	const bool bUnder = bHasWater && Camera->GetComponentLocation().Z < WaterLevel;  // a dry hold below the sea's height is no water
	if (bUnder != bCameraUnder)
	{
		bCameraUnder = bUnder;
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		PP.bOverride_ColorGain = bUnder;
		PP.ColorGain = FVector4(0.4f, 0.68f, 0.78f, 1.f);
		PP.bOverride_ColorSaturation = bUnder;
		PP.ColorSaturation = FVector4(0.7f, 0.7f, 0.7f, 1.f);
		Camera->PostProcessBlendWeight = 1.f;
		if (UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this)) Assets->LookFromUnderWater(bUnder);
		if (!FAshCellBuilder::IsUnderSky(GetWorld())) MurkInside(bUnder);  // outdoors the sky sees to the fog
		UE_LOG(LogAshPlayer, Verbose, TEXT("Camera %s water"), bUnder ? TEXT("under") : TEXT("above"));
	}
}

// Water in a room or a cave is as murky as outside: some fifteen metres (I).
void AAshPlayerCharacter::MurkInside(bool bUnder)
{
	TActorIterator<AExponentialHeightFog> It(GetWorld());
	AExponentialHeightFog* Fog = It ? *It : bUnder ? GetWorld()->SpawnActor<AExponentialHeightFog>() : nullptr;
	if (!Fog) return;
	UExponentialHeightFogComponent* C = Fog->GetComponent();
	if (bUnder)
	{
		DryFog = It ? C->FogDensity : 0.f;
		DryFogColour = C->FogInscatteringLuminance;
		C->SetFogDensity(AshLook::kMurk);
		C->SetFogInscatteringColor(FLinearColor(0.02f, 0.05f, 0.055f));
	}
	else
	{
		C->SetFogDensity(DryFog);
		C->SetFogInscatteringColor(DryFogColour);
	}
}

void AAshPlayerCharacter::SetSneaking(bool bSneak)
{
	if (bSneak && AshRide::GetOff(this)) return;
	if (bSneak) Crouch(); else UnCrouch();
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->bSneaking = bSneak;
}

static FAutoConsoleCommandWithWorldAndArgs GAshSneakCmd(TEXT("Ash.Sneak"), TEXT("Ash.Sneak 0|1"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr) P->SetSneaking(!A.Num() || A[0] != TEXT("0"));
	}));

void AAshPlayerCharacter::BlockPressed()
{
	if (AshHold::Holding()) { AshHold::Turn(true); return; }
	bSteadies = true;
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->SetBlocking(true);
}

void AAshPlayerCharacter::BlockReleased()
{
	AshHold::Turn(false);
	bSteadies = false;
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->SetBlocking(false);
}

void AAshPlayerCharacter::CastPressed()
{
	// Q also sinks when flying in development.
	if (UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this); Mg && !bDevFly) Mg->BeginCast();
}

void AAshPlayerCharacter::ToggleSheet()
{
	if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(this)) C->ToggleSheet();
}

void AAshPlayerCharacter::OpenWheel() { AshWheel::Press(GetGameInstance()); }

template <int32 N> void AAshPlayerCharacter::QuickKey() { AshQuickKeys::Use(GetGameInstance(), N); }

template <int32 N> void AAshPlayerCharacter::HandyKey()
{
	if (N <= 2) AshHandy::NextWeapon(GetGameInstance(), N == 1 ? 1 : -1);
	else if (N <= 4) AshHandy::NextSpell(GetGameInstance(), N == 3 ? 1 : -1);
	else if (N == 5) AshHandy::ToggleDisplay(GetGameInstance());
	else AshHandy::TakePicture(GetGameInstance());
}

template <int32 N> void AAshPlayerCharacter::PadKey()
{
	static const TCHAR* const Names[] = {TEXT("Pad next weapon"), TEXT("Pad next spell"), TEXT("Pad rest"), TEXT("Pad quick wheel"), TEXT("Pad journal"), TEXT("Pad always run"), TEXT("Pad map and view"), TEXT("Pad game menu")};
	if (AshHandy::WithTrigger(Cast<APlayerController>(GetController()), AshOptions::Key(Names[N - 1]))) return;
	if (N == 1) AshHandy::NextWeapon(GetGameInstance(), 1);
	else if (N == 2) AshHandy::NextSpell(GetGameInstance(), 1);
	else if (N == 3) OpenRest();
	else if (N == 4) OpenWheel();
	else if (N == 5) OpenJournalPad();
	else if (N == 6) ToggleRun();
	else if (N == 7) ViewPressed();  // let go: the map; held: the other view
	else OpenGameMenu();
}

void AAshPlayerCharacter::OpenMagicMenu()
{
	if (UAshServicesSubsystem* S = UAshServicesSubsystem::Get(this)) S->Open(TEXT("Magic"));
}

bool AAshPlayerCharacter::UpdateMagicMovement(FVector2D In, float InUp)
{
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	const FAshMagicMovement Magic = Mg ? Mg->Movement() : FAshMagicMovement();
	UCharacterMovementComponent* M = GetCharacterMovement();

	// Night Eye and Light.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	const UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(this);
	const float Sight = Looks ? Looks->Sight() : 0.f;  // Night Eye, blindness
	PP.bOverride_AutoExposureBias = Sight != 0.f;
	PP.AutoExposureBias = UAshSpellShowSubsystem::PlaceExposure(GetWorld()) + Sight;  // on top of what the place asks
	if (Sight != 0.f) Camera->PostProcessBlendWeight = 1.f;
	if (Magic.Light > 0.f && !MagicLight)
	{
		MagicLight = NewObject<UPointLightComponent>(this);
		MagicLight->SetupAttachment(GetCapsuleComponent());
		MagicLight->SetRelativeLocation(FVector(0.f, 0.f, 75.f));
		MagicLight->SetLightColor(FLinearColor(1.f, 0.9f, 0.75f));
		MagicLight->SetCastShadows(false);
		MagicLight->RegisterComponent();
	}
	if (MagicLight)
	{
		MagicLight->SetVisibility(Magic.Light > 0.f);
		MagicLight->SetIntensity(1500.f + 100.f * Magic.Light);
		MagicLight->SetAttenuationRadius(600.f + 20.f * Magic.Light);
	}

	// A carried torch or lantern.
	if (UAshInventorySubsystem* Carried = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
	{
		const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		if (!Sc || !Sc->IsMenuMode()) Carried->Burn(GetWorld()->GetDeltaSeconds());
		const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
		const ash::esm::BaseObject* B = D && !Carried->LitLight().IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Carried->LitLight())) : nullptr;
		if (B && B->light && !TorchLight)
		{
			TorchLight = NewObject<UPointLightComponent>(this);
			TorchLight->SetupAttachment(GetCapsuleComponent());
			TorchLight->SetRelativeLocation(FVector(30.f, -40.f, 65.f));  // in the left hand
			TorchLight->SetCastShadows(false);
			// Lit like the lights placed in the world (AshCells.cpp).
			TorchLight->bUseInverseSquaredFalloff = false;
			TorchLight->SetLightFalloffExponent(2.f);
			TorchLight->SetIntensityUnits(ELightUnits::Unitless);
			TorchLight->RegisterComponent();
		}
		if (TorchLight)
		{
			TorchLight->SetVisibility(B && B->light);
			if (B && B->light)
			{
				TorchLight->SetLightColor(FLinearColor::FromSRGBColor(FColor(B->light->r, B->light->g, B->light->b)));
				TorchLight->SetAttenuationRadius(FMath::Max(300.f, float(B->light->radius) * 1.42f * 1.5f));
				TorchLight->SetIntensity(1.5f);
			}
		}
	}

	const float FeetBelow = WaterLevel - (float(GetActorLocation().Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	// On the water's surface, coming from above (a swimmer has to be out of the water first).
	bool bOnWater = Magic.bWaterWalk && bHasWater && !bSwimming && FeetBelow > -4.f && FeetBelow < 60.f && M->Velocity.Z <= 1.f && !bPressedJump;
	if (bOnWater && M->IsMovingOnGround() && FeetBelow < 0.f) bOnWater = false;
	if (!Magic.bLevitate && !bOnWater)
	{
		if (bMagicHeld) { bMagicHeld = false; M->SetMovementMode(MOVE_Falling); }
		return false;
	}
	bSwimming = false;
	if (!bMagicHeld) { bMagicHeld = true; M->SetMovementMode(MOVE_Flying); M->Velocity.Z = 0.f; }
	M->BrakingDecelerationFlying = 4000.f;
	if (Magic.bLevitate)
	{
		M->MaxFlySpeed = WalkSpeed * Magic.Speed * (bRun ? 2.f : 1.f);
		const FRotator View = GetControlRotation();
		AddMovementInput(View.Vector(), In.X);
		AddMovementInput(FRotationMatrix(View).GetUnitAxis(EAxis::Y), In.Y);
		if (bPressedJump || InUp > 0.f) AddMovementInput(FVector::UpVector, 1.f);
	}
	else
	{
		M->MaxFlySpeed = bRun ? RunSpeed : WalkSpeed;
		M->Velocity.Z = 0.f;
		FVector At = GetActorLocation();
		At.Z = WaterLevel + GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 1.f;
		SetActorLocation(At, true);
		const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
		AddMovementInput(Yaw.Vector(), In.X);
		AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), In.Y);
	}
	return true;
}

// On the ground when knocked down: nothing moves them, and they see the world from there, tilted.
void AAshPlayerCharacter::UpdateFooting(float DeltaTime, FVector2D& In, float& InUp)
{
	const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this);
	const bool bDown = Cb && Cb->IsDown();
	if (bDown) { In = FVector2D::ZeroVector; InUp = 0.f; bAutoMove = false; }
	else if (Cb && Cb->IsStaggered()) In *= 0.25f;
	if (!bDown && Lying <= 0.f) return;
	Lying = FMath::FInterpConstantTo(Lying, bDown ? 1.f : 0.f, DeltaTime, bDown ? 4.f : 1.6f);
	const float Soft = FMath::SmoothStep(0.f, 1.f, Lying);
	EyeHeight = FMath::Lerp(75.f, bIsCrouched ? 0.f : -45.f, Soft);
	if (AController* C = GetController())
	{
		FRotator View = C->GetControlRotation();
		View.Roll = 28.f * Soft;
		C->SetControlRotation(View);
	}
}

void AAshPlayerCharacter::CallMount()
{
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	AshRide::Call(this);
}

bool AAshPlayerCharacter::IsRiding() const { return Ride && Ride->Riding(); }

FVector AAshPlayerCharacter::OwnEye() const { return GetActorLocation() + FVector(0.f, 0.f, EyeHeight); }

void AAshPlayerCharacter::SetBehind(bool b)
{
	if (bBehind == b) return;
	bBehind = b;
	if (b) WantAway = AshOptions::BehindAway();
	Away = b ? 60.f : 0.f;
	AshOptions::SetBehind(b);
	UE_LOG(LogAshPlayer, Display, TEXT("View from %s"), b ? TEXT("behind") : TEXT("their own eyes"));
}

void AAshPlayerCharacter::ToggleView()
{
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bViewSwitch) return;  // the opening, and scripts that forbid it
	SetBehind(!bBehind);
}

// The controller's View button: a tap opens the map, held it changes the view.
void AAshPlayerCharacter::ViewPressed() { ViewHeldSince = GetWorld()->GetRealTimeSeconds(); }
void AAshPlayerCharacter::ViewReleased()
{
	if (ViewHeldSince < 0.0) return;
	ViewHeldSince = -1.0;
	ToggleMap();
}

// The wheel: nearer, into their own eyes, and out again.
void AAshPlayerCharacter::Zoom(float By)
{
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bViewSwitch) return;
	if (!bBehind) { if (By > 0.f) { AshOptions::SetBehindAway(130.f); SetBehind(true); } return; }
	WantAway += By * 35.f;
	if (WantAway < 105.f) { SetBehind(false); return; }
	WantAway = FMath::Min(WantAway, 480.f);
	AshOptions::SetBehindAway(WantAway);
}

// Behind the right shoulder, as far as the wheel says, and nearer where a wall is in the way: at once in, slowly out.
static TAutoConsoleVariable<float> CVarAshIdleView(TEXT("Ash.IdleView"), -1.f, TEXT("Seconds without a touch until the view goes slowly round one's character: -1 as the data has it, 0 never"));

// Nothing touched for a while, in peace and with nothing open: the view goes slowly round the character, until any touch.
bool AAshPlayerCharacter::WatchIdle(float DeltaTime)
{
	const UGameInstance* GI = GetGameInstance();
	float After = CVarAshIdleView.GetValueOnGameThread();
	if (After < 0.f)
	{
		const UAshScriptSubsystem* Data = UAshScriptSubsystem::Get(this);
		After = FApp::IsUnattended() || !Data || !Data->World() ? 0.f : Data->World()->gameFloat("fVanityDelay", 30.f);
	}
	const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this);
	const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this);
	const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this);
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshSaveSubsystem* Saves = UAshSaveSubsystem::Get(this);
	const FRotator View = GetControlRotation();
	const double Touch = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetLastUserInteractionTime() : 0.0;
	const bool bTouched = Touch != LastTouch || !View.Equals(LastView, 0.02f) || FVector::DistSquared(GetActorLocation(), LastPlace) > 1.0;
	LastTouch = Touch;
	LastView = View;
	LastPlace = GetActorLocation();
	const bool bMay = After > 0.f && !bTouched && Sc && !Sc->IsMenuMode() && Cb && !Cb->IsPlayerDead() && !Cb->IsWeaponReady() && !bDevFly && !bSwimming && !AshFade::HoldsInput()
		&& !(Ch && !Ch->Controls.bControls) && !(State && State->Flags.Contains(TEXT("vanityoff"))) && !(Saves && (Saves->IsAtTitle() || Saves->InCombat()));
	LeftAlone = bMay ? LeftAlone + DeltaTime : 0.f;
	const bool bNow = bMay && LeftAlone >= After;
	if (bNow == bCircling) return bCircling;
	bCircling = bNow;
	CircleYaw = float(View.Yaw);
	Camera->bUsePawnControlRotation = !bCircling;
	if (!bCircling) Camera->SetWorldRotation(View);
	Away = WantAway;
	return bCircling;
}

// What is nearer than ten centimetres is not drawn. A drawn arrow comes closer than that, and one saw into its hollow end in the middle of the picture
// (the owner, 31 December). So then it begins a centimetre from the eye, and the shaft leaves the picture at its edge.
void AAshPlayerCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (const UAshCombatSubsystem* Bow = UAshCombatSubsystem::Get(this); Bow && Bow->DrawsBow()) OutResult.PerspectiveNearClipPlane = 1.f;
}

void AAshPlayerCharacter::PlaceView(float DeltaTime)
{
	if (ViewHeldSince >= 0.0 && GetWorld()->GetRealTimeSeconds() - ViewHeldSince > 0.4) { ViewHeldSince = -1.0; ToggleView(); }
	InAir = GetCharacterMovement()->IsFalling() ? InAir + DeltaTime : 0.f;
	if (WatchIdle(DeltaTime))
	{
		CircleYaw += DeltaTime * 9.f;
		const FRotator Round(-12.f, CircleYaw, 0.f);
		const FVector Chest = GetActorLocation() + FVector(0.f, 0.f, 30.f);
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshViewRound), false, this);
		const float Far = 300.f, Room = GetWorld()->SweepSingleByChannel(Hit, Chest, Chest - Round.Vector() * Far, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(14.f), Q) ? Hit.Time * Far : Far;
		Away = Room < Away ? Room : FMath::FInterpTo(Away, Room, DeltaTime, 3.f);
		Camera->SetWorldLocationAndRotation(Chest - Round.Vector() * FMath::Max(Away, 60.f), Round);
		return;
	}
	if (!bBehind) { Camera->SetRelativeLocation(FVector(0.f, 0.f, EyeHeight)); return; }
	const FRotator View = GetControlRotation();
	const FVector Eye = GetActorLocation() + FVector(0.f, 0.f, FMath::Max(EyeHeight, 20.f) + 8.f);
	const float Side = FMath::GetMappedRangeValueClamped(FVector2f(120.f, 260.f), FVector2f(26.f, 42.f), WantAway);
	const FVector Shoulder = FRotationMatrix(View).GetUnitAxis(EAxis::Y) * Side;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshViewBehind), false, this);
	const auto Free = [&](const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		return GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(14.f), Q) ? (Hit.bStartPenetrating ? 0.f : Hit.Time) : 1.f;
	};
	const FVector Over = Eye + Shoulder * Free(Eye, Eye + Shoulder);
	const float Wide = WantAway + Farther;
	const float Room = Wide * Free(Over, Over - View.Vector() * Wide);
	Away = Room < Away ? Room : FMath::FInterpTo(Away, Room, DeltaTime, 6.f);
	// No room at all: from their own eyes, until there is.
	Camera->SetWorldLocation(Away > 55.f ? Over - View.Vector() * Away : OwnEye());
}

void AAshPlayerCharacter::KeepWithin(FVector2D& In, float DeltaTime)
{
	constexpr float kMist = 1.2f * ash::esm::kCellSize, kStop = 560.f;  // units: from where the mist closes in, and where one is turned back
	EdgeSaid = FMath::Max(0.f, EdgeSaid - DeltaTime);
	EdgeClose = 0.f;
	const ash::world::LandEdges& Edges = FAshCellBuilder::Edges();
	if (Edges.none() || !FAshCellBuilder::UrlCell(GetWorld()).IsEmpty() || !GetWorld()->URL.HasOption(TEXT("AshWorld"))) return;
	const float S = AshConvert::DefaultUnitScale, X = float(GetActorLocation().X) / S, Y = -float(GetActorLocation().Y) / S;
	const ash::world::LandEdges::Cut* Cut = nullptr;
	const float Far = Edges.distance(X, Y, kMist, &Cut);
	if (!Cut) return;
	EdgeClose = 1.f - Far / kMist;
	// From the land outwards only: whoever has got out there, by sea or by magic, comes back freely.
	const bool bInside = Cut->out == 0 ? X <= Cut->x0 : Cut->out == 1 ? X >= Cut->x0 : Cut->out == 2 ? Y <= Cut->y0 : Y >= Cut->y0;
	if (Far > kStop || !bInside || bDevFly) return;
	const FVector2D Out = Cut->out == 0 ? FVector2D(1, 0) : Cut->out == 1 ? FVector2D(-1, 0) : Cut->out == 2 ? FVector2D(0, -1) : FVector2D(0, 1);
	const FVector2D Ahead(FRotator(0.f, GetControlRotation().Yaw, 0.f).Vector()), Right(-Ahead.Y, Ahead.X);
	FVector2D Way = Ahead * In.X + Right * In.Y;
	UCharacterMovementComponent* M = GetCharacterMovement();
	// (who is carried, on a boat, has no speed of their own)
	if (const double Goes = FVector2D(M->Velocity) | Out; Goes > 0.0) M->Velocity -= FVector(Out * Goes, 0.0);
	const double Wants = Way | Out;
	if (Wants <= 0.05) return;
	Way -= Out * Wants;
	In = FVector2D(Way | Ahead, Way | Right);
	if (EdgeSaid > 0.f || Wants < 0.5) return;
	EdgeSaid = 12.f;
	if (UAshMessageSubsystem* Messages = UAshMessageSubsystem::Get(this)) Messages->Show(TEXT("There is no way on from here."));
}

void AAshPlayerCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	PlaceView(DeltaTime);
	// Keys read directly: W/S forward, D/A right, E/Q up when flying (E also activates doors).
	FVector2D In(0.f, 0.f);
	float InUp = 0.f;
	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		In.X = float(PC->IsInputKeyDown(AshOptions::Key(TEXT("Forward")))) - float(PC->IsInputKeyDown(AshOptions::Key(TEXT("Back"))));
		In.Y = float(PC->IsInputKeyDown(AshOptions::Key(TEXT("Right")))) - float(PC->IsInputKeyDown(AshOptions::Key(TEXT("Left"))));
		InUp = float(PC->IsInputKeyDown(EKeys::E)) - float(PC->IsInputKeyDown(EKeys::Q));
	}
	UpdatePad(DeltaTime, In);
	// Auto-move walks on by itself until Z again or a step back.
	if (bAutoMove && In.X < 0.f) bAutoMove = false;
	else if (bAutoMove) In.X = 1.f;
	FocusTimer -= DeltaTime;
	if (FocusTimer <= 0.f)
	{
		FocusTimer = 0.1f;
		if (UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this)) Inv->UpdateFocus(Cast<APlayerController>(GetController()));
	}
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bControls && !bDevFly)
		In = FVector2D::ZeroVector;  // DisablePlayerControls: no walking (looking around stays)
	if (ScriptedTime > 0.f)
	{
		In = ScriptedAxes;
		ScriptedTime -= DeltaTime;
	}
	UCharacterMovementComponent* M = GetCharacterMovement();
	// The highest point since leaving the ground (a teleport or slow falling starts afresh).
	const float Z = float(GetActorLocation().Z);
	const UAshMagicSubsystem* Mg = UAshMagicSubsystem::Get(this);
	const FAshMagicMovement Magic = Mg ? Mg->Movement() : FAshMagicMovement();
	FallTop = M->IsFalling() && !Magic.bSlowFall && FMath::Abs(Z - LastZ) < 1000.f ? FMath::Max(FallTop, Z) : Z;
	LastZ = Z;
	if (Magic.bParalyzed) { In = FVector2D::ZeroVector; InUp = 0.f; }
	KeepWithin(In, DeltaTime);
	Wanted = In;
	NextDodge = FMath::Max(0.f, NextDodge - DeltaTime);
	{
		const UAshCombatSubsystem* Bow = UAshCombatSubsystem::Get(this);
		const bool bAims = bSteadies && Bow && Bow->DrawsBow() && AshPerks::Has(GetGameInstance(), AshPerks::Marksman, 50);
		const float Was = Nearer;
		Nearer = FMath::FInterpConstantTo(Nearer, bAims ? 1.f : 0.f, DeltaTime, 4.f);
		if (Nearer != Was) Camera->SetFieldOfView(AshOptions::FieldOfView() * (1.f - 0.45f * Nearer));
	}
	UpdateFooting(DeltaTime, In, InUp);
	UpdateBurden(DeltaTime);
	UpdateBreath(DeltaTime, Magic.bWaterBreath);
	// Speed, Athletics and Acrobatics set the pace and the leap; a new character (Speed 50, skills 30) moves at the
	// base numbers.
	float Pace = 1.f, Sprint = 1.f, Leap = 1.f;
	if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this))
	{
		UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this);
		const ash::character::Character& Pc = Ch->Pc();
		ash::combat::Stats* Live = Cb ? &Cb->PlayerStats() : nullptr;
		const int32 Speed = Live ? Live->attributes[ash::character::Speed] : Pc.attributes[ash::character::Speed];
		const int32 Athletics = Live ? Live->skills[kAthleticsSkill] : Pc.skills[kAthleticsSkill];
		const int32 Acrobatics = Live ? Live->skills[kAcrobaticsSkill] : Pc.skills[kAcrobaticsSkill];
		if (Pc.attributes[ash::character::Speed] > 0)
		{
			Pace = FMath::Clamp(0.6f + FMath::Max(0, Speed) * 0.008f, 0.4f, 1.8f);
			Sprint = Pace * FMath::Clamp(0.85f + Athletics * 0.005f, 0.85f, 1.45f);
			// Past what training gives, magic keeps adding height (the scrolls of Icarian Flight).
			Leap = FMath::Clamp(0.85f + Acrobatics * 0.005f, 0.85f, 1.5f) + FMath::Max(0, Acrobatics - 130) * 0.006f;
		}
		Sprint *= AshWerewolf::RunFactor(GetGameInstance());
		// Practice: running ground covered.
		if (bRun && !IsRiding() && M->IsMovingOnGround() && M->Velocity.Size2D() > WalkSpeed)
			if ((RunPractice += DeltaTime) >= 2.f) { RunPractice = 0.f; Ch->Practice(kAthleticsSkill, 0, 2.f); }
	}
	// A heavy pack drags: up to 30% slower at the limit.
	const float Drag = AshPerks::Has(GetGameInstance(), AshPerks::Athletics, 100) ? 1.f : 1.f - 0.3f * FMath::Clamp(Burden, 0.f, 1.f);
	// Too heavy a load only stops you running (a remaster rule).
	const float Walk = WalkSpeed * Pace * AshOptions::WalkingPace();
	M->MaxWalkSpeed = (bRun && !bOverburdened ? FMath::Max(Walk, RunSpeed * Sprint) : Walk) * Drag * AshHold::Pace();
	// A storm holds back who walks into it and hurries who walks with it (B-080), but for whom a roof or a wall of rock shelters.
	if ((StormIn -= DeltaTime) <= 0.f)
	{
		StormIn = 0.25f;
		Gale = FVector2D::ZeroVector;
		for (TActorIterator<AAshSky> It(GetWorld()); It; ++It)
		{
			float Force = 0.f;
			const FVector2D Way = UAshStormComponent::Wind(GetWorld(), GetActorLocation(), Force);
			if (Force > 0.05f && !(It->GetStorm() && It->GetStorm()->IsUnderRoof(GetActorLocation()))) Gale = Way * Force;
			break;
		}
	}
	if (!Gale.IsZero() && M->IsMovingOnGround()) M->MaxWalkSpeed *= 1.f + 0.22f * float(FVector2D(M->GetCurrentAcceleration().GetSafeNormal2D()) | Gale);
	M->MaxWalkSpeedCrouched = CrouchSpeed * Pace;
	if (UsualHaste <= 0.f) UsualHaste = M->MaxAcceleration;
	if (Dodging > 0.f && ((Dodging -= DeltaTime) <= 0.f || !M->IsMovingOnGround())) { Dodging = 0.f; NextDodge = bSecondDodge ? 0.f : 0.25f; }
	M->MaxAcceleration = Dodging > 0.f ? 14000.f : UsualHaste;
	if (Dodging > 0.f) M->MaxWalkSpeed = M->MaxWalkSpeedCrouched = kDodgeSpeed * FMath::Lerp(0.6f, 1.f, Dodging / kDodgeFor);
	SwimShare = Sprint;
	M->JumpZVelocity = 450.f * Leap * Magic.Jump * (1.f - 0.3f * FMath::Clamp(Burden, 0.f, 1.f));  // a heavy pack keeps one on the ground
	M->GravityScale = Magic.bSlowFall && M->Velocity.Z < 0.f ? 0.15f : 1.f;
	if (IsRiding() && !bDevFly)
	{
		Ride->Steer(DeltaTime, In, bRun, RunSpeed * Sprint);
		if (IsRiding()) return;
	}
	UpdateSounds(DeltaTime);
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	if (!bDevFly && UpdateMagicMovement(In, InUp)) return;
	if (bHasWater && !bDevFly)
	{
		UpdateSwimming(In, InUp);
		if (bSwimming)
		{
			M->MaxFlySpeed *= Magic.Swim;
			if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !In.IsNearlyZero() && (SwimPractice += DeltaTime) >= 2.f) { SwimPractice = 0.f; Ch->Practice(kAthleticsSkill, 1, 2.f); }
			return;
		}
	}
	if (IsFlying())
	{
		// Fly where the camera points.
		const FRotator View = GetControlRotation();
		AddMovementInput(View.Vector(), In.X);
		AddMovementInput(FRotationMatrix(View).GetUnitAxis(EAxis::Y), In.Y);
		AddMovementInput(FVector::UpVector, InUp);
	}
	else if (Dodging > 0.f) AddMovementInput(DodgeWay, 1.f);
	else
	{
		AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), In.X);
		AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), In.Y);
	}
}

AAshGameMode::AAshGameMode()
{
	DefaultPawnClass = AAshPlayerCharacter::StaticClass();
}

static AAshPlayerCharacter* AshPlayerCharacter()
{
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
			if (APlayerController* PC = W->GetFirstPlayerController())
				return Cast<AAshPlayerCharacter>(PC->GetPawn());
	return nullptr;
}

static FAutoConsoleCommand GAshMoveCommand(
	TEXT("Ash.Move"), TEXT("Ash.Move forward right seconds: drive the player for tests"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && A.Num() >= 3)
			P->SetScriptedMove(FVector2D(FCString::Atof(*A[0]), FCString::Atof(*A[1])), FCString::Atof(*A[2]));
	}));

static FAutoConsoleCommand GAshLookCommand(
	TEXT("Ash.Look"), TEXT("Ash.Look pitch [yaw]: set the view direction in degrees (tests)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		AController* C = P ? P->GetController() : nullptr;
		if (!C || A.Num() < 1) return;
		FRotator R = C->GetControlRotation();
		R.Pitch = FCString::Atof(*A[0]);
		if (A.Num() >= 2) R.Yaw = FCString::Atof(*A[1]);
		C->SetControlRotation(R);
	}));

static FAutoConsoleCommand GAshAimCommand(
	TEXT("Ash.Aim"), TEXT("Ash.Aim x y z: turn the view to an Unreal location (tests)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		APlayerController* PC = P ? Cast<APlayerController>(P->GetController()) : nullptr;
		if (!PC || A.Num() < 3) return;
		FVector Eye;
		FRotator View;
		PC->GetPlayerViewPoint(Eye, View);
		PC->SetControlRotation((FVector(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2])) - Eye).Rotation());
	}));

static FAutoConsoleCommand GAshGotoCommand(
	TEXT("Ash.Goto"), TEXT("Ash.Goto x y z: move the player to an Unreal location in cm (tests; add Ash.Fly to stay there)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && A.Num() >= 3)
			P->SetActorLocation(FVector(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2])), false, nullptr, ETeleportType::TeleportPhysics);
	}));

static FAutoConsoleCommand GAshFlyCommand(
	TEXT("Ash.Fly"), TEXT("Ash.Fly: toggle flying (no collision)"),
	FConsoleCommandDelegate::CreateLambda([]() {
		if (AAshPlayerCharacter* P = AshPlayerCharacter()) P->ToggleFly();
	}));

static TWeakObjectPtr<AActor> GAshNearTarget;
static FAutoConsoleCommand GAshWhereCommand(
	TEXT("Ash.Where"), TEXT("Ash.Where: log the player's location and movement mode"),
	FConsoleCommandDelegate::CreateLambda([]() {
		if (AAshPlayerCharacter* P = AshPlayerCharacter())
			UE_LOG(LogAshPlayer, Display, TEXT("Player at %s, %s, speed %.0f"), *P->GetActorLocation().ToString(),
				P->IsFlying() ? TEXT("flying") : P->IsSwimming() ? TEXT("swimming") : (P->GetCharacterMovement()->IsMovingOnGround() ? TEXT("on ground") : TEXT("falling")),
				P->GetVelocity().Size());
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && P->HasWater())
			UE_LOG(LogAshPlayer, Display, TEXT("  water level %.0f, centre depth %.0f"), P->GetWaterLevel(), P->GetWaterLevel() - P->GetActorLocation().Z);
		if (AAshPlayerCharacter* P = AshPlayerCharacter())
			if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(P)) UE_LOG(LogAshPlayer, Display, TEXT("  %s"), *C->Describe());
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && GAshNearTarget.IsValid())
			UE_LOG(LogAshPlayer, Display, TEXT("  %.0f cm (horizontal) from %s"), FVector::Dist2D(P->GetActorLocation(), GAshNearTarget->GetActorLocation()), *GAshNearTarget->GetActorNameOrLabel());
	}));

// Ash.Near <actor label substring>: stand 3 m in front of the first matching actor, facing it. Ash.Where then
// also reports the distance to it (collision tests).
static FAutoConsoleCommand GAshNearCommand(
	TEXT("Ash.Near"), TEXT("Ash.Near <name>: stand 3 m from someone here, facing them; the name is Unreal's, as Ash.Combat says it (Actor_73), not the id"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		if (!P || A.Num() < 1) return;
		for (TActorIterator<AActor> It(P->GetWorld()); It; ++It)
		{
			if (*It == P || !It->GetActorNameOrLabel().Contains(A[0])) continue;
			if (!It->FindComponentByClass<USkinnedMeshComponent>()) continue;
			FVector T = It->GetActorLocation();
			if (const UCapsuleComponent* Cap = It->FindComponentByClass<UCapsuleComponent>()) { T.X = Cap->GetComponentLocation().X; T.Y = Cap->GetComponentLocation().Y; }
			const FVector From = T + FVector(300.f, 0.f, 0.f) + FVector(0.f, 0.f, 120.f);
			P->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
			if (AController* C = P->GetController()) C->SetControlRotation(FRotator(0.f, 180.f, 0.f));
			// Stop it wandering off during the test.

			for (UActorComponent* Comp : It->GetComponents())
				if (Comp->GetClass()->GetName() == TEXT("AshWanderComponent")) Comp->SetComponentTickEnabled(false);
			GAshNearTarget = *It;
			UE_LOG(LogAshPlayer, Display, TEXT("Near %s at %s"), *It->GetActorNameOrLabel(), *T.ToString());
			for (UActorComponent* Comp : It->GetComponents())
				if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp))
					UE_LOG(LogAshPlayer, Display, TEXT("  %s %s collision %d object %d pawn response %d bounds %s at %s registered %d"), *Prim->GetClass()->GetName(), *Prim->GetName(),
						int32(Prim->GetCollisionEnabled()), int32(Prim->GetCollisionObjectType()), int32(Prim->GetCollisionResponseToChannel(ECC_Pawn)), *Prim->Bounds.BoxExtent.ToString(), *Prim->Bounds.Origin.ToString(), int32(Prim->IsRegistered()));
			{
				FHitResult Hit;
				const bool bHit = P->GetWorld()->SweepSingleByChannel(Hit, From, T + FVector(0, 0, 120.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(30.f), FCollisionQueryParams(NAME_None, false, P));
				UE_LOG(LogAshPlayer, Display, TEXT("  pawn sweep: hit %d %s %s"), int32(bHit), bHit ? *Hit.GetComponent()->GetName() : TEXT(""), bHit ? *GetNameSafe(Hit.GetActor()) : TEXT(""));
			}
			return;
		}
		UE_LOG(LogAshPlayer, Display, TEXT("No actor matching '%s'"), *A[0]);
	}));

// Ash.Sea [minDepthCm]: move the player above the nearest water at least that deep (default 400 cm; searched on a
// 10 m grid out to 300 m), facing the nearest shallower ground (swimming tests).
static FAutoConsoleCommand GAshSeaCommand(
	TEXT("Ash.Sea"), TEXT("Ash.Sea [minDepthCm]: go to the nearest deep water"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		if (!P || !P->HasWater()) return;
		const float MinDepth = A.Num() >= 1 ? FCString::Atof(*A[0]) : 400.f;
		const FVector Here = P->GetActorLocation();
		const float W = P->GetWaterLevel();
		auto DepthAt = [&](float X, float Y) {
			FHitResult Hit;
			const FVector Top(X, Y, W + 5000.f);
			if (!P->GetWorld()->LineTraceSingleByChannel(Hit, Top, Top - FVector(0, 0, 20000.f), ECC_Visibility, FCollisionQueryParams(NAME_None, true, P)))
				return -1.f;  // no ground: off the imported area
			return W - float(Hit.ImpactPoint.Z);
		};
		float Deepest = -1.f;
		for (int32 R = 0; R <= 30; ++R)
			for (int32 I = -R; I <= R; ++I)
				for (int32 J = -R; J <= R; ++J)
				{
					if (FMath::Max(FMath::Abs(I), FMath::Abs(J)) != R) continue;
					const float X = float(Here.X) + I * 1000.f, Y = float(Here.Y) + J * 1000.f;
					const float D = DepthAt(X, Y);
					Deepest = FMath::Max(Deepest, D);
					if (D < MinDepth) continue;
					P->SetActorLocation(FVector(X, Y, W + 150.f), false, nullptr, ETeleportType::TeleportPhysics);
					// Face back the way we came, towards the shore.
					if (AController* C = P->GetController()) C->SetControlRotation(FRotator(0.f, (Here - FVector(X, Y, Here.Z)).Rotation().Yaw, 0.f));
					UE_LOG(LogAshPlayer, Display, TEXT("Sea at %.0f, %.0f, depth %.0f"), X, Y, DepthAt(X, Y));
					return;
				}
		UE_LOG(LogAshPlayer, Display, TEXT("No water %.0f cm deep within 300 m (deepest %.0f)"), MinDepth, Deepest);
	}));

void AAshPlayerCharacter::ToggleJournal()
{
	if (UGameInstance* GI = GetGameInstance())
		if (UAshDialogueSubsystem* D = GI->GetSubsystem<UAshDialogueSubsystem>()) D->ToggleJournal();
}

void AAshPlayerCharacter::ToggleMap()
{
	if (UAshMapSubsystem* M = UAshMapSubsystem::Get(this)) M->Toggle();
}

void AAshPlayerCharacter::ToggleInventory()
{
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bInventoryMenu) return;  // not yet given
	if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(this)) I->ToggleInventory();
}

// The blow misses because one is no longer there: no moment in which nothing hurts.
bool AAshPlayerCharacter::TryDodge()
{
	UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this);
	if (!AshRules::IsNew(EAshRule::Dodge) || !Cb || !Cb->IsWeaponReady() || bDevFly || bOverburdened || bSwimming || !GetCharacterMovement()->IsMovingOnGround()) return false;
	if (Wanted.Size() < 0.5 || Wanted.X > 0.35) return false;  // forwards it stays a jump
	if (Dodging > 0.f || NextDodge > 0.f) return true;            // not one upon the other, and no jump by mistake either
	ash::combat::Stats& Me = Cb->PlayerStats();
	const float Cost = ash::combat::dodgeFatigueCost(Me) * (AshPerks::Has(GetGameInstance(), AshPerks::Athletics, 50) ? 0.67f : 1.f)
		* (AshPerks::Has(GetGameInstance(), AshPerks::MediumArmor, 100) && AshPerks::FullSuit(GetGameInstance(), AshPerks::MediumArmor) ? 0.5f : 1.f)
		* (UAshMagicSubsystem::Get(this) && GetWorld()->GetTimeSeconds() - UAshMagicSubsystem::Get(this)->LastCast < 1.5 && AshPerks::Has(GetGameInstance(), AshPerks::Unarmored, 75) && AshPerks::Bare(GetGameInstance()) ? 0.f : 1.f);
	if (Me.fatigue < Cost) return true;
	Me.fatigue -= Cost;
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	DodgeWay = Yaw.RotateVector(FVector(Wanted.X, Wanted.Y, 0.0)).GetSafeNormal2D();
	Dodging = kDodgeFor * (AshPerks::Has(GetGameInstance(), AshPerks::LightArmor, 50) && AshPerks::FullSuit(GetGameInstance(), AshPerks::LightArmor) ? 1.3f : 1.f);
	bSecondDodge = !bSecondDodge && AshPerks::Has(GetGameInstance(), AshPerks::Athletics, 75) && GetWorld()->GetTimeSeconds() - LastDodge > 1.5;
	LastDodge = GetWorld()->GetTimeSeconds();
	++Dodges;
	if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this)) Ch->Practice(kAcrobaticsSkill, 0);
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayVaried(nullptr, TEXT("SwishM"), 0.35f);
	return true;
}

void AAshPlayerCharacter::JumpPressed()
{
	if (IsRiding()) return;
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && (!Ch->Controls.bJumping || !Ch->Controls.bControls) && !bDevFly) return;
	if (const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this); Cb && (Cb->IsDown() || Cb->IsStaggered())) return;
	if (TryDodge()) return;
	if (UAshCombatSubsystem* Tire = UAshCombatSubsystem::Get(this); Tire && !bDevFly && GetCharacterMovement()->IsMovingOnGround())
	{
		ash::combat::Stats& Me = Tire->PlayerStats();
		Me.fatigue = FMath::Max(0.f, Me.fatigue - ash::combat::jumpFatigueCost(Me) * (AshPerks::Has(GetGameInstance(), AshPerks::Acrobatics, 75) ? 0.5f : 1.f));
	}
	if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !bDevFly && GetCharacterMovement()->IsMovingOnGround()) Ch->Practice(kAcrobaticsSkill, 0);
	Jump();
}

void AAshPlayerCharacter::ReadyWeaponPressed()
{
	AshRide::GetOff(this);  // one fights on one's own feet
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->ToggleWeapon();
}

void AAshPlayerCharacter::AttackPressed()
{
	if (const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); S && S->IsMenuMode()) return;
	if (AshRide::GetOff(this)) return;
	if (AshHold::Holding()) { AshHold::Throw(); return; }
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->AttackPressed();
}

void AAshPlayerCharacter::AttackReleased()
{
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this)) C->AttackReleased();
}

void AAshPlayerCharacter::UpdateBurden(float DeltaTime)
{
	BurdenTimer -= DeltaTime;
	if (BurdenTimer > 0.f) return;
	BurdenTimer = 0.5f;
	OptionSensitivity = AshOptions::LookSensitivity();
	bInvertY = AshOptions::InvertY();
	JumpMaxCount = AshPerks::Has(GetGameInstance(), AshPerks::Acrobatics, 100) ? 2 : 1;
	Camera->SetFieldOfView(AshOptions::FieldOfView() * (1.f - 0.45f * Nearer));
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Camera->PostProcessSettings.MotionBlurAmount = AshOptions::MotionBlur() ? 0.35f : 0.f;
	Camera->PostProcessBlendWeight = 1.f;
	UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this);
	const UAshScriptSubsystem* Sc = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!Inv || !Ch || !D) return;
	UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(this);
	const float Limit = 5.f * (Cb ? Cb->PlayerStats().attributes[ash::character::Strength] : Ch->Pc().attributes[ash::character::Strength]);  // fEncumbranceStrMult
	float Weight = FMath::Max(0.f, Inv->PlayerInventory().totalWeight(*D) - AshPerks::WornEase(GetGameInstance()));
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
		Weight = FMath::Max(0.f, Weight + Mg->Total(ash::magic::fx::Burden) - Mg->Total(ash::magic::fx::Feather));
	const bool bOver = Limit > 0.f && Weight > Limit;
	Burden = Limit > 0.f ? Weight / Limit : 0.f;
	if (bOver && !bOverburdened)
		if (UAshMessageSubsystem* Msg = UAshMessageSubsystem::Get(this))
			Msg->Show(FString::Printf(TEXT("You are carrying too much to run (%.0f of %.0f)."), Weight, Limit));
	bOverburdened = bOver;
}

float AAshPlayerCharacter::BreathShare() const { return Breath < kBreathSeconds ? FMath::Max(0.f, Breath / kBreathSeconds) : -1.f; }

// Twenty seconds of air under water (fHoldBreathTime), then harm every second until the head is clear.
void AAshPlayerCharacter::UpdateBreath(float DeltaTime, bool bWaterBreath)
{
	const bool bUnder = bHasWater && !bDevFly && !bWaterBreath && OwnEye().Z < WaterLevel;
	const UAshScriptSubsystem* Sc = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	if (Sc && Sc->IsMenuMode()) return;
	UAshCombatSubsystem* Lungs = UAshCombatSubsystem::Get(this);
	ON_SCOPE_EXIT { if (Lungs) Lungs->Air = FMath::Max(0.f, Breath); };
	// The water of a new place is not there yet in the first moment: through a door under water one came out with full lungs (the owner, 31 December).
	if (Arriving > 0.f) Arriving -= DeltaTime;
	if (!bUnder)
	{
		if (Arriving > 0.f && !bWaterBreath) return;
		Breath = kBreathSeconds;
		DrownTimer = 0.f;
		return;
	}
	const float Before = Breath;
	Breath -= DeltaTime;
	UAshMessageSubsystem* Msg = UAshMessageSubsystem::Get(this);
	if (Msg && Before > 7.f && Breath <= 7.f) Msg->Show(TEXT("You are running out of air."));
	if (Breath > 0.f) return;
	DrownTimer += DeltaTime;
	if (DrownTimer >= 1.f)
	{
		DrownTimer -= 1.f;
		if (UAshCombatSubsystem* Combat = UAshCombatSubsystem::Get(this)) Combat->HurtPlayer(3.f);  // fSuffocationDamage
	}
}

void AAshPlayerCharacter::UpdatePad(float DeltaTime, FVector2D& In)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || PC->ShouldShowMouseCursor()) return;
	const FVector2D Move = AshPad::DeadZone(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
	if (!Move.IsZero()) In = FVector2D(Move.Y, Move.X);
	const FVector2D Look = AshPad::DeadZone(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX), PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY));
	if (Look.IsZero()) return;
	// Squared for fine aim near the middle; up on the stick looks up unless inverted.
	const float Speed = float(Look.Size()) * AshOptions::StickSpeed() * DeltaTime;
	FRotator R = PC->GetControlRotation();
	R.Yaw += float(Look.X) * Speed * 170.f;
	R.Pitch = FMath::Clamp(FRotator::NormalizeAxis(R.Pitch) + float(Look.Y) * Speed * 120.f * (bInvertY ? -1.f : 1.f), -89.f, 89.f);
	PC->SetControlRotation(R);
}

void AAshPlayerCharacter::ToggleSneak()
{
	if (AshHandy::WithTrigger(Cast<APlayerController>(GetController()), AshOptions::Key(TEXT("Pad sneak")))) return;
	if (bPadSneak) SneakReleased();
	else SneakPressed();
	bPadSneak = !bPadSneak;
}

void AAshPlayerCharacter::OpenRest()
{
	if (UAshServicesSubsystem* S = UAshServicesSubsystem::Get(this)) S->Open(TEXT("Rest"));
}

// The controller's way to every screen (B).
void AAshPlayerCharacter::OpenCharacterMenu()
{
	UAshMessageSubsystem* M = UAshMessageSubsystem::Get(this);
	const UAshScriptSubsystem* Sc = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	if (!M || !Sc || Sc->IsMenuMode()) return;
	M->ShowWithCallback(TEXT("Character"), {TEXT("Inventory"), TEXT("Magic"), TEXT("Map"), TEXT("Journal"), TEXT("Character sheet"), TEXT("Rest"), TEXT("Cancel")},
		[Weak = TWeakObjectPtr<AAshPlayerCharacter>(this)](int32 Button)
		{
			AAshPlayerCharacter* P = Weak.Get();
			if (!P) return;
			// Once the box has gone: the screens do not open over it.
			P->GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(P, [P, Button]()
			{
				if (Button == 0) P->ToggleInventory();
				else if (Button == 1) P->OpenMagicMenu();
				else if (Button == 2) P->ToggleMap();
				else if (Button == 3) P->ToggleJournal();
				else if (Button == 4) P->ToggleSheet();
				else if (Button == 5) P->OpenRest();
			}));
		});
}

static FAutoConsoleCommand GAshViewCmd(TEXT("Ash.View"), TEXT("Ash.View behind|own [cm]: seen from behind (so far away) or from their own eyes"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		if (!P || !A.Num()) return;
		if (A.Num() > 1) AshOptions::SetBehindAway(FCString::Atof(*A[1]));
		P->SetBehind(false);
		if (A[0] == TEXT("behind")) { P->SetBehind(true); P->Zoom(0.f); }
	}));
