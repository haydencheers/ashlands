// The masters of magic, for AshMaterials.cpp alone (AshMaterials.h, "Magic").

UMaterialExpression* Own(FBuilder& B, const TCHAR* Name, int32 Index, float Default)
{
	auto* E = CastChecked<UMaterialExpressionScalarParameter>(B.Scalar(Name, Default));
	E->bUseCustomPrimitiveData = true;
	E->PrimitiveDataIndex = uint8(Index);
	return E;
}

// Nothing right before the eye, and no straight cut where it meets a wall.
UMaterialExpression* Airy(FBuilder& B)
{
	return Hlsl(B, TEXT("return saturate((Here - 25) / 60) * (Softness > 0 ? saturate((Behind - Here) / Softness) : 1);"), CMOT_Float1,
		{{TEXT("Behind"), B.New<UMaterialExpressionSceneDepth>()}, {TEXT("Here"), B.New<UMaterialExpressionPixelDepth>()}, {TEXT("Softness"), B.Scalar(TEXT("Softness"), 8.f)}});
}

UMaterialExpressionTextureSampleParameter2D* Picture(FBuilder& B)
{
	auto* Tex = B.New<UMaterialExpressionTextureSampleParameter2D>();
	Tex->ParameterName = TEXT("BaseTexture");
	Tex->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	return Tex;
}

// Texture coordinates: 0 the corner, 1 birth and life, 2 size and growing, 3 fading and chance, 4 and 5.x the speed.
void BuildSpell(FBuilder& B, bool bAdds)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = bAdds ? BLEND_Additive : BLEND_Translucent;
	B.M->SetShadingModel(MSM_Unlit);  // magic lights itself
	B.M->TwoSided = true;
	auto Coord = [&B](int32 I) { auto* T = B.New<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; };
	auto* Corner = Coord(0);
	auto* Born = Coord(1);
	auto* Grows = Coord(2);
	auto* Fades = Coord(3);
	auto* Fast = Coord(4);
	auto* Fast2 = Coord(5);
	auto* Time = B.New<UMaterialExpressionTime>();
	UMaterialExpression* Start = Own(B, TEXT("Start"), 0, 0.f);
	UMaterialExpression* Loop = Own(B, TEXT("Loop"), 1, 1.f);
	UMaterialExpression* End = Own(B, TEXT("End"), 2, 1e9f);
	// How far through its life a mote is, -1 for one not alive.
	UMaterialExpression* Age = Hlsl(B, TEXT(
		"float Gone = Time - Start - Born.x, Round = max(Loop, 0.05), K = floor(Gone / Round), T = Gone - K * Round;\n"
		"return K >= 0 && Born.x + K * Round < End && T < Born.y ? T / Born.y : -1;"), CMOT_Float1,
		{{TEXT("Time"), Time}, {TEXT("Start"), Start}, {TEXT("Loop"), Loop}, {TEXT("End"), End}, {TEXT("Born"), Born}});
	auto* Way = B.New<UMaterialExpressionAppendVector>();
	Way->A.Connect(0, Own(B, TEXT("DriftX"), 4, 0.f));
	Way->B.Connect(0, Own(B, TEXT("DriftY"), 5, 0.f));
	auto* Drift = B.New<UMaterialExpressionAppendVector>();
	Drift->A.Connect(0, Way);
	Drift->B.Connect(0, Own(B, TEXT("DriftZ"), 6, 0.f));
	D->WorldPositionOffset.Connect(0, Hlsl(B, TEXT(
		"float2 C = Corner * 2 - 1;\n"
		"float Scale = length(TransformLocalVectorToWorld(Parameters, float3(0, 0, 1)));\n"
		"float3 Built = TransformLocalVectorToWorld(Parameters, float3(C.x, 0, -C.y) * Grows.x);\n"
		"if (Age < 0) return -Built;\n"
		"float T = Age * Born.y, Spin = Fades.y * 6.2831853 + T * (frac(Fades.y * 7.13) - 0.5) * 2.4;\n"
		"float2 R = float2(C.x * cos(Spin) - C.y * sin(Spin), C.x * sin(Spin) + C.y * cos(Spin));\n"
		"float Grown = (Grows.y > 0 ? saturate(T / Grows.y) : 1) * (Fades.x > 0 ? saturate((Born.y - T) / Fades.x) : 1);\n"
		"float3 Moved = TransformLocalVectorToWorld(Parameters, float3(Fast, Fast2.x) * T + Pull.xyz * (0.5 * T * T)) - Drift * T;\n"
		"return Moved - Built + (ResolvedView.ViewRight * R.x - ResolvedView.ViewUp * R.y) * Grows.x * Grown * Scale;"),
		CMOT_Float3, {{TEXT("Corner"), Corner}, {TEXT("Born"), Born}, {TEXT("Grows"), Grows}, {TEXT("Fades"), Fades}, {TEXT("Fast"), Fast}, {TEXT("Fast2"), Fast2}, {TEXT("Age"), Age},
			{TEXT("Pull"), B.Vector(TEXT("Pull"), FLinearColor(0, 0, 0, 0))}, {TEXT("Drift"), Drift}}));
	auto* Then = B.New<UMaterialExpressionVertexInterpolator>();
	Then->Input.Connect(0, Age);
	auto* Tex = Picture(B);
	auto Colour = [&](bool bAlpha) {
		auto* C = Hlsl(B, bAlpha ? TEXT("float A = saturate(Then) * 3;\nreturn A < 1 ? lerp(C.x, C.y, A) : A < 2 ? lerp(C.y, C.z, A - 1) : lerp(C.z, C.w, A - 2);")
			: TEXT("float A = saturate(Then) * 3;\nreturn A < 1 ? lerp(C0.rgb, C1.rgb, A) : A < 2 ? lerp(C1.rgb, C2.rgb, A - 1) : lerp(C2.rgb, C3.rgb, A - 2);"),
			bAlpha ? CMOT_Float1 : CMOT_Float3, {{TEXT("Then"), Then}});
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
	UMaterialExpression* A = B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Colour(true), OutA, 0), B.Bin<UMaterialExpressionMultiply>(Airy(B), Own(B, TEXT("Strength"), 3, 1.f)));
	D->Opacity.Connect(0, Hlsl(B, TEXT("return saturate(A);"), CMOT_Float1, {{TEXT("A"), A}}));
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, Colour(false), OutRGB, 0), B.Scalar(TEXT("Bright"), 1.f)));
}

