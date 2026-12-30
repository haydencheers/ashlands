#include "AshMaterials.h"

#include "Engine/Texture2D.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionObjectPositionWS.h"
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
#include "Materials/MaterialExpressionCameraPositionWS.h"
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
// With a height picture (Relief, in cm) the higher parts win more clearly, and near by the ground is looked at along the eye's way through its
// hills and hollows. WetEdge (cm): up to so far above the sea it is wet, dark and smooth, and water stands in its hollows; Damp: such places
// further up, on low ground. All three are 0 unless a pack asks for them, and then nothing here differs from before.
extern const TCHAR* const GPatches;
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
	UMaterialExpressionCustom* C = Hlsl(B, *(FString(GPatches) + TEXT(R"(
float2 P = TC - 0.5, Tile = floor(P), F = frac(P);
float2 W = saturate((F - 0.5) / BlendWidth + 0.5);
float2 DX = ddx(TC), DY = ddy(TC);
float2 At = TC;
float Far = length(Eye - Here);
BRANCH
if (Relief > 0 && Far < 900)
{
	// How far one sees sideways while going down through all of it; the picture's up is north, which is -Y.
	float3 To = (Eye - Here) / max(Far, 1);
	float Down = max(dot(To, Up), 0.3);
	float2 Side = -(To.xy - Up.xy * dot(To, Up)) / Down * Relief * saturate((900 - Far) / 450) / 675.84;
	Side.y = -Side.y;
	float Was = 1, Depth = 0, Above = 0;
	for (int S = 1; S <= 10; ++S)
	{
		Depth = S / 10.0;
		float H = 0;
		for (int J = 0; J < 4; ++J)
		{
			float2 O = float2(J & 1, J >> 1), A = lerp(1 - W, W, O);
			float Share = A.x * A.y;
			BRANCH
			if (Share > 0.001) H += Share * PackHeight.SampleGrad(PackHeightSampler, float3(TC + Side * Depth, max(round(LandIndex.Load(int3(Tile + O + 1, 0)).g * 255), 1) - 1), DX, DY).r;
		}
		float Over = (1 - Depth) - H;
		if (Over <= 0) { Depth -= 0.1 * Over / min(Over - Was, -1e-4); break; }
		Was = Over;
	}
	At = TC + Side * saturate(Depth);
}
float High = 0;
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
			float3 UV = float3(At * K, Idx.g - 1);
			C = PackBase.SampleGrad(PackBaseSampler, UV, DX * K, DY * K).rgb;
			N = PackNormal.SampleGrad(PackNormalSampler, UV, DX * K, DY * K).rg * 2 - 1;
			R = PackOrm.SampleGrad(PackOrmSampler, UV, DX * K, DY * K).rgb;
		}
		else
			C = LandTextures.SampleGrad(LandTexturesSampler, float3(TC, Idx.r), DX, DY).rgb;
		Share *= pow(0.05 + R.r * dot(C, float3(0.6, 1, 0.4)), 2);
		float Hill = 0.5;
		BRANCH
		if (Relief > 0 && Idx.g > 0) { Hill = PackHeight.SampleGrad(PackHeightSampler, float3(At, Idx.g - 1), DX, DY).r; Share *= exp2(8 * (Hill - 0.5)); }
		High += Hill * Share;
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
Base /= Sum;
High /= Sum;
float Z = Here.z + 1.3;  // above the sea
BRANCH
if ((WetEdge > 0 || Damp > 0) && Z < 500)
{
	float Edge = max(WetEdge, 0.1) * (0.55 + 0.9 * FPatch::At(Here.xy / 310));
	float Wet = WetEdge > 0 ? 1 - smoothstep(0.1 * Edge, Edge, Z + (High - 0.5) * 9) : 0;
	float Low = FPatch::At(Here.xy / 640 + 7.7);
	Wet = max(Wet, Damp * smoothstep(0.42, 0.72, Low + (0.5 - High) * 0.3) * saturate((420 - Z) / 280) * smoothstep(0.86, 0.96, Up.z));
	// Water stands in the hollows, higher the wetter it is; on level ground only, and not where the sea is anyway.
	float Fill = saturate(Wet * 1.3 - 0.5) * 0.62 * smoothstep(0.93, 0.985, Up.z);
	float Film = Fill > 0 ? smoothstep(0, 0.09, Fill - High * 0.9) * saturate(Z / 2) : 0;
	Base *= lerp(1, 0.47, Wet);
	Base = lerp(Base, Base * 0.5 + float3(0.006, 0.005, 0.003), Film);
	Orm.g = lerp(lerp(Orm.g, 0.44, Wet * 0.85), 0.09, Film);
	Orm.r = lerp(Orm.r, 1, Film * 0.7);
	Bump *= 1 - 0.92 * Film;
}
OutNormal = float3(Bump, sqrt(saturate(1 - dot(Bump, Bump))));
OutOrm = Orm;
return Base;)")), CMOT_Float3, {{TEXT("TC"), TC}, {TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Eye"), B.New<UMaterialExpressionCameraPositionWS>()}, {TEXT("Up"), B.New<UMaterialExpressionVertexNormalWS>()},
		{TEXT("Relief"), B.Scalar(TEXT("Relief"), 0.f)}, {TEXT("WetEdge"), B.Scalar(TEXT("WetEdge"), 0.f)}, {TEXT("Damp"), B.Scalar(TEXT("Damp"), 0.f)}, {TEXT("PackHeight"), Object(TEXT("PackHeight"), LinearArray, SAMPLERTYPE_LinearColor)}, {TEXT("BlendWidth"), B.Scalar(TEXT("BlendWidth"), 0.35f)},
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
// By region (docs/packs-and-mods.md "Water"): WaterMap says how much of each of an art pack's four kinds of water is where, one point to a
// land cell; what is left is the game's own. All of it is the game's own while WaterMapOn is 0. AshWater.cpp sets both.
void BuildWater(FBuilder& B, UTexture* NoMap)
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
	auto* Kinds = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Kinds->ParameterName = TEXT("WaterMap");
	Kinds->Texture = NoMap;
	Kinds->SamplerType = SAMPLERTYPE_LinearColor;
	auto* Place = Hlsl(B, TEXT("return (Here.xy - Map.xy) * Map.zw;"), CMOT_Float2, {{TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}});
	Kinds->Coordinates.Connect(0, Place);
	const auto All = [](UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* From)
	{
		FCustomInput& In = C->Inputs.AddDefaulted_GetRef();
		In.InputName = Name;
		In.Input.Connect(5, From);  // 5: all four numbers
	};
	All(Place, TEXT("Map"), B.Vector(TEXT("WaterMapPlace"), FLinearColor(0, 0, 0, 0)));
	UMaterialExpression* MapOn = B.Scalar(TEXT("WaterMapOn"), 0.f);
	UMaterialExpression *Dim[4], *Glow[4];  // absorption and roughness; scattering and swell
	for (int32 I = 0; I < 4; ++I)
	{
		Dim[I] = B.Vector(*FString::Printf(TEXT("WaterDim%d"), I), FLinearColor(0, 0, 0, 0));
		Glow[I] = B.Vector(*FString::Printf(TEXT("WaterGlow%d"), I), FLinearColor(0, 0, 0, 0));
	}
	const auto ByRegion = [&](UMaterialExpression* Own, UMaterialExpression* const (&Of)[4], const TCHAR* Code, ECustomMaterialOutputType Type)
	{
		auto* C = Hlsl(B, Code, Type, {{TEXT("Own"), Own}, {TEXT("On"), MapOn}});
		All(C, TEXT("W"), Kinds);
		for (int32 I = 0; I < 4; ++I) All(C, *FString::Printf(TEXT("K%d"), I), Of[I]);
		return C;
	};
	const TCHAR* Colour = TEXT("float4 V = W * On; return Own * (1 - dot(V, 1)) + V.x * K0.rgb + V.y * K1.rgb + V.z * K2.rgb + V.w * K3.rgb;");
	// From below the surface is dull whatever the water (LookFromUnderWater).
	D->Roughness.Connect(0, ByRegion(B.Scalar(TEXT("Roughness"), 0.08f), Dim,
		TEXT("float4 V = W * On; return Own > 0.5 ? Own : Own * (1 - dot(V, 1)) + dot(V, float4(K0.a, K1.a, K2.a, K3.a));"), CMOT_Float1));
	D->Specular.Connect(0, B.Scalar(TEXT("Specular"), 0.25f));
	D->Opacity.Connect(0, B.Scalar(TEXT("SurfaceCoverage"), 0.f));
	// The surface leans: a slow swell, rings about who moves in it (AshRipples.h: place, radius, height), and drops of rain.
	B.M->bTangentSpaceNormal = false;
	FString Rings = TEXT("float4 Ring[12] = {");
	for (int32 I = 0; I < 12; ++I) Rings += FString::Printf(TEXT("%sR%d"), I ? TEXT(", ") : TEXT(""), I);
	Rings += TEXT("};\n"
		"float2 P = Here.xy;\n"
		"float2 Lean = 0;\n"
		"for (int W = 0; W < 12; ++W)\n"
		"{\n"
		"	// Six sizes of wave, two of each on different ways: patches that come and go. Sums of plain sines crossed each other into a weave.\n"
		"	float Long = 42 * pow(1.85, W >> 1);\n"
		"	float Turned = W * 2.39996 + 0.6;\n"
		"	float2 Way = float2(cos(Turned), sin(Turned)), Side = float2(-Way.y, Way.x);\n"
		"	float2 Size = float2(1, 0.55) / Long;\n"
		"	float2 Q = float2(dot(P, Way), dot(P, Side)) * Size + float2(-Time * sqrt(156 * Long) * 0.4 / Long, W * 7.31);\n"
		"	int2 C = int2(floor(Q));\n"
		"	float2 F = Q - floor(Q);\n"
		"	float4 H;\n"
		"	for (int K = 0; K < 4; ++K)\n"
		"	{\n"
		"		uint N = uint(C.x + (K & 1)) * 0x9E3779B9u + uint(C.y + (K >> 1)) * 0x7F4A7C15u + uint(W) * 0x51ED270Bu; N ^= N >> 15; N *= 0x9E3779B9u; N ^= N >> 16;\n"
		"		H[K] = float(N & 65535u) / 65535;\n"
		"	}\n"
		"	float2 U = F * F * F * (F * (F * 6 - 15) + 10), Dv = 30 * F * F * (F * (F - 2) + 1);\n"
		"	float Mix = H.x - H.y - H.z + H.w;\n"
		"	float2 G = Dv * float2(H.y - H.x + Mix * U.y, H.z - H.x + Mix * U.x) * float2(1, 0.55);\n"
		"	float Fine = Far * 0.012 / Long;\n"
		"	Lean += (Way * G.x + Side * G.y) / (1 + Fine * Fine);\n"
		"}\n"
		"Lean *= 0.02 * Swell;\n"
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
		"			uint N = uint(int(Cell.x)) * 0x9E3779B9u + uint(int(Cell.y)) * 0x7F4A7C15u; N ^= N >> 15; N *= 0x9E3779B9u; N ^= N >> 16;\n"
		"			float3 H = float3(N & 2047u, (N >> 11) & 2047u, N >> 22) / float3(2048, 2048, 1024);\n"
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
		{TEXT("Swell"), ByRegion(B.Scalar(TEXT("Swell"), 1.f), Glow,
			TEXT("float4 V = W * On; return Own * (1 - dot(V, 1) + dot(V, float4(K0.a, K1.a, K2.a, K3.a)));"), CMOT_Float1)}, {TEXT("Rain"), B.Scalar(TEXT("Rain"), 0.f)}});
	for (int32 I = 0; I < 12; ++I)
	{
		FCustomInput& In = Surface->Inputs.AddDefaulted_GetRef();
		In.InputName = *FString::Printf(TEXT("R%d"), I);
		In.Input.Connect(5, B.Vector(*FString::Printf(TEXT("Ring%d"), I), FLinearColor(0, 0, 0, 0)));  // 5: all four numbers
	}
	D->Normal.Connect(0, Surface);
	auto* Out = B.New<UMaterialExpressionSingleLayerWaterMaterialOutput>();
	Out->ScatteringCoefficients.Connect(0, ByRegion(B.Vector(TEXT("Scattering"), FLinearColor(0.00006f, 0.00016f, 0.00019f)), Glow, Colour, CMOT_Float3));
	Out->AbsorptionCoefficients.Connect(0, ByRegion(B.Vector(TEXT("Absorption"), FLinearColor(0.0045f, 0.0020f, 0.0016f)), Dim, Colour, CMOT_Float3));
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
		"float Bob = Float * (0.6 * sin(Time * 0.9 + Foot.x * 0.011 + Foot.y * 0.007) + 0.4 * sin(Time * 1.7 - Foot.x * 0.006 + Foot.y * 0.013) + 0.6 + Rank * 0.5);\n"
		"return (Foot - Here) * (1 - Size) + Lean * Size + float3(0, 0, Bob);"), CMOT_Float3,
		{{TEXT("Foot"), Foot(TRANSFORMPOSSOURCE_World)}, {TEXT("FromEye"), Foot(TRANSFORMPOSSOURCE_TranslatedWorld)}, {TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Rank"), Rank},
			{TEXT("Tip"), VC}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("Wind"), B.Scalar(TEXT("Wind"), 0.4f)}, {TEXT("Float"), B.Scalar(TEXT("Float"), 0.f)}, {TEXT("FadeFrom"), B.Scalar(TEXT("FadeFrom"), 3500.f)},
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
	static uint Stir(uint A) { A ^= A >> 16; A *= 0x9E3779B9u; A ^= A >> 15; A *= 0x9E3779B9u; return A ^ (A >> 16); }
	static float3 Hash(float3 P)  // for whole numbers
	{
		uint N = Stir(uint(int(P.x)) + Stir(uint(int(P.y)) + Stir(uint(int(P.z)))));
		return float3(N & 2047u, (N >> 11) & 2047u, N >> 22) / float3(2048, 2048, 1024);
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

// The height of the highest thing at a place; far below where the map does not reach.
const TCHAR* const GRoof = TEXT(
	"struct FRoof { static float At(Texture2D M, SamplerState S, float2 P, float2 Mid) {\n"
	"	float2 O = abs(P - Mid);\n"
	"	if (max(O.x, O.y) > 4650) return -1e9;\n"
	"	return M.SampleLevel(S, frac(P / 9600), 0).r; } };\n");

UMaterialExpression* HeightMap(FBuilder& B)
{
	auto* T = B.New<UMaterialExpressionTextureObjectParameter>();
	T->ParameterName = TEXT("Map");
	T->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/Black.Black"));
	T->SamplerType = SAMPLERTYPE_Color;
	return T;
}

// Patches without a grid to be seen in them: slopes at random points instead of heights, five sizes, each turned by another angle,
// and the whole bent by itself. (Random heights on a square grid, smoothed, look like squares that were smoothed.)
extern const TCHAR* const GPatches = TEXT(
	"struct FPatch {\n"
	"	static uint Stir(uint A) { A ^= A >> 16; A *= 0x9E3779B9u; A ^= A >> 15; A *= 0x9E3779B9u; return A ^ (A >> 16); }\n"
	"	static float2 Slope(float2 P) { uint N = Stir(uint(int(P.x)) + Stir(uint(int(P.y)))); return float2(N & 65535u, N >> 16) / 32767.5 - 1; }\n"
	"	static float One(float2 P) {\n"
	"		float2 I = floor(P), F = P - I;\n"
	"		float2 U = F * F * F * (F * (F * 6 - 15) + 10);\n"
	"		return lerp(lerp(dot(Slope(I), F), dot(Slope(I + float2(1, 0)), F - float2(1, 0)), U.x), lerp(dot(Slope(I + float2(0, 1)), F - float2(0, 1)), dot(Slope(I + 1), F - 1), U.x), U.y);\n"
	"	}\n"
	"	static float Sum(float2 P) {\n"
	"		float S = 0, A = 0.5;\n"
	"		for (int I = 0; I < 5; ++I) { S += One(P) * A; P = float2(P.x * 0.7986 - P.y * 0.6018, P.x * 0.6018 + P.y * 0.7986) * 2.13 + 17.3; A *= 0.52; }\n"
	"		return S;\n"
	"	}\n"
	"	static float At(float2 P) { float2 Bend = float2(Sum(P * 0.7 + 3.1), Sum(P * 0.7 + 41.7)); return saturate(Sum(P + Bend * 1.6) * 0.95 + 0.5); }\n"
	"};\n");

void BuildFall(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Translucent;
	B.M->SetShadingModel(MSM_Unlit);
	B.M->TwoSided = true;
	B.M->bUseTranslucencyVertexFog = false;
	B.M->bTangentSpaceNormal = false;
	auto Coord = [&B](int32 I) { auto* T = B.New<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; };
	auto *Corner = Coord(0), *A = Coord(1), *S2 = Coord(2);
	auto* Time = B.New<UMaterialExpressionTime>();
	auto* Still = B.New<UMaterialExpressionWorldPosition>();
	Still->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
	UMaterialExpression *Shape = B.Scalar(TEXT("Shape"), 0.f), *Swirl = B.Scalar(TEXT("Swirl"), 0.f);
	FString Move = GRoof;
	Move += TEXT(
		"float2 C = Corner;\n"
		"float3 Seed = float3(A, S2.x);\n"
		"float Id = S2.y;\n"
		"float3 Rel, Off = 0;\n"
		"float On = Id <= Amount ? 1 : 0;\n"
		"if (Shape > 3.5)\n"
		"{\n"
		"	Rel = Slide.xyz;\n"
		"	Off = normalize(cross(Rel, float3(0, 0, 1))) * C.x * SizeA + float3(0, 0, 1) * C.y * SizeB;\n"
		"	On = 1;\n"
		"}\n"
		"else if (Shape > 2.5)\n"
		"{\n"
		"	float T = Time * 3.4 + Id * 91.7;\n"
		"	float K = floor(T);\n"
		"	T -= K;\n"
		"	float2 Place = frac(Seed.xy + K * float2(0.7549, 0.5698) + frac(Id * (K % 97 + 3) * 0.3820));\n"
		"	Rel = float3((frac(Place + Slide.xy) - 0.5) * Box.xy, 0);\n"
		"	float Roof = FRoof::At(Map, MapSampler, Eye.xy + Rel.xy, Mid.xy);\n"
		"	Rel.z = Roof - Eye.z;\n"
		"	if (Roof < -1e8 || Rel.z > 400) On = 0;\n"
		"	float Wide = SizeA * (0.35 + 0.65 * sqrt(T)) * (0.6 + 0.8 * Seed.z);\n"
		"	Off = normalize(cross(Rel + float3(0, 0, 0.01), float3(0, 0, 1))) * C.x * Wide + float3(0, 0, 1) * (C.y * 0.5 + 0.5) * Wide * 1.15;\n"
		"	On *= saturate((1150 - length(Rel.xy)) / 300);\n"
		"}\n"
		"else\n"
		"{\n"
		"	Rel = (frac(Seed + Slide.xyz) - 0.5) * Box.xyz;\n"
		"	if (Shape > 0.5) Rel += Swirl * float3(sin(Time * 1.7 + Id * 310), cos(Time * 1.3 + Id * 270), 0.5 * sin(Time * 2.1 + Id * 190));\n"
		"	float Dist = length(Rel);\n"
		"	float Roof = FRoof::At(Map, MapSampler, Eye.xy + Rel.xy, Mid.xy);\n"
		"	On *= Eye.z + Rel.z > Roof ? 1 : 0;\n"
		"	On *= smoothstep(45, 120, Dist);\n"
		"	float2 Edge = saturate((0.5 - abs(Rel.xy) / Box.xy) * 12);\n"
		"	On *= Edge.x * Edge.y;\n"
		"	if (Shape < 0.5)\n"
		"	{\n"
		"		float3 Side = normalize(cross(Along.xyz, Rel + float3(0.01, 0, 0)));\n"
		"		Off = Side * C.x * max(SizeA, Dist * 0.00045) + Along.xyz * C.y * SizeB * (0.6 + 0.8 * Seed.x);\n"
		"	}\n"
		"	else\n"
		"	{\n"
		"		float3 Side = normalize(cross(Rel, float3(0, 0, 1))), Up = normalize(cross(Side, Rel));\n"
		"		float Turn = Id * 400 + Time * (Seed.y - 0.5) * 5;\n"
		"		float2 P = float2(C.x * cos(Turn) - C.y * sin(Turn), C.x * sin(Turn) + C.y * cos(Turn));\n"
		"		float Size = lerp(SizeA, SizeB, Seed.z * Seed.z);\n"
		"		Size = max(Size, Dist * 0.0006);\n"
		"		if (Shape < 1.5) P.x *= 0.35 + 0.65 * abs(cos(Time * 3 + Id * 170));\n"
		"		Off = (Side * P.x + Up * P.y) * Size;\n"
		"		// In a gale a flake is a stroke.\n"
		"		if (Stretch > 0.01) { float3 Across = normalize(cross(Along.xyz, Rel + float3(0.01, 0, 0))); Off = lerp(Off, (Across * C.x * 0.7 + Along.xyz * C.y * (1 + Stretch * 7)) * Size, saturate(Stretch * 3)); }\n"
		"	}\n"
		"}\n"
		"return Eye.xyz + Rel + Off * On - Here;");
	D->WorldPositionOffset.Connect(0, Hlsl(B, *Move, CMOT_Float3,
		{{TEXT("Here"), Still}, {TEXT("Corner"), Corner}, {TEXT("A"), A}, {TEXT("S2"), S2}, {TEXT("Time"), Time}, {TEXT("Shape"), Shape}, {TEXT("Swirl"), Swirl}, {TEXT("Amount"), B.Scalar(TEXT("Amount"), 1.f)}, {TEXT("Stretch"), B.Scalar(TEXT("Stretch"), 0.f)},
			{TEXT("SizeA"), B.Scalar(TEXT("SizeA"), 1.f)}, {TEXT("SizeB"), B.Scalar(TEXT("SizeB"), 1.f)}, {TEXT("Slide"), B.Vector(TEXT("Slide"), FLinearColor::Black)}, {TEXT("Box"), B.Vector(TEXT("Box"), FLinearColor(1000, 1000, 1000))},
			{TEXT("Along"), B.Vector(TEXT("Along"), FLinearColor(0, 0, -1))}, {TEXT("Eye"), B.Vector(TEXT("Eye"), FLinearColor::Black)}, {TEXT("Mid"), B.Vector(TEXT("Mid"), FLinearColor::Black)}, {TEXT("Map"), HeightMap(B)}}));
	auto* Look = Hlsl(B, TEXT(
		"float2 C = Corner;\n"
		"float Id = S2.y;\n"
		"if (Shape > 3.5)\n"
		"{\n"
		"	float Y = C.y, S = Swirl, V0 = Y + S;\n"
		"	#define WAY(V) (0.16 * sin(V * 3.1 + S) + 0.10 * sin(V * 8.3 + S * 2.3) + 0.05 * sin(V * 21 + S * 5.1) + 0.022 * sin(V * 53 + S * 7.7) + 0.010 * sin(V * 127 + S * 3.3))\n"
		"	float D = abs(C.x - WAY(Y));\n"
		"	float Thin = 0.55 + 0.45 * sin(V0 * 9);\n"
		"	float Glow = 0.0014 * Thin / (D + 0.0016) + 0.012 * exp(-D * 11);\n"
		"	float Fork = 0.35 - frac(S * 0.37) * 0.6;\n"
		"	for (int I = 0; I < 5; ++I)\n"
		"	{\n"
		"		float From = Fork - 0.3 + I * 0.27;\n"
		"		float Down = From - Y;\n"
		"		if (Down <= 0) continue;\n"
		"		float Side = (frac(S * (0.71 + I * 0.23)) - 0.5) * 1.6;\n"
		"		float D2 = abs(C.x - (WAY(From) + Side * Down + 0.05 * sin(Y * 37 + S * (I + 2)) + 0.02 * sin(Y * 91 + I)));\n"
		"		Glow += 0.0007 / (D2 + 0.0014) * saturate(1 - Down * 1.05);\n"
		"	}\n"
		"	return saturate(Glow * 0.95 - 0.02) * saturate((1 - Y) * 1.6) * saturate((1 + Y) * 12) * saturate((1 - abs(C.x)) * 5);\n"
		"}\n"
		"if (Shape > 2.5)\n"
		"{\n"
		"	float T = frac(Time * 3.4 + Id * 91.7);\n"
		"	float X = abs(C.x), Y = C.y * 0.5 + 0.5;\n"
		// A soft puff that rises and spreads.
		"	return exp(-X * X * 5) * exp(-Y * 3.2) * saturate(1 - Y) * saturate((1 - X) * 3) * (1 - T) * (1 - T);\n"
		"}\n"
		"if (Shape > 1.5) { float R = dot(C, C); return saturate(exp(-R * 4.5) * 1.25 - 0.03); }\n"
		"if (Shape > 0.5)\n"
		"{\n"
		"	float W = atan2(C.y, C.x);\n"
		"	float R = length(C) * (1.15 + 0.28 * sin(W * 3 + Id * 200) + 0.17 * sin(W * 7 + Id * 500));\n"
		"	return smoothstep(0.95, 0.7, R);\n"
		"}\n"
		"return exp(-C.x * C.x * 3) * saturate((1 - abs(C.y)) * 2.2);"), CMOT_Float1,
		{{TEXT("Corner"), Corner}, {TEXT("S2"), S2}, {TEXT("Time"), Time}, {TEXT("Shape"), Shape}, {TEXT("Swirl"), Swirl}});
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Vector(TEXT("Colour"), FLinearColor::White), B.Scalar(TEXT("Bright"), 1.f)));
	D->Opacity.Connect(0, B.Bin<UMaterialExpressionMultiply>(Look, B.Scalar(TEXT("Opacity"), 1.f)));
}

