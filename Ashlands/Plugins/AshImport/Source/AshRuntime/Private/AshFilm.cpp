#include "AshFilm.h"

#include "Async/Async.h"
#include "Components/AudioComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScaleBox.h"

#include "AshData.h"
#include "AshMessages.h"
#include "AshOptions.h"
#include "AshSound.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winreg.h>
#include <namedpipeapi.h>
#include <handleapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_LINUX
#include <fcntl.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAshFilm, Log, All);

static TAutoConsoleVariable<int32> CVarAshFilms(TEXT("Ash.Films"), 1, TEXT("Films: 0 pass them by, 1 show them (not in unattended runs), 2 show them there too"));

namespace
{
constexpr int32 kFilmZ = 610;         // over every window and the fade
constexpr int32 kAhead = 10;          // pictures unpacked ahead of the one shown
constexpr double kPatience = 10.0;    // seconds until a film that does not begin is given up
constexpr double kDeaf = 0.35;        // the press that led to the film does not end it as well

struct FHead { int32 Frames = 0, Width = 0, Height = 0, Tracks = 0; double Rate = 30.0; };

// What the reading threads and the game share.
struct FReel
{
	FCriticalSection Lock;
	TArray<TArray<uint8>> Ahead;  // under Lock
	std::atomic<bool> bStop{false}, bPicturesDone{false}, bSoundDone{false};
	TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm;  // whole once bSoundDone
};
using FReelPtr = TSharedPtr<FReel, ESPMode::ThreadSafe>;

struct FWaiting { FString Name; TFunction<void()> After; };

struct FFilm
{
	TWeakObjectPtr<UGameInstance> GI;
	TArray<FWaiting> Queue;
	bool bOn = false;
	FString Name;
	TFunction<void()> After;
	FHead Head;
	FReelPtr Reel;
	TStrongObjectPtr<UTexture2D> Picture;
	TStrongObjectPtr<UAshSoundWave> Wave;
	TStrongObjectPtr<UAudioComponent> Sound;  // held: let go of, it would play on with nobody to stop it
	FSlateBrush Brush;
	TSharedPtr<SWidget> Screen;
	double Asked = 0.0, Began = 0.0;
	int32 At = -1, Behind = 0;  // the picture shown; the most it has been behind the sound, in pictures
	bool bWasPaused = false;
	TArray<TWeakObjectPtr<UAudioComponent>> Hushed;  // sounds that play on in a paused world: water, rain, the music
	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle Exit;
} Film;

bool ReadHead(const FString& File, FHead& H)
{
	const TUniquePtr<FArchive> A(IFileManager::Get().CreateFileReader(*File));
	uint32 V[11];
	if (!A || A->TotalSize() < int64(sizeof(V))) return false;
	A->Serialize(V, sizeof(V));
	if ((V[0] & 0x00ffffff) != 0x004b4942) return false;  // "BIK"
	H.Frames = int32(V[2]);
	H.Width = int32(V[5]);
	H.Height = int32(V[6]);
	H.Rate = V[8] ? double(V[7]) / double(V[8]) : 30.0;
	H.Tracks = int32(V[10]);
	return H.Frames > 0 && H.Width > 0 && H.Width <= 4096 && H.Height > 0 && H.Height <= 4096 && H.Rate > 1.0 && H.Rate < 200.0;
}

FString FilmFile(const FString& Name)
{
	const FString Folder = UAshDataSubsystem::DataDir() / TEXT("Video"), Clean = FPaths::GetCleanFilename(Name);
	if (IFileManager::Get().FileExists(*(Folder / Clean))) return Folder / Clean;
	TArray<FString> All;  // where capitals matter
	IFileManager::Get().FindFiles(All, *(Folder / TEXT("*")), true, false);
	for (const FString& F : All) if (F.Equals(Clean, ESearchCase::IgnoreCase)) return Folder / F;
	return FString();
}

// A pipe with room for several pictures. The engine's own holds a few thousand bytes, of 36 million a second: films ran at half their speed
// and their sound was over long before them (the owner, 30 December).
bool WidePipe(void*& Read, void*& Write)
{
#if PLATFORM_WINDOWS
	SECURITY_ATTRIBUTES Inherited = {sizeof(SECURITY_ATTRIBUTES), nullptr, 1};
	HANDLE R = nullptr, W = nullptr;
	if (!::CreatePipe(&R, &W, &Inherited, 16u << 20)) return false;
	::SetHandleInformation(R, HANDLE_FLAG_INHERIT, 0);
	Read = R;
	Write = W;
	return true;
#else
	if (!FPlatformProcess::CreatePipe(Read, Write)) return false;
#if PLATFORM_LINUX
	// Most that a user may have without asking for more (/proc/sys/fs/pipe-max-size); 64 KB if it is refused.
	::fcntl(static_cast<FPipeHandle*>(Write)->GetHandle(), F_SETPIPE_SZ, 1 << 20);
#endif
	return true;
#endif
}

// Runs FFmpeg and hands on what it writes, until it ends or Stop.
void ReadFrom(const FString& Program, const FString& Args, const std::atomic<bool>& bStop, TFunctionRef<void(const TArray<uint8>&)> Take)
{
	void *Read = nullptr, *Write = nullptr;
	if (!WidePipe(Read, Write)) return;
	FProcHandle P = FPlatformProcess::CreateProc(*Program, *Args, false, true, true, nullptr, 0, nullptr, Write);
	if (P.IsValid())
	{
		TArray<uint8> Bytes;
		for (;;)
		{
			const bool bRunning = FPlatformProcess::IsProcRunning(P);  // asked before reading: what it wrote last is not lost
			Bytes.Reset();
			if (FPlatformProcess::ReadPipeToArray(Read, Bytes) && Bytes.Num()) { Take(Bytes); if (bStop) break; continue; }
			if (!bRunning || bStop) break;
			FPlatformProcess::Sleep(PLATFORM_WINDOWS ? 0.001f : 0.f);
		}
		if (FPlatformProcess::IsProcRunning(P)) FPlatformProcess::TerminateProc(P);
		FPlatformProcess::CloseProc(P);
	}
	FPlatformProcess::ClosePipe(Read, Write);
}

void StartReading(const FString& Program, const FString& File, const FHead& H, const FReelPtr& Reel)
{
	const FString In = FString::Printf(TEXT("-nostdin -v quiet -i \"%s\" "), *FPaths::ConvertRelativePathToFull(File));
	const int32 Size = H.Width * H.Height * 4;
	Async(EAsyncExecution::Thread, [Program, In, Size, Reel]()
	{
		TArray<uint8> One;
		One.Reserve(Size);
		ReadFrom(Program, In + TEXT("-an -f rawvideo -pix_fmt bgra pipe:1"), Reel->bStop, [&](const TArray<uint8>& Bytes)
		{
			for (int32 I = 0; I < Bytes.Num() && !Reel->bStop;)
			{
				const int32 N = FMath::Min(Size - One.Num(), Bytes.Num() - I);
				One.Append(Bytes.GetData() + I, N);
				I += N;
				if (One.Num() < Size) continue;
				for (;;)
				{
					{
						FScopeLock L(&Reel->Lock);
						if (Reel->Ahead.Num() < kAhead) { Reel->Ahead.Add(MoveTemp(One)); break; }
					}
					if (Reel->bStop) return;
					FPlatformProcess::Sleep(0.003f);
				}
				One.Reset();
				One.Reserve(Size);
			}
		});
		Reel->bPicturesDone = true;
	});
	if (H.Tracks <= 0) { Reel->bSoundDone = true; return; }
	Async(EAsyncExecution::Thread, [Program, In, Reel]()
	{
		TArray<uint8> All;
		ReadFrom(Program, In + TEXT("-vn -f s16le -ac 2 -ar 44100 pipe:1"), Reel->bStop, [&](const TArray<uint8>& Bytes) { All.Append(Bytes); });
		if (All.Num() >= 4)
		{
			const TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm = MakeShared<FAshPcm, ESPMode::ThreadSafe>();
			Pcm->Channels = 2;
			Pcm->Rate = 44100;
			Pcm->Samples.SetNumUninitialized(All.Num() / 4 * 2);
			FMemory::Memcpy(Pcm->Samples.GetData(), All.GetData(), Pcm->Samples.Num() * sizeof(int16));
			Reel->Pcm = Pcm;
		}
		Reel->bSoundDone = true;
	});
}

void Show(const TArray<uint8>& Pixels)
{
	UTexture2D* T = Film.Picture.Get();
	if (!T || Pixels.Num() != Film.Head.Width * Film.Head.Height * 4) return;
	uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Pixels.Num()));
	FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num());
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Film.Head.Width, Film.Head.Height);
	T->UpdateTextureRegions(0, 1, Region, Film.Head.Width * 4, 4, Copy, [](uint8* Data, const FUpdateTextureRegion2D* R) { FMemory::Free(Data); delete R; });
	Film.Brush.TintColor = FLinearColor::White;
}

