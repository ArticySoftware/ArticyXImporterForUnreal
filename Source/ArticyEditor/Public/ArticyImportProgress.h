//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#pragma once

#include "CoreMinimal.h"
#include "Misc/ScopedSlowTask.h"

/** The kind of import that was requested. */
enum class EArticyImportKind : uint8
{
	/** The first import of an export file. */
	Import,
	ImportChanges,
	FullReimport,
	RegenerateAssets
};

/** The stages of an import, in the order they run. */
enum class EArticyImportStage : uint8
{
	ReadExport,
	GenerateCode,
	Compile,
	GenerateAssets,
	SaveAssets,

	Count
};

/** The state of a single import stage. */
enum class EArticyImportStageState : uint8
{
	Pending,
	Active,
	Completed,
	Skipped,
	Failed
};

/** The overall state of the importer. */
enum class EArticyImportRunState : uint8
{
	Idle,
	Running,
	Succeeded,
	Failed
};

/**
 * @brief Progress of a single import stage.
 */
struct ARTICYEDITOR_API FArticyImportStageInfo
{
	/** Current state of the stage. */
	EArticyImportStageState State = EArticyImportStageState::Pending;
	/** What the stage is doing right now. */
	FText Activity;
	/** Result of the stage, or the reason it was skipped. */
	FText Summary;
	/** Expected amount of work, 0 if unknown. */
	float TotalWork = 0.f;
	/** Work finished so far. */
	float CompletedWork = 0.f;
	/** Work of the step currently running. */
	float PendingWork = 0.f;
	/** FPlatformTime::Seconds() at which the stage started and ended. */
	double StartTime = 0.0;
	double EndTime = 0.0;

	/** @return Progress in 0..1, or unset while the amount of work is unknown. */
	TOptional<float> GetFraction() const;
	/** @return Seconds the stage has been running, or ran in total. */
	double GetDuration() const;
};

DECLARE_MULTICAST_DELEGATE(FOnArticyImportProgressChanged);

struct FArticyImportStageScope;

/**
 * @brief Tracks the stage and progress of the current articy import.
 *
 * Fed by the import pipeline, read by the Articy window and the import notification.
 */
class ARTICYEDITOR_API FArticyImportProgress
{
public:
	/** @return The tracker shared by the whole editor module. */
	static FArticyImportProgress& Get();

	/** Starts tracking a new import, discarding the previous one. */
	void Begin(EArticyImportKind InKind);
	/** Forgets the last import and returns to the idle state. */
	void Reset();
	/** Makes Stage the active one. Earlier unfinished stages are completed or skipped. */
	void EnterStage(EArticyImportStage Stage, float TotalWork = 0.f);
	/** Begins a step of the active stage, completing the previous step. */
	void Step(const FText& Activity, float Work = 1.f);
	/** Begins another step with the same activity text. */
	void Advance(float Work = 1.f);
	/** Changes the activity text without advancing. */
	void SetActivity(const FText& Activity);
	/** Sets the text shown for a stage once it is done. */
	void SetSummary(EArticyImportStage Stage, const FText& Summary);
	/** Marks a stage as not needed. */
	void SkipStage(EArticyImportStage Stage, const FText& Reason);
	/** Ends the import as failed. Later calls to Finish are ignored. */
	void Fail(const FText& Reason);
	/** Ends the import successfully, unless it already failed. */
	void Finish();

	/** Sets how many export files the read stage will go through. */
	void SetExpectedFileCount(int32 Count) { ExpectedFileCount = FMath::Max(1, Count); }
	int32 GetExpectedFileCount() const { return ExpectedFileCount; }

	EArticyImportRunState GetState() const { return State; }
	bool IsRunning() const { return State == EArticyImportRunState::Running; }
	EArticyImportKind GetKind() const { return Kind; }
	const FArticyImportStageInfo& GetStage(EArticyImportStage Stage) const { return Stages[static_cast<int32>(Stage)]; }
	/** @return The active stage, or Count if none is. */
	EArticyImportStage GetCurrentStage() const { return CurrentStage; }
	/** @return True while the import waits for the asynchronous compile. */
	bool IsWaitingForCompile() const;
	/** @return Progress of the whole import in 0..1. */
	float GetOverallFraction() const;
	/** @return Seconds since the import started, or its total duration once it ended. */
	double GetElapsedSeconds() const;
	/** @return 1-based number of the active (or last) stage among those not skipped, and their count. */
	void GetStepNumbers(int32& OutStep, int32& OutNumSteps) const;
	/** @return The reason the import failed. */
	const FText& GetFailureReason() const { return FailureReason; }
	/** @return Local time at which the import ended. */
	const FDateTime& GetFinishTime() const { return FinishTime; }

	static FText GetStageName(EArticyImportStage Stage);
	static FText GetKindName(EArticyImportKind InKind);
	/** @return A duration as "3.2 s" or "1:05 min". */
	static FText FormatDuration(double Seconds);

	/** Broadcast when the import or one of its stages changes state. Steps are not broadcast. */
	FOnArticyImportProgressChanged OnChanged;

private:
	friend struct FArticyImportScope;
	friend struct FArticyImportStageScope;

	FArticyImportStageInfo& StageRef(EArticyImportStage Stage) { return Stages[static_cast<int32>(Stage)]; }
	void EndStage(EArticyImportStage Stage, EArticyImportStageState NewState);
	void End(EArticyImportRunState NewState);

	EArticyImportRunState State = EArticyImportRunState::Idle;
	EArticyImportKind Kind = EArticyImportKind::ImportChanges;
	EArticyImportStage CurrentStage = EArticyImportStage::Count;
	FArticyImportStageInfo Stages[static_cast<int32>(EArticyImportStage::Count)];
	FText FailureReason;
	double StartTime = 0.0;
	double EndTime = 0.0;
	FDateTime FinishTime;
	int32 ExpectedFileCount = 1;

	/** Nesting depth of FArticyImportScope. */
	int32 ScopeDepth = 0;
	/** Progress dialog of the outermost import scope. */
	FScopedSlowTask* SessionTask = nullptr;
	/** Innermost stage scope, receives the steps. */
	FArticyImportStageScope* ActiveStageScope = nullptr;
};

/**
 * @brief Brackets one import request.
 *
 * The outermost scope starts tracking; when it ends without the import having
 * finished or reached the compile, the import counts as failed.
 */
struct ARTICYEDITOR_API FArticyImportScope
{
	explicit FArticyImportScope(EArticyImportKind Kind);
	~FArticyImportScope();

	FArticyImportScope(const FArticyImportScope&) = delete;
	FArticyImportScope& operator=(const FArticyImportScope&) = delete;

private:
	TOptional<FScopedSlowTask> SlowTask;
};

/**
 * @brief Runs a blocking import stage with a progress dialog.
 */
struct ARTICYEDITOR_API FArticyImportStageScope
{
	/**
	 * @param Stage The stage to enter.
	 * @param TotalWork Work done within this scope.
	 * @param StageWork Work of the whole stage, if it spans several scopes.
	 */
	FArticyImportStageScope(EArticyImportStage Stage, float TotalWork, float StageWork = 0.f);
	~FArticyImportStageScope();

	FArticyImportStageScope(const FArticyImportStageScope&) = delete;
	FArticyImportStageScope& operator=(const FArticyImportStageScope&) = delete;

private:
	friend class FArticyImportProgress;

	/** Forwards a step to the progress dialog. */
	void EnterFrame(float Work, const FText& Activity);

	TOptional<FScopedSlowTask> SlowTask;
	FArticyImportStageScope* Previous = nullptr;
	FText StageName;
	float RemainingWork = 0.f;
};
