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
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionRound.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionSingleLayerWaterMaterialOutput.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionEyeAdaptationInverse.h"
#include "Materials/MaterialExpressionPerInstanceCustomData.h"
#include "Materials/MaterialExpressionTransformPosition.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSceneDepth.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTextureSampleParameter2DArray.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionSkyAtmosphereLightIlluminance.h"
#include "Materials/MaterialExpressionSkyAtmosphereViewLuminance.h"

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
	// Matte: the originals have no shine anywhere, and under low light even a little shows on stone, cloth and wood (D56).
	D->Roughness.Connect(0, B.Const(1.f));
	D->Specular.Connect(0, B.Scalar(TEXT("Shine"), 0.f));

	if (Kind != EKind::Opaque)
	{
		UMaterialExpression* VCAlpha = B.Lerp(B.Const(1.f), VC, VCAmount, 0, OutA, 0);
		UMaterialExpression* A = B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Alpha, OutA, 0), VCAlpha);
		if (Kind == EKind::Masked || Kind == EKind::Foliage)
		{
			if (Kind == EKind::Foliage)
			{
				// Leaves: light on one side shows through on the other.
				B.M->SetShadingModel(MSM_TwoSidedFoliage);
				D->SubsurfaceColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Tex, B.Scalar(TEXT("Through"), 0.5f), OutRGB, 0));
			}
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
			// The engine lets a clear surface shine all the same: without this the empty parts of a picture show as pale squares.
			D->Specular.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Scalar(TEXT("Shine"), 0.f), A));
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
	D->Roughness.Connect(0, B.Const(1.f));
	D->Specular.Connect(0, B.Const(0.f));
}
}  // namespace

// A linear texture of an art pack.
UMaterialExpressionTextureSampleParameter2D* LinearSample(FBuilder& B, const TCHAR* Name, UTexture* Default)
{
	auto* T = B.New<UMaterialExpressionTextureSampleParameter2D>();
	T->ParameterName = Name;
	T->Texture = Default;
	T->SamplerType = SAMPLERTYPE_LinearColor;
	return T;
}

UMaterialExpressionCustom* Hlsl(FBuilder& B, const TCHAR* Code, ECustomMaterialOutputType Type, std::initializer_list<TPair<const TCHAR*, UMaterialExpression*>> In)
{
	auto* C = B.New<UMaterialExpressionCustom>();
	C->Code = Code;
	C->OutputType = Type;
	C->Inputs.Reset();
	for (const auto& [Name, E] : In)
	{
		FCustomInput& I = C->Inputs.AddDefaulted_GetRef();
		I.InputName = Name;
		I.Input.Connect(0, E);
	}
	return C;
}

// Wet and polished things shine, dry ones hardly do: a rough surface with a full share of sky light looks grey in deep
// shade (measured by the art project, 28 Dec). None from 0.6 on is a judgement (I).
UMaterialExpression* PackShine(FBuilder& B, UMaterialExpression* Orm)
{
	return Hlsl(B, TEXT("return lerp(0.4, 0.0, smoothstep(0.25, 0.6, Orm.g));"), CMOT_Float1, {{TEXT("Orm"), Orm}});
}

// Art pack surfaces (docs/packs-and-mods.md "Files"): the mesh masters with a normal map (glTF: green up) and an
// occlusion, roughness, metallic map. Everything an original material sets still applies.
void BuildPackSurface(FBuilder& B, EKind Kind, UTexture* Linear)
{
	BuildMesh(B, Kind == EKind::PackFoliage ? EKind::Foliage : Kind == EKind::PackMasked ? EKind::Masked : Kind == EKind::PackTranslucent ? EKind::Translucent : EKind::Opaque);
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.X += 600;
	B.Y = 0;
	auto* N = LinearSample(B, TEXT("NormalMap"), Linear);
	auto* Orm = LinearSample(B, TEXT("OrmMap"), Linear);
	D->Normal.Connect(0, Hlsl(B, TEXT("float2 N = float2(T.x * 2 - 1, 1 - T.y * 2) * Strength;\nreturn float3(N, sqrt(saturate(1 - dot(N, N))));"),
		CMOT_Float3, {{TEXT("T"), N}, {TEXT("Strength"), B.Scalar(TEXT("NormalStrength"), 1.f)}}));
	D->AmbientOcclusion.Connect(OutR, Orm);
	D->Roughness.Connect(2, Orm);
	D->Metallic.Connect(3, Orm);
	D->Specular.Connect(0, PackShine(B, Orm));
}

