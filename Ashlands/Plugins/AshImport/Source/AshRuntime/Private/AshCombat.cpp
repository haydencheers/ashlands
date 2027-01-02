#include "AshCombat.h"
#include "AshLua.h"
#include "AshUnits.h"
#include "AshChatter.h"
#include "AshAid.h"
#include "AshStreet.h"
#include "AshWerewolf.h"
#include "AshOptions.h"
#include "AshRules.h"
#include "AshHold.h"
#include "AshPerks.h"
#include "AshSpellShow.h"
#include "AshPick.h"
#include "AshStealth.h"
#include "ash/script/Host.h"
#include "AshGamepad.h"
#include "AshColours.h"
#include "AshUnits.h"
#include "AshHandy.h"
#include "AshWear.h"
#include "AshMagic.h"
#include "UObject/UObjectIterator.h"

#include "AshBehind.h"
#include "AshActors.h"
#include "AshUnits.h"
#include "AshFirstPerson.h"
#include "AshAssets.h"
#include "AshCells.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "AshSave.h"

#include "AshCharacter.h"
#include "AshCombatComponent.h"
#include "AshRide.h"
#include "Containers/Ticker.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshRipples.h"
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
#include "TimerManager.h"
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

namespace
{
const FLinearColor HudBreath(0.55f, 0.85f, 0.95f);
constexpr float kSwingHit = 0.14f, kSwingEnd = 0.32f;  // seconds after release (I)
}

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
	float Breath = -1;           // share of air left; < 0: hidden (head above water)
	FString EnemyName;
	float Flash = 0;
	int32 Bounty = 0;
	bool bLevel = false;         // a level is to be had for a night's sleep
	FString Ready, Effects, Stealth;  // what is in hand, what magic is on one, whether one is seen
	bool bCrosshair = true;      // not while a menu is open
	FString Fps;                 // empty: not wanted
	float Eye = -1.f;            // while sneaking: how nearly one is seen, 0 to 1; < 0: none
	float Ring = 0.f;            // somebody has heard something: fades from 1

	// The crosshair, and under it an arc that empties from both ends as the enemy loses health.
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bEnabled) const override
	{
		Layer = SCompoundWidget::OnPaint(Args, G, Cull, Out, Layer, Style, bEnabled) + 1;
		if (!bCrosshair) return Layer;
		const FVector2f Mid = FVector2f(G.GetLocalSize()) * 0.5f;
		const auto Line = [&](TArray<FVector2f> Points, const FLinearColor& C, float Thick, int32 At)
		{
			FSlateDrawElement::MakeLines(Out, At, G.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, C, true, Thick);
		};
		for (const FVector2f Dir : {FVector2f(1, 0), FVector2f(-1, 0), FVector2f(0, 1), FVector2f(0, -1)})
		{
			Line({Mid + Dir * 3.f, Mid + Dir * 9.f}, FLinearColor(0, 0, 0, 0.6f), 3.5f, Layer);
			Line({Mid + Dir * 3.5f, Mid + Dir * 8.5f}, FLinearColor(0.92f, 0.9f, 0.82f, 0.9f), 1.5f, Layer + 1);
		}
		// An eye that opens the more nearly one is seen; about it a ring when somebody has heard something.
		if (Eye >= 0.f || Ring > 0.f)
		{
			const FVector2f At = Mid - FVector2f(0.f, 118.f);
			const FLinearColor C = Eye >= 1.f ? FLinearColor(0.95f, 0.35f, 0.2f, 0.95f) : FLinearColor(0.9f, 0.88f, 0.8f, 0.85f);
			if (Eye >= 0.f)
			{
				TArray<FVector2f> Up, Down, Iris;
				const float Open = 1.5f + 7.5f * Eye;
				for (int32 I = 0; I <= 16; ++I)
				{
					const float T = I / 8.f - 1.f, H = Open * (1.f - T * T);
					Up.Add(At + FVector2f(T * 16.f, -H));
					Down.Add(At + FVector2f(T * 16.f, H));
					const float A = I / 16.f * 2.f * PI, Size = FMath::Min(3.6f, Open * 0.7f);
					Iris.Add(At + FVector2f(FMath::Cos(A), FMath::Sin(A)) * Size);
				}
				Line(Up, FLinearColor(0, 0, 0, 0.5f), 4.f, Layer);
				Line(Down, FLinearColor(0, 0, 0, 0.5f), 4.f, Layer);
				Line(MoveTemp(Up), C, 1.8f, Layer + 1);
				Line(MoveTemp(Down), C, 1.8f, Layer + 1);
				Line(MoveTemp(Iris), C, 1.8f, Layer + 1);
			}
			if (Ring > 0.f)
			{
				TArray<FVector2f> Round;
				for (int32 I = 0; I <= 32; ++I) { const float A = I / 32.f * 2.f * PI; Round.Add(At + FVector2f(FMath::Cos(A), FMath::Sin(A)) * (24.f + 10.f * (1.f - Ring))); }
				Line(MoveTemp(Round), FLinearColor(0.95f, 0.8f, 0.45f, 0.8f * Ring), 2.f, Layer + 1);
			}
		}
		if (Enemy < 0.f) return Layer + 1;
		// Angles from straight down, in degrees.
		const auto Arc = [&](float Half)
		{
			TArray<FVector2f> P;
			for (int32 I = 0; I <= 32; ++I)
			{
				const float A = FMath::DegreesToRadians(Half * (I / 16.f - 1.f));
				P.Add(Mid + FVector2f(FMath::Sin(A), FMath::Cos(A)) * 42.f);
			}
			return P;
		};
		Line(Arc(62.f), FLinearColor(0.02f, 0.02f, 0.02f, 0.65f), 8.f, Layer + 2);
		if (Enemy > 0.f) Line(Arc(60.f * Enemy), FLinearColor(0.8f, 0.07f, 0.04f, 0.95f), 5.f, Layer + 3);
		return Layer + 3;
	}

	void Construct(const FArguments&)
	{
		auto Bar = [](TAttribute<TOptional<float>> Pct, const FLinearColor& C) -> TSharedRef<SWidget>
		{
			// A dark track with a coloured fill whose width follows the value.
			return SNew(SBox).WidthOverride(180.f).HeightOverride(9.f).Padding(FMargin(0, 1))
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.02f, 0.02f, 0.02f, 0.7f)).Padding(0)
				.HAlign(HAlign_Left)
				[
					SNew(SBox).WidthOverride_Lambda([Pct]() { return 180.f * FMath::Clamp(Pct.Get().Get(0.f), 0.f, 1.f); })
					[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor_Lambda([Now = &C]() { return FSlateColor(*Now); })]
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
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(FLinearColor(1.f, 0.82f, 0.32f)).ShadowOffset(FVector2D(1, 1))
					.Text(FText::FromString(TEXT("Level up: sleep to gain it"))).Visibility_Lambda([this]() { return bLevel ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
				[
					SNew(SBox).Visibility_Lambda([this]() { return Breath >= 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Breath); }), HudBreath)]
				]
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Health); }), AshColours::Health)]
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Magicka); }), AshColours::Magicka)]
				+ SVerticalBox::Slot().AutoHeight()[Bar(TAttribute<TOptional<float>>::CreateLambda([this]() { return TOptional<float>(Fatigue); }), AshColours::Fatigue)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.9f, 0.75f, 0.4f))
					.Text_Lambda([this]() { return Bounty > 0 ? FText::FromString(FString::Printf(TEXT("Bounty %d"), Bounty)) : FText::GetEmpty(); })
				]
			]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0, 0, 24.f, 24.f))
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(FLinearColor(0.9f, 0.85f, 0.75f))
				.Justification(ETextJustify::Right).ShadowOffset(FVector2D(1, 1)).Text_Lambda([this]() { return FText::FromString(Ready); })
			]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0, 10.f, 14.f, 0))
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(FLinearColor(0.85f, 0.9f, 0.7f))
				.ShadowOffset(FVector2D(1, 1)).Text_Lambda([this]() { return FText::FromString(Fps); })
			]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(24.f, 24.f, 0, 0))
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 10)).ColorAndOpacity(FLinearColor(0.75f, 0.85f, 1.f))
				.ShadowOffset(FVector2D(1, 1)).Text_Lambda([this]() { return FText::FromString(Effects); })
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(0, 0, 0, 180.f))
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.7f))
				.ShadowOffset(FVector2D(1, 1)).Text_Lambda([this]() { return FText::FromString(Stealth); })
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(0, 100.f, 0, 0))
			[
				SNew(SVerticalBox).Visibility_Lambda([this]() { return Enemy >= 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.9f, 0.85f, 0.75f))
					.Text_Lambda([this]() { return FText::FromString(EnemyName); })
				]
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

// ARMO types, as often as a blow lands there: cuirass 30 %, helm, greaves, boots, pauldrons and shield 10 % each, gauntlets
// 5 % each (I).
int32 StruckSpot()
{
	static const int32 Spots[20] = {1, 1, 1, 1, 1, 1, 0, 0, 4, 4, 5, 5, 2, 2, 3, 3, 8, 8, 6, 7};
	return Spots[FMath::RandHelper(20)];
}

// The sound of the piece that covers the spot struck, by its weight; flesh where nothing does.
FString HitSound(const ash::esm::WorldDatabase* D, const TArray<FString>& Armor, bool bHandToHand)
{
	if (bHandToHand) return TEXT("Hand To Hand Hit");
	if (!D || Armor.IsEmpty()) return TEXT("Health Damage");
	const int32 Spot = StruckSpot();
	for (const FString& A : Armor)
		if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*A)); B && B->wearable && B->wearable->armor && (B->wearable->type == 9 ? 6 : B->wearable->type == 10 ? 7 : int32(B->wearable->type)) == Spot)
		{
			const int32 Skill = ash::combat::armorSkill(*D, *B);
			return Skill == 3 ? TEXT("Heavy Armor Hit") : Skill == 2 ? TEXT("Medium Armor Hit") : TEXT("Light Armor Hit");
		}
	return TEXT("Health Damage");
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
	return Assets && !ModelPath.IsEmpty() ? Assets->StaticMesh(TCHAR_TO_UTF8(*ModelPath), true).Mesh.Get() : nullptr;
}

ash::combat::Stats& UAshCombatSubsystem::PlayerStats()
{
	if (!Player.IsValid())
	{
		Player = MakeShared<ash::combat::Stats>();
		const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
		if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); C && D)
			*Player = ash::combat::statsFor(*D, C->Pc());
		// What scripts have added to the pools for good (ModHealth, SetMagicka on the player).
		if (const UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>())
			if (const TMap<FString, float>* Added = Kept->StatChanges.Find(TEXT("player")))
			{
				Player->health = Player->maxHealth = FMath::Max(1.f, Player->maxHealth + Added->FindRef(TEXT("health")));
				Player->magicka = Player->maxMagicka = FMath::Max(0.f, Player->maxMagicka + Added->FindRef(TEXT("magicka")));
				Player->fatigue = Player->maxFatigue = FMath::Max(0.f, Player->maxFatigue + Added->FindRef(TEXT("fatigue")));
			}
		AshWerewolf::Apply(GetGameInstance(), *Player);
	}
	return *Player;
}

void UAshCombatSubsystem::OnCharacterChanged()
{
	if (!Player.IsValid()) return;
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->StatsRebuilt();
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
	GetUp();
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
	// What they put on (AshOutfit), as far as it is armour.
	TArray<FString> Out;
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	UAshReferenceComponent* R = C ? RefOf(C->GetOwner()) : nullptr;
	if (!D || !R || !C->UsesWeapons()) return Out;
	if (!C->bCreature)
	{
		for (const FString& Id : AshOutfit(*R))
			if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable && B->wearable->armor) Out.Add(Id);
		return Out;
	}
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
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

