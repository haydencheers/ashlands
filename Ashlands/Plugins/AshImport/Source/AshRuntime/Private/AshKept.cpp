// What stays in memory of the player's files: how much (Ash.Kept), and letting go of what has not been used for a while (B-106).
#include "AshAssets.h"

#include "AshActors.h"
#include "AshMoving.h"
#include "AshSound.h"

#include "ash/pack/Solid.h"
#include "ash/vfs/FileSystem.h"

#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshKept, Log, All);

namespace
{
int64 KeptBytes(const UTexture2D* T)
{
	int64 Sum = 0;
	if (const FTexturePlatformData* PD = T ? T->GetPlatformData() : nullptr)
		for (const FTexture2DMipMap& M : PD->Mips) Sum += CalcTextureMipMapSize(PD->SizeX, PD->SizeY, PD->PixelFormat, int32(&M - &PD->Mips[0]));
	return Sum;
}
}

UAshAssetSubsystem::FKept UAshAssetSubsystem::Kept() const
{
	FKept K;
	for (const auto& [Key, M] : Meshes)
		if (M.Mesh) { ++K.Models; K.ModelBytes += const_cast<UStaticMesh*>(M.Mesh.Get())->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal); }
	for (const auto& [Key, T] : Textures) if (T) { ++K.Pictures; K.PictureBytes += KeptBytes(T); }
	for (const auto& [Key, T] : PackTextures) if (T.Texture) { ++K.PackPictures; K.PictureBytes += T.Bytes; }
	for (const auto& [Key, P] : SoundData) if (P) { ++K.Sounds; K.SoundBytes += P->Samples.GetAllocatedSize(); }
	for (const auto& [Key, A] : Actors) if (A.Mesh) { ++K.People; K.PeopleBytes += const_cast<USkeletalMesh*>(A.Mesh.Get())->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal); }
	for (const auto& [Key, C] : Clips) if (C) { ++K.Clips; K.ClipBytes += C->Keys.GetAllocatedSize(); }
	K.Materials = Materials.Num();
	return K;
}

static FAutoConsoleCommandWithWorldAndArgs GAshKeptCmd(TEXT("Ash.Kept"), TEXT("Ash.Kept [name]: log how many models, pictures, sounds, people and movements are in memory, and how large they are"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(W);
		if (!Assets) return;
		const UAshAssetSubsystem::FKept K = Assets->Kept();
		constexpr double MB = 1024.0 * 1024.0;
		UE_LOG(LogAshKept, Display, TEXT("Kept %s: %d models %.0f MB, %d pictures and %d of packs %.0f MB, %d materials, %d sounds %.0f MB, %d people %.0f MB, %d movements %.0f MB; the game %llu MB"), A.Num() ? *A[0] : TEXT(""),
			K.Models, K.ModelBytes / MB, K.Pictures, K.PackPictures, K.PictureBytes / MB, K.Materials, K.Sounds, K.SoundBytes / MB, K.People, K.PeopleBytes / MB, K.Clips, K.ClipBytes / MB, FPlatformMemory::GetStats().UsedPhysical >> 20);
	}));

// ---------------------------------------------------------------------------------------------
// Letting go. What nothing in the world shows, and nothing has shown for ash.LetGo minutes, leaves the stores of UAshAssetSubsystem; the
// engine's garbage collector then frees it, and whoever asks for it again gets it built anew. Looked at every minute and before each
// change of place (whose own collection follows at once).

static TAutoConsoleVariable<float> CVarAshLetGo(TEXT("ash.LetGo"), 10.f, TEXT("Minutes after which models, pictures, sounds and people nobody shows any more are let go of; 0: never"));

void UAshAssetSubsystem::StartLettingGo()
{
	LetGoTick = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float) { LetGo(); return true; }), 60.f);
	LetGoLoad = FCoreUObjectDelegates::PreLoadMap.AddWeakLambda(this, [this](const FString&) { LetGo(); });
}

void UAshAssetSubsystem::StopLettingGo()
{
	FTSTicker::GetCoreTicker().RemoveTicker(LetGoTick);
	FCoreUObjectDelegates::PreLoadMap.Remove(LetGoLoad);
}

