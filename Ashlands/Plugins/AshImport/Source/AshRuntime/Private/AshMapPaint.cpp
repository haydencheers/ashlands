#include "AshMapPaint.h"
#include "AshCells.h"
#include "ash/world/LandEdges.h"
#include "AshData.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include "TextureResource.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/map/Painter.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogAshMapPaint, Log, All);

namespace
{
constexpr int64 kMapPaintKeep = 96ll << 20;  // bytes of close-ups kept
constexpr int32 kMapPaintLarge = 128;         // cells across from which the whole picture is half as fine: it would take half a gigabyte

struct FMapPaintJob { FIntPoint Cell; int32 Side; bool bBare = false; bool bSea = false; };  // bSea: nothing there nor in the cells around
struct FMapPaintDone
{
	FIntPoint Cell;
	int32 Side = 0;
	bool bBare = false;
	TArray<TArray<uint8>> Mips;  // BGRA
};

void MapPaintSwap(const ash::image::Image& In, TArray<uint8>& Out)
{
	Out.SetNumUninitialized(int32(In.rgba.size()));
	for (int32 I = 0; I < Out.Num(); I += 4)
	{
		Out[I] = In.rgba[size_t(I) + 2];
		Out[I + 1] = In.rgba[size_t(I) + 1];
		Out[I + 2] = In.rgba[size_t(I)];
		Out[I + 3] = 255;
	}
}

UTexture2D* MapPaintTexture(FIntPoint Size, const TArray<TArray<uint8>>& Mips)
{
	UTexture2D* T = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = Size.X;
	PD->SizeY = Size.Y;
	PD->PixelFormat = PF_B8G8R8A8;
	PD->SetNumSlices(1);
	for (int32 L = 0; L < Mips.Num(); ++L)
	{
		FTexture2DMipMap* Mip = new FTexture2DMipMap(FMath::Max(1, Size.X >> L), FMath::Max(1, Size.Y >> L), 1);
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mip->BulkData.Realloc(Mips[L].Num()), Mips[L].GetData(), Mips[L].Num());
		Mip->BulkData.Unlock();
		PD->Mips.Add(Mip);
	}
	T->SetPlatformData(PD);
	T->SRGB = true;
	T->Filter = TF_Trilinear;
	T->AddressX = TA_Clamp;
	T->AddressY = TA_Clamp;
	T->NeverStream = true;
	T->LODGroup = TEXTUREGROUP_World;
	T->UpdateResource();
	return T;
}

TSharedPtr<FSlateBrush> MapPaintBrush(UTexture2D* T)
{
	TSharedPtr<FSlateBrush> B = MakeShared<FSlateBrush>();
	B->SetResourceObject(T);
	B->ImageSize = FVector2D(T->GetSizeX(), T->GetSizeY());
	return B;
}
}  // namespace

struct FAshMapPaint::FShared
{
	TUniquePtr<ash::map::Painter> Painter;
	FCriticalSection Guard;
	TArray<FMapPaintJob> World, Near, Bare;  // the last is painted first
	TArray<FMapPaintDone> Done;
	TArray<TArray<uint8>> Sea;  // a cell of open sea, once painted
	TSet<const ash::esm::PlacedRef*> Gone;
	int32 Busy = 0;  // cells of the world being painted
	double Spent = 0.0, Began = 0.0;  // seconds of work on the world, and when it began
	int32 Painted = 0;
	int32 Workers = 0;
	int32 WorldSide = 64;
	FIntPoint From = FIntPoint::ZeroValue;  // where the player was
	bool bStop = false;
};

FAshMapPaint::FAshMapPaint() = default;
FAshMapPaint::~FAshMapPaint() { Stop(); }

void FAshMapPaint::Stop()
{
	if (!Shared) return;
	for (;;)  // the painter reads files other subsystems own
	{
		{
			FScopeLock Lock(&Shared->Guard);
			Shared->bStop = true;
			if (Shared->Workers == 0) break;
		}
		FPlatformProcess::Sleep(0.002f);
	}
	Shared.Reset();
}

