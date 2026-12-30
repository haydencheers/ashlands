#include "AshPlaces.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshFree.h"
#include "AshUnits.h"
#include "AshWorld.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "ash/esm/Ground.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPlaces, Log, All);

void UAshPlacesSubsystem::Deinitialize()
{
	Clear();
	Super::Deinitialize();
}

void UAshPlacesSubsystem::Clear()
{
	for (auto& [At, A] : Shown) if (AActor* Actor = A.Get()) Actor->Destroy();
	Shown.Reset();
	if (UAshAssetSubsystem* Assets = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshAssetSubsystem>() : nullptr)
		for (const auto& [I, M] : Meshes) if (M) Assets->ForgetSolid(M);
	Meshes.Reset();
}

// The highest pack that has a piece of some name decides about it.
void UAshPlacesSubsystem::Open(const UAshAssetSubsystem& Assets)
{
	Clear();
	OpenedFor = Assets.PackRound();
	From.clear();
	Pieces.Reset();
	ByCell.Reset();
	if (!Assets.PackList()) return;
	TSet<FString> Names;
	for (const ash::pack::Pack& P : Assets.PackList()->packs())
	{
		const FString Id = UTF8_TO_TCHAR(P.id.c_str());
		TArray<uint8> Bytes;
		ash::scatter::List L;
		std::string Err;
		if (!FFileHelper::LoadFileToArray(Bytes, *(FString(UTF8_TO_TCHAR(P.folder.c_str())) / TEXT("pack.json")), FILEREAD_Silent) ||
			!ash::scatter::readScatter({reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())}, P.folder, L, Err) || L.pieces.empty()) continue;
		From.push_back(P);
		int32 Number = 0;
		for (ash::scatter::Piece& Piece : L.pieces)
		{
			bool bKnown = false;
			Names.Add(UTF8_TO_TCHAR(Piece.id.c_str()), &bKnown);
			if (bKnown) continue;
			const int32 I = Pieces.Add({int32(From.size()) - 1, std::move(Piece)});
			for (size_t K = 0; K < Pieces[I].Of.spots.size(); ++K, ++Number)
			{
				const auto& At = Pieces[I].Of.spots[K].at;
				ByCell.FindOrAdd(FIntPoint(FMath::FloorToInt32(At[0] / ash::esm::kCellSize), FMath::FloorToInt32(At[1] / ash::esm::kCellSize))).Add({I, int32(K)});
			}
		}
		UE_LOG(LogAshPlaces, Display, TEXT("%s places %d pieces"), *Id, Number);
	}
}

void UAshPlacesSubsystem::Put(UWorld* W, FIntPoint Cell, UAshAssetSubsystem& Assets)
{
	FActorSpawnParameters S;
	S.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	S.ObjectFlags |= RF_Transient;
	AActor* Holder = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, S);
	Shown.Add(Cell, Holder);
	if (!Holder) return;
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	bool bAnySolid = false;
	for (const FSpot& At : ByCell[Cell])
	{
		const FPiece& P = Pieces[At.Piece];
		TObjectPtr<UStaticMesh>* Mesh = Meshes.Find(At.Piece);
		if (!Mesh) Mesh = &Meshes.Add(At.Piece, Assets.NewPackModel(From[size_t(P.Pack)], P.Of.lods, UTF8_TO_TCHAR(P.Of.id.c_str()), P.Of.shape));
		if (!*Mesh) continue;  // said so in the log
		const ash::scatter::Spot& Spot = P.Of.spots[size_t(At.Spot)];
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Holder);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(*Mesh);
		const bool bSolid = Assets.SolidOf(*Mesh) != nullptr;
		C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		if (bSolid)
		{
			// In the way of who walks, of arrows and spells (they sweep as pawns do) and of what is thrown; not of the eye, so it is never aimed at.
			C->SetCollisionObjectType(ECC_WorldStatic);
			C->SetCollisionResponseToAllChannels(ECR_Ignore);
			for (const ECollisionChannel By : {ECC_Pawn, ECC_PhysicsBody, ECC_WorldDynamic, ECC_Vehicle, ECC_Destructible}) C->SetCollisionResponseToChannel(By, ECR_Block);
			C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			bAnySolid = true;
		}
		C->SetCanEverAffectNavigation(false);
		C->SetGenerateOverlapEvents(false);
		C->SetCastShadow(P.Of.shadow);
		C->SetupAttachment(Root);
		C->SetRelativeTransform(FTransform(AshConvert::Rotation(ash::esm::refRotationMatrix(Spot.turn)), AshConvert::Position(Spot.at, AshConvert::DefaultUnitScale), FVector(Spot.scale)));
		C->RegisterComponent();
	}
	if (!bAnySolid) return;
	// Whoever is where one of them now stands steps out of it: a game saved without the pack, or people the pack knows nothing of.
	AshFree::FreeAll(W);
}

void UAshPlacesSubsystem::Tick(float DeltaTime)
{
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	UWorld* W = GetGameInstance()->GetWorld();
	if (!Assets || !Assets->PacksOn() || !W || !W->IsGameWorld() || !W->HasBegunPlay() || !FAshCellBuilder::IsExteriorUrl(W))
	{
		if (!Shown.IsEmpty() || !Meshes.IsEmpty()) Clear();
		return;
	}
	if (OpenedFor != Assets->PackRound()) Open(*Assets);
	if (For.Get() != W) { Clear(); For = W; }
	if (ByCell.IsEmpty()) return;
	TActorIterator<AAshWorldStreamer> Streamer(W);
	if (!Streamer) return;
	const TArray<FIntPoint> Ready = Streamer->ReadyCells();
	for (auto It = Shown.CreateIterator(); It; ++It)
	{
		if (Ready.Contains(It.Key())) continue;
		if (AActor* A = It.Value().Get()) A->Destroy();
		It.RemoveCurrent();
	}
	for (const FIntPoint& At : Ready)
		if (ByCell.Contains(At) && !Shown.Contains(At)) { Put(W, At, *Assets); break; }  // one cell in a frame
}

int32 UAshPlacesSubsystem::Here() const
{
	int32 N = 0;
	for (const auto& [At, A] : Shown)
		if (const AActor* Actor = A.Get()) { TInlineComponentArray<UStaticMeshComponent*> All(Actor); N += All.Num(); }
	return N;
}

int32 UAshPlacesSubsystem::Solid() const
{
	int32 N = 0;
	for (const auto& [At, A] : Shown)
		if (const AActor* Actor = A.Get())
		{
			TInlineComponentArray<UStaticMeshComponent*> All(Actor);
			for (const UStaticMeshComponent* C : All) N += C->IsCollisionEnabled();
		}
	return N;
}

TArray<UStaticMeshComponent*> UAshPlacesSubsystem::Stands() const
{
	TArray<UStaticMeshComponent*> Out;
	for (const auto& [At, A] : Shown)
		if (const AActor* Actor = A.Get())
		{
			TInlineComponentArray<UStaticMeshComponent*> All(Actor);
			for (UStaticMeshComponent* C : All) if (C->IsCollisionEnabled()) Out.Add(C);
		}
	return Out;
}

int32 UAshPlacesSubsystem::Aimed() const
{
	int32 N = 0;
	for (const auto& [At, A] : Shown)
		if (const AActor* Actor = A.Get())
		{
			TInlineComponentArray<UStaticMeshComponent*> All(Actor);
			for (const UStaticMeshComponent* C : All) N += C->IsCollisionEnabled() && C->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Ignore;
		}
	return N;
}
