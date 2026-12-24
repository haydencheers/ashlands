#include "AshCombat.h"
#include "AshAssets.h"
#include "AshCells.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "AshSave.h"

#include "AshCharacter.h"
#include "AshCombatComponent.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshVoice.h"
#include "AshWanderComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Notifications/SProgressBar.h"

#include "ash/combat/Combat.h"
#include "ash/combat/Crime.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshFight, Log, All);

// ---- HUD ----------------------------------------------------------------------------------------------------

// Health, magicka and fatigue bottom left; the last enemy's health at the top for a few seconds after a hit; a red
// flash when the player is hurt; the bounty while wanted (remaster presentation, I).
class SAshHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshHud) {}
	SLATE_END_ARGS()

	float Health = 1, Magicka = 1, Fatigue = 1;
	float Enemy = -1;            // < 0: hidden
	FString EnemyName;
	float Flash = 0;
	int32 Bounty = 0;

	void Construct(const FArguments&)
	{
		auto Bar = [](TAttribute<TOptional<float>> Pct, FLinearColor C) -> TSharedRef<SWidget>
		{
			// A dark track with a coloured fill whose width follows the value.
			return SNew(SBox).WidthOverride(180.f).HeightOverride(9.f).Padding(FMargin(0, 1))
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.02f, 0.02f, 0.02f, 0.7f)).Padding(0)
				.HAlign(HAlign_Left)
				[
					SNew(SBox).WidthOverride_Lambda([Pct]() { return 180.f * FMath::Clamp(Pct.Get().Get(0.f), 0.f, 1.f); })
					[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(C)]
				]
			];
		};
		ChildSlot
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this]() { return FLinearColor(0.6f, 0.f, 0.f, 0.22f * Flash); })
				.Visibility(EVisibility::HitTestInvisible)
			]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(24.f, 0, 0, 24.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Health); }), FLinearColor(0.75f, 0.08f, 0.05f))]
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Magicka); }), FLinearColor(0.1f, 0.2f, 0.85f))]
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Fatigue); }), FLinearColor(0.1f, 0.6f, 0.15f))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.9f, 0.75f, 0.4f))
					.Text_Lambda([this]() { return Bounty > 0 ? FText::FromString(FString::Printf(TEXT("Bounty %d"), Bounty)) : FText::GetEmpty(); })
				]
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0, 24.f, 0, 0))
			[
				SNew(SVerticalBox).Visibility_Lambda([this]() { return Enemy >= 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.9f, 0.85f, 0.75f))
					.Text_Lambda([this]() { return FText::FromString(EnemyName); })
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(FMath::Max(0.f, Enemy)); }), FLinearColor(0.75f, 0.08f, 0.05f))]
			]
		];
	}
};

// ---- Helpers ------------------------------------------------------------------------------------------------

namespace
{
FString FightUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

const ash::esm::WorldDatabase* FightDb(const UGameInstance* GI)
{
	const UAshScriptSubsystem* S = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return S ? S->World() : nullptr;
}

APawn* ThePlayer(const UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}

UAshReferenceComponent* RefOf(const AActor* A) { return A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr; }

// The armour hit sound for the heaviest piece worn (I), else flesh.
FString HitSound(const ash::esm::WorldDatabase* D, const TArray<FString>& Armor, bool bHandToHand)
{
	if (bHandToHand) return TEXT("Hand To Hand Hit");
	if (!D || Armor.IsEmpty()) return TEXT("Health Damage");
	float Heaviest = 0.f;
	for (const FString& A : Armor)
		if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*A)); B && B->wearable) Heaviest = FMath::Max(Heaviest, B->wearable->weight);
	return Heaviest >= 20.f ? TEXT("Heavy Armor Hit") : Heaviest >= 10.f ? TEXT("Medium Armor Hit") : TEXT("Light Armor Hit");  // I
}
}  // namespace

// ---- Subsystem ----------------------------------------------------------------------------------------------

UAshCombatSubsystem* UAshCombatSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
}

void UAshCombatSubsystem::Deinitialize()
{
	if (HudWidget.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(HudWidget.ToSharedRef());
	Super::Deinitialize();
}

UStaticMesh* UAshCombatSubsystem::ItemMesh(const UObject* Context, const FString& ModelPath)
{
	// Built from the player's files, like everything placed in the world.
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(Context);
	return Assets && !ModelPath.IsEmpty() ? Assets->StaticMesh(TCHAR_TO_UTF8(*ModelPath)).Mesh.Get() : nullptr;
}

ash::combat::Stats& UAshCombatSubsystem::PlayerStats()
{
	if (!Player.IsValid())
	{
		Player = MakeShared<ash::combat::Stats>();
		const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
		if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); C && D)
			*Player = ash::combat::statsFor(*D, C->Pc());
	}
	return *Player;
}

