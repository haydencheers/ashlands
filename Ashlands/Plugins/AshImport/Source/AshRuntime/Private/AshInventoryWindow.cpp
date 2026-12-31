#include "AshInventoryWindow.h"
#include "AshAssets.h"
#include "AshData.h"
#include "AshGamepad.h"
#include "AshTone.h"

#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#include "ash/text/Book.h"
#include "ash/text/FontFile.h"
#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshBook, Log, All);

namespace
{
const FLinearColor InvText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor InvButton(0.22f, 0.17f, 0.11f, 1.f);
const FLinearColor BookInk(0.06f, 0.04f, 0.02f, 1.f);
constexpr float kBookPage = 440.f, kBookHigh = 490.f, kBookGap = 60.f;  // a page of a book
constexpr float kScrollWide = 472.f;  // beside the bar
constexpr float kPictureScale = 1.3f;                                  // the original's pages were smaller

TSharedRef<STextBlock> InvLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 14)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(Colour);
}

float Larger(const ash::text::Style& S) { return 1.f + (FMath::Clamp(S.size, 1, 6) - 3) * 0.17f; }  // 3 is the usual size
FSlateFontInfo BookFont(const ash::text::Style& S) { return FCoreStyle::GetDefaultFontStyle(S.bold ? "Bold" : "Regular", FMath::RoundToInt32(15.f * Larger(S))); }
float DotSize(const ash::text::Style& S) { return 1.5f * Larger(S); }  // of a dot of the Daedric font
FString BookWords(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
}  // namespace

// What is written, laid out, and what it is drawn with.
struct FAshBookSheet
{
	std::vector<ash::text::Line> Lines;
	std::vector<std::pair<size_t, size_t>> Pages;
	TMap<FString, TSharedPtr<FSlateBrush>> Pictures;  // by the name in the book; null when there is none
	ash::text::FontFile Daedric;
	bool bDaedric = false;
	TStrongObjectPtr<UTexture2D> Letters;
	TMap<uint8, TSharedPtr<FSlateBrush>> Glyphs;

	void LoadDaedric(const ash::vfs::FileSystem& Files)
	{
		std::vector<uint8_t> Bytes;
		std::string Err;
		ash::image::Image Img;
		if (!Files.read("fonts/daedric_font.fnt", Bytes, Err) || !ash::text::readFont(Bytes, Daedric, Err)
			|| !Files.read("fonts/" + Daedric.picture + ".tex", Bytes, Err) || !ash::text::readFontPicture(Bytes, Img, Err))
		{
			UE_LOG(LogAshBook, Warning, TEXT("No Daedric letters: %s"), *BookWords(Err));
			return;
		}
		bDaedric = true;
		if (!FApp::CanEverRender()) return;
		UTexture2D* T = UTexture2D::CreateTransient(int32(Img.width), int32(Img.height), PF_R8G8B8A8);
		if (!T) return;
		void* To = T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(To, Img.rgba.data(), Img.rgba.size());
		T->GetPlatformData()->Mips[0].BulkData.Unlock();
		T->SRGB = false;
		T->UpdateResource();
		Letters.Reset(T);
		for (int32 I = 0; I < 256; ++I)
			if (const ash::text::Glyph& G = Daedric.glyphs[I]; G.drawn())
			{
				const TSharedPtr<FSlateBrush> B = MakeShared<FSlateBrush>();
				B->SetResourceObject(T);
				B->ImageSize = FVector2D(G.width, G.height);
				B->SetUVRegion(FBox2f(FVector2f(G.left, G.top), FVector2f(G.right, G.bottom)));
				Glyphs.Add(uint8(I), B);
			}
	}

