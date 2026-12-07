//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "ArticyImportProgress.h"
#include "ArticyEditorModule.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"

#define LOCTEXT_NAMESPACE "ArticyImportProgress"

namespace
{
	const int32 NumStages = static_cast<int32>(EArticyImportStage::Count);

	/** Share of each stage in the overall progress. */
	const float StageWeights[NumStages] = { 15.f, 5.f, 40.f, 30.f, 10.f };

	/** Share of each stage in the progress dialog of an import scope, which never spans the compile. */
	const float DialogWeights[NumStages] = { 30.f, 10.f, 0.f, 45.f, 15.f };
	const float DialogTotalWork = 100.f;
}

TOptional<float> FArticyImportStageInfo::GetFraction() const
{
	switch (State)
	{
	case EArticyImportStageState::Completed:
		return 1.f;
	case EArticyImportStageState::Active:
	case EArticyImportStageState::Failed:
		if (TotalWork > 0.f)
		{
			return FMath::Clamp(CompletedWork / TotalWork, 0.f, 1.f);
		}
		return TOptional<float>();
	default:
		return 0.f;
	}
}

double FArticyImportStageInfo::GetDuration() const
{
	if (StartTime <= 0.0)
	{
		return 0.0;
	}
	return (EndTime > 0.0 ? EndTime : FPlatformTime::Seconds()) - StartTime;
}

FArticyImportProgress& FArticyImportProgress::Get()
{
	static FArticyImportProgress Instance;
	return Instance;
}

void FArticyImportProgress::Begin(EArticyImportKind InKind)
{
	State = EArticyImportRunState::Running;
	Kind = InKind;
	CurrentStage = EArticyImportStage::Count;
	for (FArticyImportStageInfo& Stage : Stages)
	{
		Stage = FArticyImportStageInfo();
	}
	FailureReason = FText::GetEmpty();
	StartTime = FPlatformTime::Seconds();
	EndTime = 0.0;
	ExpectedFileCount = 1;

	UE_LOG(LogArticyEditor, Log, TEXT("Import started: %s"), *GetKindName(Kind).ToString());
	OnChanged.Broadcast();
}

void FArticyImportProgress::Reset()
{
	State = EArticyImportRunState::Idle;
	CurrentStage = EArticyImportStage::Count;
	for (FArticyImportStageInfo& Stage : Stages)
	{
		Stage = FArticyImportStageInfo();
	}
	FailureReason = FText::GetEmpty();
	StartTime = 0.0;
	EndTime = 0.0;
	ExpectedFileCount = 1;

	OnChanged.Broadcast();
}

void FArticyImportProgress::EnterStage(EArticyImportStage Stage, float TotalWork)
{
	if (Stage == EArticyImportStage::Count)
	{
		return;
	}

	// A second pass inside the same request (e.g. a full reimport right after the first import).
	if (State == EArticyImportRunState::Succeeded && ScopeDepth > 0)
	{
		Begin(Kind);
	}
	if (!IsRunning())
	{
		return;
	}

	const int32 StageIndex = static_cast<int32>(Stage);
	if (Stages[StageIndex].State == EArticyImportStageState::Active)
	{
		Stages[StageIndex].TotalWork = FMath::Max(Stages[StageIndex].TotalWork, TotalWork);
		return;
	}

	// Going back to an earlier stage restarts the pipeline.
	bool bRestart = Stages[StageIndex].State != EArticyImportStageState::Pending;
	for (int32 i = StageIndex + 1; i < NumStages && !bRestart; ++i)
	{
		bRestart = Stages[i].State != EArticyImportStageState::Pending;
	}
	if (bRestart)
	{
		for (FArticyImportStageInfo& Info : Stages)
		{
			Info = FArticyImportStageInfo();
		}
	}

	for (int32 i = 0; i < StageIndex; ++i)
	{
		if (Stages[i].State == EArticyImportStageState::Active)
		{
			EndStage(static_cast<EArticyImportStage>(i), EArticyImportStageState::Completed);
		}
		else if (Stages[i].State == EArticyImportStageState::Pending)
		{
			EndStage(static_cast<EArticyImportStage>(i), EArticyImportStageState::Skipped);
		}
	}

	FArticyImportStageInfo& Info = Stages[StageIndex];
	Info.State = EArticyImportStageState::Active;
	Info.TotalWork = TotalWork;
	Info.StartTime = FPlatformTime::Seconds();
	CurrentStage = Stage;

	OnChanged.Broadcast();
}