void UAshCombatSubsystem::DeliverHit(AActor* From, AActor* To, float Damage, float FatigueDamage, bool bKnockdown, const ash::esm::BaseObject* Weapon, const ash::esm::BaseObject* Missile, bool bFists)
{
	if (!To) return;
	UWorld* W = To->GetWorld();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>();
	const bool bToPlayer = To == ThePlayer(W);
	UGameInstance* Own = GetGameInstance();
	const int32 Art = From && From == ThePlayer(W) ? (AshWerewolf::Is(Own) ? -1 : ash::combat::weaponSkill(Weapon)) : -1;  // the player's way of fighting
	const bool bFull = PendingSwing >= 0.95f;
	UAshCombatComponent* Victim = bToPlayer ? nullptr : To->FindComponentByClass<UAshCombatComponent>();
	if (!bToPlayer && (!Victim || Victim->IsDead())) return;
	AshLua::Hit(From, To, Damage, FatigueDamage, Weapon ? FString(UTF8_TO_TCHAR(Weapon->id.c_str())) : FString(), Missile ? FString(UTF8_TO_TCHAR(Missile->id.c_str())) : FString(), From == ThePlayer(W) ? PendingSwing : 1.f);
	if (!bToPlayer && Weapon)  // whoever wields it (HitOnMe): Ingmar has to be seen killing his draugr
		if (const UAshReferenceComponent* Hit = To->FindComponentByClass<UAshReferenceComponent>())
			JustHitNext.Add((Hit->Key() + TEXT("|") + UTF8_TO_TCHAR(Weapon->id.c_str())).ToLower());

	// Armour (spec/rules.md): the worn pieces and the wearer's armour skills.
	const TArray<FString> Armor = bToPlayer ? PlayerArmor() : ActorArmor(Victim);
	const ash::combat::Stats& Wearer = bToPlayer ? PlayerStats() : Victim->GetStats();
	std::vector<std::string> Ids;
	for (const FString& A : Armor) Ids.push_back(TCHAR_TO_UTF8(*A));
	const float Rating = D ? ash::combat::armorRating(*D, Wearer, Ids) : 0.f;
	// Silver bites werewolves (fWereWolfSilverWeaponDamageMult).
	if (const ash::esm::BaseObject* Edge = Missile && Missile->weapon ? Missile : Weapon; D && Edge && Edge->weapon && (Edge->weapon->flags & ash::esm::kWeaponSilver)
		&& (bToPlayer || RefOf(To)) && AshWerewolf::Is(GetGameInstance(), bToPlayer ? nullptr : RefOf(To))) Damage *= D->gameFloat("fWereWolfSilverWeaponDamageMult", 2.f);
	// Fists tire people out; they hurt only those who can no longer stand. Creatures feel them at once.
	if (bFists && (bToPlayer ? !IsKnockedOut() && PlayerStats().fatigue > 0.f : !Victim->bCreature && !Victim->IsOut() && Victim->GetStats().fatigue > 0.f)) Damage *= Art == AshPerks::HandToHand && AshPerks::Has(Own, Art, 75) ? 0.35f : 0.f;
	if (Art == AshPerks::HandToHand && bFull && bFists && AshPerks::Has(Own, Art, 100)) bKnockdown = true;
	if (Art == AshPerks::Blunt && AshPerks::Has(Own, Art, 25)) FatigueDamage += Damage * 0.6f;
	// Worn armour is weaker (the average of the pieces).
	float WornRating = Rating;
	if (bToPlayer && Armor.Num())
	{
		float Sum = 0.f;
		for (const FString& A : Armor) Sum += AshWear::Factor(GetGameInstance(), A);
		WornRating = Rating * Sum / Armor.Num();
	}
	if (bToPlayer && AshPerks::Has(Own, AshPerks::Unarmored, 100) && AshPerks::Bare(Own))
		if (const UAshInventorySubsystem* Dress = Own->GetSubsystem<UAshInventorySubsystem>(); Dress && Dress->Equipped.Contains(TEXT("robe"))) WornRating += 20.f;
	if (Art == AshPerks::Blunt && bFull && AshPerks::Has(Own, Art, 50)) WornRating *= 0.75f;
	if (Art == AshPerks::Marksman && bFull && AshPerks::Has(Own, Art, 75)) WornRating *= 0.5f;
	float Shield = 0.f;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
	{
		namespace fx = ash::magic::fx;
		const UAshReferenceComponent* VictimRef = bToPlayer ? nullptr : To->FindComponentByClass<UAshReferenceComponent>();
		for (const int32 E : {fx::Shield, fx::FireShield, fx::LightningShield, fx::FrostShield}) Shield += Mg->Total(E, VictimRef);
	}
	float Final = Damage > 0.f ? ash::combat::applyArmor(Damage, WornRating + Shield) : 0.f;
	// Sanctuary: with no to-hit roll it takes the edge off a blow instead (half its magnitude, in percent).
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
		Final *= 1.f - FMath::Clamp(Mg->Total(ash::magic::fx::Sanctuary, bToPlayer ? nullptr : To->FindComponentByClass<UAshReferenceComponent>()) / 200.f, 0.f, 0.75f);
	// Fortify Attack, likewise, adds to it.
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
		Final *= 1.f + FMath::Max(0.f, Mg->Total(117, From == ThePlayer(W) ? nullptr : From ? From->FindComponentByClass<UAshReferenceComponent>() : nullptr)) / 200.f;
	// Ghosts, daedra and the like: only an enchanted weapon, or one marked for it, bites fully.
	const auto Bites = [](const ash::esm::BaseObject* B) { return B && ((B->item && !B->item->enchantment.empty()) || (B->weapon && (B->weapon->flags & 1))); };
	const bool bSpecial = Bites(Weapon) || Bites(Missile);
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && !bSpecial && Final > 0.f && (Weapon || From == ThePlayer(W)))
		if (const float Resist = Mg->NormalWeaponResist(bToPlayer ? nullptr : To->FindComponentByClass<UAshReferenceComponent>()); Resist > 0.f)
		{
			Final *= 1.f - Resist;
			if (Resist >= 1.f && From == ThePlayer(W))
				if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("Your weapon has no effect."));
		}
	if (!bToPlayer && From == ThePlayer(W)) Final /= FMath::Max(0.1f, AshOptions::Difficulty());  // harder: what the player deals counts for less, too
	if (Art == AshPerks::LongBlade && AshPerks::Has(Own, Art, 50)) Final *= 1.f + 0.04f * FMath::Min(5, InARow++);
	if (Art == AshPerks::Axe && bFull && AshPerks::Has(Own, Art, 100) && Victim->GetStats().health < 0.3f * Victim->GetStats().maxHealth) Final *= 2.f;
	if (Art == AshPerks::Spear && AshPerks::Has(Own, Art, 50) && Victim->IsRunning()) Final *= 2.f;
	if (Art == AshPerks::Blunt && AshPerks::Has(Own, Art, 100) && Victim->LiesDown()) Final *= 2.f;
	if (Art == AshPerks::ShortBlade && AshPerks::Has(Own, Art, 75) && Victim->IsStaggered()) Final *= 2.f;
	if (bToPlayer && Final > 0.f)
	{
		const double Now = W->GetTimeSeconds();
		if (Now - LastStruck > 20.0 && AshPerks::Has(Own, AshPerks::MediumArmor, 75) && AshPerks::FullSuit(Own, AshPerks::MediumArmor)) Final *= 0.5f;
		LastStruck = Now;
		InARow = 0;
		const AAshPlayerCharacter* Body = Cast<AAshPlayerCharacter>(To);
		if (Body && Body->IsDodging() && AshPerks::Has(Own, AshPerks::LightArmor, 100) && AshPerks::FullSuit(Own, AshPerks::LightArmor)) Final *= 0.5f;
		if (bKnockdown && AshPerks::Has(Own, AshPerks::HeavyArmor, 50) && AshPerks::FullSuit(Own, AshPerks::HeavyArmor)) bKnockdown = false;
	}
	const float Unblocked = Final;
	Final = Blocked(From, To, Final, bKnockdown);
	if (bToPlayer && Missile && Final < Unblocked && AshPerks::Has(Own, AshPerks::Block, 75)) Final = 0.f;
	if (V) V->PlayVaried(RefOf(To), bFists && AshWerewolf::Is(GetGameInstance(), RefOf(From)) ? FString(TEXT("WolfHit1")) : HitSound(D, Armor, bFists || (!Weapon && Final <= 0.f)));
	if (Final > 0.f && From) Bleed(From, To);
	// A shield of fire, frost or lightning strikes back at whoever comes near enough to hit.
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && From && !(Weapon && ash::combat::isRanged(Weapon)))
	{
		namespace fx = ash::magic::fx;
		const UAshReferenceComponent* Mine = bToPlayer ? nullptr : RefOf(To);
		const UAshReferenceComponent* Theirs = From == ThePlayer(W) ? nullptr : RefOf(From);
		float Sting = 0.f;
		for (const auto& [Guard, Against] : {std::pair<int32, int32>{fx::FireShield, fx::ResistFire}, {fx::FrostShield, fx::ResistFrost}, {fx::LightningShield, fx::ResistShock}})
			Sting += Mg->Total(Guard, Mine) * (D ? D->gameFloat("fElementalShieldMult", 0.1f) : 0.1f) * FMath::Clamp(1.f - Mg->Total(Against, Theirs) / 100.f, 0.f, 2.f);
		if (Sting > 0.f && (Theirs || From == ThePlayer(W)))
		{
			if (From == ThePlayer(W)) HurtPlayer(Sting);
			else
			{
				// The shield is the bearer's own doing: for a script that asks, struck by what they wield (Ingmar's sword raises one).
				if (const UAshReferenceComponent* Stung = RefOf(From); Stung && Victim && !Victim->WeaponId().IsEmpty()) JustHitNext.Add((Stung->Key() + TEXT("|") + UTF8_TO_TCHAR(std::string(ash::items::kindOf(std::string(TCHAR_TO_UTF8(*Victim->WeaponId())))).c_str())).ToLower());
				DeliverSpellDamage(bToPlayer ? To : nullptr, From, Sting);
			}
		}
	}

	if (bToPlayer)
	{
		if (Armor.Num() && Damage > 0.f) AshWear::Damage(GetGameInstance(), Armor[FMath::RandHelper(Armor.Num())], Damage * 0.5f);
		PlayerTakeHit(From, Final, FatigueDamage, bKnockdown);
		if (From && Weapon)
			if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
				for (const ash::esm::BaseObject* B : {Weapon, Missile}) if (B) Mg->StrikePlayer(From, UTF8_TO_TCHAR(B->id.c_str()));
		return;
	}
	// The very thing in the hand, not just its kind.
	const UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const auto Mine = [&](const ash::esm::BaseObject* B)
	{
		const FString InHand = Bag ? Bag->EquippedWeapon() : FString(), Kind = UTF8_TO_TCHAR(B->id.c_str());
		return InHand.Equals(Kind, ESearchCase::IgnoreCase) || InHand.StartsWith(Kind + TEXT("#"), ESearchCase::IgnoreCase) ? InHand : Kind;
	};
	const FString Wielded = From == ThePlayer(W) && Weapon ? Mine(Weapon) : FString();
	if (Damage > 0.f && !bToPlayer && Armor.Num() && Victim->UsesWeapons()) AshWear::DamageTheirs(GetGameInstance(), RefOf(To), Armor[FMath::RandHelper(Armor.Num())], Damage * (Art == AshPerks::Axe && AshPerks::Has(Own, Art, 50) ? 1.f : 0.5f));

	const bool bFromPlayer = From == ThePlayer(W);
	if (bFromPlayer)
	{
		const UAshWanderComponent* Goes = To->FindComponentByClass<UAshWanderComponent>();
		if (!Goes || !Goes->Follows(From)) Rally(To);
	}
	if (bFromPlayer && bSneaking && !Victim->IsFighting() && !Notices(To))
	{
		Final *= Art == AshPerks::ShortBlade && AshPerks::Has(Own, Art, 50) ? 8.f : 4.f;  // fCombatCriticalStrikeMult (spec/rules.md)
		if (Art == AshPerks::ShortBlade && AshPerks::Has(Own, Art, 100) && Victim->GetStats().level <= PlayerStats().level + 5) Final = FMath::Max(Final, Victim->GetStats().health + 1.f);
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("Critical Damage"));
	}
	// Attacking someone who was not fighting the player is assault (crime: §10.12).
	const UAshWanderComponent* Mate = To->FindComponentByClass<UAshWanderComponent>();
	if (bFromPlayer && !Victim->IsFighting() && !Victim->bCreature && !(Mate && Mate->Follows(From) && !IsArresting(To))) CommitCrime(uint8(ash::combat::Crime::Assault), To);
	if (bFromPlayer && Weapon)
		if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
			for (const ash::esm::BaseObject* B : {Weapon, Missile}) if (B) Mg->Strike(To, B == Weapon ? Wielded : FString(UTF8_TO_TCHAR(B->id.c_str())));
	if (!Wielded.IsEmpty()) AshWear::Damage(GetGameInstance(), Mine(Weapon), 1.f);
	if (!bFromPlayer && From)
		if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
			for (const ash::esm::BaseObject* B : {Weapon, Missile}) if (B) Mg->StrikeOther(From, To, UTF8_TO_TCHAR(B->id.c_str()));
	if (Victim->IsDead()) return;
	const bool bKilled = Victim->TakeHit(From, Final, FatigueDamage, bKnockdown);
	if (Art == AshPerks::Axe && bKilled && AshPerks::Has(Own, Art, 75)) PlayerStats().fatigue = FMath::Min(PlayerStats().maxFatigue, PlayerStats().fatigue + 0.25f * PlayerStats().maxFatigue);
	if (!bKilled && bFull && (Final > 0.f || bFists))
	{
		if (Art == AshPerks::Blunt && AshPerks::Has(Own, Art, 75)) Victim->Stun();
		if (Art == AshPerks::HandToHand && bFists && AshPerks::Has(Own, Art, 50) && FMath::FRand() < 0.35f) Disarm(*Victim);
		if (Art == AshPerks::Spear && PendingType == uint8(ash::combat::AttackType::Thrust) && AshPerks::Has(Own, Art, 100)) Victim->Slow(3.f);
		if (UAshMagicSubsystem* Mg = Own->GetSubsystem<UAshMagicSubsystem>(); Mg && Art == AshPerks::Axe && AshPerks::Has(Own, Art, 25)) Mg->Wound(To);
	}
	if (bFromPlayer)
	{
		// Scripts that watch for being attacked (OnPCHitMe).
		if (UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
			if (UAshReferenceComponent* Hit = To->FindComponentByClass<UAshReferenceComponent>())
				if (ash::script::Locals* L = Scripts->LocalsFor(Hit))
					if (ash::script::LocalSlot Slot; L->find("onpchitme", Slot)) L->set(Slot, 1);
		LastEnemy = Victim;
		EnemyBarTime = 4.f;
		// Practice (spec/rules.md): the weapon skill on a hit, the armour skills when hit.
		if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); C && D)
			C->Practice(ash::combat::weaponSkill(Weapon), 0);
	}
	if (bKilled && bFromPlayer && !Victim->bCreature && !Victim->AttackedPlayerFirst()) CommitCrime(uint8(ash::combat::Crime::Murder), To);
}

