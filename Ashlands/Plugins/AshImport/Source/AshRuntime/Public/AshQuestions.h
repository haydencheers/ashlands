// The ten questions that lead to a class. Their words are in the player's Morrowind.ini, beside the data, and are read when
// they are asked: nothing of them is in this repository. The first answer of each is a fighter's, the second a mage's, the
// third a thief's.
#pragma once

#include "CoreMinimal.h"

struct FAshQuestion
{
	FString Text, Sound;
	FString Answers[3];
};

namespace AshQuestions
{
TArray<FAshQuestion> Read();  // none where the file or a part of it is missing
}
