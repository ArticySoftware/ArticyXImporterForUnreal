//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "Slate/SArticyImportProgress.h"
#include "ArticyEditorModule.h"
#include "Brushes/SlateColorBrush.h"
#include "EditorStyleSet.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/EngineVersionComparison.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ArticyImportProgressWidget"

namespace
{
	// Palette; the orange is the one of the importer logo.
	const FLinearColor AccentColor = FLinearColor::FromSRGBColor(FColor(247, 148, 29));
	const FLinearColor SuccessColor = FLinearColor::FromSRGBColor(FColor(92, 184, 92));
	const FLinearColor FailureColor = FLinearColor::FromSRGBColor(FColor(229, 83, 75));
	const FLinearColor PrimaryTextColor = FLinearColor::FromSRGBColor(FColor(230, 230, 230));
	const FLinearColor MutedTextColor = FLinearColor::FromSRGBColor(FColor(150, 150, 150));
	const FLinearColor PendingColor = FLinearColor::FromSRGBColor(FColor(105, 105, 105));

	// Plain color brushes look the same on every engine version.
	const FSlateColorBrush CardBrush(FLinearColor(0.f, 0.f, 0.f, 0.35f));
	const FSlateColorBrush BarBackgroundBrush(FLinearColor(1.f, 1.f, 1.f, 0.08f));
	const FSlateColorBrush BarFillBrush(FLinearColor::White);

	/** A small square; the engine's throbber piece is too large for a 16 pixel spinner. */
	struct FSpinnerPieceBrush : public FSlateColorBrush
	{
		FSpinnerPieceBrush()
			: FSlateColorBrush(FLinearColor::White)
		{
			ImageSize = FVector2D(4.f, 4.f);
		}
	};
	const FSpinnerPieceBrush SpinnerPieceBrush;

	// FontAwesome code points.
	const TCHAR GlyphCheckCircle = 0xf058;
	const TCHAR GlyphTimesCircle = 0xf057;
	const TCHAR GlyphMinusCircle = 0xf056;
	const TCHAR GlyphCircleOutline = 0xf10c;
	const TCHAR GlyphCircle = 0xf111;

	FText MakeGlyph(TCHAR Glyph)
	{
		return FText::FromString(FString::Chr(Glyph));
	}

	/** @param Size One of the sizes the editor style provides: 7 to 12, 14, 16 or 18. */
	FSlateFontInfo GetGlyphFont(int32 Size)
	{
		const FName StyleName(*FString::Printf(TEXT("FontAwesome.%d"), Size));
#if ENGINE_MAJOR_VERSION >= 5 && ENGINE_MINOR_VERSION >0
		return FAppStyle::Get().GetFontStyle(StyleName);
#else
		return FEditorStyle::Get().GetFontStyle(StyleName);
#endif
	}

	FSlateFontInfo GetTextFont(const TCHAR* Typeface, int32 Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Typeface, Size);
	}

	const FArticyImportProgress& ImportProgress()
	{
		return FArticyImportProgress::Get();
	}

	TSharedRef<SWidget> MakeProgressBar(TAttribute<TOptional<float>> Percent, TAttribute<FSlateColor> Color, float Height)
	{
		return SNew(SBox)
			.HeightOverride(Height)
			[
				SNew(SProgressBar)
					.BackgroundImage(&BarBackgroundBrush)
					.FillImage(&BarFillBrush)
					.BorderPadding(FVector2D::ZeroVector)
					.FillColorAndOpacity(Color)
					.Percent(Percent)
			];
	}

	/** A stage bar that pulses while the amount of work is unknown, as during the compile. */
	TSharedRef<SWidget> MakeStageProgressBar(EArticyImportStage Stage)
	{
		const auto GetPercent = [Stage]() -> TOptional<float>
		{
			return ImportProgress().GetStage(Stage).GetFraction().Get(1.f);
		};
		const auto GetColor = [Stage]() -> FSlateColor
		{
			if (ImportProgress().GetStage(Stage).GetFraction().IsSet())
			{
				return AccentColor;
			}
			const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds() * 3.0));
			return AccentColor.CopyWithNewOpacity(0.25f + 0.5f * Pulse);
		};

		return MakeProgressBar(
			TAttribute<TOptional<float>>::Create(TAttribute<TOptional<float>>::FGetter::CreateLambda(GetPercent)),
			TAttribute<FSlateColor>::Create(TAttribute<FSlateColor>::FGetter::CreateLambda(GetColor)),
			3.f);
	}

	void OpenTab(const FName& TabId)
	{
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION < 26
		FGlobalTabmanager::Get()->InvokeTab(TabId);
#else
		FGlobalTabmanager::Get()->TryInvokeTab(TabId);
#endif
	}
}

