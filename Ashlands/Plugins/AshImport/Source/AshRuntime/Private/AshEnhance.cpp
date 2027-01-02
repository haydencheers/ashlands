#include "AshEnhance.h"

#include "AshEnhanceCard.h"
#include "AshAssets.h"
#include "AshData.h"
#include "AshGamepad.h"
#include "AshListWindow.h"
#include "AshMods.h"
#include "AshOptions.h"
#include "AshSave.h"

#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/CriticalSection.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeGPU.h"
#include "ash/image/Encode.h"
#include "ash/image/Image.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/Relief.h"
#include "ash/pack/Pack.h"
#include <atomic>
#include <map>

#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshEnhance, Log, All);

namespace
{
std::string EnhanceUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString EnhanceText(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
using ash::image::Image;

// What is not a surface of the world: pages, maps, the sky, water, light of spells, pictures of the constellations.
bool IsSurface(const FString& P)
{
	if (!P.StartsWith(TEXT("textures/"))) return false;
	const FString N = P.RightChop(9);
	for (const TCHAR* Dir : {TEXT("levelup/"), TEXT("water/"), TEXT("sky/"), TEXT("bookart/"), TEXT("landscape/map")}) if (N.StartsWith(Dir)) return false;
	for (const TCHAR* Start : {TEXT("menu_"), TEXT("tx_menu"), TEXT("tx_sky"), TEXT("tx_sun"), TEXT("tx_moon"), TEXT("tx_masser"), TEXT("tx_secunda"), TEXT("tx_star"), TEXT("tx_cursor"), TEXT("vfx_"), TEXT("tx_vfx"),
			TEXT("target"), TEXT("detect_"), TEXT("door_icon"), TEXT("compass"), TEXT("scroll"), TEXT("tx_raindrop"), TEXT("tx_snow_flake"), TEXT("tx_bm_sky"), TEXT("tx_fire"), TEXT("tx_smoke"), TEXT("tx_spark")})
		if (N.StartsWith(Start)) return false;
	return !N.Contains(TEXT("cursor")) && !N.Contains(TEXT("_sky_")) && !N.Contains(TEXT("water0"));
}

// Walls made of many stones. Single stones (a doorstep) and plaster only get ragged from it.
bool IsStones(const FString& P)
{
	const FString N = FPaths::GetBaseFilename(P);
	if (N.Contains(TEXT("stucco")) || N.Contains(TEXT("floor")) || N.Contains(TEXT("edge"))) return false;
	return (N.Contains(TEXT("wall")) && (N.Contains(TEXT("stone")) || N.Contains(TEXT("brick")) || N.Contains(TEXT("rubble")))) || N.Contains(TEXT("drystone")) || N.Contains(TEXT("rough_stone_wall")) || N.EndsWith(TEXT("s_rough_stone"));
}
}  // namespace

// The two models, and how a picture goes through them piece by piece. Used by one worker at a time.
struct FAshNets
{
	struct FNet
	{
		TSharedPtr<FAshCardModel> Own;                        // in a queue of its own, or:
		TSharedPtr<UE::NNE::IModelInstanceRunSync> Run;       // the engine's way
		bool Is() const { return Own || Run; }
		int32 Side = 0, Border = 0, Times = 1;
		TArray<float> In, Out;
	};
	FNet Large, Lie, High;
	TArray<TObjectPtr<UNNEModelData>> Data;
	TArray<TArray64<uint8>> Files;
	bool bOnCard = false;
	FString Trouble;
	std::atomic<bool> bStop{false};
	int32 Again = 0;          // pieces done once more
	bool bNoNumbers = false;  // one never came right: that picture stays as it is
	FCriticalSection Turn;  // one picture at a time on the card; reading and packing go on beside it

	static bool OpenOne(FNet& N, const TArray64<uint8>& File, TObjectPtr<UNNEModelData> D, int32 Side, int32 Border, int32 Times, bool& bCard, FString& Why)
	{
		using namespace UE::NNE;
		N.Side = Side; N.Border = Border; N.Times = Times;
		N.In.SetNumUninitialized(Side * Side * 3);
		N.Out.SetNumUninitialized(Side * Times * Side * Times * 3);
		FString Not;
		if (!FParse::Param(FCommandLine::Get(), TEXT("AshEnhanceShared")) && (N.Own = FAshCardModel::Open(File, Side, Side * Times, Not))) { bCard = true; return true; }
		UE_LOG(LogAshEnhance, Display, TEXT("Larger pictures have no queue of their own: %s"), *Not);
		if (const TWeakInterfacePtr<INNERuntimeGPU> Gpu = GetRuntime<INNERuntimeGPU>(TEXT("NNERuntimeORTDml")); Gpu.IsValid() && Gpu->CanCreateModelGPU(D) == EResultStatus::Ok)
			if (const TSharedPtr<IModelGPU> M = Gpu->CreateModelGPU(D)) { N.Run = M->CreateModelInstanceGPU(); bCard = N.Run.IsValid(); }
		if (!N.Run)
			if (const TWeakInterfacePtr<INNERuntimeCPU> Cpu = GetRuntime<INNERuntimeCPU>(TEXT("NNERuntimeORTCpu")); Cpu.IsValid() && Cpu->CanCreateModelCPU(D) == EResultStatus::Ok)
				if (const TSharedPtr<IModelCPU> M = Cpu->CreateModelCPU(D)) { N.Run = M->CreateModelInstanceCPU(); bCard = false; }
		if (!N.Run) { Why = TEXT("This computer cannot run what makes the pictures larger."); return false; }
		const FTensorShape Shape = FTensorShape::Make({1u, 3u, uint32(Side), uint32(Side)});
		if (N.Run->SetInputTensorShapes({Shape}) != EResultStatus::Ok) { Why = TEXT("What makes the pictures larger does not take them."); N.Run.Reset(); return false; }
		return true;
	}

