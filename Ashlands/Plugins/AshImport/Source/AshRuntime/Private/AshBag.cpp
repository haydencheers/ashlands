#include "AshBag.h"
#include "AshAssets.h"
#include "AshCombat.h"
#include "AshGamepad.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshQuickKeys.h"
#include "AshWear.h"

#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/ConfigCacheIni.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/magic/Magic.h"

namespace
{
FString BagText(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
FLinearColor BagColour(const TCHAR* Hex) { return FLinearColor::FromSRGBColor(FColor::FromHex(Hex)); }
const FLinearColor BagBack = BagColour(TEXT("1b1814")), BagCard = BagColour(TEXT("241f18")), BagMarked = BagColour(TEXT("3d3220")), BagLine = BagColour(TEXT("3b3225"));
const FLinearColor BagInk = BagColour(TEXT("e9dfc9")), BagDim = BagColour(TEXT("a99b7e")), BagGold = BagColour(TEXT("f0c46c")), BagBar = BagColour(TEXT("c99a45"));
const FLinearColor BagBetter = BagColour(TEXT("9ccb6b")), BagWorse = BagColour(TEXT("ee9080"));
EAshBagSort BagSort = EAshBagSort::Name;  // kept while the game runs
bool bBagBack = false;
constexpr int32 kAlchemy = 16;  // its place among the skills

TSharedRef<STextBlock> Label(const FString& Text, const FLinearColor& Colour, int32 Size = 14, bool bBold = false)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size)).ColorAndOpacity(Colour);
}
const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

// A place to click that the controller's highlight passes by: it has a button of its own.
TSharedRef<SBorder> Click(const TSharedRef<SWidget>& Inside, TFunction<void()> Do, const FLinearColor& Back, const FMargin& Pad = FMargin(10.f, 5.f))
{
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Back).Padding(Pad).Cursor(EMouseCursor::Hand)
		.OnMouseButtonDown_Lambda([Do](const FGeometry&, const FPointerEvent& E)
		{
			if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			Do();
			return FReply::Handled();
		})[Inside];
}

const ash::esm::WorldDatabase* BagData(UGameInstance* GI)
{
	const UAshAssetSubsystem* A = GI ? GI->GetSubsystem<UAshAssetSubsystem>() : nullptr;
	return A ? A->Records() : nullptr;
}

int32 MostDamage(const ash::esm::WeaponData& W) { return W.type >= 9 ? W.chop[1] : FMath::Max3(int32(W.chop[1]), int32(W.slash[1]), int32(W.thrust[1])); }

FString EffectWords(int32 Effect, int32 Skill, int32 Attribute)
{
	FString Name = BagText(ash::magic::effectName(Effect));
	if (Attribute >= 0) Name.ReplaceInline(TEXT("Attribute"), UTF8_TO_TCHAR(ash::character::attributeName(Attribute)));
	if (Skill >= 0) Name.ReplaceInline(TEXT("Skill"), UTF8_TO_TCHAR(ash::character::skillName(Skill)));
	return Name;
}

FString Describe(const ash::esm::MagicEffect& E, bool bConstant)
{
	FString Line = EffectWords(E.effect, E.skill, E.attribute);
	if (E.magnitudeMax > 0) Line += E.magnitudeMin == E.magnitudeMax ? FString::Printf(TEXT(" %d"), E.magnitudeMax) : FString::Printf(TEXT(" %d to %d"), E.magnitudeMin, E.magnitudeMax);
	if (!bConstant && E.duration > 1) Line += FString::Printf(TEXT(" for %d s"), E.duration);
	if (E.area > 0) Line += FString::Printf(TEXT(", %d ft around"), E.area);
	if (!bConstant && E.range > 0) Line += E.range == 1 ? TEXT(", touch") : TEXT(", at a target");
	return Line;
}

bool BagSetting(const TCHAR* Key, bool bDefault)
{
	bool bOn = bDefault;
	if (GConfig) GConfig->GetBool(TEXT("Ashlands"), Key, bOn, GGameUserSettingsIni);
	return bOn;
}
void SetBagSetting(const TCHAR* Key, bool bOn)
{
	if (!GConfig) return;
	GConfig->SetBool(TEXT("Ashlands"), Key, bOn, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}
FString Short(float V) { return FString::SanitizeFloat(FMath::RoundToFloat(V * 100.f) / 100.f, 0); }
}  // namespace

FString AshBag::Effects(UGameInstance* GI, const FString& Id)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	const ash::esm::BaseObject* B = D ? D->findItem(TCHAR_TO_UTF8(*Id)) : nullptr;
	const ash::esm::EnchantmentData* En = B && B->item && !B->item->enchantment.empty() ? D->findEnchantment(B->item->enchantment) : nullptr;
	TArray<FString> Lines;
	if (En) for (const ash::esm::MagicEffect& E : En->effects) Lines.Add(Describe(E, En->type == 3));
	return FString::Join(Lines, TEXT("\n"));
}

// ---- What an item is ----------------------------------------------------------------------------------------

EAshBagKind AshBag::KindOf(const ash::esm::BaseObject* B)
{
	using ash::esm::BaseType;
	if (!B) return EAshBagKind::Other;
	switch (B->type)
	{
	case BaseType::Weapon: return EAshBagKind::Weapons;
	case BaseType::Armor: return EAshBagKind::Armour;
	case BaseType::Clothing: return EAshBagKind::Clothing;
	case BaseType::Potion: return EAshBagKind::Magic;
	case BaseType::Ingredient: return EAshBagKind::Ingredients;
	case BaseType::Book: return B->book && B->book->scroll && B->item && !B->item->enchantment.empty() ? EAshBagKind::Magic : EAshBagKind::Books;
	default: return EAshBagKind::Other;
	}
}