// The ground with art packs. As BuildTerrain, but each tile takes the pack's texture where it has one: LandIndex holds
// the original slot in red, the pack's slot + 1 in green (0: none) and in blue how many times its size is halved in
// the array (smaller textures are repeated to fill a slice). Where two textures meet, the parts that stand out of the
// ground (unoccluded) win, so stones and mud end raggedly rather than fading into each other.
void BuildPackTerrain(FBuilder& B, UTexture* DefaultArray, UTexture* LinearArray, UTexture* DefaultIndex)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	auto Object = [&](const TCHAR* Name, UTexture* T, EMaterialSamplerType Type) {
		auto* E = B.New<UMaterialExpressionTextureObjectParameter>();
		E->ParameterName = Name;
		E->Texture = T;
		E->SamplerType = Type;
		return E;
	};
	auto* TC = B.New<UMaterialExpressionTextureCoordinate>();  // tile units 0..16
	UMaterialExpressionCustom* C = Hlsl(B, TEXT(R"(
float2 P = TC - 0.5, Tile = floor(P), F = frac(P);
float2 W = saturate((F - 0.5) / BlendWidth + 0.5);
float2 DX = ddx(TC), DY = ddy(TC);
float3 Base = 0, Orm = 0;
float2 Bump = 0;
float Sum = 0;
for (int i = 0; i < 4; ++i)
{
	float2 O = float2(i & 1, i >> 1);
	float2 A = lerp(1 - W, W, O);
	float Share = A.x * A.y;
	BRANCH
	if (Share > 0.001)
	{
		float4 Idx = round(LandIndex.Load(int3(Tile + O + 1, 0)) * 255);
		float3 C, R = float3(1, 0.9, 0);
		float2 N = 0;
		BRANCH
		if (Idx.g > 0)
		{
			float K = exp2(-Idx.b);
			float3 UV = float3(TC * K, Idx.g - 1);
			C = PackBase.SampleGrad(PackBaseSampler, UV, DX * K, DY * K).rgb;
			N = PackNormal.SampleGrad(PackNormalSampler, UV, DX * K, DY * K).rg * 2 - 1;
			R = PackOrm.SampleGrad(PackOrmSampler, UV, DX * K, DY * K).rgb;
		}
		else
			C = LandTextures.SampleGrad(LandTexturesSampler, float3(TC, Idx.r), DX, DY).rgb;
		Share *= pow(0.05 + R.r * dot(C, float3(0.6, 1, 0.4)), 2);
		Base += C * Share;
		Orm += R * Share;
		Bump += N * Share;
		Sum += Share;
	}
}
Sum = max(Sum, 1e-6);
Orm /= Sum;
Bump /= Sum;
Bump.y = -Bump.y;
OutNormal = float3(Bump, sqrt(saturate(1 - dot(Bump, Bump))));
OutOrm = Orm;
return Base / Sum;)"), CMOT_Float3, {{TEXT("TC"), TC}, {TEXT("BlendWidth"), B.Scalar(TEXT("BlendWidth"), 0.35f)},
		{TEXT("LandIndex"), Object(TEXT("LandIndex"), DefaultIndex, SAMPLERTYPE_LinearColor)}, {TEXT("LandTextures"), Object(TEXT("LandTextures"), DefaultArray, SAMPLERTYPE_Color)},
		{TEXT("PackBase"), Object(TEXT("PackBase"), DefaultArray, SAMPLERTYPE_Color)}, {TEXT("PackNormal"), Object(TEXT("PackNormal"), LinearArray, SAMPLERTYPE_LinearColor)},
		{TEXT("PackOrm"), Object(TEXT("PackOrm"), LinearArray, SAMPLERTYPE_LinearColor)}});
	for (const TCHAR* Name : {TEXT("OutNormal"), TEXT("OutOrm")})
	{
		FCustomOutput& O = C->AdditionalOutputs.AddDefaulted_GetRef();
		O.OutputName = Name;
		O.OutputType = CMOT_Float3;
	}
	C->RebuildOutputs();
	auto Part = [&](int32 Output, bool R, bool G, bool Bl) {
		auto* M = B.New<UMaterialExpressionComponentMask>();
		M->Input.Connect(Output, C);
		M->R = R; M->G = G; M->B = Bl; M->A = false;
		return M;
	};
	auto* VC = B.New<UMaterialExpressionVertexColor>();
	D->BaseColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(C, VC, 0, OutRGB));
	D->Normal.Connect(1, C);
	D->AmbientOcclusion.Connect(0, Part(2, true, false, false));
	D->Roughness.Connect(0, Part(2, false, true, false));
	D->Metallic.Connect(0, Part(2, false, false, true));
	D->Specular.Connect(0, PackShine(B, Part(2, true, true, true)));
}