	bool Open()
	{
		if (Large.Is() && Lie.Is() && High.Is()) return true;
		if (!Trouble.IsEmpty() || Data.Num() < 3) return false;
		const double T0 = FPlatformTime::Seconds();
		const bool bOk = OpenOne(Large, Files[0], Data[0], 128, 24, 4, bOnCard, Trouble) && OpenOne(Lie, Files[1], Data[1], 288, 16, 1, bOnCard, Trouble) && OpenOne(High, Files[2], Data[2], 288, 16, 1, bOnCard, Trouble);
		UE_LOG(LogAshEnhance, Display, TEXT("Larger pictures: %s, ready in %.1f s"), bOk ? bOnCard ? TEXT("made by the graphics card") : TEXT("made by the processor (slow)") : *Trouble, FPlatformTime::Seconds() - T0);
		return bOk;
	}

	// In pieces that overlap; the picture goes on at its edges as it does on a wall.
	bool Through(FNet& N, const Image& From, Image& To)
	{
		const int32 W = int32(From.width), H = int32(From.height), S = N.Side, B = N.Border, Step = S - 2 * B, K = N.Times;
		To.width = uint32(W * K); To.height = uint32(H * K); To.hasAlpha = false;
		To.rgba.assign(size_t(To.width) * To.height * 4, 255);
		for (int32 Y0 = 0; Y0 < H; Y0 += Step)
			for (int32 X0 = 0; X0 < W; X0 += Step)
			{
				if (bStop) return false;
				for (int32 Y = 0; Y < S; ++Y)
				{
					const size_t Row = size_t(((Y0 + Y - B) % H + H) % H) * size_t(W);
					for (int32 X = 0; X < S; ++X)
					{
						const uint8_t* P = &From.rgba[(Row + size_t(((X0 + X - B) % W + W) % W)) * 4];
						for (int32 C = 0; C < 3; ++C) N.In[(C * S + Y) * S + X] = P[C] / 255.f;
					}
				}
				const UE::NNE::FTensorBindingCPU In{N.In.GetData(), uint64(N.In.Num()) * sizeof(float)}, Out{N.Out.GetData(), uint64(N.Out.Num()) * sizeof(float)};
				// Now and then (one piece in six hundred on the card we tried) what comes back is no number at all: that piece is done again.
				const auto Sound = [&N] { for (const float V : N.Out) if (!FMath::IsFinite(V)) return false; return true; };
				bool bGood = false;
				for (int32 Try = 0; Try < 6 && !bGood; ++Try)
				{
					if (!(N.Own ? N.Own->Run(N.In.GetData(), N.Out.GetData()) : N.Run->RunSync({In}, {Out}) == UE::NNE::EResultStatus::Ok)) { Trouble = TEXT("What makes the pictures larger stopped working."); return false; }
					bGood = Sound();
					Again += !bGood;
				}
				if (!bGood) { bNoNumbers = true; return false; }
				const int32 Wide = FMath::Min(Step, W - X0) * K, Tall = FMath::Min(Step, H - Y0) * K, Q = S * K;
				for (int32 Y = 0; Y < Tall; ++Y)
					for (int32 X = 0; X < Wide; ++X)
					{
						uint8_t* P = &To.rgba[(size_t(Y0 * K + Y) * To.width + size_t(X0 * K + X)) * 4];
						for (int32 C = 0; C < 3; ++C) P[C] = uint8_t(FMath::Clamp(N.Out[(C * Q + Y + B * K) * Q + X + B * K] * 255.f + 0.5f, 0.f, 255.f));
					}
			}
		return true;
	}
};

namespace
{
enum class EMade : uint8 { Yes, NotForUs, Failed, Stopped };
struct FMade { EMade How = EMade::Failed; FString Why; double Seconds = 0; };

bool KeepFile(const FString& File, const std::vector<uint8_t>& Bytes)
{
	const FString Half = File + TEXT(".part");
	return !Bytes.empty() && FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(Bytes.data(), int64(Bytes.size())), *Half) && IFileManager::Get().Move(*File, *Half, true, true);
}

// On a worker: one picture from the data's bytes to our files.
FMade MakePicture(FAshNets* Nets, const std::string& Name, const std::vector<uint8_t>& Bytes, const FString& File, int32 Times, bool bStones, bool bPlain)
{
	FMade Out;
	Image Img, Big, Lie, High;
	std::string Err;
	if (!ash::image::decodeTexture(Name, Bytes.data(), Bytes.size(), Img, Err)) { Out.How = EMade::NotForUs; Out.Why = EnhanceText(Err); return Out; }
	const auto Fits = [](uint32_t S) { return S >= 16 && FMath::IsPowerOfTwo(S); };
	if (!Fits(Img.width) || !Fits(Img.height) || FMath::Max(Img.width, Img.height) > 512) { Out.How = EMade::NotForUs; Out.Why = FString::Printf(TEXT("%u x %u"), Img.width, Img.height); return Out; }
	if (bPlain)  // tests, where no card is: each point four times or sixteen
	{
		Big.width = Img.width * Times; Big.height = Img.height * Times;
		Big.rgba.resize(size_t(Big.width) * Big.height * 4);
		for (uint32 Y = 0; Y < Big.height; ++Y) for (uint32 X = 0; X < Big.width; ++X) FMemory::Memcpy(&Big.rgba[(size_t(Y) * Big.width + X) * 4], &Img.rgba[(size_t(Y / Times) * Img.width + X / Times) * 4], 4);
		High = Lie = Big;
		for (size_t I = 0; I < Lie.rgba.size(); I += 4) { Lie.rgba[I] = Lie.rgba[I + 1] = 128; Lie.rgba[I + 2] = 255; }
	}
	else
	{
		FScopeLock One(&Nets->Turn);
		Nets->bNoNumbers = false;
		const auto Broken = [&Out, Nets] { if (Nets->bNoNumbers) { Out.How = EMade::NotForUs; return Out; } Out.How = Nets->bStop ? EMade::Stopped : EMade::Failed; Out.Why = Nets->Trouble; return Out; };
		if (!Nets->Open() || !Nets->Through(Nets->Large, Img, Big)) return Broken();
		if (Times == 2) { Image Half; ash::image::downsample(Big, Half); Big = MoveTemp(Half); }
		if (!Nets->Through(Nets->Lie, Big, Lie) || (bStones && !Nets->Through(Nets->High, Big, High))) return Broken();
		for (size_t I = 1; I < Lie.rgba.size(); I += 4) Lie.rgba[I] = uint8_t(255 - Lie.rgba[I]);  // ours have green upwards
	}
	if (Img.hasAlpha)
	{
		const std::vector<uint8_t> A = ash::image::largerAlpha(Img, uint32_t(Times));
		if (A.size() * 4 == Big.rgba.size()) for (size_t I = 0; I < A.size(); ++I) Big.rgba[I * 4 + 3] = A[I];
		Big.hasAlpha = true;
	}
	// The picture itself last: where it is, the rest is too.
	const bool bKept = KeepFile(File + TEXT("_n.dds"), ash::image::encodeDds(Lie, ash::image::Packed::Bc5))
		&& (!bStones || KeepFile(File + TEXT("_h.dds"), ash::image::encodeDds(High, ash::image::Packed::Bc7)))
		&& KeepFile(File + TEXT("_bc.dds"), ash::image::encodeDds(Big, ash::image::Packed::Bc7));
	Out.How = bKept ? EMade::Yes : EMade::Failed;
	if (!bKept) Out.Why = TEXT("The larger pictures cannot be written: is the disk full?");
	return Out;
}

// The same for the stones of a model. Heights: by the plain name of a picture, where its heights lie.
FMade MakeStones(const std::vector<uint8_t>& Bytes, const FString& File, const TMap<FString, FString>& Heights)
{
	FMade Out;
	Out.How = EMade::NotForUs;
	ash::nif::NifFile Nif;
	ash::nif::NifError Err;
	if (!Nif.parse(Bytes.data(), Bytes.size(), Err)) { Out.Why = EnhanceText(Err.message); return Out; }
	Nif.turn("NightDaySwitch", 0);
	Nif.turn("HerbalismSwitch", 0);
	ash::nif::ExtractOptions Extract;
	Extract.ignoreRootNodeTransform = true;
	std::vector<ash::nif::MeshPart> Parts;
	UAshEnhance::Seen(ash::nif::extractMeshes(Nif, Extract), Parts);
	std::map<std::string, std::unique_ptr<ash::nif::HeightPicture>> Known;
	const auto Of = [&](const std::string& Texture) -> const ash::nif::HeightPicture*
	{
		if (const auto It = Known.find(Texture); It != Known.end()) return It->second.get();
		std::unique_ptr<ash::nif::HeightPicture>& H = Known[Texture];
		const FString* At = Heights.Find(FPaths::GetBaseFilename(EnhanceText(Texture).Replace(TEXT("\\"), TEXT("/"))).ToLower());
		TArray<uint8> Dds;
		Image Img;
		std::string Why;
		if (!At || !FFileHelper::LoadFileToArray(Dds, **At) || !ash::image::decodeDds(Dds.GetData(), size_t(Dds.Num()), Img, Why)) return nullptr;
		H = std::make_unique<ash::nif::HeightPicture>();
		H->width = Img.width;
		H->height = Img.height;
		H->high.resize(size_t(Img.width) * Img.height);
		for (size_t I = 0; I < H->high.size(); ++I) H->high[I] = Img.rgba[I * 4];
		return H.get();
	};
	ash::nif::ReliefOptions How;
	How.depth = 10.f;
	How.mostCorners = 40000;
	// A pedestal or a torch stand is no wall: joints as deep as a hand would eat it up.
	FBox3f Box(ForceInit);
	for (const ash::nif::MeshPart& P : Parts) for (const ash::nif::Vec3& V : P.positions) Box += FVector3f(V[0], V[1], V[2]);
	if (Parts.empty() || Box.GetSize().GetMax() < 200.f) return Out;
	if (Parts.empty() || !ash::nif::raiseRelief(Parts, Of, How)) return Out;
	std::vector<bool> Raised;
	for (const ash::nif::MeshPart& P : Parts) Raised.push_back(!P.skinned && Of(P.material.baseTexture) != nullptr);
	Out.How = KeepFile(File + TEXT(".stones"), ash::nif::packRelief(Parts, Raised)) ? EMade::Yes : EMade::Failed;
	if (Out.How == EMade::Failed) Out.Why = TEXT("The raised stones cannot be written: is the disk full?");
	return Out;
}
}  // namespace