const TCHAR* AshBag::Name(EAshBagKind K)
{
	static const TCHAR* Names[] = {TEXT("All"), TEXT("Weapons"), TEXT("Armour"), TEXT("Clothing"), TEXT("Magic"), TEXT("Ingredients"), TEXT("Books"), TEXT("Other")};
	return Names[FMath::Clamp(int32(K), 0, int32(EAshBagKind::Count) - 1)];
}

const TCHAR* AshBag::Name(EAshBagSort S)
{
	static const TCHAR* Names[] = {TEXT("Name"), TEXT("Power"), TEXT("Weight"), TEXT("Value")};
	return Names[FMath::Clamp(int32(S), 0, int32(EAshBagSort::Count) - 1)];
}

FAshBagRow AshBag::Row(UGameInstance* GI, const FString& Id)
{
	FAshBagRow R;
	R.Id = Id;
	const UAshInventorySubsystem* I = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	if (!I) return R;
	R.Name = I->DisplayName(Id);
	const ash::esm::BaseObject* B = I->ItemRecord(Id);
	R.Kind = KindOf(B);
	if (B && B->item) { R.Weight = B->item->weight; R.Value = B->item->value; }
	else if (B && B->light) { R.Weight = B->light->weight; R.Value = B->light->value; }
	if (Id == TEXT("gold_001")) { R.Weight = 0.f; R.Value = 1; }
	if (B && B->weapon) R.Power = MostDamage(*B->weapon);
	if (B && B->wearable && B->wearable->armor) R.Power = B->wearable->armorRating;
	return R;
}

FAshItemFacts AshBag::Facts(UGameInstance* GI, const FString& Id)
{
	FAshItemFacts F;
	const UAshInventorySubsystem* I = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = BagData(GI);
	const ash::esm::BaseObject* B = I ? I->ItemRecord(Id) : nullptr;
	UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
	const UAshMagicSubsystem* Mg = GI ? GI->GetSubsystem<UAshMagicSubsystem>() : nullptr;
	const FAshBagRow R = Row(GI, Id);
	F.Id = Id;
	F.Name = R.Name;
	F.Kind = Name(R.Kind);
	auto Add = [&F](const TCHAR* L, const FString& Text, float Amount, int32 Better) { F.Lines.Add({L, Text, Amount, Better}); };
	if (!B || !D || !Cb) return F;
	using ash::esm::BaseType;
	const bool bOn = I->IsEquipped(Id) || (!I->LitLight().IsEmpty() && I->LitLight().Equals(Id, ESearchCase::IgnoreCase));
	if (B->weapon)
	{
		static const TCHAR* Types[] = {TEXT("Short blade"), TEXT("Long blade, one hand"), TEXT("Long blade, two hands"), TEXT("Blunt, one hand"), TEXT("Blunt, two hands"), TEXT("Staff"),
			TEXT("Spear"), TEXT("Axe, one hand"), TEXT("Axe, two hands"), TEXT("Bow"), TEXT("Crossbow"), TEXT("Thrown"), TEXT("Arrow"), TEXT("Bolt")};
		const auto& W = *B->weapon;
		F.Kind = Types[FMath::Clamp(int32(W.type), 0, 13)];
		auto Hit = [&](const TCHAR* L, const uint8* V) { Add(L, FString::Printf(TEXT("%d to %d"), V[0], V[1]), V[1], 1); };
		if (W.type >= 9) Hit(TEXT("Damage"), W.chop);
		else { Hit(TEXT("Chop"), W.chop); Hit(TEXT("Slash"), W.slash); Hit(TEXT("Thrust"), W.thrust); }
		if (W.type < 12) Add(TEXT("Speed"), Short(W.speed), W.speed, 1);
		if (W.type < 9) Add(TEXT("Reach"), Short(W.reach), W.reach, 1);
		if (W.flags & ash::esm::kWeaponSilver) F.Notes.Add(TEXT("Silver"));
		F.Action = bOn ? TEXT("Put away") : TEXT("Equip");
	}
	else if (B->wearable)
	{
		if (B->wearable->armor)
		{
			const int32 Skill = ash::combat::armorSkill(*D, *B);
			static const TCHAR* Parts[] = {TEXT("helmet"), TEXT("cuirass"), TEXT("left pauldron"), TEXT("right pauldron"), TEXT("greaves"), TEXT("boots"), TEXT("left gauntlet"), TEXT("right gauntlet"),
				TEXT("shield"), TEXT("left bracer"), TEXT("right bracer")};
			const FString Weight = Skill >= 0 ? BagText(ash::character::skillName(Skill)).Replace(TEXT(" Armor"), TEXT("")) : FString();
			F.Kind = (Weight + TEXT(" ") + Parts[FMath::Clamp(B->wearable->type, 0, 10)]).TrimStart();
			Add(TEXT("Armour rating"), FString::FromInt(B->wearable->armorRating), B->wearable->armorRating, 1);
			// What it is worth to this wearer: its rating by the skill in its weight.
			const float Mine = B->wearable->armorRating * (Skill >= 0 ? Cb->PlayerStats().skills[Skill] : 0) / float(FMath::Max(1, D->gameInt("iBaseArmorSkill", 30)));
			Add(TEXT("With your skill"), FString::FromInt(FMath::RoundToInt(Mine)), FMath::RoundToFloat(Mine), 1);
		}
		else
		{
			static const TCHAR* Parts[] = {TEXT("Trousers"), TEXT("Shoes"), TEXT("Shirt"), TEXT("Belt"), TEXT("Robe"), TEXT("Right glove"), TEXT("Left glove"), TEXT("Skirt"), TEXT("Ring"), TEXT("Amulet")};
			F.Kind = Parts[FMath::Clamp(B->wearable->type, 0, 9)];
		}
		F.Action = bOn ? TEXT("Take off") : TEXT("Wear");
	}
	else if (B->potion)
	{
		F.Kind = TEXT("Potion");
		F.Action = TEXT("Drink");
		for (const auto& E : B->potion->effects) F.Notes.Add(Describe(E, false));
	}
	else if (B->ingredient)
	{
		F.Kind = TEXT("Ingredient");
		F.Action = TEXT("Eat");
		// One effect is known for every fifteen points of Alchemy.
		const int32 Known = FMath::FloorToInt(Cb->PlayerStats().skills[kAlchemy] / FMath::Max(1.f, D->gameFloat("fWortChanceValue", 15.f)));
		for (int32 K = 0; K < 4; ++K)
			if (B->ingredient->effects[K] >= 0) F.Notes.Add(K < Known ? EffectWords(B->ingredient->effects[K], B->ingredient->skills[K], B->ingredient->attributes[K]) : FString(TEXT("Unknown effect")));
	}
	else if (B->book) { F.Kind = B->book->scroll ? TEXT("Scroll") : TEXT("Book"); F.Action = R.Kind == EAshBagKind::Magic ? TEXT("Ready it") : TEXT("Read"); }
	else if (B->type == BaseType::RepairItem) { F.Kind = TEXT("Repair tool"); F.Action = TEXT("Mend things"); }
	else if (B->type == BaseType::Apparatus) { F.Kind = TEXT("Alchemy tool"); F.Action = TEXT("Make potions"); }
	else if (B->type == BaseType::Lockpick) F.Kind = TEXT("Lockpick");
	else if (B->type == BaseType::Probe) F.Kind = TEXT("Probe");
	else if (B->type == BaseType::Light) { F.Kind = TEXT("Light"); F.Action = bOn ? TEXT("Put out") : TEXT("Light it"); }
	else if (B->misc && (B->misc->flags & ash::esm::kMiscKey)) F.Kind = TEXT("Key");
	else if (Id == TEXT("gold_001")) F.Kind = TEXT("Money");
	if (B->item && B->item->quality > 0.f && !B->weapon && !B->wearable) Add(TEXT("Quality"), Short(B->item->quality), B->item->quality, 1);
	Add(TEXT("Weight"), Short(R.Weight), R.Weight, -1);
	Add(TEXT("Value"), FString::FromInt(R.Value), R.Value, 0);
	if (B->item && !B->item->enchantment.empty())
		if (const ash::esm::EnchantmentData* En = D->findEnchantment(B->item->enchantment))
		{
			static const TCHAR* When[4] = {TEXT("Cast once"), TEXT("When it strikes"), TEXT("When used"), TEXT("Always")};
			FString Head = When[FMath::Clamp(int32(En->type), 0, 3)];
			if (Mg && (En->type == 1 || En->type == 2)) Head += FString::Printf(TEXT(", charge %d of %d"), int32(Mg->ChargeLeft(Id)), int32(En->charge));
			F.Notes.Add(Head + TEXT(":"));
			for (const ash::esm::MagicEffect& E : En->effects) F.Notes.Add(Describe(E, En->type == 3));
		}
	if (B->item && B->item->health > 0 && (B->wearable || B->weapon) && !(B->weapon && B->weapon->type >= 11))
	{
		F.Condition = AshWear::Condition(GI, Id);
		F.ConditionText = FString::Printf(TEXT("%d of %d"), FMath::RoundToInt(F.Condition * B->item->health), B->item->health);
	}
	if (int32 Left = 0, Most = 0; AshWear::Uses(GI, Id, Left, Most))
	{
		F.Condition = float(Left) / Most;
		F.ConditionText = FString::Printf(TEXT("%d of %d uses"), Left, Most);
	}
	return F;
}