void UAshCombatSubsystem::OnCharacterChanged()
{
	if (!Player.IsValid()) return;
	const ash::combat::Stats Old = *Player;
	Player.Reset();
	ash::combat::Stats& N = PlayerStats();
	auto Keep = [](float Cur, float Max, float NewMax) { return Max > 0.f ? NewMax * FMath::Clamp(Cur / Max, 0.f, 1.f) : NewMax; };
	N.health = Keep(Old.health, Old.maxHealth, N.maxHealth);
	N.magicka = Keep(Old.magicka, Old.maxMagicka, N.maxMagicka);
	N.fatigue = Keep(Old.fatigue, Old.maxFatigue, N.maxFatigue);
}

void UAshCombatSubsystem::RestorePlayer()
{
	ash::combat::Stats& S = PlayerStats();
	S.health = S.maxHealth;
	S.magicka = S.maxMagicka;
	S.fatigue = S.maxFatigue;
	bPlayerDead = false;
}

const ash::esm::BaseObject* UAshCombatSubsystem::EquippedWeapon() const
{
	const UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const FString W = I ? I->EquippedWeapon() : FString();
	return D && !W.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*W)) : nullptr;
}

TArray<FString> UAshCombatSubsystem::PlayerArmor() const
{
	const UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	return I ? I->EquippedArmor() : TArray<FString>();
}

TArray<FString> UAshCombatSubsystem::ActorArmor(UAshCombatComponent* C) const
{
	// An NPC wears the armour it carries (the importer dressed its mesh in it): the best piece per slot (I).
	TArray<FString> Out;
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	UAshReferenceComponent* R = C ? RefOf(C->GetOwner()) : nullptr;
	if (!I || !D || !R || C->bCreature) return Out;
	TMap<int32, TPair<int32, FString>> BySlot;
	for (const ash::items::ItemStack& S : I->InventoryOf(R).stacks())
		if (const ash::esm::BaseObject* B = D->findItem(S.id); B && B->wearable && B->wearable->armor)
		{
			TPair<int32, FString>& Best = BySlot.FindOrAdd(B->wearable->type, TPair<int32, FString>(-1, FString()));
			if (B->wearable->armorRating > Best.Key) Best = TPair<int32, FString>(B->wearable->armorRating, FightUtf8(S.id));
		}
	for (const auto& [Slot, Best] : BySlot) Out.Add(Best.Value);
	return Out;
}

// ---- Hits ---------------------------------------------------------------------------------------------------

void UAshCombatSubsystem::DeliverHit(AActor* From, AActor* To, float Damage, float FatigueDamage, bool bKnockdown, const ash::esm::BaseObject* Weapon)
{
	if (!To) return;
	UWorld* W = To->GetWorld();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>();
	const bool bToPlayer = To == ThePlayer(W);
	UAshCombatComponent* Victim = bToPlayer ? nullptr : To->FindComponentByClass<UAshCombatComponent>();
	if (!bToPlayer && (!Victim || Victim->IsDead())) return;

	// Armour (spec/rules.md): the worn pieces and the wearer's armour skills.
	const TArray<FString> Armor = bToPlayer ? PlayerArmor() : ActorArmor(Victim);
	const ash::combat::Stats& Wearer = bToPlayer ? PlayerStats() : Victim->GetStats();
	std::vector<std::string> Ids;
	for (const FString& A : Armor) Ids.push_back(TCHAR_TO_UTF8(*A));
	const float Rating = D ? ash::combat::armorRating(*D, Wearer, Ids) : 0.f;
	const float Final = Damage > 0.f ? ash::combat::applyArmor(Damage, Rating) : 0.f;
	if (V) V->PlayEffect(RefOf(To), HitSound(D, Armor, !Weapon && Final <= 0.f));

	if (bToPlayer) { PlayerTakeHit(From, Final, FatigueDamage); return; }

	const bool bFromPlayer = From == ThePlayer(W);
	// Attacking someone who was not fighting the player is assault (crime: §10.12).
	if (bFromPlayer && !Victim->IsFighting() && !Victim->bCreature) CommitCrime(uint8(ash::combat::Crime::Assault), To);
	const bool bKilled = Victim->TakeHit(From, Final, FatigueDamage, bKnockdown);
	if (bFromPlayer)
	{
		LastEnemy = Victim;
		EnemyBarTime = 4.f;
		// Practice (spec/rules.md): the weapon skill on a hit, the armour skills when hit.
		if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); C && D)
			C->UseSkill(ash::combat::weaponSkill(Weapon), 1.f);
	}
	if (bKilled && bFromPlayer && !Victim->bCreature) CommitCrime(uint8(ash::combat::Crime::Murder), To);
}