void BuildSpellShell(FBuilder& B)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Additive;
	B.M->SetShadingModel(MSM_Unlit);
	B.M->TwoSided = true;
	auto* Slide = B.New<UMaterialExpressionAppendVector>();
	Slide->A.Connect(0, Own(B, TEXT("SlideU"), 1, 0.f));
	Slide->B.Connect(0, Own(B, TEXT("SlideV"), 2, 0.f));
	auto* Tex = Picture(B);
	Tex->Coordinates.Connect(0, B.Bin<UMaterialExpressionAdd>(B.New<UMaterialExpressionTextureCoordinate>(), Slide));
	D->EmissiveColor.Connect(0, B.Bin<UMaterialExpressionMultiply>(B.Bin<UMaterialExpressionMultiply>(Tex, B.Vector(TEXT("Colour"), FLinearColor::White), OutRGB, OutRGB), B.Scalar(TEXT("Bright"), 1.f)));
	D->Opacity.Connect(0, B.Bin<UMaterialExpressionMultiply>(Tex, B.Bin<UMaterialExpressionMultiply>(Airy(B), Own(B, TEXT("Strength"), 0, 1.f)), OutA, 0));
}

// Light that wanders over a thing: two layers of smooth noise drift through each other, and shine where they meet.
void BuildGlow(FBuilder& B, UTexture* Swirl)
{
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	B.M->BlendMode = BLEND_Additive;
	B.M->SetShadingModel(MSM_Unlit);
	auto* Air = B.New<UMaterialExpressionTextureObject>();
	Air->Texture = Swirl;
	Air->SamplerType = SAMPLERTYPE_LinearColor;
	UMaterialExpression* Off = B.Bin<UMaterialExpressionSubtract>(B.New<UMaterialExpressionWorldPosition>(), B.New<UMaterialExpressionObjectPositionWS>());
	UMaterialExpression* Out = Hlsl(B, TEXT(
		"float3 P = Off / Grain;\n"
		"float One = Air.SampleLevel(AirSampler, P + float3(0.03, 0.05, -0.11) * Time, 0).r;\n"
		"float Two = Air.SampleLevel(AirSampler, P * 1.9 + float3(-0.07, 0.04, 0.06) * Time + 0.37, 0).g;\n"
		"float Band = pow(saturate(1 - abs(One + Two - 1) * 5), 2);\n"
		"float Rim = pow(1 - saturate(dot(normalize(N), V)), 2.5);\n"
		"return Colour.rgb * Strength * (Band * 0.8 + Rim * (0.25 + 0.5 * One));"), CMOT_Float3,
		{{TEXT("Off"), Off}, {TEXT("Grain"), B.Scalar(TEXT("Grain"), 70.f)}, {TEXT("Air"), Air}, {TEXT("Time"), B.New<UMaterialExpressionTime>()}, {TEXT("N"), B.New<UMaterialExpressionVertexNormalWS>()},
			{TEXT("V"), B.New<UMaterialExpressionCameraVectorWS>()}, {TEXT("Colour"), B.Vector(TEXT("Colour"), FLinearColor::White)}, {TEXT("Strength"), B.Scalar(TEXT("Strength"), 0.5f)}});
	D->EmissiveColor.Connect(0, Out);
	D->Opacity.Connect(0, B.Const(1.f));
}

// The mesh master with a share of its points left out, other ones each frame, so that it is seen through without sorting.
void BuildVeil(FBuilder& B)
{
	BuildMesh(B, EKind::Masked);
	UMaterialEditorOnlyData* D = B.M->GetEditorOnlyData();
	UMaterialExpression* Old = D->OpacityMask.Expression;
	D->OpacityMask.Connect(0, Hlsl(B, TEXT(
		"float2 P = Parameters.SvPosition.xy + 5.588238 * float(ResolvedView.StateFrameIndexMod8);\n"
		"float Dice = frac(52.9829189 * frac(dot(P, float2(0.06711056, 0.00583715))));\n"
		"return Old >= 0.5 && Share > Dice ? 1 : 0;"), CMOT_Float1, {{TEXT("Old"), Old}, {TEXT("Share"), Own(B, TEXT("Share"), 7, 1.f)}}));
}