bool TickFilm(float);

// A film with sound is heard alone. Water, rain and wind are played like the sounds of menus, which a pause does not stop.
void Hush()
{
	if (Film.Head.Tracks <= 0) return;
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* C = *It;
		if (C == Film.Sound.Get() || C->bIsPaused || !C->IsPlaying()) continue;
		C->SetPaused(true);
		Film.Hushed.Add(C);
	}
}

void PutAway()
{
	for (const auto& C : Film.Hushed) if (C.IsValid()) C->SetPaused(false);
	Film.Hushed.Reset();
	if (Film.Reel) Film.Reel->bStop = true;
	Film.Reel.Reset();
	if (UAudioComponent* S = Film.Sound.Get()) S->Stop();
	Film.Sound.Reset();
	Film.Wave.Reset();
	if (Film.Screen && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Film.Screen.ToSharedRef());
	Film.Screen.Reset();
	Film.Brush.SetResourceObject(nullptr);
	Film.Picture.Reset();
	Film.bOn = false;
}

// Said once in a game's life, when whatever comes after the film has settled.
void TellOnce()
{
	static bool bTold = false;
	if (bTold) return;
	bTold = true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
	{
		UGameInstance* GI = Film.GI.Get();
		if (UAshMessageSubsystem* M = GI ? GI->GetSubsystem<UAshMessageSubsystem>() : nullptr) M->Show(TEXT("A film was passed by: FFmpeg is not installed. The README says how to add it."));
		return false;
	}), 5.f);
}

