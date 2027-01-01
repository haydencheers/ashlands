#include "AshLua.h"

#include "AshCells.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshDialogue.h"
#include "AshDoors.h"
#include "AshGamepad.h"
#include "AshInventory.h"
#include "AshListWindow.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshMods.h"
#include "AshMusic.h"
#include "AshOptions.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshSave.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshSound.h"
#include "AshTone.h"
#include "AshUnits.h"
#include "AshVoice.h"
#include "AshWanderComponent.h"
#include "AshWear.h"
#include "AshWerewolf.h"
#include "AshWrite.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/ObjectKey.h"
#include "UObject/UObjectIterator.h"

#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"
#include "ash/lua/OpenMw.h"
#include "ash/magic/Magic.h"
#include "ash/script/Vm.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLua, Log, All);

double AshStatFunction(UAshScriptSubsystem& S, AActor* A, const FString& Verb, const FString& Stat, double Arg);  // AshScripts.cpp
TArray<FString> AshOutfit(UAshReferenceComponent& Who);                                                           // AshActors.cpp

namespace
{
using ash::lua::Value;
using ash::lua::Values;
using ash::esm::BaseObject;
using ash::esm::BaseType;

FString L(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string U(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
std::string Words(const std::string& S) { return S; }

struct FKeyPress { bool bDown = true; FString Key; int32 Code = 0; FString Symbol; };

struct FMods
{
	TUniquePtr<ash::lua::State> State;
	TWeakObjectPtr<UGameInstance> GI;
	bool bLooked = false, bRuns = false;
	TArray<TPair<FString, FString>> Scripts;             // path, the folder of the mod it is from
	TSet<FString> Kinds;                                  // flags that some script has
	TMap<FString, TWeakObjectPtr<UAshReferenceComponent>> Things;  // what is here, by key
	TArray<FString> New, Left;                            // since the last frame
	TArray<FKeyPress> Keys;
	TArray<FString> Actions;
	TMap<FString, FString> Off;                           // path -> why
	TArray<FString> Printed;
	FString Waiting;                                      // a save whose mods begin with the next frame
	bool bWaits = false, bWaitsNew = false;
	bool bDoing = false;                                  // what they asked for is being done: they are not asked about it
	struct FTold { const char* Name; Values What; };
	TArray<FTold> Told;              // what happened since the last frame, for those who want to know
	FObjectKey In;                                        // where the player was then
	TMap<FString, bool> Switches;                         // what a mod has forbidden the player, and allowed again
	TSet<FString> Unanswered;                             // questions nobody here answers
	int32 Trace = 0;                                      // so many more questions are written into the log
	double Spent = 0.0;
	int32 Frames = 0;
} Lua;

// ---- Names ----------------------------------------------------------------------------------------------------

const TCHAR* KindName(BaseType T)
{
	switch (T)
	{
	case BaseType::Static: return TEXT("Static");
	case BaseType::Activator: return TEXT("Activator");
	case BaseType::Door: return TEXT("Door");
	case BaseType::Light: return TEXT("Light");
	case BaseType::Container: return TEXT("Container");
	case BaseType::Misc: return TEXT("Miscellaneous");
	case BaseType::Weapon: return TEXT("Weapon");
	case BaseType::Armor: return TEXT("Armor");
	case BaseType::Clothing: return TEXT("Clothing");
	case BaseType::Book: return TEXT("Book");
	case BaseType::Potion: return TEXT("Potion");
	case BaseType::Ingredient: return TEXT("Ingredient");
	case BaseType::Apparatus: return TEXT("Apparatus");
	case BaseType::Lockpick: return TEXT("Lockpick");
	case BaseType::Probe: return TEXT("Probe");
	case BaseType::RepairItem: return TEXT("Repair");
	case BaseType::Npc: return TEXT("NPC");
	case BaseType::Creature: return TEXT("Creature");
	default: return nullptr;
	}
}

// OpenMW's places for what is worn, and ours (AshInventory.cpp, EquipSlot).
struct FSlot { int32 Number; const TCHAR* Ours[4]; };
const FSlot kSlots[] = {
	{0, {TEXT("armor0")}}, {1, {TEXT("armor1")}}, {2, {TEXT("armor4")}}, {3, {TEXT("armor2")}}, {4, {TEXT("armor3")}}, {5, {TEXT("armor6"), TEXT("armor9"), TEXT("cloth6")}},
	{6, {TEXT("armor7"), TEXT("armor10"), TEXT("cloth5")}}, {7, {TEXT("armor5"), TEXT("cloth1")}}, {8, {TEXT("cloth2")}}, {9, {TEXT("cloth0")}}, {10, {TEXT("cloth7")}}, {11, {TEXT("cloth4")}},
	{12, {TEXT("cloth8")}}, {13, {TEXT("cloth8b")}}, {14, {TEXT("cloth9")}}, {15, {TEXT("cloth3")}}, {16, {TEXT("weapon")}}, {17, {TEXT("armor8")}}, {18, {TEXT("ammo")}}};

// Keys by the numbers of the layer (those of USB keyboards), and what they write.
int32 CodeOf(const FKey& K)
{
	static TMap<FName, int32> Codes;
	if (Codes.IsEmpty())
	{
		const auto Add = [](const FKey& Of, int32 N) { Codes.Add(Of.GetFName(), N); };
		const FKey Letters[] = {EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P,
			EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z};
		for (int32 I = 0; I < 26; ++I) Add(Letters[I], 4 + I);
		const FKey Row[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero, EKeys::Enter, EKeys::Escape,
			EKeys::BackSpace, EKeys::Tab, EKeys::SpaceBar, EKeys::Hyphen, EKeys::Equals, EKeys::LeftBracket, EKeys::RightBracket, EKeys::Backslash};
		for (int32 I = 0; I < UE_ARRAY_COUNT(Row); ++I) Add(Row[I], 30 + I);
		const FKey More[] = {EKeys::Semicolon, EKeys::Apostrophe, EKeys::Tilde, EKeys::Comma, EKeys::Period, EKeys::Slash, EKeys::CapsLock, EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5,
			EKeys::F6, EKeys::F7, EKeys::F8, EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12};
		for (int32 I = 0; I < UE_ARRAY_COUNT(More); ++I) Add(More[I], 51 + I);
		const FKey Far[] = {EKeys::ScrollLock, EKeys::Pause, EKeys::Insert, EKeys::Home, EKeys::PageUp, EKeys::Delete, EKeys::End, EKeys::PageDown, EKeys::Right, EKeys::Left, EKeys::Down,
			EKeys::Up, EKeys::NumLock, EKeys::Divide, EKeys::Multiply, EKeys::Subtract, EKeys::Add};
		for (int32 I = 0; I < UE_ARRAY_COUNT(Far); ++I) Add(Far[I], 71 + I);
		const FKey Pad[] = {EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine,
			EKeys::NumPadZero, EKeys::Decimal};
		for (int32 I = 0; I < UE_ARRAY_COUNT(Pad); ++I) Add(Pad[I], 89 + I);
		const FKey Side[] = {EKeys::LeftControl, EKeys::LeftShift, EKeys::LeftAlt, EKeys::LeftCommand, EKeys::RightControl, EKeys::RightShift, EKeys::RightAlt, EKeys::RightCommand};
		for (int32 I = 0; I < UE_ARRAY_COUNT(Side); ++I) Add(Side[I], 224 + I);
	}
	const int32* N = Codes.Find(K.GetFName());
	return N ? *N : 0;
}
// "pad3" for the controller's buttons, "mouse1" for the mouse's.
FString ButtonOf(const FKey& K)
{
	const FKey Pad[] = {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_Special_Left, EKeys::Invalid,
		EKeys::Gamepad_Special_Right, EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_DPad_Up,
		EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Pad); ++I) if (K == Pad[I]) return FString::Printf(TEXT("pad%d"), I);
	const FKey Mouse[] = {EKeys::LeftMouseButton, EKeys::MiddleMouseButton, EKeys::RightMouseButton, EKeys::ThumbMouseButton, EKeys::ThumbMouseButton2};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Mouse); ++I) if (K == Mouse[I]) return FString::Printf(TEXT("mouse%d"), I + 1);
	return FString();
}
// Our names of what a key does, and OpenMW's.
const TPair<const TCHAR*, const TCHAR*> kActions[] = {{TEXT("Activate"), TEXT("Activate")}, {TEXT("Jump"), TEXT("Jump")}, {TEXT("Run"), TEXT("Run")}, {TEXT("Always run"), TEXT("AlwaysRun")},
	{TEXT("Sneak"), TEXT("Sneak")}, {TEXT("Attack"), TEXT("Use")}, {TEXT("Ready weapon"), TEXT("ToggleWeapon")}, {TEXT("Cast"), TEXT("ToggleSpell")}, {TEXT("Inventory"), TEXT("Inventory")},
	{TEXT("Journal"), TEXT("Journal")}, {TEXT("Rest"), TEXT("Rest")}, {TEXT("Game menu"), TEXT("GameMenu")}, {TEXT("Quick save"), TEXT("QuickSave")}, {TEXT("Quick load"), TEXT("QuickLoad")},
	{TEXT("View"), TEXT("TogglePOV")}, {TEXT("Next weapon"), TEXT("CycleWeaponRight")}, {TEXT("Previous weapon"), TEXT("CycleWeaponLeft")}, {TEXT("Next spell"), TEXT("CycleSpellRight")},
	{TEXT("Previous spell"), TEXT("CycleSpellLeft")}, {TEXT("Hide the display"), TEXT("ToggleHUD")}, {TEXT("Forward"), TEXT("MoveForward")}, {TEXT("Back"), TEXT("MoveBackward")},
	{TEXT("Left"), TEXT("MoveLeft")}, {TEXT("Right"), TEXT("MoveRight")}, {TEXT("Quick key 1"), TEXT("QuickKey1")}, {TEXT("Quick key 2"), TEXT("QuickKey2")}, {TEXT("Quick key 3"), TEXT("QuickKey3")},
	{TEXT("Quick key 4"), TEXT("QuickKey4")}, {TEXT("Quick key 5"), TEXT("QuickKey5")}, {TEXT("Quick key 6"), TEXT("QuickKey6")}, {TEXT("Quick key 7"), TEXT("QuickKey7")},
	{TEXT("Quick key 8"), TEXT("QuickKey8")}, {TEXT("Quick key 9"), TEXT("QuickKey9")}, {TEXT("Pad jump"), TEXT("Jump")}, {TEXT("Pad attack"), TEXT("Use")}, {TEXT("Pad ready weapon"), TEXT("ToggleWeapon")},
	{TEXT("Pad cast"), TEXT("ToggleSpell")}, {TEXT("Pad use"), TEXT("Activate")}, {TEXT("Pad sneak"), TEXT("Sneak")}};

