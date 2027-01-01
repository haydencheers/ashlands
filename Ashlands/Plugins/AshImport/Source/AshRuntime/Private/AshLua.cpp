#include "AshLua.h"

#include "HAL/IConsoleManager.h"

#include "ash/lua/State.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLua, Log, All);

namespace
{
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
}  // namespace

FString AshLua::Said() { return LastSaid; }