TArray<FString> AshBag::Rivals(UGameInstance* GI, const FString& Id)
{
	TArray<FString> Out;
	const UAshInventorySubsystem* I = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const ash::esm::BaseObject* B = I ? I->ItemRecord(Id) : nullptr;
	if (!B || I->IsEquipped(Id)) return Out;
	TArray<FString> Slots;
	if (B->weapon) Slots = {B->weapon->type >= 12 ? TEXT("ammo") : TEXT("weapon")};
	else if (B->wearable && B->wearable->armor)
	{
		const int32 T = B->wearable->type;
		Slots = {FString::Printf(TEXT("armor%d"), T)};
		// Gauntlets (6, 7) and bracers (9, 10) cover the same arm.
		if (T == 6 || T == 7) Slots.Add(FString::Printf(TEXT("armor%d"), T + 3));
		if (T == 9 || T == 10) Slots.Add(FString::Printf(TEXT("armor%d"), T - 3));
	}
	else if (B->wearable)
	{
		Slots = {FString::Printf(TEXT("cloth%d"), B->wearable->type)};
		if (B->wearable->type == 8) Slots.Add(TEXT("cloth8b"));
	}
	for (const FString& S : Slots)
		if (const FString* W = I->Equipped.Find(S); W && I->IsEquipped(*W)) Out.AddUnique(*W);
	return Out;
}

float AshBag::Gain(const FAshItemFacts::FLine& Line, const FAshItemFacts& Against, float& Difference)
{
	const FAshItemFacts::FLine* Other = Against.Lines.FindByPredicate([&](const FAshItemFacts::FLine& L) { return L.Label == Line.Label; });
	Difference = Other ? Line.Amount - Other->Amount : 0.f;
	if (FMath::Abs(Difference) < 0.005f) Difference = 0.f;
	return Difference * Line.Better;
}

// ---- The window ---------------------------------------------------------------------------------------------