	void Read(UGameInstance* GI, const FString& Markup, float Width, float High)
	{
		std::vector<ash::text::Piece> Pieces = ash::text::parseBook(TCHAR_TO_UTF8(*Markup));
		const UAshDataSubsystem* Data = GI ? GI->GetSubsystem<UAshDataSubsystem>() : nullptr;
		UAshAssetSubsystem* Assets = GI ? GI->GetSubsystem<UAshAssetSubsystem>() : nullptr;
		for (const ash::text::Piece& P : Pieces)
		{
			if (P.kind == ash::text::Piece::Kind::Words && P.style.daedric && !bDaedric && Data) LoadDaedric(Data->Files());
			if (P.kind != ash::text::Piece::Kind::Picture || Pictures.Contains(BookWords(P.text))) continue;
			TSharedPtr<FSlateBrush>& B = Pictures.Add(BookWords(P.text));
			UTexture2D* T = Assets ? Assets->BookArt(P.text, int32(P.width), int32(P.height)) : nullptr;
			if (!T) continue;
			B = MakeShared<FSlateBrush>();
			B->SetResourceObject(T);
			B->ImageSize = FVector2D(T->GetSizeX(), T->GetSizeY());
		}
		// One the game never had (Adren's note) leaves no hole.
		std::erase_if(Pieces, [this](const ash::text::Piece& P) { return P.kind == ash::text::Piece::Kind::Picture && !Pictures.FindRef(BookWords(P.text)); });
		const TSharedRef<FSlateFontMeasure> Font = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		ash::text::Measure M;
		// Without graphics (tests) no font has a size: about what it would be.
		const bool bBlind = Font->GetMaxCharacterHeight(BookFont({})) <= 0 || Font->Measure(TEXT("abc"), BookFont({})).X <= 0.0;
		M.width = [this, Font, bBlind](const std::string& S, const ash::text::Style& St)
		{
			if (St.daedric && bDaedric) return Daedric.width(S) * DotSize(St);
			return bBlind ? BookWords(S).Len() * 9.5f * Larger(St) : float(Font->Measure(BookWords(S), BookFont(St)).X);
		};
		M.height = [Font, bBlind](const ash::text::Style& St)
		{
			return FMath::Max(bBlind ? 24.f * Larger(St) : float(Font->GetMaxCharacterHeight(BookFont(St))), St.daedric ? 18.f * DotSize(St) : 0.f);
		};
		Lines = ash::text::layOut(Pieces, Width, High > 0.f ? High : 600.f, kPictureScale, M);
		if (High > 0.f) Pages = ash::text::pages(Lines, High);
		else Pages = {{0, Lines.size()}};
		if (Pages.empty()) Pages.push_back({0, 0});
	}

	float HighOf(int32 Page) const
	{
		float Sum = 0.f;
		if (Page < int32(Pages.size())) for (size_t I = Pages[Page].first; I < Pages[Page].second; ++I) Sum += Lines[I].height;
		return Sum;
	}
};

