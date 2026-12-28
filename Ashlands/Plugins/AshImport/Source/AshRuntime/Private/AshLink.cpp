// A live link to the running game for testing (docs/testing.md "The live link"): look at its state, do a step of a test
// case, take a picture, while somebody plays. Off unless the game is started with -AshLink=<port>. It listens on this
// computer only, turns away whatever a web page sends, and is not in a shipping build.
//   GET  /state           a summary, in plain text
//   POST /ask             a query on each line (docs/testing.md), an answer on each line
//   POST /do              a case's step on each line, done one after another; stops at the first that fails
//   GET  /log             the last lines of the game's log
//   POST /mcp             the same as tools, for a Model Context Protocol client (JSON answers, no stream)
// Our own work from the protocol's public description; none of the engine's plugin of the same purpose is used.
#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "AshLive.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLink, Log, All);

namespace AshLink
{
constexpr double kStepsLimit = 120.0;    // real seconds for the steps of one request
constexpr double kPictureLimit = 8.0;
constexpr int32 kLargest = 256 * 1024;   // bytes in a request

using FJson = TSharedPtr<FJsonObject>;
using FSay = TFunction<void(bool bOk, const FString& Text)>;

struct FWork  // steps, or a picture
{
	TArray<FString> Lines;
	FString Picture;
	FSay Say;
	int32 At = 0;
	bool bBegun = false;
	double Since = 0.0;
	FString Said;
};

TArray<FWork> Queue;
FTSTicker::FDelegateHandle Ticking;

FString Text(const FHttpServerRequest& R)
{
	const FUTF8ToTCHAR In(reinterpret_cast<const ANSICHAR*>(R.Body.GetData()), R.Body.Num());
	return FString(In.Length(), In.Get());
}
TArray<FString> LinesOf(const FString& All)
{
	TArray<FString> Raw, Out;
	All.ParseIntoArrayLines(Raw);
	for (const FString& L : Raw)
		if (const FString T = L.TrimStartAndEnd(); !T.IsEmpty() && !T.StartsWith(TEXT("#"))) Out.Add(T);
	return Out;
}

FString State()
{
	FString Out;
	for (const TCHAR* Q : {TEXT("cell"), TEXT("indoors"), TEXT("x"), TEXT("y"), TEXT("z"), TEXT("yaw"), TEXT("day"), TEXT("hour"), TEXT("health"), TEXT("level"),
		TEXT("race"), TEXT("class"), TEXT("gold"), TEXT("weapon"), TEXT("bounty"), TEXT("followed"), TEXT("objective"), TEXT("menu"), TEXT("speaker"), TEXT("rows"), TEXT("fps")})
	{
		FString A;
		if (AshCases::Ask(Q, A)) Out += FString::Printf(TEXT("%s = %s\n"), Q, *A);
	}
	return Out.IsEmpty() ? TEXT("the game is not in a place yet: a title, a journey or a load\n") : Out;
}
FString Asked(const FString& All, bool& bOk)
{
	FString Out;
	bOk = true;
	for (const FString& Q : LinesOf(All))
	{
		FString A;
		const bool bAnswer = AshCases::Ask(Q, A);
		bOk &= bAnswer;
		Out += Q + (bAnswer ? TEXT(" = ") : TEXT(" : no answer: ")) + A + TEXT("\n");
	}
	return Out;
}

bool Tick(float Dt)
{
	if (Queue.IsEmpty()) return true;
	FWork& W = Queue[0];
	const double Now = FPlatformTime::Seconds();
	const auto End = [&](bool bOk)
	{
		AshCases::LetGo();
		const FSay Say = W.Say;
		const FString Said = W.Said;
		Queue.RemoveAt(0);
		Say(bOk, Said);
		return true;
	};
	const bool bStart = W.Since == 0.0;
	if (bStart) W.Since = Now;
	if (!W.Picture.IsEmpty())
	{
		if (bStart)
		{
			IFileManager::Get().Delete(*W.Picture, false, true, true);
			FScreenshotRequest::RequestScreenshot(W.Picture, true, false);
			return true;
		}
		// Written in one go, but wait until it has stopped growing.
		if (const int64 Size = IFileManager::Get().FileSize(*W.Picture); Size > 0) { if (W.At == int32(Size)) { W.Said = W.Picture; return End(true); } W.At = int32(Size); }
		if (Now - W.Since > kPictureLimit) { W.Said = TEXT("no picture came: a game without graphics, or a window that is not drawn"); return End(false); }
		return true;
	}
	if (!W.Lines.IsValidIndex(W.At)) return End(true);
	if (Now - W.Since > kStepsLimit) { W.Said += W.Lines[W.At] + TEXT(" : given up after two minutes\n"); return End(false); }
	FString Said;
	const AshCases::ELive R = AshCases::Step(W.Lines[W.At], !W.bBegun, Dt, Said);
	W.bBegun = true;
	if (R == AshCases::ELive::Going) return true;
	W.Said += W.Lines[W.At] + (R == AshCases::ELive::Done ? TEXT(" : done") : TEXT(" : failed: ")) + Said + TEXT("\n");
	if (R == AshCases::ELive::Failed) return End(false);
	++W.At;
	W.bBegun = false;
	return true;
}

// ---- Model Context Protocol ----
FJson Tool(const TCHAR* Name, const TCHAR* About, const TCHAR* Argument = nullptr, const TCHAR* ArgumentAbout = nullptr)
{
	FJson Props = MakeShared<FJsonObject>(), Schema = MakeShared<FJsonObject>(), T = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	if (Argument)
	{
		FJson P = MakeShared<FJsonObject>();
		P->SetStringField(TEXT("type"), TEXT("string"));
		P->SetStringField(TEXT("description"), ArgumentAbout);
		Props->SetObjectField(Argument, P);
		Schema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(Argument)});
	}
	Schema->SetObjectField(TEXT("properties"), Props);
	T->SetStringField(TEXT("name"), Name);
	T->SetStringField(TEXT("description"), About);
	T->SetObjectField(TEXT("inputSchema"), Schema);
	return T;
}
TArray<TSharedPtr<FJsonValue>> Tools()
{
	TArray<TSharedPtr<FJsonValue>> L;
	const auto Add = [&L](const FJson& T) { L.Add(MakeShared<FJsonValueObject>(T)); };
	Add(Tool(TEXT("state"), TEXT("Where the player is and how they are: cell, place, time, health, open window, quest followed.")));
	Add(Tool(TEXT("ask"), TEXT("Asks the running game. Queries as in the test cases, such as: gold, item <id>, health <id>, journal <quest>, distance <id>, door-open <id>, skill <name>, rows, row <text>."), TEXT("queries"), TEXT("One query on each line")));
	Add(Tool(TEXT("do"), TEXT("Does steps of a test case in the running game, one after another, and stops at the first that fails. Steps: do <console command>, press <key>, keep <key> for <s>, face <id>, place <x> <y> <z>, go <cell>, travelled, pick <row>, answer <n>, ask <topic>, choose <n>, run <script line>, pause <s>, wait <query> <op> <value> within <s>, expect <query> <op> <value>. It acts on the game being played."), TEXT("steps"), TEXT("One step on each line")));
	Add(Tool(TEXT("picture"), TEXT("A picture of the game as it is now, windows included.")));
	Add(Tool(TEXT("log"), TEXT("The last lines of the game's own log, and errors since it started.")));
	return L;
}