void UAshCombatSubsystem::PlayerTakeHit(AActor* From, float Damage, float FatigueDamage)
{
	if (bPlayerDead) return;
	ash::combat::Stats& S = PlayerStats();
	S.health -= Damage;
	S.fatigue = FMath::Max(0.f, S.fatigue - FatigueDamage);
	HitFlash = 1.f;
	UE_LOG(LogAshFight, Display, TEXT("Player hit by %s for %.1f: health %.1f/%.0f"), From ? *From->GetActorNameOrLabel() : TEXT("?"), Damage, S.health, S.maxHealth);
	if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
		for (const FString& A : PlayerArmor())
			if (const ash::esm::WorldDatabase* D = FightDb(GetGameInstance()))
				if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*A)); B && B->wearable)
				{
					C->UseSkill(ash::combat::armorSkill(*D, *B), 0.5f);
					break;
				}
	if (S.health <= 0.f) PlayerDies();
}

void UAshCombatSubsystem::PlayerDies()
{
	// Whatever window was open closes first, so the death box is on top.
	if (UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); Dl && Dl->IsOpen()) Dl->End();
	if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Inv->CloseWindow();
	bPlayerDead = true;
	PlayerStats().health = 0.f;
	bWeaponReady = false;
	UE_LOG(LogAshFight, Display, TEXT("The player dies"));
	UWorld* W = GetGameInstance()->GetWorld();
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
		if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(0.f, 0.85f, 2.f, FLinearColor(0.15f, 0.f, 0.f), false, true);
	// Back to the last checkpoint (a save, a load or an arrival); failing that, this place again at full health (I).
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->ShowWithCallback(TEXT("You have died."), {TEXT("Try again")}, [WeakThis = TWeakObjectPtr<UAshCombatSubsystem>(this)](int32)
		{
			UAshCombatSubsystem* Self = WeakThis.Get();
			if (!Self) return;
			if (UAshSaveSubsystem* Sv = Self->GetGameInstance()->GetSubsystem<UAshSaveSubsystem>(); Sv && Sv->Respawn()) return;
			UWorld* W2 = Self->GetGameInstance()->GetWorld();
			Self->RestorePlayer();
			Self->Bounty = 0;
			if (W2) FAshCellBuilder::OpenMap(W2, FAshCellBuilder::CurrentMap(W2));
		});
}

void UAshCombatSubsystem::OnActorDied(UAshCombatComponent* Who, AActor* By)
{
	UAshReferenceComponent* R = Who ? RefOf(Who->GetOwner()) : nullptr;
	if (!R) return;
	Deaths.FindOrAdd(R->BaseId.ToString().ToLower())++;
	JustDiedNext.Add(R->Key());
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayEffect(R, TEXT("Body Fall Medium"));
}

int32 UAshCombatSubsystem::DeadCount(const FString& BaseId) const
{
	const int32* N = Deaths.Find(BaseId.ToLower());
	return N ? *N : 0;
}

bool UAshCombatSubsystem::WouldAttackPlayer(const ash::combat::Stats& S, float Distance) const
{
	if (bPlayerDead) return false;
	// Remaster rule (I): Fight minus 1 per 10 m of distance, plus the bounty's pull on guards, must reach 80.
	int32 Fight = int32(S.ai.fight) - int32(Distance / 1000.f);
	if (S.ai.alarm >= 100 && Bounty >= 5000) Fight += 30;  // a guard faced with a notorious criminal (I)
	return Fight >= 80;
}

// ---- The player's weapon ------------------------------------------------------------------------------------

void UAshCombatSubsystem::ToggleWeapon()
{
	if (bPlayerDead) return;
	if (const UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); C && !C->Controls.bFighting) return;
	bWeaponReady = !bWeaponReady;
	bWindingUp = false;
	SwingTime = -1.f;
	UE_LOG(LogAshFight, Display, TEXT("Weapon %s (%s)"), bWeaponReady ? TEXT("ready") : TEXT("away"),
		EquippedWeapon() ? *FightUtf8(EquippedWeapon()->name) : TEXT("fists"));
}

void UAshCombatSubsystem::AttackPressed()
{
	if (bPlayerDead || SwingTime >= 0.f) return;
	// Attacking with the weapon away draws it; the next press swings (F still draws and sheathes).
	if (!bWeaponReady)
	{
		ToggleWeapon();
		return;
	}
	bWindingUp = true;
	WindUp = 0.f;
}