// The next one waiting; the ones that cannot be shown are passed by.
void Next()
{
	while (!Film.bOn && Film.Queue.Num())
	{
		FWaiting W = MoveTemp(Film.Queue[0]);
		Film.Queue.RemoveAt(0);
		UGameInstance* GI = Film.GI.Get();
		UWorld* World = GI ? GI->GetWorld() : nullptr;
		const int32 Wanted = CVarAshFilms.GetValueOnGameThread();
		const bool bWanted = W.Name.Len() && World && GEngine && GEngine->GameViewport && (Wanted > 1 || (Wanted == 1 && !FApp::IsUnattended()));
		const FString File = bWanted ? FilmFile(W.Name) : FString(), Program = bWanted ? AshFilm::Program() : FString();
		if (File.IsEmpty() || Program.IsEmpty() || !ReadHead(File, Film.Head))
		{
			if (bWanted) UE_LOG(LogAshFilm, Display, TEXT("%s is passed by: %s"), *W.Name, File.IsEmpty() ? TEXT("not in the Video folder") : Program.IsEmpty() ? TEXT("FFmpeg is not installed (README)") : TEXT("not a film we know"));
			if (bWanted && Program.IsEmpty() && !File.IsEmpty()) TellOnce();
			if (W.After) W.After();
			continue;
		}
		Film.bOn = true;
		Film.Name = FPaths::GetCleanFilename(File);
		Film.After = MoveTemp(W.After);
		Film.Asked = FPlatformTime::Seconds();
		Film.Began = 0.0;
		Film.At = -1;
		Film.Behind = 0;
		Film.bWasPaused = UGameplayStatics::IsGamePaused(World);
		UGameplayStatics::SetGamePaused(World, true);
		UTexture2D* T = UTexture2D::CreateTransient(Film.Head.Width, Film.Head.Height, PF_B8G8R8A8);
		T->SRGB = true;
		T->Filter = TF_Bilinear;
		T->AddressX = T->AddressY = TA_Clamp;
		T->NeverStream = true;
		T->UpdateResource();
		Film.Picture.Reset(T);
		Film.Brush = FSlateBrush();
		Film.Brush.SetResourceObject(T);
		Film.Brush.ImageSize = FVector2D(Film.Head.Width, Film.Head.Height);
		Film.Brush.DrawAs = ESlateBrushDrawType::Image;
		Film.Brush.TintColor = FLinearColor::Black;  // until the first picture is there
		Film.Screen = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor::Black).Padding(0.f)
			.HAlign(HAlign_Fill).VAlign(VAlign_Fill).Cursor(EMouseCursor::None)
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(&Film.Brush)]
			];
		GEngine->GameViewport->AddViewportWidgetContent(Film.Screen.ToSharedRef(), kFilmZ);
		Film.Reel = MakeShared<FReel, ESPMode::ThreadSafe>();
		StartReading(Program, File, Film.Head, Film.Reel);
		if (!Film.Ticker.IsValid()) Film.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickFilm));
		if (!Film.Exit.IsValid()) Film.Exit = FCoreDelegates::OnEnginePreExit.AddLambda([]() { if (Film.bOn) PutAway(); Film.Queue.Reset(); });
	}
}