UAshEnhance* UAshEnhance::Get(const UObject* WorldContext)
{
	const UGameInstance* GI = UGameplayStatics::GetGameInstance(WorldContext);
	return GI ? GI->GetSubsystem<UAshEnhance>() : nullptr;
}

void UAshEnhance::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bPlain = FParse::Param(FCommandLine::Get(), TEXT("AshEnhancePlain")) || !FApp::CanEverRender();  // (tests: nothing to see, and no card)
	bOn = AshOptions::Number(TEXT("Enhance"), 0.f) > 0.f || FParse::Param(FCommandLine::Get(), TEXT("AshEnhance"));
	Larger = AshOptions::Number(TEXT("EnhanceTimes"), 2.f) > 3.f ? 4 : 2;
	Ticks = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAshEnhance::Tick), 0.05f);
}

void UAshEnhance::Deinitialize()
{
	FTSTicker::RemoveTicker(Ticks);
	if (Nets) Nets->bStop = true;  // the worker keeps it until it has seen this
	if (bPlain) IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Folder()), false, true);
	Super::Deinitialize();
}

FString UAshEnhance::Folder() const
{
	FString Root;
	if (!FParse::Value(FCommandLine::Get(), TEXT("AshEnhanced="), Root)) Root = FPaths::ProjectSavedDir() / (bPlain ? FString::Printf(TEXT("EnhancedTest/%u"), FPlatformProcess::GetCurrentProcessId()) : FString(TEXT("Enhanced")));
	return Root / FString::Printf(TEXT("%dx"), Larger);
}