void UAshCombatSubsystem::AttackReleased()
{
	if (!bWindingUp) return;
	bWindingUp = false;
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	const float Speed = Wp && Wp->weapon ? FMath::Max(0.3f, Wp->weapon->speed) : 1.5f;
	// A full wind-up takes 0.6 s at weapon speed 1 (I); a tap still swings at a quarter.
	PendingSwing = FMath::Clamp(WindUp * Speed / 0.6f, 0.25f, 1.f);
	// The attack follows the movement, as in the original: forward thrust, sideways slash, otherwise chop.
	PendingType = uint8(ash::combat::AttackType::Chop);
	UWorld* W = GetGameInstance()->GetWorld();
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
	{
		if (PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::D)) PendingType = uint8(ash::combat::AttackType::Slash);
		else if (PC->IsInputKeyDown(EKeys::W)) PendingType = uint8(ash::combat::AttackType::Thrust);
	}
	ash::combat::Stats& S = PlayerStats();
	S.fatigue = FMath::Max(0.f, S.fatigue - ash::combat::swingFatigueCost(S, Wp, PendingSwing));
	SwingTime = 0.f;
	bSwingLanded = false;
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>())
		V->PlayEffect(nullptr, PendingSwing > 0.7f ? TEXT("SwishL") : PendingSwing > 0.4f ? TEXT("SwishM") : TEXT("SwishS"));
}

void UAshCombatSubsystem::LandPlayerSwing()
{
	bSwingLanded = true;
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC) return;
	FVector Eye;
	FRotator Rot;
	PC->GetPlayerViewPoint(Eye, Rot);
	const FVector Fwd = Rot.Vector();
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	const float Reach = 170.f * (Wp && Wp->weapon ? Wp->weapon->reach : 0.8f) + 40.f;  // + the target's body (I)
	// The actor in front: the closest point of its bounds within reach and within ~40 degrees of the view.
	UAshCombatComponent* Best = nullptr;
	float BestScore = 0.f;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		if (C->IsDead()) continue;
		if (const UAshReferenceComponent* R = RefOf(C->GetOwner()); R && R->IsDisabled()) continue;
		FVector Origin, Extent;
		C->GetOwner()->GetActorBounds(true, Origin, Extent);
		const FVector Closest = FBox(Origin - Extent, Origin + Extent).GetClosestPointTo(Eye);
		const FVector To = Closest - Eye;
		const float Dist = float(To.Size());
		if (Dist > Reach) continue;
		const FVector ToCentre = (Origin - Eye).GetSafeNormal();
		const float Facing = Dist < 1.f ? 1.f : FMath::Max(float(FVector::DotProduct(To / Dist, Fwd)), float(FVector::DotProduct(ToCentre, Fwd)));
		if (Facing < 0.75f) continue;
		const float Score = Facing - Dist / Reach;
		if (!Best || Score > BestScore) { Best = C; BestScore = Score; }
	}
	if (!Best)
	{
		UE_LOG(LogAshFight, Display, TEXT("Swing (%.2f) hits nothing"), PendingSwing);
		return;
	}
	const ash::combat::Hit H = ash::combat::meleeHit(PlayerStats(), Wp, ash::combat::AttackType(PendingType), PendingSwing);
	UE_LOG(LogAshFight, Display, TEXT("Swing (%.2f, %s) hits %s: %.1f damage, %.1f fatigue"), PendingSwing,
		PendingType == 0 ? TEXT("chop") : PendingType == 1 ? TEXT("slash") : TEXT("thrust"), *Best->GetOwner()->GetActorNameOrLabel(), H.damage, H.fatigueDamage);
	DeliverHit(PC->GetPawn(), Best->GetOwner(), H.damage, H.fatigueDamage, H.knockdown, Wp);
}