// Water (docs/importer.md "Water", remaster presentation, I): the engine's single-layer water. The surface only
// reflects; light passes through it to the bed, so shadows fall on the bed and not on the surface, and the water gets
// darker with depth by absorption and scattering (per cm). The original water texture tints the reflection a little.
void BuildWater(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Opaque;
	B.M->SetShadingModel(MSM_SingleLayerWater);
	B.M->TwoSided = true;  // seen from below when swimming
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	UMaterialExpression* Detail = B.Bin<UMaterialExpressionMultiply>(Tex, B.Scalar(TEXT("TextureAmount"), 0.02f), OutRGB, 0);
	D->BaseColor.Connect(0, Detail);
	D->Roughness.Connect(0, B.Scalar(TEXT("Roughness"), 0.08f));
	D->Specular.Connect(0, B.Scalar(TEXT("Specular"), 0.25f));
	D->Opacity.Connect(0, B.Scalar(TEXT("SurfaceCoverage"), 0.f));
	// The surface leans: a slow swell, rings about who moves in it (AshRipples.h: place, radius, height), and drops of rain.
	B.M->bTangentSpaceNormal = false;
	FString Rings = TEXT("float4 Ring[12] = {");
	for (int32 I = 0; I < 12; ++I) Rings += FString::Printf(TEXT("%sR%d"), I ? TEXT(", ") : TEXT(""), I);
	Rings += TEXT("};\n"
		"float2 P = Here.xy;\n"
		"float2 Lean = 0;\n"
		"float Near = 1 / (1 + Far / 2500);\n"
		"for (int W = 0; W < 7; ++W)\n"
		"{\n"
		"	float A = W * 2.39996 + 0.6;\n"
		"	float2 Way = float2(cos(A), sin(A));\n"
		"	float Long = 38 * pow(1.62, W);\n"
		"	float K = 6.2831853 / Long;\n"
		"	Lean += Way * cos(dot(P, Way) * K + 1.3 * sin(dot(P, Way.yx) * K * 0.37 + W) - Time * sqrt(981 * K) * 0.55) * (W < 3 ? Near : 1);\n"
		"}\n"
		"Lean *= 0.014 * Swell;\n"
		"BRANCH if (Far < 5000)\n"
		"{\n"
		"	for (int I = 0; I < 12; ++I)\n"
		"	{\n"
		"		if (Ring[I].w <= 0) continue;\n"
		"		float2 D = P - Ring[I].xy;\n"
		"		float L = max(length(D), 0.01);\n"
		"		float Wide = 11 + Ring[I].z * 0.13;\n"
		"		float Off = (L - Ring[I].z) / Wide;\n"
		"		Lean += D / L * sin(Off * 5.2) * exp(-Off * Off * 0.7) * Ring[I].w * 0.42 * saturate((5000 - Far) / 2000);\n"
		"	}\n"
		"	BRANCH if (Rain > 0 && Far < 2500)\n"
		"		for (int J = 0; J < 3; ++J)\n"
		"		{\n"
		"			float2 Q = P / 26 + J * 17.3;\n"
		"			float2 Cell = floor(Q);\n"
		"			float3 H = frac(sin(float3(dot(Cell, float2(127.1, 311.7)), dot(Cell, float2(269.5, 183.3)), dot(Cell, float2(419.2, 371.9))) % 6.2831853) * 43758.5453);\n"
		"			float Turn = Time * 1.4 + H.z;\n"
		"			float Age = frac(Turn);\n"
		"			if (frac(H.z * 7.7 + floor(Turn) * 0.618) > Rain) continue;\n"
		"			float2 D = (frac(Q) - 0.3 - 0.4 * H.xy) * 26;\n"
		"			float L = max(length(D), 0.01);\n"
		"			float Off = (L - Age * 8) / 1.4;\n"
		"			Lean += D / L * sin(Off * 3) * exp(-Off * Off) * (1 - Age) * 0.28 * saturate((2500 - Far) / 1500);\n"
		"		}\n"
		"}\n"
		"return normalize(float3(-Lean, 1));");
	auto* Surface = Hlsl(B, *Rings, CMOT_Float3, {{TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("Far"), B.New<UMaterialExpressionPixelDepth>()},
		{TEXT("Swell"), B.Scalar(TEXT("Swell"), 1.f)}, {TEXT("Rain"), B.Scalar(TEXT("Rain"), 0.f)}});
	for (int32 I = 0; I < 12; ++I)
	{
		FCustomInput& In = Surface->Inputs.AddDefaulted_GetRef();
		In.InputName = *FString::Printf(TEXT("R%d"), I);
		In.Input.Connect(5, B.Vector(*FString::Printf(TEXT("Ring%d"), I), FLinearColor(0, 0, 0, 0)));  // 5: all four numbers
	}
	D->Normal.Connect(0, Surface);
	auto* Out = B.New<UMaterialExpressionSingleLayerWaterMaterialOutput>();
	Out->ScatteringCoefficients.Connect(0, B.Vector(TEXT("Scattering"), FLinearColor(0.00006f, 0.00016f, 0.00019f)));
	Out->AbsorptionCoefficients.Connect(0, B.Vector(TEXT("Absorption"), FLinearColor(0.0045f, 0.0020f, 0.0016f)));
	Out->PhaseG.Connect(0, B.Scalar(TEXT("PhaseG"), 0.2f));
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
	D->Roughness.Connect(0, B.Const(1.f));
	D->Specular.Connect(0, B.Const(0.f));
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

// Fire, sparks, smoke (ash/nif/Particles.h). The mesh holds a square for each particle; where it is, how large and what
// colour follow from the time alone. Texture coordinates: 0 the corner, 1 speed and phase, 2 life. The normal: which way it goes.
void BuildParticles(FBuilder& B, bool bAdds)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = bAdds ? BLEND_Additive : BLEND_Translucent;
	B.M->SetShadingModel(bAdds ? MSM_Unlit : MSM_DefaultLit);
	B.M->TranslucencyLightingMode = TLM_VolumetricNonDirectional;  // smoke is as bright as the air it hangs in
	B.M->TwoSided = true;
	auto Coord = [&B](int32 I) { auto* T = B.New<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; };
	auto* Corner = Coord(0);
	auto* Going = Coord(1);
	auto* Life = Coord(2);
	auto* Time = B.New<UMaterialExpressionTime>();
	D->WorldPositionOffset.Connect(0, Hlsl(B, TEXT(
		"float T = frac(Time / Life.x + Going.y) * Life.x;\n"
		"float2 C = Corner * 2 - 1;\n"
		"float Spin = Turning * (Going.y * 6.2831853 + T * (frac(Going.y * 7.13) - 0.5) * 2);\n"
		"float2 R = float2(C.x * cos(Spin) - C.y * sin(Spin), C.x * sin(Spin) + C.y * cos(Spin));\n"
		"float Grown = (Grow > 0 ? saturate(T / Grow) : 1) * (Fade > 0 ? saturate((Life.x - T) / Fade) : 1);\n"
		"float Scale = length(TransformLocalVectorToWorld(Parameters, float3(0, 0, 1)));\n"
		"float3 Built = TransformLocalVectorToWorld(Parameters, float3(C.x, 0, -C.y) * Size);\n"
		"float3 Moved = Way * Going.x * T * Scale + TransformLocalVectorToWorld(Parameters, Pull.xyz * (0.5 * T * T));\n"
		"float P = Going.y * 61.7;\n"
		"Moved += Stir * Scale * (T / Life.x) * float3(sin(P + T * 5.1) + 0.6 * sin(P * 1.7 + T * 11.3), cos(P * 1.3 + T * 4.3) + 0.6 * cos(P * 2.1 + T * 12.7), 0.4 * sin(P * 2.9 + T * 7.9));\n"
		"return Moved - Built + (ResolvedView.ViewRight * R.x - ResolvedView.ViewUp * R.y) * Size * Smaller * Grown * Scale;"),
		CMOT_Float3, {{TEXT("Corner"), Corner}, {TEXT("Going"), Going}, {TEXT("Life"), Life}, {TEXT("Time"), Time}, {TEXT("Way"), B.New<UMaterialExpressionVertexNormalWS>()},
			{TEXT("Size"), B.Scalar(TEXT("Size"), 10.f)}, {TEXT("Grow"), B.Scalar(TEXT("Grow"), 0.f)}, {TEXT("Fade"), B.Scalar(TEXT("Fade"), 0.f)},
			{TEXT("Pull"), B.Vector(TEXT("Pull"), FLinearColor(0, 0, 0, 0))}, {TEXT("Stir"), B.Scalar(TEXT("Stir"), 0.f)},
			{TEXT("Turning"), B.Scalar(TEXT("Turning"), 0.f)}, {TEXT("Smaller"), B.Scalar(TEXT("Smaller"), 1.f)}}));
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	auto Colour = [&](bool bAlpha) {
		auto* C = Hlsl(B, bAlpha ? TEXT("float A = frac(Time / Life.x + Going.y) * 3;\nreturn A < 1 ? lerp(C.x, C.y, A) : A < 2 ? lerp(C.y, C.z, A - 1) : lerp(C.z, C.w, A - 2);")
			: TEXT("float A = frac(Time / Life.x + Going.y) * 3;\nreturn A < 1 ? lerp(C0.rgb, C1.rgb, A) : A < 2 ? lerp(C1.rgb, C2.rgb, A - 1) : lerp(C2.rgb, C3.rgb, A - 2);"),
			bAlpha ? CMOT_Float1 : CMOT_Float3, {{TEXT("Time"), Time}, {TEXT("Life"), Life}, {TEXT("Going"), Going}});
		const auto Give = [&](const TCHAR* Name, UMaterialExpression* From, int32 Output) { FCustomInput& I = C->Inputs.AddDefaulted_GetRef(); I.InputName = Name; I.Input.Connect(Output, From); };
		if (bAlpha)
		{
			auto* All = B.New<UMaterialExpressionAppendVector>();
			auto* V = B.Vector(TEXT("Alphas"), FLinearColor(1, 1, 1, 1));
			All->A.Connect(OutRGB, V);
			All->B.Connect(OutA, V);
			Give(TEXT("C"), All, 0);
		}
		else for (const TCHAR* Name : {TEXT("C0"), TEXT("C1"), TEXT("C2"), TEXT("C3")}) Give(Name, B.Vector(Name, FLinearColor::White), OutRGB);
		return C;
	};
	// Soft where it meets a wall or the ground, instead of a straight cut.
	UMaterialExpression* Soft = Hlsl(B, TEXT("return Softness > 0 ? saturate((Behind - Here) / Softness) : 1;"), CMOT_Float1,
		{{TEXT("Behind"), B.New<UMaterialExpressionSceneDepth>()}, {TEXT("Here"), B.New<UMaterialExpressionPixelDepth>()}, {TEXT("Softness"), B.Scalar(TEXT("Softness"), 0.f)}});
	UMaterialExpression* A = B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Colour(true), OutA, 0), Soft);
	UMaterialExpression* Shown = B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Colour(false), OutRGB, 0), B.Scalar(TEXT("Bright"), 1.f));
	if (bAdds) D->EmissiveColor.Connect(0, Shown);
	else
	{
		D->BaseColor.Connect(0, Shown);
		D->Roughness.Connect(0, B.Const(1.f));
		D->Specular.Connect(0, B.Const(0.f));
	}
	D->Opacity.Connect(0, A);
}

