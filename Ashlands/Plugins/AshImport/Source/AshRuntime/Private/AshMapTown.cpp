#include "AshMapTown.h"
#include "AshAssets.h"
#include "AshMapPaint.h"
#include "AshMeshBuild.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PreviewScene.h"
#include "StaticMeshAttributes.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMapTown, Log, All);

void AshMarkRuntimeMesh(UStaticMesh* Mesh);

namespace
{
constexpr double kTownCell = 8192.0 * AshConvert::DefaultUnitScale;      // cm
constexpr double kTownPoint = kTownCell / FAshMapPaint::kPlain;          // cm for one point of the map
constexpr double kTownRest = 0.012, kTownMoves = 0.003;                  // seconds a frame; while one zooms or turns the picture comes first
constexpr float kTownSmallest = 120.f * AshConvert::DefaultUnitScale;    // what is smaller across is not seen from up here
constexpr int32 kTownRing = 4;                                           // cells each way
}  // namespace

FAshMapTown::FAshMapTown(const UGameInstance* InGI, FAshMapPaint& InPaint, FIntPoint InMinCell, FIntPoint InMaxCell)
	: GI(InGI), Paint(InPaint), Min(InMinCell), Max(InMaxCell)
{
	Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreateDefaultLighting(false).AllowAudioPlayback(false).SetCreatePhysicsScene(false)
		.ShouldSimulatePhysics(false).SetTransactional(false).SetEditor(false));
	// A sun from the north-west, as maps are shaded, and a weak light from the other side so that shadows are not black.
	const auto Light = [this](FRotator Way, float Strength, FLinearColor Colour, bool bShadows)
	{
		UDirectionalLightComponent* L = NewObject<UDirectionalLightComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		L->SetMobility(EComponentMobility::Movable);
		L->Intensity = Strength;
		L->LightColor = Colour.ToFColor(true);
		L->CastShadows = bShadows;
		L->bAtmosphereSunLight = false;
		L->ForwardShadingPriority = bShadows ? 1 : 0;
		L->DynamicShadowDistanceMovableLight = 200000.f;
		Scene->AddComponent(L, FTransform(Way));
	};
	Light(FRotator(-48.f, 50.f, 0.f), 6.2f, FLinearColor(1.f, 0.96f, 0.88f), true);
	Light(FRotator(-60.f, 215.f, 0.f), 2.4f, FLinearColor(0.75f, 0.87f, 1.f), false);

	Camera = NewObject<USceneCaptureComponent2D>(GetTransientPackage(), NAME_None, RF_Transient);
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->bAlwaysPersistRenderingState = false;
	Camera->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;  // its fourth channel says where there is nothing
	FEngineShowFlags& F = Camera->ShowFlags;
	F.SetGlobalIllumination(false);
	F.SetLumenGlobalIllumination(false);
	F.SetLumenReflections(false);
	F.SetScreenSpaceReflections(false);
	F.SetAmbientOcclusion(false);
	F.SetDistanceFieldAO(false);
	F.SetFog(false);
	F.SetVolumetricFog(false);
	F.SetAtmosphere(false);
	F.SetCloud(false);
	F.SetSkyLighting(false);
	F.SetMotionBlur(false);
	F.SetTemporalAA(false);
	F.SetAntiAliasing(false);  // a larger picture is taken instead
	F.SetBloom(false);
	F.SetEyeAdaptation(false);
	Scene->AddComponent(Camera, FTransform::Identity);

	Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
	Target->ClearColor = FLinearColor(0, 0, 0, 1);
	Target->bAutoGenerateMips = false;
	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMapOver.M_AshMapOver")))
		Over = UMaterialInstanceDynamic::Create(Master, GetTransientPackage());
}

FAshMapTown::~FAshMapTown()
{
	if (Pictures) UE_LOG(LogAshMapTown, Display, TEXT("Map in 3D: %d cells, %d things in %d quarters; %d pictures; %.2f s of work, the longest step %.1f ms"),
		Ready, Placed, Quarters.Num(), Pictures, Worked, Longest * 1000.0);
}

