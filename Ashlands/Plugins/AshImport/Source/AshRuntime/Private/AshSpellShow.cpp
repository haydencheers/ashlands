#include "AshSpellShow.h"
#include "AshPerks.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshCharacter.h"
#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshMeshBuild.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshWerewolf.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StaticMeshResources.h"

#include <algorithm>
#include <cmath>

#include "ash/esm/Actors.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/Show.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSpellShow, Log, All);

struct FAshShowModel
{
	ash::nif::Show Show;
	UStaticMesh* Motes = nullptr;       // all its clouds
	TArray<UStaticMesh*> Shells;        // one for each of Show.shells
	TArray<bool> Fades;                 // whether that shell knows how to be faint
	float Round = 1.f;                  // seconds after which the motes begin again
	float Longest = 0.f;                // life of a mote
	float Reach = 1.f;                  // cm
};

namespace
{
constexpr float kShowUnit = AshConvert::DefaultUnitScale;
constexpr double kShowFar = 6000.0;     // cm from the eye: beyond, no show begins
constexpr double kPeopleFar = 5000.0;   // and nobody is dressed in light
constexpr float kPeopleEvery = 0.2f;    // seconds between looks at people
constexpr float kSpellLight = 2600.f, kSpellLightReach = 520.f;

TAutoConsoleVariable<float> CVarMagicBright(TEXT("Ash.MagicBright"), 1.f, TEXT("How bright the looks of spells are, for those built from now on (1: as made)"));

namespace fx = ash::magic::fx;
FString ShowText(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string ShowUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

// Those that are seen for as long as they last; the rest only when they come.
bool GoesOn(int32 Effect)
{
	switch (Effect)
	{
	case fx::Shield: case fx::FireShield: case fx::LightningShield: case fx::FrostShield: case fx::Levitate: case fx::FireDamage: case fx::ShockDamage:
	case fx::FrostDamage: case fx::Poison: case fx::Sanctuary: case fx::Paralyze: case fx::Silence: case 47: case 58: case 67: case 68: return true;
	default: return false;
	}
}

FVector FeetOf(const AActor& Who) { return Who.IsA<APawn>() ? FVector(0, 0, -Who.GetSimpleCollisionHalfHeight()) : FVector::ZeroVector; }

const APawn* PlayerOf(const UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}

bool EyeOf(const UWorld* W, FVector& Eye)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC) return false;
	FRotator Look;
	PC->GetPlayerViewPoint(Eye, Look);
	return true;
}

bool FromWithin(const AActor* Who)
{
	FVector Eye;
	return Who && Who == PlayerOf(Who->GetWorld()) && EyeOf(Who->GetWorld(), Eye) && FVector::DistSquared2D(Eye, Who->GetActorLocation()) < FMath::Square(60.0);
}

// The bodies of somebody that are drawn: the arms in first person, or the whole.
TArray<UAshPoseComponent*> BodiesOf(const AActor* Who)
{
	TInlineComponentArray<UAshPoseComponent*> All(Who);
	TArray<UAshPoseComponent*> Out;
	for (UAshPoseComponent* C : All) if (C->IsRegistered()) Out.Add(C);
	return Out;
}

UObject* ShapeOf(const UMeshComponent* C)
{
	if (const USkinnedMeshComponent* S = Cast<USkinnedMeshComponent>(C)) return S->GetSkinnedAsset();
	if (const UStaticMeshComponent* S = Cast<UStaticMeshComponent>(C)) return S->GetStaticMesh();
	return nullptr;
}
}  // namespace

UAshSpellShowSubsystem* UAshSpellShowSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>() : nullptr;
}

const ash::esm::WorldDatabase* UAshSpellShowSubsystem::Db() const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->World() : nullptr;
}

const ash::esm::MagicEffectData* UAshSpellShowSubsystem::Info(int32 Effect) const
{
	const ash::esm::WorldDatabase* D = Db();
	return D && Effect >= 0 && size_t(Effect) < D->magicEffects().size() ? &D->magicEffects()[size_t(Effect)] : nullptr;
}

FLinearColor UAshSpellShowSubsystem::ColourOf(const ash::esm::MagicEffectData& I) const
{
	const FLinearColor C = FLinearColor::FromSRGBColor(FColor(uint8(FMath::Clamp(I.red, 0, 255)), uint8(FMath::Clamp(I.green, 0, 255)), uint8(FMath::Clamp(I.blue, 0, 255))));
	const float Most = FMath::Max3(C.R, C.G, C.B);
	return Most > 0.01f ? FLinearColor(C.R / Most, C.G / Most, C.B / Most) : FLinearColor::White;
}

std::vector<const ash::esm::MagicEffectData*> UAshSpellShowSubsystem::Kinds(const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, int32 Most) const
{
	std::vector<const ash::esm::MagicEffectData*> Out;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		const ash::esm::MagicEffectData* I = E.range == Range || Range < 0 ? Info(E.effect) : nullptr;
		if (!I || int32(Out.size()) >= Most) continue;
		// One of each look: a spell that heals five things blinds nobody.
		if (std::none_of(Out.begin(), Out.end(), [I](const ash::esm::MagicEffectData* O) { return O->hitLook == I->hitLook && O->castLook == I->castLook && O->particles == I->particles; })) Out.push_back(I);
	}
	return Out;
}

float UAshSpellShowSubsystem::HeldBack(const AActor* Who) { return FromWithin(Who) ? 0.5f : 1.f; }

// ---- Models ----