void SAshBagWindow::Construct(const FArguments& A)
{
	Game = A._Game;
	OnTurn = A._OnTurn; OnTake = A._OnTake; OnGive = A._OnGive; OnDrop = A._OnDrop; OnFavourite = A._OnFavourite; OnBind = A._OnBind; OnTakeAll = A._OnTakeAll; OnClose = A._OnClose;
	if (A._Corpse) OnDispose = A._OnDispose;
	bContainer = !A._ContainerName.IsEmpty();
	bPictures = BagSetting(TEXT("BagPictures"), false);
	bCompare = BagSetting(TEXT("BagCompare"), true);

	const bool bPad = AshPad::Active();
	TSharedRef<SHorizontalBox> Body = SNew(SHorizontalBox);
	if (bContainer)
	{
		TSharedRef<SVerticalBox> Side = SNew(SVerticalBox);
		if (A._ContainerNote.IsSet()) Side->AddSlot().AutoHeight().Padding(8, 0, 0, 4)[SNew(STextBlock).Text(A._ContainerNote)];
		Side->AddSlot().FillHeight(1.f)[Pane(A._ContainerName, Theirs)];
		Body->AddSlot().AutoWidth().Padding(0, 0, 16, 0)[SNew(SBox).WidthOverride(470.f)[Side]];
	}
	Body->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(bContainer ? 470.f : 640.f)[Pane(bContainer ? TEXT("You") : TEXT("Inventory"), Mine)]];
	Body->AddSlot().AutoWidth().Padding(16, 0, 0, 0)[SAssignNew(DetailBox, SBox).WidthOverride(320.f)];
	// The figure, or what is worn in its place while comparing.
	TSharedRef<SOverlay> Right = SNew(SOverlay);
	if (A._Portrait) Right->AddSlot()[SAssignNew(PortraitBox, SBox)[SNew(SImage).Image(A._Portrait.Get())]];
	Right->AddSlot()[SAssignNew(RivalBox, SBox).Visibility(EVisibility::Collapsed)];
	Body->AddSlot().AutoWidth().Padding(12, 0, 0, 0)[SNew(SBox).WidthOverride(320.f)[Right]];

	TSharedRef<SHorizontalBox> Top = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[Label(bPad ? TEXT("LB") : TEXT("Q"), BagDim, 12)]
		+ SHorizontalBox::Slot().AutoWidth()[SAssignNew(Tabs, SHorizontalBox)]
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(8, 0, 0, 0)[Label(bPad ? TEXT("RB") : TEXT("F"), BagDim, 12)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Click(Label(TEXT("Compare"), BagInk, 13), [this]() { ToggleCompare(); }, BagCard)]
		+ SHorizontalBox::Slot().AutoWidth()[Click(Label(TEXT("List or pictures"), BagInk, 13), [this]() { TogglePictures(); }, BagCard)];

	TSharedRef<SHorizontalBox> Bottom = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[SAssignNew(FooterBox, SBox)];
	auto Press = [&](const FString& Text, TFunction<void()> Do) { Bottom->AddSlot().AutoWidth().Padding(8, 0, 0, 0)[Click(Label(AshPad::Say(Text), BagInk), MoveTemp(Do), BagColour(TEXT("5a4522")), FMargin(14.f, 7.f))]; };
	Press(bPad ? (bContainer ? TEXT("Favourite") : TEXT("Favourite  (Y)")) : TEXT("Favourite  (H)"), [this]() { if (bMarkedPlayers && !MarkedId.IsEmpty()) OnFavourite.ExecuteIfBound(FString(MarkedId)); });
	Press(bPad ? (bContainer ? TEXT("Drop  (Y)") : TEXT("Drop  (X)")) : TEXT("Drop  (R)"), [this]() { if (bMarkedPlayers && !MarkedId.IsEmpty()) OnDrop.ExecuteIfBound(FString(MarkedId), false); });
	if (bContainer) Press(bPad ? TEXT("Take all  (X)") : TEXT("Take all  (E)"), [this]() { OnTakeAll.ExecuteIfBound(); });
	if (OnDispose.IsBound()) Press(bPad ? TEXT("Dispose of body  (View)") : TEXT("Dispose of body  (Delete)"), [this]() { const FSimpleDelegate Do = OnDispose; Do.ExecuteIfBound(); });
	Press(bPad ? TEXT("Close  (B)") : TEXT("Close"), [this]() { const FSimpleDelegate Do = OnClose; Do.ExecuteIfBound(); });

	TSharedRef<SVerticalBox> Whole = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Top]
		+ SVerticalBox::Slot().FillHeight(1.f)[Body]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[Bottom];
	// A controller has its buttons named along the bottom of the screen (AshPad::Menu).
	const TCHAR* Hint = TEXT("Click or Enter: use or move    R: drop    H: favourite    1 to 9: on that key    X: compare    G: list or pictures    V: sort    Drag the figure to turn it");
	if (!bPad) Whole->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 10, 0, 0)[Label(Hint, BagDim, 12)];
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).HeightOverride(860.f)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BagLine).Padding(1.f)
			[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BagBack).Padding(FMargin(22.f, 18.f))[Whole]]
		]
	];
}