class FLuaInput : public IInputProcessor
{
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	void Note(const FKey& K, bool bDown)
	{
		if (!Lua.bRuns || Lua.Keys.Num() > 200) return;
		FKeyPress P;
		P.bDown = bDown;
		P.Code = CodeOf(K);
		if (!P.Code) { P.Key = ButtonOf(K); if (P.Key.IsEmpty()) return; }
		else if (P.Code >= 4 && P.Code <= 29) P.Symbol = FString::Chr(TCHAR('a' + P.Code - 4));
		else if (P.Code >= 30 && P.Code <= 39) P.Symbol = FString::Chr(P.Code == 39 ? TCHAR('0') : TCHAR('1' + P.Code - 30));
		else if (const FString D = K.GetDisplayName(false).ToString(); D.Len() == 1) P.Symbol = D;
		Lua.Keys.Add(MoveTemp(P));
		if (bDown)
			for (const auto& [Ours, Theirs] : kActions) if (AshOptions::Key(Ours) == K) Lua.Actions.Add(Theirs);
	}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& E) override { if (!E.IsRepeat()) Note(E.GetKey(), true); return false; }
	virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent& E) override { Note(E.GetKey(), false); return false; }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& E) override { Note(E.GetEffectingButton(), true); return false; }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent& E, const FPointerEvent*) override { if (Lua.bRuns && Lua.Told.Num() < 200) Lua.Told.Add(FMods::FTold{"wheel", Values{double(E.GetWheelDelta())}}); return false; }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent& E) override { Note(E.GetEffectingButton(), false); return false; }
};

// ---- The game, as it is asked ----------------------------------------------------------------------------------

struct FAsked
{
	UGameInstance* GI;
	UWorld* W;
	UAshScriptSubsystem* Sc;
	UAshInventorySubsystem* Inv;
	UAshCombatSubsystem* Cb;
	UAshReferenceState* Kept;
	const ash::esm::WorldDatabase* Db;
	APawn* Me;

	explicit FAsked(UGameInstance* In) : GI(In)
	{
		W = GI ? GI->GetWorld() : nullptr;
		Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
		Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
		Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
		Kept = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
		Db = Sc ? Sc->World() : nullptr;
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		Me = PC ? PC->GetPawn() : nullptr;
	}
	static bool IsMe(const FString& Key) { return Key == TEXT("player"); }
	UAshReferenceComponent* Ref(const FString& Key) const { const auto* R = Lua.Things.Find(Key); return R && R->IsValid() ? R->Get() : nullptr; }
	AActor* Body(const FString& Key) const { if (IsMe(Key)) return Me; UAshReferenceComponent* R = Ref(Key); return R ? R->GetOwner() : nullptr; }
	UAshCombatComponent* Fighter(const FString& Key) const { AActor* A = IsMe(Key) ? nullptr : Body(Key); return A ? A->FindComponentByClass<UAshCombatComponent>() : nullptr; }
	ash::items::Inventory* Bag(const FString& Key) const
	{
		if (!Inv) return nullptr;
		if (IsMe(Key)) return &Inv->PlayerInventory();
		const UAshReferenceComponent* R = Ref(Key);
		return R ? &Inv->InventoryOf(R) : nullptr;
	}
	FString Kind(const FString& Key) const
	{
		if (IsMe(Key)) return TEXT("Player");
		const UAshReferenceComponent* R = Ref(Key);
		if (!R) return FString();
		if (const UAshCombatComponent* C = Fighter(Key)) return C->bCreature ? TEXT("Creature") : TEXT("NPC");
		const BaseObject* B = Db->findBase(U(R->BaseId.ToString()));
		const TCHAR* N = B ? KindName(B->type) : nullptr;
		return N ? N : TEXT("Static");
	}
	FString Worn(const FString& Key, int32 Slot) const
	{
		for (const FSlot& S : kSlots)
		{
			if (S.Number != Slot) continue;
			if (IsMe(Key))
			{
				if (Slot == 17 && !Inv->LitLight().IsEmpty()) return Inv->LitLight();
				for (const TCHAR* Ours : S.Ours) if (const FString* Id = Ours ? Inv->Equipped.Find(Ours) : nullptr; Id && Inv->PlayerInventory().have(U(*Id)) > 0) return *Id;
				return FString();
			}
			UAshCombatComponent* C = Fighter(Key);
			if (!C || C->bCreature) return FString();
			if (Slot == 16) return C->WeaponId();
			for (const FString& Id : AshOutfit(*Ref(Key)))
				if (const BaseObject* B = Inv->ItemRecord(Id); B && B->wearable)
				{
					const FString Is = FString::Printf(TEXT("%s%d"), B->wearable->armor ? TEXT("armor") : TEXT("cloth"), B->wearable->type);
					for (const TCHAR* Ours : S.Ours) if (Ours && Is == Ours) return Id;
				}
			return FString();
		}
		return FString();
	}
};

// "restoremagicka" and its like: the name of the setting without its first word.
FString EffectId(int32 Index) { return L(ash::magic::effectName(Index)).ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT("")); }

void AddEffects(const std::vector<ash::esm::MagicEffect>& Of, Values& Out)
{
	FString T;
	for (const ash::esm::MagicEffect& E : Of)
		T += FString::Printf(TEXT("%s|%s|%s|%d|%d|%d|%d|%d\n"), *EffectId(int32(E.effect)), E.attribute >= 0 ? *L(ash::character::attributeName(E.attribute)).ToLower() : TEXT(""),
			E.skill >= 0 ? *L(ash::character::skillName(E.skill)).ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT("")) : TEXT(""), E.range, E.area, E.duration, E.magnitudeMin, E.magnitudeMax);
	Out.push_back("effects");
	Out.push_back(U(T));
}

FString SkillId(int32 Skill) { return L(ash::character::skillName(Skill)).ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT("")); }
int32 SkillNumber(const FString& Id) { for (int32 I = 0; I < ash::character::kSkillCount; ++I) if (SkillId(I) == Id) return I; return -1; }

void Fields(const FAsked& G, const FString& Kind, const std::string& Id, Values& Out)
{
	const auto Put = [&Out](const char* Name, Value V) { Out.push_back(Name); Out.push_back(std::move(V)); };
	if (Kind == TEXT("Spell"))
	{
		if (const ash::esm::SpellData* S = G.Db->findSpell(Id)) { Put("name", Words(S->name)); Put("type", S->type); Put("cost", S->cost); AddEffects(S->effects, Out); }
		return;
	}
	if (Kind == TEXT("Enchantment"))
	{
		if (const ash::esm::EnchantmentData* E = G.Db->findEnchantment(Id)) { Put("type", int(E->type)); Put("cost", int(E->cost)); Put("charge", int(E->charge)); AddEffects(E->effects, Out); }
		return;
	}
	// A name that begins with @ holds a list, a line each; with #, lines of name|number.
	static const char* Arts[] = {"combat", "magic", "stealth"};
	const auto Attributes = [](const int32_t* Of, int32 Many) { FString S; for (int32 I = 0; I < Many; ++I) if (Of[I] >= 0) S += L(ash::character::attributeName(Of[I])).ToLower() + TEXT("\n"); return U(S); };
	const auto Skills = [](const auto& Of) { FString S; for (const int32_t K : Of) if (K >= 0) S += SkillId(K) + TEXT("\n"); return U(S); };
	if (Kind == TEXT("Faction"))
	{
		const ash::esm::FactionData* F = G.Db->findFaction(Id);
		if (!F) return;
		Put("name", F->name); Put("hidden", (F->flags & 1) != 0); Put("@attributes", Attributes(F->attributes, 2)); Put("@skills", Skills(F->skills));
		FString Ranks, Feels;
		for (const ash::esm::FactionRank& K : F->ranks) Ranks += FString::Printf(TEXT("%s|%d|%d|%d|%d|%d\n"), *L(K.name), K.attribute[0], K.attribute[1], K.skill[0], K.skill[1], K.reputation);
		for (const ash::esm::FactionReaction& K : F->reactions) Feels += L(K.faction).ToLower() + FString::Printf(TEXT("|%d\n"), K.reaction);
		Put("ranks", U(Ranks)); Put("#reactions", U(Feels));
		return;
	}
	if (Kind == TEXT("Class"))
	{
		const auto It = G.Db->classes().find(Id);
		if (It == G.Db->classes().end()) return;
		const ash::esm::ClassData& C = It->second;
		Put("name", C.name); Put("description", C.description); Put("isPlayable", C.playable != 0); Put("specialization", Arts[FMath::Clamp(C.specialization, 0, 2)]);
		Put("@attributes", Attributes(C.attributes, 2)); Put("@majorSkills", Skills(C.majorSkills())); Put("@minorSkills", Skills(C.minorSkills()));
		return;
	}
	if (Kind == TEXT("Race"))
	{
		const ash::esm::RaceData* K = G.Db->findRace(Id);
		if (!K) return;
		FString Better, Spells;
		for (const auto& [Skill, By] : K->skillBonuses) Better += SkillId(Skill) + FString::Printf(TEXT("|%d\n"), By);
		for (const std::string& S : K->spells) Spells += L(S).ToLower() + TEXT("\n");
		Put("name", K->name); Put("description", K->description); Put("isPlayable", (K->flags & 1) != 0); Put("isBeast", (K->flags & 2) != 0); Put("#skills", U(Better)); Put("@spells", U(Spells));
		return;
	}
	if (Kind == TEXT("Region"))
	{
		const ash::esm::Region* K = G.Db->findRegion(Id);
		if (!K) return;
		Put("name", K->name); Put("sleepList", ash::esm::toLowerAscii(K->sleepCreature));
		FString Chances;
		for (size_t I = 0; I < K->weatherChances.size(); ++I) Chances += FString::Printf(TEXT("%d|%d\n"), int32(I), K->weatherChances[I]);
		Put("#weatherProbabilities", U(Chances));
		return;
	}
	if (Kind == TEXT("Skill"))
	{
		const int32 I = SkillNumber(L(Id));
		if (I < 0 || size_t(I) >= G.Db->skills().size()) return;
		const ash::esm::SkillData& K = G.Db->skills()[size_t(I)];
		Put("name", ash::character::skillName(I)); Put("description", K.description); Put("attribute", U(L(ash::character::attributeName(K.attribute)).ToLower())); Put("specialization", Arts[FMath::Clamp(K.specialization, 0, 2)]);
		FString Gain;
		for (int32 J = 0; J < 4; ++J) Gain += FString::Printf(TEXT("%d|%g\n"), J + 1, K.useValues[J]);
		Put("#skillGain", U(Gain));
		return;
	}
	if (Kind == TEXT("Attribute"))
	{
		for (int32 I = 0; I < ash::character::AttributeCount; ++I)
			if (L(ash::character::attributeName(I)).ToLower() == L(Id)) { Put("name", ash::character::attributeName(I)); return; }
		return;
	}
	const BaseObject* B = G.Db->findBase(Id);
	const TCHAR* Is = B ? KindName(B->type) : nullptr;
	if (!Is || Kind != Is) return;
	Put("name", Words(B->name));
	Put("model", B->model.empty() ? std::string() : "meshes/" + U(L(B->model).Replace(TEXT("\\"), TEXT("/")).ToLower()));
	if (!B->icon.empty()) Put("icon", "icons/" + U(L(B->icon).Replace(TEXT("\\"), TEXT("/")).ToLower()));
	if (!B->script.empty()) Put("mwscript", ash::esm::toLowerAscii(B->script));
	if (B->item)
	{
		Put("weight", double(B->item->weight));
		Put("value", B->item->value);
		if (!B->item->enchantment.empty()) Put("enchant", ash::esm::toLowerAscii(B->item->enchantment));
		if (B->weapon || B->wearable || B->book) Put("enchantCapacity", double(B->item->enchantPoints) / 10.0);
		if (B->weapon || B->wearable) Put("health", B->item->health);
		if (B->type == BaseType::Lockpick || B->type == BaseType::Probe || B->type == BaseType::RepairItem) { Put("maxCondition", B->item->uses); Put("quality", double(B->item->quality)); }
		if (B->type == BaseType::Apparatus) Put("quality", double(B->item->quality));
	}
	if (B->weapon)
	{
		const ash::esm::WeaponData& W = *B->weapon;
		Put("type", int(W.type)); Put("speed", double(W.speed)); Put("reach", double(W.reach));
		Put("chopMinDamage", int(W.chop[0])); Put("chopMaxDamage", int(W.chop[1])); Put("slashMinDamage", int(W.slash[0])); Put("slashMaxDamage", int(W.slash[1]));
		Put("thrustMinDamage", int(W.thrust[0])); Put("thrustMaxDamage", int(W.thrust[1]));
		Put("isMagical", (W.flags & ash::esm::kWeaponIgnoreResist) != 0); Put("isSilver", (W.flags & ash::esm::kWeaponSilver) != 0);
	}
	if (B->wearable) { Put("type", B->wearable->type); if (B->wearable->armor) Put("baseArmor", B->wearable->armorRating); }
	if (B->light)
	{
		const ash::esm::LightData& Li = *B->light;
		if (!B->item) { Put("weight", double(Li.weight)); Put("value", Li.value); }
		Put("duration", Li.time); Put("radius", Li.radius); Put("colorR", Li.r / 255.0); Put("colorG", Li.g / 255.0); Put("colorB", Li.b / 255.0);
		const TPair<uint32, const char*> Flags[] = {{0x1, "isDynamic"}, {0x2, "isCarriable"}, {0x4, "isNegative"}, {0x8, "isFlicker"}, {0x10, "isFire"}, {0x20, "isOffByDefault"}, {0x40, "isFlickerSlow"}, {0x80, "isPulse"}, {0x100, "isPulseSlow"}};
		for (const auto& [Bit, Name] : Flags) Put(Name, (Li.flags & Bit) != 0);
	}
	if (B->book) { Put("isScroll", B->book->scroll); Put("text", Words(B->book->text)); if (B->book->skill >= 0) Put("skill", U(L(ash::character::skillName(B->book->skill)).ToLower().Replace(TEXT(" "), TEXT("")))); }
	if (B->potion) AddEffects(B->potion->effects, Out);
	if (B->apparatusType) Put("type", *B->apparatusType);
	if (B->misc) Put("isKey", (B->misc->flags & ash::esm::kMiscKey) != 0);
	if (B->container) { Put("weight", double(B->container->capacity)); Put("isOrganic", (B->container->flags & ash::esm::kContainerOrganic) != 0); }
	if (B->actor)
	{
		Put("race", ash::esm::toLowerAscii(B->actor->race)); Put("class", ash::esm::toLowerAscii(B->actor->cls)); Put("isMale", (B->actor->flags & ash::esm::kNpcFemale) == 0);
		if (!B->actor->faction.empty()) Put("primaryFaction", ash::esm::toLowerAscii(B->actor->faction));
	}
}