const FAshShowModel* UAshSpellShowSubsystem::ModelOf(const FString& Look, const FString& Picture)
{
	const FString Key = (Look + TEXT("|") + Picture).ToLower();
	if (const TSharedPtr<FAshShowModel>* Found = Models.Find(Key)) return Found->Get();
	TSharedPtr<FAshShowModel>& Out = Models.Add(Key);
	const double T0 = FPlatformTime::Seconds();
	const ash::esm::WorldDatabase* D = Db();
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	const ash::esm::BaseObject* B = D ? D->findBase(ShowUtf8(Look)) : nullptr;
	UMaterial* Adds = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSpell.M_AshSpell"));
	UMaterial* Mist = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSpellMist.M_AshSpellMist"));
	UMaterial* ShellMaster = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSpellShell.M_AshSpellShell"));
	if (!B || B->model.empty() || !Data || !Data->IsOwned() || !Assets || !Adds || !Mist || !ShellMaster) return nullptr;
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError Bad;
	if (!Data->Files().read(ash::vfs::FileSystem::normalize("meshes/" + B->model), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), Bad)) return nullptr;
	TSharedPtr<FAshShowModel> M = MakeShared<FAshShowModel>();
	M->Show = ash::nif::extractShow(Nif);
	if (M->Show.empty()) return nullptr;
	M->Reach = FMath::Max(1.f, M->Show.reach * kShowUnit);
	for (const ash::nif::Cloud& C : M->Show.clouds) for (const ash::nif::Mote& Q : C.motes) M->Longest = FMath::Max(M->Longest, Q.life);
	// A mote may live on while the next round begins: it is put down once for each round until all have gone.
	const int32 Rounds = FMath::Clamp(FMath::CeilToInt(M->Longest / M->Show.length), 1, 4);
	M->Round = M->Show.length * Rounds;
	const float Bright = CVarMagicBright.GetValueOnGameThread();

	const auto Finished = [this](FMeshDescription& Desc, const TArray<FStaticMaterial>& Slots)
	{
		UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
		Mesh->SetStaticMaterials(Slots);
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bCommitMeshDescription = false;
		Params.bFastBuild = true;
		Params.bAllowCpuAccess = false;
		Mesh->BuildFromMeshDescriptions({&Desc}, Params);
		if (Mesh->GetRenderData())
			for (FStaticMeshLODResources& L : Mesh->GetRenderData()->LODResources)
				for (FStaticMeshSection& S : L.Sections) S.bCastShadow = S.bVisibleInRayTracing = false;
		Kept.Add(Mesh);
		return Mesh;
	};

	if (!M->Show.clouds.empty())
	{
		FMeshDescription Desc;
		FStaticMeshAttributes Attr(Desc);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(6);
		FAshMeshSlots Slots;
		for (const ash::nif::Cloud& C : M->Show.clouds)
		{
			UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(C.adds ? Adds : Mist, this);
			Kept.Add(MI);
			UTexture2D* Tex = !C.flash && !Picture.IsEmpty() ? Assets->Texture(ShowUtf8(Picture)) : nullptr;
			if (!Tex) Tex = Assets->Texture(C.material.baseTexture);
			if (Tex) MI->SetTextureParameterValue(TEXT("BaseTexture"), Tex);
			const TCHAR* Names[4] = {TEXT("C0"), TEXT("C1"), TEXT("C2"), TEXT("C3")};
			for (int32 I = 0; I < 4; ++I) MI->SetVectorParameterValue(Names[I], FLinearColor(C.colours[I][0], C.colours[I][1], C.colours[I][2]));
			MI->SetVectorParameterValue(TEXT("Alphas"), FLinearColor(C.colours[0][3], C.colours[1][3], C.colours[2][3], C.colours[3][3]) * C.material.alpha * (C.adds ? 1.f : 0.5f));
			MI->SetScalarParameterValue(TEXT("Bright"), Bright * (C.flash ? 0.2f : C.adds ? 0.8f : 0.2f));
			const FVector3f Pull = AshConvert::Position3f(C.pull[0], C.pull[1], C.pull[2], kShowUnit);
			MI->SetVectorParameterValue(TEXT("Pull"), FLinearColor(Pull.X, Pull.Y, Pull.Z, 0.f));
			MI->SetScalarParameterValue(TEXT("Softness"), C.motes.empty() ? 8.f : FMath::Clamp(C.motes[0].size * kShowUnit * 0.4f, 1.f, 30.f));
			const FPolygonGroupID Group = Desc.CreatePolygonGroup();
			Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slots.Slot(MI);
			int32 Count = 0;
			for (int32 Again = 0; Again < Rounds; ++Again)
				for (const ash::nif::Mote& Q : C.motes)
				{
					const FVector3f At = AshConvert::Position3f(Q.at[0], Q.at[1], Q.at[2], kShowUnit), Fast = AshConvert::Position3f(Q.speed[0], Q.speed[1], Q.speed[2], kShowUnit);
					const float Size = Q.size * kShowUnit, Chance = FMath::Frac(0.618034f * float(++Count));
					FVertexInstanceID V[4];
					for (int32 I = 0; I < 4; ++I)
					{
						const FVector2f K(I == 1 || I == 2 ? 1.f : 0.f, I > 1 ? 1.f : 0.f);
						const FVertexID Vert = Desc.CreateVertex();
						Attr.GetVertexPositions()[Vert] = At + FVector3f(K.X * 2 - 1, 0.f, 1 - K.Y * 2) * Size;
						V[I] = Desc.CreateVertexInstance(Vert);
						Attr.GetVertexInstanceNormals()[V[I]] = FVector3f::UpVector;
						Attr.GetVertexInstanceTangents()[V[I]] = FVector3f::ForwardVector;
						Attr.GetVertexInstanceBinormalSigns()[V[I]] = 1.f;
						Attr.GetVertexInstanceColors()[V[I]] = FVector4f(1, 1, 1, 1);
						auto UV = Attr.GetVertexInstanceUVs();
						UV.Set(V[I], 0, K);
						UV.Set(V[I], 1, FVector2f(Q.birth + Again * M->Show.length, Q.life));
						UV.Set(V[I], 2, FVector2f(Size, Q.grow));
						UV.Set(V[I], 3, FVector2f(Q.fade, Chance));
						UV.Set(V[I], 4, FVector2f(Fast.X, Fast.Y));
						UV.Set(V[I], 5, FVector2f(Fast.Z, 0.f));
					}
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[1], V[2]});
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[2], V[3]});
				}
		}
		M->Motes = Finished(Desc, Slots.Materials);
		// They go further than the squares they are built from.
		const FBox Now = M->Motes->GetBoundingBox();
		const FVector Far(M->Reach * 1.3f);
		M->Motes->SetPositiveBoundsExtension(FVector::Max(FVector::ZeroVector, Far - Now.Max));
		M->Motes->SetNegativeBoundsExtension(FVector::Max(FVector::ZeroVector, Now.Min + Far));
		M->Motes->CalculateExtendedBounds();
	}

	for (const ash::nif::Shell& S : M->Show.shells)
	{
		if (M->Shells.Num() >= 12) break;  // one file has 27 shards
		const bool bAdds = (S.part.material.alphaFlags & 1) && ((S.part.material.alphaFlags >> 5) & 15) == 0 && S.part.material.hasAlphaProperty;
		UMaterialInterface* Mat = nullptr;
		if (bAdds)
		{
			UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(ShellMaster, this);
			Kept.Add(MI);
			if (UTexture2D* Tex = Assets->Texture(S.part.material.baseTexture)) MI->SetTextureParameterValue(TEXT("BaseTexture"), Tex);
			MI->SetScalarParameterValue(TEXT("Bright"), Bright * S.part.material.alpha * 0.8f);
			Mat = MI;
		}
		else Mat = Assets->Material(S.part.material);
		FMeshDescription Desc;
		FStaticMeshAttributes Attr(Desc);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(1);
		FAshMeshSlots Slots;
		AshAppendShape(Desc, S.part, S.part.uvSets.empty() ? nullptr : &S.part.uvSets[0], &S.part.colors, nullptr, Slots.Slot(Mat), false);
		if (Desc.Triangles().Num() == 0) { M->Shells.Add(nullptr); M->Fades.Add(false); continue; }
		M->Shells.Add(Finished(Desc, Slots.Materials));
		M->Fades.Add(bAdds);
	}
	const double Took = FPlatformTime::Seconds() - T0;
	Built += Took;
	UE_LOG(LogAshSpellShow, Verbose, TEXT("Look %s: %d clouds, %d shells, %.1f s long, %.0f cm; built in %.1f ms"), *Key, int32(M->Show.clouds.size()), M->Shells.Num(), M->Show.length, M->Reach, Took * 1000.0);
	Models.FindChecked(Key) = M;
	return M.Get();
}

