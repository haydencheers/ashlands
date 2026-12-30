// Ash.CheckShapes: whether everything that rays can meet is sound (D102: the graphics card stops in the first large trace after a place has
// loaded). A point that is no number, an index past the last point, or a thing placed with no size at all can stop a card.
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "StaticMeshResources.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshShapes, Log, All);

namespace
{
bool Sound(const FVector3f& P) { return FMath::IsFinite(P.X) && FMath::IsFinite(P.Y) && FMath::IsFinite(P.Z) && P.GetAbsMax() < 1.e7f; }

// Empty: nothing wrong.
FString Wrong(const FTransform& T)
{
	if (T.ContainsNaN()) return TEXT("no number in its place");
	const FMatrix M = T.ToMatrixWithScale();
	const double Det = FMath::Abs(M.RotDeterminant());
	if (!(Det > 1.e-12)) return FString::Printf(TEXT("flat: scale %s"), *T.GetScale3D().ToString());
	if (T.GetLocation().GetAbsMax() > 1.e8) return FString::Printf(TEXT("far: %s"), *T.GetLocation().ToCompactString());
	return FString();
}
}  // namespace

static FAutoConsoleCommandWithWorld GAshCheckShapesCmd(TEXT("Ash.CheckShapes"), TEXT("Ash.CheckShapes: look for shapes and places that a card tracing rays could choke on (log)"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		int32 Meshes = 0, Triangles = 0, Bad = 0, Things = 0, Empty = 0, Slivers = 0;
		const auto Say = [&Bad](const FString& What) { if (++Bad <= 60) UE_LOG(LogAshShapes, Warning, TEXT("%s"), *What); };
		TSet<const UStaticMesh*> Seen;
		const auto Mesh = [&](const UStaticMesh* M, const FString& Of)
		{
			bool bHad = false;
			Seen.Add(M, &bHad);
			if (bHad || !M->GetRenderData()) return;
			++Meshes;
			int32 Level = 0;
			for (const FStaticMeshLODResources& L : M->GetRenderData()->LODResources)
			{
				const FPositionVertexBuffer& V = L.VertexBuffers.PositionVertexBuffer;
				const FIndexArrayView Ix = L.IndexBuffer.GetArrayView();
				const bool bCpu = V.GetVertexData() != nullptr;
				if (V.GetNumVertices() == 0 || L.IndexBuffer.GetNumIndices() == 0) { ++Empty; Say(FString::Printf(TEXT("%s of %s, level %d: %d points, %d indices"), *M->GetName(), *Of, Level, V.GetNumVertices(), L.IndexBuffer.GetNumIndices())); continue; }
				for (const FStaticMeshSection& S : L.Sections)
				{
					if (S.FirstIndex + S.NumTriangles * 3 > uint32(L.IndexBuffer.GetNumIndices()) || S.MaxVertexIndex >= V.GetNumVertices()) Say(FString::Printf(TEXT("%s of %s, level %d: a section past the end"), *M->GetName(), *Of, Level));
					if (S.NumTriangles == 0) Say(FString::Printf(TEXT("%s of %s, level %d: a section of no triangles"), *M->GetName(), *Of, Level));
				}
				if (bCpu)
				{
					for (uint32 I = 0; I < V.GetNumVertices(); ++I)
						if (!Sound(V.VertexPosition(I))) { Say(FString::Printf(TEXT("%s of %s, level %d: point %d is %s"), *M->GetName(), *Of, Level, I, *V.VertexPosition(I).ToString())); break; }
					for (int32 I = 0; I < Ix.Num(); ++I)
						if (Ix[I] >= V.GetNumVertices()) { Say(FString::Printf(TEXT("%s of %s, level %d: index %u of %u"), *M->GetName(), *Of, Level, Ix[I], V.GetNumVertices())); break; }
					for (int32 I = 0; I + 2 < Ix.Num(); I += 3)
						if (((V.VertexPosition(Ix[I + 1]) - V.VertexPosition(Ix[I])) ^ (V.VertexPosition(Ix[I + 2]) - V.VertexPosition(Ix[I]))).SizeSquared() < 1.e-10f) ++Slivers;
				}
				Triangles += L.IndexBuffer.GetNumIndices() / 3;
				++Level;
			}
		};
		for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
		{
			if (It->GetWorld() != W || !It->IsRegistered()) continue;
			const FString Of = It->GetOwner() ? It->GetOwner()->GetActorNameOrLabel() + TEXT(".") + It->GetName() : It->GetName();
			++Things;
			if (const FString Why = Wrong(It->GetComponentTransform()); !Why.IsEmpty()) Say(FString::Printf(TEXT("%s (%s, shown %d, rays %d): %s"), *Of, *It->GetClass()->GetName(), It->IsVisible(), It->bVisibleInRayTracing, *Why));
			if (It->Bounds.ContainsNaN() || It->Bounds.SphereRadius > 1.e7) Say(FString::Printf(TEXT("%s: bounds %s"), *Of, *It->Bounds.ToString()));
			if (const UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(*It))
				for (int32 I = 0; I < Many->GetInstanceCount(); ++I)
				{
					FTransform T;
					++Things;
					if (Many->GetInstanceTransform(I, T, true))
						if (const FString Why = Wrong(T); !Why.IsEmpty()) { Say(FString::Printf(TEXT("%s, copy %d of %d: %s"), *Of, I, Many->GetInstanceCount(), *Why)); break; }
				}
			if (const UStaticMeshComponent* S = Cast<UStaticMeshComponent>(*It); S && S->GetStaticMesh()) Mesh(S->GetStaticMesh(), Of);
			if (const USkinnedMeshComponent* S = Cast<USkinnedMeshComponent>(*It); S && S->GetSkinnedAsset())
			{
				for (const FTransform& B : S->GetComponentSpaceTransforms())
					if (B.ContainsNaN()) { Say(FString::Printf(TEXT("%s: a bone that is no number"), *Of)); break; }
				if (const FSkeletalMeshRenderData* D = S->GetSkinnedAsset()->GetResourceForRendering())
					for (const FSkeletalMeshLODRenderData& L : D->LODRenderData)
					{
						const FPositionVertexBuffer& V = L.StaticVertexBuffers.PositionVertexBuffer;
						if (V.GetVertexData()) for (uint32 I = 0; I < V.GetNumVertices(); ++I) if (!Sound(V.VertexPosition(I))) { Say(FString::Printf(TEXT("%s: point %d is %s"), *Of, I, *V.VertexPosition(I).ToString())); break; }
					}
			}
		}
		UE_LOG(LogAshShapes, Display, TEXT("Shapes: %d things, %d meshes, %d triangles (%d of no area); %d wrong, %d of them empty"), Things, Meshes, Triangles, Slivers, Bad, Empty);
	}));
