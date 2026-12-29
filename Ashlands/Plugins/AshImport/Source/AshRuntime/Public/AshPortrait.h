// The player's own figure for the inventory window (remaster presentation, I): their race, sex and what they wear and
// hold, their face and hair, standing far above the world where only its own camera sees it. Also in the character sheet, and closer by
// while a new player chooses.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/StrongObjectPtr.h"
#include "AshPortrait.generated.h"

class UAshPoseComponent;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

namespace ash::esm { struct BaseObject; class WorldDatabase; }
// The player as a person's record: race, sex, face, hair and what is worn. Key names all of it. False before there is a character.
struct FAshTriedLook { FString Race, Face, Hair; bool bFemale = false; };  // somebody the player might be, while choosing
bool AshPlayerRecord(class UGameInstance* GI, const ash::esm::WorldDatabase& Db, ash::esm::BaseObject& Me, FString& Key, const FAshTriedLook* Tried = nullptr);

UCLASS()
class ASHRUNTIME_API AAshPortrait : public AActor
{
	GENERATED_BODY()
public:
	AAshPortrait();
	// Null where nothing can be drawn (tests without graphics) or the player has no race yet.
	static AAshPortrait* Make(UWorld* World, UTextureRenderTarget2D* Into, bool bClose = false);  // bClose: head and shoulders
	// Somebody the player might be, instead of who they are.
	void Try(const FString& Race, bool bFemale, const FString& Face, const FString& Hair);
	virtual void Tick(float DeltaTime) override;
	// 90: straight at us.
	void Turn(float Degrees) { Yaw += Degrees; }
	static constexpr int32 Width = 640;
	static constexpr int32 Height = 1080;

private:
	void Dress();
	TOptional<FAshTriedLook> Tried;
	bool bNear = false;
	UPROPERTY() TObjectPtr<USceneCaptureComponent2D> Camera;
	UPROPERTY() TObjectPtr<UAshPoseComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Held;
	UPROPERTY() TObjectPtr<UObject> Idle;
	FString Look, HeldModel;
	float Yaw = 70.f, Time = 0.f;
};

// The figure with the picture it is drawn into, for a window to show while it is open.
struct ASHRUNTIME_API FAshFigure
{
	TStrongObjectPtr<UTextureRenderTarget2D> Picture;
	TSharedPtr<struct FSlateBrush> Brush;
	TWeakObjectPtr<AAshPortrait> Actor;
	TSharedPtr<FSlateBrush> Open(UWorld* World, bool bClose);  // null where nothing can be drawn
	void Close();
};