// ---- Shows ----

AActor* UAshSpellShowSubsystem::Stage()
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (Holder.IsValid() && Holder->GetWorld() == W) return Holder.Get();
	Shows.Reset();
	Lamps.Reset();
	Persons.Reset();
	Casters.Reset();
	Flying.Reset();
	Veils.Reset();
	if (!W || !W->HasBegunPlay()) return nullptr;
	AActor* A = W->SpawnActor<AActor>();
	if (!A) return nullptr;
	USceneComponent* Root = NewObject<USceneComponent>(A);
	A->SetRootComponent(Root);
	Root->RegisterComponent();
	Holder = A;
	return A;
}

int32 UAshSpellShowSubsystem::Play(const FAshShowAsk& Ask)
{
	AActor* A = Ask.Look.IsEmpty() ? nullptr : Stage();
	FVector Eye;
	if (!A || !EyeOf(A->GetWorld(), Eye)) return 0;
	const FVector Where = Ask.On ? Ask.On->GetSocketLocation(Ask.Bone) : Ask.At;
	const double Far = FVector::Dist(Where, Eye);
	if (Far > kShowFar) return 0;
	if (Shows.Num() >= kMostShows)
	{
		// The furthest gives way, if it is further than this one.
		int32 Worst = INDEX_NONE;
		double Most = Far;
		for (int32 I = 0; I < Shows.Num(); ++I)
			if (const USceneComponent* C = Shows[I].Root.Get(); C && FVector::Dist(C->GetComponentLocation(), Eye) > Most) { Most = FVector::Dist(C->GetComponentLocation(), Eye); Worst = I; }
		if (Worst == INDEX_NONE) { ++Refused; return 0; }
		Finish(Worst);
	}
	const FAshShowModel* M = ModelOf(Ask.Look, Ask.Picture);
	if (!M) return 0;
	const double Now = A->GetWorld()->GetTimeSeconds();
	FShow S;
	S.Id = NextId++;
	S.Model = M;
	S.On = Ask.On;
	S.bOn = Ask.On != nullptr;
	S.bLoop = Ask.bLoop;
	S.Start = Now;
	S.Over = Ask.bLoop ? DBL_MAX : Now + M->Show.length + (M->Motes ? M->Longest : 0.f);
	S.Colour = Ask.Colour;
	S.Light = Ask.Light;
	S.Strength = Ask.Strength;
	S.Name = Ask.Look.ToLower();
	const auto Plain = [](UStaticMeshComponent* C, UStaticMesh* Mesh)
	{
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetAffectDistanceFieldLighting(false);
		C->bReceivesDecals = false;
	};
	UStaticMeshComponent* Root = NewObject<UStaticMeshComponent>(A);
	Plain(Root, M->Motes);
	if (Ask.On) Root->SetupAttachment(Ask.On, Ask.Bone);
	Root->SetRelativeTransform(FTransform(Ask.Turn, Ask.At, FVector(Ask.Reach > 0.f ? Ask.Reach / M->Reach : 1.f)));
	Root->SetCustomPrimitiveDataFloat(0, float(Now));
	Root->SetCustomPrimitiveDataFloat(1, M->Round);
	Root->SetCustomPrimitiveDataFloat(2, Ask.bLoop ? 1e9f : M->Show.length);
	Root->SetCustomPrimitiveDataFloat(3, Ask.Strength);
	Root->SetCustomPrimitiveDataFloat(4, float(Ask.Drift.X));
	Root->SetCustomPrimitiveDataFloat(5, float(Ask.Drift.Y));
	Root->SetCustomPrimitiveDataFloat(6, float(Ask.Drift.Z));
	Root->RegisterComponent();
	S.Root = Root;
	for (UStaticMesh* Mesh : M->Shells)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(A);
		Plain(C, Mesh);
		C->SetupAttachment(Root);
		C->SetVisibility(Mesh != nullptr);
		C->SetCustomPrimitiveDataFloat(0, 0.f);
		C->RegisterComponent();
		S.Shells.Add(C);
	}
	Shows.Add(MoveTemp(S));
	MostAtOnce = FMath::Max(MostAtOnce, Shows.Num());
	return Shows.Last().Id;
}

void UAshSpellShowSubsystem::Stop(int32 Show)
{
	const UWorld* W = GetGameInstance()->GetWorld();
	for (FShow& S : Shows)
	{
		if (S.Id != Show || S.bEnds || !W) continue;
		const double Now = W->GetTimeSeconds();
		S.bEnds = true;
		S.Over = FMath::Min(S.Over, Now + (S.Model->Motes ? S.Model->Longest : 0.f) + 0.25);
		if (UStaticMeshComponent* Root = Cast<UStaticMeshComponent>(S.Root.Get())) Root->SetCustomPrimitiveDataFloat(2, float(Now - S.Start));
	}
}

void UAshSpellShowSubsystem::Finish(int32 Index)
{
	FShow& S = Shows[Index];
	for (const TWeakObjectPtr<UStaticMeshComponent>& C : S.Shells) if (C.IsValid()) C->DestroyComponent();
	if (S.Root.IsValid()) S.Root->DestroyComponent();
	Shows.RemoveAtSwap(Index);
}