namespace { constexpr int32 kUnarmoredSkill = 17; }  // SKIL order

// ---- The player loses their feet -----------------------------------------------------------------------------

void UAshCombatSubsystem::LoseGrip()
{
	bWindingUp = bBlocking = false;
	SwingTime = -1.f;
}

void UAshCombatSubsystem::Topple(bool bKnockout)
{
	if (bDown || bPlayerDead) { bOut |= bKnockout && bDown; return; }
	if (SteadyFor > 0.f || AshWerewolf::Is(GetGameInstance())) return;
	bDown = true;
	bOut = bKnockout;
	bOutNews |= bKnockout;
	DownTime = 0.f;
	LoseGrip();
	UE_LOG(LogAshFight, Display, TEXT("The player is knocked %s"), bKnockout ? TEXT("out") : TEXT("down"));
}

void UAshCombatSubsystem::GetUp()
{
	bDown = bOut = bOutNews = false;
	DownTime = SteadyFor = StaggerFor = 0.f;
}

bool UAshCombatSubsystem::MayAct() const
{
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	return !bPlayerDead && !bDown && StaggerFor <= 0.f && !(Mg && Mg->Movement().bParalyzed);
}

static TAutoConsoleVariable<float> CVarBloodTime(TEXT("Ash.BloodTime"), 0.45f, TEXT("How many seconds a splash of blood lasts"));

// Red from flesh, white dust from bones, sparks from metal, as the record says. The game's own splashes.
void UAshCombatSubsystem::Bleed(AActor* From, AActor* To)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(To);
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const UAshReferenceComponent* R = RefOf(To);
	if (!Assets || !D || !FApp::CanEverRender()) return;
	const ash::esm::BaseObject* B = R ? D->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	const uint32 Kind = B && B->actor ? uint32(B->actor->flags) : 0;
	static const char* const Models[3] = {"bloodsplat.nif", "bloodsplat2.nif", "bloodsplat3.nif"};
	UStaticMesh* Mesh = Assets->StaticMesh(Models[FMath::RandHelper(3)]).Mesh.Get();
	if (!Mesh) return;
	FVector Origin, Extent;
	To->GetActorBounds(true, Origin, Extent);
	const FVector Way = (From->GetActorLocation() - Origin).GetSafeNormal2D();
	const FVector At = To == ThePlayer(To->GetWorld()) ? Origin + Way * 60.f : Origin + Way * FMath::Min(Extent.X, Extent.Y) * 0.7f + FVector(0, 0, Extent.Z * 0.3f);
	AActor* Splash = To->GetWorld()->SpawnActor<AActor>();
	if (!Splash) return;
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Splash);
	Splash->SetRootComponent(M);
	M->SetStaticMesh(Mesh);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetVisibleInRayTracing(false);
	M->RegisterComponent();
	if (UTexture2D* Dust = Kind & 0xC00 ? Assets->Texture(Kind & 0x400 ? "tx_blood_white.tga" : "tx_blood_gold.tga") : nullptr)
		for (int32 I = 0; I < M->GetNumMaterials(); ++I)
			if (UMaterialInstanceDynamic* Mine = M->CreateDynamicMaterialInstance(I)) Mine->SetTextureParameterValue(TEXT("BaseTexture"), Dust);
	Splash->SetActorLocationAndRotation(At, Way.Rotation());
	Splash->SetActorScale3D(FVector(0.35f));  // the model fills two metres
	Splash->SetLifeSpan(CVarBloodTime.GetValueOnGameThread());
}

void UAshCombatSubsystem::PlayerTakeHit(AActor* From, float Damage, float FatigueDamage, bool bKnockdown)
{
	if (bPlayerDead) return;
	ash::combat::Stats& S = PlayerStats();
	Damage *= AshOptions::Difficulty();
	Rally(From);
	S.health -= Damage;
	const bool bSpent = S.fatigue > 0.f && FatigueDamage >= S.fatigue;
	S.fatigue = FMath::Max(0.f, S.fatigue - FatigueDamage);
	HitFlash = 1.f;
	if (From && S.health > 0.f)
	{
		if (bSpent || bKnockdown) Topple(bSpent);
		else if (Damage >= 0.2f * FMath::Max(1.f, S.maxHealth) && SteadyFor <= 0.f && !bDown) { LoseGrip(); StaggerFor = 0.35f; SteadyFor = 1.5f; }  // the same fifth as for everyone else
	}
	if (Damage > 0.f)
		if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->CatchDisease(From);
	UE_LOG(LogAshFight, Display, TEXT("Player hit by %s for %.1f: health %.1f/%.0f"), From ? *From->GetActorNameOrLabel() : TEXT("?"), Damage, S.health, S.maxHealth);
	// The armour skill of whatever covers the spot struck is practised; bare skin practises Unarmored.
	if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
		if (const ash::esm::WorldDatabase* D = FightDb(GetGameInstance()))
		{
			const int32 Spot = StruckSpot();
			int32 Skill = kUnarmoredSkill;
			for (const FString& A : PlayerArmor())
				if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*A)); B && B->wearable && B->wearable->armor)
				{
					const int32 Type = B->wearable->type;  // bracers (9, 10) cover the hands as gauntlets do
					if ((Type == 9 ? 6 : Type == 10 ? 7 : Type) == Spot) { Skill = ash::combat::armorSkill(*D, *B); break; }
				}
			if (Skill >= 0) C->Practice(Skill, 0);
		}
	if (S.health <= 0.f) PlayerDies();
}

void UAshCombatSubsystem::HurtPlayer(float Damage)
{
	if (bPlayerDead) return;
	ash::combat::Stats& S = PlayerStats();
	S.health -= Damage;
	if (S.health <= 0.f) PlayerDies();
}

void UAshCombatSubsystem::DeliverSpellDamage(AActor* From, AActor* To, float Damage)
{
	UAshCombatComponent* Victim = To ? To->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (!Victim || Victim->IsDead()) return;
	const bool bMine = From == ThePlayer(To->GetWorld());
	if (bMine) Damage /= FMath::Max(0.1f, AshOptions::Difficulty());
	if (bMine) { LastEnemy = Victim; EnemyBarTime = 4.f; }
	if (!Victim->TakeHit(From, Damage, 0.f, false) || !bMine) return;
	if (!Victim->bCreature && !Victim->AttackedPlayerFirst()) CommitCrime(uint8(ash::combat::Crime::Murder), To);
	// What kills one leaps to the next who is in the fight.
	if (!AshPerks::Has(GetGameInstance(), AshPerks::Destruction, 100)) return;
	UAshCombatComponent* Next = nullptr;
	double Near = 700.0;
	for (UAshCombatComponent* C : UAshCombatComponent::All(To->GetWorld()))
		if (const double Far = FVector::Dist(C->GetOwner()->GetActorLocation(), To->GetActorLocation()); C != Victim && !C->IsDead() && C->IsFighting() && C->GetTarget() == From && Far < Near) { Near = Far; Next = C; }
	if (!Next) return;
	if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(To)) Looks->Once(TEXT("VFX_DestructArea"), Next->GetOwner()->GetActorLocation());
	DeliverSpellDamage(From, Next->GetOwner(), FMath::Max(15.f, Damage));
}


void UAshCombatSubsystem::Rally(AActor* Foe)
{
	const APawn* P = Foe ? ThePlayer(Foe->GetWorld()) : nullptr;
	if (!P || Foe == P) return;
	for (UAshCombatComponent* C : UAshCombatComponent::All(Foe->GetWorld()))
	{
		AActor* Who = C->GetOwner();
		if (Who == Foe || C->IsDead() || C->IsFighting() || C->LetItBe()) continue;  // could not get at them: they come along first
		if (const UAshWanderComponent* Wc = Who->FindComponentByClass<UAshWanderComponent>(); Wc && Wc->Follows(P) && !IsArresting(Who)) { C->StartCombat(Foe); C->Defends(); }
	}
}

void UAshCombatSubsystem::HostileSpell(AActor* Victim)
{
	UAshCombatComponent* C = Victim ? Victim->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (C) C->MarkStruckByPlayer();
	if (!C || C->IsDead()) return;
	if (!C->IsFighting() && !C->bCreature) CommitCrime(uint8(ash::combat::Crime::Assault), Victim);
	Provoke(Victim);
}

float UAshCombatSubsystem::Blocked(AActor* From, AActor* To, float Damage, bool& bKnockdown)
{
	if (!From || !To || Damage <= 0.f) return Damage;
	UWorld* W = To->GetWorld();
	const bool bPlayer = To == ThePlayer(W);
	UAshCombatComponent* Actor = bPlayer ? nullptr : To->FindComponentByClass<UAshCombatComponent>();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	if (!D || (bPlayer ? !bBlocking : !Actor)) return Damage;
	bool bShield = false;
	FString ShieldId;
	for (const FString& Id : bPlayer ? PlayerArmor() : ActorArmor(Actor))
		if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable && B->wearable->armor && B->wearable->type == 8) { bShield = true; ShieldId = Id; }
	// Only from the front.
	FVector Facing = To->GetActorForwardVector();
	if (bPlayer)
	{
		if (const APlayerController* PC = W->GetFirstPlayerController()) Facing = PC->GetControlRotation().Vector();
	}
	else Facing = FRotator(0.f, To->GetActorRotation().Yaw - Actor->ForwardYawOffset, 0.f).Vector();
	const FVector Way = (From->GetActorLocation() - To->GetActorLocation()).GetSafeNormal2D();
	if (FVector::DotProduct(Way, Facing.GetSafeNormal2D()) < 0.35f) return Damage;
	const ash::combat::Stats& S = bPlayer ? PlayerStats() : Actor->GetStats();
	// NPCs with a shield catch a blow now and then, by their skill.
	if (!bPlayer && (!bShield || !Actor->UsesWeapons() || FMath::FRand() > S.skills[0] / 200.f)) return Damage;
	const float Left = Damage * (1.f - ash::combat::blockedShare(S.skills[0], bShield));
	bKnockdown = false;
	if (bPlayer && bShield) AshWear::Damage(GetGameInstance(), ShieldId, Damage - Left);  // it takes what it keeps off
	ash::combat::Stats& Mine = bPlayer ? PlayerStats() : Actor->GetStats();
	Mine.fatigue = FMath::Max(0.f, Mine.fatigue - Damage * (bPlayer && AshPerks::Has(GetGameInstance(), AshPerks::Block, 25) ? 0.2f : 0.4f));
	if (bPlayer && W->GetTimeSeconds() - BlockSince < 0.35 && AshPerks::Has(GetGameInstance(), AshPerks::Block, 50) && FVector::Dist(From->GetActorLocation(), To->GetActorLocation()) < 350.0)
		if (UAshCombatComponent* Dealer = From->FindComponentByClass<UAshCombatComponent>()) Dealer->Stun();
	if (bPlayer)
		if (UAshCharacterSubsystem* C = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) C->Practice(0, 0);
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayVaried(RefOf(To), bShield ? TEXT("Heavy Armor Hit") : TEXT("Light Armor Hit"));
	UE_LOG(LogAshFight, Display, TEXT("%s blocks: %.1f of %.1f gets through"), bPlayer ? TEXT("The player") : *To->GetActorNameOrLabel(), Left, Damage);
	return Left;
}

