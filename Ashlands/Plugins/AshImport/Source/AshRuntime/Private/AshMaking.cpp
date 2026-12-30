// Spellmaking and enchanting (UAshServicesSubsystem): effects taken from the spells the player knows, each set to a
// strength, length and reach, then made into a spell or bound into an item with a trapped soul.
#include "AshServices.h"

#include "AshCharacter.h"
#include "AshInventory.h"
#include "AshListWindow.h"
#include "AshMagic.h"
#include "AshScripts.h"
#include "AshTone.h"
#include "AshCount.h"
#include "AshChance.h"
#include "AshPerks.h"
#include "AshCombat.h"
#include "ash/combat/Combat.h"
#include "ash/items/Craft.h"
#include "AshWrite.h"
#include "Engine/GameInstance.h"

#include "ash/magic/Magic.h"
#include "ash/magic/Making.h"

#include <iterator>

DEFINE_LOG_CATEGORY_STATIC(LogAshMaking, Log, All);

namespace
{
constexpr int32 kMostStrength = 100, kMostSeconds = 1440, kMostArea = 50;  // as the original's own sliders go
constexpr int32 kMostEffects = 4;
constexpr int32 kEnchantSkill = 9;
const TCHAR* const kReach[] = {TEXT("on self"), TEXT("on touch"), TEXT("at a distance")};

FString MakingText(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string MakingUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

FString MakingName(const ash::esm::WorldDatabase& D, const std::string& Id)
{
	const ash::esm::BaseObject* B = D.findBase(Id);
	return B && !B->name.empty() ? MakingText(B->name) : MakingText(Id);
}

FString EffectLabel(int32 Effect, int32 Skill, int32 Attribute)
{
	FString Out = MakingText(ash::magic::effectName(Effect));
	if (Skill >= 0) Out += FString::Printf(TEXT(" (%s)"), UTF8_TO_TCHAR(ash::character::skillName(Skill)));
	if (Attribute >= 0) Out += FString::Printf(TEXT(" (%s)"), UTF8_TO_TCHAR(ash::character::attributeName(Attribute)));
	return Out;
}

int32 SoulOf(const ash::esm::WorldDatabase& D, const std::string& Creature)
{
	const ash::esm::BaseObject* B = D.findBase(Creature);
	return B && B->actor && B->actor->creature ? B->actor->creature->soul : 0;
}

// The filled gems carried, one entry per creature.
TArray<FString> Souls(UAshInventorySubsystem& Inv)
{
	TArray<FString> Out;
	for (const ash::items::ItemStack& S : Inv.PlayerInventory().stacks())
		if (!S.state.soul.empty()) Out.AddUnique(MakingText(S.state.soul));
	return Out;
}
}  // namespace

std::vector<ash::esm::MagicEffect> UAshServicesSubsystem::DraftEffects(bool bEnchanting) const
{
	std::vector<ash::esm::MagicEffect> Out;
	for (const FDraft& F : Draft)
	{
		ash::esm::MagicEffect E;
		E.effect = int16_t(F.Effect);
		E.skill = int8_t(F.Skill);
		E.attribute = int8_t(F.Attribute);
		// A weapon's enchantment goes where the blow does; a constant one works on the wearer.
		E.range = bEnchanting && DraftType == 1 ? ash::magic::kRangeTouch : bEnchanting && DraftType == 3 ? ash::magic::kRangeSelf : F.Range;
		E.magnitudeMin = F.Least;
		E.magnitudeMax = FMath::Max(F.Least, F.Most);
		E.area = E.range == ash::magic::kRangeSelf ? 0 : F.Area;
		E.duration = bEnchanting && DraftType == 3 ? 0 : F.Seconds;
		Out.push_back(E);
	}
	return Out;
}

void UAshServicesSubsystem::DraftRows(TArray<FAshRow>& Rows)
{
	const ash::esm::WorldDatabase& D = *Db();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	if (!Mg) return;
	TSet<FString> Listed;
	for (const FString& Id : Mg->KnownSpells())
	{
		const ash::esm::SpellData* Spell = D.findSpell(MakingUtf8(Id));
		if (!Spell || Spell->type != ash::magic::kSpell) continue;
		for (const ash::esm::MagicEffect& E : Spell->effects)
		{
			const FString Key = FString::Printf(TEXT("%d/%d/%d"), E.effect, E.skill, E.attribute);
			if (E.effect < 0 || Listed.Contains(Key)) continue;
			Listed.Add(Key);
			const int32 Effect = E.effect, Skill = E.skill, Attribute = E.attribute;
			const int32 At = Draft.IndexOfByPredicate([&](const FDraft& F) { return F.Effect == Effect && F.Skill == Skill && F.Attribute == Attribute; });
			Rows.Add({(At != INDEX_NONE ? TEXT("> ") : TEXT("")) + EffectLabel(Effect, Skill, Attribute), 0, At != INDEX_NONE || Draft.Num() < kMostEffects,
				[this, At, Effect, Skill, Attribute]()
				{
					Message.Reset();
					if (At != INDEX_NONE) Draft.RemoveAt(At);
					else Draft.Add({Effect, Skill, Attribute});
					Refresh();
				}});
		}
	}
}

void UAshServicesSubsystem::ShowMaking()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const bool bEnchanting = Current != TEXT("spellmaking");
	const bool bForPay = Current != TEXT("enchant");  // one's own gem and skill cost nothing
	TArray<FAshRow> Rows;
	DraftRows(Rows);