TSharedRef<SWidget> SAshBagWindow::Pane(const FString& Title, FSide& Side)
{
	auto Head = [this](EAshBagSort S, float Width) -> TSharedRef<SWidget>
	{
		TSharedRef<STextBlock> T = SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
			.Text(FText::FromString(AshBag::Name(S)))
			.ColorAndOpacity_Lambda([S]() { return FSlateColor(BagSort == S ? BagGold : BagDim); });
		return SNew(SBox).WidthOverride(Width > 0.f ? FOptionalSize(Width) : FOptionalSize()).HAlign(Width > 0.f ? HAlign_Right : HAlign_Left)[Click(
			SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[T]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3, 0, 0, 0)
				[
					// The font has no arrows.
					SNew(SImage).ColorAndOpacity(BagGold).Image_Lambda([]() { const FTableColumnHeaderStyle& H = FCoreStyle::Get().GetWidgetStyle<FHeaderRowStyle>("TableView.Header").ColumnStyle; return bBagBack ? &H.SortPrimaryAscendingImage : &H.SortPrimaryDescendingImage; })
						.Visibility_Lambda([S]() { return BagSort == S ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				],
			[this, S]() { SortBy(S); }, BagBack, FMargin(0.f, 3.f))];
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[Label(Title, BagGold, 17)]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 20, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(40, 0, 0, 0)[Head(EAshBagSort::Name, 0.f)]
			+ SHorizontalBox::Slot().AutoWidth()[Head(EAshBagSort::Power, 62.f)]
			+ SHorizontalBox::Slot().AutoWidth()[Head(EAshBagSort::Weight, 66.f)]
			+ SHorizontalBox::Slot().AutoWidth()[Head(EAshBagSort::Value, 66.f)]
		]
		+ SVerticalBox::Slot().FillHeight(1.f)[SAssignNew(Side.Box, SScrollBox)];
}

const FSlateBrush* SAshBagWindow::Icon(const FString& Id)
{
	if (const TSharedPtr<FSlateBrush>* Found = Icons.Find(Id)) return Found->Get();
	TSharedPtr<FSlateBrush>& Out = Icons.Add(Id);
	UGameInstance* GI = Game.Get();
	UAshAssetSubsystem* Assets = GI && FApp::CanEverRender() ? GI->GetSubsystem<UAshAssetSubsystem>() : nullptr;
	const UAshInventorySubsystem* I = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const ash::esm::BaseObject* B = I ? I->ItemRecord(Id) : nullptr;
	if (UTexture2D* T = Assets && B && !B->icon.empty() ? Assets->Icon(B->icon) : nullptr)
	{
		Out = MakeShared<FSlateBrush>();
		Out->SetResourceObject(T);
		Out->ImageSize = FVector2D(32, 32);
	}
	return Out.Get();
}

void SAshBagWindow::SetRows(const TArray<FAshBagRow>& Container, const TArray<FAshBagRow>& Player, int32 Gold, float Weight, float Limit, int32 Armour)
{
	Theirs.All = Container;
	Mine.All = Player;
	if (!HasKind(ShownKind)) ShownKind = EAshBagKind::All;
	const float Share = Limit > 0.f ? Weight / Limit : 0.f;
	FooterBox->SetContent(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(FString::Printf(TEXT("Armour %d"), Armour), BagInk)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(28, 0, 10, 0)[Label(TEXT("Weight"), BagInk)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(SBox).WidthOverride(240.f).HeightOverride(8.f)[SNew(SProgressBar).Percent(FMath::Min(1.f, Share)).FillColorAndOpacity(Share > 1.f ? BagWorse : BagBar)]]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 28, 0)
		[Label(Limit > 0.f ? FString::Printf(TEXT("%.1f of %.0f"), Weight, Limit) : FString::Printf(TEXT("%.1f"), Weight), Share > 1.f ? BagWorse : BagInk)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(FString::Printf(TEXT("%d gold"), Gold), BagGold)]);
	Rebuild(true);
}

bool SAshBagWindow::HasKind(EAshBagKind K) const
{
	auto Is = [K](const FAshBagRow& R) { return R.Kind == K; };
	return K == EAshBagKind::All || Mine.All.ContainsByPredicate(Is) || Theirs.All.ContainsByPredicate(Is);
}

void SAshBagWindow::BuildTabs()
{
	Tabs->ClearChildren();
	for (int32 K = 0; K < int32(EAshBagKind::Count); ++K)
	{
		const EAshBagKind Which = EAshBagKind(K);
		const bool bHas = HasKind(Which), bOn = Which == ShownKind;
		Tabs->AddSlot().AutoWidth()[Click(Label(AshBag::Name(Which), bOn ? BagGold : bHas ? BagInk : BagLine, 14, bOn), [this, Which, bHas]() { if (bHas) SetKind(Which); }, bOn ? BagMarked : BagBack, FMargin(12.f, 6.f))];
	}
}

void SAshBagWindow::SetKind(EAshBagKind To) { ShownKind = To; Rebuild(false); }

void SAshBagWindow::NextKind(int32 Step)
{
	const int32 N = int32(EAshBagKind::Count);
	int32 K = int32(ShownKind);
	do K = (K + Step + N) % N; while (!HasKind(EAshBagKind(K)));
	SetKind(EAshBagKind(K));
}

void SAshBagWindow::SortBy(EAshBagSort To)
{
	if (BagSort == To) bBagBack = !bBagBack;
	else { BagSort = To; bBagBack = false; }
	Rebuild(false);
}

void SAshBagWindow::TogglePictures() { bPictures = !bPictures; SetBagSetting(TEXT("BagPictures"), bPictures); Rebuild(true); }
void SAshBagWindow::ToggleCompare() { bCompare = !bCompare; SetBagSetting(TEXT("BagCompare"), bCompare); ShowDetails(); }

TArray<FString> SAshBagWindow::Shown(bool bPlayers) const
{
	TArray<FString> Out;
	for (const auto& [W, Id] : (bPlayers ? Mine : Theirs).Rows) Out.Add(Id);
	return Out;
}

