#include "AshKeyPage.h"
#include "AshGamepad.h"
#include "AshListWindow.h"
#include "AshOptions.h"

namespace
{
FString KeyText(const FKey& K) { return K.GetDisplayName().ToString(); }

TWeakPtr<SAshListWindow> GListening;

// Takes the next key for an action. Asked: the key that somebody else has and that was pressed once already.
void Listen(const TSharedRef<SAshListWindow>& Window, const TCHAR* Name, TFunction<void()> Applied, TFunction<void()> Back, const FString& Say, FKey Asked = EKeys::Invalid)
{
	AshKeyPage::Fill(Window, Applied, Back, Say);
	GListening = Window;
	Window->Capture = [Weak = TWeakPtr<SAshListWindow>(Window), Name, Applied, Back, Asked](FKey To)
	{
		const TSharedPtr<SAshListWindow> W = Weak.Pin();
		if (!W) return;
		// Escape leaves it, but for the menu that Escape opens itself.
		if (To == EKeys::Escape && FCString::Strcmp(Name, TEXT("Game menu")) == 0)
		{
			AshOptions::SetKey(Name, To);
			Applied();
			AshKeyPage::Fill(W.ToSharedRef(), Applied, Back, TEXT("Game menu is Escape."));
			return;
		}
		if (To == EKeys::Escape) { AshKeyPage::Fill(W.ToSharedRef(), Applied, Back); return; }
		// The controller's X and Y reach a window as keys, so the device counts too.
		if (To.IsGamepadKey() || AshPad::Active())
		{
			Listen(W.ToSharedRef(), Name, Applied, Back, FString::Printf(TEXT("The controller's buttons are fixed. Press a key or mouse button for %s, or B to leave it."), Name));
			return;
		}
		if (const TCHAR* Does = AshOptions::FixedKey(To))
		{
			Listen(W.ToSharedRef(), Name, Applied, Back, FString::Printf(TEXT("%s %s and cannot be used here. Press another key for %s, or Escape to leave it."), *KeyText(To), Does, Name));
			return;
		}
		const TCHAR* Other = AshOptions::KeyUser(To, Name);
		if (Other && Asked != To)
		{
			Listen(W.ToSharedRef(), Name, Applied, Back, FString::Printf(TEXT("%s is used for %s already. Press it again to use it for %s; %s then gets %s. Escape changes nothing."),
				*KeyText(To), Other, Name, Other, *AshOptions::KeyName(Name)), To);
			return;
		}
		AshOptions::SetKey(Name, To);
		Applied();
		AshKeyPage::Fill(W.ToSharedRef(), Applied, Back, Other ? FString::Printf(TEXT("%s is now %s, and %s is %s."), Name, *KeyText(To), Other, *AshOptions::KeyName(Other))
			: FString::Printf(TEXT("%s is now %s."), Name, *KeyText(To)));
	};
}
}  // namespace