namespace
{
// One page.
class SAshBookPage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshBookPage) {}
		SLATE_ARGUMENT(TSharedPtr<FAshBookSheet>, Sheet)
		SLATE_ARGUMENT(TFunction<int32()>, Which)
		SLATE_ARGUMENT(FVector2D, Size)
	SLATE_END_ARGS()
	void Construct(const FArguments& A) { Sheet = A._Sheet; Which = A._Which; Size = A._Size; }
	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const int32 Page = Which();
		if (!Sheet || Page < 0 || Page >= int32(Sheet->Pages.size())) return Layer;
		const auto Place = [&](float X, float Y, float W, float H) { return G.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))); };
		float Y = 0.f;
		for (size_t I = Sheet->Pages[Page].first; I < Sheet->Pages[Page].second; ++I)
		{
			const ash::text::Line& L = Sheet->Lines[I];
			if (!L.picture.empty())
				if (const TSharedPtr<FSlateBrush>* B = Sheet->Pictures.Find(BookWords(L.picture)); B && *B)
					FSlateDrawElement::MakeBox(Out, Layer, Place(L.pictureX, Y, L.pictureWidth, L.height), B->Get());
			for (const ash::text::Run& R : L.runs)
			{
				const FLinearColor Ink = R.style.colour ? FLinearColor::FromSRGBColor(FColor(uint8(R.style.colour >> 16), uint8(R.style.colour >> 8), uint8(R.style.colour))) : BookInk;
				if (!R.style.daedric || !Sheet->bDaedric)
				{
					const FSlateFontInfo Font = BookFont(R.style);
					const float High = float(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->GetMaxCharacterHeight(Font));
					FSlateDrawElement::MakeText(Out, Layer + 1, Place(R.x, Y + L.height - High, R.width + 4.f, High), BookWords(R.text), Font, ESlateDrawEffect::None, Ink);
					continue;
				}
				const float Dot = DotSize(R.style);
				float X = R.x;
				for (const char C : R.text)
				{
					const ash::text::Glyph& Gl = Sheet->Daedric.glyphs[uint8(C)];
					if (const TSharedPtr<FSlateBrush>* B = Sheet->Glyphs.Find(uint8(C)))
						FSlateDrawElement::MakeBox(Out, Layer + 1, Place(X, Y + L.height - 17.f * Dot, Gl.width * Dot, Gl.height * Dot), B->Get(), ESlateDrawEffect::None, Ink);
					X += Gl.advance * Dot;
				}
			}
			Y += L.height;
		}
		return Layer + 1;
	}

private:
	TSharedPtr<FAshBookSheet> Sheet;
	TFunction<int32()> Which;
	FVector2D Size = FVector2D::ZeroVector;
};
}  // namespace

void SAshBookWindow::Construct(const FArguments& InArgs)
{
	OnTake = InArgs._OnTake;
	OnClose = InArgs._OnClose;
	bCanTake = InArgs._CanTake;
	TakeText = InArgs._TakeText.IsEmpty() ? FString(TEXT("Take")) : InArgs._TakeText;
	bScroll = InArgs._Scroll;
	Title = InArgs._Title;
	Sheet = MakeShared<FAshBookSheet>();
	Sheet->Read(InArgs._Game, InArgs._Markup, bScroll ? kScrollWide : kBookPage, bScroll ? 0.f : kBookHigh);
	// Paper colours: a scroll is lighter and narrower than a book page.
	const FLinearColor Paper = bScroll ? FLinearColor(0.62f, 0.52f, 0.36f, 1.f) : FLinearColor(0.5f, 0.41f, 0.28f, 1.f);
	const bool bPad = AshPad::Active(), bTurns = Pages() > 2;
	auto Button = [](const FString& Text, bool bFocus, TFunction<void()> Do)
	{
		return SNew(SButton).IsFocusable(bFocus).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([Do]() { Do(); return FReply::Handled(); })
			[SNew(SBox).MinDesiredWidth(80.f).HAlign(HAlign_Center)[InvLabel(Text, InvText)]];
	};
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	if (bTurns)
	{
		// For the mouse: the controller has its own buttons for it, and A stays with Take and Close.
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[Button(bPad ? TEXT("Back  (LB)") : TEXT("Back"), false, [this]() { Turn(-1); })];
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 14, 0)[Button(bPad ? TEXT("Next  (RB)") : TEXT("Next"), false, [this]() { Turn(1); })];
		Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(BookInk)
			.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("Pages %d-%d of %d"), Open + 1, FMath::Min(Open + 2, Pages()), Pages())); })
		];
	}
	Buttons->AddSlot().FillWidth(1.f)[SNullWidget::NullWidget];
	if (bCanTake) Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[Button(bPad ? TakeText + TEXT("  (X)") : TakeText, true, [this]() { OnTake.ExecuteIfBound(); })];
	Buttons->AddSlot().AutoWidth()[Button(bPad ? TEXT("Close  (B)") : TEXT("Close"), true, [this]() { OnClose.ExecuteIfBound(); })];

	TSharedPtr<SWidget> Inside;
	if (bScroll)
		Inside = SAssignNew(Box, SScrollBox) + SScrollBox::Slot()[SNew(SAshBookPage).Sheet(Sheet).Which([]() { return 0; }).Size(FVector2D(kScrollWide, Sheet->HighOf(0) + 4.f))];
	else
		Inside = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SAshBookPage).Sheet(Sheet).Which([this]() { return Open; }).Size(FVector2D(kBookPage, kBookHigh))]
			+ SHorizontalBox::Slot().AutoWidth().HAlign(HAlign_Center)
			[SNew(SBox).WidthOverride(kBookGap).HAlign(HAlign_Center)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.2f, 0.15f, 0.09f, 0.5f)).Padding(FMargin(1.f, 0.f))]]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SAshBookPage).Sheet(Sheet).Which([this]() { return Open + 1; }).Size(FVector2D(kBookPage, kBookHigh))];
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(bScroll ? 560.f : kBookPage * 2 + kBookGap + 68.f).HeightOverride(640.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Paper).Padding(FMargin(34.f, 26.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[InvLabel(Title, BookInk, 19)]
				+ SVerticalBox::Slot().FillHeight(1.f)[Inside.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, InArgs._Effects.IsEmpty() ? 0 : 10, 0, 0)[InArgs._Effects.IsEmpty() ? SNullWidget::NullWidget : InvLabel(InArgs._Effects, BookInk, 15)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[Buttons]
			]
		]
	];
}