/**
 * Constructs the SArticyImportProgress widget with the specified arguments.
 *
 * @param InArgs The declaration data for constructing the widget.
 */
void SArticyImportProgress::Construct(const FArguments& InArgs)
{
	bCompact = InArgs._Compact;
	ProgressChangedHandle = FArticyImportProgress::Get().OnChanged.AddSP(this, &SArticyImportProgress::OnProgressChanged);

	this->ChildSlot
		[
			bCompact ? BuildCompactLayout() : BuildFullLayout()
		];

	OnProgressChanged();
}

SArticyImportProgress::~SArticyImportProgress()
{
	FArticyImportProgress::Get().OnChanged.Remove(ProgressChangedHandle);
}

TSharedRef<SWidget> SArticyImportProgress::BuildFullLayout()
{
	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildHeader(11)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 10.f, 0.f, 0.f)
		[
			MakeProgressBar(
				TAttribute<TOptional<float>>(this, &SArticyImportProgress::GetOverallPercent),
				TAttribute<FSlateColor>(this, &SArticyImportProgress::GetStateColor),
				6.f)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
				.Visibility_Lambda([]() { return ImportProgress().GetState() == EArticyImportRunState::Failed ? EVisibility::Visible : EVisibility::Collapsed; })
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
						.Font(GetTextFont(TEXT("Regular"), 9))
						.ColorAndOpacity(FailureColor)
						.AutoWrapText(true)
						.Text_Lambda([]() { return ImportProgress().GetFailureReason(); })
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(12.f, 0.f, 0.f, 0.f)
				[
					SNew(SHyperlink)
						.Text(LOCTEXT("ShowOutputLog", "Show Output Log"))
						.OnNavigate_Lambda([]() { OpenTab(FName("OutputLog")); })
				]
		];

	for (int32 i = 0; i < static_cast<int32>(EArticyImportStage::Count); ++i)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.f, i == 0 ? 14.f : 8.f, 0.f, 0.f)
			[
				BuildStageRow(static_cast<EArticyImportStage>(i))
			];
	}

	return SNew(SBorder)
		.BorderImage(&CardBrush)
		.Padding(FMargin(16.f, 14.f))
		[
			Content
		];
}

TSharedRef<SWidget> SArticyImportProgress::BuildCompactLayout()
{
	return SNew(SBox)
		.Padding(FMargin(4.f, 6.f))
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					BuildHeader(10)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 8.f, 0.f, 0.f)
				[
					MakeProgressBar(
						TAttribute<TOptional<float>>(this, &SArticyImportProgress::GetOverallPercent),
						TAttribute<FSlateColor>(this, &SArticyImportProgress::GetStateColor),
						4.f)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(STextBlock)
						.Font(GetTextFont(TEXT("Bold"), 9))
						.ColorAndOpacity(PrimaryTextColor)
						.Text(this, &SArticyImportProgress::GetCurrentStageText)
						.Visibility_Lambda([]() { return ImportProgress().IsRunning() ? EVisibility::Visible : EVisibility::Collapsed; })
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 2.f, 0.f, 0.f)
				[
					SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(STextBlock)
								.Font(GetTextFont(TEXT("Regular"), 9))
								.ColorAndOpacity_Lambda([]() { return FSlateColor(ImportProgress().GetState() == EArticyImportRunState::Failed ? FailureColor : MutedTextColor); })
								.AutoWrapText_Lambda([]() { return !ImportProgress().IsRunning(); })
								.Text(this, &SArticyImportProgress::GetCurrentDetailText)
						]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Right)
				.Padding(0.f, 6.f, 0.f, 0.f)
				[
					SNew(SHyperlink)
						.Text(LOCTEXT("ShowDetails", "Show details"))
						.ToolTipText(LOCTEXT("ShowDetailsTooltip", "Opens the Articy window, which lists every stage of the import."))
						.OnNavigate_Lambda([]() { FArticyEditorModule::Get().OpenArticyWindow(); })
				]
		];
}