namespace
{
// "Pad jump" as the page says it.
FString PadAction(const TCHAR* Name) { FString S = FString(Name).Mid(4); if (S.Len()) S[0] = FChar::ToUpper(S[0]); return S; }
TFunction<void(FKey)> GPadCapture;

void FillPad(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Applied, TFunction<void()> Back, const FString& Say)
{
	TArray<FAshRow> Rows;
	const TWeakPtr<SAshListWindow> Weak = Window;
	const auto Again = [Weak, Applied, Back](const FString& Said) { if (const TSharedPtr<SAshListWindow> W = Weak.Pin()) AshKeyPage::Fill(W.ToSharedRef(), Applied, Back, Said, true); };
	for (const TCHAR* Name : AshOptions::BindingNames(true))
	{
		FAshRow Row{PadAction(Name), AshOptions::KeyColumn(Name), true, [Weak, Name, Applied, Again]()
		{
			const TSharedPtr<SAshListWindow> W = Weak.Pin();
			if (!W) return;
			Again(FString::Printf(TEXT("%s: press its new button on the controller, or the one it has (%s) to leave it."), *PadAction(Name), *AshPad::Button(AshOptions::KeyName(Name))));
			GListening = W;
			W->Capture = [Again](FKey) { Again(TEXT("Nothing changed: this page is for the controller's buttons.")); };  // a key or the mouse
			GPadCapture = [Name, Applied, Again](FKey To)
			{
				const FKey Was = AshOptions::Key(Name);
				const TCHAR* Other = AshOptions::KeyUser(To, Name);
				AshOptions::SetKey(Name, To);
				Applied();
				const FString Mine = FString::Printf(TEXT("%s is %s."), *PadAction(Name), *AshPad::Button(AshOptions::KeyName(Name)));
				Again(To == Was || !Other ? Mine : FString::Printf(TEXT("%s %s is now %s."), *Mine, *PadAction(Other), *AshPad::Button(AshOptions::KeyName(Other))));
			};
		}};
		Row.Note = AshPad::Button(AshOptions::KeyName(Name));
		Rows.Add(MoveTemp(Row));
	}
	Rows.Add({TEXT("Restore the defaults"), 0, true, [Applied, Again]() { AshOptions::ResetKeys(true); Applied(); Again(TEXT("Every button is as it was at the start.")); }});
	Rows.Add({TEXT("Back"), 1, true, Back});
	Window->Capture = nullptr;
	Window->Set(TEXT("Controller buttons"), Say.IsEmpty() ? FString(TEXT("Choose an action, then press its new button. In windows A chooses and B goes back whatever is set here.")) : Say,
		{TEXT("Moving and fighting"), TEXT("Use, menus and quick keys")}, MoveTemp(Rows));
}
}

bool AshKeyPage::TakePad(const FKey& Button)
{
	if (!GPadCapture || !Listening()) { GPadCapture = nullptr; return false; }
	if (AshOptions::PadButton(Button).IsEmpty()) return true;  // a stick being moved
	const TFunction<void(FKey)> Take = MoveTemp(GPadCapture);
	GPadCapture = nullptr;
	Take(Button);
	return true;
}

bool AshKeyPage::Listening() { const TSharedPtr<SAshListWindow> W = GListening.Pin(); return W && W->Capture; }

void AshKeyPage::Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Applied, TFunction<void()> Back, const FString& Say, bool bPad)
{
	TArray<FAshRow> Rows;
	const TWeakPtr<SAshListWindow> Weak = Window;
	GPadCapture = nullptr;
	if (bPad) { FillPad(Window, Applied, Back, Say); return; }
	for (const TCHAR* Name : AshOptions::BindingNames())
		Rows.Add({FString::Printf(TEXT("%s: %s"), Name, *AshOptions::KeyName(Name)), AshOptions::KeyColumn(Name), true, [Weak, Name, Applied, Back]()
		{
			if (const TSharedPtr<SAshListWindow> W = Weak.Pin())
				Listen(W.ToSharedRef(), Name, Applied, Back, FString::Printf(TEXT("%s: press its new key or mouse button. %s keeps %s."), Name, AshPad::Active() ? TEXT("B") : TEXT("Escape"), *AshOptions::KeyName(Name)));
		}});
	Rows.Add({TEXT("Restore the defaults"), 0, true, [Weak, Applied, Back]()
	{
		AshOptions::ResetKeys();
		Applied();
		if (const TSharedPtr<SAshListWindow> W = Weak.Pin()) Fill(W.ToSharedRef(), Applied, Back, TEXT("Every key is as it was at the start."));
	}});
	Rows.Add({TEXT("Back"), 1, true, Back});
	Window->Capture = nullptr;
	Window->Set(TEXT("Key bindings"), Say.IsEmpty() ? FString(TEXT("Choose an action, then press its new key or mouse button. Escape keeps the old one.")) : Say,
		{TEXT("Moving, fighting and quick keys"), TEXT("Menus, use and windows")}, MoveTemp(Rows));
}