FString StorePath(const FString& Which) { return FPaths::ProjectSavedDir() / TEXT("Mods/OpenMW") / (Which == TEXT("global") ? TEXT("global.txt") : TEXT("player.txt")); }
bool TestRun() { FString S; return FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), S); }
TMap<FString, FString> TestStore;  // tests leave the player's own alone

void Do(const FAsked& G, const Values& In);

void Answer(std::string_view What, const Values& In, Values& Out)
{
	const FAsked G(Lua.GI.Get());
	const FString Q(int32(What.size()), UTF8_TO_TCHAR(std::string(What).c_str()));
	const auto T = [&In](size_t I) { return I < In.size() ? L(In[I].text) : FString(); };
	const auto N = [&In](size_t I) { return I < In.size() ? In[I].number : 0.0; };
	const auto Put = [&Out](Value V) { Out.push_back(std::move(V)); };
	const auto Text = [&Out](const FString& S) { Out.push_back(U(S)); };
	if (Lua.Trace > 0 && Q != TEXT("gametime") && Q != TEXT("log"))
	{
		--Lua.Trace;
		FString Said = Q;
		for (const Value& V : In) Said += V.isText() ? TEXT(" '") + L(V.text).Left(Q == TEXT("keep") ? 4000 : 60) + TEXT("'") : V.isNumber() ? FString::Printf(TEXT(" %g"), V.number) : V.given() ? (V.yes ? TEXT(" yes") : TEXT(" no")) : TEXT(" nil");
		UE_LOG(LogAshLua, Display, TEXT("? %s"), *Said);
	}
	if (Q == TEXT("log"))
	{
		Lua.Printed.Add(T(1));
		if (Lua.Printed.Num() > 200) Lua.Printed.RemoveAt(0, 100);
		if (T(0) == TEXT("error")) { UE_LOG(LogAshLua, Warning, TEXT("%s"), *T(1)); } else { UE_LOG(LogAshLua, Display, TEXT("%s"), *T(1)); }
		return;
	}
	if (Q == TEXT("off"))
	{
		Lua.Off.Add(T(0), T(1));
		UE_LOG(LogAshLua, Warning, TEXT("%s is switched off: %s"), *T(0), *T(1));
		if (UAshMessageSubsystem* M = G.GI ? G.GI->GetSubsystem<UAshMessageSubsystem>() : nullptr) M->Show(FString::Printf(TEXT("A part of a mod was switched off: %s. The page of plugins says why."), *FPaths::GetBaseFilename(T(0))));
		return;
	}
	if (Q == TEXT("read") || Q == TEXT("exists"))
	{
		const UAshDataSubsystem* Data = G.GI ? G.GI->GetSubsystem<UAshDataSubsystem>() : nullptr;
		if (!Data || T(0).Contains(TEXT("..")) || !Data->Files().exists(In[0].text, true)) { if (Q == TEXT("exists")) Put(false); return; }
		if (Q == TEXT("exists")) { Put(true); return; }
		std::vector<uint8_t> Bytes;
		std::string Err;
		if (Data->Files().read(In[0].text, Bytes, Err, true)) Put(std::string(Bytes.begin() + (Bytes.size() > 2 && Bytes[0] == 0xEF && Bytes[1] == 0xBB ? 3 : 0), Bytes.end()));
		return;
	}
	if (Q == TEXT("kept"))
	{
		FString S;
		if (TestRun()) { S = TestStore.FindRef(T(0)); Text(S); return; }
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *StorePath(T(0)), FILEREAD_Silent)) Put(std::string(reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())));
		return;
	}
	if (Q == TEXT("keep"))
	{
		if (TestRun()) { TestStore.Add(T(0), T(1)); return; }
		if (In[1].text.size() > size_t(16) << 20) { UE_LOG(LogAshLua, Warning, TEXT("What mods keep is too much: not written")); return; }
		FFileHelper::SaveArrayToFile(TArrayView<const uint8>(reinterpret_cast<const uint8*>(In[1].text.data()), int32(In[1].text.size())), *StorePath(T(0)));
		return;
	}
	if (Q == TEXT("files")) { FString S; for (const FString& M : UAshDataSubsystem::Masters()) S += M + TEXT("\n"); for (const AshMods::FActive& A : AshMods::Active()) if (A.Slot) S += A.Name + TEXT("\n"); Text(S); return; }
	if (Q == TEXT("message")) { if (UAshMessageSubsystem* M = G.GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(T(0)); return; }
	if (!G.GI || !G.W || !G.Db || !G.Inv || !G.Cb || !G.Kept) return;
	const UAshClockSubsystem* Clock = G.GI->GetSubsystem<UAshClockSubsystem>();
	if (Q == TEXT("gametime")) { Put(Clock ? (Clock->GetDay() * 24.0 + Clock->GetHour()) * 3600.0 : 0.0); return; }
	if (Q == TEXT("timescale")) { Put(Clock ? double(Clock->TimeScale) : 30.0); return; }
	if (Q == TEXT("gmst"))
	{
		const std::string& Name = In[0].text;
		const char First = Name.empty() ? 0 : char(FCharAnsi::ToLower(Name[0]));
		if (First == 's') Put(Words(G.Db->gameString(Name, "")));
		else if (First == 'i') Put(int(G.Db->gameInt(Name, 0)));
		else if (First == 'f') Put(double(G.Db->gameFloat(Name, 0.f)));
		return;
	}
	if (Q == TEXT("global")) { const auto It = G.Sc->GlobalValues().find(In[0].text); if (It != G.Sc->GlobalValues().end()) Put(It->second); return; }
	if (Q == TEXT("fields")) { Fields(G, T(0), In[1].text, Out); return; }
	if (Q == TEXT("kind")) { if (const BaseObject* B = G.Inv->ItemRecord(T(0))) if (const TCHAR* K = KindName(B->type)) Text(K); return; }
	if (Q == TEXT("ids"))
	{
		FString S;
		if (T(0) == TEXT("Spell")) { for (const auto& [Id, Of] : G.Db->spells()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Enchantment")) { for (const auto& [Id, Of] : G.Db->enchantments()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Faction")) { for (const auto& [Id, Of] : G.Db->factions()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Class")) { for (const auto& [Id, Of] : G.Db->classes()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Race")) { for (const auto& [Id, Of] : G.Db->races()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Region")) { for (const auto& [Id, Of] : G.Db->regions()) S += L(Id) + TEXT("\n"); }
		else if (T(0) == TEXT("Skill")) { for (int32 I = 0; I < ash::character::kSkillCount; ++I) S += SkillId(I) + TEXT("\n"); }
		else if (T(0) == TEXT("Attribute")) { for (int32 I = 0; I < ash::character::AttributeCount; ++I) S += L(ash::character::attributeName(I)).ToLower() + TEXT("\n"); }
		else for (const auto& [Id, B] : G.Db->baseObjects()) if (const TCHAR* K = KindName(B.type); K && T(0) == K) S += L(Id) + TEXT("\n");
		Text(S);
		return;
	}
	if (Q == TEXT("kindof")) { if (const FString K = G.Kind(T(0)); !K.IsEmpty()) Text(K); return; }
	if (Q == TEXT("bag")) { FString S; if (const ash::items::Inventory* B = G.Bag(T(0))) for (const ash::items::ItemStack& I : B->stacks()) S += L(I.id) + TEXT("\n"); Text(S); return; }
	if (Q == TEXT("count"))
	{
		const ash::items::Inventory* B = G.Bag(T(0));
		Put(!B ? 0 : ash::items::isSingle(In[1].text) ? int(B->have(In[1].text)) : int(B->count(In[1].text)));
		return;
	}
	if (Q == TEXT("worn")) { if (const FString Id = G.Worn(T(0), int32(N(1))); !Id.IsEmpty()) Text(Id.ToLower()); return; }
	if (Q == TEXT("valid")) { Put(G.Body(T(0)) != nullptr); return; }
	if (Q == TEXT("record")) { if (FAsked::IsMe(T(0))) Put("player"); else if (const UAshReferenceComponent* R = G.Ref(T(0))) Text(R->BaseId.ToString().ToLower()); return; }
	if (Q == TEXT("amount")) { const UAshReferenceComponent* R = G.Ref(T(0)); Put(R ? R->Count : 1); return; }
	if (Q == TEXT("enabled")) { const UAshReferenceComponent* R = G.Ref(T(0)); Put(!R || !R->IsDisabled()); return; }
	if (Q == TEXT("position") || Q == TEXT("started"))
	{
		const AActor* A = G.Body(T(0));
		const UAshReferenceComponent* R = G.Ref(T(0));
		FVector At = A ? (Q == TEXT("started") && R ? R->PlacedAt.GetLocation() : A->GetActorLocation()) : FVector::ZeroVector;
		if (A == G.Me && G.Me) At.Z -= G.Me->GetDefaultHalfHeight();
		const double Unit = AshConvert::DefaultUnitScale;
		Put(At.X / Unit); Put(-At.Y / Unit); Put(At.Z / Unit);
		return;
	}
	if (Q == TEXT("rotation"))
	{
		const AActor* A = G.Body(T(0));
		if (A && A == G.Me)
		{
			const FRotator C = G.Me->GetControlRotation();
			Put(-FMath::DegreesToRadians(FRotator::NormalizeAxis(C.Pitch))); Put(0.0); Put(FMath::DegreesToRadians(FRotator::NormalizeAxis(C.Yaw + 90.0)));
		}
		else if (A && G.Fighter(T(0))) { Put(0.0); Put(0.0); Put(FMath::DegreesToRadians(FRotator::NormalizeAxis(A->GetActorRotation().Yaw))); }
		else if (const UAshReferenceComponent* R = G.Ref(T(0))) { Put(FMath::DegreesToRadians(R->Angles.X)); Put(FMath::DegreesToRadians(R->Angles.Y)); Put(FMath::DegreesToRadians(R->Angles.Z)); }
		return;
	}
	if (Q == TEXT("scale")) { const AActor* A = G.Body(T(0)); Put(A && A != G.Me ? double(A->GetActorScale3D().Z) : 1.0); return; }
	if (Q == TEXT("cellof"))
	{
		const AActor* A = G.Body(T(0));
		const UAshReferenceComponent* R = G.Ref(T(0));
		FString Room;
		if (!FAshCellBuilder::IsExteriorUrl(G.W)) Room = G.Sc->CurrentCellName().ToLower();
		if (Room.IsEmpty() && A) Room = FString::Printf(TEXT("%d,%d"), FMath::FloorToInt32(A->GetActorLocation().X / (8192.0 * AshConvert::DefaultUnitScale)), FMath::FloorToInt32(-A->GetActorLocation().Y / (8192.0 * AshConvert::DefaultUnitScale)));
		else if (!Room.IsEmpty() && R && !R->Cell.Contains(TEXT("#")) && G.Db->findInterior(U(R->Cell))) Room = R->Cell.ToLower();
		if (!Room.IsEmpty()) Text(Room);
		return;
	}
	if (Q == TEXT("cell") || Q == TEXT("cellname") || Q == TEXT("findcell"))
	{
		int32 X = 0, Y = 0;
		FString A, B;
		const bool bLand = T(0).Split(TEXT(","), &A, &B) && A.TrimStartAndEnd().IsNumeric() && B.TrimStartAndEnd().IsNumeric();
		if (bLand) { X = FCString::Atoi(*A); Y = FCString::Atoi(*B); }
		const ash::esm::MergedCell* C = bLand ? G.Db->findExterior(X, Y) : G.Db->findInterior(In[0].text);
		if (Q == TEXT("findcell")) { if (C) Put(In[0].text); return; }
		if (Q == TEXT("cellname")) { Put(C ? Words(C->header.name) : std::string()); return; }
		Put(bLand); Put(X); Put(Y);
		Put(bLand || (C && (C->header.flags & 0x80))); Put(bLand || (C && (C->header.flags & 0x2)));
		Put(C && !C->header.region.empty() ? Value(ash::esm::toLowerAscii(C->header.region)) : Value());
		return;
	}
	if (Q == TEXT("near"))
	{
		FString S;
		const FString K = T(0);
		if (K == TEXT("actors")) S = TEXT("player\n");
		for (const auto& [Key, R] : Lua.Things)
		{
			if (!R.IsValid() || R->IsDisabled()) continue;
			const FString Is = G.Kind(Key);
			const bool bActor = Is == TEXT("NPC") || Is == TEXT("Creature");
			if (K == TEXT("actors") ? bActor : K == TEXT("doors") ? Is == TEXT("Door") : K == TEXT("containers") ? Is == TEXT("Container") : K == TEXT("activators") ? Is == TEXT("Activator")
				: !bActor && Is != TEXT("Door") && Is != TEXT("Container") && Is != TEXT("Activator") && Is != TEXT("Static")) S += Key + TEXT("\n");
		}
		Text(S);
		return;
	}
	if (Q == TEXT("here"))
	{
		FString S;
		for (const auto& [Key, R] : Lua.Things)
			if (R.IsValid() && (In.size() < 2 || !In[1].given() || G.Kind(Key) == T(1)))
			{
				Values Of;
				Answer("cellof", {U(Key)}, Of);
				if (!Of.empty() && Of[0].text == In[0].text) S += Key + TEXT("\n");
			}
		Text(S);
		return;
	}
	if (Q == TEXT("stat"))
	{
		const FString Key = T(0), Name = T(1);
		const bool bPool = Name == TEXT("health") || Name == TEXT("magicka") || Name == TEXT("fatigue");
		UAshCombatComponent* C = G.Fighter(Key);
		if (!FAsked::IsMe(Key) && !C) { Put(0.0); Put(0.0); return; }
		if (bPool)
		{
			const ash::combat::Stats& S = C ? C->GetStats() : G.Cb->PlayerStats();
			Put(double(Name == TEXT("health") ? S.maxHealth : Name == TEXT("magicka") ? S.maxMagicka : S.maxFatigue));
			Put(double(Name == TEXT("health") ? S.health : Name == TEXT("magicka") ? S.magicka : S.fatigue));
			return;
		}
		if (Name == TEXT("reputation")) { const UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>(); Put(D ? double(D->Reputation) : 0.0); Put(D ? double(D->Reputation) : 0.0); return; }
		const double Now = AshStatFunction(*G.Sc, C ? C->GetOwner() : nullptr, TEXT("Get"), Name, 0.0);
		Put(Now); Put(Now);
		return;
	}
	if (Q == TEXT("setstat"))
	{
		const FString Key = T(0), Name = T(1), Field = T(2);
		UAshCombatComponent* C = G.Fighter(Key);
		if (!FAsked::IsMe(Key) && !C) return;
		const float V = float(N(3));
		if (Name == TEXT("health") || Name == TEXT("magicka") || Name == TEXT("fatigue"))
		{
			ash::combat::Stats& S = C ? C->GetStats() : G.Cb->PlayerStats();
			float& Cur = Name == TEXT("health") ? S.health : Name == TEXT("magicka") ? S.magicka : S.fatigue;
			float& Max = Name == TEXT("health") ? S.maxHealth : Name == TEXT("magicka") ? S.maxMagicka : S.maxFatigue;
			if (Field == TEXT("current"))
			{
				if (Name == TEXT("health") && V <= 0.f && Cur > 0.f) AshStatFunction(*G.Sc, C ? C->GetOwner() : nullptr, TEXT("Set"), Name, V);  // somebody dies of it
				else Cur = V;
			}
			else if (Field == TEXT("base")) AshStatFunction(*G.Sc, C ? C->GetOwner() : nullptr, TEXT("Mod"), Name, V - Max);
			return;
		}
		if (Field == TEXT("base") || Field == TEXT("current")) AshStatFunction(*G.Sc, C ? C->GetOwner() : nullptr, TEXT("Set"), Name, V);
		return;
	}
	if (Q == TEXT("effect"))
	{
		const UAshMagicSubsystem* Mg = G.GI->GetSubsystem<UAshMagicSubsystem>();
		static TMap<FString, int32> Numbers;
		if (Numbers.IsEmpty())
			for (const ash::esm::MagicEffectData& E : G.Db->magicEffects())
				if (E.index >= 0) Numbers.Add(EffectId(E.index), E.index);
		const int32* E = Numbers.Find(T(1));
		Put(E && Mg ? double(Mg->Total(*E, FAsked::IsMe(T(0)) ? nullptr : G.Ref(T(0)))) : 0.0);
		return;
	}
	if (Q == TEXT("dead")) { const UAshCombatComponent* C = G.Fighter(T(0)); Put(FAsked::IsMe(T(0)) ? G.Cb->IsPlayerDead() : C && C->IsDead()); return; }
	if (Q == TEXT("stance"))
	{
		const UAshCombatComponent* C = G.Fighter(T(0));
		Put(FAsked::IsMe(T(0)) ? (G.Cb->IsWeaponReady() ? 1 : 0) : C && C->IsFighting() ? 1 : 0);
		return;
	}
	if (Q == TEXT("canmove")) { const UAshCombatComponent* C = G.Fighter(T(0)); Put(FAsked::IsMe(T(0)) ? !G.Cb->IsPlayerDead() && !G.Cb->IsDown() : !C || !C->IsDead()); return; }
	if (Q == TEXT("onground")) { const ACharacter* C = Cast<ACharacter>(G.Body(T(0))); Put(!C || C->GetCharacterMovement()->IsMovingOnGround()); return; }
	if (Q == TEXT("swims")) { const AAshPlayerCharacter* C = Cast<AAshPlayerCharacter>(G.Body(T(0))); Put(C && C->IsSwimming()); return; }
	if (Q == TEXT("speed"))
	{
		const AActor* A = G.Body(T(0));
		const AAshPlayerCharacter* C = Cast<AAshPlayerCharacter>(A);
		Put((T(1) == TEXT("now") ? (A ? A->GetVelocity().Size2D() : 0.0) : C ? double(T(1) == TEXT("run") ? C->RunSpeed : C->WalkSpeed) : 150.0) / AshConvert::DefaultUnitScale);
		return;
	}
	if (Q == TEXT("itemdata"))
	{
		FString Rest = T(0), Holder, Id;
		if (Rest.RemoveFromStart(TEXT("item|")) && Rest.Split(TEXT("|"), &Holder, &Id))
		{
			if (const BaseObject* B = G.Inv->ItemRecord(Id); B && B->item && (B->item->health > 0 || B->item->uses > 0))
			{
				const double Most = B->item->health > 0 ? B->item->health : B->item->uses;
				const double Is = AshWear::Condition(G.GI, Id);
				Put(Is <= 1.0 && B->item->uses <= 0 ? Is * Most : Is);
			}
			else if (B && B->light) Put(B->light->time < 0 ? -1.0 : FMath::Max(0.0, double(B->light->time) - double(G.Inv->Burnt.FindRef(Id))));  // seconds it still burns
			else Put(Value());
			Put(Value());
			if (const ash::items::Inventory* B = G.Bag(Holder))
				for (const ash::items::ItemStack& S : B->stacks()) if (L(S.id) == Id && !S.state.soul.empty()) { Put(S.state.soul); break; }
		}
		return;
	}
	if (Q == TEXT("owner"))
	{
		if (const UAshReferenceComponent* R = G.Ref(T(0)))
		{
			Put(R->Owner.IsNone() ? Value() : Value(U(R->Owner.ToString().ToLower())));
			Put(R->Faction.IsNone() ? Value() : Value(U(R->Faction.ToString().ToLower())));
			Put(R->FactionRank);
		}
		return;
	}
	if (Q == TEXT("lock"))
	{
		const UAshReferenceComponent* R = G.Ref(T(0));
		const UAshDoorComponent* D = R ? R->GetOwner()->FindComponentByClass<UAshDoorComponent>() : nullptr;
		const int32* Changed = R ? G.Kept->Locks.Find(R->Key()) : nullptr;
		Put(!R ? 0 : Changed ? *Changed : D ? D->LockLevel : R->LockLevel);
		if (const FString Trap = D ? D->TrapSpell : R ? R->TrapSpell : FString(); !Trap.IsEmpty()) Text(Trap.ToLower());
		return;
	}
	if (Q == TEXT("leads")) { const UAshReferenceComponent* R = G.Ref(T(0)); if (const UAshDoorComponent* D = R ? R->GetOwner()->FindComponentByClass<UAshDoorComponent>() : nullptr; D && !D->DestCellName.IsEmpty())
		{
			Text(D->DestMap.IsEmpty() ? FString::Printf(TEXT("%d,%d"), D->DestGrid.X, D->DestGrid.Y) : D->DestCellName.ToLower());
			const double Unit = AshConvert::DefaultUnitScale;
			Put(D->DestLocation.X / Unit); Put(-D->DestLocation.Y / Unit); Put((D->DestLocation.Z - (G.Me ? G.Me->GetDefaultHalfHeight() : 0.0)) / Unit);
		}
		return;
	}
	if (Q == TEXT("armor"))  // which skill a piece of armour asks for, and how much it guards the player
	{
		const BaseObject* B = G.Inv->ItemRecord(T(0));
		if (!B || !B->wearable || !B->wearable->armor) return;
		const int32 Skill = ash::combat::armorSkill(*G.Db, *B);
		Put(Skill >= 0 ? Value(U(L(ash::character::skillName(Skill)).ToLower().Replace(TEXT(" "), TEXT("")))) : Value("unarmored"));
		const ash::combat::Stats& Mine = G.Cb->PlayerStats();
		Put(double(B->wearable->armorRating) * (Skill >= 0 ? Mine.skills[Skill] : 30) / FMath::Max(1, int32(G.Db->gameInt("iBaseArmorSkill", 30))));
		return;
	}
	if (Q == TEXT("guarded")) { std::vector<std::string> Ids; for (const FString& A : G.Inv->EquippedArmor()) Ids.push_back(U(A)); Put(double(ash::combat::armorRating(*G.Db, G.Cb->PlayerStats(), Ids))); return; }
	if (Q == TEXT("bounty")) { Put(G.Cb->Bounty); return; }
	if (Q == TEXT("born")) { const auto It = G.Sc->GlobalValues().find("chargenstate"); Put(It != G.Sc->GlobalValues().end() && It->second < 0.0); return; }
	if (Q == TEXT("quest")) { const int32* J = G.Sc->Journal.Find(T(0)); Put(J ? *J : 0); return; }
	if (Q == TEXT("opinion")) { UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>(); UAshReferenceComponent* R = G.Ref(T(0)); Put(D && R ? int(D->Disposition(R)) : 0); return; }
	if (Q == TEXT("rank"))
	{
		const UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>();
		const UAshReferenceComponent* Who = FAsked::IsMe(T(0)) ? nullptr : G.Ref(T(0));
		const BaseObject* B = Who ? G.Db->findBase(U(Who->BaseId.ToString())) : nullptr;
		if (!Who) { Put(D ? D->FactionRank(T(1)) + 1 : 0); Put(D ? int(D->Factions.reputation(In[1].text)) : 0); }
		else { Put(B && B->actor && ash::esm::toLowerAscii(B->actor->faction) == In[1].text ? int(B->actor->stats.rank) + 1 : 0); Put(0); }
		return;
	}
	if (Q == TEXT("need"))
	{
		const int32 Skill = SkillNumber(T(0));
		UAshCharacterSubsystem* Ch = G.GI->GetSubsystem<UAshCharacterSubsystem>();
		if (Skill >= 0 && Ch) Put(double(ash::combat::skillProgressNeeded(*G.Db, Ch->Pc(), Skill)));
		return;
	}
	if (Q == TEXT("order"))
	{
		const UAshCombatComponent* C = G.Fighter(T(0));
		const UAshWanderComponent* Wc = C ? C->GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr;
		const auto KeyOf = [&G](const AActor* A) { const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr; return A && A == G.Me ? Value("player") : R ? Value(U(R->Key())) : Value(); };
		static const char* Names[] = {"Wander", "Travel", "Escort", "Follow"};
		if (C && C->IsFighting()) { Put("Combat"); Put(KeyOf(C->GetTarget())); }
		else if (Wc) { Put(Names[FMath::Clamp(Wc->PackageCode(), 0, 3)]); Put(Wc->PackageCode() == 3 && Wc->Follows(G.Me) ? Value("player") : Value()); }
		else { Put(Value()); Put(Value()); }
		Put(C && C->IsFleeing());
		return;
	}
	if (Q == TEXT("weather")) { TActorIterator<AAshSky> Sky(G.W); Put(Sky ? int(Sky->GetWeather()) : Clock ? FMath::Max(0, Clock->SavedCurrent) : 0); return; }
	if (Q == TEXT("file")) { if (const FString File = AshMods::Named(T(0)); !File.IsEmpty()) Text(File.ToLower()); return; }
	if (Q == TEXT("control")) { const bool* On = Lua.Switches.Find(T(0)); Put(!On || *On); return; }
	if (Q == TEXT("controls")) return;  // what others press with their legs is not kept

	if (Q == TEXT("action"))
	{
		const APlayerController* PC = G.W->GetFirstPlayerController();
		bool bHeld = false;
		for (const auto& [Ours, Theirs] : kActions) if (T(0) == Theirs && PC) bHeld |= PC->IsInputKeyDown(AshOptions::Key(Ours));
		if (T(0) == TEXT("Sneak")) bHeld = G.Cb->bSneaking;
		Put(bHeld);
		return;
	}
	if (Q == TEXT("axis")) { const FVector2D A = N(0) < 2 ? AshPad::LeftStick() : AshPad::RightStick(); Put(N(0) >= 4 ? FMath::Max(0.0, double(N(0) == 5 ? AshPad::Triggers() : -AshPad::Triggers())) : int32(N(0)) % 2 ? -A.Y : A.X); return; }
	if (Q == TEXT("pad")) { Put(AshPad::Active()); return; }
	if (Q == TEXT("mode")) { if (G.Sc->IsMenuMode()) { const UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>(); Text(D && D->IsOpen() ? TEXT("Dialogue") : TEXT("Interface")); } return; }
	if (Q == TEXT("screen")) { const FVector2D S = GEngine && GEngine->GameViewport ? FVector2D(GEngine->GameViewport->Viewport->GetSizeXY()) : FVector2D(1920, 1080); Put(S.X); Put(S.Y); return; }
	if (Q == TEXT("camera"))
	{
		const APlayerController* PC = G.W->GetFirstPlayerController();
		if (!PC) return;
		FVector Eye;
		FRotator Way;
		PC->GetPlayerViewPoint(Eye, Way);
		if (T(0) == TEXT("yaw")) Put(FMath::DegreesToRadians(FRotator::NormalizeAxis(Way.Yaw + 90.0)));
		else if (T(0) == TEXT("pitch")) Put(-FMath::DegreesToRadians(FRotator::NormalizeAxis(Way.Pitch)));
		else if (T(0) == TEXT("view")) Put(FMath::DegreesToRadians(double(PC->PlayerCameraManager->GetFOVAngle())));
		else if (T(0) == TEXT("position")) { const double Unit = AshConvert::DefaultUnitScale; Put(Eye.X / Unit); Put(-Eye.Y / Unit); Put(Eye.Z / Unit); }
		else { const AAshPlayerCharacter* C = Cast<AAshPlayerCharacter>(G.Me); Put(C && C->SeenFromBehind() ? 2 : 1); }
		return;
	}
	if (Q == TEXT("ray"))
	{
		const double Unit = AshConvert::DefaultUnitScale;
		FHitResult H;
		FCollisionQueryParams P(SCENE_QUERY_STAT(AshLuaRay), false, G.Me);
		const FVector A(N(0) * Unit, -N(1) * Unit, N(2) * Unit), B(N(3) * Unit, -N(4) * Unit, N(5) * Unit);
		const bool bHit = G.W->LineTraceSingleByChannel(H, A, B, ECC_Visibility, P);
		Put(bHit);
		if (!bHit) return;
		Put(H.ImpactPoint.X / Unit); Put(-H.ImpactPoint.Y / Unit); Put(H.ImpactPoint.Z / Unit); Put(H.ImpactNormal.X); Put(-H.ImpactNormal.Y); Put(H.ImpactNormal.Z);
		if (const UAshReferenceComponent* R = H.GetActor() ? H.GetActor()->FindComponentByClass<UAshReferenceComponent>() : nullptr) Text(R->Key());
		return;
	}
	if (Q == TEXT("play")) { AshTone::Play(G.GI, *T(0)); return; }
	if (Q == TEXT("do")) { const TGuardValue<bool> Doing(Lua.bDoing, true); Do(G, In); return; }
	if (Q == TEXT("burden"))
	{
		// What is carried, and the most one can carry: the player's. Of others only the bag is known.
		const ash::items::Inventory* B = G.Bag(T(0));
		UAshCombatComponent* C = G.Fighter(T(0));
		const ash::combat::Stats& S = C ? C->GetStats() : G.Cb->PlayerStats();
		Put(B ? double(B->totalWeight(*G.Db)) : 0.0);
		Put(double(S.attributes[ash::character::Strength]) * double(G.Db->gameFloat("fEncumbranceStrMult", 5.f)));
		return;
	}
	if (Q == TEXT("spells") || Q == TEXT("spell"))
	{
		const UAshMagicSubsystem* Mg = G.GI->GetSubsystem<UAshMagicSubsystem>();
		if (!Mg) return;
		if (Q == TEXT("spell")) { if (FAsked::IsMe(T(0)) && !Mg->GetSelected().IsEmpty()) Text(Mg->GetSelected()); return; }
		FString S;
		if (FAsked::IsMe(T(0))) for (const FString& Id : Mg->KnownSpells()) S += Id.ToLower() + TEXT("\n");
		else if (const UAshReferenceComponent* Who = G.Ref(T(0))) if (const BaseObject* B = G.Db->findBase(U(Who->BaseId.ToString())); B && B->actor) for (const std::string& Id : B->actor->spells) S += L(Id).ToLower() + TEXT("\n");
		Text(S);
		return;
	}
	if (Q == TEXT("factions") || Q == TEXT("expelled"))
	{
		const UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>();
		if (FAsked::IsMe(T(0)))
		{
			if (Q == TEXT("expelled")) { Put(D && D->Factions.expelled(In[1].text)); return; }
			FString S;
			if (D) for (const auto& [Id, M] : D->Factions.book) if (M.rank >= 0) S += L(Id) + TEXT("\n");
			Text(S);
			return;
		}
		if (Q == TEXT("expelled")) { Put(false); return; }
		const UAshReferenceComponent* Who = G.Ref(T(0));
		const BaseObject* B = Who ? G.Db->findBase(U(Who->BaseId.ToString())) : nullptr;
		Text(B && B->actor ? L(ash::esm::toLowerAscii(B->actor->faction)) : FString());
		return;
	}
	if (Q == TEXT("werewolf")) { Put(AshWerewolf::Is(G.GI, FAsked::IsMe(T(0)) ? nullptr : G.Ref(T(0)))); return; }
	if (Q == TEXT("nosleep")) { const ash::esm::MergedCell* C = T(0).Contains(TEXT(",")) && !G.Db->findInterior(In[0].text) ? nullptr : G.Db->findInterior(In[0].text); Put(C && (C->header.flags & 0x4)); return; }
	// Told once: a question the layer asks and the game has no answer for would pass for "nothing" without a word.
	if (bool bHad = false; Lua.Unanswered.Add(Q, &bHad), !bHad) UE_LOG(LogAshLua, Warning, TEXT("A mod asks the game for '%s', which it does not answer yet"), *Q);
}

void RunLine(const FAsked& G, const FString& Line, UAshReferenceComponent* Of = nullptr)
{
	if (ash::script::Vm* Vm = G.Sc->GetVm()) Vm->runFragment(U(Line), ash::script::RefHandle{Of ? G.Sc->HandleFor(Of) : 1});
}

// What changes the world, after all scripts of the frame.
void Do(const FAsked& G, const Values& In)
{
	const auto T = [&In](size_t I) { return I < In.size() ? L(In[I].text) : FString(); };
	const auto N = [&In](size_t I) { return I < In.size() ? In[I].number : 0.0; };
	const FString Q = T(0), Key = T(1);
	if (Q == TEXT("wear"))
	{
		if (!FAsked::IsMe(Key)) { UE_LOG(LogAshLua, Display, TEXT("Others cannot be dressed by mods yet")); return; }
		TMap<int32, FString> Want;
		for (size_t I = 2; I + 1 < In.size(); I += 2) Want.Add(int32(In[I].number), T(I + 1).ToLower());
		// Off first, then on: what is put on makes room for itself.
		for (const FSlot& S : kSlots)
		{
			const FString Now = G.Worn(Key, S.Number).ToLower();
			const FString* To = Want.Find(S.Number);
			if (Now.IsEmpty() || (To && (*To == Now || L(std::string(ash::items::kindOf(U(Now)))) == *To))) continue;
			if (Now == G.Inv->LitLight().ToLower()) G.Inv->UseItem(Now); else G.Inv->Unequip(Now);
		}
		for (const FSlot& S : kSlots)
		{
			const FString* To = Want.Find(S.Number);
			const FString Now = G.Worn(Key, S.Number).ToLower();
			if (!To || To->IsEmpty() || *To == Now || (!Now.IsEmpty() && L(std::string(ash::items::kindOf(U(Now)))) == *To) || G.Inv->PlayerInventory().count(U(*To)) <= 0) continue;
			const BaseObject* B = G.Inv->ItemRecord(*To);
			if (B && B->light) G.Inv->UseItem(*To); else if (B) G.Inv->Equip(*To);
		}
		return;
	}
	if (Q == TEXT("use") || Q == TEXT("takeoff"))
	{
		FString Rest = Key, Holder = Key, Id = T(2);
		if (Q == TEXT("use") && !(Rest.RemoveFromStart(TEXT("item|")) && Rest.Split(TEXT("|"), &Holder, &Id))) return;
		if (!FAsked::IsMe(Holder) || Id.IsEmpty()) { UE_LOG(LogAshLua, Display, TEXT("Others cannot be made to use or take off things by mods yet")); return; }
		const bool bOn = G.Inv->InUse(Id);
		if (Q == TEXT("takeoff") ? bOn : !bOn) G.Inv->UseItem(Id);  // it is a switch for what is worn or held
		return;
	}
	if (Q == TEXT("setstance")) { if (FAsked::IsMe(Key) && (N(2) == 1.0) != G.Cb->IsWeaponReady()) G.Cb->ToggleWeapon(); return; }
	if (Q == TEXT("enable")) { if (UAshReferenceComponent* R = G.Ref(Key)) R->SetDisabled(!In[2].yes); return; }
	if (Q == TEXT("remove"))
	{
		FString Rest = Key, Holder, Id;
		if (Rest.RemoveFromStart(TEXT("item|")) && Rest.Split(TEXT("|"), &Holder, &Id)) { if (ash::items::Inventory* B = G.Bag(Holder)) { B->remove(U(Id), int32(N(2))); if (FAsked::IsMe(Holder)) G.Inv->Refresh(); } }
		else if (UAshReferenceComponent* R = G.Ref(Key)) { R->SetDisabled(true); G.Kept->Deleted.Add(R->Key()); }
		return;
	}
	if (Q == TEXT("moveinto"))
	{
		ash::items::Inventory* To = G.Bag(T(2));
		if (!To) return;
		FString Rest = Key;
		int32 Many = -1;
		FString A, B;
		if (Rest.RemoveFromStart(TEXT("part|")) && Rest.Split(TEXT("|"), &A, &B)) { Many = FCString::Atoi(*A); Rest = B; }
		if (Rest.RemoveFromStart(TEXT("new|")) && Rest.Split(TEXT("|"), &A, &B)) { To->add(U(B), Many > 0 ? Many : FMath::Max(1, FCString::Atoi(*A))); }
		else if (Rest.RemoveFromStart(TEXT("item|")) && Rest.Split(TEXT("|"), &A, &B))
		{
			ash::items::Inventory* From = G.Bag(A);
			if (!From || From == To) return;
			for (const ash::items::ItemStack& S : From->stacks())
				if (L(S.id) == B)
				{
					const ash::items::ItemStack Of = S;
					const int32 Took = From->removeExact(Of.id, Many > 0 ? FMath::Min(Many, Of.count) : Of.count, Of.state);
					if (Took > 0) To->add(Of.id, Took, Of.state);
					break;
				}
		}
		else if (UAshReferenceComponent* R = G.Ref(Rest)) { To->add(U(R->BaseId.ToString().ToLower()), R->Count); R->SetDisabled(true); G.Kept->Deleted.Add(R->Key()); }
		G.Inv->Refresh();
		return;
	}
	if (Q == TEXT("setlock"))
	{
		UAshReferenceComponent* R = G.Ref(Key);
		if (UAshDoorComponent* D = R ? R->GetOwner()->FindComponentByClass<UAshDoorComponent>() : nullptr) D->SetLock(int32(N(2)));
		else if (R) G.Kept->Locks.Add(R->Key(), int32(N(2)));
		return;
	}
	if (Q == TEXT("setscale")) { if (AActor* A = FAsked::IsMe(Key) ? nullptr : G.Body(Key)) A->SetActorScale3D(FVector(FMath::Clamp(N(2), 0.1, 10.0))); return; }
	if (Q == TEXT("setglobal")) { G.Sc->SetGlobal(In[1].text, N(2)); return; }
	if (Q == TEXT("setbounty")) { G.Cb->Bounty = FMath::Max(0, int32(N(1))); return; }
	if (Q == TEXT("settimescale")) { if (UAshClockSubsystem* C = G.GI->GetSubsystem<UAshClockSubsystem>()) C->TimeScale = float(N(1)); return; }
	if (Q == TEXT("advance")) { if (UAshClockSubsystem* C = G.GI->GetSubsystem<UAshClockSubsystem>()) C->AdvanceHours(float(N(1))); return; }
	if (Q == TEXT("sound")) { AshTone::Play(G.GI, *Key); return; }
	if (Q == TEXT("journal")) { RunLine(G, FString::Printf(TEXT("Journal \"%s\" %d"), *Key, int32(N(2)))); return; }
	if (Q == TEXT("learn")) { if (FAsked::IsMe(Key)) RunLine(G, FString::Printf(TEXT("Player->%s \"%s\""), In[3].yes ? TEXT("AddSpell") : TEXT("RemoveSpell"), *T(2))); return; }
	if (Q == TEXT("teleport"))
	{
		const AActor* Body = G.Body(Key);
		const double Yaw = In.size() > 6 && In[6].given() ? FMath::RadiansToDegrees(N(6)) : Body ? FRotator::ClampAxis(FAsked::IsMe(Key) && Body == G.Me ? G.Me->GetControlRotation().Yaw + 90.0 : Body->GetActorRotation().Yaw) : 0.0;
		const FString Cell = T(2), At = FString::Printf(TEXT("%.2f %.2f %.2f"), N(3), N(4), N(5));
		FString Rest = Key, A, B;
		if (Rest.RemoveFromStart(TEXT("item|")) || Rest.RemoveFromStart(TEXT("new|")) )
		{
			if (!Rest.Split(TEXT("|"), &A, &B)) return;
			RunLine(G, Cell.IsEmpty() ? FString::Printf(TEXT("PlaceItem \"%s\" %s %.1f"), *B, *At, Yaw) : FString::Printf(TEXT("PlaceItemCell \"%s\" \"%s\" %s %.1f"), *B, *Cell, *At, Yaw));
			if (Key.StartsWith(TEXT("item|"))) { if (ash::items::Inventory* Of = G.Bag(A)) Of->remove(U(B), 1); G.Inv->Refresh(); }
			return;
		}
		UAshReferenceComponent* R = FAsked::IsMe(Key) ? nullptr : G.Ref(Key);
		if (!R && !FAsked::IsMe(Key)) return;
		RunLine(G, (R ? FString() : FString(TEXT("Player->"))) + (Cell.IsEmpty() ? FString::Printf(TEXT("Position %s %.1f"), *At, Yaw) : FString::Printf(TEXT("PositionCell %s %.1f \"%s\""), *At, Yaw, *Cell)), R);
		return;
	}
	if (Q == TEXT("activate"))
	{
		UAshReferenceComponent* R = G.Ref(Key);
		APlayerController* PC = G.W->GetFirstPlayerController();
		if (!R || !FAsked::IsMe(T(2)) || !PC) { UE_LOG(LogAshLua, Display, TEXT("Only the player can be made to use things by mods")); return; }
		if (G.Sc->HandleActivation(R)) return;
		UAshTravelSubsystem* Travel = G.GI->GetSubsystem<UAshTravelSubsystem>();
		if (UAshDoorComponent* D = R->GetOwner()->FindComponentByClass<UAshDoorComponent>(); D && Travel) Travel->ActivateDoor(D, PC);
		return;
	}
	if (Q == TEXT("strike"))
	{
		AActor* To = G.Body(Key);
		if (!To) return;
		if (N(3) != 0.0 || N(4) != 0.0) G.Cb->DeliverHit(G.Body(T(2)), To, float(N(3)), float(N(4)), false, nullptr, nullptr, false);
		if (N(5) != 0.0) { UAshCombatComponent* C = G.Fighter(Key); ash::combat::Stats& S = C ? C->GetStats() : G.Cb->PlayerStats(); S.magicka = FMath::Max(0.f, S.magicka - float(N(5))); }
		return;
	}
	if (Q == TEXT("practise") || Q == TEXT("raise"))
	{
		const int32 Skill = SkillNumber(Key);
		UAshCharacterSubsystem* Ch = G.GI->GetSubsystem<UAshCharacterSubsystem>();
		if (Skill < 0 || !Ch) return;
		if (Q == TEXT("raise")) Ch->RaiseSkill(Skill);
		else if (N(2) >= 0.0) Ch->UseSkill(Skill, float(N(2)));
		else Ch->Practice(Skill, int32(N(3)), float(N(4)));
		return;
	}
	if (Q == TEXT("order") || Q == TEXT("orderless"))
	{
		UAshReferenceComponent* R = G.Ref(Key);
		UAshCombatComponent* C = G.Fighter(Key);
		if (!R || !C) return;
		const FString Kind = T(2);
		if (Q == TEXT("orderless"))
		{
			if (Kind.IsEmpty() || Kind == TEXT("Combat") || Kind == TEXT("Pursue")) C->StopCombat();
			if (Kind != TEXT("Combat") && Kind != TEXT("Pursue")) RunLine(G, TEXT("AiWander 0 0 0"), R);
			return;
		}
		const FString At = FString::Printf(TEXT("%.1f %.1f %.1f"), N(4), N(5), N(6));
		const UAshReferenceComponent* Whom = G.Ref(T(3));
		const FString Who = FAsked::IsMe(T(3)) ? FString(TEXT("Player")) : Whom ? TEXT("\"") + Whom->BaseId.ToString() + TEXT("\"") : FString();
		const int32 Hours = FMath::CeilToInt32(N(8) / 3600.0);
		if (Kind == TEXT("Combat") || Kind == TEXT("Pursue")) { if (AActor* A = G.Body(T(3))) C->StartCombat(A); }
		else if (Kind == TEXT("Travel")) RunLine(G, TEXT("AiTravel ") + At, R);
		else if (Kind == TEXT("Wander")) RunLine(G, FString::Printf(TEXT("AiWander %d %d 0 30 10 10 10 10 0 0 0"), int32(N(7)), Hours), R);
		else if ((Kind == TEXT("Follow") || Kind == TEXT("Escort")) && !Who.IsEmpty()) RunLine(G, FString::Printf(TEXT("Ai%s %s %d %s"), *Kind, *Who, Hours, *At), R);
		return;
	}
	if (Q == TEXT("faction"))
	{
		UAshDialogueSubsystem* D = G.GI->GetSubsystem<UAshDialogueSubsystem>();
		const ash::esm::FactionData* F = G.Db->findFaction(In[2].text);
		if (!FAsked::IsMe(Key) || !D || !F) { UE_LOG(LogAshLua, Display, TEXT("Only the player's factions can be changed by mods")); return; }
		ash::social::Membership& M = D->Factions.book[In[2].text];
		const FString What = T(3);
		const int32 By = int32(N(4)), Top = int32(F->ranks.size()) - 1;
		if (What == TEXT("rank")) M.rank = FMath::Clamp(By - 1, -1, Top);
		else if (What == TEXT("rank+")) M.rank = FMath::Clamp(M.rank + By, 0, Top);
		else if (What == TEXT("join")) M.rank = FMath::Max(M.rank, 0);
		else if (What == TEXT("expelled")) M.expelled = By != 0;
		else if (What == TEXT("reputation")) M.reputation = By;
		else if (What == TEXT("reputation+")) M.reputation += By;
		return;
	}
	if (Q == TEXT("setitemdata"))
	{
		FString Rest = Key, Holder, Id;
		const BaseObject* B = Rest.RemoveFromStart(TEXT("item|")) && Rest.Split(TEXT("|"), &Holder, &Id) ? G.Inv->ItemRecord(Id) : nullptr;
		if (!B || !FAsked::IsMe(Holder) || T(2) != TEXT("condition")) { UE_LOG(LogAshLua, Display, TEXT("Of a thing only its condition can be changed by mods, and only of the player's")); return; }
		if (B->light) { G.Inv->Burnt.Add(Id, float(B->light->time - N(3))); return; }
		const int32 Most = !B->item ? 0 : B->item->health > 0 ? B->item->health : B->item->uses;
		if (Most > 0) G.Kept->ItemWear.Add(G.Inv->Single(G.Inv->PlayerInventory(), Id), FMath::Clamp(float(Most - N(3)), 0.f, float(Most)));
		return;
	}
	if (Q == TEXT("setcontrol"))
	{
		static const TMap<FString, const TCHAR*> Names{{TEXT("playercontrols"), TEXT("PlayerControls")}, {TEXT("playerfighting"), TEXT("PlayerFighting")}, {TEXT("playerjumping"), TEXT("PlayerJumping")}, {TEXT("playerlooking"), TEXT("PlayerLooking")},
			{TEXT("playermagic"), TEXT("PlayerMagic")}, {TEXT("vanitymode"), TEXT("VanityMode")}, {TEXT("playerviewswitch"), TEXT("PlayerViewSwitch")}};
		const TCHAR* const* Name = Names.Find(Key);
		if (!Name) return;
		Lua.Switches.Add(Key, In[2].yes);
		RunLine(G, (In[2].yes ? TEXT("Enable") : TEXT("Disable")) + FString(*Name));
		return;
	}
	if (Q == TEXT("topic")) { RunLine(G, FString::Printf(TEXT("AddTopic \"%s\""), *Key)); return; }
	if (Q == TEXT("weather")) { RunLine(G, FString::Printf(TEXT("ChangeWeather \"%s\" %d"), *Key, int32(N(2)))); return; }
	if (Q == TEXT("music"))
	{
		FString File = Key.Replace(TEXT("\\"), TEXT("/"));
		if (UAshMusicSubsystem* M = G.GI->GetSubsystem<UAshMusicSubsystem>()) { if (File.IsEmpty()) M->Stop(); else { File.RemoveFromStart(TEXT("music/"), ESearchCase::IgnoreCase); M->Stream(File); } }
		return;
	}
	if (Q == TEXT("playfile") || Q == TEXT("say"))
	{
		FString File = Key.Replace(TEXT("\\"), TEXT("/"));
		File.RemoveFromStart(TEXT("sound/"), ESearchCase::IgnoreCase);
		if (Q == TEXT("say")) { if (UAshVoiceSubsystem* V = G.GI->GetSubsystem<UAshVoiceSubsystem>()) V->Say(nullptr, File, T(2)); return; }
		if (USoundBase* Wave = AshSoundAsset(G.W, File)) UGameplayStatics::PlaySound2D(G.W, Wave, float(FMath::Clamp(N(2), 0.0, 4.0)), float(FMath::Clamp(N(3), 0.2, 4.0)));
		else UE_LOG(LogAshLua, Display, TEXT("A mod plays %s, which is not there"), *Key);
		return;
	}
	UE_LOG(LogAshLua, Display, TEXT("A mod asks for '%s', which is not there yet"), *Q);
}

Value Of(const FString& S) { return Value(U(S)); }
Values Call(const char* Name, const Values& In = {})
{
	Values Out;
	if (!Lua.State) return Out;
	const ash::lua::Result R = ash::lua::callOpenMw(*Lua.State, Name, In, &Out);
	if (!R.ok) UE_LOG(LogAshLua, Warning, TEXT("%hs: %s"), Name, *L(R.error));
	return Out;
}

// Which scripts there are: the .omwscripts of every mod that is on.
void Look(UGameInstance* GI)
{
	if (Lua.bLooked) return;
	Lua.bLooked = true;
	Lua.GI = GI;
	FParse::Value(FCommandLine::Get(), TEXT("AshLuaTrace="), Lua.Trace);
	std::vector<ash::lua::OmwScript> All;
	TSet<FString> Seen;
	for (const AshMods::FActive& A : AshMods::Active())
	{
		if (bool bHad = false; Seen.Add(A.Folder, &bHad), bHad) continue;
		TArray<FString> Lists;
		IFileManager::Get().FindFiles(Lists, *(A.Folder / TEXT("*.omwscripts")), true, false);
		Lists.Sort();
		for (const FString& F : Lists)
		{
			TArray<uint8> Bytes;
			FFileHelper::LoadFileToArray(Bytes, *(A.Folder / F));
			std::vector<std::string> Notes;
			for (ash::lua::OmwScript& S : ash::lua::parseOmwScripts({reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())}, Notes))
			{
				Lua.Scripts.Add({L(S.path), A.Folder});
				for (const std::string& K : S.flags) Lua.Kinds.Add(L(K));
				All.push_back(std::move(S));
			}
			for (const std::string& Note : Notes) UE_LOG(LogAshLua, Warning, TEXT("%s, %s"), *F, *L(Note));
		}
	}
	if (All.empty()) return;
	if (!ash::lua::available())
	{
		UE_LOG(LogAshLua, Warning, TEXT("%d scripts of mods in Lua, but this build has no Lua (tools/build-luajit.sh)"), Lua.Scripts.Num());
		for (const auto& [Path, Folder] : Lua.Scripts) Lua.Off.Add(Path, TEXT("this build has no Lua (tools/build-luajit.sh)"));
		return;
	}
	Lua.State = MakeUnique<ash::lua::State>();
	Lua.State->onAsk = [](std::string_view What, const Values& In, Values& Out) { Answer(What, In, Out); };
	const ash::lua::Result R = ash::lua::openOpenMw(*Lua.State, All);
	if (!R.ok)
	{
		UE_LOG(LogAshLua, Error, TEXT("The layer for mods in Lua could not be started: %s"), *L(R.error));
		Lua.State.Reset();
		return;
	}
	UE_LOG(LogAshLua, Display, TEXT("%d scripts of mods in Lua"), Lua.Scripts.Num());
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FLuaInput>(), 0);
}