// Dust and mist: how much hangs in each bit of the air, in clouds that the wind drives past.
void BuildDust(FBuilder& B, UTexture* Swirl)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->MaterialDomain = MD_Volume;
	B.M->BlendMode = BLEND_Additive;
	auto* Air = B.New<UMaterialExpressionTextureObjectParameter>();
	Air->ParameterName = TEXT("Air");
	Air->Texture = Swirl;
	Air->SamplerType = SAMPLERTYPE_LinearColor;
	auto* Much = Hlsl(B, TEXT(
		"float3 P = Here - Moved.xyz;\n"
		"float3 Q = P / float3(4800, 4800, 2400);\n"
		"float3 Bend = Air.SampleLevel(AirSampler, Q.yzx * 0.61 + 0.2, 0).rgb - 0.5;\n"
		"Q += Bend * 0.35;\n"
		"float3 Q2 = float3(Q.x * 0.8 - Q.y * 0.6, Q.x * 0.6 + Q.y * 0.8, Q.z);\n"
		"float N = Air.SampleLevel(AirSampler, Q, 0).r * 0.5 + Air.SampleLevel(AirSampler, Q2 * 2.3 + 0.37, 0).g * 0.32 + Air.SampleLevel(AirSampler, Q * 5.1 + 0.71, 0).b * 0.18;\n"
		"float Clouds = smoothstep(0.46, 0.64, N);\n"
		"float Out = Density * (Base + (1 - Base) * Clouds * 2.6);\n"
		"if (Thick > 0) Out *= exp(-max(0, Here.z - Floor) / Thick) * saturate((Here.z - Floor + 60) / 60);\n"
		"return Out;"), CMOT_Float1,
		{{TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Moved"), B.Vector(TEXT("Moved"), FLinearColor::Black)}, {TEXT("Air"), Air}, {TEXT("Density"), B.Scalar(TEXT("Density"), 0.1f)},
			{TEXT("Base"), B.Scalar(TEXT("Base"), 0.2f)}, {TEXT("Floor"), B.Scalar(TEXT("Floor"), 0.f)}, {TEXT("Thick"), B.Scalar(TEXT("Thick"), 0.f)}});
	D->BaseColor.Connect(0, B.Vector(TEXT("Colour"), FLinearColor(0.6f, 0.45f, 0.3f)));
	D->SubsurfaceColor.Connect(0, Much);
	D->EmissiveColor.Connect(0, B.Const(0.f));
}