	int32 Soul = 0;
	const ash::esm::BaseObject* Item = nullptr;
	TArray<FString> Gems, Items;
	if (bEnchanting)
	{
		Gems = Souls(*Inv);
		if (!Gems.Contains(DraftGem)) DraftGem = Gems.Num() ? Gems[0] : FString();
		for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
			if (const ash::esm::BaseObject* B = D.findItem(S.id); B && B->item && B->item->enchantment.empty() && ash::magic::enchantCapacity(*B->item) > 0 && (B->type != ash::esm::BaseType::Book || (B->book && B->book->scroll)))  // and blank paper
				Items.AddUnique(MakingText(S.id));
		if (!Items.Contains(DraftItem)) DraftItem = Items.Num() ? Items[0] : FString();
		Soul = DraftGem.IsEmpty() ? 0 : SoulOf(D, MakingUtf8(DraftGem));
		Item = DraftItem.IsEmpty() ? nullptr : D.findItem(MakingUtf8(DraftItem));

		const bool bWeapon = Item && Item->type == ash::esm::BaseType::Weapon;
		TArray<int32> Types;
		if (Item && Item->type == ash::esm::BaseType::Book) Types.Add(0);  // a scroll: read once
		else
		{
			if (bWeapon) Types.Add(1);
			Types.Add(2);
		}
		if (!bWeapon && Types[0] != 0 && Soul >= ash::magic::kConstantSoul) Types.Add(3);
		if (!Types.Contains(DraftType)) DraftType = Types[0];

		Rows.Add({FString::Printf(TEXT("Soul: %s (%d)"), Gems.Num() ? *MakingName(D, MakingUtf8(DraftGem)) : TEXT("no filled soul gem"), Soul), 1, Gems.Num() > 1,
			[this, Gems]() { DraftGem = Gems[(Gems.Find(DraftGem) + 1) % Gems.Num()]; Refresh(); }});
		Rows.Add({FString::Printf(TEXT("Item: %s (holds %d)"), Item ? *MakingName(D, MakingUtf8(DraftItem)) : TEXT("nothing that can be enchanted"),
			Item ? ash::magic::enchantCapacity(*Item->item) : 0), 1, Items.Num() > 1,
			[this, Items]() { DraftItem = Items[(Items.Find(DraftItem) + 1) % Items.Num()]; Refresh(); }});
		Rows.Add({FString::Printf(TEXT("Works: %s"), DraftType == 0 ? TEXT("once, when read") : DraftType == 1 ? TEXT("when it strikes") : DraftType == 3 ? TEXT("always, while worn") : TEXT("when used")), 1, Types.Num() > 1,
			[this, Types]() { DraftType = Types[(Types.Find(DraftType) + 1) % Types.Num()]; Refresh(); }});
	}