FString LastSaid;
TUniquePtr<ash::lua::State> Console;  // one for what is typed: it keeps what was set before

FAutoConsoleCommand GAshLuaCmd(TEXT("Ash.Lua"), TEXT("Ash.Lua <text>: run a line of Lua, kept within the same bounds as a mod; with no text: which version there is"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		LastSaid.Reset();
		if (!ash::lua::available()) LastSaid = TEXT("no Lua in this build (tools/build-luajit.sh)");
		else if (Args.IsEmpty()) LastSaid = UTF8_TO_TCHAR(ash::lua::version().c_str());
		else
		{
			if (!Console)
			{
				Console = MakeUnique<ash::lua::State>();
				Console->onPrint = [](const std::string& S) { LastSaid += (LastSaid.IsEmpty() ? TEXT("") : TEXT(" | ")) + FString(UTF8_TO_TCHAR(S.c_str())); };
			}
			const ash::lua::Result R = Console->run(TCHAR_TO_UTF8(*FString::Join(Args, TEXT(" "))), "console");
			if (!R.ok) LastSaid = UTF8_TO_TCHAR(R.error.c_str());
			if (R.stopped) Console.Reset();  // what was cut off half way is not gone on with
		}
		UE_LOG(LogAshLua, Display, TEXT("%s"), *LastSaid);
	}));