// What lies on everything that is open to the sky. Cover: its colour; Shine: how it shines, for the wet; Puddle: the water that stands.
void BuildCover(FBuilder& B, UTexture* Swirl, EKind Kind)
{
	const bool bShine = Kind == EKind::Shine, bPuddle = Kind == EKind::Puddle;
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->MaterialDomain = MD_DeferredDecal;
	B.M->BlendMode = BLEND_Translucent;
	auto* Air = B.New<UMaterialExpressionTextureObjectParameter>();
	Air->ParameterName = TEXT("Air");
	Air->Texture = Swirl;
	Air->SamplerType = SAMPLERTYPE_LinearColor;
	auto* Low = B.New<UMaterialExpressionTextureObjectParameter>();
	Low->ParameterName = TEXT("Hollows");
	Low->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/Black.Black"));
	Low->SamplerType = SAMPLERTYPE_Color;
	FString Code = GRoof;
	Code += GPatches;
	Code += TEXT(
		"float3 P = Here;\n"
		"float3 N = normalize(cross(ddy(P), ddx(P)) + float3(0, 0, 1e-5));\n"
		"N *= dot(N, Eye.xyz - P) < 0 ? -1 : 1;\n"
		"float Far = length(P.xy - Eye.xy);\n"
		"float N1 = FPatch::At(P.xy / 260);\n"
		// Dry under a roof, with an uneven edge: how much of the four squares about the place is open, not whether its own is.
		"float2 Rq = (P.xy + N.xy * 40) / 75 - 0.5, Ri = floor(Rq), Rf = Rq - Ri;\n"
		"float4 Rs = float4(FRoof::At(Map, MapSampler, (Ri + float2(0.5, 0.5)) * 75, Mid.xy), FRoof::At(Map, MapSampler, (Ri + float2(1.5, 0.5)) * 75, Mid.xy),\n"
		"	FRoof::At(Map, MapSampler, (Ri + float2(0.5, 1.5)) * 75, Mid.xy), FRoof::At(Map, MapSampler, (Ri + float2(1.5, 1.5)) * 75, Mid.xy));\n"
		"Rs = step(Rs - 35, P.z);\n"
		"float Open = lerp(lerp(Rs.x, Rs.y, Rf.x), lerp(Rs.z, Rs.w, Rf.x), Rf.y);\n"
		"Open = smoothstep(0.3, 0.7, Open + (FPatch::At(P.xy / 45) - 0.5) * 0.7 * (1 - abs(Open * 2 - 1)));\n"
		"Open *= smoothstep(Sea - 1, Sea + 5, P.z);\n"  // nothing gets wet under water
		"float Fade = saturate((13500 - Far) / 3000);\n"
		// Where the water gathers: on level and low ground, taken so broadly (AshStorm.cpp) that nothing of the old land's grid is left in it;
		// the outline is noise of four sizes, bent by itself, and has nothing to do with the land.
		"float2 Tex = P.xy / 75 - 0.5, I = floor(Tex), F = Tex - I;\n"
		"float2 W0 = (1 - F) * (1 - F) * (1 - F) / 6, W1 = (4 - 6 * F * F + 3 * F * F * F) / 6, W2 = (1 + 3 * F + 3 * F * F - 3 * F * F * F) / 6, W3 = F * F * F / 6;\n"
		"float2 G0 = W0 + W1, G1 = W2 + W3, H0 = (I - 0.5 + W1 / G0) / 128, H1 = (I + 1.5 + W3 / G1) / 128;\n"
		"float Low = (Hollows.SampleLevel(HollowsSampler, float2(H0.x, H0.y), 0).r * G0.x + Hollows.SampleLevel(HollowsSampler, float2(H1.x, H0.y), 0).r * G1.x) * G0.y\n"
		"	+ (Hollows.SampleLevel(HollowsSampler, float2(H0.x, H1.y), 0).r * G0.x + Hollows.SampleLevel(HollowsSampler, float2(H1.x, H1.y), 0).r * G1.x) * G1.y;\n"
		"float Small = FPatch::Sum(P.xy / 120 + 5.3) * 0.13 + FPatch::Sum(P.xy / 30) * 0.025;\n"
		"float Water = (FPatch::At(P.xy / 1150 + 9.7) - 0.5) * 0.9 + (FPatch::At(P.xy / 390 + 3.3) - 0.5) * 0.75 + Small + (Low < 0 ? Low * 0.9 : min(Low, 0.6) * 0.35) + 0.17 + More + (Wet - 1) * 0.4;\n"
		"float Close = saturate((4500 - Far) / 1500) * step(0.5, N.z);\n"
		"float Damp = smoothstep(-0.24, 0.0, Water) * Close;\n");
	const TCHAR* Stands = TEXT(
		"float Pool = smoothstep(0, 0.07, Water) * Close * smoothstep(0.7, 0.8, N.z) * Open * saturate(Wet * 3);\n"
		"float Deep = saturate(Water / 0.2);\n"
		// Rings where drops fall: two layers of cells, each with its own drop at its own place each time.
		"float2 Tilt = 0;\n"
		"if (Rain > 0.02 && Far < 1800) for (int L = 0; L < 2; ++L)\n"
		"{\n"
		"	float2 Q = (L ? float2(P.x * 0.8 - P.y * 0.6, P.x * 0.6 + P.y * 0.8) : P.xy) / (26 + 11 * L);\n"
		"	float2 Cell = floor(Q), H = FPatch::Slope(Cell + 91 * L);\n"
		"	float T = Time * 1.3 + H.x * 7 + H.y * 3, Turn = floor(T);\n"
		"	T -= Turn;\n"
		"	float2 G = FPatch::Slope(Cell + Turn * 17 + 31), To = Q - Cell - 0.5 - G * 0.2;\n"
		"	float R = length(To), Off = R - T * 0.32;\n"
		"	float On = frac(G.x * 13.7 + G.y * 5.1 + 9) < Rain * 0.8 ? 1 : 0;\n"
		"	Tilt += To / max(R, 0.001) * sin(Off * 60) * exp(-Off * Off * 260) * (1 - T) * (1 - T) * On;\n"
		"}\n"
		"Tilt *= saturate((1800 - Far) / 900) * 0.3;\n"
		"return float4(Tilt, Deep, Pool * lerp(0.42, 0.94, sqrt(Deep)));");
	const TCHAR* Shine = TEXT(
		// Damp all over, and more so about the puddles, but softly: mirrors on the old ground looked like spilt paint (the owner, 30 December).
		"return float2(lerp(0.66 - 0.08 * N1, 0.36, Damp), Wet * Open * Fade * (N.z > -0.2 ? lerp(0.6, 0.85, Damp) : 0));");
	const TCHAR* Colour = TEXT(
		"float Up = smoothstep(0.35, 0.75, N.z);\n"
		"float Snow = smoothstep(N1 - 0.22, N1 + 0.22, Lies * 1.3) * Up * Open * Fade * Most * saturate(Lies * 4);\n"
		"float Dark = lerp(0.17 + 0.05 * N1, 0.44, Damp) * Wet * Open * Fade * (N.z > -0.2 ? 1 : 0);\n"
		"float All = 1 - (1 - Dark) * (1 - Snow);\n"
		"return float4(Colour.rgb * Snow / max(All, 0.001), All);");
	Code += bPuddle ? Stands : bShine ? Shine : Colour;
	auto* Out = Hlsl(B, *Code, bShine ? CMOT_Float2 : CMOT_Float4,
		{{TEXT("Hollows"), Low}, {TEXT("Here"), B.New<UMaterialExpressionWorldPosition>()}, {TEXT("Eye"), B.Vector(TEXT("Eye"), FLinearColor::Black)}, {TEXT("Mid"), B.Vector(TEXT("Mid"), FLinearColor::Black)}, {TEXT("Map"), HeightMap(B)}, {TEXT("Air"), Air},
			{TEXT("Sea"), B.Scalar(TEXT("Sea"), -1.0e6f)}, {TEXT("Wet"), B.Scalar(TEXT("Wet"), 0.f)}, {TEXT("Rain"), B.Scalar(TEXT("Rain"), 0.f)}, {TEXT("More"), B.Scalar(TEXT("More"), 0.f)}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("Lies"), B.Scalar(TEXT("Lies"), 0.f)}, {TEXT("Most"), B.Scalar(TEXT("Most"), 0.9f)}, {TEXT("Colour"), B.Vector(TEXT("Colour"), FLinearColor::White)}});
	if (bPuddle)
	{
		// Level water: it does not lean with the ground, and what is under it is dark and brown.
		B.M->bTangentSpaceNormal = false;
		auto* Up = Hlsl(B, TEXT("return normalize(float3(Look.xy, 1));"), CMOT_Float3, {{TEXT("Look"), Out}});
		D->Normal.Connect(0, Up);
		D->BaseColor.Connect(0, B.Lerp(B.Vector(TEXT("Shallow"), FLinearColor(0.075f, 0.058f, 0.040f)), B.Vector(TEXT("Depth"), FLinearColor(0.028f, 0.024f, 0.018f)), B.Mask(Out, false, false, true)));
		D->Roughness.Connect(0, B.Lerp(B.Const(0.20f), B.Const(0.07f), B.Mask(Out, false, false, true)));
		D->Specular.Connect(0, B.Const(0.25f));
		D->Opacity.Connect(0, B.Mask(Out, false, false, false, true));
		return;
	}
	if (bShine)
	{
		D->Roughness.Connect(0, B.Mask(Out, true, false));
		D->Specular.Connect(0, B.Const(0.32f));
		D->Opacity.Connect(0, B.Mask(Out, false, true));
		return;
	}
	D->BaseColor.Connect(0, B.Mask(Out, true, true, true));
	D->Opacity.Connect(0, B.Mask(Out, false, false, false, true));
}