// Bare hands: simple stand-in fists and forearms of our own, until first-person arms are built from the character's
// body (docs/features.md, animation). The right one strikes.
void UAshCombatSubsystem::UpdateViewFists(AAshPlayerCharacter* P, bool bShow, const FVector* Grip)
{
	if (ViewFists.Num() && (!ViewFists[0] || ViewFists[0]->GetOwner() != P)) ViewFists.Reset();  // a new place, a new pawn
	if (!ViewFists.Num())
	{
		if (!bShow && !Grip) return;
		UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		UStaticMesh* Rod = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Ball || !Rod) return;
		for (int32 I = 0; I < 4; ++I)  // right fist, right forearm, left fist, left forearm
		{
			const bool bFist = I % 2 == 0;
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(P);
			C->SetStaticMesh(bFist ? Ball : Rod);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetupAttachment(P->Camera);
			C->RegisterComponent();
			if (Base)
				if (UMaterialInstanceDynamic* M = C->CreateDynamicMaterialInstance(0, Base))
					M->SetVectorParameterValue(TEXT("Color"), bFist ? FLinearColor(0.09f, 0.045f, 0.028f) : FLinearColor(0.035f, 0.022f, 0.015f));
			ViewFists.Add(C);
		}
	}
	const float Draw = bShow && bWindingUp ? FMath::Clamp(WindUp / 0.6f, 0.f, 1.f) : 0.f;
	const float Punch = bShow && SwingTime >= 0.f ? FMath::Sin(FMath::Clamp(SwingTime / 0.32f, 0.f, 1.f) * PI) : 0.f;
	for (int32 I = 0; I < ViewFists.Num(); ++I)
	{
		UStaticMeshComponent* C = ViewFists[I];
		if (!C) continue;
		const bool bFist = I % 2 == 0, bRight = I < 2;
		const float Side = bRight ? 1.f : -1.f;
		FVector Hand(40.f, 17.f * Side, -18.f);
		if (bRight && Grip) Hand = *Grip + FVector(-2.f, 0.5f, -3.f);  // closed round the grip, following the weapon
		else if (bRight) Hand += FVector(-9.f, 3.f, 1.f) * Draw + FVector(20.f, -11.f, 7.f) * Punch;
		const FVector Elbow(14.f, 28.f * Side, -38.f);
		if (bFist)
		{
			C->SetRelativeLocationAndRotation(Hand, FRotator(0.f, -8.f * Side, 0.f));
			C->SetRelativeScale3D(FVector(0.085f, 0.06f, 0.065f));
		}
		else
		{
			const FVector Arm = Hand - Elbow;
			C->SetRelativeLocationAndRotation(Elbow + Arm * 0.45f, FRotationMatrix::MakeFromZ(Arm).Rotator());
			C->SetRelativeScale3D(FVector(0.048f, 0.048f, float(Arm.Size()) * 0.009f));
		}
		C->SetVisibility(bShow || (bRight && Grip));
	}
}

void UAshCombatSubsystem::UpdateViewWeapon(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	AAshPlayerCharacter* P = W ? Cast<AAshPlayerCharacter>(ThePlayer(W)) : nullptr;
	if (!P || !P->Camera) return;
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	const FString Id = Wp ? FightUtf8(Wp->id) : FString();
	if (!ViewWeapon || ViewWeapon->GetOwner() != P || Id != ViewWeaponId)
	{
		if (ViewWeapon && ViewWeapon->GetOwner() == P) ViewWeapon->DestroyComponent();
		ViewWeapon = nullptr;
		ViewWeaponId = Id;
		if (UStaticMesh* SM = Wp ? ItemMesh(P, FightUtf8(Wp->model)) : nullptr)
		{
			ViewWeapon = NewObject<UStaticMeshComponent>(P, TEXT("ViewWeapon"));
			ViewWeapon->SetStaticMesh(SM);
			ViewWeapon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ViewWeapon->SetCastShadow(false);
			ViewWeapon->SetupAttachment(P->Camera);
			ViewWeapon->RegisterComponent();
		}
	}
	if (!ViewWeapon)
	{
		UpdateViewFists(P, !Wp && bWeaponReady && !bPlayerDead, nullptr);
		return;
	}
	ViewWeapon->SetVisibility(bWeaponReady && !bPlayerDead);
	// Held low on the right, blade up and forward; the wind-up draws it back, the swing sweeps it (remaster, I).
	FVector Loc(42.f, 17.f, -15.f);
	// Rot is the aim in the camera's frame (pitch up, yaw left-right); weapon models lie along their -Y axis (O: the
	// iron dagger), turned to point forward first.
	FRotator Rot(38.f, -14.f, 0.f);
	if (bWindingUp)
	{
		const float A = FMath::Clamp(WindUp / 0.6f, 0.f, 1.f);
		Loc += FVector(-8.f, 4.f, 6.f) * A;
		Rot += FRotator(25.f, 15.f, 0.f) * A;
	}
	else if (SwingTime >= 0.f)
	{
		const float U = FMath::Clamp(SwingTime / 0.32f, 0.f, 1.f);
		const float S = FMath::Sin(U * PI);
		if (PendingType == uint8(ash::combat::AttackType::Thrust)) Loc += FVector(30.f, -10.f, 6.f) * S;
		else if (PendingType == uint8(ash::combat::AttackType::Slash)) { Rot += FRotator(-20.f, -80.f * U + 30.f, 0.f) * 1.f; Loc += FVector(10.f, -24.f * U, 4.f) * S; }
		else { Rot += FRotator(-90.f * U + 20.f, 0.f, 0.f); Loc += FVector(10.f, -8.f, -8.f * U) * S; }
	}
	ViewWeapon->SetRelativeLocationAndRotation(Loc, FQuat(Rot) * FQuat(FRotator(0.f, 90.f, 0.f)));
	UpdateViewFists(P, false, bWeaponReady && !bPlayerDead ? &Loc : nullptr);
}

// ---- Crime --------------------------------------------------------------------------------------------------