bool FAshMapPaint::Start(const UGameInstance* GI, FIntPoint MinCell, FIntPoint MaxCell, const TArray<FColor>& Plain)
{
	const UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
	const UAshDataSubsystem* Data = GI->GetSubsystem<UAshDataSubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	if (Shared || !Db || !Data || !Data->IsOwned()) return false;
	Min = MinCell;
	Max = MaxCell;
	const FIntPoint Cells = Max - Min + FIntPoint(1, 1);
	WorldSide = FMath::Max(Cells.X, Cells.Y) > kMapPaintLarge ? kPlain : kPlain * 2;
	const int32 Mips0 = FMath::FloorLog2(uint32(WorldSide)) + 1, Fine = WorldSide / kPlain;
	const FIntPoint Size = Cells * WorldSide;
	TArray<TArray<uint8>> Mips;
	ash::image::Image Level, Next;
	Level.width = uint32(Size.X);
	Level.height = uint32(Size.Y);
	Level.rgba.resize(size_t(Size.X) * Size.Y * 4);
	for (int32 Y = 0; Y < Size.Y; ++Y)
		for (int32 X = 0; X < Size.X; ++X)
		{
			const FColor& C = Plain[(Y / Fine) * (Size.X / Fine) + X / Fine];
			uint8* P = &Level.rgba[(size_t(Y) * Size.X + X) * 4];
			P[0] = C.R; P[1] = C.G; P[2] = C.B; P[3] = 255;
		}
	for (int32 L = 0; L < Mips0; ++L)
	{
		MapPaintSwap(Level, Mips.AddDefaulted_GetRef());
		if (L + 1 == Mips0) break;
		ash::image::downsample(Level, Next);
		Swap(Level, Next);
	}
	Texture.Reset(MapPaintTexture(Size, Mips));
	Brush = MapPaintBrush(Texture.Get());

	Shared = MakeShared<FShared, ESPMode::ThreadSafe>();
	Shared->WorldSide = WorldSide;
	Shared->Painter = MakeUnique<ash::map::Painter>(*Db, Data->Files());
	Shared->Painter->setMade(&FAshCellBuilder::Made());
	// Things outdoors with a script. One that can hide is taken to be hidden until the player has been there.
	TMap<FString, bool> Hides;
	for (const auto& [Grid, Cell] : Db->exteriors())
		for (const ash::esm::PlacedRef& P : Cell.refs)
		{
			const ash::esm::BaseObject* Base = Db->findBase(P.ref.baseId);
			if (!Base || Base->model.empty() || Base->type == ash::esm::BaseType::Npc || Base->type == ash::esm::BaseType::Creature) continue;
			if (Base->script.empty() && !P.ref.persistent) continue;
			const FString Script = UTF8_TO_TCHAR(Base->script.c_str());
			bool* bHides = Hides.Find(Script);
			if (!bHides)
			{
				const ash::script::ScriptRecord* S = Db->findScript(Base->script);
				bHides = &Hides.Add(Script, S && ash::esm::toLowerAscii(S->source).find("disable") != std::string::npos);
			}
			Scripted.Add({&P, FIntPoint(Grid.first, Grid.second), FString::Printf(TEXT("%d,%d#%d#%s"), Grid.first, Grid.second, int32(P.ref.refNum),
				UTF8_TO_TCHAR(ash::esm::toLowerAscii(P.ref.baseId).c_str())), *bHides});
		}
	return true;
}