FJson Said(bool bOk, const FString& What)
{
	FJson C = MakeShared<FJsonObject>(), R = MakeShared<FJsonObject>();
	C->SetStringField(TEXT("type"), TEXT("text"));
	C->SetStringField(TEXT("text"), What);
	R->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(C)});
	R->SetBoolField(TEXT("isError"), !bOk);
	return R;
}

void Reply(const FHttpResultCallback& Done, const TSharedPtr<FJsonValue>& Id, const FJson& Result, int32 Error = 0, const FString& Why = FString())
{
	FJson R = MakeShared<FJsonObject>();
	R->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	R->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());
	if (Result) R->SetObjectField(TEXT("result"), Result);
	else
	{
		FJson E = MakeShared<FJsonObject>();
		E->SetNumberField(TEXT("code"), Error);
		E->SetStringField(TEXT("message"), Why);
		R->SetObjectField(TEXT("error"), E);
	}
	FString Out;
	FJsonSerializer::Serialize(R.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
	Done(FHttpServerResponse::Create(Out, TEXT("application/json")));
}

bool Mcp(const FHttpServerRequest& Request, const FHttpResultCallback& Done)
{
	FJson In;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text(Request)), In) || !In) { Reply(Done, nullptr, nullptr, -32700, TEXT("not JSON")); return true; }
	const TSharedPtr<FJsonValue> Id = In->TryGetField(TEXT("id"));
	FString Method;
	In->TryGetStringField(TEXT("method"), Method);
	if (!Id)  // a notice: nothing to answer
	{
		TUniquePtr<FHttpServerResponse> R = FHttpServerResponse::Create(FString(), TEXT("text/plain"));
		R->Code = EHttpServerResponseCodes::Accepted;
		Done(MoveTemp(R));
		return true;
	}
	const TSharedPtr<FJsonObject>* Params = nullptr;
	In->TryGetObjectField(TEXT("params"), Params);
	FJson Out = MakeShared<FJsonObject>();
	if (Method == TEXT("initialize"))
	{
		FString Version;
		if (Params) (*Params)->TryGetStringField(TEXT("protocolVersion"), Version);
		static const TCHAR* Known[] = {TEXT("2025-03-26"), TEXT("2025-06-18"), TEXT("2025-11-25")};
		bool bKnown = false;
		for (const TCHAR* K : Known) bKnown |= Version == K;
		Out->SetStringField(TEXT("protocolVersion"), bKnown ? Version : FString(TEXT("2025-06-18")));
		FJson Can = MakeShared<FJsonObject>(), Info = MakeShared<FJsonObject>();
		Can->SetObjectField(TEXT("tools"), MakeShared<FJsonObject>());
		Info->SetStringField(TEXT("name"), TEXT("ashlands"));
		Info->SetStringField(TEXT("version"), TEXT("1"));
		Out->SetObjectField(TEXT("capabilities"), Can);
		Out->SetObjectField(TEXT("serverInfo"), Info);
	}
	else if (Method == TEXT("ping")) {}
	else if (Method == TEXT("tools/list")) Out->SetArrayField(TEXT("tools"), Tools());
	else if (Method == TEXT("tools/call"))
	{
		FString Name, Given;
		const TSharedPtr<FJsonObject>* Args = nullptr;
		if (Params) { (*Params)->TryGetStringField(TEXT("name"), Name); (*Params)->TryGetObjectField(TEXT("arguments"), Args); }
		if (Args) (*Args)->TryGetStringField(Name == TEXT("ask") ? TEXT("queries") : TEXT("steps"), Given);
		if (Name == TEXT("state")) Out = Said(true, State());
		else if (Name == TEXT("log")) Out = Said(true, FString::Join(AshCases::Recent(), TEXT("\n")));
		else if (Name == TEXT("ask")) { bool bOk; const FString A = Asked(Given, bOk); Out = Said(bOk, A); }
		else if (Name == TEXT("do"))
		{
			FWork W;
			W.Lines = LinesOf(Given);
			W.Say = [Done, Id](bool bOk, const FString& T) { Reply(Done, Id, Said(bOk, T)); };
			Queue.Add(MoveTemp(W));
			return true;
		}
		else if (Name == TEXT("picture"))
		{
			FWork W;
			W.Picture = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AshLink.png"));
			W.Say = [Done, Id](bool bOk, const FString& T)
			{
				TArray<uint8> Bytes;
				if (!bOk || !FFileHelper::LoadFileToArray(Bytes, *T)) { Reply(Done, Id, Said(false, T)); return; }
				FJson C = MakeShared<FJsonObject>(), R = MakeShared<FJsonObject>();
				C->SetStringField(TEXT("type"), TEXT("image"));
				C->SetStringField(TEXT("mimeType"), TEXT("image/png"));
				C->SetStringField(TEXT("data"), FBase64::Encode(Bytes));
				R->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(C)});
				Reply(Done, Id, R);
			};
			Queue.Add(MoveTemp(W));
			return true;
		}
		else { Reply(Done, Id, nullptr, -32602, TEXT("no tool ") + Name); return true; }
	}
	else { Reply(Done, Id, nullptr, -32601, TEXT("no method ") + Method); return true; }
	Reply(Done, Id, Out);
	return true;
}