float UAshAssetSubsystem::ModelRadius(const std::string& ModelPath)
{
	const FString Key(UTF8_TO_TCHAR(ModelPath.c_str()));
	if (const float* Known = Radii.Find(Key)) return *Known;
	const FAshRuntimeMesh& M = StaticMesh(ModelPath);
	return Radii.Add(Key, !M.Mesh || M.bEditorOnly ? -1.f : float(M.Mesh->GetBounds().SphereRadius));
}

int32 UAshAssetSubsystem::LetGo()
{
	const double Age = double(CVarAshLetGo.GetValueOnGameThread()) * 60.0, Now = FPlatformTime::Seconds();
	if (Age <= 0.0) return 0;
	// What is to be seen, in whatever world.
	TSet<const UObject*> Shown;
	TSet<const FAshMovingModel*> Moved;
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It) if (!It->IsTemplate() && It->GetStaticMesh()) Shown.Add(It->GetStaticMesh());
	for (TObjectIterator<USkinnedMeshComponent> It; It; ++It) if (!It->IsTemplate() && It->GetSkinnedAsset()) Shown.Add(It->GetSkinnedAsset());
	for (TObjectIterator<UAshMovingComponent> It; It; ++It) if (!It->IsTemplate()) Moved.Add(It->GetModel());
	const auto IsOld = [&](const TCHAR* Kind, const FString& Key, bool bShown)
	{
		double& Seen = LastSeen.FindOrAdd(Kind + Key, Now);
		if (bShown) Seen = Now;
		if (Now - Seen <= Age) return false;
		LastSeen.Remove(Kind + Key);
		return true;
	};
	int32 Gone = 0;

	// Models. Several keys may share one mesh (with and without packs): it stays for all of them.
	TSet<const UObject*> Stays;
	for (const auto& [Key, M] : Meshes) if (!M.Mesh || Shown.Contains(M.Mesh) || FarModels.Contains(M.Mesh)) Stays.Add(M.Mesh);
	for (auto It = Meshes.CreateIterator(); It; ++It)
	{
		UStaticMesh* M = It.Value().Mesh;
		if (!M || !IsOld(TEXT("m|"), It.Key(), Stays.Contains(M))) continue;
		MeshSource.Remove(M);
		Solids.Remove(M);
		It.RemoveCurrent();
		++Gone;
	}
	// Removed under one key, still there under another: it needs its source again.
	for (const auto& [Key, M] : Meshes)
		if (M.Mesh && !MeshSource.Contains(M.Mesh) && Key.Contains(TEXT("meshes/")))
		{
			FString Path = Key.RightChop(7);
			const bool bAttached = Path.Contains(TEXT("|attached"));
			if (int32 Bar; Path.FindChar(TEXT('|'), Bar)) Path.LeftInline(Bar);
			MeshSource.Add(M.Mesh, {std::string(TCHAR_TO_UTF8(*Path)), bAttached});
		}
	for (auto It = MovingModels.CreateIterator(); It; ++It)
		if (It.Value() && IsOld(TEXT("v|"), It.Key(), Moved.Contains(It.Value().Get()))) { It.RemoveCurrent(); ++Gone; }
	MovingMeshes.Reset();
	for (const auto& [Key, M] : HeldBows) if (M) for (const FAshMovingModel::FPiece& P : M->Pieces) if (P.Seen) MovingMeshes.Add(P.Seen);
	for (const auto& [Key, M] : MovingModels)
		if (M) for (const FAshMovingModel::FPiece& P : M->Pieces) { if (P.Seen) MovingMeshes.Add(P.Seen); if (P.Solid) MovingMeshes.Add(P.Solid); }

	// People and creatures; their movements go with the last of their kind.
	TSet<FString> Skeletons;
	for (auto It = Actors.CreateIterator(); It; ++It)
	{
		if (It.Value().Mesh && IsOld(TEXT("a|"), It.Key(), Shown.Contains(It.Value().Mesh))) { It.RemoveCurrent(); ++Gone; continue; }
		Skeletons.Add(FString(UTF8_TO_TCHAR(ash::vfs::FileSystem::normalize(It.Value().Skeleton).c_str())));
	}
	const auto Known = [&Skeletons](const FString& Key) { int32 Slash; return Skeletons.Contains(Key.FindLastChar(TEXT('/'), Slash) ? Key.Left(Slash) : Key); };
	for (auto It = Clips.CreateIterator(); It; ++It)
		if (!Known(It.Key())) { ClipInfo.Remove(It.Key()); It.RemoveCurrent(); ++Gone; }
	for (auto It = SkeletonAnims.CreateIterator(); It; ++It)
		if (!Skeletons.Contains(It.Key())) It.RemoveCurrent();

	// Surfaces that no model left has, and pictures that no surface left shows.
	TSet<const UObject*> Used;
	const auto Wears = [&Used](const auto& Materials) { for (const auto& M : Materials) Used.Add(M.MaterialInterface); };
	for (const auto& [Key, M] : Meshes) if (M.Mesh) Wears(M.Mesh->GetStaticMaterials());
	for (const UStaticMesh* M : MovingMeshes) if (M) Wears(M->GetStaticMaterials());
	for (const auto& [Key, A] : Actors) if (A.Mesh) Wears(A.Mesh->GetMaterials());
	for (const UObject* O : Shown)
	{
		if (const UStaticMesh* M = Cast<UStaticMesh>(O)) Wears(M->GetStaticMaterials());
		else if (const USkeletalMesh* K = Cast<USkeletalMesh>(O)) Wears(K->GetMaterials());
	}
	bool bPackPart = false;
	for (auto It = Materials.CreateIterator(); It; ++It)
		if (It.Value() && !Used.Contains(It.Value()) && IsOld(TEXT("s|"), It.Key(), false)) { bPackPart |= It.Key().StartsWith(TEXT("pack|")); It.RemoveCurrent(); ++Gone; }
	if (bPackPart) PackBodyParts.Reset();  // they name their surfaces by these keys; read again when wanted
	TSet<const UObject*> Pictures;
	for (const auto& [Key, M] : Materials)
		if (const UMaterialInstance* MI = Cast<UMaterialInstance>(M.Get()))
			for (const FTextureParameterValue& P : MI->TextureParameterValues) Pictures.Add(P.ParameterValue);
	for (auto It = Textures.CreateIterator(); It; ++It)
		// Pictures of things and in books are on the screen's own brushes, which nobody counts: they are small, and stay.
		if (It.Value() && It.Key().StartsWith(TEXT("textures/")) && IsOld(TEXT("t|"), It.Key(), Pictures.Contains(It.Value()))) { It.RemoveCurrent(); ++Gone; }
	if (!bPackReading && PackQueue.IsEmpty())
		for (auto It = PackTextures.CreateIterator(); It; ++It)
		{
			FAshPackTexture& T = It.Value();
			T.Users.RemoveAll([](const auto& U) { return !U.Key.IsValid(); });
			if (T.Users.Num()) continue;
			PackBytes -= T.Bytes;  // makes room under the allowance for large ones again
			It.RemoveCurrent();
			++Gone;
		}

	// Sounds: by when they were last asked for (UAshAssetSubsystem::Sound). What plays is held by its player.
	for (auto It = SoundWaves.CreateIterator(); It; ++It)
		if (It.Value() && IsOld(TEXT("w|"), It.Key(), false)) { It.RemoveCurrent(); ++Gone; }
	TSet<const FAshPcm*> Heard;
	for (const auto& [Key, W] : SoundWaves) if (W) Heard.Add(W->GetPcm());
	for (auto It = SoundData.CreateIterator(); It; ++It) if (It.Value() && !Heard.Contains(It.Value().Get())) It.RemoveCurrent();
	LetGoSoFar += Gone;
	if (Gone) UE_LOG(LogAshKept, Display, TEXT("Let go of %d things nobody has shown for %.1f minutes, in %.1f ms"), Gone, Age / 60.0, (FPlatformTime::Seconds() - Now) * 1000.0);
	return Gone;
}

static FAutoConsoleCommandWithWorld GAshLetGoCmd(TEXT("Ash.LetGoNow"), TEXT("Let go of what has not been shown for ash.LetGo minutes, and free it now"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(W);
		if (!Assets) return;
		Assets->LetGo();
		GEngine->ForceGarbageCollection(true);
	}));