void FAshMapPaint::Open(const UGameInstance* GI, FIntPoint From, TFunctionRef<bool(FIntPoint)> IsSeen)
{
	if (!Shared) return;
	const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();
	TSet<const ash::esm::PlacedRef*> Now;
	TSet<FIntPoint> Again;
	for (const FScripted& S : Scripted)
	{
		const bool* bDisabled = State ? State->Disabled.Find(S.Key) : nullptr;
		if ((bDisabled ? *bDisabled : S.bHides) || (State && State->Deleted.Contains(S.Key))) Now.Add(S.Ref);
		if (Now.Contains(S.Ref) != Gone.Contains(S.Ref)) Again.Add(S.Cell);
	}
	Gone = MoveTemp(Now);
	{
		FScopeLock Lock(&Shared->Guard);
		Shared->Gone = Gone;
		Shared->From = From;
		if (Shared->World.IsEmpty() && !Shared->Busy) { Shared->Began = FPlatformTime::Seconds(); Shared->Painted = 0; Shared->Spent = 0.0; }
		for (const FIntPoint& C : Again)
			if (Ordered.Contains(C)) Shared->World.Add({C, WorldSide});
		const UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
		const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				const FIntPoint C(X, Y);
				if (Ordered.Contains(C) || !IsSeen(C)) continue;
				Ordered.Add(C);
				FMapPaintJob Job{C, WorldSide};
				Job.bSea = Db != nullptr;
				for (int32 J = -1; J <= 1 && Job.bSea; ++J)
					for (int32 I = -1; I <= 1 && Job.bSea; ++I) Job.bSea = !Db->findExterior(X + I, Y + J) && Db->lands().find({X + I, Y + J}) == Db->lands().end() && !FAshCellBuilder::Ground(X + I, Y + J);
				Shared->World.Add(Job);
			}
		Shared->World.Sort([From](const FMapPaintJob& A, const FMapPaintJob& B) { return (A.Cell - From).SizeSquared() > (B.Cell - From).SizeSquared(); });
	}
	for (const FIntPoint& C : Again) CloseRound += Tiles.Remove(C);
	Changes += Again.Num() > 0;
	bLooking = true;
	Work();
}

// Enough painters for what there is to do. While the map is open the game stands still and has the processor to spare.
void FAshMapPaint::Work()
{
	const int32 Crew = bLooking ? FMath::Clamp(FPlatformMisc::NumberOfCores() - 2, 1, 8) : 2;
	FScopeLock Lock(&Shared->Guard);
	const int32 Need = FMath::Min(Crew, Shared->World.Num() + Shared->Near.Num() + Shared->Bare.Num());
	for (; Shared->Workers < Need; ++Shared->Workers)
		Async(EAsyncExecution::ThreadPool, [S = Shared]
		{
			for (;;)
			{
				FMapPaintJob Job;
				TSet<const ash::esm::PlacedRef*> Gone;
				{
					FScopeLock Turn(&S->Guard);
					// The land around the player comes first, then what is looked at from close by, then the rest.
					const bool bAround = S->World.Num() && (S->World.Last().Cell - S->From).SizeSquared() <= 10 * 10;
					const bool bBare = S->Bare.Num() > 0;
					const bool bNear = bBare || (S->Near.Num() > 0 && !bAround);
					if (S->bStop || (!bNear && S->World.IsEmpty())) { --S->Workers; return; }
					Job = bBare ? S->Bare.Pop(EAllowShrinking::No) : bNear ? S->Near.Pop(EAllowShrinking::No) : S->World.Pop(EAllowShrinking::No);
					if (!bNear) ++S->Busy;
					Gone = S->Gone;
				}
				const double T0 = FPlatformTime::Seconds();
				FMapPaintDone D;
				D.Cell = Job.Cell;
				D.Side = Job.Side;
				D.bBare = Job.bBare;
				if (Job.bSea)  // where there is nothing far and wide one piece of sea is as the next
				{
					FScopeLock Turn(&S->Guard);
					D.Mips = S->Sea;
				}
				if (D.Mips.IsEmpty())
				{
				ash::image::Image Img = S->Painter->paint(Job.Cell.X, Job.Cell.Y, Job.Side, ash::esm::kCellSize / float(Job.Side) * 1.5f,
					[&Gone, &Job](const ash::esm::PlacedRef& R) { return Job.bBare || Gone.Contains(&R); });
				for (;;)
				{
					MapPaintSwap(Img, D.Mips.AddDefaulted_GetRef());
					if (Img.width == 1) break;
					ash::image::Image Half;
					ash::image::downsample(Img, Half);
					Img = MoveTemp(Half);
				}
				}
				FScopeLock Turn(&S->Guard);
				if (Job.bSea && S->Sea.IsEmpty()) S->Sea = D.Mips;
				if (Job.Side == S->WorldSide)
				{
					--S->Busy;
					++S->Painted;
					S->Spent += FPlatformTime::Seconds() - T0;
					if (!S->Busy && S->World.IsEmpty())
						UE_LOG(LogAshMapPaint, Display, TEXT("Map: %d cells painted in %.1f s, %.1f ms each"), S->Painted, FPlatformTime::Seconds() - S->Began, S->Spent * 1000.0 / S->Painted);
				}
				S->Done.Add(MoveTemp(D));
			}
		});
}