void FAshMapTown::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Camera);
	Collector.AddReferencedObject(Target);
	Collector.AddReferencedObject(Over);
	for (auto& [At, Q] : Quarters) Collector.AddReferencedObjects(Q.Models);
	Collector.AddReferencedObjects(Grounds);
	for (auto& [Mesh, List] : Waiting) if (Mesh) { TObjectPtr<UStaticMesh> Keep = Mesh; Collector.AddReferencedObject(Keep); }
}

bool FAshMapTown::AddThings(FIntPoint Cell, double Until)
{
	const UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshAssetSubsystem* Assets = GI->GetSubsystem<UAshAssetSubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	const ash::esm::MergedCell* C = Db && Assets ? Db->findExterior(Cell.X, Cell.Y) : nullptr;
	if (Under != Cell) { Under = Cell; Next = 0; Waiting.Reset(); }
	const int32 Count = C ? int32(C->refs.size()) : 0;
	for (; Next < Count; ++Next)
	{
		if (FPlatformTime::Seconds() > Until) return false;
		const ash::esm::PlacedRef& P = C->refs[size_t(Next)];
		const ash::esm::BaseObject* Base = Db->findBase(P.ref.baseId);
		using ash::esm::BaseType;
		if (!Base || Base->model.empty() || Paint.LeftOut(&P) || Standing.Contains(&P)) continue;
		if (Seen && Seen(FVector2D(P.ref.pos[0], P.ref.pos[1])) < 0.4f) continue;
		if (Base->type != BaseType::Static && Base->type != BaseType::Activator && Base->type != BaseType::Door && Base->type != BaseType::Container) continue;
		if (ash::esm::toLowerAscii(Base->model).rfind("marker_", 0) == 0) continue;
		const FAshRuntimeMesh& M = Assets->StaticMesh(Base->model);
		if (!M.Mesh || M.bEditorOnly || M.Mesh->GetBounds().SphereRadius * 2.0 * P.ref.scale < kTownSmallest) continue;
		Standing.Add(&P);
		Quarters.FindOrAdd(QuarterOf(Cell)).Things.Add(&P);
		Waiting.FindOrAdd(M.Mesh).Add(FTransform(AshConvert::Rotation(ash::esm::refRotationMatrix(P.ref.rot)), AshConvert::Position(P.ref.pos, AshConvert::DefaultUnitScale), FVector(P.ref.scale)));
	}
	FQuarter& Mine = Quarters.FindOrAdd(QuarterOf(Cell));
	for (const auto& [Mesh, List] : Waiting)
	{
		TObjectPtr<UInstancedStaticMeshComponent>& Comp = Mine.Models.FindOrAdd(Mesh);
		if (!Comp)
		{
			Comp = NewObject<UInstancedStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
			Comp->SetStaticMesh(Mesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetVisibleInRayTracing(false);
			Scene->AddComponent(Comp, FTransform::Identity);
		}
		Comp->AddInstances(List, false, true);
		Placed += List.Num();
	}
	Waiting.Reset();
	Under = FIntPoint(MAX_int32, MAX_int32);
	return true;
}

// The land at its own heights, with the sea flat over it, as the picture on it has it.
void FAshMapTown::AddGround(FIntPoint Cell, UTexture2D* Picture)
{
	TObjectPtr<UStaticMeshComponent>& Comp = Grounds.FindOrAdd(Cell);
	if (Comp)  // a finer picture of the same land
	{
		if (UMaterialInstanceDynamic* MI = Cast<UMaterialInstanceDynamic>(Comp->GetMaterial(0))) MI->SetTextureParameterValue(TEXT("BaseTexture"), Picture);
		return;
	}
	const UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshOpaque.M_AshMeshOpaque"));
	if (!Db || !Master) return;
	// Every second point of the land: from up here one sees no difference, and all of them took 20 ms for each cell, a stutter in every zoom.
	constexpr int32 Every = 2, Full = ash::esm::kLandVerts, N = (Full - 1) / Every + 1;
	const auto Point = [](int32 I) { return (I / N * Every) * Full + I % N * Every; };
	TArray<float> H;
	H.Init(0.f, N * N);
	if (const auto It = Db->lands().find({Cell.X, Cell.Y}); It != Db->lands().end() && It->second.land.hasHeights)
	{
		const auto Raw = ash::esm::accumulateHeights(It->second.land);
		for (int32 I = 0; I < N * N; ++I) H[I] = FMath::Max(0.f, float(Raw[size_t(Point(I))] * ash::esm::kLandHeightScale)) * AshConvert::DefaultUnitScale;
	}
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();
	Attr.GetVertexInstanceUVs().SetNumChannels(1);
	const FPolygonGroupID Group = Desc.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Land");
	const float Step = float(kTownCell / (N - 1));
	// Slopes at the edge are taken across it: from this side alone they broke the light along every border.
	TMap<FIntPoint, TArray<float>> Beside;
	const auto Height = [&](int32 X, int32 Y) -> float
	{
		if (X >= 0 && Y >= 0 && X < N && Y < N) return H[Y * N + X];
		const FIntPoint To(X < 0 ? -1 : X >= N ? 1 : 0, Y < 0 ? -1 : Y >= N ? 1 : 0);
		TArray<float>* There = Beside.Find(To);
		if (!There)
		{
			There = &Beside.Add(To);
			if (const auto It = Db->lands().find({Cell.X + To.X, Cell.Y + To.Y}); It != Db->lands().end() && It->second.land.hasHeights)
			{
				const auto Raw = ash::esm::accumulateHeights(It->second.land);
				There->SetNum(N * N);
				for (int32 I = 0; I < N * N; ++I) (*There)[I] = FMath::Max(0.f, float(Raw[size_t(Point(I))] * ash::esm::kLandHeightScale)) * AshConvert::DefaultUnitScale;
			}
		}
		// The two cells share their edge, so one step over it is the second row of the other.
		return There->Num() ? (*There)[(Y - To.Y * (N - 1)) * N + X - To.X * (N - 1)] : H[FMath::Clamp(Y, 0, N - 1) * N + FMath::Clamp(X, 0, N - 1)];
	};
	TArray<FVertexInstanceID> V;
	for (int32 J = 0; J < N; ++J)  // rows from the south
		for (int32 I = 0; I < N; ++I)
		{
			const auto& At = Height;
			const FVertexID Vert = Desc.CreateVertex();
			Attr.GetVertexPositions()[Vert] = FVector3f(I * Step, -J * Step, At(I, J));
			const FVertexInstanceID Vi = Desc.CreateVertexInstance(Vert);
			const FVector3f Up = FVector3f((At(I - 1, J) - At(I + 1, J)) / (2 * Step), -(At(I, J - 1) - At(I, J + 1)) / (2 * Step), 1.f).GetSafeNormal();
			Attr.GetVertexInstanceNormals()[Vi] = Up;
			Attr.GetVertexInstanceTangents()[Vi] = FVector3f(1, 0, 0);
			Attr.GetVertexInstanceBinormalSigns()[Vi] = 1.f;
			// The flat map is shaded on the screen, this in light: brought to the same darkness, or the unknown ends in squares.
			const FLinearColor Shade(AshMapShade(Seen ? Seen(FVector2D((Cell.X + double(I) / (N - 1)) * 8192.0, (Cell.Y + double(J) / (N - 1)) * 8192.0)) : 1.f));
			Attr.GetVertexInstanceColors()[Vi] = FVector4f(FLinearColor(Shade.ToFColor(false)));
			Attr.GetVertexInstanceUVs().Set(Vi, 0, FVector2f(float(I) / (N - 1), 1.f - float(J) / (N - 1)));
			V.Add(Vi);
		}
	for (int32 J = 0; J + 1 < N; ++J)
		for (int32 I = 0; I + 1 < N; ++I)
		{
			const int32 A = J * N + I;
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[A], V[A + 1], V[A + N]});
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[A + 1], V[A + N + 1], V[A + N]});
		}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(Master, Mesh);
	MI->SetTextureParameterValue(TEXT("BaseTexture"), Picture);
	MI->SetScalarParameterValue(TEXT("VertexColorAmount"), 1.f);
	Mesh->SetStaticMaterials({AshMaterialSlot(MI, TEXT("Land"))});
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Mesh->BuildFromMeshDescriptions({&Desc}, Params);
	AshMarkRuntimeMesh(Mesh);
	Comp = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SetStaticMesh(Mesh);
	Comp->SetMaterial(0, MI);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetVisibleInRayTracing(false);
	Scene->AddComponent(Comp, FTransform(FVector(Cell.X * kTownCell, -Cell.Y * kTownCell, 0.0)));
}