void UAshSpellShowSubsystem::Tick(float DeltaTime)
{
	const UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !W->HasBegunPlay() || !Stage()) return;
	const double T0 = FPlatformTime::Seconds(), Now = W->GetTimeSeconds();
	FVector Eye = FVector::ZeroVector;
	EyeOf(W, Eye);
	for (int32 I = Shows.Num() - 1; I >= 0; --I)
	{
		FShow& S = Shows[I];
		USceneComponent* Root = S.Root.Get();
		if (!Root || Now >= S.Over || (S.bOn && !S.On.IsValid())) { Finish(I); continue; }
		const float Length = S.Model->Show.length, Gone = float(Now - S.Start), Left = float(S.Over - Now);
		const float At = S.bLoop ? FMath::Fmod(Gone, Length) : FMath::Min(Gone, Length);
		// Shells come and go softly; the motes see to themselves.
		const float Near = FMath::Min(1.f, Gone / 0.15f) * (S.bLoop && !S.bEnds ? 1.f : FMath::Clamp((S.bEnds ? Left : Length - Gone) / 0.25f, 0.f, 1.f));
		for (int32 K = 0; K < S.Shells.Num(); ++K)
		{
			UStaticMeshComponent* C = S.Shells[K].Get();
			if (!C || !S.Model->Shells[K]) continue;
			const ash::nif::Shell& H = S.Model->Show.shells[size_t(K)];
			const float Step = At * ash::nif::kShowRate;
			const size_t A = std::min(size_t(Step), H.way.size() - 1), B = std::min(A + 1, H.way.size() - 1);
			const float Mix = Step - FMath::FloorToFloat(Step);
			const auto Place = [&H](size_t Q) { return FTransform(AshConvert::Rotation(H.way[Q].rotation), AshConvert::Position(H.way[Q].translation, kShowUnit), FVector(FMath::Max(0.001f, FMath::Abs(H.way[Q].scale)))); };
			FTransform T = Place(A);
			if (B != A) { const FTransform Next = Place(B); T.BlendWith(Next, Mix); }
			if (H.faces)
			{
				// The square lies as the file has it when the eye looks along its own depth.
				const FVector To = Root->GetComponentTransform().InverseTransformPosition(Eye) - T.GetLocation();
				if (!To.IsNearlyZero()) T.SetRotation(FRotationMatrix::MakeFromZX(To, FVector::UpVector).ToQuat());
			}
			C->SetRelativeTransform(T);
			if (S.Model->Fades[K])
			{
				float Seen = 1.f;
				if (!H.alpha.empty())
				{
					const size_t Q = std::min(size_t(Step), H.alpha.size() - 1);
					Seen = FMath::Lerp(H.alpha[Q], H.alpha[std::min(Q + 1, H.alpha.size() - 1)], Mix);
				}
				C->SetCustomPrimitiveDataFloat(0, Seen * Near * S.Strength);
				C->SetCustomPrimitiveDataFloat(1, FMath::Frac(H.slideU * Gone));
				C->SetCustomPrimitiveDataFloat(2, FMath::Frac(H.slideV * Gone));
			}
			else C->SetVisibility(Near > 0.3f);
		}
	}
	Hands(Now);
	if ((LookIn -= DeltaTime) <= 0.f)
	{
		LookIn = kPeopleEvery;
		People(Now);
	}
	Light(Now);
	Spent += FPlatformTime::Seconds() - T0;
	++Frames;
}

// A few lamps for all of it: those shows nearest to the eye have them.
void UAshSpellShowSubsystem::Light(double Now)
{
	AActor* A = Holder.Get();
	FVector Eye;
	if (!A || !EyeOf(A->GetWorld(), Eye)) return;
	TArray<TPair<double, const FShow*>, TInlineAllocator<kMostShows>> Lit;
	for (const FShow& S : Shows)
		if (S.Light > 0.f && S.Root.IsValid()) Lit.Add({FVector::DistSquared(S.Root->GetComponentLocation(), Eye), &S});
	Lit.Sort([](const auto& L, const auto& Q) { return L.Key < Q.Key; });
	for (int32 I = 0; I < kMostLights; ++I)
	{
		if (I >= Lit.Num())
		{
			if (Lamps.IsValidIndex(I) && Lamps[I].IsValid() && Lamps[I]->IsVisible()) Lamps[I]->SetVisibility(false);
			continue;
		}
		if (!Lamps.IsValidIndex(I)) Lamps.SetNum(I + 1);
		if (!Lamps[I].IsValid())
		{
			UPointLightComponent* L = NewObject<UPointLightComponent>(A);
			L->SetMobility(EComponentMobility::Movable);
			L->SetCastShadows(false);
			L->SetAttenuationRadius(kSpellLightReach);
			L->SetupAttachment(A->GetRootComponent());
			L->RegisterComponent();
			Lamps[I] = L;
		}
		const FShow& S = *Lit[I].Value;
		UPointLightComponent* L = Lamps[I].Get();
		const float Gone = float(Now - S.Start), Whole = S.Model->Show.length;
		const float Share = FMath::Min(1.f, Gone / 0.08f) * (S.bLoop && !S.bEnds ? 1.f : FMath::Clamp(S.bEnds ? float(S.Over - Now) / 0.4f : 1.f - Gone / Whole, 0.f, 1.f));
		const float Flicker = 0.88f + 0.12f * FMath::Sin(Gone * 23.f + S.Id) * FMath::Sin(Gone * 9.f + S.Id * 2.3f);
		// Middle of the body, not its feet.
		L->SetWorldLocation(S.Root->Bounds.Origin);
		L->SetLightColor(S.Colour);
		L->SetIntensity(kSpellLight * S.Light * Share * Flicker);
		if (!L->IsVisible()) L->SetVisibility(true);
	}
}

// ---- What spells ask for ----

void UAshSpellShowSubsystem::Casting(AActor* Who, const std::vector<ash::esm::MagicEffect>& Effects, float HandSeconds)
{
	const auto All = Kinds(Effects, -1, 2);
	if (!Who || All.empty() || !Stage()) return;
	for (const ash::esm::MagicEffectData* I : All)
	{
		FAshShowAsk Ask;
		Ask.Look = I->castLook.empty() ? TEXT("VFX_DefaultCast") : *ShowText(I->castLook);
		Ask.Picture = ShowText(I->particles);
		Ask.On = Who->GetRootComponent();
		Ask.At = FeetOf(*Who);
		Ask.Colour = ColourOf(*I);
		Ask.Light = I == All[0] ? 0.7f : 0.f;
		Ask.Strength = HeldBack(Who);
		Play(Ask);
	}
	FHands H;
	H.Who = Who;
	H.Until = Who->GetWorld()->GetTimeSeconds() + HandSeconds;
	H.Picture = ShowText(All[0]->particles);
	H.Colour = ColourOf(*All[0]);
	Casters.Add(MoveTemp(H));
}

