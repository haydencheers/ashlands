#include "AshQuestions.h"
#include "AshData.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

TArray<FAshQuestion> AshQuestions::Read()
{
	const FString Dir = FPaths::GetPath(UAshDataSubsystem::DataDir());
	TArray<FString> Found;
	IFileManager::Get().FindFiles(Found, *(Dir / TEXT("*.ini")), true, false);
	const FString* Name = Found.FindByPredicate([](const FString& F) { return F.Equals(TEXT("Morrowind.ini"), ESearchCase::IgnoreCase); });  // however it is written
	TArray<uint8> Bytes;
	if (!Name || !FFileHelper::LoadFileToArray(Bytes, *(Dir / *Name), FILEREAD_Silent)) return {};
	FString All;
	All.Reserve(Bytes.Num());
	for (const uint8 B : Bytes) All.AppendChar(B == 0x92 ? TEXT('\'') : B == 0x93 || B == 0x94 ? TEXT('"') : B == 0x96 || B == 0x97 ? TEXT('-') : B == 0x85 ? TEXT('.') : TCHAR(B));  // Windows' own quotes
	TArray<FString> Lines;
	All.ParseIntoArrayLines(Lines);
	TMap<int32, FAshQuestion> By;
	int32 Now = 0;
	for (FString& L : Lines)
	{
		L.TrimStartAndEndInline();
		if (L.StartsWith(TEXT("[")))
		{
			Now = L.StartsWith(TEXT("[Question ")) ? FCString::Atoi(*L.Mid(10)) : 0;
			continue;
		}
		FString Key, Value;
		if (Now <= 0 || !L.Split(TEXT("="), &Key, &Value)) continue;
		Value.TrimStartAndEndInline();
		FAshQuestion& Q = By.FindOrAdd(Now);
		if (Key == TEXT("Question")) Q.Text = Value;
		else if (Key == TEXT("Sound")) Q.Sound = Value;
		else if (Key == TEXT("AnswerOne")) Q.Answers[0] = Value;
		else if (Key == TEXT("AnswerTwo")) Q.Answers[1] = Value;
		else if (Key == TEXT("AnswerThree")) Q.Answers[2] = Value;
	}
	By.KeySort(TLess<int32>());
	TArray<FAshQuestion> Out;
	for (const auto& [N, Q] : By)
		if (!Q.Text.IsEmpty() && !Q.Answers[0].IsEmpty() && !Q.Answers[1].IsEmpty() && !Q.Answers[2].IsEmpty()) Out.Add(Q);
	return Out;
}