	// With one's own gem: put charge back into something spent.
	if (bEnchanting && !bForPay && !DraftGem.IsEmpty())
		if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
			for (const FString& Spent : Mg->SpentItems())
				if (Inv->PlayerInventory().count(MakingUtf8(Spent)) > 0)
					Rows.Add({FString::Printf(TEXT("Recharge %s"), *MakingName(D, MakingUtf8(Spent))), 1, true,
						[this, Spent, Soul]()
						{
							UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
							UAshMagicSubsystem* M = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
							UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
							if (!I || !M || !Cb || !UseGem(*I)) return;
							const ash::combat::Stats& S = Cb->PlayerStats();
							const bool bDone = AshChance::Comes(ash::items::rechargeChance(S.skills[kEnchantSkill], S.attributes[ash::character::Intelligence], S.attributes[ash::character::Luck]));
							if (bDone)
							{
								M->Recharge(Spent, float(Soul) * (AshPerks::Has(GetGameInstance(), AshPerks::Enchant, 75) ? 1.25f : 1.f));
								if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kEnchantSkill, 0);
							}
							AshTone::Play(GetGameInstance(), bDone ? TEXT("enchant success") : TEXT("enchant fail"));
							const FString Name = MakingName(*Db(), MakingUtf8(Spent));
							Message = bDone ? FString::Printf(TEXT("%s is charged."), *Name) : FString::Printf(TEXT("The soul escapes you, and %s stays as it was."), *Name);
							UE_LOG(LogAshMaking, Display, TEXT("%s"), *Message);
							Refresh();
						}});

	// Each chosen effect's settings.
	for (int32 I = 0; I < Draft.Num(); ++I)
	{
		const FDraft& F = Draft[I];
		const FString Name = EffectLabel(F.Effect, F.Skill, F.Attribute);
		const auto Number = [this, I](const TCHAR* What, int32 Most, int32 FDraft::* Of, int32 Lowest)
		{
			AshCount::FQuestion Q;
			Q.Title = What;
			Q.Max = Most;
			Q.Start = FMath::Max(1, Draft[I].*Of);
			Q.Third = Lowest == 0 ? TEXT("None") : TEXT("Most");
			Q.Number = [](int32 N) { return FString::FromInt(N); };
			if (Lowest == 0) Q.OnThird = [this, I, Of]() { if (Draft.IsValidIndex(I)) { Draft[I].*Of = 0; Refresh(); } };
			Q.Done = [this, I, Of](int32 N) { if (Draft.IsValidIndex(I)) { Draft[I].*Of = N; if (Of == &FDraft::Least) Draft[I].Most = FMath::Max(Draft[I].Most, N); if (Of == &FDraft::Most) Draft[I].Least = FMath::Min(Draft[I].Least, N); Refresh(); } };
			AshCount::Ask(GetGameInstance(), MoveTemp(Q));
		};
		Rows.Add({FString::Printf(TEXT("%s: at least %d"), *Name, F.Least), 1, true, [Number]() { Number(TEXT("Least strength"), kMostStrength, &FDraft::Least, 1); }});
		Rows.Add({FString::Printf(TEXT("    at most %d"), F.Most), 1, true, [Number]() { Number(TEXT("Greatest strength"), kMostStrength, &FDraft::Most, 1); }});
		if (!bEnchanting || DraftType != 3)
			Rows.Add({FString::Printf(TEXT("    for %d s"), F.Seconds), 1, true, [Number]() { Number(TEXT("Seconds"), kMostSeconds, &FDraft::Seconds, 1); }});
		if (!bEnchanting || DraftType == 2 || DraftType == 0)
			Rows.Add({FString::Printf(TEXT("    %s"), kReach[F.Range]), 1, true, [this, I]() { Draft[I].Range = (Draft[I].Range + 1) % 3; Refresh(); }});
		if (F.Range != ash::magic::kRangeSelf && !(bEnchanting && DraftType == 3))
			Rows.Add({F.Area ? FString::Printf(TEXT("    %d feet around"), F.Area) : FString(TEXT("    nobody around")), 1, true, [Number]() { Number(TEXT("Feet around"), kMostArea, &FDraft::Area, 0); }});
	}

	if (Draft.Num())
		Rows.Add({DraftName.IsEmpty() ? FString(TEXT("Give it a name")) : FString::Printf(TEXT("Name: %s"), *DraftName), 1, true, [this]()
		{
			AshWrite::FQuestion Q;
			Q.Title = TEXT("What shall it be called?");
			Q.Text = DraftName;
			Q.Max = 31;
			Q.Yes = TEXT("OK");
			Q.Done = [this](const FString& Words) { DraftName = Words; Refresh(); };
			AshWrite::Ask(GetGameInstance(), MoveTemp(Q));
		}});
	FString Status;
	const std::vector<ash::esm::MagicEffect> Effects = DraftEffects(bEnchanting);
	if (!bEnchanting)
	{
		ash::esm::SpellData Spell;
		Spell.effects = Effects;
		const int32 Cost = Effects.empty() ? 0 : ash::magic::baseCost(D, Spell);
		const int32 Fee = Effects.empty() ? 0 : Price(Cost * 7, true);
		Status = Effects.empty() ? FString(TEXT("Choose effects from the spells you know.")) : FString::Printf(TEXT("Magicka %d. The work costs %d gold; you have %d."), Cost, Fee, PlayerGold());
		Rows.Add({TEXT("Make the spell"), 1, !Effects.empty() && PlayerGold() >= Fee, [this]() { MakeSpell(); }});
	}
	else
	{
		ash::esm::EnchantmentData En;
		En.type = DraftType;
		En.effects = Effects;
		const int32 Cost = Effects.empty() ? 0 : ash::magic::enchantCost(D, En);
		const int32 Room = Item ? ash::magic::enchantCapacity(*Item->item) : 0;
		const int32 Fee = bForPay && !Effects.empty() ? Price(Cost * 20, true) : 0;
		Status = Effects.empty() ? FString(TEXT("Choose effects from the spells you know, a soul and an item.")) : FString::Printf(TEXT("Takes %d of %d points."), Cost, Room);
		if (bForPay && !Effects.empty()) Status += FString::Printf(TEXT(" The work costs %d gold; you have %d."), Fee, PlayerGold());
		const bool bCan = !Effects.empty() && Item && Soul > 0 && Cost <= Room && (!bForPay || PlayerGold() >= Fee);
		Rows.Add({TEXT("Enchant it"), 1, bCan, [this]() { Enchant(); }});
	}
	Show(bEnchanting ? TEXT("Enchanting") : TEXT("Spellmaking"), Status, {TEXT("Effects you know"), bEnchanting ? TEXT("The enchantment") : TEXT("The spell")}, MoveTemp(Rows));
}