// Fire with depth: a column of burning gas looked through step by step, drawn on the far side of a box around it
// (AshAssets.cpp AppendBlaze). It stands upright however the lamp hangs. Texture coordinates: 0 and 1.x the place in the
// box in cm from the flame's foot, 1.y its radius, 2.x its height.
void BuildBlaze(FBuilder& B, UTexture* Noise)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_AlphaComposite;  // a flame hides a little of what is behind it: that is what tells near from far
	B.M->bDisableDepthTest = true;  // the far side may lie in the wall behind; the code below stops at what is solid
	B.M->SetShadingModel(MSM_Unlit);
	B.M->TwoSided = true;
	auto Coord = [&B](int32 I) { auto* T = B.New<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; };
	auto* Place = Coord(0);
	auto* More = Coord(1);
	auto* Tall = Coord(2);
	auto Across = [&B](UMaterialExpression* E) { auto* V = B.New<UMaterialExpressionVertexInterpolator>(); V->Input.Connect(0, E); return V; };
	const TCHAR* Sized = TEXT("length(TransformLocalVectorToWorld(Parameters, float3(0, 0, 1)))");
	D->WorldPositionOffset.Connect(0, Hlsl(B, *(FString(TEXT("float3 Off = float3(Place, More.x);\nreturn Off * ")) + Sized + TEXT(" - TransformLocalVectorToWorld(Parameters, Off);")), CMOT_Float3,
		{{TEXT("Place"), Place}, {TEXT("More"), More}}));
	UMaterialExpression* Off = Across(Hlsl(B, *(FString(TEXT("return float3(Place, More.x) * ")) + Sized + TEXT(";")), CMOT_Float3, {{TEXT("Place"), Place}, {TEXT("More"), More}}));
	UMaterialExpression* Size = Across(Hlsl(B, *(FString(TEXT("return float2(More.y, Tall.x) * ")) + Sized + TEXT(";")), CMOT_Float2, {{TEXT("More"), More}, {TEXT("Tall"), Tall}}));
	auto* Air = B.New<UMaterialExpressionTextureObject>();
	Air->Texture = Noise;
	Air->SamplerType = SAMPLERTYPE_LinearColor;
	UMaterialExpression* Fire = Hlsl(B, TEXT(
		"if (Parameters.TwoSidedSign > 0) return 0;\n"
		"float R = max(Size.x, 0.1), H = max(Size.y, 0.1);\n"
		"float3 V = Parameters.CameraVector;\n"                    // from the far side towards the eye
		"float Far = Here / max(0.05, dot(-V, ResolvedView.ViewForward));\n"
		"float Hidden = max(0, (Here - Behind) / max(0.05, dot(-V, ResolvedView.ViewForward)));\n"
		"float A = dot(V.xy, V.xy), Bq = dot(Off.xy, V.xy), Cq = dot(Off.xy, Off.xy) - R * R * 1.44;\n"
		"float Q = Bq * Bq - A * Cq;\n"
		"if (Q <= 0 && A > 1e-4) return 0;\n"
		"float Root = sqrt(max(0, Q));\n"
		"float T0 = A > 1e-4 ? (-Bq - Root) / A : 0, T1 = A > 1e-4 ? (-Bq + Root) / A : 1e5;\n"
		"float Zi = abs(V.z) < 1e-4 ? 1e4 : 1 / V.z;\n"
		"float Za = -Off.z * Zi, Zb = (H * 1.1 - Off.z) * Zi;\n"
		"T0 = max(max(T0, min(Za, Zb)), Hidden); T1 = min(min(T1, max(Za, Zb)), Far - 2);\n"
		"if (T1 <= T0) return 0;\n"
		"const int N = 28;\n"
		"float Step = (T1 - T0) / N;\n"
		"float T = T0 + Step * InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8);\n"
		"float3 Foot = Seat - Off;\n"
		"float3 Own = frac(Foot * float3(0.0031, 0.0047, 0.0039));\n"
		"float Rush = Time * Speed / R;\n"
		"int Count = R > 8 ? 6 : R > 4 ? 3 : 1;\n"
		"float3 Tongue[6]; float2 Bend[6];\n"
		"for (int K = 0; K < Count; ++K)\n"
		"{\n"
		"	float Turn = K * 2.4 + Own.x * 6.28, Beat = Time * (1.7 + 0.37 * K) + K * 5.1 + Own.y * 40;\n"
		"	float Out = K == 0 ? 0.1 : 0.42 + 0.2 * frac(K * 0.618);\n"
		"	float Tall = K == 0 ? 0.94 : 0.42 + 0.3 * frac(K * 0.382) + 0.13 * sin(Beat) + 0.09 * sin(Beat * 2.3 + 1);\n"
		"	Tongue[K] = float3(cos(Turn) * Out * R * (Count > 1), sin(Turn) * Out * R * (Count > 1), max(0.2, Tall) * H);\n"
		"	Bend[K] = R * 0.42 * float2(sin(Beat * 0.83) + 0.5 * sin(Beat * 1.9), cos(Beat * 0.71) + 0.5 * cos(Beat * 2.2));\n"
		"}\n"
		"float3 Sum = 0; float Through = 1;\n"
		"for (int I = 0; I < N; ++I, T += Step)\n"
		"{\n"
		"	float3 P = Off + V * T;\n"
		"	float Up = saturate(P.z / H);\n"
		"	float3 At = float3(P.xy, P.z * 0.5) / (R * 3.0) + Own;\n"
		"	float3 Big = Texture3DSampleLevel(Air, AirSampler, At - float3(0, 0, Rush * 0.16), 0).rgb - 0.5;\n"
		"	float Fine = Texture3DSampleLevel(Air, AirSampler, At * 2.1 + Big * 0.4 - float3(0, 0, Rush * 0.40), 0).b - 0.5;\n"
		"	float2 X = P.xy + Big.rg * R * 0.9 * Up;\n"
		"	float In = -1, High = 1;\n"
		"	for (int J = 0; J < Count; ++J)\n"
		"	{\n"
		"		float U = P.z / Tongue[J].z;\n"
		"		if (U > 1) continue;\n"
		"		float2 Mid = Tongue[J].xy * (1 - 0.55 * U) + Bend[J] * U * U;\n"
		"		float Wide = R * (Count > 1 ? 0.44 : 0.8) * smoothstep(-0.12, 0.22, U) * pow(saturate(1 - U), 0.75);\n"
		"		float Here2 = 1 - length(X - Mid) / max(Wide, 0.01);\n"
		"		if (Here2 > In) { In = Here2; High = U; }\n"
		"	}\n"
		"	In += Big.b * (0.5 + 0.9 * High) + Fine * (0.7 + 1.3 * High);\n"
		"	float Body = smoothstep(0.0, 0.22, In);\n"
		"	if (Body <= 0) continue;\n"
		"	// Gas burns where it meets the air: a bright skin, darker and clearer within.\n"
		"	float Skin = Body * (1 - 0.8 * smoothstep(0.25, 0.7, In));\n"
		"	float Heat = saturate(1.05 - High * 0.95 + Fine * 0.7) * smoothstep(0.0, 0.3, In);\n"
		"	float3 C = lerp(float3(0.28, 0.016, 0.001), float3(1.0, 0.17, 0.012), smoothstep(0.05, 0.5, Heat));\n"
		"	C = lerp(C, float3(1.7, 0.72, 0.16), smoothstep(0.5, 1.0, Heat));\n"
		"	float Stop = exp(-(Skin * 3.2 + Body * 0.5) * Step / (R * 0.44));\n"
		"	Sum = Sum * Stop + C * (1 - Stop);\n"
		"	Through *= Stop;\n"
		"}\n"
		"return float4(Sum * Bright, 1 - Through);"), CMOT_Float4,
		{{TEXT("Off"), Off}, {TEXT("Size"), Size}, {TEXT("Seat"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Air"), Air}, {TEXT("Time"), B.New<UMaterialExpressionTime>()},
			{TEXT("Behind"), B.New<UMaterialExpressionSceneDepth>()}, {TEXT("Here"), B.New<UMaterialExpressionPixelDepth>()}, {TEXT("Speed"), B.Scalar(TEXT("Speed"), 30.f)}, {TEXT("Bright"), B.Scalar(TEXT("Bright"), 2.3f)}});
	auto Of = [&B, Fire](bool bColour) { auto* M = B.New<UMaterialExpressionComponentMask>(); M->Input.Connect(0, Fire); M->R = M->G = M->B = bColour; M->A = !bColour; return M; };
	// Mostly the same on the screen by day and by night, or the night's open eye turns it white.
	auto* Eye = B.New<UMaterialExpressionEyeAdaptationInverse>();
	Eye->LightValueInput.Connect(0, Of(true));
	Eye->AlphaInput.Connect(0, B.Const(0.85f));
	D->EmissiveColor.Connect(0, Eye);
	D->Opacity.Connect(0, Of(false));
}

// Grass and small clutter, thousands of instances (AshScatter.cpp): blades are real shapes, seen from both sides and lit through.
void BuildGrass(FBuilder& B, UTexture* Linear, bool bCut)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->SetShadingModel(MSM_TwoSidedFoliage);
	B.M->TwoSided = true;
	auto Across = [&B](UMaterialExpression* E) { auto* V = B.New<UMaterialExpressionVertexInterpolator>(); V->Input.Connect(0, E); return V; };
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	auto* N = LinearSample(B, TEXT("NormalMap"), Linear);
	auto* Orm = LinearSample(B, TEXT("OrmMap"), Linear);
	auto* VC = B.New<UMaterialExpressionVertexColor>();
	auto* Ground = B.New<UMaterialExpressionPerInstanceCustomData3Vector>();
	Ground->DataIndex = 0;
	auto* Rank = B.New<UMaterialExpressionPerInstanceCustomData>();
	Rank->DataIndex = 3;
	UMaterialExpression* Colour = Hlsl(B, TEXT("return lerp(T.rgb, Ground, saturate(1 - Tip.r / 0.55) * Tint);"), CMOT_Float3,
		{{TEXT("T"), Tex}, {TEXT("Ground"), Across(Ground)}, {TEXT("Tip"), VC}, {TEXT("Tint"), B.Scalar(TEXT("GroundTint"), 0.6f)}});
	D->BaseColor.Connect(0, Colour);
	D->SubsurfaceColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(Colour, B.Scalar(TEXT("Through"), 0.5f)));
	// The blades' normals lean to the sky on both sides, so the back is not to be turned over.
	D->Normal.Connect(0, Hlsl(B, TEXT("float2 N = float2(T.x * 2 - 1, 1 - T.y * 2);\nreturn float3(N, sqrt(saturate(1 - dot(N, N)))) * Parameters.TwoSidedSign;"), CMOT_Float3, {{TEXT("T"), N}}));
	D->AmbientOcclusion.Connect(OutR, Orm);
	D->Roughness.Connect(2, Orm);
	D->Metallic.Connect(3, Orm);
	D->Specular.Connect(0, PackShine(B, Orm));
	if (bCut)
	{
		B.M->BlendMode = BLEND_Masked;
		B.M->OpacityMaskClipValue = 0.5f;
		D->OpacityMask.Connect(OutA, Tex);
	}
	auto Foot = [&B](EMaterialPositionTransformSource To)
	{
		auto* Zero = B.New<UMaterialExpressionConstant3Vector>();
		auto* T = B.New<UMaterialExpressionTransformPosition>();
		T->Input.Connect(0, Zero);
		T->TransformSourceType = TRANSFORMPOSSOURCE_Instance;
		T->TransformType = To;
		return T;
	};
	D->WorldPositionOffset.Connect(0, Hlsl(B, TEXT(
		"float Near = saturate((FadeTo - length(FromEye)) / max(1, FadeTo - FadeFrom));\n"
		"float Size = saturate((Near * 1.15 - Rank) / 0.15);\n"
		"float2 Way = float2(0.83, 0.56);\n"
		"float Along = dot(Foot.xy, Way) * 0.006 - Time * 1.7;\n"
		"float Gust = 0.5 + 0.5 * sin(Time * 0.4 + Foot.x * 0.0009 + Foot.y * 0.0013);\n"
		"float Sway = 0.45 + 0.4 * sin(Along) + 0.2 * sin(Along * 2.7 + Rank * 6.28);\n"
		"float3 Lean = float3(Way * Sway + float2(-Way.y, Way.x) * 0.25 * sin(Time * 2.3 + Rank * 40), -0.15) * Wind * 14 * (0.3 + 0.7 * Gust) * Tip.r * Tip.r;\n"
		"return (Foot - Here) * (1 - Size) + Lean * Size;"), CMOT_Float3,
		{{TEXT("Foot"), Foot(TRANSFORMPOSSOURCE_World)}, {TEXT("FromEye"), Foot(TRANSFORMPOSSOURCE_TranslatedWorld)}, {TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Rank"), Rank},
			{TEXT("Tip"), VC}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("Wind"), B.Scalar(TEXT("Wind"), 0.4f)}, {TEXT("FadeFrom"), B.Scalar(TEXT("FadeFrom"), 3500.f)},
			{TEXT("FadeTo"), B.Scalar(TEXT("FadeTo"), 5000.f)}}));
}