void UAshSpellShowSubsystem::Hands(double Now)
{
	for (int32 I = Casters.Num() - 1; I >= 0; --I)
	{
		FHands& H = Casters[I];
		if (!H.Who.IsValid() || Now >= H.Until)
		{
			for (const int32 Show : H.Show) Stop(Show);
			Casters.RemoveAtSwap(I);
			continue;
		}
		if (H.Show[0]) continue;
		// The arms may first be built for this very spell.
		static const FName Sides[2] = {TEXT("Bip01 R Hand"), TEXT("Bip01 L Hand")};
		for (UAshPoseComponent* Body : BodiesOf(H.Who.Get()))
		{
			if (!Body->IsVisible() || Body->GetBoneIndex(Sides[0]) == INDEX_NONE) continue;
			for (int32 K = 0; K < 2; ++K)
			{
				FAshShowAsk Ask;
				Ask.Look = TEXT("VFX_Hands");
				Ask.Picture = H.Picture;
				Ask.On = Body;
				Ask.Bone = Sides[K];
				Ask.bLoop = true;
				Ask.Colour = H.Colour;
				Ask.Light = K == 0 ? 0.35f : 0.f;
				H.Show[K] = Play(Ask);
			}
			break;
		}
	}
}

void UAshSpellShowSubsystem::Landed(AActor* Who, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range)
{
	const auto All = Kinds(Effects, Range, 2);
	if (!Who || !Stage()) return;
	for (const ash::esm::MagicEffectData* I : All)
	{
		if (I->hitLook.empty() || I->index == fx::Invisibility) continue;
		FAshShowAsk Ask;
		Ask.Look = ShowText(I->hitLook);
		Ask.Picture = ShowText(I->particles);
		Ask.On = Who->GetRootComponent();
		Ask.At = FeetOf(*Who);
		Ask.Colour = ColourOf(*I);
		Ask.Light = I == All[0] ? 0.6f : 0.f;
		Ask.Strength = HeldBack(Who) * (FromWithin(Who) ? 0.6f : 1.f);
		Play(Ask);
	}
}

void UAshSpellShowSubsystem::Bursts(const FVector& At, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, float Radius)
{
	const auto All = Kinds(Effects, Range, 2);
	for (const ash::esm::MagicEffectData* I : All)
	{
		FAshShowAsk Ask;
		Ask.Look = I->areaLook.empty() ? TEXT("VFX_DefaultArea") : *ShowText(I->areaLook);
		Ask.Picture = ShowText(I->particles);
		Ask.At = At;
		Ask.Reach = FMath::Max(70.f, Radius);
		Ask.Colour = ColourOf(*I);
		Ask.Light = I == All[0] ? 1.f + Radius / 400.f : 0.f;
		Play(Ask);
	}
}

void UAshSpellShowSubsystem::Fly(AActor* Bolt, const std::vector<ash::esm::MagicEffect>& Effects, const FVector& Velocity)
{
	const auto All = Kinds(Effects, ash::magic::kRangeTarget, 3);
	if (!Bolt || !Bolt->GetRootComponent()) return;
	TArray<int32> Mine;
	for (const ash::esm::MagicEffectData* I : All)
	{
		FAshShowAsk Ask;
		Ask.Look = I->boltLook.empty() ? TEXT("VFX_DefaultBolt") : *ShowText(I->boltLook);
		Ask.Picture = ShowText(I->particles);
		Ask.On = Bolt->GetRootComponent();
		// The file's bolts fly along its y, which is Unreal's turned round.
		Ask.Turn = Velocity.ToOrientationQuat() * FQuat(FVector::UpVector, UE_HALF_PI);
		Ask.bLoop = true;
		Ask.Drift = Velocity * 0.3f;  // all of it would draw a streak as long as a house
		Ask.Colour = ColourOf(*I);
		Ask.Light = Mine.IsEmpty() ? 1.2f : 0.f;
		if (const int32 Id = Play(Ask)) Mine.Add(Id);
	}
	if (Mine.Num()) Flying.Add(Bolt, MoveTemp(Mine));
}

void UAshSpellShowSubsystem::Land(AActor* Bolt)
{
	TArray<int32> Mine;
	if (!Flying.RemoveAndCopyValue(Bolt, Mine)) return;
	for (const int32 Id : Mine)
	{
		for (FShow& S : Shows)
			if (S.Id == Id && S.Root.IsValid())
			{
				// The tail stays where it is and dies there.
				S.Root->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
				S.bOn = false;
				for (int32 K = 4; K <= 6; ++K) if (UStaticMeshComponent* C = Cast<UStaticMeshComponent>(S.Root.Get())) C->SetCustomPrimitiveDataFloat(K, 0.f);
				for (const TWeakObjectPtr<UStaticMeshComponent>& C : S.Shells) if (C.IsValid()) C->SetVisibility(false);
			}
		Stop(Id);
	}
}

void UAshSpellShowSubsystem::Once(const TCHAR* Look, const FVector& At, USceneComponent* On)
{
	FAshShowAsk Ask;
	Ask.Look = Look;
	Ask.At = At;
	Ask.On = On;
	Ask.Colour = FLinearColor(0.8f, 0.7f, 1.f);
	Ask.Light = 0.8f;
	Play(Ask);
}

// ---- Light on things and people ----

UMaterialInterface* UAshSpellShowSubsystem::Glow(int32 Effect, float Strength)
{
	const ash::esm::MagicEffectData* I = Info(Effect);
	if (!I) return nullptr;
	TObjectPtr<UMaterialInstanceDynamic>& MI = Glows.FindOrAdd(Effect * 100 + FMath::RoundToInt(Strength * 50.f));
	if (MI) return MI;
	UMaterial* Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshGlow.M_AshGlow"));
	if (!Master) return nullptr;
	MI = UMaterialInstanceDynamic::Create(Master, this);
	MI->SetVectorParameterValue(TEXT("Colour"), ColourOf(*I));
	MI->SetScalarParameterValue(TEXT("Strength"), 0.65f * Strength * CVarMagicBright.GetValueOnGameThread());
	return MI;
}