FAutoConsoleCommand GAshLuaModsCmd(TEXT("Ash.LuaMods"), TEXT("Ash.LuaMods: log the scripts of mods, which are switched off and why, and what they cost a frame"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		for (const auto& [Path, Folder] : Lua.Scripts) UE_LOG(LogAshLua, Display, TEXT("  %s: %s"), *Path, Lua.Off.Contains(Path) ? *(TEXT("off, ") + Lua.Off[Path]) : TEXT("on"));
		UE_LOG(LogAshLua, Display, TEXT("%d scripts, %.2f ms a frame, %.1f MB"), Lua.Scripts.Num(), Lua.Frames ? Lua.Spent * 1000.0 / Lua.Frames : 0.0, Lua.State ? Lua.State->bytesInUse() / 1048576.0 : 0.0);
		Lua.Spent = 0.0;
		Lua.Frames = 0;
		TArray<FString> Lines;
		if (Lua.bRuns) if (const Values V = Call("settings"); !V.empty()) L(V[0].text).ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines) UE_LOG(LogAshLua, Display, TEXT("  %s"), *Line.Replace(TEXT("\t"), TEXT(" | ")));
	}));
FAutoConsoleCommand GAshLuaEventCmd(TEXT("Ash.LuaEvent"), TEXT("Ash.LuaEvent <name> [text]: send an event to the scripts of mods in Lua, to the world's and to the player's"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		if (A.IsEmpty() || !Lua.bRuns) return;
		const FString Rest = FString::Join(TArrayView<const FString>(A).RightChop(1), TEXT(" "));
		for (const char* Where : {"global", "player"}) Call("event", {Value(Where), Of(A[0]), Of(Rest)});
	}));