bool UAshEnhance::OfMod(const FString& Name) const
{
	const AshMods::FActive* Mod = AshMods::Active().FindByPredicate([&Name](const AshMods::FActive& A) { return A.Name == Name; });
	return AshOptions::Number(*FString::Printf(TEXT("EnhanceMod%08x"), FCrc::StrCrc32(*Name.ToLower())), Name.IsEmpty() || (Mod && Mod->Slot) ? 1.f : 0.f) > 0.f;
}

void UAshEnhance::SetMod(const FString& Name, bool b)
{
	AshOptions::SetNumber(*FString::Printf(TEXT("EnhanceMod%08x"), FCrc::StrCrc32(*Name.ToLower())), b ? 1.f : 0.f);
	Wanted.Reset();
}

bool UAshEnhance::Wants(const FString& Picture)
{
	if (Picture.IsEmpty()) return false;
	if (const bool* Known = Wanted.Find(Picture)) return *Known;
	bool bYes = false;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (ash::vfs::Hit Where; Data && Data->IsOwned() && IsSurface(Picture) && Data->Files().find(EnhanceUtf8(Picture), Where) && Where.layer)
	{
		const FString From = FPaths::ConvertRelativePathToFull(EnhanceText(Where.layer->name())), Own = FPaths::ConvertRelativePathToFull(UAshDataSubsystem::DataDir());
		FString Mod, Its;
		// The mod whose own folder it lies in (a plugin may lie beside the folders of others); of several plugins in one folder the one that brings land or things speaks for all.
		for (const AshMods::FActive& A : AshMods::Active())
			if (!FPaths::IsSamePath(A.Folder, Own) && (FPaths::IsSamePath(A.Folder, From) || FPaths::IsUnderDirectory(From, A.Folder)))
				if (A.Folder.Len() > Its.Len() || (A.Folder == Its && A.Slot)) { Mod = A.Name; Its = A.Folder; }
		// Loose files somebody put over the game's own are not touched: they are there because they are better.
		bYes = Mod.IsEmpty() ? !Data->Files().replacedByMod(EnhanceUtf8(Picture)) && OfMod(FString()) : OfMod(Mod);
	}
	Wanted.Add(Picture, bYes);
	return bYes;
}

