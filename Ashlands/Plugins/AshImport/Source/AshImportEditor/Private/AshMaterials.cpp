#include "AshMaterials.h"

#include "Engine/Texture2D.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSceneDepth.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionRound.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTextureSampleParameter2DArray.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"

namespace AshMaterials
{
namespace
{
// Output indices of common expressions.
constexpr int32 OutRGB = 0, OutR = 1, OutA = 4;

struct FBuilder
{
	UMaterial* M;
	int32 X = -1200, Y = 0;

	template <typename T>
	T* New()
	{
		T* E = Cast<T>(UMaterialEditingLibrary::CreateMaterialExpression(M, T::StaticClass(), X, Y));
		Y += 120;
		return E;
	}
	UMaterialExpression* Const(float V)
	{
		auto* E = New<UMaterialExpressionConstant>();
		E->R = V;
		return E;
	}
	UMaterialExpression* Const2(float A, float B)
	{
		auto* E = New<UMaterialExpressionConstant2Vector>();
		E->R = A;
		E->G = B;
		return E;
	}
	UMaterialExpression* Scalar(const TCHAR* Name, float Default)
	{
		auto* E = New<UMaterialExpressionScalarParameter>();
		E->ParameterName = Name;
		E->DefaultValue = Default;
		return E;
	}
	UMaterialExpression* Vector(const TCHAR* Name, FLinearColor Default)
	{
		auto* E = New<UMaterialExpressionVectorParameter>();
		E->ParameterName = Name;
		E->DefaultValue = Default;
		return E;
	}
	template <typename T>
	UMaterialExpression* Bin(UMaterialExpression* A, UMaterialExpression* B, int32 OutA_ = 0, int32 OutB_ = 0)
	{
		auto* E = New<T>();
		E->A.Connect(OutA_, A);
		E->B.Connect(OutB_, B);
		return E;
	}
	template <typename T>
	UMaterialExpression* Unary(UMaterialExpression* In, int32 Out = 0)
	{
		auto* E = New<T>();
		E->Input.Connect(Out, In);
		return E;
	}
	UMaterialExpression* Lerp(UMaterialExpression* A, UMaterialExpression* B, UMaterialExpression* Alpha, int32 OutA_ = 0, int32 OutB_ = 0, int32 OutAlpha = 0)
	{
		auto* E = New<UMaterialExpressionLinearInterpolate>();
		E->A.Connect(OutA_, A);
		E->B.Connect(OutB_, B);
		E->Alpha.Connect(OutAlpha, Alpha);
		return E;
	}
	UMaterialExpression* Mask(UMaterialExpression* In, bool R, bool G, bool B = false, bool A = false)
	{
		auto* E = New<UMaterialExpressionComponentMask>();
		E->Input.Connect(0, In);
		E->R = R; E->G = G; E->B = B; E->A = A;
		return E;
	}
};

void BuildMesh(FBuilder& B, EKind Kind)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	auto* VC = B.New<UMaterialExpressionVertexColor>();
	UMaterialExpression* VCAmount = B.Scalar(TEXT("VertexColorAmount"), 0.f);
	UMaterialExpression* Diffuse = B.Vector(TEXT("Diffuse"), FLinearColor::White);
	UMaterialExpression* Emissive = B.Vector(TEXT("Emissive"), FLinearColor::Black);
	UMaterialExpression* Alpha = B.Scalar(TEXT("Alpha"), 1.f);

	UMaterialExpression* Tint = B.Lerp(Diffuse, VC, VCAmount, OutRGB, OutRGB, 0);
	D->BaseColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Tex, Tint, OutRGB, 0));
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Tex, Emissive, OutRGB, OutRGB));
	D->Roughness.Connect(0, B.Const(0.85f));
	D->Specular.Connect(0, B.Const(0.25f));

	if (Kind != EKind::Opaque)
	{
		UMaterialExpression* VCAlpha = B.Lerp(B.Const(1.f), VC, VCAmount, 0, OutA, 0);
		UMaterialExpression* A = B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Alpha, OutA, 0), VCAlpha);
		if (Kind == EKind::Masked)
		{
			B.M->BlendMode = BLEND_Masked;
			B.M->OpacityMaskClipValue = 0.5f;
			// ClipValue moves the cut-off without overriding the material's own (dynamic instances built at runtime cannot
			// override base properties): A - ClipValue + 0.5 passes 0.5 exactly when A passes ClipValue.
			D->OpacityMask.Connect(0, B.Bin<UMaterialExpressionAdd>(B.Bin<UMaterialExpressionSubtract>(A, B.Scalar(TEXT("ClipValue"), 0.5f)), B.Const(0.5f)));
		}
		else
		{
			B.M->BlendMode = BLEND_Translucent;
			// Lit like a surface (directional light and shadows), not the default flat volumetric mode,
			// which renders sky-lit sails and banners as flat blue.
			B.M->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
			D->Opacity.Connect(0, A);
		}
		B.M->TwoSided = true;  // alpha-tested foliage and decals are thin, single-layer geometry
	}
}