void UAshSpellShowSubsystem::Lying(AActor* Thing, const ash::esm::BaseObject& Base)
{
	UAshSpellShowSubsystem* Me = Thing && Base.item && !Base.item->enchantment.empty() ? Get(Thing) : nullptr;
	const ash::esm::WorldDatabase* D = Me ? Me->Db() : nullptr;
	const ash::esm::EnchantmentData* En = D ? D->findEnchantment(Base.item->enchantment) : nullptr;
	if (!En || En->type == 0 || En->effects.empty()) return;  // a scroll is only paper
	UMaterialInterface* Over = Me->Glow(En->effects[0].effect, 0.35f);
	for (UStaticMeshComponent* C : TInlineComponentArray<UStaticMeshComponent*>(Thing))
	{
		C->SetOverlayMaterial(Over);
		C->SetOverlayMaterialMaxDrawDistance(3000.f);
	}
}

const TArray<UTexture2D*>& UAshSpellShowSubsystem::PicturesOf(const std::string& Model)
{
	const FString Key = ShowText(Model).ToLower();
	if (const TArray<UTexture2D*>* Found = Pictures.Find(Key)) return *Found;
	TArray<UTexture2D*>& Out = Pictures.Add(Key);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError Bad;
	if (!Data || !Assets || !Data->Files().read(ash::vfs::FileSystem::normalize("meshes/" + Model), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), Bad)) return Out;
	for (const ash::nif::MeshPart& P : ash::nif::extractMeshes(Nif))
		if (!P.material.baseTexture.empty())
			if (UTexture2D* T = Assets->Texture(P.material.baseTexture)) { Out.AddUnique(T); Kept.AddUnique(T); }
	return Out;
}

// A body is one mesh; its enchanted pieces are told by their pictures.
void UAshSpellShowSubsystem::WornGlow(FPerson& P, UMeshComponent* Body, const UAshReferenceComponent* Ref)
{
	TWeakObjectPtr<UObject>& Seen = P.Worn.FindOrAdd(Body);
	UObject* Shape = ShapeOf(Body);
	if (Seen.Get() == Shape) return;
	Seen = Shape;
	const bool bHad = Body->GetComponentMaterialSlotsOverlayMaterial().Num() > 0;
	const ash::esm::WorldDatabase* D = Db();
	const UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	const ash::esm::NpcLook* Look = Assets ? Assets->LookOf(Shape) : nullptr;
	TArray<TObjectPtr<UMaterialInterface>> Over;
	if (D && Look)
	{
		std::vector<std::string> Has;
		UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		if (!Ref) { if (Bag) for (const TPair<FString, FString>& W : Bag->Equipped) Has.push_back(ShowUtf8(W.Value)); }
		else if (const ash::items::Inventory* Pack = Bag ? Bag->InventoryIfBuilt(Ref->Key()) : nullptr) { for (const ash::items::ItemStack& S : Pack->stacks()) Has.push_back(S.id); }
		else if (const ash::esm::BaseObject* B = D->findBase(ShowUtf8(Ref->BaseId.ToString())); B && B->actor) for (const auto& [N, Id] : B->actor->inventory) Has.push_back(Id);
		for (const std::string& Id : Has)
		{
			const ash::esm::BaseObject* B = D->findItem(Id);
			const ash::esm::EnchantmentData* En = B && B->wearable && B->item && !B->item->enchantment.empty() ? D->findEnchantment(B->item->enchantment) : nullptr;
			if (!En || En->effects.empty()) continue;
			for (const ash::esm::ActorPart& Part : Look->parts)
			{
				const std::string Wanted = ash::esm::toLowerAscii(Part.bodyPart);
				if (std::none_of(B->wearable->parts.begin(), B->wearable->parts.end(), [&Wanted](const ash::esm::WearablePart& W) { return ash::esm::toLowerAscii(W.male) == Wanted || ash::esm::toLowerAscii(W.female) == Wanted; })) continue;
				for (UTexture2D* T : PicturesOf(Part.model))
					for (int32 I = 0; I < Body->GetNumMaterials(); ++I)
					{
						UTexture* Shown = nullptr;
						if (const UMaterialInterface* M = Body->GetMaterial(I); !M || !M->GetTextureParameterValue(FName(TEXT("BaseTexture")), Shown) || Shown != T) continue;
						if (Over.IsEmpty()) Over.SetNum(Body->GetNumMaterials());
						Over[I] = Glow(En->effects[0].effect, 0.3f);
					}
			}
		}
	}
	if (bHad) Body->EmptyMaterialSlotsOverlayMaterial();
	if (Over.Num()) Body->ApplyMaterialSlotsOverlayMaterial(Over);
}

// ---- Seen through ----

UMaterialInterface* UAshSpellShowSubsystem::Thin(UMaterialInterface* Of)
{
	if (!Of || Of->GetBlendMode() == BLEND_Translucent || Of->GetBlendMode() == BLEND_Additive) return Of;  // a ghost is as it is
	if (const TObjectPtr<UMaterialInstanceDynamic>* Found = Thins.Find(Of)) return *Found;
	UMaterial* Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshVeil.M_AshVeil"));
	if (!Master) return Of;
	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(Master, this);
	UTexture* T = nullptr;
	if (Of->GetTextureParameterValue(FName(TEXT("BaseTexture")), T) && T) MI->SetTextureParameterValue(TEXT("BaseTexture"), T);
	for (const TCHAR* Name : {TEXT("Diffuse"), TEXT("Emissive")})
		if (FLinearColor C; Of->GetVectorParameterValue(FName(Name), C)) MI->SetVectorParameterValue(Name, C);
	if (float V; Of->GetScalarParameterValue(FName(TEXT("VertexColorAmount")), V)) MI->SetScalarParameterValue(TEXT("VertexColorAmount"), V);
	float Clip = 0.5f;
	const bool bHoles = Of->GetBlendMode() == BLEND_Masked;
	if (bHoles) Of->GetScalarParameterValue(FName(TEXT("ClipValue")), Clip);
	MI->SetScalarParameterValue(TEXT("ClipValue"), bHoles ? Clip : -1.f);  // a solid one has no holes, whatever its picture says
	Thins.Add(Of, MI);
	return MI;
}

void UAshSpellShowSubsystem::Unveil(FVeiled& V)
{
	UMeshComponent* C = V.Mesh.Get();
	if (!C) return;
	if (ShapeOf(C) == V.Shape.Get())
		for (int32 I = 0; I < V.Was.Num(); ++I) C->SetMaterial(I, V.Was[I].Get());
	else C->EmptyOverrideMaterials();
	C->SetCastShadow(V.bShadow);
}