// The night sky (spec/world.md §4). Unlit, on a ball round the eye that counts as sky: the engine's clouds pass before it and the
// sky's light is taken from it.
void BuildSky(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->SetShadingModel(MSM_Unlit);
	B.M->bIsSky = true;
	B.M->TwoSided = true;
	auto Picture = [&B](const TCHAR* Name)
	{
		auto* T = B.New<UMaterialExpressionTextureObjectParameter>();
		T->ParameterName = Name;
		T->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
		return T;
	};
	auto* Sun = B.New<UMaterialExpressionSkyAtmosphereLightDiskLuminance>();
	Sun->LightIndex = 0;  // the other light is a moon, which is drawn here
	auto* Night = Hlsl(B, TEXT(R"(
struct FNight
{
	static float3 Hash(float3 P)
	{
		P = frac(P * float3(0.1031, 0.1030, 0.0973));
		P += dot(P, P.yxz + 33.33);
		return frac((P.xxy + P.yxx) * P.zyx);
	}
	static float Noise(float3 P)
	{
		float3 I = floor(P), F = frac(P);
		F = F * F * (3 - 2 * F);
		float Sum = 0;
		for (int K = 0; K < 8; ++K)
		{
			float3 O = float3(K & 1, (K >> 1) & 1, K >> 2);
			float3 W = lerp(1 - F, F, O);
			Sum += Hash(I + O).x * W.x * W.y * W.z;
		}
		return Sum;
	}
	// One star at most to a square of a cube's side: never nearer to its edge than it is wide.
	static float3 Stars(float3 S, float Count, float Share, float Pixel, float Time)
	{
		float3 A = abs(S);
		float Side = A.x > A.y && A.x > A.z ? 0 : A.y > A.z ? 1 : 2;
		float3 Q = Side == 0 ? S.yzx : Side == 1 ? S.zxy : S.xyz;
		float2 At = Q.xy / abs(Q.z) * Count;
		float2 Cell = floor(At);
		float3 R = Hash(float3(Cell + 517, Side * 2 + (Q.z > 0 ? 1 : 0) + Count));
		if (R.z > Share) return 0;
		float2 Off = (At - Cell - 0.2 - 0.6 * R.xy) / Count;
		float3 R2 = Hash(float3(Cell.yx + 91, Side + Count * 3));
		float Size = max(0.00075, Pixel * 0.5);
		float Much = 0.06 + pow(R2.x, 7) * 1.6;
		Much *= Square(0.00075 / Size) * 0.6 + 0.4;
		float Twinkle = 1 + 0.25 * sin(Time * (2 + 5 * R2.y) + R2.z * 40);
		float3 Tint = lerp(float3(1, 0.82, 0.66), float3(0.72, 0.84, 1), R2.y);
		return Tint * Much * Twinkle * exp(-dot(Off, Off) / (Size * Size));
	}
	static float4 Moon(float3 V, float3 To, float3 Right, float Size, Texture2D T, SamplerState TS, float Level)
	{
		float Ahead = dot(V, To);
		float3 Up = cross(To, Right);
		float2 P = float2(dot(V, Right), dot(V, Up)) / max(Ahead, 0.001) / Size;
		float Inside = Ahead > 0 ? saturate((0.985 - length(P)) / max(fwidth(length(P)), 0.002)) : 0;
		return float4(T.SampleLevel(TS, float2(P.x, -P.y) * 0.5 + 0.5, Level).rgb * Inside, Inside);
	}
};
float3 V = -Eye;
float Pixel = length(fwidth(V));
float3 Out = 0;
float Clear = smoothstep(0.0, 0.3, V.z);
float4 M1 = FNight::Moon(V, MasserTo.xyz, MasserSide.xyz, MasserSize, MasserPicture, MasserPictureSampler, 0);
float4 M2 = FNight::Moon(V, SecundaTo.xyz, SecundaSide.xyz, SecundaSize, SecundaPicture, SecundaPictureSampler, 0);
BRANCH
if (Stars > 0.001 && V.z > -0.05)
{
	// They go round a pole in the north, two thirds of the way up.
	float3 Pole = float3(0, -0.745, 0.667);
	float3 S = V * cos(Turn) + cross(Pole, V) * sin(Turn) + Pole * dot(Pole, V) * (1 - cos(Turn));
	float3 Belt = normalize(float3(0.62, 0.35, 0.7));
	float Lane = exp(-Square(dot(S, Belt) / 0.24));
	float Dust = FNight::Noise(S * 5) * 0.6 + FNight::Noise(S * 13) * 0.4;
	float3 All = FNight::Stars(S, 26, 0.35, Pixel, Time) * 2.2 + FNight::Stars(S, 70, 0.2 + 0.3 * Lane, Pixel, Time) * 0.6 + FNight::Stars(S, 190, 0.06 + 0.6 * Lane, Pixel, Time) * 0.16;
	All += lerp(float3(0.30, 0.26, 0.42), float3(0.26, 0.36, 0.50), Dust) * Lane * smoothstep(0.3, 0.8, Dust) * 0.035;
	Out += All * Stars * Clear * (1 - M1.a * MasserHides) * (1 - M2.a * SecundaHides);
}
Out += M2.rgb * SecundaLight.rgb * (1 - M1.a * MasserHides) + M1.rgb * MasserLight.rgb;
return Out;)"), CMOT_Float3,
		{{TEXT("Eye"), B.New<UMaterialExpressionCameraVectorWS>()}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("Stars"), B.Scalar(TEXT("Stars"), 0.f)}, {TEXT("Turn"), B.Scalar(TEXT("Turn"), 0.f)},
			{TEXT("MasserPicture"), Picture(TEXT("MasserPicture"))}, {TEXT("MasserTo"), B.Vector(TEXT("MasserTo"), FLinearColor(0, 0, 1))}, {TEXT("MasserSide"), B.Vector(TEXT("MasserSide"), FLinearColor(1, 0, 0))},
			{TEXT("MasserSize"), B.Scalar(TEXT("MasserSize"), 0.1f)}, {TEXT("MasserLight"), B.Vector(TEXT("MasserLight"), FLinearColor::Black)}, {TEXT("MasserHides"), B.Scalar(TEXT("MasserHides"), 0.f)},
			{TEXT("SecundaPicture"), Picture(TEXT("SecundaPicture"))}, {TEXT("SecundaTo"), B.Vector(TEXT("SecundaTo"), FLinearColor(0, 0, 1))}, {TEXT("SecundaSide"), B.Vector(TEXT("SecundaSide"), FLinearColor(1, 0, 0))},
			{TEXT("SecundaSize"), B.Scalar(TEXT("SecundaSize"), 0.05f)}, {TEXT("SecundaLight"), B.Vector(TEXT("SecundaLight"), FLinearColor::Black)}, {TEXT("SecundaHides"), B.Scalar(TEXT("SecundaHides"), 0.f)}});
	auto* Air = B.Bin<UMaterialExpressionAdd>(B.New<UMaterialExpressionSkyAtmosphereViewLuminance>(), Sun);
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionAdd>(Air, Night));
}