#include "AshMagicMaterials.inl"

// The originals' further pictures over the base one: what darkens it, what is added, and shine of the surroundings (AshMaterials.h).
void AddLayers(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.X += 600;
	B.Y = 0;
	auto Layer = [&](const TCHAR* Name) {
		auto* Second = B.New<UMaterialExpressionTextureCoordinate>();
		Second->CoordinateIndex = 1;
		auto* T = B.New<UMaterialExpressionTextureSampleParameter2D>();
		T->ParameterName = Name;
		T->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
		T->Coordinates.Connect(0, B.Lerp(B.New<UMaterialExpressionTextureCoordinate>(), Second, B.Scalar(*(FString(Name) + TEXT("Uv")), 0.f), 0, 0, 0));
		return T;
	};
	UMaterialExpression* Dark = B.Lerp(B.Const(1.f), Layer(TEXT("Dark")), B.Scalar(TEXT("DarkAmount"), 0.f), 0, OutRGB, 0);
	const auto Darker = [&](FExpressionInput& In) { UMaterialExpression* Was = In.Expression; In.Connect(0, B.Bin<UMaterialExpressionMultiply>(Was, Dark)); };
	Darker(D->BaseColor);
	Darker(D->EmissiveColor);
	UMaterialExpression* Lit = D->EmissiveColor.Expression;
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionAdd>(Lit, B.Bin<UMaterialExpressionMultiply>(Layer(TEXT("Glow")), B.Scalar(TEXT("GlowAmount"), 0.f), OutRGB, 0)));
	UMaterialExpression* Mirror = B.Scalar(TEXT("Mirror"), 0.f);
	D->Roughness.Connect(0, B.Lerp(B.Const(1.f), B.Const(0.22f), Mirror, 0, 0, 0));
	D->Metallic.Connect(0, B.Bin<UMaterialExpressionMultiply>(Mirror, B.Const(0.6f)));
	D->Specular.Connect(0, B.Bin<UMaterialExpressionMultiply>(Mirror, B.Const(0.7f)));
}