void UAshSpellShowSubsystem::Veil(AActor* Who, float Share)
{
	TInlineComponentArray<UMeshComponent*> Parts(Who);
	for (int32 I = Veils.Num() - 1; I >= 0; --I)
	{
		FVeiled& V = Veils[I];
		const UMeshComponent* C = V.Mesh.Get();
		if (C && C->GetOwner() != Who) continue;
		if (C && Share < 1.f && ShapeOf(C) == V.Shape.Get()) continue;
		Unveil(V);  // over, or dressed anew
		Veils.RemoveAtSwap(I);
	}
	if (Share >= 1.f) return;
	for (UMeshComponent* C : Parts)
	{
		FVeiled* Mine = Veils.FindByPredicate([C](const FVeiled& V) { return V.Mesh.Get() == C; });
		if (!Mine)
		{
			if (!ShapeOf(C)) continue;
			Mine = &Veils.AddDefaulted_GetRef();
			Mine->Mesh = C;
			Mine->Shape = ShapeOf(C);
			Mine->bShadow = C->CastShadow;
			Mine->Share = -1.f;
			for (int32 I = 0; I < C->GetNumMaterials(); ++I)
			{
				Mine->Was.Emplace(C->OverrideMaterials.IsValidIndex(I) ? C->OverrideMaterials[I].Get() : nullptr);
				C->SetMaterial(I, Thin(C->GetMaterial(I)));
			}
		}
		if (Mine->Share == Share) continue;
		Mine->Share = Share;
		C->SetCustomPrimitiveDataFloat(7, Share);
		C->SetCastShadow(Mine->bShadow && Share > 0.5f);
	}
}

// ---- People ----

void UAshSpellShowSubsystem::Dress(FPerson& P, float Share, bool bPlayer)
{
	AActor* Who = P.Who.Get();
	const UAshReferenceComponent* Ref = bPlayer ? nullptr : Who->FindComponentByClass<UAshReferenceComponent>();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	const bool bPlain = Share >= 1.f;
	int32 Newest = -1;
	if (const std::vector<ash::magic::Active>* On = Mg->OnThem(Ref); On && bPlain)
		for (const ash::magic::Active& A : *On)
			if (!A.constant && A.remaining > 0.3f && !ash::magic::instant(A.effect)) Newest = A.effect;
	UMaterialInterface* Status = Newest >= 0 ? Glow(Newest, bPlayer ? 0.16f : 0.3f) : nullptr;
	for (UAshPoseComponent* Body : BodiesOf(Who))
	{
		if (Body->GetOverlayMaterial() != Status) Body->SetOverlayMaterial(Status);
		if (bPlain) WornGlow(P, Body, Ref);
		else if (P.Worn.Remove(Body)) Body->EmptyMaterialSlotsOverlayMaterial();
	}
	// The weapon in the hand, whoever hung it there.
	FString Held;
	bool bAsked = false;
	for (UStaticMeshComponent* C : TInlineComponentArray<UStaticMeshComponent*>(Who))
	{
		if (C->GetAttachSocketName() != FName(TEXT("Weapon Bone"))) continue;
		if (!bAsked)
		{
			bAsked = true;
			if (bPlayer) { if (const UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Held = Bag->EquippedWeapon(); }
			else if (UAshCombatComponent* Cb = Who->FindComponentByClass<UAshCombatComponent>()) Held = Cb->WeaponId();
		}
		const ash::esm::BaseObject* B = D && !Held.IsEmpty() ? D->findItem(ShowUtf8(Held)) : nullptr;
		const ash::esm::EnchantmentData* En = B && B->item && !B->item->enchantment.empty() ? D->findEnchantment(B->item->enchantment) : nullptr;
		UMaterialInterface* Over = En && bPlain && !En->effects.empty() ? Glow(En->effects[0].effect, 0.35f) : Status;
		// The shine does not bend with a drawn bow (AshBow.cpp says how far it is drawn).
		if (const TArray<float>& Told = C->GetCustomPrimitiveData().Data; Told.Num() > 1 && Told[1] > 0.5f) Over = nullptr;
		if (C->GetOverlayMaterial() != Over) C->SetOverlayMaterial(Over);
	}
}

void UAshSpellShowSubsystem::People(double Now)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const APawn* Player = PlayerOf(W);
	FVector Eye;
	if (!Mg || !Player || !EyeOf(W, Eye)) return;
	const auto Know = [this](AActor* A) { if (!Persons.ContainsByPredicate([A](const FPerson& P) { return P.Who.Get() == A; })) Persons.AddDefaulted_GetRef().Who = A; };
	Know(const_cast<APawn*>(Player));
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
		if (AActor* A = C->GetOwner(); A && A != Player && FVector::DistSquared(A->GetActorLocation(), Eye) < FMath::Square(kPeopleFar)) Know(A);
	for (int32 I = Veils.Num() - 1; I >= 0; --I) if (!Veils[I].Mesh.IsValid()) Veils.RemoveAtSwap(I);

	// Who may have a show going on about them: the nearest few.
	TArray<TPair<double, int32>> Wanting;
	for (int32 I = Persons.Num() - 1; I >= 0; --I)
	{
		FPerson& P = Persons[I];
		AActor* Who = P.Who.Get();
		const double Far = Who ? FVector::Dist(Who->GetActorLocation(), Eye) : DBL_MAX;
		if (!Who || Far > kPeopleFar * 1.2)
		{
			if (Who) Veil(Who, 1.f);
			Stop(P.Lasting);
			Persons.RemoveAtSwap(I);
			continue;
		}
	}
	for (int32 I = 0; I < Persons.Num(); ++I)
	{
		FPerson& P = Persons[I];
		AActor* Who = P.Who.Get();
		const bool bPlayer = Who == Player;
		const UAshReferenceComponent* Ref = bPlayer ? nullptr : Who->FindComponentByClass<UAshReferenceComponent>();
		if (!bPlayer && !Ref) continue;
		float Share = 1.f;
		int32 Lasting = -1;
		if (const std::vector<ash::magic::Active>* On = Mg->OnThem(Ref); On && !On->empty())
		{
			float Blend = 0.f;
			bool bGone = false;
			for (const ash::magic::Active& A : *On)
			{
				if (A.effect == fx::Invisibility) bGone = true;
				else if (A.effect == fx::Chameleon) Blend += A.magnitude;
				else if (!A.constant && GoesOn(A.effect) && A.remaining > 0.2f) Lasting = A.effect;
			}
			// One still sees one's own hands well enough to use them.
			Share = bGone ? (bPlayer ? 0.3f : 0.06f) : 1.f - 0.85f * FMath::Clamp(Blend / 100.f, 0.f, 1.f);
		}
		Dress(P, Share, bPlayer);
		Veil(Who, Share);
		if (Share < 0.5f || FromWithin(Who)) Lasting = -1;
		if (P.Effect != Lasting) { Stop(P.Lasting); P.Lasting = 0; P.Effect = Lasting; }
		if (Lasting >= 0) Wanting.Add({FVector::DistSquared(Who->GetActorLocation(), Eye), I});
	}
	Wanting.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	for (int32 K = 0; K < Wanting.Num(); ++K)
	{
		FPerson& P = Persons[Wanting[K].Value];
		if (K >= kMostLasting) { Stop(P.Lasting); P.Lasting = 0; continue; }
		if (P.Lasting && Shows.ContainsByPredicate([&P](const FShow& S) { return S.Id == P.Lasting && !S.bEnds; })) continue;
		const ash::esm::MagicEffectData* I = Info(P.Effect);
		if (!I || I->hitLook.empty()) continue;
		FAshShowAsk Ask;
		Ask.Look = ShowText(I->hitLook);
		Ask.Picture = ShowText(I->particles);
		Ask.On = P.Who->GetRootComponent();
		Ask.At = FeetOf(*P.Who);
		Ask.bLoop = true;
		Ask.Colour = ColourOf(*I);
		Ask.Light = 0.35f;
		Ask.Strength = 0.55f;
		P.Lasting = Play(Ask);
	}
}

