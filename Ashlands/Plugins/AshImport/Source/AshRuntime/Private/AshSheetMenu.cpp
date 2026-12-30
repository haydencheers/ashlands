// What the character sheet shows (AshPages.h is the window). The words on attributes and skills are the game data's own.
#include "AshCharacter.h"
#include "AshPerks.h"
#include "AshCombat.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshPages.h"

#include "Engine/GameInstance.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/magic/Magic.h"
#include "ash/social/Social.h"

namespace
{
FString ShF(const std::string& S) { return FString(UTF8_TO_TCHAR(ash::esm::toUtf8(S).c_str())); }
FAshPageRow ShRow(const FString& Id, const FString& Name, const FString& Right = FString(), int32 Tone = 0, float Bar = -1.f)
{
	FAshPageRow R;
	R.Id = Id; R.Name = Name; R.Right = Right; R.Tone = Tone; R.Bar = Bar;
	return R;
}
FAshPageRow ShHead(const FString& Name) { FAshPageRow R; R.bHead = true; R.Name = Name; return R; }
// "50 (+10)" when magic has changed it.
FString ShNow(int32 Now, int32 Own) { return Now == Own ? FString::FromInt(Now) : FString::Printf(TEXT("%d (%+d)"), Now, Now - Own); }
int32 ShTone(int32 Now, int32 Own) { return Now > Own ? 1 : Now < Own ? -1 : 0; }
}  // namespace

TArray<FAshPageRow> UAshCharacterSubsystem::SheetRows(int32 Tab)
{
	using namespace ash::character;
	TArray<FAshPageRow> Out;
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	const ash::character::Character& C = Pc();
	if (!Cb || !D) return Out;
	const ash::combat::Stats& S = Cb->PlayerStats();
	const auto Skills = [&](const TCHAR* Title, const std::vector<int32_t>& Ids)
	{
		Out.Add(ShHead(Title));
		for (const int32_t I : Ids)
			if (I >= 0 && I < kSkillCount)
			{
				const float Need = ash::combat::skillProgressNeeded(*D, C, I);
				const float Has = SkillProgress.IsValidIndex(I) ? SkillProgress[I] : 0.f;
				Out.Add(ShRow(FString::Printf(TEXT("skill:%d"), I), UTF8_TO_TCHAR(skillName(I)), ShNow(S.skills[I], C.skills[I]), ShTone(S.skills[I], C.skills[I]), Need > 0.f ? Has / Need : 0.f));
			}
	};
	if (Tab == 0)
	{
		Out.Add(ShHead(TEXT("Attributes")));
		for (int32 I = 0; I < AttributeCount; ++I)
			Out.Add(ShRow(FString::Printf(TEXT("attribute:%d"), I), UTF8_TO_TCHAR(attributeName(I)), ShNow(S.attributes[I], C.attributes[I]), ShTone(S.attributes[I], C.attributes[I])));
		Skills(TEXT("Major skills"), C.majorSkills);
	}
	else if (Tab == 1)
	{
		Skills(TEXT("Major skills"), C.majorSkills);
		Skills(TEXT("Minor skills"), C.minorSkills);
		std::vector<int32_t> Rest;
		for (int32_t I = 0; I < kSkillCount; ++I)
			if (std::find(C.majorSkills.begin(), C.majorSkills.end(), I) == C.majorSkills.end() && std::find(C.minorSkills.begin(), C.minorSkills.end(), I) == C.minorSkills.end()) Rest.push_back(I);
		Skills(TEXT("Other skills"), Rest);
	}
	else if (Tab == 2)
	{
		const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
		for (const auto& [Id, M] : Dl->Factions.book)
		{
			const auto F = D->factions().find(Id);
			if (M.rank < 0 || F == D->factions().end()) continue;
			if (Out.IsEmpty()) Out.Add(ShHead(TEXT("You belong to")));
			Out.Add(ShRow(TEXT("faction:") + FString(UTF8_TO_TCHAR(Id.c_str())), ShF(F->second.name), M.expelled ? FString(TEXT("expelled")) : ShF(F->second.rankName(M.rank)), M.expelled ? -1 : 2));
		}
		Out.Add(ShHead(TEXT("What is said of you")));
		Out.Add(ShRow(TEXT("fame"), TEXT("Reputation"), FString::FromInt(Dl->Reputation)));
		Out.Add(ShRow(TEXT("bounty"), TEXT("Bounty"), FString::Printf(TEXT("%d gold"), Cb->Bounty), Cb->Bounty > 0 ? -1 : 0));
	}
	else
	{
		Out.Add(ShRow(TEXT("race"), TEXT("Race"), RaceName()));
		Out.Add(ShRow(TEXT("class"), TEXT("Class"), ClassName()));
		Out.Add(ShRow(TEXT("sign"), TEXT("Birthsign"), SignId.IsEmpty() ? FString(TEXT("none")) : BirthsignName()));
		bool bAny = false;
		for (const std::string& Id : C.spells)
			if (const auto* Sp = D->findSpell(Id))
			{
				if (!bAny) { Out.Add(ShHead(TEXT("Born with"))); bAny = true; }
				Out.Add(ShRow(TEXT("born:") + FString(UTF8_TO_TCHAR(Id.c_str())), Sp->name.empty() ? FString(UTF8_TO_TCHAR(Id.c_str())) : ShF(Sp->name)));
			}
	}
	return Out;
}