void FArticyImportProgress::Step(const FText& Activity, float Work)
{
	if (IsRunning() && CurrentStage != EArticyImportStage::Count)
	{
		FArticyImportStageInfo& Info = StageRef(CurrentStage);
		Info.CompletedWork += Info.PendingWork;
		Info.PendingWork = Work;
		Info.Activity = Activity;
	}

	if (ActiveStageScope)
	{
		ActiveStageScope->EnterFrame(Work, Activity);
	}
}

void FArticyImportProgress::Advance(float Work)
{
	const FText Activity = (IsRunning() && CurrentStage != EArticyImportStage::Count)
		? StageRef(CurrentStage).Activity
		: FText::GetEmpty();
	Step(Activity, Work);
}

void FArticyImportProgress::SetActivity(const FText& Activity)
{
	if (IsRunning() && CurrentStage != EArticyImportStage::Count)
	{
		StageRef(CurrentStage).Activity = Activity;
	}

	if (ActiveStageScope)
	{
		ActiveStageScope->EnterFrame(0.f, Activity);
	}
}

void FArticyImportProgress::SetSummary(EArticyImportStage Stage, const FText& Summary)
{
	if (IsRunning() && Stage != EArticyImportStage::Count)
	{
		StageRef(Stage).Summary = Summary;
	}
}

void FArticyImportProgress::SkipStage(EArticyImportStage Stage, const FText& Reason)
{
	if (!IsRunning() || Stage == EArticyImportStage::Count)
	{
		return;
	}

	StageRef(Stage).Summary = Reason;
	EndStage(Stage, EArticyImportStageState::Skipped);
	OnChanged.Broadcast();
}

void FArticyImportProgress::Fail(const FText& Reason)
{
	if (!IsRunning())
	{
		return;
	}

	FailureReason = Reason;
	End(EArticyImportRunState::Failed);
}

void FArticyImportProgress::Finish()
{
	if (IsRunning())
	{
		End(EArticyImportRunState::Succeeded);
	}
}

bool FArticyImportProgress::IsWaitingForCompile() const
{
	return IsRunning() && CurrentStage == EArticyImportStage::Compile;
}

float FArticyImportProgress::GetOverallFraction() const
{
	if (State == EArticyImportRunState::Succeeded)
	{
		return 1.f;
	}

	float Done = 0.f;
	float Total = 0.f;
	for (int32 i = 0; i < NumStages; ++i)
	{
		if (Stages[i].State == EArticyImportStageState::Skipped)
		{
			continue;
		}
		Total += StageWeights[i];
		Done += StageWeights[i] * Stages[i].GetFraction().Get(0.f);
	}
	return Total > 0.f ? FMath::Clamp(Done / Total, 0.f, 1.f) : 0.f;
}

double FArticyImportProgress::GetElapsedSeconds() const
{
	if (State == EArticyImportRunState::Idle)
	{
		return 0.0;
	}
	return (EndTime > 0.0 ? EndTime : FPlatformTime::Seconds()) - StartTime;
}

void FArticyImportProgress::GetStepNumbers(int32& OutStep, int32& OutNumSteps) const
{
	OutStep = 0;
	OutNumSteps = 0;
	for (int32 i = 0; i < NumStages; ++i)
	{
		if (Stages[i].State == EArticyImportStageState::Skipped)
		{
			continue;
		}
		++OutNumSteps;
		if (Stages[i].State != EArticyImportStageState::Pending)
		{
			OutStep = OutNumSteps;
		}
	}
}