// ---- The player's own sight ----

float UAshSpellShowSubsystem::Sight() const
{
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	if (!Mg) return 0.f;
	constexpr int32 kBlind = 47;
	const float Night = FMath::Min(3.f, Mg->Total(fx::NightEye) * (AshPerks::Has(GetGameInstance(), AshPerks::Illusion, 25) ? 1.3f : 1.f) / 25.f), Dark = FMath::Min(6.f, Mg->Total(kBlind) / 12.5f);
	return Night - Dark;
}

float UAshSpellShowSubsystem::PlaceExposure(const UWorld* World)
{
	float Out = 0.f;
	if (World)
		for (const IInterface_PostProcessVolume* V : World->PostProcessVolumes)
			if (const FPostProcessVolumeProperties P = V->GetProperties(); P.bIsEnabled && P.bIsUnbound && P.Settings && P.Settings->bOverride_AutoExposureBias) Out = P.Settings->AutoExposureBias;
	return Out;
}

// ---- Tests and numbers ----

bool UAshSpellShowSubsystem::Ask(const FString& What, const FString& Rest, AActor* Who, double& Out) const
{
	if (What == TEXT("shows"))
	{
		Out = 0;
		for (const FShow& S : Shows) if (!S.bEnds && (Rest.IsEmpty() || S.Name.Contains(Rest))) ++Out;
		return true;
	}
	if (What == TEXT("spell-lights"))
	{
		Out = 0;
		for (const TWeakObjectPtr<UPointLightComponent>& L : Lamps) if (L.IsValid() && L->IsVisible()) ++Out;
		return true;
	}
	if (What == TEXT("sight")) { Out = Sight(); return true; }
	if (What != TEXT("glows") && What != TEXT("seen")) return false;
	if (!Who) return false;
	Out = What == TEXT("seen") ? 1 : 0;
	for (const UMeshComponent* C : TInlineComponentArray<UMeshComponent*>(Who))
	{
		if (What == TEXT("glows"))
		{
			int32 Here = C->GetOverlayMaterial() ? 1 : 0;
			for (const TObjectPtr<UMaterialInterface>& M : C->GetComponentMaterialSlotsOverlayMaterial()) if (M) Here = 1;
			Out += Here;
		}
		else if (const FVeiled* V = Veils.FindByPredicate([C](const FVeiled& Q) { return Q.Mesh.Get() == C; })) Out = FMath::Min(Out, double(V->Share));
	}
	return true;
}

void UAshSpellShowSubsystem::Report()
{
	int32 Lit = 0, Near = 0, Shells = 0;
	for (const TWeakObjectPtr<UPointLightComponent>& L : Lamps) if (L.IsValid() && L->IsVisible()) ++Lit;
	for (const FShow& S : Shows) Shells += S.Shells.Num();
	for (const FPerson& P : Persons) Near += P.Who.IsValid() ? 1 : 0;
	UE_LOG(LogAshSpellShow, Display, TEXT("Magic's looks: %d shows with %d shells (most at once %d of %d, %d refused), %d lights of %d, %d people looked at, %d surfaces seen through; %d models built in %.0f ms in all; %.3f ms a frame over %d frames"),
		Shows.Num(), Shells, MostAtOnce, kMostShows, Refused, Lit, kMostLights, Near, Veils.Num(), Models.Num(), Built * 1000.0, Spent * 1000.0 / FMath::Max(1, Frames), Frames);
	Spent = 0.0;
	Frames = MostAtOnce = Refused = 0;
}

static FAutoConsoleCommandWithWorld GAshMagicLookCmd(TEXT("Ash.MagicLook"), TEXT("Log how many looks of spells play here, and what they have cost since the last time"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (UAshSpellShowSubsystem* S = UAshSpellShowSubsystem::Get(W)) S->Report(); }));

// Ash.ShowLook <id> [particle picture] [loop]: any of the looks, two metres ahead.
static FAutoConsoleCommandWithWorldAndArgs GAshShowLookCmd(TEXT("Ash.ShowLook"), TEXT("Ash.ShowLook <VFX id> [picture] [loop]: play one of the looks of spells two metres ahead"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshSpellShowSubsystem* S = UAshSpellShowSubsystem::Get(W);
		const APawn* P = PlayerOf(W);
		if (!S || !P || A.IsEmpty()) return;
		FAshShowAsk Ask;
		Ask.Look = A[0];
		if (A.Num() > 1 && A[1] != TEXT("loop")) Ask.Picture = A[1];
		Ask.bLoop = A.Last() == TEXT("loop");
		Ask.At = P->GetActorLocation() + P->GetActorForwardVector() * 200.f + FeetOf(*P);
		Ask.Light = 1.f;
		if (!S->Play(Ask)) UE_LOG(LogAshSpellShow, Warning, TEXT("Nothing to show for %s"), *A[0]);
	}));