void UAshCombatSubsystem::Disarm(UAshCombatComponent& Who)
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const UAshReferenceComponent* R = RefOf(Who.GetOwner());
	const FString What = Who.WeaponId();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const ash::esm::BaseObject* B = D && !What.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*What)) : nullptr;
	if (!Inv || !R || !B || !B->weapon || What.StartsWith(TEXT("bound_")) || !Inv->InventoryOf(R).remove(TCHAR_TO_UTF8(*What), 1)) return;
	const AActor* A = Who.GetOwner();
	FVector At = A->GetActorLocation() + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 110.0;
	FHitResult Hit;
	if (A->GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 80), At - FVector(0, 0, 400), ECC_Visibility)) At.Z = Hit.ImpactPoint.Z + 4.0;
	LeaveShot(UTF8_TO_TCHAR(std::string(ash::items::kindOf(std::string(TCHAR_TO_UTF8(*What)))).c_str()), At, FMath::FRandRange(0.f, 360.f));
	Who.Rearm();
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("The weapon flies from their hand."));
}

bool UAshCombatSubsystem::DrawsBow() const { return bWindingUp && EquippedWeapon() && ash::combat::isRanged(EquippedWeapon()); }

bool UAshCombatSubsystem::ShieldFaces(const AActor* From) const
{
	const UWorld* W = From ? From->GetWorld() : nullptr;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	if (!bBlocking || !PC || !PC->GetPawn() || !D) return false;
	if (FVector::DotProduct((From->GetActorLocation() - PC->GetPawn()->GetActorLocation()).GetSafeNormal2D(), PC->GetControlRotation().Vector().GetSafeNormal2D()) < 0.35) return false;
	for (const FString& Id : PlayerArmor())
		if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable && B->wearable->armor && B->wearable->type == 8) return true;
	return false;
}

FString UAshCombatSubsystem::PlayerAmmo(
const ash::esm::BaseObject& Launcher) const
{
	const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	if (!Inv || !D || !Launcher.weapon) return FString();
	const int32 Want = Launcher.weapon->type == 9 ? 12 : Launcher.weapon->type == 10 ? 13 : -1;
	UAshInventorySubsystem* Mutable = const_cast<UAshInventorySubsystem*>(Inv);
	if (const FString* Worn = Inv->Equipped.Find(TEXT("ammo")))
		if (const ash::esm::BaseObject* A = D->findItem(TCHAR_TO_UTF8(**Worn)); A && A->weapon && A->weapon->type == Want && Mutable->PlayerInventory().count(TCHAR_TO_UTF8(**Worn)) > 0)
			return *Worn;
	FString Best;
	int32 Most = -1;
	for (const ash::items::ItemStack& S : Mutable->PlayerInventory().stacks())
		if (const ash::esm::BaseObject* A = D->findItem(S.id); A && A->weapon && A->weapon->type == Want && S.count > 0 && int32(A->weapon->chop[1]) > Most)
		{
			Most = A->weapon->chop[1];
			Best = FightUtf8(S.id);
		}
	return Best;
}

FString UAshCombatSubsystem::ShotsLeft() const
{
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Wp || !Inv || !ash::combat::isRanged(Wp)) return FString();
	const bool bThrown = Wp->weapon->type == 11;
	const FString What = bThrown ? Inv->EquippedWeapon() : PlayerAmmo(*Wp);
	if (What.IsEmpty()) return Wp->weapon->type == 10 ? TEXT("No bolts") : TEXT("No arrows");
	const int32 Many = Inv->PlayerInventory().count(TCHAR_TO_UTF8(*What.ToLower()));
	return bThrown ? FString::Printf(TEXT("%d left"), Many) : FString::Printf(TEXT("%s  x%d"), *Inv->DisplayName(What), Many);
}

void UAshCombatSubsystem::Shoot(AActor* From, const FVector& At, const FVector& Direction, float Draw, const FString& Launcher, const FString& Ammo)
{
	UWorld* W = From ? From->GetWorld() : nullptr;
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const ash::esm::BaseObject* L = D ? D->findItem(TCHAR_TO_UTF8(*Launcher)) : nullptr;
	const ash::esm::BaseObject* A = D && !Ammo.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Ammo)) : nullptr;
	if (!W || !L) return;
	UAshCombatComponent* Actor = From->FindComponentByClass<UAshCombatComponent>();
	const ash::combat::Stats& S = Actor ? Actor->GetStats() : PlayerStats();
	const ash::combat::Hit H = ash::combat::rangedHit(S, L, A, Draw);
	FAshShot Shot;
	Shot.Shooter = From;
	Shot.Velocity = Direction.GetSafeNormal() * (1600.f + 2200.f * Draw);
	Shot.Damage = H.damage;
	Shot.FatigueDamage = H.fatigueDamage;
	Shot.Launcher = Launcher;
	Shot.Ammo = Ammo;
	Shot.Actor = W->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Shot.Actor);
	Shot.Actor->SetRootComponent(Root);
	Root->RegisterComponent();
	if (UStaticMesh* Mesh = ItemMesh(this, FightUtf8((A ? A : L)->model)))
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Shot.Actor);
		M->SetStaticMesh(Mesh);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		// Lay the mesh's longest side along the flight.
		const FVector E = Mesh->GetBoundingBox().GetExtent();
		const FVector Long = E.X >= E.Y && E.X >= E.Z ? FVector::XAxisVector : E.Y >= E.Z ? FVector::YAxisVector : FVector::ZAxisVector;
		M->SetRelativeRotation(FQuat::FindBetweenNormals(Long, FVector::XAxisVector));
		M->SetupAttachment(Root);
		M->RegisterComponent();
	}
	Shot.Actor->SetActorLocationAndRotation(At, Shot.Velocity.Rotation());
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayVaried(Actor ? RefOf(From) : nullptr,
		L->weapon->type == 10 ? TEXT("crossbowShoot") : L->weapon->type == 11 ? TEXT("SwishM") : TEXT("bowShoot"));
	UE_LOG(LogAshFight, Display, TEXT("%s shoots %s (%.1f damage)"), *From->GetActorNameOrLabel(), *(Ammo.IsEmpty() ? Launcher : Ammo), H.damage);
	Shots.Add(Shot);
}

// One that missed can be picked up again. The world keeps the last thirty: older ones are gone.
void UAshCombatSubsystem::LeaveShot(const FString& Item, const FVector& At, float Yaw)
{
	UWorld* W = GetGameInstance()->GetWorld();
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	if (!W || !State || !D || !D->findItem(TCHAR_TO_UTF8(*Item)) || Item.StartsWith(TEXT("bound_"), ESearchCase::IgnoreCase)) return;
	TArray<TPair<int32, FString>> Old;
	for (const auto& [Key, P] : State->Moved) if (P.Origin == TEXT("shot")) Old.Add({P.RefNum, Key});
	Old.Sort();
	for (int32 I = 0; I + 29 < Old.Num(); ++I)
	{
		State->Moved.Remove(Old[I].Value);
		State->Disabled.Remove(Old[I].Value);
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
			if (It->GetWorld() == W && It->GetOwner() && It->Key() == Old[I].Value) { It->GetOwner()->Destroy(); break; }
	}
	FAshPlacement P;
	P.BaseId = Item.ToLower();
	P.Position = FVector(At.X, -At.Y, At.Z) / AshConvert::DefaultUnitScale;
	P.Cell = FAshCellBuilder::CellLabel(W, P.Position, false);
	P.Origin = TEXT("shot");
	P.RefNum = State->NextRefNum++;
	P.Yaw = Yaw;
	const FString Key = FString::Printf(TEXT("%s#%d#%s"), *P.Origin, P.RefNum, *P.BaseId);
	State->Moved.Add(Key, P);
	FAshCellBuilder::Spawn(W, Key, P);
}

void UAshCombatSubsystem::UpdateShots(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!W || (Sc && Sc->IsMenuMode())) return;
	for (int32 I = Shots.Num() - 1; I >= 0; --I)
	{
		FAshShot& B = Shots[I];
		if (!B.Actor || B.Actor->GetWorld() != W) { Shots.RemoveAt(I); continue; }
		B.Age += DeltaTime;
		B.Velocity.Z -= 300.f * DeltaTime;
		const FVector From = B.Actor->GetActorLocation(), To = From + B.Velocity * DeltaTime;
		FHitResult Hit;
		FCollisionQueryParams Q(TEXT("AshShot"), false, B.Shooter.Get());
		Q.AddIgnoredActor(B.Actor);
		if (const AAshPlayerCharacter* Pl = Cast<AAshPlayerCharacter>(ThePlayer(W)); Pl && Pl->HasWater() && From.Z > Pl->GetWaterLevel() && To.Z <= Pl->GetWaterLevel())
			if (UAshRippleSubsystem* Rp = W->GetSubsystem<UAshRippleSubsystem>()) { Rp->Add(FVector2D(To), 1.f); Rp->Splash(FVector(To.X, To.Y, Pl->GetWaterLevel()), 170.f); }
		const bool bHit = W->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(6.f), Q);
		if (!bHit && B.Age < 4.f) { B.Actor->SetActorLocationAndRotation(To, B.Velocity.Rotation()); continue; }
		const FAshShot Done = B;
		Shots.RemoveAt(I);
		Done.Actor->Destroy();
		AActor* Struck = bHit ? Hit.GetActor() : nullptr;
		UE_LOG(LogAshFight, Display, TEXT("The shot ends at %s: %s"), *(bHit ? Hit.ImpactPoint : To).ToCompactString(), Struck ? *Struck->GetActorNameOrLabel() : TEXT("nothing"));
		AActor* Shooter = Done.Shooter.Get();
		if (bHit && Struck && Struck != ThePlayer(W) && !Struck->FindComponentByClass<UAshCombatComponent>())
			LeaveShot(Done.Ammo.IsEmpty() ? Done.Launcher : Done.Ammo, Hit.ImpactPoint + Hit.ImpactNormal * 6.f, float(Done.Velocity.Rotation().Yaw));
		if (!Struck || !Shooter) continue;
		UAshCombatComponent* Victim = Struck->FindComponentByClass<UAshCombatComponent>();
		if (Struck != ThePlayer(W) && (!Victim || Victim->IsDead())) continue;
		const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
		const ash::esm::BaseObject* L = D ? D->findItem(TCHAR_TO_UTF8(*Done.Launcher)) : nullptr;
		// Half the arrows that strike someone can be taken back from them (I).
		if (Victim && FMath::FRand() < (Shooter == ThePlayer(W) && AshPerks::Has(GetGameInstance(), AshPerks::Marksman, 25) ? 0.75f : 0.5f))
			if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
				if (UAshReferenceComponent* R = RefOf(Struck))
					Inv->InventoryOf(R).add(TCHAR_TO_UTF8(*(Done.Ammo.IsEmpty() ? Done.Launcher : Done.Ammo).ToLower()), 1);
		DeliverHit(Shooter, Struck, Done.Damage, Done.FatigueDamage, false, L, D && !Done.Ammo.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*Done.Ammo)) : nullptr);
	}
}

void UAshCombatSubsystem::PlayerDies()
{
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && AshPerks::Has(GetGameInstance(), AshPerks::Restoration, 100) && Mg->OnceADay(TEXT("perk:death")))
	{
		PlayerStats().health = 0.25f * PlayerStats().maxHealth;
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("Death lets go of you, this once."));
		return;
	}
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
	ShowDeath();
}