// A mesh master, an original's or a pack's, whose picture slides and whose points the graphics card moves (AshMoving.h).
void BuildMoving(FBuilder& B, EKind Kind, UTexture* Linear)
{
	const bool bPack = Kind == EKind::MovePackOpaque || Kind == EKind::MovePackMasked || Kind == EKind::MovePackTranslucent;
	if (bPack) BuildPackSurface(B, Kind == EKind::MovePackMasked ? EKind::PackMasked : Kind == EKind::MovePackTranslucent ? EKind::PackTranslucent : EKind::PackOpaque, Linear);
	else BuildMesh(B, Kind == EKind::MoveMasked ? EKind::Masked : Kind == EKind::MoveTranslucent ? EKind::Translucent : EKind::Opaque);
	if (!bPack) AddLayers(B);
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	UMaterialExpression* Bump = D->Normal.Expression;
	B.X += 600;
	B.Y = 0;
	auto* Time = B.New<UMaterialExpressionTime>();
	auto All = [](UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* V) { FCustomInput& I = C->Inputs.AddDefaulted_GetRef(); I.InputName = Name; I.Input.Connect(5, V); };  // 5: all four numbers

	auto* Slide = Hlsl(B, TEXT("float2 Off = frac(Flow.xy * Time);\nif (Flow.w > 0) Off.x += Flow.z * sin(Time * 6.2831853 / Flow.w);\nreturn TC + Off;"), CMOT_Float2,
		{{TEXT("TC"), B.New<UMaterialExpressionTextureCoordinate>()}, {TEXT("Time"), Time}});
	All(Slide, TEXT("Flow"), B.Vector(TEXT("Flow"), FLinearColor(0, 0, 0, 0)));
	for (UMaterialExpression* E : B.M->GetExpressions())
		if (auto* T = Cast<UMaterialExpressionTextureSampleParameter2D>(E); T && T->ParameterName != TEXT("Dark") && T->ParameterName != TEXT("Glow")) T->Coordinates.Connect(0, Slide);

	auto Table = [&](const TCHAR* Name)
	{
		auto* T = B.New<UMaterialExpressionTextureObjectParameter>();
		T->ParameterName = Name;
		T->Texture = Linear;
		T->SamplerType = SAMPLERTYPE_LinearColor;
		return T;
	};
	auto* Column = B.New<UMaterialExpressionTextureCoordinate>();
	Column->CoordinateIndex = 1;
	auto* When = Cast<UMaterialExpressionVectorParameter>(B.Vector(TEXT("When"), FLinearColor(0, 0, 0, 0)));
	When->bUseCustomPrimitiveData = true;
	When->PrimitiveDataIndex = 0;
	UMaterialExpression *Points = B.Scalar(TEXT("Points"), 0.f), *Rows = B.Scalar(TEXT("Rows"), 2.f), *Long = B.Scalar(TEXT("Long"), 1.f);
	const FString Place = TEXT(
		"float Gone = max(0, Time - When.x) / max(Long, 0.01);\n"
		"float Row = When.y + (When.z <= 0 ? 0 : When.w > 0.5 ? fmod(Gone, When.z) : min(Gone, When.z));\n"
		"float2 At = float2((Column.x + 0.5) / max(Points, 1), (Row * (Rows - 1) + 0.5) / Rows);\n");
	auto* FromEye = B.New<UMaterialExpressionWorldPosition>();
	FromEye->WorldPositionShaderOffset = WPT_CameraRelativeNoOffsets;
	UMaterialExpression* Rest = B.Scalar(TEXT("Rest"), 16000.f);
	auto* Move = Hlsl(B, *(TEXT("if (Points < 1) return 0;\n") + Place + TEXT(
		"return TransformLocalVectorToWorld(Parameters, Moves.SampleLevel(MovesSampler, At, 0).xyz) * saturate((Rest - length(FromEye)) / (Rest * 0.2));")), CMOT_Float3,
		{{TEXT("Time"), Time}, {TEXT("Column"), Column}, {TEXT("Points"), Points}, {TEXT("Rows"), Rows}, {TEXT("Long"), Long}, {TEXT("Moves"), Table(TEXT("Moves"))}, {TEXT("Rest"), Rest}, {TEXT("FromEye"), FromEye}});
	All(Move, TEXT("When"), When);
	D->WorldPositionOffset.Connect(0, Move);

	// Which way it faces then, from point to point; a pack's bumps lie on that.
	auto* Up = Hlsl(B, *(TEXT("if (Points < 1 || Turns < 0.5) return Still;\n") + Place + TEXT(
		"return normalize(lerp(Still, normalize(TransformLocalVectorToWorld(Parameters, Normals.SampleLevel(NormalsSampler, At, 0).xyz)), saturate((Rest - length(FromEye)) / (Rest * 0.2))));")), CMOT_Float3,
		{{TEXT("Time"), Time}, {TEXT("Column"), Column}, {TEXT("Points"), Points}, {TEXT("Rows"), Rows}, {TEXT("Long"), Long}, {TEXT("Normals"), Table(TEXT("Normals"))}, {TEXT("Turns"), B.Scalar(TEXT("Turns"), 0.f)},
			{TEXT("Still"), B.New<UMaterialExpressionVertexNormalWS>()}, {TEXT("Rest"), Rest}, {TEXT("FromEye"), FromEye}});
	All(Up, TEXT("When"), When);
	auto* Across = B.New<UMaterialExpressionVertexInterpolator>();
	Across->Input.Connect(0, Up);
	B.M->bTangentSpaceNormal = false;
	if (Bump) D->Normal.Connect(0, Hlsl(B, TEXT("return normalize(Bump.x * Parameters.TangentToWorld[0] + Bump.y * Parameters.TangentToWorld[1] + Bump.z * normalize(Up)) * Parameters.TwoSidedSign;"), CMOT_Float3, {{TEXT("Up"), Across}, {TEXT("Bump"), Bump}}));
	else D->Normal.Connect(0, Hlsl(B, TEXT("return normalize(Up) * Parameters.TwoSidedSign;"), CMOT_Float3, {{TEXT("Up"), Across}}));
	B.M->TwoSided |= Kind == EKind::MoveOpaque || Kind == EKind::MovePackOpaque;  // cloth is seen from behind when it blows
}