void UAshCombatSubsystem::CommitCrime(uint8 Crime, AActor* Victim, int32 StolenValue)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	APawn* P = ThePlayer(W);
	if (!W || !D || !P) return;
	// Witnesses: living NPCs who can see the player, within 20 m (I), whose Alarm makes them report (the victim too).
	bool bSeen = false;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		if (C->IsDead() || C->bCreature) continue;
		if (const UAshReferenceComponent* R = RefOf(C->GetOwner()); R && R->IsDisabled()) continue;
		const float Dist = float(FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()));
		if (Dist > 2000.f) continue;
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshWitness), false, C->GetOwner());
		Q.AddIgnoredActor(P);
		const bool bSees = C->GetOwner() == Victim || !W->LineTraceSingleByChannel(Hit, C->GetOwner()->GetActorLocation() + FVector(0, 0, 60), P->GetActorLocation(), ECC_Visibility, Q);
		if (!bSees || !ash::combat::witnessReports(C->GetStats())) continue;
		bSeen = true;
		// Guards who witness an assault or murder fight; others may too (Fight, I).
		if ((Crime == uint8(ash::combat::Crime::Assault) || Crime == uint8(ash::combat::Crime::Murder)) && C->GetStats().ai.alarm >= 100 && C->GetOwner() != Victim)
			Arresting = C->GetOwner();
	}
	if (!bSeen) { UE_LOG(LogAshFight, Display, TEXT("Crime %d unseen"), Crime); return; }
	const int32 Add = ash::combat::bounty(*D, ash::combat::Crime(Crime), StolenValue);
	Bounty += Add;
	UE_LOG(LogAshFight, Display, TEXT("Crime %d seen: bounty +%d = %d"), Crime, Add, Bounty);
}

void UAshCombatSubsystem::PayFine(bool bKeepStolen)
{
	// The gold itself: the guards' result scripts take it (Player->RemoveItem gold_001 ..., O), so not again here.
	UE_LOG(LogAshFight, Display, TEXT("Fine settled (bounty %d)%s"), Bounty, bKeepStolen ? TEXT(" (keeping stolen goods)") : TEXT(""));
	// Stolen goods: ownership is not tracked on the player's items yet (later), so nothing is taken.
	Bounty = 0;
	Arresting.Reset();
	for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
		if (C->GetTarget() == ThePlayer(GetGameInstance()->GetWorld()) && !C->bCreature) C->StopCombat();
}

void UAshCombatSubsystem::GoToJail()
{
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const int32 Days = D ? ash::combat::jailDays(*D, Bounty) : 1;
	UE_LOG(LogAshFight, Display, TEXT("Jail: %d days for a bounty of %d"), Days, Bounty);
	if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Clock->AdvanceHours(float(Days) * 24.f);
	Bounty = 0;
	Arresting.Reset();
	for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
		if (C->GetTarget() == ThePlayer(GetGameInstance()->GetWorld()) && !C->bCreature) C->StopCombat();
	RestorePlayer();
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->Show(FString::Printf(TEXT("You have served %d day%s in jail."), Days, Days == 1 ? TEXT("") : TEXT("s")));
}

void UAshCombatSubsystem::ScanForArrest(float DeltaTime)
{
	if (Bounty <= 0 || bPlayerDead) { Arresting.Reset(); bArrestSpoken = bResisting = false; return; }
	if (bResisting) return;
	UWorld* W = GetGameInstance()->GetWorld();
	APawn* P = ThePlayer(W);
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!P || !Dl || (Sc && Sc->IsMenuMode())) return;
	// The conversation is over. Resisting started the guard fighting: leave it at that. Otherwise ask again later.
	if (bArrestSpoken)
	{
		bArrestSpoken = false;
		const AActor* Spoke = Arresting.Get();
		const UAshCombatComponent* SC = Spoke ? Spoke->FindComponentByClass<UAshCombatComponent>() : nullptr;
		if (SC && SC->IsFighting() && SC->GetTarget() == P) bResisting = true;
		Arresting.Reset();
		ArrestScan = 10.f;
		return;
	}
	if ((ArrestScan -= DeltaTime) > 0.f && !Arresting.IsValid()) return;
	ArrestScan = 1.f;
	// A guard (Alarm 100, I) within 30 m of the player walks over and speaks: the guards'
	// greetings handle the arrest (pay, jail, resist) through PcCrimeLevel and their result scripts.
	if (!Arresting.IsValid())
	{
		float Nearest = 3000.f;
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
		{
			if (C->IsDead() || C->bCreature || C->IsFighting() || C->GetStats().ai.alarm < 100) continue;
			if (const UAshReferenceComponent* R = RefOf(C->GetOwner()); !R || R->IsDisabled()) continue;
			const float D = float(FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()));
			if (D < Nearest) { Nearest = D; Arresting = C->GetOwner(); }
		}
		if (Arresting.IsValid()) UE_LOG(LogAshFight, Display, TEXT("%s comes to arrest the player (%.0f cm, bounty %d)"), *Arresting->GetActorNameOrLabel(), Nearest, Bounty);
	}
	AActor* G = Arresting.Get();
	if (!G) return;
	UAshCombatComponent* GC = G->FindComponentByClass<UAshCombatComponent>();
	if (GC && GC->IsDead()) { Arresting.Reset(); return; }
	const float Dist = float(FVector::Dist(G->GetActorLocation(), P->GetActorLocation()));
	if (Dist > 220.f)
	{
		// Once: a new package each frame would restart his walk every frame.
		if (GC && GC->IsFighting()) return;  // already coming at the player
		if (UAshWanderComponent* Wc = G->FindComponentByClass<UAshWanderComponent>(); Wc && Wc->PackageCode() != 3) Wc->AiFollow(P, 0.f);
		return;
	}
	if (UAshReferenceComponent* R = RefOf(G))
	{
		UE_LOG(LogAshFight, Display, TEXT("%s stops the player (bounty %d)"), *G->GetActorNameOrLabel(), Bounty);
		// A guard arrests rather than fights once he reaches a wanted player; "Resist Arrest" starts the fight again
		// (StartCombat in the guards' result scripts, O).
		if (GC) GC->StopCombat();
		if (UAshWanderComponent* Wc = G->FindComponentByClass<UAshWanderComponent>()) Wc->AiWander(0.f);
		Dl->Start(R);
		bArrestSpoken = true;
	}
}

