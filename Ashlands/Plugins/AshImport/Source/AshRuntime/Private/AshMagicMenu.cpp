// What the magic menu shows and does (AshPages.h is the window; UAshServicesSubsystem opens it).
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshPerks.h"
#include "AshPages.h"
#include "AshQuickKeys.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshServices.h"

#include "Engine/GameInstance.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/magic/Magic.h"

namespace
{
FString MmF(const std::string& S) { return FString(UTF8_TO_TCHAR(ash::esm::toUtf8(S).c_str())); }
std::string MmS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

// Everything the menu asks, for one moment.
struct FMagicPages
{
	UGameInstance* GI;
	UAshMagicSubsystem* Mg;
	const ash::esm::WorldDatabase* D;
	explicit FMagicPages(UGameInstance* In) : GI(In), Mg(In ? In->GetSubsystem<UAshMagicSubsystem>() : nullptr)
	{
		const UAshScriptSubsystem* Sc = In ? In->GetSubsystem<UAshScriptSubsystem>() : nullptr;
		D = Sc ? Sc->World() : nullptr;
	}
	bool Ok() const { return Mg && D; }
	const ash::combat::Stats& Me() const { return GI->GetSubsystem<UAshCombatSubsystem>()->PlayerStats(); }

	static bool IsSpell(const FString& Key, FString& Id) { Id = Key; return Id.RemoveFromStart(TEXT("spell:")); }
	int32 Number(const FString& Key) const
	{
		const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();
		for (const auto& [N, What] : State->QuickKeys) if (What == Key) return N;
		return 0;
	}
	int32 Cost(const ash::esm::SpellData& Sp) const { const int32 School = ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp.effects)); return AshPerks::Cost(GI, School, ash::magic::castCost(*D, Sp, Me().skills[School])); }
	bool InHand(const FString& Key) const
	{
		FString Id;
		return (IsSpell(Key, Id) ? Id : Key) == Mg->GetSelected();
	}

	FAshPageRow Row(const FString& Key) const
	{
		FAshPageRow R;
		FString Id;
		R.Id = Key;
		R.bLit = InHand(Key);
		if (IsSpell(Key, Id))
		{
			const ash::esm::SpellData* Sp = D->findSpell(MmS(Id));
			R.Name = Sp && !Sp->name.empty() ? MmF(Sp->name) : Id;
			if (Sp && Sp->type == ash::magic::kPower)
			{
				const float Wait = Mg->PowerWait(Id);
				R.Right = Wait > 0.f ? FString::Printf(TEXT("in %d h"), FMath::CeilToInt(Wait)) : FString(TEXT("ready"));
			}
			else if (Sp)
			{
				const int32 C = Cost(*Sp);
				R.Right = FString::FromInt(C);
				if (C > Me().magicka) R.Tone = -1;
			}
		}
		else
		{
			Id.RemoveFromStart(TEXT("item:"));
			const UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
			const ash::esm::BaseObject* B = D->findItem(MmS(Id));
			const ash::esm::EnchantmentData* En = B && B->item ? D->findEnchantment(B->item->enchantment) : nullptr;
			R.Name = Inv->DisplayName(Id);
			if (Mg->IsScroll(Id)) R.Right = FString::Printf(TEXT("× %d"), const_cast<UAshInventorySubsystem*>(Inv)->PlayerInventory().count(MmS(Id)));
			else if (En) R.Right = FString::Printf(TEXT("%d of %d"), int32(Mg->ChargeLeft(Id)), int32(En->charge));
		}
		if (const int32 N = Number(Key)) R.Name = FString::Printf(TEXT("%d   %s"), N, *R.Name);
		return R;
	}

	TArray<FAshPageRow> Rows(int32 Tab) const
	{
		TArray<FAshPageRow> Out;
		if (!Ok()) return Out;
		if (Tab != 1) bForgets = false;
		TArray<FString> Spells, Powers, Things;
		for (const FString& Id : Mg->KnownSpells())
			if (const ash::esm::SpellData* Sp = D->findSpell(MmS(Id)))
				if (Sp->type == ash::magic::kSpell || Sp->type == ash::magic::kPower) (Sp->type == ash::magic::kPower ? Powers : Spells).Add(TEXT("spell:") + Id);
		for (const FString& Id : Mg->CastableItems()) Things.Add(TEXT("item:") + Id);
		const auto Add = [&](const TCHAR* Heading, const TArray<FString>& Of)
		{
			TArray<FAshPageRow> In;
			for (const FString& K : Of) In.Add(Row(K));
			In.StableSort([](const FAshPageRow& A, const FAshPageRow& B) { return A.Name.Compare(B.Name, ESearchCase::IgnoreCase) < 0; });
			if (In.IsEmpty()) return;
			if (Heading) { FAshPageRow H; H.bHead = true; H.Name = Heading; Out.Add(H); }
			Out.Append(In);
		};
		if (Tab == 0)
		{
			// What has a quick key comes first, and once.
			TArray<FString> First;
			for (const TArray<FString>* Of : {&Spells, &Powers, &Things}) for (const FString& K : *Of) if (Number(K)) First.Add(K);
			for (TArray<FString>* Of : {&Spells, &Powers, &Things}) Of->RemoveAll([&](const FString& K) { return First.Contains(K); });
			Add(TEXT("Favourites"), First);
			Add(TEXT("Spells"), Spells);
			Add(TEXT("Powers"), Powers);
			Add(TEXT("Scrolls and items"), Things);
		}
		else if (Tab == 1)
		{
			Add(nullptr, Spells);
			if (Spells.ContainsByPredicate([this](const FString& K) { return Mg->CanForget(K.RightChop(6)); }))
			{
				FAshPageRow H, R;
				H.bHead = true;
				H.Name = TEXT(" ");
				R.Id = ForgetRow();
				R.Name = bForgets ? TEXT("Forget nothing after all") : TEXT("Forget a spell...");
				Out.Add(H);
				Out.Add(R);
			}
			else bForgets = false;
		}
		else if (Tab == 2) Add(nullptr, Powers);
		else if (Tab == 3) Add(nullptr, Things);
		else
		{
			TMap<FString, TArray<FString>> Schools;
			for (const FString& K : Spells)
				if (const ash::esm::SpellData* Sp = D->findSpell(MmS(K.RightChop(6))))
					Schools.FindOrAdd(UTF8_TO_TCHAR(ash::character::skillName(ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp->effects))))).Add(K);
			Schools.KeySort(TLess<FString>());
			for (const auto& [School, Of] : Schools) Add(*School, Of);
		}
		return Out;
	}

	FAshPageCard Card(const FString& Key) const
	{
		FAshPageCard C;
		if (!Ok()) return C;
		if (Key == ForgetRow())
		{
			C.Title = TEXT("Forget a spell");
			C.Notes.Add(bForgets ? TEXT("Choose the spell to forget, and then once more to be sure.") : TEXT("A spell that is forgotten is gone for good, unless somebody teaches it again."));
			C.Action = bForgets ? TEXT("Forget nothing") : TEXT("Choose one to forget");
			return C;
		}
		FString Id;
		const std::vector<ash::esm::MagicEffect>* Effects = nullptr;
		const auto Line = [&C](const TCHAR* Name, const FString& Right, int32 Tone = 0) { FAshPageRow R; R.Name = Name; R.Right = Right; R.Tone = Tone; C.Lines.Add(R); };
		if (IsSpell(Key, Id))
		{
			const ash::esm::SpellData* Sp = D->findSpell(MmS(Id));
			if (!Sp) return C;
			Effects = &Sp->effects;
			C.Title = Sp->name.empty() ? Id : MmF(Sp->name);
			const int32 Skill = ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp->effects));
			const FString School = UTF8_TO_TCHAR(ash::character::skillName(Skill));
			if (Sp->type == ash::magic::kPower)
			{
				C.Kind = TEXT("Power, once a day");
				const float Wait = Mg->PowerWait(Id);
				Line(TEXT("Can be used"), Wait > 0.f ? FString::Printf(TEXT("in %d hours"), FMath::CeilToInt(Wait)) : FString(TEXT("now")), Wait > 0.f ? -1 : 1);
			}
			else
			{
				C.Kind = School + TEXT(" spell");
				const int32 Price = Cost(*Sp), Times = Price > 0 ? int32(Me().magicka) / Price : 0;
				Line(TEXT("Costs"), FString::Printf(TEXT("%d magicka"), Price));
				Line(TEXT("Enough magicka for"), Times == 1 ? FString(TEXT("1 cast")) : FString::Printf(TEXT("%d casts"), Times), Times ? 0 : -1);
				Line(*FString::Printf(TEXT("Your %s"), *School), FString::FromInt(Me().skills[Skill]));
			}
		}
		else
		{
			Id.RemoveFromStart(TEXT("item:"));
			const ash::esm::BaseObject* B = D->findItem(MmS(Id));
			const ash::esm::EnchantmentData* En = B && B->item ? D->findEnchantment(B->item->enchantment) : nullptr;
			C.Title = GI->GetSubsystem<UAshInventorySubsystem>()->DisplayName(Id);
			if (En)
			{
				Effects = &En->effects;
				C.Kind = Mg->IsScroll(Id) ? TEXT("Scroll, used up when read") : TEXT("Enchanted item");
				if (!Mg->IsScroll(Id))
				{
					FAshPageRow R;
					R.Name = TEXT("Charge");
					R.Right = FString::Printf(TEXT("%d of %d"), int32(Mg->ChargeLeft(Id)), int32(En->charge));
					R.Bar = En->charge > 0 ? Mg->ChargeLeft(Id) / En->charge : 0.f;
					C.Lines.Add(R);
				}
			}
		}
		if (const int32 N = Number(Key)) Line(TEXT("Quick key"), FString::FromInt(N), 2);
		if (Effects) for (const ash::esm::MagicEffect& E : *Effects) C.Notes.Add(MmF(ash::magic::describe(E)));
		if (Effects && !UAshMagicSubsystem::Works(*Effects)) C.Notes.Add(TEXT("(Does nothing in this game yet.)"));
		if (InHand(Key)) C.State = TEXT("In hand now");
		C.Action = TEXT("Take in hand");
		if (bForgets && IsSpell(Key, Id))
		{
			const bool bMay = Mg->CanForget(Id);
			C.State = !bMay ? TEXT("You were born with it") : Doomed == Key ? TEXT("Choose it again to forget it for good") : TEXT("To be forgotten?");
			C.Action = bMay ? TEXT("Forget it") : TEXT("");
		}
		return C;
	}

	TArray<FAshPageRow> Side() const
	{
		TArray<FAshPageRow> Out;
		FAshPageRow H;
		H.bHead = true;
		H.Name = TEXT("Working on you");
		Out.Add(H);
		if (!Ok()) return Out;
		for (const FAshWorking& W : Mg->Working())
		{
			FAshPageRow R;
			R.Name = W.What;
			R.Right = W.Left < 0.f ? FString() : FString::Printf(TEXT("%d:%02d"), FMath::CeilToInt(W.Left) / 60, FMath::CeilToInt(W.Left) % 60);
			R.Tone = W.bHarm ? -1 : 0;
			Out.Add(R);
			if (!W.From.IsEmpty()) { FAshPageRow F; F.Name = TEXT("    from ") + W.From; F.Right = TEXT(" "); Out.Add(F); }
		}
		if (Out.Num() == 1) { FAshPageRow R; R.Name = TEXT("Nothing"); Out.Add(R); }
		return Out;
	}
	static FString Doomed;  // asked once to be forgotten
	static bool bForgets;   // choosing a spell forgets it: asked for by the last row of the spells, never by a key (one was forgotten by mistake)
	static const TCHAR* ForgetRow() { return TEXT("forget:"); }
};
FString FMagicPages::Doomed;
bool FMagicPages::bForgets = false;
}  // namespace

