#include "AshMods.h"

#include "AshLua.h"

#include "AshData.h"
#include "AshGamepad.h"
#include "AshListWindow.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ash/esm/Plugins.h"
#include "ash/esm/WorldDatabase.h"

#include <algorithm>

DEFINE_LOG_CATEGORY_STATIC(LogAshMods, Log, All);

namespace
{
using ash::esm::PluginChoice;
using ash::esm::PluginFile;

std::string ModsUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString ModsText(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

struct FModList
{
	bool bRead = false;
	std::vector<PluginFile> Found;
	std::vector<PluginChoice> Choices;
	FString AtStart;                      // the choices as they were when the game began
	TArray<AshMods::FActive> Active;
	TMap<FString, FString> Trouble;       // by name: why it is not loaded though switched on
	TMap<FString, FString> Notes;         // by name: what was left out of one that is
	int32 Chosen = 0;                     // the row in hand on the page
	bool bSorts = false;                  // pressing a row takes it in hand and switches nothing
} Mods;

// A test run has none, unless it names a folder: then all that is in it.
bool TestFolder(FString& Out) { return FParse::Value(FCommandLine::Get(), TEXT("AshMods="), Out); }
bool TestRunNow() { FString S; return FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), S); }
FString ChoicesFile() { return FPaths::ProjectSavedDir() / TEXT("Plugins.txt"); }

std::vector<std::string> Own()
{
	std::vector<std::string> Out;
	for (const FString& M : UAshDataSubsystem::Masters()) Out.push_back(ModsUtf8(M));
	return Out;
}

void Keep()
{
	FString Test;
	if (!TestFolder(Test) && !TestRunNow()) FFileHelper::SaveStringToFile(ModsText(ash::esm::writeChoices(Mods.Choices)), *ChoicesFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void Read()
{
	if (Mods.bRead) return;
	Mods.bRead = true;
	FString Test;
	const bool bTest = TestFolder(Test);
	if (!bTest && TestRunNow()) return;
	const FString Where = bTest ? FPaths::ConvertRelativePathToFull(Test) : AshMods::Folder();
	if (!bTest) IFileManager::Get().MakeDirectory(*Where, true);
	// Each folder in it is a mod; a plugin may also lie there by itself.
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(Where / TEXT("*")), false, true);
	Folders.Sort();
	for (const FString& F : Folders)
		for (PluginFile& P : ash::esm::findPlugins(ModsUtf8(Where / F), 2)) Mods.Found.push_back(std::move(P));
	for (PluginFile& P : ash::esm::findPlugins(ModsUtf8(Where), 0)) Mods.Found.push_back(std::move(P));
	// Those that only put other models, pictures or sounds in the place of the game's.
	for (PluginFile& P : ash::esm::findLooks(ModsUtf8(Where))) Mods.Found.push_back(std::move(P));
	// And those that lie beside the game's own files, as they are put for the original.
	if (!bTest) for (PluginFile& P : ash::esm::findPlugins(ModsUtf8(UAshDataSubsystem::DataDir()), 0)) Mods.Found.push_back(std::move(P));
	FString Text;
	if (!bTest && FFileHelper::LoadFileToString(Text, *ChoicesFile())) Mods.Choices = ash::esm::parseChoices(ModsUtf8(Text));
	ash::esm::addFound(Mods.Choices, Mods.Found);
	FString But;
	FParse::Value(FCommandLine::Get(), TEXT("AshModsBut="), But);  // tests: all but these
	// Tests have them from the seventh number on: those of things made in play begin there as well (AshRefill.cpp).
	if (bTest) for (PluginChoice& C : Mods.Choices) { C.on = !But.Contains(ModsText(C.name)); if (C.slot) C.slot += 6; }
	Mods.AtStart = ModsText(ash::esm::writeChoices(Mods.Choices));
	Keep();
	const ash::esm::PluginOrder O = ash::esm::orderPlugins(Mods.Choices, Mods.Found, Own());
	for (const size_t I : O.load)
	{
		const PluginFile& P = Mods.Found[I];
		AshMods::FActive A{ModsText(P.name), ModsText(P.path), ModsText(P.folder), 0, int64(P.size)};
		for (const PluginChoice& C : Mods.Choices) if (ash::esm::toLowerAscii(C.name) == ash::esm::toLowerAscii(P.name)) A.Slot = C.slot;
		Mods.Active.Add(MoveTemp(A));
	}
	for (const auto& [I, Why] : O.left)
	{
		Mods.Trouble.Add(ModsText(Mods.Found[I].name), ModsText(Why));
		UE_LOG(LogAshMods, Warning, TEXT("%s is not loaded: it %s"), *ModsText(Mods.Found[I].name), *ModsText(Why));
	}
	UE_LOG(LogAshMods, Display, TEXT("Plugins: %d found, %d switched on and loaded"), int32(Mods.Found.size()), Mods.Active.Num());
}

const PluginFile* FileOf(const PluginChoice& C)
{
	for (const PluginFile& F : Mods.Found) if (ash::esm::toLowerAscii(F.name) == ash::esm::toLowerAscii(C.name)) return &F;
	return nullptr;
}

// Out and in again, with the same words it was started with.
void StartAgain()
{
	uint32 Id = 0;
	FString Args = FCommandLine::GetOriginal();
	const FString Program = FPlatformProcess::ExecutablePath();
	if (FPlatformProcess::CreateProc(*Program, *Args, true, false, false, &Id, 0, nullptr, nullptr).IsValid()) FPlatformMisc::RequestExit(false, TEXT("Ashlands plugins"));
}
}  // namespace