// Named after the picture, and after where it came from: another mod's picture of the same name is another file.
FString UAshEnhance::FileFor(const FString& Picture) const
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	ash::vfs::Hit Where;
	if (!Data || !Data->Files().find(EnhanceUtf8(Picture), Where) || !Where.layer) return FString();
	const FString From = FString::Printf(TEXT("%s|%s|%llu"), *Picture, *FPaths::GetCleanFilename(EnhanceText(Where.layer->name())).ToLower(), (unsigned long long)Where.ref.size);
	return Folder() / FString::Printf(TEXT("%s_%08x"), *FPaths::GetBaseFilename(Picture), FCrc::StrCrc32(*From));
}

bool UAshEnhance::There(const FString& File)
{
	if (!bKnown)
	{
		bKnown = true;
		Made.Reset();
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("*")), true, false);
		for (FString& F : Files) if (F.RemoveFromEnd(TEXT("_bc.dds")) || F.EndsWith(TEXT(".stones"))) Made.Add(F);
	}
	return Made.Contains(FPaths::GetCleanFilename(File));
}

bool UAshEnhance::Has(const FString& Picture) { return bOn && Wants(Picture) && There(FileFor(Picture)); }

void UAshEnhance::ShowFor(UMaterialInstanceDynamic* MI, const FString& Picture, bool bBumps)
{
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	const FString File = FileFor(Picture);
	if (!MI || !Assets || File.IsEmpty()) return;
	Assets->PackTexture(EnhanceUtf8(File + TEXT("_bc.dds")), true, MI, TEXT("BaseTexture"));
	if (bBumps) Assets->PackTexture(EnhanceUtf8(File + TEXT("_n.dds")), false, MI, TEXT("NormalMap"));
}

void UAshEnhance::Follow(UMaterialInstanceDynamic* MI, const FString& Picture, bool bBumps)
{
	if (!MI || !Wants(Picture)) return;
	auto& U = Users.FindOrAdd(Picture);
	U.RemoveAll([](const auto& Was) { return !Was.Key.IsValid(); });
	U.Add({MI, bBumps});
	if (Has(Picture)) ShowFor(MI, Picture, bBumps);
}

const ash::pack::PackMaterial* UAshEnhance::Ground(const FString& Picture)
{
	if (!Has(Picture)) return nullptr;
	const FString File = FileFor(Picture);
	std::shared_ptr<ash::pack::PackMaterial>& M = Grounds.FindOrAdd(File);
	if (!M)
	{
		M = std::make_shared<ash::pack::PackMaterial>();
		M->type = "opaque";
		M->baseColor = EnhanceUtf8(File + TEXT("_bc.dds"));
		M->normal = EnhanceUtf8(File + TEXT("_n.dds"));
	}
	return M.get();
}

// As they are seen standing in the world (UAshAssetSubsystem::StaticMesh).
void UAshEnhance::Seen(const std::vector<ash::nif::MeshPart>& All, std::vector<ash::nif::MeshPart>& Out)
{
	for (const ash::nif::MeshPart& P : All) if (!P.skinned && !P.hidden && !P.collision && !P.editorMarker && !P.triangles.empty()) Out.push_back(P);
}

bool UAshEnhance::Raise(const FString& Model, std::vector<ash::nif::MeshPart>& Parts)
{
	const FString File = FileFor(Model) + TEXT(".stones");
	TArray<uint8> Bytes;
	return bOn && There(File) && FFileHelper::LoadFileToArray(Bytes, *File) && ash::nif::unpackRelief(std::vector<uint8_t>(Bytes.GetData(), Bytes.GetData() + Bytes.Num()), Parts);
}

bool UAshEnhance::OpenNets()
{
	if (bPlain) return true;
	if (bOpened) return Nets.IsValid();
	bOpened = true;
	const FString From = FPaths::ProjectContentDir() / TEXT("Ashlands/Enhance");
	Nets = MakeShared<FAshNets, ESPMode::ThreadSafe>();
	for (const TCHAR* Name : {TEXT("Larger.onnx"), TEXT("Bumps.onnx"), TEXT("Heights.onnx")})
	{
		TArray64<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *(From / Name))) { Count.Trouble = FString::Printf(TEXT("%s is missing."), *(From / Name)); UE_LOG(LogAshEnhance, Warning, TEXT("%s"), *Count.Trouble); Nets.Reset(); return false; }
		UNNEModelData* D = NewObject<UNNEModelData>(this);
		D->Init(TEXT("onnx"), Bytes);
		NetData.Add(D);
		Nets->Files.Add(MoveTemp(Bytes));
	}
	Nets->Data = NetData;
	return true;
}