// The map's three-dimensional part over its flat one (AshMapTown.h). The picture's fourth channel is 1 where there is nothing.
void BuildMapOver(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->MaterialDomain = MD_UI;
	B.M->BlendMode = BLEND_Translucent;
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("Shown");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	D->EmissiveColor.Connect(OutRGB, Tex);
	D->Opacity.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Unary<UMaterialExpressionSaturate>(B.Bin<UMaterialExpressionSubtract>(B.Const(1.f), Tex, 0, OutA)), B.Scalar(TEXT("Much"), 1.f)));
}

UMaterial* Build(UPackage* Package, FName Name, EKind Kind, UTexture* DefaultArray, UTexture* DefaultIndex, UTexture* LinearArray)
{
	UMaterial* M = NewObject<UMaterial>(Package, Name, RF_Public | RF_Standalone);
	// Mesh masters also serve skinned actors (creatures, NPCs).
	const bool bGround = Kind == EKind::Terrain || Kind == EKind::PackTerrain || Kind == EKind::MapOver;
	const bool bGrass = Kind == EKind::Grass || Kind == EKind::GrassCut;
	if (!bGround && !bGrass) M->bUsedWithSkeletalMesh = true;
	// Faces that speak and blink.
	const bool bFace = Kind == EKind::Opaque || Kind == EKind::Masked || Kind == EKind::Translucent || Kind == EKind::PackOpaque || Kind == EKind::PackMasked || Kind == EKind::PackFoliage || Kind == EKind::PackTranslucent;
	if (bFace) M->bUsedWithMorphTargets = true;
	// Distant statics are instanced; without the flag the game draws them with the default material.
	if (!bGround) M->bUsedWithInstancedStaticMeshes = true;
	FBuilder B{M};
	if (Kind == EKind::Terrain) BuildTerrain(B, DefaultArray, DefaultIndex);
	else if (Kind == EKind::PackTerrain) BuildPackTerrain(B, DefaultArray, LinearArray, DefaultIndex);
	else if (Kind == EKind::PackOpaque || Kind == EKind::PackMasked || Kind == EKind::PackFoliage || Kind == EKind::PackTranslucent) BuildPackSurface(B, Kind, DefaultIndex);
	else if (Kind == EKind::Blaze) BuildBlaze(B, DefaultArray);
	else if (Kind == EKind::Flame || Kind == EKind::Smoke) BuildParticles(B, Kind == EKind::Flame);
	else if (bGrass) BuildGrass(B, DefaultIndex, Kind == EKind::GrassCut);
	else if (Kind == EKind::MapOver) BuildMapOver(B);
	else if (Kind == EKind::Precipitation) BuildPrecipitation(B);
	else if (Kind == EKind::DistantLand) BuildDistantLand(B);
	else if (Kind == EKind::Water) BuildWater(B);
	else if (Kind == EKind::Sky) BuildSky(B);
	else BuildMesh(B, Kind);
	UMaterialEditingLibrary::LayoutMaterialExpressions(M);
	UMaterialEditingLibrary::RecompileMaterial(M);
	return M;
}
}  // namespace AshMaterials