FAshPageCard UAshCharacterSubsystem::SheetCard(const FString& Key)
{
	using namespace ash::character;
	FAshPageCard Card;
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	const ash::character::Character& C = Pc();
	if (!Cb || !D) return Card;
	const ash::combat::Stats& S = Cb->PlayerStats();
	FString Kind, Id;
	if (!Key.Split(TEXT(":"), &Kind, &Id)) Kind = Key;
	const auto Line = [&](const FString& Name, const FString& Right, int32 Tone = 0, float Bar = -1.f) { Card.Lines.Add(ShRow(FString(), Name, Right, Tone, Bar)); };
	const auto Say = [&](const std::string& Text) { if (!Text.empty()) Card.Notes.Add(ShF(Text)); };
	if (Kind == TEXT("attribute"))
	{
		const int32 I = FCString::Atoi(*Id);
		static const char* Words[AttributeCount] = {"sStrDesc", "sIntDesc", "sWilDesc", "sAgiDesc", "sSpdDesc", "sEndDesc", "sPerDesc", "sLucDesc"};
		Card.Title = UTF8_TO_TCHAR(attributeName(I));
		Card.Kind = TEXT("Attribute");
		Line(TEXT("Your own"), FString::FromInt(C.attributes[I]));
		if (S.attributes[I] != C.attributes[I]) Line(TEXT("With magic"), FString::FromInt(S.attributes[I]), ShTone(S.attributes[I], C.attributes[I]));
		Line(TEXT("If raised at the next level"), FString::Printf(TEXT("+%d"), LevelGain(I)), 2);
		Say(D->gameString(Words[I], ""));
		FString Under;
		for (const ash::esm::SkillData& K : D->skills())
			if (K.attribute == I && K.index >= 0 && K.index < kSkillCount) Under += (Under.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(UTF8_TO_TCHAR(skillName(K.index)));
		if (!Under.IsEmpty()) Card.Notes.Add(TEXT("Grows with: ") + Under);
	}
	else if (Kind == TEXT("skill"))
	{
		const int32 I = FCString::Atoi(*Id);
		Card.Title = UTF8_TO_TCHAR(skillName(I));
		const ash::esm::SkillData* K = nullptr;
		for (const ash::esm::SkillData& One : D->skills()) if (One.index == I) K = &One;
		const bool bMajor = std::find(C.majorSkills.begin(), C.majorSkills.end(), I) != C.majorSkills.end(), bMinor = std::find(C.minorSkills.begin(), C.minorSkills.end(), I) != C.minorSkills.end();
		Card.Kind = FString(bMajor ? TEXT("Major skill") : bMinor ? TEXT("Minor skill") : TEXT("Skill")) + (K ? FString::Printf(TEXT(", %s"), UTF8_TO_TCHAR(specializationName(K->specialization))) : FString());
		Line(TEXT("Your own"), FString::FromInt(C.skills[I]));
		if (S.skills[I] != C.skills[I]) Line(TEXT("With magic"), FString::FromInt(S.skills[I]), ShTone(S.skills[I], C.skills[I]));
		if (K) Line(TEXT("Belongs to"), UTF8_TO_TCHAR(attributeName(K->attribute)));
		const float Need = ash::combat::skillProgressNeeded(*D, C, I), Share = Need > 0.f && SkillProgress.IsValidIndex(I) ? FMath::Clamp(SkillProgress[I] / Need, 0.f, 1.f) : 0.f;
		Line(FString::Printf(TEXT("On the way to %d"), C.skills[I] + 1), FString::Printf(TEXT("%d %%"), FMath::FloorToInt(Share * 100.f)), 0, Share);
		Card.Notes.Add(bMajor ? TEXT("A point gained here counts one and a half towards the ten of the next level.") : bMinor ? TEXT("A point gained here counts one and a quarter towards the ten of the next level.") : TEXT("A point gained here counts one towards the ten of the next level."));
		for (const FString& Perk : AshPerks::Lines(GetGameInstance(), I)) Card.Notes.Add(Perk);
		if (K) Say(K->description);
	}
	else if (Kind == TEXT("faction"))
	{
		const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
		const std::string FactionId = TCHAR_TO_UTF8(*Id);
		const auto F = D->factions().find(FactionId);
		const ash::social::Membership* M = Dl->Factions.find(FactionId);
		if (F == D->factions().end() || !M) return Card;
		Card.Title = ShF(F->second.name);
		Card.Kind = ShF(F->second.rankName(M->rank));
		if (M->expelled) Card.State = TEXT("You have been expelled.");
		Line(TEXT("Your standing with them"), FString::FromInt(M->reputation));
		const size_t Next = size_t(M->rank + 1);
		if (Next < F->second.ranks.size() && !F->second.ranks[Next].name.empty())
		{
			const ash::esm::FactionRank& R = F->second.ranks[Next];
			Card.Lines.Add(ShHead(FString::Printf(TEXT("To become %s"), *ShF(R.name))));
			const auto Needs = [&](const FString& What, int32 Want, int32 Have) { if (Want > 0) Line(What, FString::Printf(TEXT("%d of %d"), Have, Want), Have >= Want ? 1 : -1); };
			Needs(TEXT("Standing"), R.reputation, M->reputation);
			for (int32 I = 0; I < 2; ++I)
				if (const int32 A = F->second.attributes[I]; A >= 0 && A < AttributeCount) Needs(UTF8_TO_TCHAR(attributeName(A)), R.attribute[I], C.attributes[A]);
			// One of their skills at the higher figure, two more at the lower.
			TArray<int32> Best;
			FString Names;
			for (const int32 K : F->second.skills)
				if (K >= 0 && K < kSkillCount) { Best.Add(C.skills[K]); Names += (Names.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(UTF8_TO_TCHAR(skillName(K))); }
			Best.Sort(TGreater<int32>());
			if (Best.Num()) Needs(TEXT("Your best of their skills"), R.skill[0], Best[0]);
			if (Best.Num() > 2) Needs(TEXT("Two more of them"), R.skill[1], Best[2]);
			if (!Names.IsEmpty()) Card.Notes.Add(TEXT("Their skills: ") + Names);
		}
		else Card.Notes.Add(TEXT("There is no higher rank."));
	}
	else if (Kind == TEXT("fame")) { Card.Title = TEXT("Reputation"); Card.Notes.Add(TEXT("How well known you are. People speak of it and some like you better for it. It grows with great deeds.")); }
	else if (Kind == TEXT("bounty")) { Card.Title = TEXT("Bounty"); Card.Notes.Add(TEXT("What you owe for crimes. Guards stop you for it, and it can be paid to them, sat out in jail, or settled by the Thieves Guild.")); }
	else if (Kind == TEXT("born"))
	{
		if (const auto* Sp = D->findSpell(TCHAR_TO_UTF8(*Id)))
		{
			Card.Title = Sp->name.empty() ? Id : ShF(Sp->name);
			Card.Kind = Sp->type == ash::magic::kPower ? TEXT("Power") : Sp->type == ash::magic::kSpell ? TEXT("Spell") : TEXT("Ability, always at work");
			for (const ash::esm::MagicEffect& E : Sp->effects) Card.Notes.Add(ShF(ash::magic::describe(E)));
		}
	}
	else
	{
		const EAshChargenMenu Menu = Kind == TEXT("race") ? EAshChargenMenu::Race : Kind == TEXT("class") ? EAshChargenMenu::Class : EAshChargenMenu::Birthsign;
		Card.Title = Kind == TEXT("race") ? RaceName() : Kind == TEXT("class") ? ClassName() : SignId.IsEmpty() ? FString(TEXT("No birthsign")) : BirthsignName();
		Card.Kind = Kind == TEXT("race") ? (bFemale ? TEXT("Race, female") : TEXT("Race, male")) : Kind == TEXT("class") ? TEXT("Class") : TEXT("Birthsign");
		Card.Notes = DetailsFor(Menu, Kind == TEXT("race") ? RaceId + (bFemale ? TEXT("|f") : TEXT("")) : Kind == TEXT("class") ? ClassId : SignId);
	}
	return Card;
}

TArray<FAshPageRow> UAshCharacterSubsystem::SheetSide()
{
	TArray<FAshPageRow> Out;
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	if (!Cb || !Inv || !D || !Mg) return Out;
	const ash::combat::Stats& S = Cb->PlayerStats();
	const auto Pool = [&](const TCHAR* Name, float Now, float Most, const TCHAR* Colour) { Out.Add(ShRow(FString(), Name, FString::Printf(TEXT("%d of %d"), int32(Now), int32(Most)), Most > 0.f && Now < Most * 0.25f ? -1 : 0, Most > 0.f ? Now / Most : 0.f)); Out.Last().BarColour = FLinearColor::FromSRGBColor(FColor::FromHex(Colour)); };
	Pool(TEXT("Health"), S.health, S.maxHealth, TEXT("c04a3a"));
	Pool(TEXT("Magicka"), S.magicka, S.maxMagicka, TEXT("4a7ac0"));
	Pool(TEXT("Fatigue"), S.fatigue, S.maxFatigue, TEXT("4f9a55"));
	const float Points = float(LevelProgress) / ash::social::kLevelProgressUnit;
	Out.Add(ShRow(FString(), CanLevelUp() ? TEXT("Sleep to gain a level") : TEXT("Next level"), FString::Printf(TEXT("%g of 10"), Points), CanLevelUp() ? 2 : 0, Points / 10.f));
	std::vector<std::string> Worn;
	for (const FString& Id : Inv->EquippedArmor()) Worn.push_back(TCHAR_TO_UTF8(*Id));
	Out.Add(ShRow(FString(), TEXT("Armour"), FString::FromInt(FMath::RoundToInt(ash::combat::armorRating(*D, S, Worn)))));
	const float Weight = FMath::Max(0.f, Inv->PlayerInventory().totalWeight(*D) - AshPerks::WornEase(GetGameInstance()) + Mg->Total(ash::magic::fx::Burden) - Mg->Total(ash::magic::fx::Feather)), Limit = 5.f * S.attributes[ash::character::Strength];
	Out.Add(ShRow(FString(), TEXT("Carrying"), FString::Printf(TEXT("%.0f of %.0f"), Weight, Limit), Weight > Limit ? -1 : 0, Limit > 0.f ? Weight / Limit : 1.f));
	Out.Add(ShHead(TEXT("Working on you")));
	const TArray<FAshWorking> All = Mg->Working();
	for (const FAshWorking& W : All)
		Out.Add(ShRow(FString(), W.What, W.Left < 0.f ? FString() : FString::Printf(TEXT("%d:%02d"), FMath::CeilToInt(W.Left) / 60, FMath::CeilToInt(W.Left) % 60), W.bHarm ? -1 : 0));
	if (All.IsEmpty()) Out.Add(ShRow(FString(), TEXT("Nothing")));
	return Out;
}