void BuildTerrain(FBuilder& B, UTexture* DefaultArray, UTexture* DefaultIndex)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	auto* TC = B.New<UMaterialExpressionTextureCoordinate>();  // tile units 0..16
	UMaterialExpression* P = B.Bin<UMaterialExpressionSubtract>(TC, B.Const(0.5f));
	UMaterialExpression* Base = B.Unary<UMaterialExpressionFloor>(P);
	UMaterialExpression* F = B.Unary<UMaterialExpressionFrac>(P);
	// Sharpened weights: saturate((f - 0.5) / BlendWidth + 0.5).
	UMaterialExpression* Width = B.Scalar(TEXT("BlendWidth"), 0.35f);
	UMaterialExpression* W = B.Unary<UMaterialExpressionSaturate>(B.Bin<UMaterialExpressionAdd>(
		B.Bin<UMaterialExpressionDivide>(B.Bin<UMaterialExpressionSubtract>(F, B.Const(0.5f)), Width), B.Const(0.5f)));
	UMaterialExpression* WX = B.Mask(W, true, false);
	UMaterialExpression* WY = B.Mask(W, false, true);

	// One tap: slot from the index texture at tile (Base + Offset), then the array sample at that slot.
	auto Tap = [&](float OX, float OY) -> UMaterialExpression* {
		B.X += 300;
		B.Y = 0;
		// Index texel centre: (Base + Offset + 1 (border) + 0.5) / 18.
		UMaterialExpression* IdxUV = B.Bin<UMaterialExpressionDivide>(
			B.Bin<UMaterialExpressionAdd>(Base, B.Const2(OX + 1.5f, OY + 1.5f)), B.Const(18.f));
		auto* Idx = B.New<UMaterialExpressionTextureSampleParameter2D>();
		Idx->ParameterName = TEXT("LandIndex");
		Idx->Texture = DefaultIndex;
		Idx->SamplerType = SAMPLERTYPE_LinearColor;
		Idx->Coordinates.Connect(0, IdxUV);
		UMaterialExpression* Slot = B.Unary<UMaterialExpressionRound>(B.Bin<UMaterialExpressionMultiply>(Idx, B.Const(255.f), OutR, 0));
		auto* Arr = B.New<UMaterialExpressionTextureSampleParameter2DArray>();
		Arr->ParameterName = TEXT("LandTextures");
		Arr->Texture = DefaultArray;
		Arr->SamplerType = SAMPLERTYPE_Color;
		Arr->Coordinates.Connect(0, B.Bin<UMaterialExpressionAppendVector>(TC, Slot));
		return Arr;
	};
	UMaterialExpression* C00 = Tap(0, 0);
	UMaterialExpression* C10 = Tap(1, 0);
	UMaterialExpression* C01 = Tap(0, 1);
	UMaterialExpression* C11 = Tap(1, 1);
	B.X += 300;
	B.Y = 0;
	UMaterialExpression* Row0 = B.Lerp(C00, C10, WX, OutRGB, OutRGB, 0);
	UMaterialExpression* Row1 = B.Lerp(C01, C11, WX, OutRGB, OutRGB, 0);
	UMaterialExpression* Col = B.Lerp(Row0, Row1, WY);
	auto* VC = B.New<UMaterialExpressionVertexColor>();
	D->BaseColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Col, VC, 0, OutRGB));
	D->Roughness.Connect(0, B.Const(0.9f));
	D->Specular.Connect(0, B.Const(0.2f));
}
}  // namespace