TSharedRef<SWidget> SArticyImportProgress::BuildHeader(int32 TitleFontSize)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 8.f, 0.f)
		[
			BuildStatusIcon(
				TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([]() { return ImportProgress().IsRunning(); })),
				TAttribute<FText>(this, &SArticyImportProgress::GetHeaderGlyph),
				TAttribute<FSlateColor>(this, &SArticyImportProgress::GetStateColor),
				18.f, 14)
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
				.Font(GetTextFont(TEXT("Bold"), TitleFontSize))
				.ColorAndOpacity(PrimaryTextColor)
				.Text(this, &SArticyImportProgress::GetTitleText)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(12.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
				.Font(GetTextFont(TEXT("Regular"), 9))
				.ColorAndOpacity(MutedTextColor)
				.Text(this, &SArticyImportProgress::GetTimingText)
		];
}

TSharedRef<SWidget> SArticyImportProgress::BuildStageRow(EArticyImportStage Stage)
{
	const auto IsActive = [Stage]() { return ImportProgress().GetStage(Stage).State == EArticyImportStageState::Active; };

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		.Padding(1.f, 0.f, 10.f, 0.f)
		[
			BuildStatusIcon(
				TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda(IsActive)),
				TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SArticyImportProgress::GetStageGlyph, Stage)),
				TAttribute<FSlateColor>::Create(TAttribute<FSlateColor>::FGetter::CreateSP(this, &SArticyImportProgress::GetStageColor, Stage)),
				16.f, 12)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		[
			SNew(SBox)
				.WidthOverride(130.f)
				[
					SNew(STextBlock)
						.Font_Lambda([IsActive]() { return GetTextFont(IsActive() ? TEXT("Bold") : TEXT("Regular"), 10); })
						.ColorAndOpacity(this, &SArticyImportProgress::GetStageNameColor, Stage)
						.Text(FArticyImportProgress::GetStageName(Stage))
				]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Top)
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(STextBlock)
								.Font(GetTextFont(TEXT("Regular"), 9))
								.ColorAndOpacity(MutedTextColor)
								.Text(this, &SArticyImportProgress::GetStageDetail, Stage)
						]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 4.f, 0.f, 0.f)
				[
					SNew(SBox)
						.Visibility_Lambda([IsActive]() { return IsActive() ? EVisibility::Visible : EVisibility::Collapsed; })
						[
							MakeStageProgressBar(Stage)
						]
				]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		.Padding(12.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
				.Font(GetTextFont(TEXT("Regular"), 9))
				.ColorAndOpacity(MutedTextColor)
				.Text(this, &SArticyImportProgress::GetStageDuration, Stage)
		];
}

