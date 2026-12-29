#include "AshPortrait.h"
#include "AshActors.h"
#include "AshAssets.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshInventory.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"

namespace
{
TAutoConsoleVariable<float> CVarPortraitLight(TEXT("ash.Portrait.Light"), 1.f, TEXT("Brightness of the figure in the inventory"));
constexpr float kPortraitAway = 60000.f;  // cm above the player

// The player has chosen no face yet: the first of their race and sex.
std::string FirstPart(const ash::esm::WorldDatabase& Db, const std::string& Race, bool bFemale, int32 Part)
{
	std::string Best;
	for (const auto& [Key, B] : Db.baseObjects())
	{
		if (!B.body || B.body->type != 0 || B.body->vampire || B.body->part != Part || ((B.body->flags & 1) != 0) != bFemale) continue;
		if (B.body->flags & 2) continue;  // not for players
		if (ash::esm::toLowerAscii(B.body->race) != ash::esm::toLowerAscii(Race) || FString(UTF8_TO_TCHAR(Key.c_str())).EndsWith(TEXT(".1st"))) continue;
		if (Best.empty() || Key < ash::esm::toLowerAscii(Best)) Best = B.id;
	}
	return Best;
}
}  // namespace

bool AshPlayerRecord(UGameInstance* GI, const ash::esm::WorldDatabase& Db, ash::esm::BaseObject& Me, FString& Key)
{
	UAshCharacterSubsystem* Character = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	const UAshInventorySubsystem* Inventory = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	if (!Character || !Inventory || Character->Pc().race.empty()) return false;
	const ash::character::Character& Pc = Character->Pc();
	Key = FString(UTF8_TO_TCHAR(Pc.race.c_str())) + (Pc.female ? TEXT("/f") : TEXT("/m"));
	Me.id = "player";
	Me.type = ash::esm::BaseType::Npc;
	Me.actor.emplace();
	Me.actor->race = Pc.race;
	if (Pc.female) Me.actor->flags |= ash::esm::kNpcFemale;
	for (const auto& [Slot, Id] : Inventory->Equipped)
	{
		if (Slot == TEXT("weapon") || Slot == TEXT("ammo") || !Inventory->IsEquipped(Id)) continue;
		Me.actor->inventory.emplace_back(1, std::string(TCHAR_TO_UTF8(*Id)));
		Key += TEXT("/") + Id;
	}
	Me.actor->head = FirstPart(Db, Pc.race, Pc.female, 0);
	Me.actor->hair = FirstPart(Db, Pc.race, Pc.female, 1);
	return true;
}

AAshPortrait::AAshPortrait()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetRelativeLocation(FVector(430.f, 0.f, 95.f));
	Camera->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	Camera->FOVAngle = 17.f;
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->bAlwaysPersistRenderingState = true;
	Camera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Camera->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Camera->ShowFlags.SetFog(false);
	Camera->ShowFlags.SetVolumetricFog(false);
	Camera->ShowFlags.SetAtmosphere(false);
	Camera->ShowFlags.SetSkyLighting(false);
	Camera->ShowFlags.SetLumenGlobalIllumination(false);
	Camera->ShowFlags.SetLumenReflections(false);
	Camera->ShowFlags.SetMotionBlur(false);
	Camera->ShowFlags.SetBloom(false);
	Camera->ShowFlags.SetVignette(false);
	FPostProcessSettings& P = Camera->PostProcessSettings;
	P.bOverride_AutoExposureMethod = true;
	P.AutoExposureMethod = AEM_Manual;
	P.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	P.AutoExposureApplyPhysicalCameraExposure = false;
	P.bOverride_AutoExposureBias = true;
	P.AutoExposureBias = 0.f;
	P.bOverride_LocalExposureHighlightContrastScale = true;
	P.LocalExposureHighlightContrastScale = 1.f;
	P.bOverride_LocalExposureShadowContrastScale = true;
	P.LocalExposureShadowContrastScale = 1.f;
	Camera->PostProcessBlendWeight = 1.f;

	// A warm lamp from the front, a cool one behind so that the figure stands off the dark.
	struct FLamp { const TCHAR* Name; FVector At; FLinearColor Colour; float Strength; };
	for (const FLamp& L : {FLamp{TEXT("Key"), FVector(260, 190, 260), FLinearColor(1.f, 0.86f, 0.68f), 26.f}, FLamp{TEXT("Fill"), FVector(300, -240, 110), FLinearColor(0.75f, 0.85f, 1.f), 9.f},
		FLamp{TEXT("Rim"), FVector(-230, -120, 240), FLinearColor(0.7f, 0.82f, 1.f), 22.f}})
	{
		USpotLightComponent* Lamp = CreateDefaultSubobject<USpotLightComponent>(L.Name);
		Lamp->SetupAttachment(RootComponent);
		Lamp->SetRelativeLocation(L.At);
		Lamp->SetRelativeRotation((FVector(0, 0, 95) - L.At).Rotation());
		Lamp->IntensityUnits = ELightUnits::Candelas;
		Lamp->Intensity = L.Strength;
		Lamp->LightColor = L.Colour.ToFColor(true);
		Lamp->AttenuationRadius = 900.f;
		Lamp->OuterConeAngle = 50.f;
		Lamp->InnerConeAngle = 30.f;
		// The sun and the lamps of the world stay out of it, and these out of the world.
		Lamp->LightingChannels.bChannel0 = false;
		Lamp->LightingChannels.bChannel1 = true;
	}
}