void UAshCombatSubsystem::ShowDeath()
{
	const UAshSaveSubsystem* Saved = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
	TArray<FString> Ways = {TEXT("Try again")};
	if (Saved && !Saved->Latest().IsEmpty()) Ways.Add(TEXT("Load game"));
	// Back to the last checkpoint (a save, a load or an arrival); failing that, this place again at full health (I).
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->ShowWithCallback(TEXT("You have died."), Ways, [WeakThis = TWeakObjectPtr<UAshCombatSubsystem>(this)](int32 Way)
		{
			UAshCombatSubsystem* Self = WeakThis.Get();
			if (!Self) return;
			UAshSaveSubsystem* Sv = Self->GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
			if (UWorld* Now = Self->GetGameInstance()->GetWorld(); Way == 1 && Sv && Now)  // once this box has gone
			{
				Now->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Sv, [Sv]() { Sv->OpenLoadMenu(); }));
				return;
			}
			if (Sv && Sv->Respawn()) return;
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
	if (!R->IsAdded()) Deaths.FindOrAdd(R->BaseId.ToString().ToLower())++;  // a quest that counts kills must not count those of a plugin
	JustDied.Add(R->Key());
	if (const ash::esm::WorldDatabase* Records = FightDb(GetGameInstance()))
		if (const ash::esm::BaseObject* B = Records->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())); B && B->actor
			&& (B->actor->flags & (B->type == ash::esm::BaseType::Npc ? 0x02 : 0x80)))
			if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
				M->Show(UTF8_TO_TCHAR(Records->gameString("sKilledEssential", "Someone the main quest needs has died.").c_str()));
	if (By && By == ThePlayer(By->GetWorld())) AshWerewolf::Killed(GetGameInstance(), R);
	if (By && By == ThePlayer(By->GetWorld())) Murders.Add(R->Key());
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->PlayVaried(R, TEXT("Body Fall Medium"));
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

void UAshCombatSubsystem::SetBlocking(bool bOn)
{
	const bool bWas = bBlocking;
	bBlocking = bOn && MayAct() && bWeaponReady && !bWindingUp;
	if (bBlocking && !bWas && GetGameInstance()->GetWorld()) BlockSince = GetGameInstance()->GetWorld()->GetTimeSeconds();
}

void UAshCombatSubsystem::AttackPressed()
{
	if (!MayAct() || SwingTime >= 0.f || bBlocking) return;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && Mg->CastTime >= 0.f) return;  // the hands are busy
	// Attacking with the weapon away draws it; the next press swings (F still draws and sheathes).
	if (!bWeaponReady)
	{
		ToggleWeapon();
		return;
	}
	bWindingUp = true;
	WindUp = 0.f;
}

uint8 UAshCombatSubsystem::AttackFromMovement() const
{
	if (AshOptions::BestBlow()) return AshHandy::BestBlow(EquippedWeapon());
	UWorld* W = GetGameInstance()->GetWorld();
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
	{
		const FVector2D Stick = AshPad::DeadZone(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
		if (PC->IsInputKeyDown(AshOptions::Key(TEXT("Left"))) || PC->IsInputKeyDown(AshOptions::Key(TEXT("Right"))) || FMath::Abs(Stick.X) > 0.5) return uint8(ash::combat::AttackType::Slash);
		if (PC->IsInputKeyDown(AshOptions::Key(TEXT("Forward"))) || FMath::Abs(Stick.Y) > 0.5) return uint8(ash::combat::AttackType::Thrust);
	}
	return uint8(ash::combat::AttackType::Chop);
}

void UAshCombatSubsystem::AttackReleased()
{
	if (!bWindingUp) return;
	bWindingUp = false;
	if (!MayAct()) return;
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	const int32 Art = ash::combat::weaponSkill(Wp);
	const float Quick = Art == AshPerks::LongBlade || Art == AshPerks::Marksman ? (AshPerks::Has(GetGameInstance(), Art, 100) ? 1.33f : 1.f)
		: Art == AshPerks::ShortBlade || Art == AshPerks::HandToHand ? (AshPerks::Has(GetGameInstance(), Art, 25) ? 1.17f : 1.f) : 1.f;
	const float Speed = (Wp && Wp->weapon ? FMath::Max(0.3f, Wp->weapon->speed) : 1.5f) * Quick;
	// A full wind-up takes 0.6 s at weapon speed 1 (I); a tap still swings at a quarter.
	PendingSwing = FMath::Clamp(WindUp * Speed / 0.6f, 0.25f, 1.f);
	// The attack follows the movement, as in the original: forward thrust, sideways slash, otherwise chop.
	PendingType = AttackFromMovement();
	// A bow, crossbow or thrown weapon needs something to shoot.
	if (Wp && ash::combat::isRanged(Wp) && PlayerAmmo(*Wp).IsEmpty() && Wp->weapon->type != 11)
	{
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("You have nothing to shoot."));
		return;
	}
	ash::combat::Stats& S = PlayerStats();
	const AAshPlayerCharacter* Legs = Cast<AAshPlayerCharacter>(ThePlayer(GetGameInstance()->GetWorld()));
	const float Ease = Art == AshPerks::LongBlade && AshPerks::Has(GetGameInstance(), Art, 25) ? 0.75f
		: Art == AshPerks::Spear && AshPerks::Has(GetGameInstance(), Art, 75) && PendingType == uint8(ash::combat::AttackType::Thrust) && Legs && Legs->StepsBack() ? 0.5f : 1.f;
	S.fatigue = FMath::Max(0.f, S.fatigue - ash::combat::swingFatigueCost(S, Wp, PendingSwing) * Ease * (Wp && Wp->id.rfind("bound_", 0) == 0 && AshPerks::Has(GetGameInstance(), AshPerks::Conjuration, 75) ? 0.75f : 1.f));
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->Reveal(true);
	SwingTime = 0.f;
	bSwingLanded = false;
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>())
		V->PlayVaried(nullptr, AshWerewolf::Is(GetGameInstance()) ? TEXT("WolfSwing1") : PendingSwing > 0.7f ? TEXT("SwishL") : PendingSwing > 0.4f ? TEXT("SwishM") : TEXT("SwishS"));
}

void UAshCombatSubsystem::LandPlayerSwing()
{
	bSwingLanded = true;
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC) return;
	FVector Eye;
	FRotator Rot;
	AshView::Aim(PC, Eye, Rot);
	const FVector Fwd = Rot.Vector();
	const ash::esm::BaseObject* Wp = EquippedWeapon();
	if (Wp && ash::combat::isRanged(Wp))
	{
		UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		const FString Weapon = FightUtf8(Wp->id), Ammo = Wp->weapon->type == 11 ? FString() : PlayerAmmo(*Wp);
		const std::string Used = TCHAR_TO_UTF8(*(Ammo.IsEmpty() ? Weapon : Ammo).ToLower());
		if (!Inv || !Inv->PlayerInventory().remove(Used, 1)) return;
		Shoot(PC->GetPawn(), Eye + Fwd * 40.f - FVector(0, 0, 8.f), Fwd, PendingSwing, Weapon, Ammo);
		return;
	}
	const float Reach
 = 170.f * (Wp && Wp->weapon ? Wp->weapon->reach : AshWerewolf::Is(GetGameInstance()) ? 1.3f : 0.8f) * (AshPerks::Has(GetGameInstance(), AshPerks::Spear, 25) && ash::combat::weaponSkill(Wp) == AshPerks::Spear ? 1.15f : 1.f) + 40.f;  // + the target's body (I)
	// The actor in front: the closest point of its bounds within reach and within ~40 degrees of the view.
	UAshCombatComponent* Best = nullptr;
	UAshCombatComponent* Next = nullptr;  // for a slash that reaches two
	float BestScore = 0.f, NextScore = 0.f;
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
		if (!Best || Score > BestScore) { Next = Best; NextScore = BestScore; Best = C; BestScore = Score; }
		else if (!Next || Score > NextScore) { Next = C; NextScore = Score; }
	}
	if (!Best)
	{
		UE_LOG(LogAshFight, Display, TEXT("Swing (%.2f) hits nothing"), PendingSwing);
		AshHold::Strike(PC, Reach, PendingSwing);
		return;
	}
	ash::combat::Hit H = ash::combat::meleeHit(PlayerStats(), Wp, ash::combat::AttackType(PendingType), PendingSwing, 0, Best->GetStats().attributes[ash::character::Agility]);
	const bool bClaws = AshWerewolf::Is(GetGameInstance());
	if (AshWerewolf::Is(GetGameInstance())) { H.damage = AshWerewolf::ClawDamage(GetGameInstance()) * (0.5f + 0.5f * PendingSwing); H.fatigueDamage = 0.f; }
	UE_LOG(LogAshFight, Display, TEXT("Swing (%.2f, %s) hits %s: %.1f damage, %.1f fatigue"), PendingSwing,
		PendingType == 0 ? TEXT("chop") : PendingType == 1 ? TEXT("slash") : TEXT("thrust"), *Best->GetOwner()->GetActorNameOrLabel(), H.damage, H.fatigueDamage);
	const UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const float Sharp = Wp && Bag ? AshWear::Factor(GetGameInstance(), Bag->EquippedWeapon()) : 1.f;
	AshPad::Shake(0.25f + 0.25f * PendingSwing, 0.1f);
	DeliverHit(PC->GetPawn(), Best->GetOwner(), H.damage * Sharp, H.fatigueDamage, H.knockdown, Wp, nullptr, H.handToHand && !bClaws);
	// Only another who is in the fight: a slash does not make enemies of bystanders.
	if (Next && Wp && PendingType == uint8(ash::combat::AttackType::Slash) && ash::combat::weaponSkill(Wp) == AshPerks::LongBlade && AshPerks::Has(GetGameInstance(), AshPerks::LongBlade, 75)
		&& Next->IsFighting() && Next->GetTarget() == PC->GetPawn())
		DeliverHit(PC->GetPawn(), Next->GetOwner(), H.damage * Sharp, H.fatigueDamage, H.knockdown, Wp, nullptr, false);
}

void UAshCombatSubsystem::UpdateViewWeapon(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	AAshPlayerCharacter* P = W ? Cast<AAshPlayerCharacter>(ThePlayer(W)) : nullptr;
	if (!P) return;
	if (!ViewArms || ViewArms->GetOwner() != P)  // a new place, a new pawn
	{
		ViewArms = NewObject<UAshFirstPersonComponent>(P);
		ViewArms->RegisterComponent();
	}
	FAshArmsState S;
	S.bReady = bWeaponReady && !bPlayerDead && !bDown;
	S.Weapon = EquippedWeapon();
	if (S.Weapon && (S.Weapon->weapon->type == 9 || S.Weapon->weapon->type == 10))
		if (const FString Next = PlayerAmmo(*S.Weapon); !Next.IsEmpty()) S.Ammo = FightDb(GetGameInstance())->findItem(TCHAR_TO_UTF8(*Next));
	S.bBlocking = bBlocking;
	S.WindUp = bWindingUp ? FMath::Clamp(WindUp / 0.6f, 0.f, 1.f) : -1.f;
	S.Swing = SwingTime;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && Mg->CastTime >= 0.f && !bPlayerDead && !bDown)
	{
		S.Cast = Mg->CastTime / UAshMagicSubsystem::kCastEnd;
		S.CastWay = Mg->CastWay();
	}
	if (ToolTime >= 0.f)
	{
		constexpr float kToolFor = 0.95f;  // s
		if ((ToolTime += DeltaTime) > kToolFor || bPlayerDead || bDown || S.Cast >= 0.f || SwingTime >= 0.f || bWindingUp) ShowTool(nullptr);
		else { S.Tool = ToolInHand; S.Work = ToolTime / kToolFor; }
	}
	S.HitAt = kSwingHit;
	S.SwingEnd = kSwingEnd;
	// While winding up the attack is not chosen yet: show the one the movement keys would give.
	S.Attack = bWindingUp ? AttackFromMovement() : PendingType;
	if (const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>(); Inv && !Inv->LitLight().IsEmpty() && !bPlayerDead && !bDown) S.Torch = Inv->ItemRecord(Inv->LitLight());
	if (!OwnBody || OwnBody->GetOwner() != P)
	{
		OwnBody = NewObject<UAshBehindComponent>(P);
		OwnBody->RegisterComponent();
	}
	OwnBody->Update(S, P->SeenFromBehind(), bPlayerDead, bDown, DeltaTime);
	if (P->SeenFromBehind()) { S.bReady = false; S.Cast = -1.f; S.Torch = nullptr; S.Tool = nullptr; }  // no arms before the eye
	ViewArms->Update(S, DeltaTime);
}

// ---- Crime --------------------------------------------------------------------------------------------------

