// Things with weight (docs/plan-new-play.md, 5): hold the use button on a thing to lift it, look to move it, let go to set it down, attack
// to throw it; the dead are dragged. What is let go falls, bounces, floats or sinks, lies still in the end, and stays where it came to lie.
#pragma once

#include "CoreMinimal.h"

class APlayerController;
class UGameInstance;
class UAshReferenceComponent;
class UWorld;

namespace AshHold
{
bool Press(APlayerController* PC, float Reach);  // the use button on what can be lifted: wait and see. False: use it at once
bool Release(APlayerController* PC);             // true: it was but a tap, and the thing should be used
bool Holding();
void Throw();
void Turn(bool bOn);
void LetGo();
float Pace();                                     // how fast one walks with it, 0 to 1
FString Words();                                  // what the buttons do now
bool CanLift(UGameInstance* GI, const UAshReferenceComponent* R);
void Strike(APlayerController* PC, float Reach, float Strength);  // a swing that met nobody
void Tick(UGameInstance* GI, float DeltaTime);
bool Collapse(AActor* Dead, const AActor* By);     // somebody has just died: they go limp where they stand, pushed away from By. False: not here, or not they
FString Held();                                   // tests: the id
int32 Awake();                                    // tests: how many are on the move
}