// ---- Tick ---------------------------------------------------------------------------------------------------

void UAshCombatSubsystem::EnsureHud()
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !W->IsGameWorld() || !GEngine || !GEngine->GameViewport) return;
	if (Hud.IsValid() && HudWorld.Get() == W) return;
	if (HudWidget.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(HudWidget.ToSharedRef());
	Hud = SNew(SAshHud);
	HudWidget = Hud;
	HudWorld = W;
	GEngine->GameViewport->AddViewportWidgetContent(HudWidget.ToSharedRef(), 5);
}

void UAshCombatSubsystem::Tick(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !W->HasBegunPlay() || !ThePlayer(W)) return;
	EnsureHud();
	JustDied = MoveTemp(JustDiedNext);
	JustDiedNext.Reset();
	ash::combat::Stats& S = PlayerStats();
	if (!bPlayerDead)
		S.fatigue = FMath::Min(S.maxFatigue, S.fatigue + ash::combat::fatigueRegenPerSecond(S) * DeltaTime);
	if (bWindingUp) WindUp += DeltaTime;
	if (SwingTime >= 0.f)
	{
		SwingTime += DeltaTime;
		if (!bSwingLanded && SwingTime >= 0.14f) LandPlayerSwing();
		if (SwingTime >= 0.32f) SwingTime = -1.f;
	}
	UpdateViewWeapon(DeltaTime);
	ScanForArrest(DeltaTime);
	// Starting anywhere but the prison ship skips the opening: the game behaves as after it (CharGenState -1, as the
	// opening's last script leaves it), so guards no longer treat the player as a prisoner in character creation.
	if (!bCharGenChecked)
		if (UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); Sc && Sc->GlobalValues().count("chargenstate"))
		{
			bCharGenChecked = true;
			const UAshCharacterSubsystem* Chr = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
			if (Chr && !Chr->IsNewGame() && Sc->GlobalValues().at("chargenstate") == 0.0) Sc->SetGlobal("chargenstate", -1.0);
		}
	// The crime globals the guards' greetings read (spec/rules.md): what the player owes and whether they can pay.
	if (UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
	{
		const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
		UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		const int32 Gold = I ? I->PlayerInventory().gold() : 0;
		const int32 TurnIn = int32(float(Bounty) * (D ? D->gameFloat("fCrimeGoldTurnInMult", 0.9f) : 0.9f));
		const int32 Discount = int32(float(Bounty) * (D ? D->gameFloat("fCrimeGoldDiscountMult", 0.5f) : 0.5f));
		Sc->SetGlobal("pchascrimegold", Gold >= Bounty ? 1 : 0);
		Sc->SetGlobal("crimegoldturnin", TurnIn);
		Sc->SetGlobal("pchasturnin", Gold >= TurnIn ? 1 : 0);
		Sc->SetGlobal("crimegolddiscount", Discount);
	}
	HitFlash = FMath::Max(0.f, HitFlash - DeltaTime * 2.f);
	EnemyBarTime -= DeltaTime;
	if (Hud.IsValid())
	{
		Hud->Health = S.maxHealth > 0.f ? FMath::Clamp(S.health / S.maxHealth, 0.f, 1.f) : 0.f;
		Hud->Magicka = S.maxMagicka > 0.f ? FMath::Clamp(S.magicka / S.maxMagicka, 0.f, 1.f) : 0.f;
		Hud->Fatigue = S.maxFatigue > 0.f ? FMath::Clamp(S.fatigue / S.maxFatigue, 0.f, 1.f) : 0.f;
		Hud->Flash = HitFlash;
		Hud->Bounty = Bounty;
		UAshCombatComponent* E = LastEnemy.Get();
		if (E && EnemyBarTime > 0.f)
		{
			Hud->Enemy = E->MaxHealth() > 0.f ? FMath::Clamp(E->Health() / E->MaxHealth(), 0.f, 1.f) : 0.f;
			const UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			const UAshReferenceComponent* R = RefOf(E->GetOwner());
			const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
			const ash::esm::BaseObject* B = D && R ? D->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
			Hud->EnemyName = B ? FightUtf8(B->name) : FString();
		}
		else Hud->Enemy = -1.f;
	}
}