int32 SAshBookWindow::Pages() const { return int32(Sheet->Pages.size()); }

void SAshBookWindow::Turn(int32 Way)
{
	if (bScroll) return;
	const int32 To = Open + 2 * Way;
	if (To < 0 || To >= Pages()) return;
	Open = To;
	AshTone::Play(nullptr, Open / 2 % 2 ? TEXT("book page") : TEXT("book page2"));
}

int32 SAshBookWindow::Pictures() const
{
	int32 N = 0;
	for (const ash::text::Line& L : Sheet->Lines) N += !L.picture.empty() && Sheet->Pictures.FindRef(BookWords(L.picture)) ? 1 : 0;
	return N;
}

int32 SAshBookWindow::PicturesMissing() const
{
	int32 N = 0;
	for (const auto& [Name, Brush] : Sheet->Pictures) N += Brush ? 0 : 1;
	return N;
}

int32 SAshBookWindow::Letters() const
{
	int32 N = 0;
	for (const ash::text::Line& L : Sheet->Lines)
		for (const ash::text::Run& R : L.runs)
			if (R.style.daedric && Sheet->bDaedric)
				for (const char C : R.text) N += Sheet->Daedric.glyphs[uint8(C)].drawn() ? 1 : 0;
	return N;
}

FString SAshBookWindow::Shown() const
{
	FString Out;
	for (int32 Page = Open; Page < FMath::Min(Open + 2, Pages()); ++Page)
		for (size_t I = Sheet->Pages[Page].first; I < Sheet->Pages[Page].second; ++I)
		{
			for (const ash::text::Run& R : Sheet->Lines[I].runs) Out += BookWords(R.text);
			Out += TEXT(" ");
		}
	return Out;
}

FReply SAshBookWindow::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	const bool bBack = K == EKeys::Left || K == EKeys::Q || K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left;
	const bool bOn = K == EKeys::Right || K == EKeys::F || K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right;
	if ((!bBack && !bOn) || bScroll || Pages() <= 2) return FReply::Unhandled();
	Turn(bOn ? 1 : -1);
	return FReply::Handled();
}

FReply SAshBookWindow::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	Turn(Event.GetWheelDelta() < 0 ? 1 : -1);
	return FReply::Handled();
}

FReply SAshBookWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::Escape || Key.GetKey() == EKeys::Tab || Key.GetKey() == EKeys::I) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::E || Key.GetKey() == EKeys::Enter) { (bCanTake ? OnTake : OnClose).ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