void UAshEnhance::Begin(const FString& Thing)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	std::vector<uint8_t> Bytes;
	std::string Err;
	const FString File = FileFor(Thing);
	if (File.IsEmpty() || !Data->Files().read(EnhanceUtf8(Thing), Bytes, Err)) { Ended(Thing, int32(EMade::NotForUs), EnhanceText(Err)); return; }
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
	TMap<FString, FString> Heights;
	const bool bModel = Thing.StartsWith(TEXT("meshes/"));
	if (bModel)
	{
		// Only a model that names one of these pictures is worth a worker.
		if (!bWalls)
		{
			bWalls = true;
			Walls.Reset();
			for (const auto& [Picture, Is] : Wanted)
				if (Is && IsStones(Picture) && There(FileFor(Picture))) Walls.Add({EnhanceUtf8(FPaths::GetBaseFilename(Picture)), FileFor(Picture) + TEXT("_h.dds")});
		}
		std::string Text(Bytes.begin(), Bytes.end());
		for (char& C : Text) if (C >= 'A' && C <= 'Z') C = char(C + 32);
		for (const auto& [Name, At] : Walls) if (Text.find(Name) != std::string::npos) Heights.Add(EnhanceText(Name), At);
		if (Heights.IsEmpty()) { Ended(Thing, int32(EMade::NotForUs), FString()); return; }
	}
	++Busy;
	BusyPictures += !bModel;
	Async(EAsyncExecution::Thread, [Weak = TWeakObjectPtr<UAshEnhance>(this), Nets = Nets, Thing, Name = EnhanceUtf8(Thing), Bytes = MoveTemp(Bytes), File, Heights = MoveTemp(Heights), bModel, Times = Larger, bPlain = bPlain]
	{
		const FMade M = bModel ? MakeStones(Bytes, File, Heights) : MakePicture(Nets.Get(), Name, Bytes, File, Times, IsStones(Thing), bPlain);
		AsyncTask(ENamedThreads::GameThread, [Weak, Thing, M, bModel] { if (UAshEnhance* E = Weak.Get()) { --E->Busy; E->BusyPictures -= !bModel; E->Ended(Thing, int32(M.How), M.Why); E->Tick(0.f); } });
	});
}

void UAshEnhance::Ended(const FString& Thing, int32 How, const FString& Why)
{
	++Count.Done;
	if (How == int32(EMade::Yes))
	{
		const bool bModel = Thing.StartsWith(TEXT("meshes/"));
		++(bModel ? Count.Raised : Count.Made);
		Made.Add(FPaths::GetCleanFilename(FileFor(Thing)) + (bModel ? TEXT(".stones") : TEXT("")));
	}
	else if (How == int32(EMade::Failed))
	{
		Count.Trouble = Why.IsEmpty() ? FString(TEXT("The larger pictures could not be made.")) : Why;
		UE_LOG(LogAshEnhance, Warning, TEXT("%s: %s"), *Thing, *Count.Trouble);
		Make(false);
	}
}

// Some at once: while the card is at one, others are read and packed.
bool UAshEnhance::Tick(float)
{
	const TSharedPtr<SAshListWindow> W = Page.Pin();
	if (W && bMaking && FPlatformTime::Seconds() - Said > 1.0) { Said = FPlatformTime::Seconds(); W->Say(Say()); }
	if (!bMaking) return true;
	const UAshSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
	if (!bAnywhere && Save && !Save->IsAtTitle()) { Make(false); return true; }  // a game begins
	if (!OpenNets()) { Make(false); return true; }
	const double T0 = FPlatformTime::Seconds();
	const int32 AtOnce = FMath::Clamp(FPlatformMisc::NumberOfCores() / 2, 2, 6);
	while (Busy < AtOnce && !ToDo.IsEmpty() && FPlatformTime::Seconds() - T0 < 0.02)
	{
		if (BusyPictures && ToDo.Last().StartsWith(TEXT("meshes/"))) break;  // the stones need all heights
		const FString Thing = ToDo.Pop(EAllowShrinking::No);
		const bool bModel = Thing.StartsWith(TEXT("meshes/"));
		if (There(FileFor(Thing) + (bModel ? TEXT(".stones") : TEXT("")))) { ++Count.Done; continue; }
		Begin(Thing);
		if (!bMaking) return true;
	}
	if (ToDo.IsEmpty() && !Busy)
	{
		UE_LOG(LogAshEnhance, Display, TEXT("Enhancements: %d pictures and the stones of %d models made in %.0f s; %d pieces done twice"), Count.Made, Count.Raised, FPlatformTime::Seconds() - Started, Nets ? Nets->Again : 0);
		Make(false);
	}
	return true;
}

// Pictures first, then the models whose stones are raised after them.
void UAshEnhance::Make(bool b)
{
	if (b == bMaking) return;
	bMaking = b;
	const TSharedPtr<SAshListWindow> W = Page.Pin();
	if (!b)
	{
		ToDo.Reset();
		const UAshSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
		if (bAnywhere || (Save && Save->IsAtTitle())) Refresh([] {});  // otherwise what is loaded from here on has it
		if (W) Fill(W.ToSharedRef(), PageBack);
		return;
	}
	Count = FState();
	Started = FPlatformTime::Seconds();
	bWalls = false;
	TSet<FString> Names, Models;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	for (size_t I = 0; Data && I < Data->Files().layerCount(); ++I)
		Data->Files().layer(I).forEach([&](const std::string& Path, uint64_t)
		{
			const FString P = EnhanceText(Path);
			if (P.StartsWith(TEXT("textures/")) && (P.EndsWith(TEXT(".dds")) || P.EndsWith(TEXT(".tga")))) Names.Add(P);
			else if (P.StartsWith(TEXT("meshes/")) && P.EndsWith(TEXT(".nif"))) Models.Add(P);
		});
	ToDo = Models.Array();
	const int32 Few = ToDo.Num();
	for (const FString& N : Names) if (!(N.EndsWith(TEXT(".tga")) && Names.Contains(FPaths::ChangeExtension(N, TEXT("dds")))) && Wants(N)) ToDo.Add(N);
	ToDo.Sort([](const FString& A, const FString& B) { return A < B; });  // taken from the end: "textures/" before "meshes/"
	Count.All = ToDo.Num();
	Count.Pictures = ToDo.Num() - Few;
	if (!bOn) { bOn = true; AshOptions::SetNumber(TEXT("Enhance"), 1.f); }
}