FText FArticyImportProgress::GetStageName(EArticyImportStage Stage)
{
	switch (Stage)
	{
	case EArticyImportStage::ReadExport: return LOCTEXT("StageReadExport", "Read export");
	case EArticyImportStage::GenerateCode: return LOCTEXT("StageGenerateCode", "Generate code");
	case EArticyImportStage::Compile: return LOCTEXT("StageCompile", "Compile code");
	case EArticyImportStage::GenerateAssets: return LOCTEXT("StageGenerateAssets", "Generate assets");
	case EArticyImportStage::SaveAssets: return LOCTEXT("StageSaveAssets", "Save assets");
	default: return FText::GetEmpty();
	}
}

FText FArticyImportProgress::GetKindName(EArticyImportKind InKind)
{
	switch (InKind)
	{
	case EArticyImportKind::Import: return LOCTEXT("KindImport", "Import");
	case EArticyImportKind::FullReimport: return LOCTEXT("KindFullReimport", "Full Reimport");
	case EArticyImportKind::RegenerateAssets: return LOCTEXT("KindRegenerateAssets", "Regenerate Assets");
	default: return LOCTEXT("KindImportChanges", "Import Changes");
	}
}

FText FArticyImportProgress::FormatDuration(double Seconds)
{
	Seconds = FMath::Max(0.0, Seconds);
	if (Seconds < 59.95)
	{
		FNumberFormattingOptions Options;
		Options.MinimumFractionalDigits = 1;
		Options.MaximumFractionalDigits = 1;
		return FText::Format(LOCTEXT("DurationSeconds", "{0} s"), FText::AsNumber(Seconds, &Options));
	}

	const int32 Total = FMath::RoundToInt(static_cast<float>(Seconds));
	return FText::FromString(FString::Printf(TEXT("%d:%02d min"), Total / 60, Total % 60));
}

void FArticyImportProgress::EndStage(EArticyImportStage Stage, EArticyImportStageState NewState)
{
	FArticyImportStageInfo& Info = StageRef(Stage);
	const bool bWasActive = Info.State == EArticyImportStageState::Active;
	Info.State = NewState;
	Info.Activity = FText::GetEmpty();
	Info.PendingWork = 0.f;

	if (bWasActive)
	{
		Info.EndTime = FPlatformTime::Seconds();
		if (NewState == EArticyImportStageState::Completed)
		{
			Info.CompletedWork = Info.TotalWork;
		}
	}
	if (CurrentStage == Stage)
	{
		CurrentStage = EArticyImportStage::Count;
	}

	if (NewState == EArticyImportStageState::Skipped)
	{
		UE_LOG(LogArticyEditor, Log, TEXT("Import stage '%s' skipped. %s"), *GetStageName(Stage).ToString(), *Info.Summary.ToString());
	}
	else
	{
		UE_LOG(LogArticyEditor, Log, TEXT("Import stage '%s' %s after %s. %s"), *GetStageName(Stage).ToString(),
			NewState == EArticyImportStageState::Failed ? TEXT("failed") : TEXT("completed"),
			*FormatDuration(Info.GetDuration()).ToString(), *Info.Summary.ToString());
	}
}

void FArticyImportProgress::End(EArticyImportRunState NewState)
{
	const bool bSucceeded = NewState == EArticyImportRunState::Succeeded;
	for (int32 i = 0; i < NumStages; ++i)
	{
		const EArticyImportStage Stage = static_cast<EArticyImportStage>(i);
		if (Stages[i].State == EArticyImportStageState::Active)
		{
			EndStage(Stage, bSucceeded ? EArticyImportStageState::Completed : EArticyImportStageState::Failed);
		}
		else if (Stages[i].State == EArticyImportStageState::Pending && bSucceeded)
		{
			EndStage(Stage, EArticyImportStageState::Skipped);
		}
	}

	State = NewState;
	CurrentStage = EArticyImportStage::Count;
	EndTime = FPlatformTime::Seconds();
	FinishTime = FDateTime::Now();

	if (bSucceeded)
	{
		UE_LOG(LogArticyEditor, Log, TEXT("Import finished in %s."), *FormatDuration(GetElapsedSeconds()).ToString());
	}
	else
	{
		UE_LOG(LogArticyEditor, Log, TEXT("Import failed after %s: %s"), *FormatDuration(GetElapsedSeconds()).ToString(), *FailureReason.ToString());
	}
	OnChanged.Broadcast();
}