// Water thrown up (AshRipples.cpp): drops that fly up and outwards and fall back, and a little spray between them.
void BuildSplash(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Translucent;
	B.M->SetShadingModel(MSM_Unlit);
	B.M->TwoSided = true;
	B.M->bUseTranslucencyVertexFog = false;
	auto Coord = [&B](int32 I) { auto* T = B.New<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; };
	auto *Corner = Coord(0), *A = Coord(1), *S2 = Coord(2);
	auto* Still = B.New<UMaterialExpressionWorldPosition>();
	Still->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
	auto* FromEye = B.New<UMaterialExpressionWorldPosition>();
	FromEye->WorldPositionShaderOffset = WPT_CameraRelativeNoOffsets;
	UMaterialExpression *Age = B.Scalar(TEXT("Age"), 0.f), *Power = B.Scalar(TEXT("Power"), 400.f);
	D->WorldPositionOffset.Connect(0, Hlsl(B, TEXT(
		"float Turn = A.x * 6.2831853;\n"
		"float2 Out = float2(cos(Turn), sin(Turn));\n"
		"bool Spray = S2.y < 0.25;\n"
		"float Up = Power * (Spray ? 0.25 + 0.3 * S2.x : 0.35 + 0.65 * S2.x * S2.x);\n"
		"float Wide = Power * (0.10 + 0.32 * A.y);\n"
		"float T = Age;\n"
		"float3 Rel = float3(Out * (8 + Power * 0.03 + Wide * T), Up * T - 490 * T * T);\n"
		"float3 Way = float3(Out * Wide, Up - 980 * T);\n"
		"float On = Rel.z > -3 ? 1 : 0;\n"
		"float3 Look = normalize(FromEye - Here + At.xyz + Rel);\n"
		"float3 Along = normalize(Way), Side = normalize(cross(Along, Look) + float3(0.001, 0, 0));\n"
		"float Size = (Spray ? 7 + 9 * A.y + 26 * T : 0.7 + 1.5 * A.y) * (0.6 + Power / 900);\n"
		"float3 Off = Spray ? (Side * Corner.x + normalize(cross(Look, Side)) * Corner.y) * Size : Side * Corner.x * Size + Along * Corner.y * (Size + length(Way) * 0.011);\n"
		"return At.xyz + Rel + Off * On - Here;"), CMOT_Float3,
		{{TEXT("Here"), Still}, {TEXT("FromEye"), FromEye}, {TEXT("Corner"), Corner}, {TEXT("A"), A}, {TEXT("S2"), S2}, {TEXT("Age"), Age}, {TEXT("Power"), Power}, {TEXT("At"), B.Vector(TEXT("At"), FLinearColor::Black)}}));
	auto* Look = Hlsl(B, TEXT(
		"float2 C = Corner;\n"
		"float Fade = saturate(1 - Age / (0.35 + Power / 700));\n"
		"if (S2.y < 0.25) return saturate(exp(-dot(C, C) * 4) - 0.02) * 0.16 * Fade * saturate(Age * 12);\n"
		"return exp(-C.x * C.x * 3) * saturate((1 - abs(C.y)) * 2) * 0.55 * sqrt(Fade);"), CMOT_Float1,
		{{TEXT("Corner"), Corner}, {TEXT("S2"), S2}, {TEXT("Age"), Age}, {TEXT("Power"), Power}});
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Vector(TEXT("Colour"), FLinearColor(0.66f, 0.72f, 0.77f)), B.Scalar(TEXT("Bright"), 1.f)));
	D->Opacity.Connect(0, Look);
}