bool UAshCombatSubsystem::AnyoneFighting() const
{
	const UWorld* W = GetGameInstance()->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	if (!P) return false;
	for (TObjectIterator<UAshCombatComponent> It; It; ++It)
		if (It->GetWorld() == W && It->IsFighting() && It->GetTarget() == P) return true;
	return false;
}

bool UAshCombatSubsystem::EnemyNear() const
{
	const UWorld* W = GetGameInstance()->GetWorld();
	const APawn* P = ThePlayer(W);
	if (!P) return false;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		if (C->IsDead() || !C->GetOwner()) continue;
		const UAshReferenceComponent* R = RefOf(C->GetOwner());
		const float Dist = float(FVector::Dist(P->GetActorLocation(), C->GetOwner()->GetActorLocation()));
		if (AshRide::IsMine(R)) continue;  // a wild thing by its record, and no more
		if ((!R || !R->IsDisabled()) && Dist < C->SightRange && WouldAttackPlayer(C->GetStats(), Dist)) return true;
	}
	return false;
}

void UAshCombatSubsystem::Provoke(AActor* Who)
{
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	UAshCombatComponent* C = Who ? Who->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (C && PC && PC->GetPawn()) { C->StartCombat(PC->GetPawn()); C->Defends(); }
}

namespace
{
int32 FightSneakIndex()
{
	for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		if (FCStringAnsi::Stricmp(std::string(ash::character::skillName(I)).c_str(), "Sneak") == 0) return I;
	return -1;
}
}  // namespace

bool UAshCombatSubsystem::Notices(const AActor* Who) const
{
	UWorld* W = GetGameInstance()->GetWorld();
	const APawn* P = ThePlayer(W);
	// Unseen: invisibility hides outright; a chameleon is noticed from as much nearer as it blends in.
	float Blend = 0.f;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && Who && P)
	{
		if (Mg->Total(ash::magic::fx::Invisibility) > 0.f) return false;
		Blend = FMath::Clamp(Mg->Total(ash::magic::fx::Chameleon) / 100.f, 0.f, 1.f);
	}
	// A blinded one (MGEF 47) misses what is in front of them.
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && Who)
		if (Mg->Total(47, Who->FindComponentByClass<UAshReferenceComponent>()) >= 50.f) return false;
	if (Who && P && Blend > 0.f && FVector::Dist(Who->GetActorLocation(), P->GetActorLocation()) > FMath::Max(120.f, 1500.f * (1.f - Blend))) return false;
	if (!bSneaking || !Who || !P) return true;
	if (FVector::Dist(P->GetActorLocation(), Who->GetActorLocation()) > NoticeReach(Who)) return false;
	UAshCombatComponent* Watcher = const_cast<AActor*>(Who)->FindComponentByClass<UAshCombatComponent>();
	return !Watcher || Watcher->CanSee(P);  // not through a wall
}

float UAshCombatSubsystem::NoticeReach(const AActor* Who) const
{
	const APawn* P = ThePlayer(GetGameInstance()->GetWorld());
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Ch || !P || !Who) return 1e6f;
	const UAshMagicSubsystem* Magic = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const float Blend = Magic ? FMath::Clamp(Magic->Total(ash::magic::fx::Chameleon) / 100.f, 0.f, 1.f) : 0.f;
	const float Light = AshRules::IsNew(EAshRule::Stealth) ? ash::combat::noticeLight(Lit) : 1.f;
	const ash::character::Character& Pc = const_cast<UAshCharacterSubsystem*>(Ch)->Pc();
	const int32 Skill = FightSneakIndex();
	const FVector To = P->GetActorLocation() - Who->GetActorLocation();
	// Actors face their +y (the mesh), a quarter turn from the actor's yaw.
	const FVector Facing = FRotator(0.f, Who->GetActorRotation().Yaw - 90.f, 0.f).Vector();
	const bool bBehind = FVector::DotProduct(Facing, To.GetSafeNormal2D()) < 0.f;
	UAshCombatComponent* Watcher = const_cast<AActor*>(Who)->FindComponentByClass<UAshCombatComponent>();
	const int32 Theirs = Watcher && !Watcher->bCreature && Skill >= 0 ? Watcher->GetStats().skills[Skill] : 50;
	return ash::combat::noticeRange(Skill >= 0 ? Pc.skills[Skill] : 0, Pc.attributes[3], bBehind, P->GetVelocity().Size2D() > 20.f, Theirs) * (1.f - 0.7f * Blend) * Light;
}

static FAutoConsoleCommandWithWorldAndArgs GAshNoiseCmd(TEXT("Ash.Noise"), TEXT("Ash.Noise <cm>: a sound at the player that carries so far (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) { if (UAshCombatSubsystem* C = W ? UAshCombatSubsystem::Get(W->GetFirstPlayerController()) : nullptr; C && A.Num()) C->MakeNoise(FCString::Atof(*A[0])); }));

void UAshCombatSubsystem::MakeNoise(float Reach)
{
	const APawn* P = ThePlayer(GetGameInstance()->GetWorld());
	if (!P || Reach <= 0.f || bPlayerDead || !AshRules::IsNew(EAshRule::Stealth)) return;
	const int32 N = AshStealth::Noise(GetGameInstance()->GetWorld(), P->GetActorLocation(), Reach);
	// The ring goes with the eye, for whoever sneaks; and once for each that pricks up their ears, not at every step while they look about. Without the eye it
	// was a circle out of nowhere, again and again (the owner in Dren's villa, 1 January 2027).
	const int32 New = UAshCombatComponent::NewEars();
	HeardTimes += N;
	if (New > 0 && bSneaking) HeardFor = 1.5f;
}

bool UAshCombatSubsystem::CanPickPocket(const AActor* Victim, int32 Value, float Weight) const
{
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Ch) return false;
	// A hand in a pocket is noticed by whoever is facing the thief; from behind, only skill and the goods matter.
	const APawn* P = ThePlayer(GetGameInstance()->GetWorld());
	if (!P || !Victim) return false;
	const FVector Facing = FRotator(0.f, Victim->GetActorRotation().Yaw - 90.f, 0.f).Vector();
	const bool bNoticed = FVector::DotProduct(Facing, (P->GetActorLocation() - Victim->GetActorLocation()).GetSafeNormal2D()) >= 0.f;
	UE_LOG(LogAshFight, Display, TEXT("Pickpocket: %s, value %d, weight %.1f"), bNoticed ? TEXT("noticed") : TEXT("unnoticed"), Value, Weight);
	if (bNoticed) return false;
	const ash::character::Character& Pc = const_cast<UAshCharacterSubsystem*>(Ch)->Pc();
	const int32 Skill = FightSneakIndex();
	return ash::combat::canLift(Skill >= 0 ? Pc.skills[Skill] : 0, Pc.attributes[3], Value, Weight);
}

void UAshCombatSubsystem::PracticeSneak(int32 Use)
{
	const int32 Skill = FightSneakIndex();
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); Ch && Skill >= 0) Ch->Practice(Skill, Use);
}

void UAshCombatSubsystem::CommitCrime(uint8 Crime, AActor* Victim, int32 StolenValue, const FString& Whose)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	APawn* P = ThePlayer(W);
	if (!W || !D || !P) return;
	// Witnesses: living NPCs who can see the player, within the data's alarm radius, whose Alarm makes them report (the victim too).
	// Blows and a death make noise: near by they are heard through a wall, less so from one who sneaks (spec/rules.md 6). Who cannot be
	// seen at all is not known by the sound.
	bool bSeen = false;
	const bool bViolent = Crime == uint8(ash::combat::Crime::Assault) || Crime == uint8(ash::combat::Crime::Murder);
	const UAshMagicSubsystem* Hides = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const float Heard = !bViolent || (Hides && Hides->Total(ash::magic::fx::Invisibility) > 0.f) ? 0.f : bSneaking ? 400.f : 800.f;
	const float Far = D->gameFloat("fAlarmRadius", 2000.f) * AshConvert::DefaultUnitScale;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		if (C->IsDead() || C->bCreature) continue;
		if (const UAshReferenceComponent* R = RefOf(C->GetOwner()); R && R->IsDisabled()) continue;
		const float Dist = float(FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()));
		if (Dist > Far) continue;
		const bool bSees = C->GetOwner() == Victim || C->CanSee(P);
		const bool bWitness = bSees && (C->GetOwner() == Victim || Notices(C->GetOwner()));
		if (!bWitness && Dist > Heard) continue;
		if (bViolent && bWitness) AshAid::Witness(GetGameInstance(), *C, Victim, Crime == uint8(ash::combat::Crime::Murder));
		// Whose it is says so when they see it, however little they care for the affairs of others.
		const UAshReferenceComponent* Self = RefOf(C->GetOwner());
		const ash::esm::BaseObject* Is = bWitness && Self && !Whose.IsEmpty() ? D->findBase(TCHAR_TO_UTF8(*Self->BaseId.ToString())) : nullptr;
		const bool bTheirs = Is && (Self->BaseId.ToString().Equals(Whose, ESearchCase::IgnoreCase) || (Is->actor && FString(UTF8_TO_TCHAR(Is->actor->faction.c_str())).Equals(Whose, ESearchCase::IgnoreCase)));
		if (!bTheirs && !ash::combat::witnessReports(C->GetStats())) continue;
		if (!bSeen && !(Crime == uint8(ash::combat::Crime::Trespass) && AshChatter::Say(C->GetOwner(), "Intruder"))) AshChatter::Say(C->GetOwner(), bViolent ? "Alarm" : "Thief");
		bSeen = true;
		// Guards who witness an assault or murder fight; others may too (Fight, I).
		if ((Crime == uint8(ash::combat::Crime::Assault) || Crime == uint8(ash::combat::Crime::Murder)) && C->GetStats().ai.alarm >= 100 && C->GetOwner() != Victim && RefOf(C->GetOwner()) && IsGuard(*RefOf(C->GetOwner())))
			Arresting = C->GetOwner();
	}
	if (!bSeen) { UE_LOG(LogAshFight, Display, TEXT("Crime %d unseen"), Crime); return; }
	// Crimes against a member of a guild the player belongs to end the membership.
	if (const UAshReferenceComponent* Wronged = RefOf(Victim))
		if (const ash::esm::BaseObject* B = D->findBase(TCHAR_TO_UTF8(*Wronged->BaseId.ToString())); B && B->actor && !B->actor->faction.empty())
			if (UAshDialogueSubsystem* Talk = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); Talk && Talk->Factions.member(B->actor->faction) && !Talk->Factions.expelled(B->actor->faction))
			{
				// Blows or a hand in a pocket, once, are forgiven with a warning (B-015); murder is not, nor the second time.
				UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>();
				const FString Warned = TEXT("warned|") + FString(UTF8_TO_TCHAR(B->actor->faction.c_str())).ToLower();
				const bool bFirst = Kept && Crime != uint8(ash::combat::Crime::Murder) && !Kept->Flags.Contains(Warned);
				if (bFirst) Kept->Flags.Add(Warned);
				else Talk->Factions.expel(B->actor->faction);
				if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
					M->Show(bFirst ? TEXT("Your guild will hear of this. Do it again and you will be expelled.") : TEXT("Your guild will hear of this: you have been expelled."));
			}
	LetGoFor = FMath::Max(LetGoFor, 12.f);  // seen at it again: they do not wait long
	const int32 Add = ash::combat::bounty(*D, ash::combat::Crime(Crime), StolenValue);
	Bounty += Add;
	UE_LOG(LogAshFight, Display, TEXT("Crime %d seen: bounty +%d = %d"), Crime, Add, Bounty);
	if (UAshMessageSubsystem* M = Add > 0 ? GetGameInstance()->GetSubsystem<UAshMessageSubsystem>() : nullptr) M->Show(FString(UTF8_TO_TCHAR(D->gameString("sCrimeMessage", "Your crime has been reported!").c_str())));
}

namespace
{
using FSpot = std::array<float, 2>;

// Where a room's doors come out under the sky, through other rooms if need be.
std::vector<FSpot> SpotsOutside(const ash::esm::WorldDatabase& D, const std::string& Room)
{
	std::vector<FSpot> Out;
	std::vector<std::string> Seen{ash::esm::toLowerAscii(Room)}, Now = Seen;
	for (int32 Step = 0; Step < 5 && Out.empty() && !Now.empty(); ++Step)
	{
		std::vector<std::string> Next;
		for (const std::string& Name : Now)
			if (const ash::esm::MergedCell* Cell = D.findInterior(Name))
				for (const auto& P : Cell->refs)
				{
					if (!P.ref.door) continue;
					if (P.ref.door->cell.empty()) { Out.push_back({P.ref.door->pos[0], P.ref.door->pos[1]}); continue; }
					const std::string To = ash::esm::toLowerAscii(P.ref.door->cell);
					if (std::find(Seen.begin(), Seen.end(), To) == Seen.end()) { Seen.push_back(To); Next.push_back(To); }
				}
		Now = std::move(Next);
	}
	return Out;
}
}

