//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#pragma once

#include "CoreMinimal.h"
#include "ArticyImportProgress.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/**
 * SArticyImportProgress displays the stages and progress tracked by FArticyImportProgress.
 */
class ARTICYEDITOR_API SArticyImportProgress : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SArticyImportProgress)
		: _Compact(false)
	{}

		/** Compact shows only the current stage, as used by the import notification. */
		SLATE_ARGUMENT(bool, Compact)

	SLATE_END_ARGS()

	/**
	 * Construct this widget
	 *
	 * @param	InArgs	The declaration data for this widget
	 */
	void Construct(const FArguments& InArgs);

	virtual ~SArticyImportProgress() override;

private:
	/** Builds the layout listing every stage. */
	TSharedRef<SWidget> BuildFullLayout();
	/** Builds the layout used inside the notification. */
	TSharedRef<SWidget> BuildCompactLayout();
	/** Builds the status icon, title and timing shown at the top. */
	TSharedRef<SWidget> BuildHeader(int32 TitleFontSize);
	/** Builds the row of a single stage. */
	TSharedRef<SWidget> BuildStageRow(EArticyImportStage Stage);
	/** Builds an icon that is a throbber while active and a glyph otherwise. */
	TSharedRef<SWidget> BuildStatusIcon(TAttribute<bool> IsActive, TAttribute<FText> Glyph, TAttribute<FSlateColor> Color, float Size, int32 GlyphSize);

	/** Keeps the widget repainting while an import runs. */
	void OnProgressChanged();
	EActiveTimerReturnType OnRefreshTimer(double InCurrentTime, float InDeltaTime);

	FText GetTitleText() const;
	FText GetTimingText() const;
	FText GetHeaderGlyph() const;
	FSlateColor GetStateColor() const;
	FText GetCurrentStageText() const;
	FText GetCurrentDetailText() const;
	TOptional<float> GetOverallPercent() const;

	FText GetStageGlyph(EArticyImportStage Stage) const;
	FSlateColor GetStageColor(EArticyImportStage Stage) const;
	FSlateColor GetStageNameColor(EArticyImportStage Stage) const;
	FText GetStageDetail(EArticyImportStage Stage) const;
	FText GetStageDuration(EArticyImportStage Stage) const;

	/** True for the layout used inside the notification. */
	bool bCompact = false;
	/** Handle of the tracker subscription. */
	FDelegateHandle ProgressChangedHandle;
	/** True while the refresh timer is registered. */
	bool bRefreshTimerActive = false;
};