FString UAshCombatSubsystem::Describe()
{
	const ash::combat::Stats& S = PlayerStats();
	return FString::Printf(TEXT("Player health %.1f/%.0f magicka %.1f/%.0f fatigue %.1f/%.0f, weapon %s %s, bounty %d%s"),
		S.health, S.maxHealth, S.magicka, S.maxMagicka, S.fatigue, S.maxFatigue,
		EquippedWeapon() ? *FightUtf8(EquippedWeapon()->id) : TEXT("fists"), bWeaponReady ? TEXT("ready") : TEXT("away"), Bounty, bPlayerDead ? TEXT(", dead") : TEXT(""));
}

// ---- Console commands (tests) -------------------------------------------------------------------------------

static FAutoConsoleCommandWithWorld GAshReadyCmd(TEXT("Ash.Ready"), TEXT("Ready or sheathe the weapon (F)"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W)) C->ToggleWeapon(); }));

static FAutoConsoleCommandWithWorldAndArgs GAshAttackCmd(TEXT("Ash.Attack"), TEXT("Swing: Ash.Attack [hold seconds] [chop|slash|thrust]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W);
		if (!C) return;
		if (!C->IsWeaponReady()) C->ToggleWeapon();
		const float Hold = Args.Num() ? FCString::Atof(*Args[0]) : 0.6f;
		C->AttackPressed();
		FTimerHandle T;
		W->GetTimerManager().SetTimer(T, FTimerDelegate::CreateWeakLambda(C, [C]() { C->AttackReleased(); }), FMath::Max(0.01f, Hold), false);
	}));

static FAutoConsoleCommandWithWorld GAshCombatCmd(TEXT("Ash.Combat"), TEXT("Log the player's combat state and every actor fighting"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W);
		if (!C) return;
		UE_LOG(LogAshFight, Display, TEXT("%s"), *C->Describe());
		if (const APawn* P = ThePlayer(W))
			for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			{
				const float D = float(FVector::Dist(A->GetOwner()->GetActorLocation(), P->GetActorLocation()));
				if (D < 4000.f) UE_LOG(LogAshFight, Display, TEXT("  near: %s at %.0f cm, fight %d alarm %d%s"), *A->GetOwner()->GetActorNameOrLabel(), D,
					int32(A->GetStats().ai.fight), int32(A->GetStats().ai.alarm), A->bCreature ? TEXT(" creature") : TEXT(""));
			}
		for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			if (A->IsFighting() || A->IsDead() || A->Health() < A->MaxHealth())
				UE_LOG(LogAshFight, Display, TEXT("  %s: health %.1f/%.0f%s%s"), *A->GetOwner()->GetActorNameOrLabel(), A->Health(), A->MaxHealth(),
					A->IsDead() ? TEXT(" dead") : TEXT(""), A->IsFighting() ? TEXT(" fighting") : TEXT(""));
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshHurtCmd(TEXT("Ash.Hurt"), TEXT("Damage an actor by id (or the player with 'player'): Ash.Hurt <id> <amount>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W);
		if (!C || Args.Num() < 2) return;
		const float Amount = FCString::Atof(*Args.Last());
		const FString Id = FString::Join(TArray<FString>(Args.GetData(), Args.Num() - 1), TEXT(" "));
		if (Id.Equals(TEXT("player"), ESearchCase::IgnoreCase)) { C->DeliverHit(nullptr, ThePlayer(W), Amount, 0.f, false, nullptr); return; }
		for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* R = RefOf(A->GetOwner()); R && R->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase))
			{
				C->DeliverHit(ThePlayer(W), A->GetOwner(), Amount, 0.f, false, nullptr);
				return;
			}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshBountyCmd(TEXT("Ash.Bounty"), TEXT("Set the player's bounty: Ash.Bounty <gold>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W); C && Args.Num()) C->Bounty = FCString::Atoi(*Args[0]);
	}));