// Water (docs/importer.md "Water", remaster presentation, I): translucent, lit per pixel, darker and more opaque with
// the depth of water under each pixel (scene depth minus pixel depth), so shallows show the bottom and deep sea, or
// sea with no land under it, reads as deep water. The original water texture adds a little detail.
void BuildWater(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Translucent;
	B.M->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
	B.M->TwoSided = true;  // seen from below when swimming
	// Fog per pixel: translucency fogs per vertex by default, and the sea is one quad whose corners are kilometres
	// away, so per-vertex fog turned the whole sea white.
	B.M->bComputeFogPerPixel = true;
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	UMaterialExpression* Depth = B.Bin<UMaterialExpressionSubtract>(B.New<UMaterialExpressionSceneDepth>(), B.New<UMaterialExpressionPixelDepth>());
	UMaterialExpression* ColourT = B.Unary<UMaterialExpressionSaturate>(B.Bin<UMaterialExpressionDivide>(Depth, B.Scalar(TEXT("DeepDepth"), 900.f)));
	UMaterialExpression* OpacityT = B.Unary<UMaterialExpressionSaturate>(B.Bin<UMaterialExpressionDivide>(Depth, B.Scalar(TEXT("OpaqueDepth"), 500.f)));
	UMaterialExpression* Water = B.Lerp(B.Vector(TEXT("Shallow"), FLinearColor(0.16f, 0.27f, 0.27f)), B.Vector(TEXT("Deep"), FLinearColor(0.025f, 0.06f, 0.085f)), ColourT, OutRGB, OutRGB, 0);
	UMaterialExpression* Detail = B.Lerp(B.Const(1.f), Tex, B.Scalar(TEXT("TextureAmount"), 0.4f), 0, OutRGB, 0);
	D->BaseColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Water, Detail));
	D->Roughness.Connect(0, B.Scalar(TEXT("Roughness"), 0.3f));
	D->Specular.Connect(0, B.Scalar(TEXT("Specular"), 0.2f));
	D->Opacity.Connect(0, B.Lerp(B.Scalar(TEXT("ShallowOpacity"), 0.35f), B.Scalar(TEXT("DeepOpacity"), 0.95f), OpacityT));
}

// Distant land (docs/importer.md "Distant land"): vertex colour (land texture average x VCLR), clipped away inside the
// box of loaded cells: OpacityMask = max(|x - cx| - hx, |y - cy| - hy), visible where >= 0. ClipCenter and ClipHalf
// (xy, cm) are set at run time by AAshWorldStreamer; the defaults clip nothing.
void BuildDistantLand(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Masked;
	B.M->OpacityMaskClipValue = 0.f;
	auto* VC = B.New<UMaterialExpressionVertexColor>();
	D->BaseColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(VC, B.Vector(TEXT("Tint"), FLinearColor(0.7f, 0.7f, 0.7f)), OutRGB, 0));
	D->Roughness.Connect(0, B.Const(0.95f));
	D->Specular.Connect(0, B.Const(0.1f));
	auto* WP = B.New<UMaterialExpressionWorldPosition>();
	UMaterialExpression* P = B.Mask(WP, true, true);
	UMaterialExpression* C = B.Mask(B.Vector(TEXT("ClipCenter"), FLinearColor::Black), true, true);
	UMaterialExpression* H = B.Mask(B.Vector(TEXT("ClipHalf"), FLinearColor::Black), true, true);
	UMaterialExpression* Dist = B.Bin<UMaterialExpressionSubtract>(B.Unary<UMaterialExpressionAbs>(B.Bin<UMaterialExpressionSubtract>(P, C)), H);
	D->OpacityMask.Connect(0, B.Bin<UMaterialExpressionMax>(B.Mask(Dist, true, false), B.Mask(Dist, false, true)));
}

// Rain streaks, ash and snow (docs/importer.md "Weather"): unlit, translucent, a colour and an opacity, used on
// instanced static meshes.
void BuildPrecipitation(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Translucent;
	B.M->SetShadingModel(MSM_Unlit);
	B.M->bUsedWithInstancedStaticMeshes = true;
	B.M->TwoSided = true;
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Vector(TEXT("Color"), FLinearColor(0.6f, 0.65f, 0.7f)), B.Scalar(TEXT("Brightness"), 1.f), OutRGB, 0));
	D->Opacity.Connect(0, B.Scalar(TEXT("Opacity"), 0.3f));
}

UMaterial* Build(UPackage* Package, FName Name, EKind Kind, UTexture* DefaultArray, UTexture* DefaultIndex)
{
	UMaterial* M = NewObject<UMaterial>(Package, Name, RF_Public | RF_Standalone);
	// Mesh masters also serve skinned actors (creatures, NPCs).
	if (Kind != EKind::Terrain) M->bUsedWithSkeletalMesh = true;
	FBuilder B{M};
	if (Kind == EKind::Terrain) BuildTerrain(B, DefaultArray, DefaultIndex);
	else if (Kind == EKind::Precipitation) BuildPrecipitation(B);
	else if (Kind == EKind::DistantLand) BuildDistantLand(B);
	else if (Kind == EKind::Water) BuildWater(B);
	else BuildMesh(B, Kind);
	UMaterialEditingLibrary::LayoutMaterialExpressions(M);
	UMaterialEditingLibrary::RecompileMaterial(M);
	return M;
}
}  // namespace AshMaterials