TSharedRef<SAshPagesWindow> UAshServicesSubsystem::MakeMagicMenu()
{
	TWeakObjectPtr<UGameInstance> Weak = GetGameInstance();
	FMagicPages::Doomed.Reset();
	FMagicPages::bForgets = false;
	const auto Again = [this]() { if (MagicMenu.IsValid()) MagicMenu->Refresh(); };
	FAshPageKey Favourite;
	Favourite.Pad = TEXT("X");
	Favourite.Text = TEXT("Favourite");
	Favourite.Key = EKeys::E;  // the pad's X comes as E, its Y as R
	Favourite.Do = [Weak, Again](const FString& Key)
	{
		UAshReferenceState* State = Weak.IsValid() ? Weak->GetSubsystem<UAshReferenceState>() : nullptr;
		if (!State || Key == FMagicPages::ForgetRow()) return;
		if (const int32 Had = FMagicPages(Weak.Get()).Number(Key)) State->QuickKeys.Remove(Had);
		else
			for (int32 N = 1; N <= 9; ++N)
				if (!State->QuickKeys.Contains(N)) { AshQuickKeys::Bind(Weak.Get(), N, Key); break; }
		Again();
	};
	return SNew(SAshPagesWindow)
		.Title(TEXT("Magic"))
		.Tabs({TEXT("All"), TEXT("Spells"), TEXT("Powers"), TEXT("Scrolls and items"), TEXT("By school")})
		.CloseKey(EKeys::M)
		.Keys({Favourite})
		.Top([Weak]() { const FMagicPages P(Weak.Get()); return P.Ok() ? FString::Printf(TEXT("Magicka %d of %d"), int32(P.Me().magicka), int32(P.Me().maxMagicka)) : FString(); })
		.Rows([Weak](int32 Tab) { return FMagicPages(Weak.Get()).Rows(Tab); })
		.Side([Weak]() { return FMagicPages(Weak.Get()).Side(); })
		.Card([Weak](const FString& Key)
		{
			if (FMagicPages::Doomed != Key) FMagicPages::Doomed.Reset();
			return FMagicPages(Weak.Get()).Card(Key);
		})
		.Act([this, Weak, Again](const FString& Key)
		{
			FString Id;
			if (Key == FMagicPages::ForgetRow())
			{
				FMagicPages::bForgets = !FMagicPages::bForgets;
				Again();
				return;
			}
			if (FMagicPages::bForgets)
			{
				UAshMagicSubsystem* Mine = Weak.IsValid() ? Weak->GetSubsystem<UAshMagicSubsystem>() : nullptr;
				if (!Mine || !FMagicPages::IsSpell(Key, Id) || !Mine->CanForget(Id)) return;
				if (FMagicPages::Doomed != Key) FMagicPages::Doomed = Key;
				else
				{
					FMagicPages::Doomed.Reset();
					FMagicPages::bForgets = false;
					Mine->Forget(Id);
				}
				Again();
				return;
			}
			if (UAshMagicSubsystem* Mg = Weak.IsValid() ? Weak->GetSubsystem<UAshMagicSubsystem>() : nullptr) Mg->Select(FMagicPages::IsSpell(Key, Id) ? Id : Key);
			Close();
		})
		.Bind([Weak, Again](int32 Number, const FString& Key) { AshQuickKeys::Bind(Weak.Get(), Number, Key); Again(); })
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshServicesSubsystem::Close));
}