void UAshCombatSubsystem::ImpoundStolen()
{
	UGameInstance* GI = GetGameInstance();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = FightDb(GI);
	const APawn* P = ThePlayer(GI->GetWorld());
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (!Inv || !D) return;
	const std::vector<ash::items::ItemStack> Taken = Inv->PlayerInventory().takeStolen();
	if (Taken.empty()) return;
	const FString Room = P ? FAshCellBuilder::InteriorName(P->GetWorld()) : FString();
	std::vector<FSpot> From;
	if (!Room.IsEmpty()) From = SpotsOutside(*D, TCHAR_TO_UTF8(*Room));
	else if (P) From.push_back({float(P->GetActorLocation().X / AshConvert::DefaultUnitScale), float(-P->GetActorLocation().Y / AshConvert::DefaultUnitScale)});
	FString Chest, Where;
	float Best = 0.f;
	for (const auto& [Name, Cell] : D->interiors())
		for (const auto& R : Cell.refs)
		{
			if (ash::esm::toLowerAscii(R.ref.baseId) != "stolen_goods") continue;
			float Near = 1e30f;  // nowhere to measure from: any will do
			for (const FSpot& A : SpotsOutside(*D, Cell.header.name))
				for (const FSpot& B : From) Near = FMath::Min(Near, FMath::Square(A[0] - B[0]) + FMath::Square(A[1] - B[1]));
			if (!Chest.IsEmpty() && Near >= Best) continue;
			Best = Near;
			Where = UTF8_TO_TCHAR(Cell.header.name.c_str());
			Chest = FString::Printf(TEXT("%s#%d#stolen_goods"), *Where, int32(R.ref.refNum));
		}
	if (Chest.IsEmpty()) return;
	ash::items::Inventory& Into = Inv->HolderByKey(Chest);
	int32 Count = 0;
	for (const ash::items::ItemStack& S : Taken) { Into.add(S.id, S.count, S.state); Count += S.count; }
	UE_LOG(LogAshFight, Display, TEXT("%d stolen things are kept as evidence in %s"), Count, *Where);
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(FString::Printf(TEXT("What you stole is kept as evidence: %s."), *Where));
}

void UAshCombatSubsystem::PayFine(bool bKeepStolen)
{
	// The gold itself: the guards' result scripts take it (Player->RemoveItem gold_001 ..., O), so not again here.
	UE_LOG(LogAshFight, Display, TEXT("Fine settled (bounty %d)%s"), Bounty, bKeepStolen ? TEXT(" (keeping stolen goods)") : TEXT(""));
	if (!bKeepStolen) ImpoundStolen();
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
	TArray<FString> Told = {FString::Printf(TEXT("You have served %d day%s in jail."), Days, Days == 1 ? TEXT("") : TEXT("s"))};
	if (UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this)) Told.Append(Ch->Rust(Days));
	Bounty = 0;
	Arresting.Reset();
	for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
		if (C->GetTarget() == ThePlayer(GetGameInstance()->GetWorld()) && !C->bCreature) C->StopCombat();
	RestorePlayer();
	// Stolen goods are forfeit, and the sentence ends at the gate of the nearest prison.
	ImpoundStolen();
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->GoToNearest("prisonmarker", TEXT("Prison"));
	// The guard stays behind. Next frame: this runs from their line, which is still being shown.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		if (UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); Dl && Dl->IsOpen()) Dl->End();
		return false;
	}));
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->Show(FString::Join(Told, TEXT("\n")));
}

void UAshCombatSubsystem::ReleaseArrest()
{
	AActor* G = Arresting.Get();
	Arresting.Reset();
	UAshCombatComponent* GC = G ? G->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (!G || (GC && (GC->IsDead() || GC->IsFighting()))) return;
	if (UAshWanderComponent* Wc = G->FindComponentByClass<UAshWanderComponent>(); Wc && Wc->PackageCode() == 3) Wc->AiTravel(ArrestFrom);
}

// Only guards arrest (the lines for it are theirs alone): others of a watchful mind call for one.
bool UAshCombatSubsystem::IsGuard(const UAshReferenceComponent& Who) const
{
	const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
	const ash::esm::BaseObject* B = D ? D->findBase(TCHAR_TO_UTF8(*Who.BaseId.ToString())) : nullptr;
	return B && B->actor && ash::esm::toLowerAscii(B->actor->cls).find("guard") != std::string::npos;
}

void UAshCombatSubsystem::ScanForArrest(float DeltaTime)
{
	if (Bounty <= 0 || bPlayerDead) { ReleaseArrest(); bArrestSpoken = bResisting = false; return; }
	UWorld* W = GetGameInstance()->GetWorld();
	APawn* P = ThePlayer(W);
	if (bResisting)
	{
		// As long as guards fight the player there is no talking. Fifteen seconds after the last of them has let go, or is dead, the
		// next guard asks again. (It held until the bounty was gone: whoever had resisted once could murder in front of guards, D138.)
		bool bStill = !P;
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (P && !C->IsDead() && C->IsFighting() && C->GetTarget() == P && RefOf(C->GetOwner()) && IsGuard(*RefOf(C->GetOwner()))) { bStill = true; break; }
		// The others do not look on: every guard who sees it, or is near enough to hear it, takes a hand (the owner, 1 January 2027: one stood
		// beside them and did nothing, and one far off came to arrest them all over again).
		if (bStill && P && (ArrestScan -= DeltaTime) <= 0.f)
		{
			ArrestScan = 0.5f;
			const ash::esm::WorldDatabase* D = FightDb(GetGameInstance());
			const float Far = (D ? D->gameFloat("fAlarmRadius", 2000.f) : 2000.f) * AshConvert::DefaultUnitScale;
			for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			{
				if (C->IsDead() || C->bCreature || C->IsFighting() || C->GetStats().ai.alarm < 100) continue;
				const UAshReferenceComponent* R = RefOf(C->GetOwner());
				if (!R || R->IsDisabled() || !IsGuard(*R)) continue;
				const double Off = FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation());
				if (Off > Far || (Off > 800.0 && !Notices(C->GetOwner()))) continue;
				C->StartCombat(P);
				UE_LOG(LogAshFight, Display, TEXT("%s joins the other guards (%.0f cm)"), *C->GetOwner()->GetActorNameOrLabel(), Off);
			}
		}
		LetGoFor = bStill ? 0.f : LetGoFor + DeltaTime;
		if (LetGoFor < 15.f) return;
		bResisting = false;
		LetGoFor = 0.f;
	}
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
		ReleaseArrest();
		ArrestScan = bResisting ? 0.5f : 10.f;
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
			const UAshReferenceComponent* R = RefOf(C->GetOwner());
			if (!R || R->IsDisabled() || !IsGuard(*R)) continue;
			const float D = float(FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()));
			// A price this high is a death warrant: no talk.
			if (Bounty >= 5000 && D < 2000.f && Notices(C->GetOwner())) { C->StartCombat(P); continue; }
			if (D < Nearest) { Nearest = D; Arresting = C->GetOwner(); }
		}
		if (Arresting.IsValid()) ArrestFrom = Arresting->GetActorLocation();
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