UMaterial* Build(UPackage* Package, FName Name, EKind Kind, UTexture* DefaultArray, UTexture* DefaultIndex, UTexture* LinearArray)
{
	const bool bMoves = Kind >= EKind::MoveOpaque && Kind <= EKind::MovePackTranslucent;
	UMaterial* M = NewObject<UMaterial>(Package, Name, RF_Public | RF_Standalone);
	// Mesh masters also serve skinned actors (creatures, NPCs).
	const bool bGround = Kind == EKind::Terrain || Kind == EKind::PackTerrain || Kind == EKind::MapOver;
	const bool bGrass = Kind == EKind::Grass || Kind == EKind::GrassCut;
	const bool bWeather = Kind == EKind::Fall || Kind == EKind::Dust || Kind == EKind::Cover || Kind == EKind::Shine || Kind == EKind::Splash;
	const bool bSpell = Kind == EKind::Spell || Kind == EKind::SpellMist || Kind == EKind::SpellShell, bOnBodies = Kind == EKind::Glow || Kind == EKind::Veil;
	if (!bGround && !bGrass && !bWeather && !bSpell) M->bUsedWithSkeletalMesh = true;
	// Faces that speak and blink.
	const bool bFace = Kind == EKind::Opaque || Kind == EKind::Masked || Kind == EKind::Translucent || Kind == EKind::PackOpaque || Kind == EKind::PackMasked || Kind == EKind::PackFoliage || Kind == EKind::PackTranslucent || bMoves;
	if (bFace) M->bUsedWithMorphTargets = true;
	// Distant statics are instanced; without the flag the game draws them with the default material.
	if (!bGround && !bWeather && !bSpell && !bOnBodies) M->bUsedWithInstancedStaticMeshes = true;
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
	else if (Kind == EKind::Water) BuildWater(B, DefaultIndex);
	else if (Kind == EKind::Sky) BuildSky(B);
	else if (Kind == EKind::Fall) BuildFall(B);
	else if (Kind == EKind::Spell || Kind == EKind::SpellMist) BuildSpell(B, Kind == EKind::Spell);
	else if (Kind == EKind::SpellShell) BuildSpellShell(B);
	else if (Kind == EKind::Glow) BuildGlow(B, DefaultArray);
	else if (Kind == EKind::Veil) BuildVeil(B);
	else if (Kind == EKind::Dust) BuildDust(B, DefaultArray);
	else if (Kind == EKind::LayerOpaque || Kind == EKind::LayerMasked || Kind == EKind::LayerTranslucent)
	{
		BuildMesh(B, Kind == EKind::LayerOpaque ? EKind::Opaque : Kind == EKind::LayerMasked ? EKind::Masked : EKind::Translucent);
		AddLayers(B);
	}
	else if (bMoves) BuildMoving(B, Kind, DefaultIndex);
	else if (Kind == EKind::Splash) BuildSplash(B);
	else if (Kind == EKind::Cover || Kind == EKind::Shine || Kind == EKind::Puddle) BuildCover(B, DefaultArray, Kind);
	else BuildMesh(B, Kind);
	UMaterialEditingLibrary::LayoutMaterialExpressions(M);
	UMaterialEditingLibrary::RecompileMaterial(M);
	return M;
}
}  // namespace AshMaterials