FAutoConsoleCommand GAshLuaTraceCmd(TEXT("Ash.LuaTrace"), TEXT("Ash.LuaTrace [number]: log the next questions mods in Lua ask the game (200)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { Lua.Trace = A.Num() ? FCString::Atoi(*A[0]) : 200; }));
}  // namespace

FString AshLua::Said() { return LastSaid; }
FString AshLua::Log() { return FString::Join(Lua.Printed, TEXT(" / ")); }
bool AshLua::HasMods() { return Lua.State.IsValid(); }

void AshLua::Begin(UGameInstance* GI, const FString& Saved, bool bNew)
{
	Look(GI);
	if (!Lua.State) return;
	Lua.Waiting = Saved;
	Lua.bWaits = true;
	Lua.bWaitsNew = bNew;
}

void AshLua::End()
{
	if (!Lua.bRuns) return;
	Lua.bRuns = false;
	Call("ended");
	Lua.Keys.Reset();
	Lua.Actions.Reset();
}

FString AshLua::Save()
{
	if (!Lua.bRuns) return Lua.Waiting;  // not begun yet, or no Lua here: as it came
	const Values V = Call("save");
	if (!V.empty() && V[0].isText()) Lua.Waiting = FBase64::Encode(reinterpret_cast<const uint8*>(V[0].text.data()), uint32(V[0].text.size()));
	return Lua.Waiting;
}

void AshLua::Here(UAshReferenceComponent* R)
{
	if (!R || R->IsAdded()) return;
	const FString Key = R->Key();
	Lua.Things.Add(Key, R);
	if (Lua.State) Lua.New.AddUnique(Key);
}
void AshLua::Gone(UAshReferenceComponent* R)
{
	if (!R) return;
	const FString Key = R->Key();
	if (const auto* Was = Lua.Things.Find(Key); !Was || Was->Get() != R) return;
	Lua.Things.Remove(Key);
	Lua.New.Remove(Key);
	if (Lua.bRuns) Lua.Left.Add(Key);
}

void AshLua::Tick(UGameInstance* GI, float DeltaTime)
{
	if (!Lua.bLooked || !Lua.State)
	{
		// A game that was begun without the menu (tests).
		if (Lua.bLooked || !GI || !GI->GetWorld() || !GI->GetWorld()->HasBegunPlay()) return;
		Begin(GI, FString(), true);
		if (!Lua.State) return;
	}
	Lua.GI = GI;
	const UWorld* W = GI->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const UAshSaveSubsystem* Sv = GI->GetSubsystem<UAshSaveSubsystem>();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (!W || !W->HasBegunPlay() || !PC || !PC->GetPawn() || !Sc || (Sv && Sv->IsAwaited())) return;
	const double From = FPlatformTime::Seconds();
	if (Lua.bWaits)
	{
		Lua.bWaits = false;
		Lua.In = FObjectKey();
		TArray<uint8> Bytes;
		FBase64::Decode(Lua.Waiting, Bytes);
		Lua.bRuns = true;
		Lua.State->setSeconds(10.0);
		Call("begin", {std::string(reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())), Lua.bWaitsNew});
		Lua.State->setSeconds(0.25);
		Lua.New.Reset();
		Lua.Left.Reset();
		for (const auto& [Key, R] : Lua.Things) if (R.IsValid()) Lua.New.Add(Key);
	}
	if (!Lua.bRuns) return;
	const FAsked G(GI);
	for (const FString& Key : Lua.Left) Call("gone", {Of(Key)});
	Lua.Left.Reset();
	// A large place comes in parts, a few hundred things a frame.
	int32 Many = 0;
	while (Lua.New.Num() && Many++ < 300)
	{
		const FString Key = Lua.New.Pop(EAllowShrinking::No);
		if (G.Ref(Key)) Call("here", {Of(Key), Of(G.Kind(Key))});
	}
	const TArray<FKeyPress> Keys = MoveTemp(Lua.Keys);
	Lua.Keys.Reset();
	for (const FKeyPress& K : Keys) Call("key", {K.bDown, K.Code ? Value(K.Code) : Of(K.Key), Of(K.Symbol)});
	if (Lua.In != FObjectKey() && Lua.In != FObjectKey(W)) Lua.Told.Add(FMods::FTold{"tell", Values{"player", "onTeleported"}});  // through a door, by a spell, by a guard
	Lua.In = FObjectKey(W);
	const TArray<FMods::FTold> Told = MoveTemp(Lua.Told);
	Lua.Told.Reset();
	for (const auto& [Name, What] : Told) Call(Name, What);
	const TArray<FString> Actions = MoveTemp(Lua.Actions);
	Lua.Actions.Reset();
	for (const FString& A : Actions) Call("action", {Of(A)});
	const bool bPaused = Sc->IsMenuMode() || W->IsPaused();
	Call("frame", {double(DeltaTime), double(DeltaTime), bPaused});
	Lua.State->tidy(20);
	Lua.Spent += FPlatformTime::Seconds() - From;
	++Lua.Frames;
}

