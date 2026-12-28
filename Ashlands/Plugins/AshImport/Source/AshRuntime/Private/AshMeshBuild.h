// One shape (a NIF part or a .glb part, both in original units and axes) added to a mesh description.
#pragma once

#include "AshUnits.h"
#include "StaticMeshAttributes.h"

#include <array>
#include <vector>

class UMaterialInterface;

// A slot found by its name. The editor has a second name for the same thing.
inline FStaticMaterial AshMaterialSlot(UMaterialInterface* Mat, FName Name)
{
	FStaticMaterial S(Mat, Name);
#if WITH_EDITORONLY_DATA
	S.ImportedMaterialSlotName = Name;
#endif
	S.UVChannelData = FMeshUVChannelInfo(1.f);  // how large a picture lies on it: ours do not stream, but the engine asks
	return S;
}

// The material slots of one mesh, shared by its levels of detail.
struct FAshMeshSlots
{
	TArray<FStaticMaterial> Materials;

	FName Slot(UMaterialInterface* Mat)
	{
		for (const FStaticMaterial& M : Materials) if (M.MaterialInterface == Mat) return M.MaterialSlotName;
		const FName Name(*FString::Printf(TEXT("slot%d"), Materials.Num()));
		Materials.Add(AshMaterialSlot(Mat, Name));
		return Name;
	}
};

// A tangent at right angles to the normal, for materials without a normal map: its direction does not matter.
inline FVector3f AshAnyTangent(const FVector3f& N)
{
	return FVector3f::CrossProduct(N, FMath::Abs(N.X) < 0.9f ? FVector3f::XAxisVector : FVector3f::YAxisVector).GetSafeNormal();
}

// Tangents: given (glTF's xyzw), or worked out from the UVs if bSolve, or any.
template <class TPart, class TColours>
void AshAppendShape(FMeshDescription& Desc, const TPart& P, const std::vector<std::array<float, 2>>* UV, const TColours* Colours,
	const std::vector<std::array<float, 4>>* Given, FName Slot, bool bSolve)
{
	FStaticMeshAttributes Attr(Desc);
	auto Positions = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto Tangents = Attr.GetVertexInstanceTangents();
	auto Signs = Attr.GetVertexInstanceBinormalSigns();
	auto UVs = Attr.GetVertexInstanceUVs();
	auto Colors = Attr.GetVertexInstanceColors();
	auto SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
	FPolygonGroupID Group = INDEX_NONE;
	for (const FPolygonGroupID G : Desc.PolygonGroups().GetElementIDs()) if (SlotNames[G] == Slot) Group = G;
	if (Group == INDEX_NONE) { Group = Desc.CreatePolygonGroup(); SlotNames[Group] = Slot; }

	const size_t N = P.positions.size();
	const bool bNormals = P.normals.size() == N;
	const bool bColours = Colours && Colours->size() == N;
	const bool bUV = UV && UV->size() == N;
	const bool bGiven = Given && Given->size() == N;
	TArray<FVertexInstanceID> Inst;
	Inst.Reserve(int32(N));
	for (size_t I = 0; I < N; ++I)
	{
		const auto& V = P.positions[I];
		const FVertexID Vertex = Desc.CreateVertex();
		Positions[Vertex] = AshConvert::Position3f(V[0], V[1], V[2], AshConvert::DefaultUnitScale);
		const FVertexInstanceID Id = Desc.CreateVertexInstance(Vertex);
		Normals[Id] = bNormals ? AshConvert::Direction3f(P.normals[I][0], P.normals[I][1], P.normals[I][2]) : FVector3f::UpVector;
		if (bGiven)
		{
			const auto& T = (*Given)[I];
			Tangents[Id] = AshConvert::Direction3f(T[0], T[1], T[2]).GetSafeNormal();
			// glTF's third axis points up the picture and Unreal's down it; the mirrored y axis turns it round once more.
			Signs[Id] = T[3] < 0.f ? -1.f : 1.f;
		}
		else
		{
			Tangents[Id] = AshAnyTangent(Normals[Id]);
			Signs[Id] = 1.f;
		}
		FVector2f T = bUV ? FVector2f((*UV)[I][0], (*UV)[I][1]) : FVector2f::ZeroVector;
		if (!FMath::IsFinite(T.X) || !FMath::IsFinite(T.Y)) T = FVector2f::ZeroVector;  // spec/nif.md §9
		UVs.Set(Id, 0, T);
		Colors[Id] = bColours ? FVector4f((*Colours)[I][0], (*Colours)[I][1], (*Colours)[I][2], (*Colours)[I][3]) : FVector4f(1, 1, 1, 1);
		Inst.Add(Id);
	}
	TArray<FVector3f> U, D;  // the directions in which the texture's columns and rows run
	const bool bWork = bSolve && bUV && !bGiven;
	if (bWork) { U.SetNumZeroed(int32(N)); D.SetNumZeroed(int32(N)); }
	for (const auto& T : P.triangles)
	{
		if (T[0] == T[1] || T[1] == T[2] || T[0] == T[2] || T[0] >= N || T[1] >= N || T[2] >= N) continue;
		// The Y mirror turns the original counter-clockwise front faces clockwise: Unreal's front (spec/units.md).
		Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{Inst[T[0]], Inst[T[1]], Inst[T[2]]});
		if (!bWork) continue;
		const FVector3f A = Positions[Desc.GetVertexInstanceVertex(Inst[T[0]])];
		const FVector3f E1 = Positions[Desc.GetVertexInstanceVertex(Inst[T[1]])] - A, E2 = Positions[Desc.GetVertexInstanceVertex(Inst[T[2]])] - A;
		const FVector2f T0 = UVs.Get(Inst[T[0]], 0), T1 = UVs.Get(Inst[T[1]], 0) - T0, T2 = UVs.Get(Inst[T[2]], 0) - T0;
		const float Det = T1.X * T2.Y - T2.X * T1.Y;
		if (FMath::Abs(Det) < 1e-12f) continue;
		const FVector3f AlongU = (E1 * T2.Y - E2 * T1.Y) / Det, AlongV = (E2 * T1.X - E1 * T2.X) / Det;
		const float Area = FVector3f::CrossProduct(E1, E2).Size();
		for (const auto K : T) { U[K] += AlongU.GetSafeNormal() * Area; D[K] += AlongV.GetSafeNormal() * Area; }
	}
	if (!bWork) return;
	for (int32 I = 0; I < int32(N); ++I)
	{
		const FVector3f Nrm = Normals[Inst[I]].GetSafeNormal();
		const FVector3f T = (U[I] - Nrm * (U[I] | Nrm)).GetSafeNormal();
		if (T.IsNearlyZero()) continue;
		Tangents[Inst[I]] = T;
		Signs[Inst[I]] = (FVector3f::CrossProduct(Nrm, T) | D[I]) < 0.f ? -1.f : 1.f;
	}
}