uint32 FAshMapTown::LookOf(FIntPoint Cell, float& Share, float* Most) const
{
	uint32 Hash = 1;
	Share = 1.f;
	if (Most) *Most = Seen ? 0.f : 1.f;
	if (!Seen) return Hash;
	Share = 0.f;
	for (int32 J = 0; J <= 4; ++J)
		for (int32 I = 0; I <= 4; ++I)
		{
			const float S = Seen(FVector2D((Cell.X + I / 4.0) * 8192.0, (Cell.Y + J / 4.0) * 8192.0));
			Share += S / 25.f;
			if (Most) *Most = FMath::Max(*Most, S);
			Hash = HashCombine(Hash, uint32(S * 9.f + 0.5f));
		}
	return Hash;
}

void FAshMapTown::Look()
{
	Opened = FPlatformTime::Seconds();
	bUp = false;
	Last = FView();
	for (auto& [At, C] : Cells)
	{
		float Share;
		if (!C.Ground || LookOf(At, Share) == C.Look) continue;
		if (TObjectPtr<UStaticMeshComponent>* Comp = Grounds.Find(At); Comp && *Comp) Scene->RemoveComponent(*Comp);
		Grounds.Remove(At);
		C.Ground = 0;
		C.bThings = false;  // more of them may be known
	}
}