void UAshEnhance::Refresh(TFunctionRef<void()> Change)
{
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	Assets->SwapMeshes([&] { Change(); Assets->ForgetLarger(); }, TEXT("Enhancements"));
	// The surfaces that stay (people, what moves) change their picture where they are.
	for (auto& [Name, U] : Users)
	{
		U.RemoveAll([](const auto& Was) { return !Was.Key.IsValid(); });
		const bool bHas = Has(Name);
		for (const auto& [MI, bBumps] : U)
			if (bHas) ShowFor(MI.Get(), Name, bBumps);
			else if (UTexture2D* T = bBumps ? nullptr : Assets->Textures.FindRef(Name).Get()) MI->SetTextureParameterValue(TEXT("BaseTexture"), T);
	}
	Assets->RefreshGround();
}

void UAshEnhance::SetOn(bool b)
{
	if (b == bOn) return;
	AshOptions::SetNumber(TEXT("Enhance"), b ? 1.f : 0.f);
	Count.Trouble.Reset();
	Refresh([this, b] { bOn = b; });
}

void UAshEnhance::SetTimes(int32 N)
{
	N = N > 2 ? 4 : 2;
	if (N == Larger || bMaking) return;
	AshOptions::SetNumber(TEXT("EnhanceTimes"), float(N));
	Refresh([this, N] { Larger = N; bKnown = false; });
}

void UAshEnhance::Remove()
{
	if (bMaking || Busy) return;
	SetOn(false);
	IFileManager::Get().DeleteDirectory(*Folder(), false, true);
	bKnown = false;
}

UAshEnhance::FState UAshEnhance::State() const
{
	FState S = Count;
	S.bMaking = bMaking;
	S.Seconds = bMaking ? FPlatformTime::Seconds() - Started : 0.0;
	return S;
}

float UAshEnhance::Ask(const FString& What, FString& Why)
{
	FString Head = What, Name;
	What.Split(TEXT(" "), &Head, &Name);
	const FState S = State();
	if (Head == TEXT("made")) return float(S.Made);
	if (Head == TEXT("raised")) return float(S.Raised);
	if (Head == TEXT("making")) return S.bMaking ? 1.f : 0.f;
	if (Head == TEXT("wants")) return Wants(Name) ? 1.f : 0.f;
	const auto* P = Users.Find(Name);
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	const UTexture2D* First = Assets->Textures.FindRef(Name);
	for (const auto& [MI, bBumps] : P ? *P : TArray<TPair<TWeakObjectPtr<UMaterialInstanceDynamic>, bool>>())
	{
		UMaterialInstanceDynamic* M = MI.Get();
		UTexture* T = nullptr;
		if (!M) continue;
		if (Head == TEXT("bumps") && M->GetTextureParameterValue(TEXT("NormalMap"), T) && T) { if (T->GetSurfaceWidth() > 4.f) return 1.f; continue; };
		if (Head == TEXT("times") && M->GetTextureParameterValue(TEXT("BaseTexture"), T) && T)
		{
			if (T == First) return 1.f;
			if (!First) First = Assets->Texture(EnhanceUtf8(FPaths::GetCleanFilename(Name)));
			return First ? float(T->GetSurfaceWidth() / First->GetSurfaceWidth()) : 0.f;
		}
	}
	if (Head == TEXT("bumps")) return 0.f;
	Why = TEXT("no surface shows ") + Name;
	return -1.f;
}

FString UAshEnhance::Say() const
{
	const FState S = State();
	if (!S.Trouble.IsEmpty()) return S.Trouble;
	if (S.bMaking)
	{
		// The pictures take the time; of the models only some have such walls.
		const FString Left = S.Made > 20 && S.Seconds > 10 && S.Done < S.Pictures ? FString::Printf(TEXT(", about %d minutes to go"), FMath::CeilToInt32(S.Seconds / S.Made * (S.Pictures - S.Done) / 60.0 + 0.5)) : FString();
		return S.Done < S.Pictures ? FString::Printf(TEXT("Picture %d of %d%s. It goes on while you stay in the main menu. You can stop, and go on another time."), S.Done, S.Pictures, *Left)
			: FString::Printf(TEXT("The pictures are done. Now the stones of walls: model %d of %d."), S.Done - S.Pictures, S.All - S.Pictures);
	}
	return bOn ? TEXT("What has been made is shown.") : TEXT("The game's pictures are shown as they are.");
}