void SAshBagWindow::Fill(FSide& Side, bool bPlayers)
{
	Side.Box->ClearChildren();
	Side.Rows.Reset();
	TArray<const FAshBagRow*> Shown;
	for (const FAshBagRow& R : Side.All)
		if (ShownKind == EAshBagKind::All || R.Kind == ShownKind) Shown.Add(&R);
	// The best and dearest come first, and what weighs most.
	Shown.Sort([](const FAshBagRow& A, const FAshBagRow& B)
	{
		float D = 0.f;
		if (BagSort == EAshBagSort::Power) D = float(B.Power - A.Power);
		else if (BagSort == EAshBagSort::Weight) D = B.Weight - A.Weight;
		else if (BagSort == EAshBagSort::Value) D = float(B.Value - A.Value);
		if (D != 0.f) return (D < 0.f) != bBagBack;
		const int32 N = A.Name.Compare(B.Name, ESearchCase::IgnoreCase);
		if (N == 0) return A.Id < B.Id;
		return (N < 0) != (bBagBack && BagSort == EAshBagSort::Name);
	});
	if (Shown.IsEmpty()) { Side.Box->AddSlot().Padding(10, 8)[Label(TEXT("Nothing"), BagDim)]; return; }
	TSharedPtr<SUniformGridPanel> Grid;
	const int32 Across = bContainer ? 4 : 6;
	if (bPictures) Side.Box->AddSlot().Padding(0, 0, 12, 0)[SAssignNew(Grid, SUniformGridPanel).SlotPadding(3.f)];
	const FOnRow Act = bPlayers ? OnGive : OnTake;
	for (int32 At = 0; At < Shown.Num(); ++At)
	{
		const FAshBagRow& R = *Shown[At];
		const FString Id = R.Id;
		auto Marked = [this, Id, bPlayers]() { return MarkedId == Id && bMarkedPlayers == bPlayers; };
		TSharedRef<STextBlock> Name = SNew(STextBlock).Text(FText::FromString(R.Name))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", bPictures ? 10 : 14)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.ColorAndOpacity_Lambda([Marked]() { return FSlateColor(Marked() ? BagGold : BagInk); });
		// Worn things carry a gold edge, new ones say so.
		TSharedRef<SWidget> Picture = SNew(SImage).Image(Icon(Id) ? Icon(Id) : FCoreStyle::Get().GetBrush("NoBrush"));
		TSharedPtr<SWidget> Inside;
		if (bPictures)
			Inside = SNew(SBox).WidthOverride(bContainer ? 104.f : 94.f).HeightOverride(92.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(SBox).WidthOverride(48.f).HeightOverride(48.f)[Picture]]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).MaxDesiredWidth(R.Count > 1 ? 62.f : 86.f)[Name]]
					+ SHorizontalBox::Slot().AutoWidth()[Label(R.Count > 1 ? FString::Printf(TEXT(" × %d"), R.Count) : FString(), BagInk, 10)]
				]
			];
		else
		{
			auto Number = [](const FString& T, float Width, const FLinearColor& C) { return SNew(SBox).WidthOverride(Width).HAlign(HAlign_Right).VAlign(VAlign_Center)[Label(T, C)]; };
			TSharedRef<SHorizontalBox> Words = SNew(SHorizontalBox) + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).MaxDesiredWidth(bContainer ? 175.f : 330.f)[Name]];
			if (R.Count > 1) Words->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[Label(FString::Printf(TEXT("× %d"), R.Count), BagInk)];
			if (R.bNew) Words->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[Label(TEXT("New"), BagBetter, 11)];
			if (const int32 Fav = bPlayers ? AshQuickKeys::NumberOf(Game.Get(), R.Id) : 0) Words->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[Label(FString::Printf(TEXT("Favourite %d"), Fav), BagGold, 11)];
			if (R.bWorn) Words->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[Label(TEXT("In use"), BagGold, 11)];
			Inside = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[SNew(SBox).WidthOverride(32.f).HeightOverride(32.f)[Picture]]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Words]
				+ SHorizontalBox::Slot().AutoWidth()[Number(R.Power > 0 ? FString::FromInt(R.Power) : FString(), 50.f, BagInk)]
				+ SHorizontalBox::Slot().AutoWidth()[Number(Short(R.Weight), 66.f, BagDim)]
				+ SHorizontalBox::Slot().AutoWidth()[Number(FString::FromInt(R.Value), 66.f, BagDim)];
		}
		TSharedPtr<SButton> Button;
		const FLinearColor Edge = R.bWorn ? BagGold : BagBack;
		const FLinearColor Rest = bPictures ? BagCard : BagBack;
		SAssignNew(Button, SButton).ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0.f)
			.OnClicked_Lambda([Act, Id]() { const FOnRow Do = Act; Do.ExecuteIfBound(Id); return FReply::Handled(); })
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Edge).Padding(FMargin(3.f, 0.f, 0.f, 0.f))
				[
					SNew(SBorder).BorderImage(White()).Padding(FMargin(5.f, 3.f, 8.f, 3.f))
					.BorderBackgroundColor_Lambda([Marked, Rest]() { return FSlateColor(Marked() ? BagMarked : Rest); })[Inside.ToSharedRef()]
				]
			];
		if (bPictures) Grid->AddSlot(At % Across, At / Across)[Button.ToSharedRef()];
		else Side.Box->AddSlot().Padding(0, 0, 12, 1)[Button.ToSharedRef()];
		Side.Rows.Emplace(Button, Id);
	}
}

void SAshBagWindow::Rebuild(bool bKeepPlace)
{
	// The marked row stays marked: the same thing, else the one now in its place.
	auto PlaceOf = [](const FSide& S, const FString& Id) { return S.Rows.IndexOfByPredicate([&](const TPair<TWeakPtr<SWidget>, FString>& R) { return R.Value == Id; }); };
	const int32 Place = PlaceOf(bMarkedPlayers ? Mine : Theirs, MarkedId);
	const bool bFocus = HasAnyUserFocusOrFocusedDescendants();
	const bool bFirst = Mine.Rows.IsEmpty() && Theirs.Rows.IsEmpty();
	if (bFirst) bMarkedPlayers = !bContainer;
	BuildTabs();
	if (bContainer) Fill(Theirs, false);
	Fill(Mine, true);
	FSide* Side = bMarkedPlayers ? &Mine : &Theirs;
	if (Side->Rows.IsEmpty())
	{
		bMarkedPlayers = !bMarkedPlayers || !bContainer;
		Side = bMarkedPlayers ? &Mine : &Theirs;
	}
	int32 To = bKeepPlace ? PlaceOf(*Side, MarkedId) : 0;
	if (To == INDEX_NONE) To = FMath::Max(0, Place);
	To = FMath::Min(To, Side->Rows.Num() - 1);
	MarkedId = Side->Rows.IsValidIndex(To) ? Side->Rows[To].Value : FString();
	if (bFocus || bFirst)
	{
		const TSharedPtr<SWidget> W = Side->Rows.IsValidIndex(To) ? Side->Rows[To].Key.Pin() : nullptr;
		FSlateApplication::Get().SetKeyboardFocus(W ? W : TSharedPtr<SWidget>(AsShared()), EFocusCause::Navigation);
	}
	if (Side->Rows.IsValidIndex(To))
		if (const TSharedPtr<SWidget> W = Side->Rows[To].Key.Pin(); W && !bPictures) Side->Box->ScrollDescendantIntoView(W, false);
	ShowDetails();
}