void FAshMapTown::Leave(FIntPoint Mid)
{
	constexpr int32 kLeave = 12;  // cells from the middle to the quarter's near edge
	const auto Far = [Mid](FIntPoint Q) { return FMath::Max(FMath::Abs(Q.X * 8 + 4 - Mid.X), FMath::Abs(Q.Y * 8 + 4 - Mid.Y)) - 4 > kLeave; };
	for (auto It = Quarters.CreateIterator(); It; ++It)
	{
		if (!Far(It.Key())) continue;
		for (auto& [Mesh, Comp] : It.Value().Models) if (Comp) { Placed -= Comp->GetInstanceCount(); Scene->RemoveComponent(Comp); }
		for (const void* Thing : It.Value().Things) Standing.Remove(Thing);
		It.RemoveCurrent();
	}
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		if (!Far(QuarterOf(It.Key()))) continue;
		if (TObjectPtr<UStaticMeshComponent>* Comp = Grounds.Find(It.Key()); Comp && *Comp) Scene->RemoveComponent(*Comp);
		Grounds.Remove(It.Key());
		Paint.DropBare(It.Key());
		It.RemoveCurrent();
	}
}

void FAshMapTown::Tick(const FView& View, float Delta)
{
	if (!Over || View.Size.X < 16 || View.Size.Y < 16) return;
	const double T0 = FPlatformTime::Seconds();
	TRACE_CPUPROFILER_EVENT_SCOPE(AshMapTown);
	const bool bMoves = View.Centre != Before.Centre || View.Distance != Before.Distance || View.Yaw != Before.Yaw || View.Pitch != Before.Pitch;
	Before = View;
	if (bMoves) MovedAt = T0;
	const double Work = T0 - MovedAt < 0.15 ? kTownMoves : kTownRest;
	const FVector2D On = View.Centre / FAshMapPaint::kPlain;  // in cells from the map's north-west corner
	const FIntPoint Mid(Min.X + FMath::FloorToInt32(On.X), Max.Y - FMath::FloorToInt32(On.Y));
	if (Mid != LastMid) { LastMid = Mid; Leave(Mid); }
	const bool bNear = View.Distance < kFrom;
	bool bClose = bNear;
	Ready = 0;
	if (View.Distance < kAhead)
	{
		// The nearest first: from the middle in rings.
		bool bBusy = false;
		for (int32 Ring = 0; Ring <= (bNear ? kTownRing : 1); ++Ring)
			for (int32 Y = -Ring; Y <= Ring; ++Y)
				for (int32 X = -Ring; X <= Ring; ++X)
				{
					const FIntPoint At = Mid + FIntPoint(X, Y);
					if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) != Ring || At.X < Min.X || At.X > Max.X || At.Y < Min.Y || At.Y > Max.Y) continue;
					// Drawn as soon as any corner of it is lit, or what is known would end in squares.
					float Share, Most;
					const uint32 Looks = LookOf(At, Share, &Most);
					if (Most < 0.01f) { ++Ready; continue; }  // nothing of it is known
					FCell& C = Cells.FindOrAdd(At);
					// A coarse ground is there at once, and the buildings on it; the fine one takes its place.
					const int32 Side = !C.Ground ? 256 : Ring <= 1 ? 1024 : 512;
					if (C.Ground < Side)
					{
						int32 Has = 0;
						if (UTexture2D* T = Paint.Bare(At, Side, Has); T && Has > C.Ground && !bBusy && (T0 - MovedAt > 0.15 || T0 - Laid > 0.05))
						{
							AddGround(At, T);
							Laid = T0;
							C.Ground = Has;
							C.Look = Looks;
							Changed = FPlatformTime::Seconds();
							bBusy = Changed - T0 > Work;
						}
					}
					const bool bKnown = Most > 0.4f;
					if (!C.bThings && !bBusy && C.Ground && bKnown)
					{
						C.bThings = AddThings(At, T0 + Work);
						if (C.bThings) Changed = FPlatformTime::Seconds();
						bBusy = FPlatformTime::Seconds() - T0 > Work;
					}
					const bool bDone = (C.bThings || !bKnown) && C.Ground;
					Ready += bDone;
					if (Ring == 0 && !bDone) bClose = false;  // the rest joins as it comes
				}
	}
	const double Now = FPlatformTime::Seconds();
	if (bClose && !bUp)
	{
		bUp = true;
		UE_LOG(LogAshMapTown, Display, TEXT("Map in 3D: the middle stands %.2f s after opening, %d cells ready"), Now - Opened, Ready);
	}
	Worked += Now - T0;
	Longest = FMath::Max(Longest, Now - T0);

	const float Want = bClose || (bNear && Shown > 0.f) ? float(FMath::SmoothStep(0.0, 1.0, (kFrom - View.Distance) / (kFrom - kFull))) : 0.f;
	Shown = FMath::FInterpConstantTo(Shown, Want, Delta, 2.5f);
	Over->SetScalarParameterValue(TEXT("Much"), Shown);
	if (Shown <= 0.f && Want <= 0.f) return;
	// Pictures of the things themselves arrive a little after them, so go on for a moment after a change.
	const bool bMoved = View.Centre != Last.Centre || View.Size != Last.Size || View.Distance != Last.Distance || View.Yaw != Last.Yaw || View.Pitch != Last.Pitch;
	if (bMoved || (Now - Changed < 4.0 && Now - Taken > 0.1)) Photograph(View);
}