void End(const TCHAR* Why)
{
	UE_LOG(LogAshFilm, Display, TEXT("%s: %s at picture %d of %d, after %.1f s; never more than %d behind the sound"), *Film.Name, Why, Film.At + 1, Film.Head.Frames, Film.Began > 0.0 ? FPlatformTime::Seconds() - Film.Began : 0.0, Film.Behind);
	PutAway();
	if (UGameInstance* GI = Film.GI.Get(); GI && GI->GetWorld() && !Film.bWasPaused) UGameplayStatics::SetGamePaused(GI->GetWorld(), false);
	const TFunction<void()> After = MoveTemp(Film.After);
	Film.After = nullptr;
	if (After) After();
	Next();
}

bool TickFilm(float)
{
	if (!Film.bOn) { Film.Ticker.Reset(); return false; }
	UGameInstance* GI = Film.GI.Get();
	UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (!World) { PutAway(); Film.After = nullptr; Film.Queue.Reset(); Film.Ticker.Reset(); return false; }
	if (!UGameplayStatics::IsGamePaused(World)) UGameplayStatics::SetGamePaused(World, true);  // a window that closed behind it
	Hush();
	const double Now = FPlatformTime::Seconds();
	FReel& R = *Film.Reel;
	const bool bAllRead = R.bPicturesDone;  // asked before looking at what is there
	int32 Ready;
	{
		FScopeLock L(&R.Lock);
		Ready = R.Ahead.Num();
	}
	if (Film.Began == 0.0)
	{
		if (R.bSoundDone && (Ready >= kAhead / 2 || (bAllRead && Ready)))
		{
			Film.Began = Now;
			if (R.Pcm)
			{
				Film.Wave.Reset(NewObject<UAshSoundWave>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAshSoundWave::StaticClass(), TEXT("FilmSound")), RF_Transient));
				Film.Wave->SetPcm(R.Pcm, false);
				Film.Wave->SoundClassObject = AshOptions::SoundClass(EAshSound::Effects);
				Film.Sound.Reset(UGameplayStatics::CreateSound2D(World, Film.Wave.Get(), 1.f, 1.f, 0.f, nullptr, true, false));
				if (Film.Sound.IsValid()) Film.Sound->Play();
			}
			UE_LOG(LogAshFilm, Display, TEXT("%s begins (%.0f s%s), %.2f s after it was asked for"), *Film.Name, Film.Head.Frames / Film.Head.Rate, R.Pcm ? TEXT(", with sound") : TEXT(""), Now - Film.Asked);
		}
		else if (bAllRead && !Ready) { End(TEXT("FFmpeg gave no picture")); return Film.bOn || (Film.Ticker.Reset(), false); }
		else if (Now - Film.Asked > kPatience) { End(TEXT("given up")); return Film.bOn || (Film.Ticker.Reset(), false); }
		else return true;
	}
	const int32 Due = FMath::FloorToInt32((Now - Film.Began) * Film.Head.Rate);
	TArray<uint8> Pixels;
	{
		FScopeLock L(&R.Lock);
		const int32 Take = FMath::Min(Due - Film.At, R.Ahead.Num());  // more than one: the game was too slow for some
		if (Take > 0)
		{
			Pixels = MoveTemp(R.Ahead[Take - 1]);
			R.Ahead.RemoveAt(0, Take);
			Film.At += Take;
		}
		Ready = R.Ahead.Num();
	}
	if (!bAllRead) Film.Behind = FMath::Max(Film.Behind, Due - Film.At);
	if (Pixels.Num()) Show(Pixels);
	if (bAllRead && !Ready && Due > Film.At) End(TEXT("over"));
	if (Film.bOn) return true;
	Film.Ticker.Reset();
	return false;
}
}  // namespace