FString AshMods::Folder() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Mods")); }

const TArray<AshMods::FActive>& AshMods::Active() { Read(); return Mods.Active; }

void AshMods::Failed(const FString& Name, const FString& Why)
{
	Mods.Trouble.Add(Name, Why);
	Mods.Active.RemoveAll([&](const FActive& A) { return A.Name == Name; });
	UE_LOG(LogAshMods, Warning, TEXT("%s is not loaded: %s"), *Name, *Why);
}

void AshMods::Note(const FString& Name, const FString& What) { Mods.Notes.Add(Name, What); }

void AshMods::Load(ash::esm::WorldDatabase& Db)
{
	const TArray<FActive> All = Active();
	for (const FActive& A : All)
	{
		if (!A.Slot) continue;  // no records
		const double T0 = FPlatformTime::Seconds();
		std::string Err;
		if (!Db.addPlugin(ModsUtf8(A.Path), A.Slot, Err)) { Failed(A.Name, ModsText(Err)); continue; }
		if (const std::vector<std::string>& Less = Db.leftOut(); !Less.empty())
		{
			Note(A.Name, FString::Printf(TEXT("%d of its records are damaged and were left out; the rest is in."), int32(Less.size())));
			for (const std::string& L : Less) UE_LOG(LogAshMods, Warning, TEXT("%s: left out: %s"), *A.Name, *ModsText(L));
		}
		UE_LOG(LogAshMods, Display, TEXT("%s: %d records in %.2f s"), *A.Name, int32(Db.files().back()->records().size()), FPlatformTime::Seconds() - T0);
	}
}

FString AshMods::Within(const FString& Folder, const FString& Relative)
{
	TArray<FString> Parts;
	Relative.Replace(TEXT("\\"), TEXT("/")).ParseIntoArray(Parts, TEXT("/"));
	FString At = Folder;
	for (const FString& P : Parts)
	{
		if (P == TEXT("..")) return FString();  // never out of it
		FString Next = At / P;
		if (!IFileManager::Get().FileExists(*Next) && !IFileManager::Get().DirectoryExists(*Next))
		{
			TArray<FString> There;  // where capitals matter
			IFileManager::Get().FindFiles(There, *(At / TEXT("*")), true, true);
			const FString* Same = There.FindByPredicate([&P](const FString& T) { return T.Equals(P, ESearchCase::IgnoreCase); });
			if (!Same) return FString();
			Next = At / *Same;
		}
		At = MoveTemp(Next);
	}
	return At;
}