bool AshLua::MayActivate(UAshReferenceComponent* R)
{
	if (!Lua.bRuns || !R) return true;
	const Values V = Call("activate", {Of(R->Key()), "player"});
	return V.empty() || V[0].yes;
}
void AshLua::Hit(const AActor* From, const AActor* To, float& Damage, float& Fatigue, const FString& Weapon, const FString& Missile, float Strength)
{
	if (!Lua.bRuns || Lua.bDoing || !To) return;
	const FAsked G(Lua.GI.Get());
	const auto KeyOf = [&G](const AActor* A) { const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr; return A && A == G.Me ? Value("player") : R ? Of(R->Key()) : Value(); };
	const Values V = Call("hit", {KeyOf(To), KeyOf(From), double(Damage), double(Fatigue), !Missile.IsEmpty() ? "ranged" : From ? "melee" : "unspecified", Weapon.IsEmpty() ? Value() : Of(Weapon.ToLower()),
		Missile.IsEmpty() ? Value() : Of(Missile.ToLower()), double(Strength)});
	if (V.size() < 2 || !V[0].isNumber()) return;
	Damage = FMath::Max(0.f, float(V[0].number));
	Fatigue = FMath::Max(0.f, float(V[1].number));
}

float AshLua::Practised(int32 Skill, int32 Use, float Amount)
{
	if (!Lua.bRuns || Lua.bDoing) return Amount;
	const Values V = Call("practised", {Of(SkillId(Skill)), Use < 0 ? Value() : Value(Use), double(Amount)});
	return V.empty() || !V[0].isNumber() ? Amount : float(V[0].number);
}

