#include "AshEnhanceCard.h"

#if PLATFORM_WINDOWS && PLATFORM_CPU_X86_FAMILY

#include "DynamicRHI.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "RHI.h"

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <d3d12.h>
#include <wrl/client.h>
#include <DirectML.h>
#include "onnxruntime_c_api.h"
#include "dml_provider_factory.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using Microsoft::WRL::ComPtr;

const OrtApi* CardApi()
{
	static const OrtApi* Api = []() -> const OrtApi*
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("NNERuntimeORT"));
		// By its whole path: Windows has an older one of the same name.
		void* Dll = Plugin ? FPlatformProcess::GetDllHandle(*FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Binaries/ThirdParty/Onnxruntime/Win64/onnxruntime.dll"))) : nullptr;
		using FBase = const OrtApiBase*(ORT_API_CALL*)();
		const FBase Base = Dll ? reinterpret_cast<FBase>(FPlatformProcess::GetDllExport(Dll, TEXT("OrtGetApiBase"))) : nullptr;
		return Base ? Base()->GetApi(ORT_API_VERSION) : nullptr;
	}();
	return Api;
}

class FCardModel final : public FAshCardModel
{
public:
	OrtEnv* Env = nullptr;
	OrtSessionOptions* Options = nullptr;
	OrtSession* Session = nullptr;
	OrtMemoryInfo* Memory = nullptr;
	char *InName = nullptr, *OutName = nullptr;
	OrtAllocator* Allocator = nullptr;
	ComPtr<ID3D12CommandQueue> Queue;
	ComPtr<IDMLDevice> Device;
	int64_t InShape[4] = {1, 3, 0, 0}, OutShape[4] = {1, 3, 0, 0};

	virtual ~FCardModel() override
	{
		const OrtApi* A = CardApi();
		if (!A) return;
		if (InName) Drop(A->AllocatorFree(Allocator, InName));
		if (OutName) Drop(A->AllocatorFree(Allocator, OutName));
		if (Session) A->ReleaseSession(Session);
		if (Options) A->ReleaseSessionOptions(Options);
		if (Memory) A->ReleaseMemoryInfo(Memory);
		if (Env) A->ReleaseEnv(Env);
	}

	static void Drop(OrtStatus* S) { if (S) CardApi()->ReleaseStatus(S); }
	static bool Good(OrtStatus* S, FString& Why)
	{
		if (!S) return true;
		Why = UTF8_TO_TCHAR(CardApi()->GetErrorMessage(S));
		CardApi()->ReleaseStatus(S);
		return false;
	}

	bool Start(TConstArrayView64<uint8> Onnx, int32 InSide, int32 OutSide, FString& Why)
	{
		const OrtApi* A = CardApi();
		if (!A) { Why = TEXT("the library is not there"); return false; }
		ID3D12Device* Card = GDynamicRHI && RHIGetInterfaceType() == ERHIInterfaceType::D3D12 ? static_cast<ID3D12Device*>(GDynamicRHI->RHIGetNativeDevice()) : nullptr;
		if (!Card) { Why = TEXT("not drawn with DirectX 12"); return false; }
		D3D12_COMMAND_QUEUE_DESC Lane = {};
		Lane.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
		Lane.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
		if (FAILED(Card->CreateCommandQueue(&Lane, IID_PPV_ARGS(&Queue)))) { Why = TEXT("no queue of its own"); return false; }
		if (FAILED(DMLCreateDevice(Card, DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&Device)))) { Why = TEXT("no DirectML"); return false; }
		const OrtDmlApi* Dml = nullptr;
		if (!Good(A->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "Ashlands", &Env), Why) || !Good(A->CreateSessionOptions(&Options), Why)
			|| !Good(A->DisableMemPattern(Options), Why) || !Good(A->SetSessionExecutionMode(Options, ORT_SEQUENTIAL), Why)
			|| !Good(A->GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&Dml)), Why)
			|| !Good(Dml->SessionOptionsAppendExecutionProvider_DML1(Options, Device.Get(), Queue.Get()), Why)) return false;
		// Every size is known: the whole of the model is made ready once.
		if (!Good(A->CreateSessionFromArray(Env, Onnx.GetData(), size_t(Onnx.Num()), Options, &Session), Why)) return false;
		if (!Good(A->GetAllocatorWithDefaultOptions(&Allocator), Why) || !Good(A->SessionGetInputName(Session, 0, Allocator, &InName), Why) || !Good(A->SessionGetOutputName(Session, 0, Allocator, &OutName), Why)) return false;
		if (!Good(A->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &Memory), Why)) return false;
		InShape[2] = InShape[3] = InSide;
		OutShape[2] = OutShape[3] = OutSide;
		return true;
	}

	virtual bool Run(const float* In, float* Out) override
	{
		const OrtApi* A = CardApi();
		FString Why;
		OrtValue *X = nullptr, *Y = nullptr;
		const size_t InBytes = size_t(InShape[2] * InShape[3] * 3) * sizeof(float), OutBytes = size_t(OutShape[2] * OutShape[3] * 3) * sizeof(float);
		const bool bOk = Good(A->CreateTensorWithDataAsOrtValue(Memory, const_cast<float*>(In), InBytes, InShape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &X), Why)
			&& Good(A->CreateTensorWithDataAsOrtValue(Memory, Out, OutBytes, OutShape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &Y), Why)
			&& Good(A->Run(Session, nullptr, &InName, &X, 1, &OutName, 1, &Y), Why);
		if (X) A->ReleaseValue(X);
		if (Y) A->ReleaseValue(Y);
		if (!bOk) UE_LOG(LogTemp, Warning, TEXT("Larger pictures: %s"), *Why);
		return bOk;
	}
};
}  // namespace

TSharedPtr<FAshCardModel> FAshCardModel::Open(TConstArrayView64<uint8> Onnx, int32 InSide, int32 OutSide, FString& Why)
{
	TSharedPtr<FCardModel> M = MakeShared<FCardModel>();
	return M->Start(Onnx, InSide, OutSide, Why) ? M : TSharedPtr<FAshCardModel>();
}

#include "Windows/HideWindowsPlatformTypes.h"

#else

TSharedPtr<FAshCardModel> FAshCardModel::Open(TConstArrayView64<uint8>, int32, int32, FString& Why)
{
	Why = TEXT("not on this system");
	return nullptr;
}

#endif
