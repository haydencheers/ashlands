// Models that come in more than one state (spec/nif.md §16): windows lit at night, plants that look picked. What others make for
// the game has them; the original has none. Each state is a mesh of its own, and a thing is given the one that suits.
#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include <string>

#include "AshTurning.generated.h"

UCLASS()
class ASHRUNTIME_API UAshTurningComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshTurningComponent();
	// For an actor whose mesh is this model's, which has such states.
	static void Dress(AActor* Actor, const std::string& Model, bool bNight, bool bPicked);
	virtual void TickComponent(float DeltaTime, ELevelTick Tick, FActorComponentTickFunction* Function) override;
	int32 GetState() const { return Now; }
private:
	int32 Wanted() const;  // 0: as it stands in the file
	std::string Model;
	bool bWindow = false;
	int32 Now = 0;
};