void AshLua::Risen(int32 Skill, const TCHAR* By) { if (Lua.bRuns) Lua.Told.Add(FMods::FTold{"risen", Values{Of(SkillId(Skill)), Of(By)}}); }
void AshLua::Consumed(const FString& ItemId) { if (Lua.bRuns) Lua.Told.Add(FMods::FTold{"tell", Values{"player", "onConsume", Of(TEXT("@item|player|") + ItemId.ToLower())}}); }
void AshLua::Quest(const FString& Id, int32 Stage) { if (Lua.bRuns) Lua.Told.Add(FMods::FTold{"tell", Values{"player", "onQuestUpdate", Of(Id.ToLower()), Stage}}); }

bool AshLua::MayUse(const FString& ItemId)
{
	if (!Lua.bRuns || Lua.bDoing) return true;
	const Values V = Call("use", {Of(TEXT("item|player|") + ItemId.ToLower()), "player"});
	return V.empty() || V[0].yes;
}

FString AshLua::WhyOff(const FString& Folder)
{
	FString Out;
	for (const auto& [Path, From] : Lua.Scripts)
		if (const FString* Why = From == Folder ? Lua.Off.Find(Path) : nullptr) Out += FString::Printf(TEXT("%s is switched off: %s\n"), *Path, **Why);
	return Out.Left(600);
}

void AshLua::Settings(const TSharedRef<SAshListWindow>& W, TFunction<void()> Back)
{
	const TWeakPtr<SAshListWindow> Weak = W;
	const auto Again = [Weak, Back]() { if (const TSharedPtr<SAshListWindow> Page = Weak.Pin()) Settings(Page.ToSharedRef(), Back); };
	TArray<FAshRow> Rows;
	TArray<FString> Lines;
	if (const Values V = Call("settings"); !V.empty()) L(V[0].text).ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		TArray<FString> P;
		Line.ParseIntoArray(P, TEXT("\t"), false);
		if (P.Num() < 8) continue;
		FAshRow Row{P[5], 0, true, [P, Again]()
		{
			if (P[2] == TEXT("checkbox") || P[2] == TEXT("select")) { Call("set", {Of(P[0]), Of(P[1])}); Again(); return; }
			AshWrite::FQuestion Q;
			Q.Title = P[5];
			Q.Text = P[6];
			Q.Done = [P, Again](const FString& Typed) { Call("set", {Of(P[0]), Of(P[1]), Of(Typed)}); Again(); };
			AshWrite::Ask(Lua.GI.Get(), MoveTemp(Q));
		}};
		Row.Note = P[6].Left(24);
		Row.Tip = P[3] + TEXT(": ") + P[4] + (P[7].IsEmpty() ? TEXT("") : TEXT("\n")) + P[7];
		Rows.Add(MoveTemp(Row));
	}
	const bool bNone = Rows.IsEmpty();
	Rows.Add({TEXT("Back"), 1, true, Back});
	W->Set(TEXT("Settings of mods"), bNone ? FString(TEXT("No mod that runs now has settings.")) : FString(TEXT("Choose one to change it.")), {TEXT("Settings"), FString()}, MoveTemp(Rows));
}