TSharedRef<SWidget> SAshBagWindow::Card(const FAshItemFacts& F, const TArray<FAshItemFacts>& Against, const FString& Under)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(SBox).WidthOverride(64.f).HeightOverride(64.f)[SNew(SImage).Image(Icon(F.Id) ? Icon(F.Id) : FCoreStyle::Get().GetBrush("NoBrush"))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
		[SNew(STextBlock).Text(FText::FromString(F.Name)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17)).ColorAndOpacity(BagInk).AutoWrapText(true).Justification(ETextJustify::Center)]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 2, 0, 0)[Label(F.Kind, BagDim, 13)];
	if (!Under.IsEmpty())
		Box->AddSlot().AutoHeight().Padding(0, 2, 0, 0)
		[SNew(STextBlock).Text(FText::FromString(Under)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(BagGold).AutoWrapText(true).Justification(ETextJustify::Center)];
	Box->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(10.f)];
	for (const FAshItemFacts::FLine& L : F.Lines)
	{
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[Label(L.Label, BagDim)]
			+ SHorizontalBox::Slot().AutoWidth()[Label(L.Text, BagInk)];
		if (Against.Num())
		{
			float Difference = 0.f;
			const float Good = L.Better ? AshBag::Gain(L, Against[0], Difference) : 0.f;
			Line->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(58.f).HAlign(HAlign_Right)
				[Label(Good == 0.f ? FString() : (Difference > 0.f ? TEXT("+") : TEXT("−")) + Short(FMath::Abs(Difference)), Good > 0.f ? BagBetter : BagWorse)]];
		}
		Box->AddSlot().AutoHeight().Padding(0, 4)[Line];
		Box->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BagLine)]];
	}
	if (F.Condition >= 0.f)
	{
		Box->AddSlot().AutoHeight().Padding(0, 8, 0, 4)[SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f)[Label(TEXT("Condition"), BagDim)] + SHorizontalBox::Slot().AutoWidth()[Label(F.ConditionText, BagInk)]];
		Box->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(7.f)[SNew(SProgressBar).Percent(F.Condition).FillColorAndOpacity(F.Condition < 0.3f ? BagWorse : BagBar)]];
	}
	if (F.Notes.Num()) Box->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(10.f)];
	for (const FString& N : F.Notes)
		Box->AddSlot().AutoHeight().Padding(0, 2)[SNew(STextBlock).Text(FText::FromString(N)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(N.EndsWith(TEXT(":")) ? BagDim : BagInk).AutoWrapText(true)];
	return Box;
}

void SAshBagWindow::ShowDetails()
{
	bCompareShown = false;
	RivalBox->SetVisibility(EVisibility::Collapsed);
	if (PortraitBox) PortraitBox->SetVisibility(EVisibility::Visible);
	auto Frame = [](const TSharedRef<SWidget>& W) { return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BagCard).Padding(FMargin(16.f, 14.f))[W]; };
	UGameInstance* GI = Game.Get();
	if (MarkedId.IsEmpty() || !GI) { DetailBox->SetContent(Frame(SNullWidget::NullWidget)); return; }
	const FAshItemFacts F = AshBag::Facts(GI, MarkedId);
	TArray<FAshItemFacts> Against;
	for (const FString& Id : AshBag::Rivals(GI, MarkedId)) Against.Add(AshBag::Facts(GI, Id));
	const UAshInventorySubsystem* I = GI->GetSubsystem<UAshInventorySubsystem>();
	const FString Under = bMarkedPlayers && I && I->IsEquipped(MarkedId) ? FString(TEXT("In use now")) : Against.Num() ? TEXT("Compared with ") + Against[0].Name : FString();
	const FString Do = bContainer ? (bMarkedPlayers ? TEXT("Put in") : TEXT("Take")) : F.Action;
	const FString Id = MarkedId;
	const bool bPlayers = bMarkedPlayers, bPad = AshPad::Active();
	TSharedRef<SVerticalBox> Whole = SNew(SVerticalBox) + SVerticalBox::Slot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[Card(F, Against, Under)]];
	if (!Do.IsEmpty())
		Whole->AddSlot().AutoHeight().Padding(0, 10, 0, 0)
		[Click(SNew(SBox).HAlign(HAlign_Center)[Label(bPad ? Do + TEXT("  (A)") : Do, BagInk)], [this, Id, bPlayers]() { const FOnRow Act = bPlayers ? OnGive : OnTake; Act.ExecuteIfBound(Id); }, BagColour(TEXT("5a4522")), FMargin(10.f, 8.f))];
	DetailBox->SetContent(Frame(Whole));
	if (Against.IsEmpty() || !bCompare) return;
	// What is worn, in full, beside it.
	bCompareShown = true;
	TSharedRef<SVerticalBox> Worn = SNew(SVerticalBox);
	for (const FAshItemFacts& W : Against) Worn->AddSlot().AutoHeight().Padding(0, 0, 0, 18)[Card(W, {}, TEXT("In use now"))];
	RivalBox->SetContent(Frame(SNew(SScrollBox) + SScrollBox::Slot()[Worn]));
	RivalBox->SetVisibility(EVisibility::Visible);
	if (PortraitBox) PortraitBox->SetVisibility(EVisibility::Collapsed);
}