TSharedRef<SWidget> SArticyImportProgress::BuildStatusIcon(TAttribute<bool> IsActive, TAttribute<FText> Glyph, TAttribute<FSlateColor> Color, float Size, int32 GlyphSize)
{
	const auto GetVisibility = [IsActive](bool bThrobber)
	{
		return IsActive.Get() == bThrobber ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
	};

	return SNew(SBox)
		.WidthOverride(Size)
		.HeightOverride(Size)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SOverlay)
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
						.Font(GetGlyphFont(GlyphSize))
						.ColorAndOpacity(Color)
						.Text(Glyph)
						.Visibility_Lambda([GetVisibility]() { return GetVisibility(false); })
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					// The border tints the throbber, whose own color argument is not available on every engine.
					SNew(SBorder)
						.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
						.Padding(0.f)
						.ColorAndOpacity(AccentColor)
						.Visibility_Lambda([GetVisibility]() { return GetVisibility(true); })
						[
							SNew(SCircularThrobber)
								.PieceImage(&SpinnerPieceBrush)
								.Radius(Size * 0.5f - 1.f)
								.NumPieces(8)
								.Period(1.f)
						]
				]
		];
}

void SArticyImportProgress::OnProgressChanged()
{
	if (FArticyImportProgress::Get().IsRunning() && !bRefreshTimerActive)
	{
		bRefreshTimerActive = true;
		RegisterActiveTimer(0.05f, FWidgetActiveTimerDelegate::CreateSP(this, &SArticyImportProgress::OnRefreshTimer));
	}

	// Changes arrive in the middle of blocking work, where nothing else repaints the window.
	if (!bCompact && FSlateApplication::IsInitialized())
	{
		const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
		if (Window.IsValid())
		{
			FSlateApplication::Get().ForceRedrawWindow(Window.ToSharedRef());
		}
	}
}

EActiveTimerReturnType SArticyImportProgress::OnRefreshTimer(double InCurrentTime, float InDeltaTime)
{
	if (FArticyImportProgress::Get().IsRunning())
	{
		return EActiveTimerReturnType::Continue;
	}

	bRefreshTimerActive = false;
	return EActiveTimerReturnType::Stop;
}

FText SArticyImportProgress::GetTitleText() const
{
	const FText Kind = FArticyImportProgress::GetKindName(ImportProgress().GetKind());
	switch (ImportProgress().GetState())
	{
	case EArticyImportRunState::Running: return FText::Format(LOCTEXT("TitleRunning", "{0} in progress"), Kind);
	case EArticyImportRunState::Succeeded: return FText::Format(LOCTEXT("TitleSucceeded", "{0} finished"), Kind);
	case EArticyImportRunState::Failed: return FText::Format(LOCTEXT("TitleFailed", "{0} failed"), Kind);
	default: return LOCTEXT("TitleIdle", "Ready to import");
	}
}

FText SArticyImportProgress::GetTimingText() const
{
	const FText Elapsed = FArticyImportProgress::FormatDuration(ImportProgress().GetElapsedSeconds());
	switch (ImportProgress().GetState())
	{
	case EArticyImportRunState::Running:
	{
		int32 Step = 0;
		int32 NumSteps = 0;
		ImportProgress().GetStepNumbers(Step, NumSteps);
		return FText::Format(LOCTEXT("TimingRunning", "Step {0} of {1}  ·  {2}"), FText::AsNumber(FMath::Max(1, Step)), FText::AsNumber(NumSteps), Elapsed);
	}
	case EArticyImportRunState::Succeeded:
	case EArticyImportRunState::Failed:
		return FText::Format(LOCTEXT("TimingDone", "{0}  ·  {1}"), Elapsed, FText::FromString(ImportProgress().GetFinishTime().ToString(TEXT("%H:%M:%S"))));
	default:
		return LOCTEXT("TimingIdle", "The progress of the next import is shown here");
	}
}

FText SArticyImportProgress::GetHeaderGlyph() const
{
	switch (ImportProgress().GetState())
	{
	case EArticyImportRunState::Succeeded: return MakeGlyph(GlyphCheckCircle);
	case EArticyImportRunState::Failed: return MakeGlyph(GlyphTimesCircle);
	default: return MakeGlyph(GlyphCircleOutline);
	}
}

FSlateColor SArticyImportProgress::GetStateColor() const
{
	switch (ImportProgress().GetState())
	{
	case EArticyImportRunState::Running: return AccentColor;
	case EArticyImportRunState::Succeeded: return SuccessColor;
	case EArticyImportRunState::Failed: return FailureColor;
	default: return PendingColor;
	}
}