FString AshFilm::Program()
{
	static FString Found;
	if (!Found.IsEmpty()) return Found;
#if PLATFORM_WINDOWS
	const TCHAR* Exe = TEXT("ffmpeg.exe");
	const TCHAR* Between = TEXT(";");
#else
	const TCHAR* Exe = TEXT("ffmpeg");
	const TCHAR* Between = TEXT(":");
#endif
	TArray<FString> Folders;
	FString Told;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshFFmpeg="), Told)) Folders.Add(FPaths::GetPath(Told));
	Folders.Add(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("FFmpeg")));  // beside the game
	const auto AddPath = [&](const FString& Path) { TArray<FString> P; Path.ParseIntoArray(P, Between); Folders.Append(P); };
	AddPath(FPlatformMisc::GetEnvironmentVariable(TEXT("PATH")));
#if PLATFORM_WINDOWS
	// Installed since whatever started the game was started.
	FString Path;
	if (FWindowsPlatformMisc::QueryRegKey(HKEY_CURRENT_USER, TEXT("Environment"), TEXT("Path"), Path)) AddPath(Path);
	if (FWindowsPlatformMisc::QueryRegKey(HKEY_LOCAL_MACHINE, TEXT("SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"), TEXT("Path"), Path)) AddPath(Path);
	Folders.Add(FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA")) / TEXT("Microsoft/WinGet/Links"));
#else
	AddPath(TEXT("/opt/homebrew/bin:/usr/local/bin:/usr/bin"));  // a game started from the desktop does not get the shell's
#endif
	for (FString F : Folders)
	{
		F.TrimStartAndEndInline();
		F.TrimQuotesInline();
		if (F.IsEmpty() || FPaths::IsRelative(F)) continue;
		if (IFileManager::Get().FileExists(*(F / Exe))) { Found = F / Exe; break; }
	}
	return Found;
}

void AshFilm::Play(UGameInstance* GI, const FString& Name, TFunction<void()> After)
{
	Film.GI = GI;
	Film.Queue.Add({Name, MoveTemp(After)});
	if (!Film.bOn) Next();
}

void AshFilm::Then(TFunction<void()> Do)
{
	if (!Film.bOn) { if (Do) Do(); return; }
	Film.Queue.Add({FString(), MoveTemp(Do)});  // no film: its turn is only what it does
}

bool AshFilm::Playing() { return Film.bOn; }
bool AshFilm::HasSound() { return Film.bOn && Film.Head.Tracks > 0; }
void AshFilm::Skip() { if (Film.bOn && FPlatformTime::Seconds() - Film.Asked > kDeaf) End(TEXT("skipped")); }
int32 AshFilm::Behind() { return Film.Behind; }
FString AshFilm::Status() { return Film.bOn ? FString::Printf(TEXT("%s %d/%d"), *Film.Name, Film.At + 1, Film.Head.Frames) : FString(TEXT("none")); }

static FAutoConsoleCommandWithWorldAndArgs GAshFilmCmd(TEXT("Ash.Film"), TEXT("Ash.Film <file>: show a film from the Video folder; Ash.Film alone ends the one that is playing"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (!A.Num()) AshFilm::Skip();
		else if (W && W->GetGameInstance()) AshFilm::Play(W->GetGameInstance(), FString::Join(A, TEXT(" ")));
	}));