void UAshServicesSubsystem::MakeSpell()
{
	UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const std::vector<ash::esm::MagicEffect> Effects = DraftEffects(false);
	if (!Mg || Effects.empty()) return;
	ash::esm::SpellData Spell;
	Spell.effects = Effects;
	const int32 Fee = Price(ash::magic::baseCost(*Db(), Spell) * 7, true);
	if (PlayerGold() < Fee) return;
	Pay(Fee);
	SetMerchantGold(MerchantGold() + Fee);
	const FString Id = MakingText(ash::magic::spellId(Effects, MakingUtf8(DraftName)));
	Mg->Learn(Id);
	Mg->Select(Id);
	AshTone::Play(GetGameInstance(), TEXT("spellmake success"));
	Message = FString::Printf(TEXT("You learn your new spell: %s."), DraftName.IsEmpty() ? *EffectLabel(Effects[0].effect, Effects[0].skill, Effects[0].attribute) : *DraftName);
	UE_LOG(LogAshMaking, Display, TEXT("%s (%s)"), *Message, *Id);
	Draft.Reset();
	DraftName.Reset();
	Refresh();
}

void UAshServicesSubsystem::Enchant()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Inv || !Ch || Draft.IsEmpty() || DraftGem.IsEmpty() || DraftItem.IsEmpty()) return;
	const ash::esm::WorldDatabase& D = *Db();
	ash::esm::EnchantmentData En;
	En.type = DraftType;
	En.effects = DraftEffects(true);
	En.cost = ash::magic::enchantCost(D, En);
	En.charge = SoulOf(D, MakingUtf8(DraftGem));
	const ash::esm::BaseObject* Item = D.findItem(MakingUtf8(DraftItem));
	if (!Item || En.charge <= 0 || En.cost > ash::magic::enchantCapacity(*Item->item)) return;
	if (Current != TEXT("enchant"))
	{
		const int32 Fee = Price(En.cost * 20, true);
		if (PlayerGold() < Fee) return;
		Pay(Fee);
		SetMerchantGold(MerchantGold() + Fee);
	}
	if (!UseGem(*Inv)) return;
	const std::string Made = ash::magic::enchantedId(MakingUtf8(DraftItem), En, MakingUtf8(DraftName));
	const bool bWasWorn = Inv->IsEquipped(DraftItem) && Inv->PlayerInventory().count(MakingUtf8(DraftItem)) == 1;
	if (bWasWorn) Inv->Unequip(DraftItem);
	Inv->PlayerInventory().remove(MakingUtf8(DraftItem), 1);
	Inv->PlayerInventory().add(Made, 1);
	if (bWasWorn) Inv->Equip(MakingText(Made));
	Message = FString::Printf(TEXT("You have made: %s."), *MakingName(D, Made));
	UE_LOG(LogAshMaking, Display, TEXT("%s (%s)"), *Message, *MakingText(Made));
	AshTone::Play(GetGameInstance(), TEXT("enchant success"));
	Ch->Practice(kEnchantSkill, 2);
	Draft.Reset();
	DraftName.Reset();
	Refresh();
}

// The soul of the chosen gem is spent, and the gem with it.
bool UAshServicesSubsystem::UseGem(UAshInventorySubsystem& Inv)
{
	const std::string Soul = MakingUtf8(DraftGem);
	std::string Gem;
	for (const ash::items::ItemStack& S : Inv.PlayerInventory().stacks())
		if (S.state.soul == Soul) { Gem = S.id; break; }
	if (!Inv.PlayerInventory().removeSoul(Soul)) return false;
	if (AshPerks::Has(GetGameInstance(), AshPerks::Enchant, 100) && ash::items::kindOf(Gem) != "misc_soulgem_azura" && FMath::RandBool()) Inv.PlayerInventory().add(std::string(ash::items::kindOf(Gem)), 1);
	// Its script hears of it. Azura's Star comes back: the data has a script for that, but does not name it on the thing itself.
	UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const bool bTold = Sc && Sc->TellCarried(MakingText(Gem), "onpcsoulgemuse", true);
	if (!bTold && ash::items::kindOf(Gem) == "misc_soulgem_azura") Inv.PlayerInventory().add("misc_soulgem_azura", 1);
	return true;
}