AAshPortrait* AAshPortrait::Make(UWorld* World, UTextureRenderTarget2D* Into)
{
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!FApp::CanEverRender() || !Into || !PC || !PC->GetPawn()) return nullptr;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAshPortrait* Me = World->SpawnActor<AAshPortrait>(PC->GetPawn()->GetActorLocation() + FVector(0, 0, kPortraitAway), FRotator::ZeroRotator, Params);
	if (!Me) return nullptr;
	Me->Camera->TextureTarget = Into;
	// A dark wall behind, for the lamps to fall on.
	UStaticMeshComponent* Wall = NewObject<UStaticMeshComponent>(Me);
	Wall->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
	if (UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		if (UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Plain, Me))
		{
			Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.055f, 0.045f, 0.035f));
			Wall->SetMaterial(0, Paint);
		}
	Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Wall->SetVisibleInSceneCaptureOnly(true);
	Wall->SetLightingChannels(false, true, false);
	Wall->SetCastShadow(false);
	Wall->SetupAttachment(Me->RootComponent);
	Wall->SetRelativeLocationAndRotation(FVector(-260, 0, 95), FRotator(-90.f, 0.f, 0.f));
	Wall->SetRelativeScale3D(FVector(6.f));
	Wall->RegisterComponent();
	Me->Camera->ShowOnlyComponent(Wall);
	Me->Dress();
	if (!Me->Body) { Me->Destroy(); return nullptr; }
	return Me;
}

void AAshPortrait::Dress()
{
	UGameInstance* GI = GetGameInstance();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	const UAshInventorySubsystem* Inventory = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const ash::esm::WorldDatabase* Db = Assets ? Assets->Records() : nullptr;
	ash::esm::BaseObject Me;
	FString Wanted;
	if (!Db || !Inventory || !AshPlayerRecord(GI, *Db, Me, Wanted)) return;
	if (Wanted != Look)
	{
		Look = Wanted;
		const FAshActorAsset& Asset = Assets->Actor(Me, TEXT("#portrait/") + Wanted);
		if (!Asset.Mesh) return;
		if (!Body)
		{
			Body = NewObject<UAshPoseComponent>(this, TEXT("Body"));
			Body->bSilent = true;
			Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Body->SetVisibleInSceneCaptureOnly(true);
			Body->SetForcedLOD(1);
			Body->SetLightingChannels(false, true, false);
			Body->SetupAttachment(RootComponent);
			Body->SetSkinnedAssetAndUpdate(Asset.Mesh);
			Body->RegisterComponent();
			Camera->ShowOnlyComponent(Body);
		}
		else
			Body->SetSkinnedAssetAndUpdate(Asset.Mesh);
		Body->SetRelativeScale3D(Asset.Scale);
		// Feet on the floor of the picture.
		Body->SetRelativeLocation(FVector(0, 0, -float(Asset.Mesh->GetImportedBounds().GetBox().Min.Z) * float(Asset.Scale.Z)));
		Idle = Assets->Clip(Asset.Skeleton, "Idle");
		AshAnim::Play(Body, Idle, true);
	}
	const ash::esm::BaseObject* Weapon = Inventory->ItemRecord(Inventory->EquippedWeapon());
	const FString Model = Weapon ? FString(UTF8_TO_TCHAR(Weapon->model.c_str())) : FString();
	if (Body && Model != HeldModel)
	{
		HeldModel = Model;
		if (Held) { Camera->RemoveShowOnlyComponent(Held); Held->DestroyComponent(); Held = nullptr; }
		if (UStaticMesh* Mesh = Weapon ? UAshCombatSubsystem::ItemMesh(this, Model) : nullptr)
		{
			Held = NewObject<UStaticMeshComponent>(this);
			Held->SetStaticMesh(Mesh);
			Held->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Held->SetVisibleInSceneCaptureOnly(true);
			Held->SetLightingChannels(false, true, false);
			Held->SetupAttachment(Body, TEXT("Weapon Bone"));
			Held->RegisterComponent();
			Camera->ShowOnlyComponent(Held);
		}
	}
}

void AAshPortrait::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Dress();
	if (!Body) return;
	const float Length = AshAnim::Length(Idle);
	Time = Length > 0.f ? FMath::Fmod(Time + DeltaTime, Length) : 0.f;
	AshAnim::Seek(Body, Time);
	Body->SetRelativeRotation(FRotator(0.f, Yaw, 0.f));
	Camera->PostProcessSettings.AutoExposureBias = FMath::Log2(FMath::Max(0.01f, CVarPortraitLight.GetValueOnGameThread()));
	Camera->CaptureSceneDeferred();
}