FText SArticyImportProgress::GetCurrentStageText() const
{
	const EArticyImportStage Stage = ImportProgress().GetCurrentStage();
	if (Stage == EArticyImportStage::Count)
	{
		return FText::GetEmpty();
	}
	return FArticyImportProgress::GetStageName(Stage);
}

FText SArticyImportProgress::GetCurrentDetailText() const
{
	switch (ImportProgress().GetState())
	{
	case EArticyImportRunState::Running:
	{
		const EArticyImportStage Stage = ImportProgress().GetCurrentStage();
		return Stage == EArticyImportStage::Count ? LOCTEXT("DetailStarting", "Starting…") : GetStageDetail(Stage);
	}
	case EArticyImportRunState::Succeeded:
	{
		// The asset stage carries the most telling result.
		const FText& Summary = ImportProgress().GetStage(EArticyImportStage::GenerateAssets).Summary;
		return Summary.IsEmpty() ? LOCTEXT("DetailSucceeded", "The articy:draft data is up to date.") : Summary;
	}
	case EArticyImportRunState::Failed:
		return ImportProgress().GetFailureReason();
	default:
		return FText::GetEmpty();
	}
}

TOptional<float> SArticyImportProgress::GetOverallPercent() const
{
	// A failed import keeps a full bar in the failure color.
	if (ImportProgress().GetState() == EArticyImportRunState::Failed)
	{
		return 1.f;
	}
	return ImportProgress().GetOverallFraction();
}

FText SArticyImportProgress::GetStageGlyph(EArticyImportStage Stage) const
{
	switch (ImportProgress().GetStage(Stage).State)
	{
	case EArticyImportStageState::Completed: return MakeGlyph(GlyphCheckCircle);
	case EArticyImportStageState::Skipped: return MakeGlyph(GlyphMinusCircle);
	case EArticyImportStageState::Failed: return MakeGlyph(GlyphTimesCircle);
	case EArticyImportStageState::Active: return MakeGlyph(GlyphCircle);
	default: return MakeGlyph(GlyphCircleOutline);
	}
}

FSlateColor SArticyImportProgress::GetStageColor(EArticyImportStage Stage) const
{
	switch (ImportProgress().GetStage(Stage).State)
	{
	case EArticyImportStageState::Completed: return SuccessColor;
	case EArticyImportStageState::Failed: return FailureColor;
	case EArticyImportStageState::Active: return AccentColor;
	default: return PendingColor;
	}
}

FSlateColor SArticyImportProgress::GetStageNameColor(EArticyImportStage Stage) const
{
	switch (ImportProgress().GetStage(Stage).State)
	{
	case EArticyImportStageState::Pending:
	case EArticyImportStageState::Skipped:
		return MutedTextColor;
	default:
		return PrimaryTextColor;
	}
}

FText SArticyImportProgress::GetStageDetail(EArticyImportStage Stage) const
{
	const FArticyImportStageInfo& Info = ImportProgress().GetStage(Stage);
	switch (Info.State)
	{
	case EArticyImportStageState::Active:
		return Info.Activity.IsEmpty() ? LOCTEXT("StageWorking", "Working…") : Info.Activity;
	case EArticyImportStageState::Completed:
		return Info.Summary;
	case EArticyImportStageState::Skipped:
		return Info.Summary.IsEmpty() ? LOCTEXT("StageSkipped", "Not needed") : Info.Summary;
	case EArticyImportStageState::Failed:
		return LOCTEXT("StageFailed", "Failed");
	default:
		return FText::GetEmpty();
	}
}

FText SArticyImportProgress::GetStageDuration(EArticyImportStage Stage) const
{
	const FArticyImportStageInfo& Info = ImportProgress().GetStage(Stage);
	if (Info.StartTime <= 0.0)
	{
		return FText::GetEmpty();
	}
	return FArticyImportProgress::FormatDuration(Info.GetDuration());
}

#undef LOCTEXT_NAMESPACE