// ---- Listening ----
// A web page open on this computer could send requests here. It cannot hide where it comes from.
bool Welcome(const FHttpServerRequest& R)
{
	if (R.Body.Num() > kLargest) return false;
	for (const TPair<FString, TArray<FString>>& H : R.Headers)
	{
		if (H.Key.Equals(TEXT("Origin"), ESearchCase::IgnoreCase)) return false;
		if (H.Key.Equals(TEXT("Host"), ESearchCase::IgnoreCase))
			for (const FString& V : H.Value)
				if (!V.StartsWith(TEXT("localhost:")) && !V.StartsWith(TEXT("127.0.0.1:"))) return false;
	}
	return true;
}

void Start()
{
	uint32 Port = 0;
	if (!FParse::Value(FCommandLine::Get(), TEXT("AshLink="), Port) || Port < 1024 || Port > 65535) return;
	FHttpServerModule& Http = FHttpServerModule::Get();
	const TSharedPtr<IHttpRouter> Router = Http.GetHttpRouter(Port, true);
	if (!Router) { UE_LOG(LogAshLink, Warning, TEXT("No live link: port %u is taken"), Port); return; }
	const auto Bind = [&Router](const TCHAR* Path, EHttpServerRequestVerbs Verb, TFunction<bool(const FHttpServerRequest&, const FHttpResultCallback&)> Answer)
	{
		Router->BindRoute(FHttpPath(Path), Verb, FHttpRequestHandler::CreateLambda([Answer](const FHttpServerRequest& R, const FHttpResultCallback& Done)
		{
			if (!Welcome(R)) { Done(FHttpServerResponse::Error(EHttpServerResponseCodes::Forbidden, TEXT("not_welcome"), TEXT("this link is for programs on this computer"))); return true; }
			return Answer(R, Done);
		}));
	};
	const auto Plain = [](const FHttpResultCallback& Done, const FString& T) { Done(FHttpServerResponse::Create(T, TEXT("text/plain; charset=utf-8"))); };
	Bind(TEXT("/state"), EHttpServerRequestVerbs::VERB_GET, [Plain](const FHttpServerRequest&, const FHttpResultCallback& Done) { Plain(Done, State()); return true; });
	Bind(TEXT("/log"), EHttpServerRequestVerbs::VERB_GET, [Plain](const FHttpServerRequest&, const FHttpResultCallback& Done) { Plain(Done, FString::Join(AshCases::Recent(), TEXT("\n")) + TEXT("\n")); return true; });
	Bind(TEXT("/ask"), EHttpServerRequestVerbs::VERB_POST, [Plain](const FHttpServerRequest& R, const FHttpResultCallback& Done) { bool bOk; Plain(Done, Asked(Text(R), bOk)); return true; });
	Bind(TEXT("/do"), EHttpServerRequestVerbs::VERB_POST, [Plain](const FHttpServerRequest& R, const FHttpResultCallback& Done)
	{
		FWork W;
		W.Lines = LinesOf(Text(R));
		W.Say = [Plain, Done](bool, const FString& T) { Plain(Done, T); };
		Queue.Add(MoveTemp(W));
		return true;
	});
	Bind(TEXT("/mcp"), EHttpServerRequestVerbs::VERB_POST, [](const FHttpServerRequest& R, const FHttpResultCallback& Done) { return Mcp(R, Done); });
	AshCases::Listen(true);
	Ticking = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
	FCoreDelegates::OnEnginePreExit.AddLambda([]() { FTSTicker::RemoveTicker(Ticking); Queue.Reset(); AshCases::Listen(false); });
	Http.StartAllListeners();
	UE_LOG(LogAshLink, Display, TEXT("Live link on http://localhost:%u (this computer only)"), Port);
}

FDelayedAutoRegisterHelper GAshLinkStart(EDelayedRegisterRunPhase::EndOfEngineInit, []() { Start(); });
}  // namespace AshLink

#endif