void FAshMapPaint::Tick(const TArray<FAshMapWant>& Wanted, bool bOpen)
{
	if (!Shared) return;
	bLooking = bOpen;
	const double Now = FPlatformTime::Seconds();
	TArray<FMapPaintDone> Done;
	{
		FScopeLock Lock(&Shared->Guard);
		const int32 N = FMath::Min(Shared->Done.Num(), 48);  // so many a frame
		for (int32 I = 0; I < N; ++I) Done.Add(MoveTemp(Shared->Done[I]));
		Shared->Done.RemoveAt(0, N);
	}
	for (FMapPaintDone& D : Done)
	{
		if (D.Side != WorldSide)
		{
			(D.bBare ? AskedBare : Asked).Remove(D.Cell);
			FTile& T = (D.bBare ? Bares : Tiles).FindOrAdd(D.Cell);
			T.Texture.Reset(MapPaintTexture(FIntPoint(D.Side, D.Side), D.Mips));
			T.Brush = MapPaintBrush(T.Texture.Get());
			T.Side = D.Side;
			T.Used = Now;
			CloseRound += !D.bBare;
			continue;
		}
		for (int32 L = 0; L < D.Mips.Num(); ++L)
		{
			const uint32 Side = uint32(WorldSide >> L);
			FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(uint32(D.Cell.X - Min.X) * Side, uint32(Max.Y - D.Cell.Y) * Side, 0, 0, Side, Side);
			uint8* Bytes = static_cast<uint8*>(FMemory::Malloc(D.Mips[L].Num()));
			FMemory::Memcpy(Bytes, D.Mips[L].GetData(), D.Mips[L].Num());
			Texture->UpdateTextureRegions(L, 1, Region, Side * 4, 4, Bytes, [](uint8* Data, const FUpdateTextureRegion2D* R) { FMemory::Free(Data); delete R; });
		}
	}

	if (Wanted.Num())
	{
		FScopeLock Lock(&Shared->Guard);
		// What is no longer looked at need not be painted. The most wanted is last.
		for (const FMapPaintJob& J : Shared->Near) Asked.Remove(J.Cell);
		Shared->Near.Reset();
		for (int32 I = Wanted.Num() - 1; I >= 0; --I)
		{
			const FAshMapWant& Want = Wanted[I];
			FTile* T = Tiles.Find(Want.Cell);
			if (T) T->Used = Now;
			if ((T && T->Side >= Want.Side) || Asked.Contains(Want.Cell)) continue;
			Asked.Add(Want.Cell, Want.Side);
			Shared->Near.Add({Want.Cell, Want.Side});
		}
	}
	int64 Bytes = 0;
	for (const auto& [Cell, T] : Tiles) Bytes += int64(T.Side) * T.Side * 16 / 3;
	while (Bytes > kMapPaintKeep)
	{
		FIntPoint Oldest = FIntPoint::ZeroValue;
		double When = Now;
		for (const auto& [Cell, T] : Tiles)
			if (T.Used < When) { When = T.Used; Oldest = Cell; }
		if (When >= Now) break;  // all are being looked at
		Bytes -= int64(Tiles[Oldest].Side) * Tiles[Oldest].Side * 16 / 3;
		Tiles.Remove(Oldest);
		++CloseRound;
	}
	Work();
}

UTexture2D* FAshMapPaint::Bare(FIntPoint Cell, int32 Side, int32& Has)
{
	const FTile* T = Bares.Find(Cell);
	Has = T ? T->Side : 0;
	if (Shared && Has < Side && AskedBare.FindRef(Cell) < Side)
	{
		AskedBare.Add(Cell, Side);
		FScopeLock Lock(&Shared->Guard);
		Shared->Bare.Insert({Cell, Side, true}, 0);  // the first asked for is painted first
	}
	return T ? T->Texture.Get() : nullptr;
}

const FSlateBrush* FAshMapPaint::Close(FIntPoint Cell) const
{
	const FTile* T = Tiles.Find(Cell);
	return T ? T->Brush.Get() : nullptr;
}

int32 FAshMapPaint::Left() const
{
	if (!Shared) return -1;
	FScopeLock Lock(&Shared->Guard);
	return Shared->World.Num() + Shared->Busy + Shared->Done.Num();
}