void UAshEnhance::Fill(const TSharedRef<SAshListWindow>& W, TFunction<void()> Back)
{
	Page = W;
	PageBack = Back;
	const TWeakPtr<SAshListWindow> Weak = W;
	const auto Again = [this, Weak, Back]() { if (const TSharedPtr<SAshListWindow> P = Weak.Pin()) Fill(P.ToSharedRef(), Back); };
	const UAshSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
	const bool bTitle = bAnywhere || (Save && Save->IsAtTitle());
	int64 Bytes = 0;
	int32 Files = 0;
	IFileManager::Get().IterateDirectoryStat(*Folder(), [&](const TCHAR*, const FFileStatData& D) { if (!D.bIsDirectory) { Bytes += D.FileSize; ++Files; } return true; });
	TArray<FAshRow> Rows;
	const auto Switch = [](FAshRow& R, bool b) { R.Note = b ? TEXT("on") : TEXT("off"); R.Tone = b ? 1 : 0; };
	Rows.Add({bMaking ? TEXT("Stop") : Files ? TEXT("Make what is missing") : TEXT("Make them now"), 0, bTitle, [this, Again]() { Make(!bMaking); Again(); }});
	Rows.Last().Tip = bTitle ? TEXT("Your computer draws the game's own pictures again, finer, works out the lie of each surface, and raises the stones of walls. This takes a while, once; then the game only uses them. What is there already is not made again.")
		: TEXT("This is done in the main menu, not while you play.");
	Rows.Add({TEXT("Show them"), 0, !bMaking, [this, Again]() { SetOn(!bOn); Again(); }});
	Switch(Rows.Last(), bOn);
	Rows.Last().Tip = TEXT("The finer pictures, bumps and raised stones, as far as they have been made, or the game's own.");
	Rows.Add({TEXT("Size"), 0, !bMaking, [this, Again]() { SetTimes(Larger == 2 ? 4 : 2); Again(); }});
	Rows.Last().Note = Larger == 2 ? TEXT("twice") : TEXT("four times");
	Rows.Last().Tip = TEXT("Twice is most of what there is to see. Four times shows a little more with your nose to the wall, and takes four times the room on the disk. Each size is made by itself.");
	Rows.Add({TEXT("Rounder shapes"), 0, !bMaking, [Again]() { AshOptions::ToggleSmoothModels(); Again(); }});
	Switch(Rows.Last(), AshOptions::SmoothModels());
	Rows.Last().Tip = TEXT("Plates, bowls, barrels, pillars and arches get more corners and look round. Nothing has to be made for it. (The same switch is in the options.)");
	Rows.Add({TEXT("Rounder people and animals"), 0, !bMaking, [Again]() { AshOptions::ToggleRoundBodies(); Again(); }});
	Switch(Rows.Last(), AshOptions::RoundBodies());
	Rows.Last().Tip = TEXT("Limbs, clothes and armour have round outlines, and elbows and knees bend softly. Near by only: far off everybody is as in the original. Counts for whoever comes into sight from now on.");
	Rows.Add({TEXT("Remove what was made"), 0, Files > 0 && !bMaking && !Busy, [this, Again]() { Remove(); Again(); }});
	Rows.Last().Note = FString::Printf(TEXT("%.1f GB"), double(Bytes) / 1e9);
	Rows.Last().Tip = TEXT("Deletes the finer pictures and stones of this size. The game's own were never touched.");
	const auto Of = [this, &Rows, Again, Switch](const FString& Name, const FString& Label, const TCHAR* Tip)
	{
		Rows.Add({Label, 1, !bMaking, [this, Name, Again]() { const bool b = !OfMod(Name); Refresh([&] { SetMod(Name, b); }); Again(); }});
		Switch(Rows.Last(), OfMod(Name));
		Rows.Last().Tip = Tip;
	};
	Of(FString(), TEXT("The game's own"), TEXT("Pictures of the game and its two expansions."));
	for (const AshMods::FActive& A : AshMods::Active())
		Of(A.Name, A.Name, A.Slot ? TEXT("Pictures this plugin brings for its own land and things.") : TEXT("This mod brings only pictures or models. They are usually better than the game's already, so they are left as they are unless you say otherwise."));
	Rows.Add({TEXT("Back"), 1, true, Back});
	Said = FPlatformTime::Seconds();
	W->Set(TEXT("Enhancements"), Say(), {TEXT("Finer pictures, bumps and stones"), TEXT("Whose")}, MoveTemp(Rows));
}

static FAutoConsoleCommandWithWorldAndArgs GAshEnhanceCmd(TEXT("Ash.Enhance"), TEXT("Ash.Enhance [on|off|make|stop|2|4]: finer pictures of the originals, made on this computer; no word: how far it is"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshEnhance* E = UAshEnhance::Get(W);
		if (!E) return;
		const FString A = Args.Num() ? Args[0] : FString();
		if (A == TEXT("on") || A == TEXT("off")) E->SetOn(A == TEXT("on"));
		else if (A == TEXT("make") || A == TEXT("stop")) { E->Anywhere(); E->Make(A == TEXT("make")); }
		else if (A == TEXT("2") || A == TEXT("4")) E->SetTimes(FCString::Atoi(*A));
		const UAshEnhance::FState S = E->State();
		UE_LOG(LogAshEnhance, Display, TEXT("%s (%d pictures, stones of %d models, %.0f s)"), *E->Say(), S.Made, S.Raised, S.Seconds);
	}));
