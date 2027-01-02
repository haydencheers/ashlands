#include "AshCredits.h"

TArray<FString> AshCredits::Left()
{
	return {TEXT("# Project Ashlands"),
		TEXT("A new engine, in Unreal Engine 5.9, that plays your own copy of The Elder Scrolls III: Morrowind with its two expansions. It holds no models, pictures, sounds, books, dialogue or scripts of the original, only the names and ids it needs to find them."),
		TEXT("# Written by AI, directed and reviewed by a person"),
		TEXT("The code, the tests and nearly all the documents were written by AI (Anthropic's Claude), driven by one person who sets the goals, makes the decisions, plays the result and reviews the work."),
		TEXT("# A clean-room reimplementation"),
		TEXT("Written from the game's own data files, public knowledge of the game, design of our own, and the original game seen in play. OpenMW, the free engine for the same game, is the reference it was audited against. No code was taken from it.")};
}

TArray<FString> AshCredits::Right()
{
	return {TEXT("# Not official"),
		TEXT("This project is not made, approved or supported by Bethesda Softworks, ZeniMax Media or Microsoft. Bethesda Softworks, Bloodmoon, Morrowind, The Elder Scrolls, Tribunal and ZeniMax are trademarks of the ZeniMax group of companies, named here only to say what this works with."),
		TEXT("# Unreal Engine"),
		// Two sentences Epic asks for, word for word (docs/terms-check.md).
		TEXT("Project Ashlands uses Unreal\u00AE Engine. Unreal\u00AE is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere."),
		TEXT("Unreal\u00AE Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved."),
		TEXT("# Finer pictures"),
		TEXT("The models that draw the original's pictures again on your computer are PBRify by Kim2091 (CC0)."),
		TEXT("# Licence"),
		TEXT("PolyForm Noncommercial 1.0.0: use it, change it and share it, but not for money. It covers our own work only.")};
}
