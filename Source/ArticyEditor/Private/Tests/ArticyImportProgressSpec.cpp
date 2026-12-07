//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "Misc/AutomationTest.h"
#include "ArticyImportProgress.h"

#if WITH_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FArticyImportProgressSpec, "Articy.Editor.ImportProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	// A tracker of its own, so the editor's one is left alone.
	FArticyImportProgress Progress;
	int32 NumChanges = 0;

	EArticyImportStageState StateOf(EArticyImportStage Stage) const { return Progress.GetStage(Stage).State; }
END_DEFINE_SPEC(FArticyImportProgressSpec)

void FArticyImportProgressSpec::Define()
{
	BeforeEach([this]()
	{
		Progress = FArticyImportProgress();
		NumChanges = 0;
		Progress.OnChanged.AddLambda([this]() { ++NumChanges; });
	});

	Describe("Begin", [this]()
	{
		It("starts a running import with every stage pending", [this]()
		{
			TestTrue(TEXT("idle before"), Progress.GetState() == EArticyImportRunState::Idle);

			Progress.Begin(EArticyImportKind::FullReimport);

			TestTrue(TEXT("running"), Progress.IsRunning());
			TestTrue(TEXT("kind"), Progress.GetKind() == EArticyImportKind::FullReimport);
			TestTrue(TEXT("no current stage"), Progress.GetCurrentStage() == EArticyImportStage::Count);
			for (int32 i = 0; i < static_cast<int32>(EArticyImportStage::Count); ++i)
			{
				TestTrue(TEXT("stage pending"), StateOf(static_cast<EArticyImportStage>(i)) == EArticyImportStageState::Pending);
			}
			TestEqual(TEXT("no progress yet"), Progress.GetOverallFraction(), 0.f);
			TestEqual(TEXT("change broadcast"), NumChanges, 1);
		});

		It("discards the previous import", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport);
			Progress.Fail(FText::FromString(TEXT("broken")));

			Progress.Begin(EArticyImportKind::ImportChanges);

			TestTrue(TEXT("running again"), Progress.IsRunning());
			TestTrue(TEXT("reason cleared"), Progress.GetFailureReason().IsEmpty());
			TestTrue(TEXT("stage reset"), StateOf(EArticyImportStage::ReadExport) == EArticyImportStageState::Pending);
		});
	});

	Describe("EnterStage", [this]()
	{
		It("completes the active stage and skips the ones in between", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport);
			Progress.EnterStage(EArticyImportStage::GenerateAssets);

			TestTrue(TEXT("read completed"), StateOf(EArticyImportStage::ReadExport) == EArticyImportStageState::Completed);
			TestTrue(TEXT("code skipped"), StateOf(EArticyImportStage::GenerateCode) == EArticyImportStageState::Skipped);
			TestTrue(TEXT("compile skipped"), StateOf(EArticyImportStage::Compile) == EArticyImportStageState::Skipped);
			TestTrue(TEXT("assets active"), StateOf(EArticyImportStage::GenerateAssets) == EArticyImportStageState::Active);
			TestTrue(TEXT("current stage"), Progress.GetCurrentStage() == EArticyImportStage::GenerateAssets);
		});

		It("keeps the progress of a stage that is entered again", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport, 4.f);
			Progress.Step(FText::FromString(TEXT("first file")), 2.f);
			Progress.Step(FText::FromString(TEXT("second file")), 2.f);

			Progress.EnterStage(EArticyImportStage::ReadExport, 4.f);

			TestEqual(TEXT("half done"), Progress.GetStage(EArticyImportStage::ReadExport).GetFraction().Get(-1.f), 0.5f);
		});

		It("restarts the pipeline when going back to an earlier stage", [this]()
		{
			Progress.Begin(EArticyImportKind::FullReimport);
			Progress.EnterStage(EArticyImportStage::ReadExport);
			Progress.EnterStage(EArticyImportStage::Compile);

			Progress.EnterStage(EArticyImportStage::ReadExport);

			TestTrue(TEXT("read active"), StateOf(EArticyImportStage::ReadExport) == EArticyImportStageState::Active);
			TestTrue(TEXT("compile pending again"), StateOf(EArticyImportStage::Compile) == EArticyImportStageState::Pending);
			TestFalse(TEXT("no longer waiting for the compile"), Progress.IsWaitingForCompile());
		});

		It("is ignored while no import is running", [this]()
		{
			Progress.EnterStage(EArticyImportStage::GenerateAssets);

			TestTrue(TEXT("still idle"), Progress.GetState() == EArticyImportRunState::Idle);
			TestTrue(TEXT("stage untouched"), StateOf(EArticyImportStage::GenerateAssets) == EArticyImportStageState::Pending);
		});
	});

	Describe("Step", [this]()
	{
		It("counts a step as done once the next one begins", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::GenerateCode, 4.f);

			Progress.Step(FText::FromString(TEXT("one")));
			TestEqual(TEXT("nothing done yet"), Progress.GetStage(EArticyImportStage::GenerateCode).GetFraction().Get(-1.f), 0.f);

			Progress.Step(FText::FromString(TEXT("two")));
			TestEqual(TEXT("first step done"), Progress.GetStage(EArticyImportStage::GenerateCode).GetFraction().Get(-1.f), 0.25f);
			TestEqual(TEXT("activity"), Progress.GetStage(EArticyImportStage::GenerateCode).Activity.ToString(), FString(TEXT("two")));
		});

		It("keeps the activity when advancing", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::GenerateAssets, 64.f);
			Progress.Step(FText::FromString(TEXT("package")), 0.f);

			Progress.Advance(32.f);
			Progress.Advance(32.f);

			const FArticyImportStageInfo& Stage = Progress.GetStage(EArticyImportStage::GenerateAssets);
			TestEqual(TEXT("activity"), Stage.Activity.ToString(), FString(TEXT("package")));
			TestEqual(TEXT("first batch done"), Stage.GetFraction().Get(-1.f), 0.5f);
		});

		It("has no fraction while the amount of work is unknown", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::Compile);

			TestFalse(TEXT("fraction unset"), Progress.GetStage(EArticyImportStage::Compile).GetFraction().IsSet());
			TestTrue(TEXT("waiting for compile"), Progress.IsWaitingForCompile());
		});

		It("does not broadcast a change", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport, 2.f);
			const int32 ChangesBefore = NumChanges;

			Progress.Step(FText::FromString(TEXT("one")));
			Progress.SetActivity(FText::FromString(TEXT("two")));

			TestEqual(TEXT("changes"), NumChanges, ChangesBefore);
		});
	});

	Describe("SkipStage", [this]()
	{
		It("keeps the reason and leaves the stage out of the step count", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport);
			Progress.SkipStage(EArticyImportStage::GenerateCode, FText::FromString(TEXT("no changes")));
			Progress.SkipStage(EArticyImportStage::Compile, FText::FromString(TEXT("nothing to compile")));

			int32 Step = 0;
			int32 NumSteps = 0;
			Progress.GetStepNumbers(Step, NumSteps);

			TestTrue(TEXT("skipped"), StateOf(EArticyImportStage::GenerateCode) == EArticyImportStageState::Skipped);
			TestEqual(TEXT("reason"), Progress.GetStage(EArticyImportStage::GenerateCode).Summary.ToString(), FString(TEXT("no changes")));
			TestTrue(TEXT("read still active"), StateOf(EArticyImportStage::ReadExport) == EArticyImportStageState::Active);
			TestEqual(TEXT("step"), Step, 1);
			TestEqual(TEXT("steps"), NumSteps, 3);
		});
	});

	Describe("Finish", [this]()
	{
		It("completes the active stage and skips what never ran", [this]()
		{
			Progress.Begin(EArticyImportKind::RegenerateAssets);
			Progress.EnterStage(EArticyImportStage::GenerateAssets, 10.f);
			Progress.SetSummary(EArticyImportStage::GenerateAssets, FText::FromString(TEXT("3 packages")));

			Progress.Finish();

			TestTrue(TEXT("succeeded"), Progress.GetState() == EArticyImportRunState::Succeeded);
			TestTrue(TEXT("assets completed"), StateOf(EArticyImportStage::GenerateAssets) == EArticyImportStageState::Completed);
			TestTrue(TEXT("save skipped"), StateOf(EArticyImportStage::SaveAssets) == EArticyImportStageState::Skipped);
			TestEqual(TEXT("summary kept"), Progress.GetStage(EArticyImportStage::GenerateAssets).Summary.ToString(), FString(TEXT("3 packages")));
			TestTrue(TEXT("activity cleared"), Progress.GetStage(EArticyImportStage::GenerateAssets).Activity.IsEmpty());
			TestEqual(TEXT("complete"), Progress.GetOverallFraction(), 1.f);
			TestTrue(TEXT("no current stage"), Progress.GetCurrentStage() == EArticyImportStage::Count);
		});
	});

	Describe("Fail", [this]()
	{
		It("fails the active stage and leaves later ones pending", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::ReadExport);
			Progress.EnterStage(EArticyImportStage::Compile);

			Progress.Fail(FText::FromString(TEXT("did not compile")));

			TestTrue(TEXT("failed"), Progress.GetState() == EArticyImportRunState::Failed);
			TestEqual(TEXT("reason"), Progress.GetFailureReason().ToString(), FString(TEXT("did not compile")));
			TestTrue(TEXT("read completed"), StateOf(EArticyImportStage::ReadExport) == EArticyImportStageState::Completed);
			TestTrue(TEXT("compile failed"), StateOf(EArticyImportStage::Compile) == EArticyImportStageState::Failed);
			TestTrue(TEXT("assets pending"), StateOf(EArticyImportStage::GenerateAssets) == EArticyImportStageState::Pending);
		});

		It("is not overridden by a later Finish or Fail", [this]()
		{
			Progress.Begin(EArticyImportKind::ImportChanges);
			Progress.EnterStage(EArticyImportStage::Compile);
			Progress.Fail(FText::FromString(TEXT("first")));

			Progress.Finish();
			Progress.Fail(FText::FromString(TEXT("second")));
			Progress.EnterStage(EArticyImportStage::GenerateAssets);

			TestTrue(TEXT("still failed"), Progress.GetState() == EArticyImportRunState::Failed);
			TestEqual(TEXT("first reason kept"), Progress.GetFailureReason().ToString(), FString(TEXT("first")));
			TestTrue(TEXT("assets not entered"), StateOf(EArticyImportStage::GenerateAssets) == EArticyImportStageState::Pending);
		});
	});

	Describe("GetOverallFraction", [this]()
	{
		It("never goes backwards over a whole import", [this]()
		{
			float Last = 0.f;
			auto Check = [this, &Last](const TCHAR* What)
			{
				const float Now = Progress.GetOverallFraction();
				TestTrue(What, Now >= Last && Now <= 1.f);
				Last = Now;
			};

			Progress.Begin(EArticyImportKind::ImportChanges);
			Check(TEXT("begin"));
			Progress.EnterStage(EArticyImportStage::ReadExport, 2.f);
			Progress.Step(FText::GetEmpty());
			Progress.Step(FText::GetEmpty());
			Check(TEXT("reading"));
			Progress.EnterStage(EArticyImportStage::GenerateCode, 1.f);
			Check(TEXT("code"));
			Progress.EnterStage(EArticyImportStage::Compile);
			Check(TEXT("compile"));
			Progress.EnterStage(EArticyImportStage::GenerateAssets, 4.f);
			Progress.Step(FText::GetEmpty(), 2.f);
			Progress.Step(FText::GetEmpty(), 2.f);
			Check(TEXT("assets"));
			Progress.EnterStage(EArticyImportStage::SaveAssets, 1.f);
			Check(TEXT("save"));
			Progress.Finish();
			Check(TEXT("finished"));
			TestEqual(TEXT("complete"), Last, 1.f);
		});
	});

	Describe("FormatDuration", [this]()
	{
		It("shows seconds below a minute and minutes above", [this]()
		{
			TestEqual(TEXT("seconds"), FArticyImportProgress::FormatDuration(3.21).ToString(), FString(TEXT("3.2 s")));
			TestEqual(TEXT("minutes"), FArticyImportProgress::FormatDuration(65.0).ToString(), FString(TEXT("1:05 min")));
			TestEqual(TEXT("negative"), FArticyImportProgress::FormatDuration(-1.0).ToString(), FString(TEXT("0.0 s")));
		});
	});

	// The scopes work on the shared tracker.
	Describe("FArticyImportScope", [this]()
	{
		AfterEach([this]()
		{
			FArticyImportProgress::Get().Reset();
		});

		It("enters the first stage of its kind right away", [this]()
		{
			{
				FArticyImportScope Scope(EArticyImportKind::Import);
				TestTrue(TEXT("import starts reading"), FArticyImportProgress::Get().GetCurrentStage() == EArticyImportStage::ReadExport);
				FArticyImportProgress::Get().Finish();
			}
			{
				FArticyImportScope Scope(EArticyImportKind::RegenerateAssets);
				TestTrue(TEXT("regenerate starts with the assets"), FArticyImportProgress::Get().GetCurrentStage() == EArticyImportStage::GenerateAssets);
				TestTrue(TEXT("earlier stages skipped"), FArticyImportProgress::Get().GetStage(EArticyImportStage::Compile).State == EArticyImportStageState::Skipped);
				FArticyImportProgress::Get().Finish();
			}
		});

		It("fails an import that ends without finishing", [this]()
		{
			{
				FArticyImportScope Scope(EArticyImportKind::ImportChanges);
				TestTrue(TEXT("running inside"), FArticyImportProgress::Get().IsRunning());
			}

			TestTrue(TEXT("failed"), FArticyImportProgress::Get().GetState() == EArticyImportRunState::Failed);
			TestFalse(TEXT("has a reason"), FArticyImportProgress::Get().GetFailureReason().IsEmpty());
		});

		It("keeps an import running that waits for the compile", [this]()
		{
			{
				FArticyImportScope Scope(EArticyImportKind::ImportChanges);
				FArticyImportProgress::Get().EnterStage(EArticyImportStage::Compile);
			}

			TestTrue(TEXT("still running"), FArticyImportProgress::Get().IsRunning());
		});

		It("keeps the result of an import that finished inside", [this]()
		{
			{
				FArticyImportScope Scope(EArticyImportKind::RegenerateAssets);
				FArticyImportProgress::Get().Finish();
			}

			TestTrue(TEXT("succeeded"), FArticyImportProgress::Get().GetState() == EArticyImportRunState::Succeeded);
		});

		It("turns into a full reimport when one is nested", [this]()
		{
			FArticyImportScope Outer(EArticyImportKind::ImportChanges);
			FArticyImportProgress::Get().EnterStage(EArticyImportStage::ReadExport);
			{
				FArticyImportScope Inner(EArticyImportKind::FullReimport);
				TestTrue(TEXT("kind upgraded"), FArticyImportProgress::Get().GetKind() == EArticyImportKind::FullReimport);
				TestTrue(TEXT("stage kept"), FArticyImportProgress::Get().GetStage(EArticyImportStage::ReadExport).State == EArticyImportStageState::Active);
			}

			TestTrue(TEXT("inner scope does not end the import"), FArticyImportProgress::Get().IsRunning());
			FArticyImportProgress::Get().Finish();
		});

		It("starts over when a second pass follows a finished one", [this]()
		{
			FArticyImportScope Scope(EArticyImportKind::FullReimport);
			FArticyImportProgress::Get().EnterStage(EArticyImportStage::GenerateAssets);
			FArticyImportProgress::Get().Finish();

			FArticyImportProgress::Get().EnterStage(EArticyImportStage::ReadExport);

			TestTrue(TEXT("running again"), FArticyImportProgress::Get().IsRunning());
			TestTrue(TEXT("assets pending again"), FArticyImportProgress::Get().GetStage(EArticyImportStage::GenerateAssets).State == EArticyImportStageState::Pending);
			FArticyImportProgress::Get().Finish();
		});
	});

	Describe("FArticyImportStageScope", [this]()
	{
		AfterEach([this]()
		{
			FArticyImportProgress::Get().Reset();
		});

		It("enters its stage and takes steps beyond the announced work", [this]()
		{
			FArticyImportScope Scope(EArticyImportKind::ImportChanges);
			{
				FArticyImportStageScope StageScope(EArticyImportStage::GenerateCode, 2.f);
				TestTrue(TEXT("stage active"), FArticyImportProgress::Get().GetCurrentStage() == EArticyImportStage::GenerateCode);

				// More work than announced must not trip the progress dialog.
				for (int32 i = 0; i < 5; ++i)
				{
					FArticyImportProgress::Get().Step(FText::FromString(TEXT("step")));
				}
			}

			TestTrue(TEXT("stage stays active until the next one"), FArticyImportProgress::Get().GetCurrentStage() == EArticyImportStage::GenerateCode);
			FArticyImportProgress::Get().Finish();
		});

		It("spreads a stage over several scopes", [this]()
		{
			FArticyImportScope Scope(EArticyImportKind::ImportChanges);
			FArticyImportProgress::Get().SetExpectedFileCount(2);
			for (int32 File = 0; File < 2; ++File)
			{
				FArticyImportStageScope StageScope(EArticyImportStage::ReadExport, 2.f, 4.f);
				FArticyImportProgress::Get().Step(FText::FromString(TEXT("open")));
				FArticyImportProgress::Get().Step(FText::FromString(TEXT("read")));
			}

			const FArticyImportStageInfo& Stage = FArticyImportProgress::Get().GetStage(EArticyImportStage::ReadExport);
			TestEqual(TEXT("total work"), Stage.TotalWork, 4.f);
			TestEqual(TEXT("three of four steps done"), Stage.GetFraction().Get(-1.f), 0.75f);
			FArticyImportProgress::Get().Finish();
		});

		It("works without a running import", [this]()
		{
			{
				FArticyImportStageScope StageScope(EArticyImportStage::GenerateAssets, 1.f);
				FArticyImportProgress::Get().Step(FText::FromString(TEXT("step")));
			}

			TestTrue(TEXT("still idle"), FArticyImportProgress::Get().GetState() == EArticyImportRunState::Idle);
		});
	});
}

#endif // WITH_AUTOMATION_TESTS