bool UAshCombatSubsystem::ShowsLevel() const { return Hud && Hud->bLevel; }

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
	// A menu stops the world, and the player with it: they got up from the ground behind it, and their breath came back (the owner, 1 January 2027).
	if (const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); Sc && Sc->IsMenuMode()) DeltaTime = 0.f;
	// Sneaking past someone who has not noticed is practice.
	if (bSneaking)
	{
		SneakTime += DeltaTime;
		if (SneakTime > 4.f)
		{
			SneakTime = 0.f;
			const APawn* P = ThePlayer(GetGameInstance()->GetWorld());
			for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
				if (P && !C->IsDead() && !C->IsFighting() && FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()) < 1000.f && !Notices(C->GetOwner()))
				{
					PracticeSneak(0);
					break;
				}
		}
	}
	JustHit = MoveTemp(JustHitNext);
	JustHitNext.Reset();
	AshWerewolf::Tick(GetGameInstance(), DeltaTime);
	AshChatter::Tick(GetGameInstance(), DeltaTime);
	AshAid::Tick(GetGameInstance(), DeltaTime);
	AshStreet::Tick(GetGameInstance(), DeltaTime);
	for (const FString& Key : SeenDeaths) JustDied.Remove(Key);
	for (const FString& Key : SeenMurders) Murders.Remove(Key);
	SeenDeaths.Reset();
	SeenMurders.Reset();
	ash::combat::Stats& S = PlayerStats();
	if (!bPlayerDead)
	{
		UGameInstance* Own = GetGameInstance();
		const bool bEasy = (AshPerks::Has(Own, AshPerks::Unarmored, 25) && AshPerks::Bare(Own)) || (AshPerks::Has(Own, AshPerks::LightArmor, 75) && AshPerks::FullSuit(Own, AshPerks::LightArmor));
		S.fatigue = FMath::Min(S.maxFatigue, S.fatigue + ash::combat::fatigueRegenPerSecond(S) * DeltaTime * (bEasy ? 1.25f : 1.f));
	}
	if ((ComfortTime += DeltaTime) >= 0.25f)
	{
		Comfort(ComfortTime);
		ComfortTime = 0.f;
	}
	SteadyFor = FMath::Max(0.f, SteadyFor - DeltaTime);
	StaggerFor = FMath::Max(0.f, StaggerFor - DeltaTime);
	if (bDown && ((DownTime += DeltaTime) >= 1.4f) && (!bOut || S.fatigue >= 0.1f * S.maxFatigue || bPlayerDead))
	{
		GetUp();
		SteadyFor = 3.f;  // time to turn round or run: nobody is kept on the ground for good
	}
	if (AshRules::IsNew(EAshRule::Stealth) && (LitIn -= DeltaTime) <= 0.f)
	{
		LitIn = 0.25f;
		if (const APawn* Me = ThePlayer(GetGameInstance()->GetWorld()))
		{
			Lit = AshStealth::LightAt(GetGameInstance()->GetWorld(), Me->GetActorLocation() + FVector(0, 0, 20), Me);
			if (AshPerks::Has(GetGameInstance(), AshPerks::Sneak, 75)) Lit = FMath::Max(0.f, Lit - 0.2f);
			WhoNearly.Reset();
			Betrayed = 0.f;
			if (bSneaking)
				for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
					if (const double Far = FVector::Dist(C->GetOwner()->GetActorLocation(), Me->GetActorLocation()); !C->IsDead() && Far < 2500.0 && C->CanSee(Me))
						if (const float Close = FMath::Min(1.f, NoticeReach(C->GetOwner()) / float(FMath::Max(Far, 1.0))); Close > Betrayed)
						{
							Betrayed = Close;
							const UAshInventorySubsystem* Names = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
							if (const UAshReferenceComponent* R = RefOf(C->GetOwner()); R && Names && AshPerks::Has(GetGameInstance(), AshPerks::Sneak, 25)) WhoNearly = Names->DisplayName(R->BaseId.ToString());
						}
		}
	}
	if (bWindingUp)
	{
		const float Was = WindUp;
		WindUp += DeltaTime;
		if (Was < 0.3f && WindUp >= 0.3f && AshRules::IsNew(EAshRule::Dodge) && !(EquippedWeapon() && ash::combat::isRanged(EquippedWeapon())))
			if (const APawn* Me = ThePlayer(GetGameInstance()->GetWorld()))
				for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
					if (C->IsFighting() && C->GetTarget() == Me && FVector::DistSquared(C->GetOwner()->GetActorLocation(), Me->GetActorLocation()) < FMath::Square(320.0)) C->Evade();
	}
	if (SwingTime >= 0.f)
	{
		SwingTime += DeltaTime;
		if (!bSwingLanded && SwingTime >= kSwingHit) LandPlayerSwing();
		if (SwingTime >= kSwingEnd) SwingTime = -1.f;
	}
	if (bPlayerDead || !bWeaponReady) bBlocking = false;
	UpdateShots(DeltaTime);
	UpdateViewWeapon(DeltaTime);
	ScanForArrest(DeltaTime);
	// Starting anywhere but the prison ship skips the opening: the game behaves as after it (CharGenState -1, as the
	// opening's last script leaves it), so guards no longer treat the player as a prisoner in character creation.
	if (!bCharGenChecked)
		if (UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); Sc && Sc->GlobalValues().count("chargenstate"))
		{
			bCharGenChecked = true;
			const UAshCharacterSubsystem* Chr = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
			if (Chr && !Chr->IsNewGame() && Sc->GlobalValues().at("chargenstate") == 0.0) Sc->StartAfterOpening();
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
		if (const UAshSaveSubsystem* Sa = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>()) Hud->SetVisibility(AshHandy::DisplayHidden() || Sa->IsTitleOpen() || Sa->WantsScenery() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		Hud->Magicka = S.maxMagicka > 0.f ? FMath::Clamp(S.magicka / S.maxMagicka, 0.f, 1.f) : 0.f;
		Hud->Fatigue = S.maxFatigue > 0.f ? FMath::Clamp(S.fatigue / S.maxFatigue, 0.f, 1.f) : 0.f;
		Hud->Flash = HitFlash;
		Hud->Bounty = Bounty;
		if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Hud->bLevel = Ch->CanLevelUp();
		// Frames counted over half a second of the real clock.
		const double Now = FPlatformTime::Seconds();
		++FpsFrames;
		if (Now - FpsSince >= 0.5)
		{
			Fps = float(FpsFrames / (Now - FpsSince));
			FpsSince = Now;
			FpsFrames = 0;
			Hud->Fps = AshOptions::ShowFps() ? FString::Printf(TEXT("%d FPS"), FMath::RoundToInt(Fps)) : FString();
		}
		// What the crosshair rests on shows its health while it is fighting or hurt.
		const UAshScriptSubsystem* Menus = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		Hud->bCrosshair = !bPlayerDead && !(Menus && Menus->IsMenuMode());
		UWorld* AimWorld = GetGameInstance()->GetWorld();
		if (APlayerController* PC = AimWorld ? AimWorld->GetFirstPlayerController() : nullptr)
		{
			FVector Eye;
			FRotator Look;
			AshView::Aim(PC, Eye, Look);
			FCollisionQueryParams Q(SCENE_QUERY_STAT(AshAim), false, PC->GetPawn());
			FHitResult Aim;
			if (AimWorld->LineTraceSingleByChannel(Aim, Eye, Eye + Look.Vector() * 1500.f, ECC_Pawn, Q) && Aim.GetActor())
				if (UAshCombatComponent* At = Aim.GetActor()->FindComponentByClass<UAshCombatComponent>();
					At && !At->IsDead() && (At->IsFighting() || At->Health() < At->MaxHealth()))
				{
					LastEnemy = At;
					EnemyBarTime = FMath::Max(EnemyBarTime, 0.3f);
				}
		}
		HeardFor = FMath::Max(0.f, HeardFor - DeltaTime);
		Hud->Ring = HeardFor > 0.f && bSneaking && AshRules::IsNew(EAshRule::Stealth) ? HeardFor / 1.5f : 0.f;
		// Refreshed a few times a second: the lists take a little work.
		if ((HudTextIn -= DeltaTime) <= 0.f)
		{
			HudTextIn = 0.25f;
			const UAshInventorySubsystem* Carried = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			const ash::esm::WorldDatabase* Db = FightDb(GetGameInstance());
			TArray<FString> Lines;
			if (Carried && !Carried->EquippedWeapon().IsEmpty())
			{
				const FString Id = Carried->EquippedWeapon();
				const float C = AshWear::Condition(GetGameInstance(), Id);
				Lines.Add(C < 1.f ? FString::Printf(TEXT("%s  %d%%"), *Carried->DisplayName(Id), FMath::RoundToInt(C * 100.f)) : Carried->DisplayName(Id));
				if (const FString Left = ShotsLeft(); !Left.IsEmpty()) Lines.Add(Left);
			}
			if (Mg && Db && !Mg->GetSelected().IsEmpty())
			{
				FString Ready = Mg->GetSelected();
				const ash::esm::SpellData* Sp = Ready.RemoveFromStart(TEXT("item:")) ? nullptr : Db->findSpell(TCHAR_TO_UTF8(*Ready));
				Lines.Add(Sp ? FightUtf8(Sp->name) : Carried ? Carried->DisplayName(Ready) : Ready);
			}
			Hud->Ready = FString::Join(Lines, TEXT("\n"));
			Hud->Effects = Mg ? FString::Join(Mg->Describe(), TEXT("\n")) : FString();
			bool bSeen = false;
			if (bSneaking)
				for (UAshCombatComponent* C : UAshCombatComponent::All(GetGameInstance()->GetWorld()))
					if (const AActor* Who = C->GetOwner(); !C->IsDead() && ThePlayer(Who->GetWorld()) &&
						FVector::Dist(Who->GetActorLocation(), ThePlayer(Who->GetWorld())->GetActorLocation()) < 2000.f && Notices(Who)) { bSeen = true; break; }
			const bool bLight = AshRules::IsNew(EAshRule::Stealth);
			const TCHAR* How = Lit < 0.25f ? TEXT(", in the dark") : Lit < 0.55f ? TEXT(", in half light") : TEXT(", in full light");
			Hud->Stealth = !bSneaking ? FString() : FString(bSeen ? TEXT("Seen") : TEXT("Hidden")) + (bLight ? How : TEXT("")) + (bLight && !WhoNearly.IsEmpty() ? TEXT(": ") + WhoNearly : FString());
			Hud->Eye = bSneaking && bLight ? (bSeen ? 1.f : FMath::Min(Betrayed, 0.92f)) : -1.f;
		}
		const AAshPlayerCharacter* Swimmer = Cast<AAshPlayerCharacter>(ThePlayer(GetGameInstance()->GetWorld()));
		Hud->Breath = Swimmer ? Swimmer->BreathShare() : -1.f;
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

void UAshCombatSubsystem::Comfort(float Seconds)
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (bPlayerDead || !Sc || Sc->IsMenuMode()) return;
	// Health comes back by itself, ten minutes from nothing to full, but not in a fight (I).
	ash::combat::Stats& S = PlayerStats();
	if (S.health > 0.f && S.health < S.maxHealth && AshOptions::SlowHealing() && !AnyoneFighting())
		S.health = FMath::Min(S.maxHealth, S.health + S.maxHealth * Seconds / 600.f);
	// The basic healing and fire spells the data starts some characters with, once there is a magic menu to find them in.
	if (AshOptions::StarterSpells())
	{
		UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
		const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
		const ash::esm::WorldDatabase* D = Sc->World();
		if (Mg && Ch && D && Ch->Controls.bMagicMenu)
			for (const TCHAR* Id : {TEXT("hearth heal"), TEXT("fire bite")})
				if (!Mg->Knows(Id) && D->findSpell(TCHAR_TO_UTF8(Id))) Mg->Learn(Id);
	}
}

FString UAshCombatSubsystem::HudFps() const { return Hud.IsValid() ? Hud->Fps : FString(); }

TArray<FVector> UAshCombatSubsystem::Enemies(float Range) const
{
	TArray<FVector> Out;
	const UWorld* W = GetGameInstance()->GetWorld();
	const APawn* P = ThePlayer(W);
	if (!P) return Out;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		if (C->IsDead() || !C->GetOwner()) continue;
		const UAshReferenceComponent* R = RefOf(C->GetOwner());
		const float Dist = float(FVector::Dist(P->GetActorLocation(), C->GetOwner()->GetActorLocation()));
		if (Dist > Range || (R && R->IsDisabled()) || AshRide::IsMine(R)) continue;
		// One further off counts if it would attack once it noticed.
		if ((C->IsFighting() && C->GetTarget() == P) || WouldAttackPlayer(C->GetStats(), FMath::Min(Dist, C->SightRange))) Out.Add(C->GetOwner()->GetActorLocation());
	}
	return Out;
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

static FAutoConsoleCommandWithWorldAndArgs GAshAttackCmd(TEXT("Ash.Attack"), TEXT("Ash.Attack [hold seconds]: draw the weapon if it is away, wind up for so long (0.6) and swing"),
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

static FAutoConsoleCommandWithWorldAndArgs GAshHurtCmd(TEXT("Ash.Hurt"), TEXT("Ash.Hurt <id|player> <amount> [by <id>]: a blow of this strength at the first living one with this id; armour counts, and the blow is the player's"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W);
		if (!C || Args.Num() < 2) return;
		FString Line = FString::Join(Args, TEXT(" ")), By;
		if (FString Left; Line.Split(TEXT(" by "), &Left, &By)) Line = Left;
		FString Id, Much;
		if (!Line.Split(TEXT(" "), &Id, &Much, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) return;
		const float Amount = FCString::Atof(*Much);
		AActor* From = ThePlayer(W);
		for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* R = By.IsEmpty() ? nullptr : RefOf(A->GetOwner()); R && R->BaseId.ToString().Equals(By, ESearchCase::IgnoreCase) && !A->IsDead()) From = A->GetOwner();
		if (Id.Equals(TEXT("player"), ESearchCase::IgnoreCase)) { C->DeliverHit(nullptr, ThePlayer(W), Amount, 0.f, false, nullptr); return; }
		// The nearest: outdoors others of the kind live about.
		AActor* Near = nullptr;
		const FVector Here = ThePlayer(W) ? ThePlayer(W)->GetActorLocation() : FVector::ZeroVector;
		for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* R = RefOf(A->GetOwner()); R && R->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase) && !A->IsDead())
				if (!Near || FVector::Dist(A->GetOwner()->GetActorLocation(), Here) < FVector::Dist(Near->GetActorLocation(), Here)) Near = A->GetOwner();
		if (Near) C->DeliverHit(From, Near, Amount, 0.f, false, nullptr);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshTireCmd(TEXT("Ash.Tire"), TEXT("Ash.Tire <n>: the player's fatigue is this now (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W)) C->PlayerStats().fatigue = A.Num() ? FCString::Atof(*A[0]) : 0.f;
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshSlayCmd(TEXT("Ash.Slay"), TEXT("Ash.Slay <id>: every living one of these here dies, whatever they are proof against; name* for all whose id begins so (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		const FString Id = FString::Join(Args, TEXT(" "));
		for (UAshCombatComponent* A : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* R = RefOf(A->GetOwner()); R && !A->IsDead() && (Id.EndsWith(TEXT("*")) ? R->BaseId.ToString().StartsWith(Id.LeftChop(1), ESearchCase::IgnoreCase) : R->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase))) A->Kill();
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshBountyCmd(TEXT("Ash.Bounty"), TEXT("Set the player's bounty: Ash.Bounty <gold>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W); C && Args.Num()) C->Bounty = FCString::Atoi(*Args[0]);
	}));

// Ash.Block <0|1>; Ash.Arm <actor id> <item id> <count> (the actor gets it and fights the player).
static FAutoConsoleCommandWithWorldAndArgs GAshBlockCmd(TEXT("Ash.Block"), TEXT("Ash.Block <0|1>: raise or lower the guard"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W)) C->SetBlocking(!A.Num() || FCString::Atoi(*A[0]) != 0);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshArmCmd(TEXT("Ash.Arm"), TEXT("Ash.Arm <actor id, _ for spaces> <item id, + for spaces> <count>: give this one a thing and have them attack the player (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		UAshInventorySubsystem* Inv = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshInventorySubsystem>() : nullptr;
		if (!PC || !Inv || A.Num() < 3) return;
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (UAshReferenceComponent* R = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); R && R->BaseId.ToString().Equals(A[0].Replace(TEXT("_"), TEXT(" ")), ESearchCase::IgnoreCase))
			{
				const FString Item = A[1].Replace(TEXT("+"), TEXT(" ")).ToLower();
				Inv->InventoryOf(R).add(TCHAR_TO_UTF8(*Item), FCString::Atoi(*A[2]));
				C->StartCombat(PC->GetPawn());
				return;
			}
	}));

const std::vector<std::string>& AshSpellsOf(const ash::esm::WorldDatabase& Db, const ash::esm::BaseObject& Who)
{
	static const ash::esm::WorldDatabase* Of = nullptr;
	static TMap<const ash::esm::BaseObject*, TUniquePtr<std::vector<std::string>>> Known;
	if (Of != &Db) { Known.Reset(); Of = &Db; }
	TUniquePtr<std::vector<std::string>>& Mine = Known.FindOrAdd(&Who);
	if (!Mine) Mine = MakeUnique<std::vector<std::string>>(ash::combat::spellsOf(Db, Who));
	return *Mine;
}