void FAshMapTown::Photograph(const FView& View)
{
	// Half as large again as the screen, for smooth edges.
	const double Up = FMath::Min(1.5, 2880.0 / View.Size.X);
	const FIntPoint Want(FMath::RoundToInt32(View.Size.X * Up), FMath::RoundToInt32(View.Size.Y * Up));
	if (Target->SizeX != Want.X || Target->SizeY != Want.Y)
	{
		Target->InitCustomFormat(Want.X, Want.Y, PF_FloatRGBA, true);
		Target->UpdateResourceImmediate(true);
		Camera->TextureTarget = Target;
		Over->SetTextureParameterValue(TEXT("Shown"), Target);
		Brush.SetResourceObject(Over);
		Brush.ImageSize = View.Size;
	}
	// The map's own viewpoint (SAshMapWindow::OnScreen), in the measures of the world.
	const double Y = FMath::DegreesToRadians(View.Yaw), P = FMath::DegreesToRadians(View.Pitch);
	const FVector2D Eye = View.Centre + FVector2D(-FMath::Sin(Y), FMath::Cos(Y)) * (View.Distance * FMath::Cos(P));
	const FVector At(Min.X * kTownCell + Eye.X * kTownPoint, -(Max.Y + 1) * kTownCell + Eye.Y * kTownPoint, View.Distance * FMath::Sin(P) * kTownPoint);
	Camera->FOVAngle = float(FMath::RadiansToDegrees(2.0 * FMath::Atan(View.Size.X * 0.5 / (View.Size.Y * 1.2))));
	Camera->SetWorldTransform(FTransform(FRotator(-View.Pitch, View.Yaw - 90.0, 0.0), At));
	Camera->CaptureScene();
	++Pictures;
	Last = View;
	Taken = FPlatformTime::Seconds();
}