void SAshBagWindow::Tick(const FGeometry& Geometry, const double Now, const float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, Now, DeltaTime);
	if (AshPad::Active())
		if (const float X = float(AshPad::RightStick().X); FMath::Abs(X) > 0.3f) OnTurn.ExecuteIfBound(-X * 160.f * DeltaTime);
	// What the highlight is on, or the mouse over.
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	static TWeakPtr<SWidget> LastFocus, LastHover;
	FString Id = MarkedId;
	bool bPlayers = bMarkedPlayers;
	for (const bool bSide : {false, true})
		for (const auto& [Row, RowId] : (bSide ? Mine : Theirs).Rows)
		{
			const TSharedPtr<SWidget> W = Row.Pin();
			if (!W) continue;
			if (W == Focus && Focus != LastFocus.Pin()) { Id = RowId; bPlayers = bSide; LastFocus = W; }
			if (!AshPad::Active() && W->IsHovered() && W != LastHover.Pin()) { Id = RowId; bPlayers = bSide; LastHover = W; }
		}
	Mark(Id, bPlayers);
}

void SAshBagWindow::Mark(const FString& Id, bool bPlayers)
{
	if (Id == MarkedId && bPlayers == bMarkedPlayers) return;
	MarkedId = Id;
	bMarkedPlayers = bPlayers;
	ShowDetails();
}

void SAshBagWindow::Step(int32 Across, int32 Down)
{
	const FSide* Side = bMarkedPlayers ? &Mine : &Theirs;
	const int32 Wide = bPictures ? (bContainer ? 4 : 6) : 1;
	int32 At = Side->Rows.IndexOfByPredicate([this](const auto& R) { return R.Value == MarkedId; });
	if (At == INDEX_NONE) return;
	bool bPlayers = bMarkedPlayers;
	if (Across != 0)
	{
		const int32 Column = At % Wide + Across;
		if (Column >= 0 && Column < Wide && Side->Rows.IsValidIndex(At + Across)) At += Across;
		else if (bContainer && bPlayers == (Across < 0))
		{
			// Over to the other list, about as far down.
			const FSide* Other = bPlayers ? &Theirs : &Mine;
			if (Other->Rows.IsEmpty()) return;
			Side = Other;
			bPlayers = !bPlayers;
			At = FMath::Min(At, Side->Rows.Num() - 1);
		}
		else return;
	}
	else if (Side->Rows.IsValidIndex(At + Down * Wide)) At += Down * Wide;
	else if (Down > 0 && At / Wide < (Side->Rows.Num() - 1) / Wide) At = Side->Rows.Num() - 1;  // a last row that is not full
	else return;
	const TSharedPtr<SWidget> W = Side->Rows[At].Key.Pin();
	if (!W) return;
	FSlateApplication::Get().SetKeyboardFocus(W, EFocusCause::Navigation);
	Side->Box->ScrollDescendantIntoView(W, false);
	Mark(FString(Side->Rows[At].Value), bPlayers);
}

// Before the list itself hears of it: a scroll box takes the arrows for its own.
FReply SAshBagWindow::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	if (K == EKeys::Gamepad_DPad_Down || K == EKeys::Gamepad_LeftStick_Down || K == EKeys::Down) { Step(0, 1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_DPad_Up || K == EKeys::Gamepad_LeftStick_Up || K == EKeys::Up) { Step(0, -1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left || K == EKeys::Left) { Step(-1, 0); return FReply::Handled(); }
	if (K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right || K == EKeys::Right) { Step(1, 0); return FReply::Handled(); }
	// Held from before the window was there (a mount's bags open while the button is down), a key is not one for what is in it: let go, it moved the
	// first thing, and E took all (the owner, 2 January 2027).
	if (Key.IsRepeat()) return FReply::Handled();
	return SCompoundWidget::OnPreviewKeyDown(Geometry, Key);
}

FReply SAshBagWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	const bool bMine = bMarkedPlayers && !MarkedId.IsEmpty();
	const FString Id = MarkedId;  // the lists may be built anew while it is dealt with
	if (K == EKeys::H) { if (bMine) OnFavourite.ExecuteIfBound(Id); return FReply::Handled(); }  // the pad's Y, when no container is open
	if (K == EKeys::R || (K == EKeys::E && !bContainer)) { if (bMine) OnDrop.ExecuteIfBound(Id, Key.IsShiftDown()); return FReply::Handled(); }
	if (const int32 Number = AshNumberKey(K)) { if (bMine) OnBind.ExecuteIfBound(Number, Id); return FReply::Handled(); }
	if (K == EKeys::I || K == EKeys::Escape || K == EKeys::Tab) { const FSimpleDelegate Do = OnClose; Do.ExecuteIfBound(); return FReply::Handled(); }
	if (K == EKeys::Gamepad_LeftShoulder || K == EKeys::Q) { NextKind(-1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightShoulder || K == EKeys::F) { NextKind(1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightTrigger || K == EKeys::X) { ToggleCompare(); return FReply::Handled(); }
	if (K == EKeys::Gamepad_LeftThumbstick || K == EKeys::G) { TogglePictures(); return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightThumbstick || K == EKeys::V)
	{
		SortBy(EAshBagSort((int32(BagSort) + 1) % int32(EAshBagSort::Count)));
		return FReply::Handled();
	}
	if ((K == EKeys::Gamepad_Special_Left || K == EKeys::Delete) && OnDispose.IsBound()) { const FSimpleDelegate Do = OnDispose; Do.Execute(); return FReply::Handled(); }
	if (K == EKeys::E) { OnTakeAll.ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}

FReply SAshBagWindow::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& E)
{
	if (PortraitBox && PortraitBox->GetVisibility().IsVisible() && PortraitBox->GetCachedGeometry().IsUnderLocation(E.GetScreenSpacePosition()))
	{
		bTurning = true;
		return FReply::Handled().CaptureMouse(AsShared());
	}
	return FReply::Handled();  // a click beside the rows is not one for the world
}

FReply SAshBagWindow::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& E)
{
	const bool bWas = bTurning;
	bTurning = false;
	return bWas ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
}

FReply SAshBagWindow::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& E)
{
	if (!bTurning) return FReply::Unhandled();
	OnTurn.ExecuteIfBound(-float(E.GetCursorDelta().X) * 0.6f);
	return FReply::Handled();
}