//---------------------------------------------------------------------------//

FArticyImportScope::FArticyImportScope(EArticyImportKind Kind)
{
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	if (Progress.ScopeDepth++ == 0)
	{
		Progress.Begin(Kind);

		// Entered before the dialog opens: while it is up, Slate paints nothing but the dialog and notifications.
		Progress.EnterStage(Kind == EArticyImportKind::RegenerateAssets ? EArticyImportStage::GenerateAssets : EArticyImportStage::ReadExport);

		SlowTask.Emplace(DialogTotalWork, FText::Format(LOCTEXT("ImportDialogTitle", "articy:draft X - {0}"), FArticyImportProgress::GetKindName(Kind)));
		SlowTask->MakeDialog();
		Progress.SessionTask = &SlowTask.GetValue();
	}
	else if (Kind == EArticyImportKind::FullReimport && Progress.Kind != Kind)
	{
		// An import of changes that escalated to a full reimport.
		Progress.Kind = Kind;
		Progress.OnChanged.Broadcast();
	}
}

FArticyImportScope::~FArticyImportScope()
{
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	if (--Progress.ScopeDepth == 0)
	{
		Progress.SessionTask = nullptr;

		// Still running without a compile to wait for: the request bailed out early.
		if (Progress.IsRunning() && !Progress.IsWaitingForCompile())
		{
			Progress.Fail(LOCTEXT("ImportIncomplete", "The import did not complete. See the Output Log for details."));
		}
	}
}

//---------------------------------------------------------------------------//

FArticyImportStageScope::FArticyImportStageScope(EArticyImportStage Stage, float TotalWork, float StageWork)
{
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	StageWork = FMath::Max(StageWork, TotalWork);
	Progress.EnterStage(Stage, StageWork);

	Previous = Progress.ActiveStageScope;
	Progress.ActiveStageScope = this;
	RemainingWork = TotalWork;

	StageName = FArticyImportProgress::GetStageName(Stage);
	if (Progress.SessionTask)
	{
		// Reserve this scope's share of the surrounding dialog; the nested task fills it.
		const float Share = DialogWeights[static_cast<int32>(Stage)] * (StageWork > 0.f ? TotalWork / StageWork : 1.f);
		const float Remaining = Progress.SessionTask->TotalAmountOfWork - Progress.SessionTask->CompletedWork - Progress.SessionTask->CurrentFrameScope;
		Progress.SessionTask->EnterProgressFrame(FMath::Clamp(Share, 0.f, FMath::Max(0.f, Remaining)), StageName);
		SlowTask.Emplace(TotalWork, StageName);
	}
	else
	{
		SlowTask.Emplace(TotalWork, StageName);
		SlowTask->MakeDialog();
	}
}

FArticyImportStageScope::~FArticyImportStageScope()
{
	FArticyImportProgress::Get().ActiveStageScope = Previous;
}

void FArticyImportStageScope::EnterFrame(float Work, const FText& Activity)
{
	// The dialog asserts on more work than announced.
	const float Clamped = FMath::Clamp(Work, 0.f, RemainingWork);
	RemainingWork -= Clamped;

	const FText Message = Activity.IsEmpty() ? StageName : FText::Format(LOCTEXT("StageDialogMessage", "{0}: {1}"), StageName, Activity);
	if (FScopedSlowTask* SessionTask = FArticyImportProgress::Get().SessionTask)
	{
		// The dialog shows the message of the outermost task.
		SessionTask->FrameMessage = Message;
	}
	SlowTask->EnterProgressFrame(Clamped, Message);
}

#undef LOCTEXT_NAMESPACE