TArray<FString> AshMods::Layers()
{
	TArray<FString> Out{UAshDataSubsystem::DataDir()};
	for (const FActive& A : Active()) Out.AddUnique(A.Folder);
	return Out;
}

FString AshMods::Topmost(const FString& Relative)
{
	const TArray<FString> All = Layers();
	for (int32 I = All.Num(); I-- > 0;)
		if (const FString File = Within(All[I], Relative); !File.IsEmpty() && IFileManager::Get().FileExists(*File)) return File;
	return FString();
}

FString AshMods::Named(const FString& Key)
{
	TArray<FString> Parts;
	Key.ParseIntoArray(Parts, TEXT("#"));
	const uint32 Number = Parts.Num() > 1 ? uint32(FCString::Atoi(*Parts[1])) : 0;
	for (const FActive& A : Active()) if (A.Slot && uint32(A.Slot) == Number >> 24) return A.Name;
	return FString();
}

void AshMods::Fill(const TSharedRef<SAshListWindow>& W, UGameInstance* GI, TFunction<void()> Back)
{
	Read();
	const TWeakPtr<SAshListWindow> Weak = W;
	const auto Again = [Weak, GI, Back]() { if (const TSharedPtr<SAshListWindow> Page = Weak.Pin()) Fill(Page.ToSharedRef(), GI, Back); };
	TArray<FAshRow> Rows;
	int32 Shown = 0;
	const int32 Many = int32(Mods.Choices.size());
	for (int32 I = 0; I < Many; ++I)
	{
		const PluginChoice& C = Mods.Choices[I];
		const PluginFile* F = FileOf(C);
		if (!F) continue;  // not there any more: its slot is kept, but it is not shown
		++Shown;
		const FString Name = ModsText(C.name);
		FAshRow Row{Name, 0, true, [I, Again]() { if (!Mods.bSorts) Mods.Choices[I].on = !Mods.Choices[I].on; Mods.Chosen = I; Keep(); Again(); }};
		const FString* Why = Mods.Trouble.Find(Name);
		Row.Note = !C.on ? TEXT("off") : Why ? TEXT("not loaded") : TEXT("on");
		Row.Tone = !C.on ? 0 : Why ? -1 : 1;
		if (Mods.bSorts && I == Mods.Chosen) Row.Note += TEXT(", in hand");
		Row.Tip = ModsText(F->description).TrimStartAndEnd().Replace(TEXT("\r"), TEXT("")).Left(400);
		if (F->isLook) Row.Tip = TEXT("Models, pictures, sounds or scripts in Lua. It has no plugin, so saves do not depend on it. A script is a program somebody wrote: take it from people you trust.");
		if (!F->author.empty()) Row.Tip += (Row.Tip.IsEmpty() ? TEXT("") : TEXT("\n")) + FString(TEXT("By ")) + ModsText(F->author);
		FString Needs;
		for (const std::string& M : F->masters) Needs += (Needs.IsEmpty() ? TEXT("Needs ") : TEXT(", ")) + ModsText(M);
		for (const PluginFile& Other : Mods.Found)
			if (&Other != F && ash::esm::toLowerAscii(Other.name) == ash::esm::toLowerAscii(F->name) && Other.path != F->path)
				Row.Tip += (Row.Tip.IsEmpty() ? TEXT("") : TEXT("\n")) + FString(TEXT("There is another of this name, which is not used: ")) + ModsText(Other.path);
		if (!Needs.IsEmpty()) Row.Tip += (Row.Tip.IsEmpty() ? TEXT("") : TEXT("\n")) + Needs;
		if (const FString* Less = Mods.Notes.Find(Name); C.on && Less) Row.Tip = *Less + TEXT("\n") + Row.Tip;
		if (const FString Off = C.on ? AshLua::WhyOff(ModsText(F->folder)) : FString(); !Off.IsEmpty()) Row.Tip = Off + Row.Tip;
		if (C.on && Why) Row.Tip = FString::Printf(TEXT("Not loaded: it %s.\n"), **Why) + Row.Tip;
		Rows.Add(MoveTemp(Row));
	}
	// What lies there and cannot be in the list: broken files, and those for which there is no number left.
	for (const PluginFile& F : Mods.Found)
	{
		if (std::any_of(Mods.Choices.begin(), Mods.Choices.end(), [&F](const PluginChoice& C) { return ash::esm::toLowerAscii(C.name) == ash::esm::toLowerAscii(F.name); })) continue;
		++Shown;
		FAshRow Row{ModsText(F.name), 0, false, []() {}};
		Row.Note = TEXT("cannot be used");
		Row.Tone = -1;
		Row.Tip = F.error.empty() ? FString(TEXT("There is room for 126 plugins, counting all that were ever found. Remove a line of one you no longer have from Saved/Plugins.txt; saves made with it will not know its things."))
			: FString::Printf(TEXT("Not loaded: %s."), *ModsText(F.error));
		Rows.Add(MoveTemp(Row));
	}
	const bool bAny = Mods.Chosen >= 0 && Mods.Chosen < Many && FileOf(Mods.Choices[Mods.Chosen]);
	const FString InHand = bAny ? ModsText(Mods.Choices[Mods.Chosen].name) : FString();
	const auto Shift = [Again](int32 By)
	{
		// Past those that are not shown.
		int32 To = Mods.Chosen + By;
		while (To >= 0 && To < int32(Mods.Choices.size()) && !FileOf(Mods.Choices[To])) To += By;
		if (To < 0 || To >= int32(Mods.Choices.size())) return;
		std::swap(Mods.Choices[Mods.Chosen], Mods.Choices[To]);
		Mods.Chosen = To;
		Keep();
		Again();
	};
	const auto Far = [Again](bool bFirst)
	{
		auto& C = Mods.Choices;
		const auto It = C.begin() + Mods.Chosen;
		if (bFirst) std::rotate(C.begin(), It, It + 1); else std::rotate(It, It + 1, C.end());
		Mods.Chosen = bFirst ? 0 : int32(C.size()) - 1;
		Keep();
		Again();
	};
	if (bAny && Shown > 1)
	{
		Rows.Add({Mods.bSorts ? TEXT("Done with sorting") : TEXT("Sort the list"), 1, true, [Again]() { Mods.bSorts = !Mods.bSorts; Again(); }});
		if (Mods.bSorts) Rows.Add({TEXT("Load it first: ") + InHand, 1, true, [Far]() { Far(true); }});
		Rows.Add({TEXT("Load it earlier: ") + InHand, 1, true, [Shift]() { Shift(-1); }});
		Rows.Add({TEXT("Load it later: ") + InHand, 1, true, [Shift]() { Shift(1); }});
		if (Mods.bSorts) Rows.Add({TEXT("Load it last: ") + InHand, 1, true, [Far]() { Far(false); }});
	}
	for (FAshRow& R : Rows) if (R.Column == 1) R.Tip = TEXT("Where two plugins change the same thing, the later one has the last word. The one that was pressed last is the one that is moved; while you sort, pressing one switches nothing; what a plugin needs is loaded before it in any case.");
	const bool bChanged = ModsText(ash::esm::writeChoices(Mods.Choices)) != Mods.AtStart;
	Rows.Add({TEXT("Start the game again now"), 1, true, []() { StartAgain(); }});  // always there: looked for and missed while nothing had been changed
	if (!bChanged) Rows.Last().Tip = TEXT("What you switch on or off counts from the next start. Nothing has been changed since this one.");
	Rows.Add({TEXT("Open the folder for plugins"), 1, true, []() { FPlatformProcess::ExploreFolder(*Folder()); }});
	Rows.Last().Tip = Folder();
	Rows.Add({TEXT("Back"), 1, true, Back});
	const FString Status = !Shown ? FString::Printf(TEXT("No plugins were found. Each goes into a folder of its own in %s"), *Folder())
		: bChanged ? FString(TEXT("What you have changed counts from the next start of the game.")) : FString(AshPad::Active() ? AshPad::Say(TEXT("A: switch one on or off    B: go back")) : FString(TEXT("Click a plugin to switch it on or off.")));
	W->Set(TEXT("Plugins"), Status, {TEXT("Found"), FString()}, MoveTemp(Rows));
}
