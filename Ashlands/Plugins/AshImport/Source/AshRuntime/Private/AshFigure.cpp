#include "AshFigure.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshData.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifMoving.h"

UAshFigureComponent::UAshFigureComponent() { PrimaryComponentTick.bCanEverTick = true; }

// When how much of it is to be seen: the first of the file's keys for it, for its surfaces share them. Empty: it does not come and go.
static const ash::nif::KeyGroup<float>& FadesOf(const UObject* Context, const std::string& Model)
{
	static TMap<FString, ash::nif::KeyGroup<float>> Known;
	const std::string Path = ash::vfs::FileSystem::normalize("meshes/" + Model);
	const FString Key = UTF8_TO_TCHAR(Path.c_str());
	if (const auto* Found = Known.Find(Key)) return *Found;
	ash::nif::KeyGroup<float> Out;
	const UWorld* W = Context ? Context->GetWorld() : nullptr;
	const UAshDataSubsystem* Data = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshDataSubsystem>() : nullptr;
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError Bad;
	if (Data && Data->Files().read(Path, Bytes, Err) && Nif.parse(Bytes.data(), Bytes.size(), Bad))
		for (size_t I = 0; I < Nif.blocks().size() && Out.keys.empty(); ++I)
			if (const ash::nif::NiObject* O = Nif.block(int32_t(I)); O && O->type == ash::nif::BlockType::NiAlphaController)
				if (const auto* Keys = Nif.get<ash::nif::NiFloatData>(static_cast<const ash::nif::NiSingleDataController*>(O)->data)) Out = Keys->keys;
	return Known.Add(Key, MoveTemp(Out));
}

bool UAshFigureComponent::Is(const UObject* Context, const std::string& Model)
{
	const std::string Lower = ash::esm::toLowerAscii(Model);
	if (Lower.rfind("r\\", 0) != 0 && Lower.rfind("r/", 0) != 0) return false;
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(Context);
	return Assets && Assets->Clip(Lower, "Idle", true) && !FadesOf(Context, Model).keys.empty();  // (the silt strider moves by its own file: AshMoving.h)
}

bool UAshFigureComponent::Dress(AStaticMeshActor* A, const std::string& Model)
{
	const std::string Lower = ash::esm::toLowerAscii(Model);
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(A);
	if (!Is(A, Model)) return false;
	ash::esm::BaseObject Like;
	Like.id = "#figure/" + Lower;
	Like.type = ash::esm::BaseType::Creature;
	Like.model = Model;
	const FAshActorAsset& Asset = Assets->Actor(Like);
	if (!Asset.Mesh) return false;

	UAshFigureComponent* C = NewObject<UAshFigureComponent>(A, TEXT("Figure"));
	C->Skeleton = Asset.Skeleton;
	C->Body = NewObject<UAshPoseComponent>(A, TEXT("FigureBody"));
	C->Body->SetMobility(EComponentMobility::Movable);
	C->Body->SetSkinnedAssetAndUpdate(Asset.Mesh);
	C->Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->Body->SetupAttachment(A->GetRootComponent());
	A->AddInstanceComponent(C->Body);
	C->Body->RegisterComponent();
	if (UStaticMeshComponent* Still = A->GetStaticMeshComponent()) Still->SetVisibility(false);

	C->Fades = FadesOf(A, Model);
	if (!C->Fades.keys.empty())
		for (int32 I = 0; I < C->Body->GetNumMaterials(); ++I)
			if (UMaterialInstanceDynamic* Skin = C->Body->CreateDynamicMaterialInstance(I)) C->Skins.Add(Skin);
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	C->Start(TEXT("idle"));
	return true;
}

void UAshFigureComponent::Start(const FString& Group)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	UAshClip* Clip = Assets ? Assets->Clip(Skeleton, TCHAR_TO_UTF8(*Group), true) : nullptr;
	const UAshClip* Round = Clip ? Assets->Clip(Skeleton, TCHAR_TO_UTF8(*Group)) : nullptr;  // the stretch that goes round while nothing else is asked
	if (!Clip) return;
	Whole = Clip;
	Now = Group;
	Time = 0.f;
	LoopFrom = Round ? Round->Begins - Clip->Begins : 0.f;
	LoopTo = Round ? LoopFrom + Round->Length : Clip->Length;
	Body->Play(Clip, false);
	Body->Rate = 0.f;
	Show();
}

void UAshFigureComponent::PlayGroup(const FString& Group, int32 When)
{
	if (Group == Now && Next.IsEmpty()) return;
	if (When == 0 && Whole) Next = Group;
	else { Next.Empty(); Start(Group); }
}

void UAshFigureComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Whole || GetOwner()->IsHidden()) return;
	Time += DeltaTime;
	if (Next.IsEmpty() && Time >= LoopTo) Time = LoopTo - LoopFrom > 0.05f ? LoopFrom + FMath::Fmod(Time - LoopFrom, LoopTo - LoopFrom) : LoopTo;
	else if (!Next.IsEmpty() && Time >= Whole->Length)
	{
		const FString Then = Next;
		Next.Empty();
		Start(Then);
		return;
	}
	Show();
}

void UAshFigureComponent::Show()
{
	Body->Seek(FMath::Min(Time, Whole->Length));
	if (Fades.keys.empty()) return;
	Shown = FMath::Clamp(ash::nif::sampleKeys(Fades, Whole->Begins + Time, 1.f), 0.f, 1.f);
	Body->SetVisibility(Shown > 0.004f);
	for (UMaterialInstanceDynamic* Skin : Skins) if (Skin) Skin->SetScalarParameterValue(TEXT("Alpha"), Shown);
}
