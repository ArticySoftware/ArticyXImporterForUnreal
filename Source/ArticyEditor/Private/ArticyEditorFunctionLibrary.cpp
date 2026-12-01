//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#include "ArticyEditorFunctionLibrary.h"
#include "ArticyPluginSettings.h"
#include "ArticyEditorModule.h"
#include "ArticyImportProgress.h"
#include "ArticyJSONFactory.h"
#include "CodeGeneration/CodeGenerator.h"
#include "EditorFramework/AssetImportData.h"
#include "ObjectTools.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Interfaces/IPluginManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "ArticyEditorFunctionLibrary"

namespace
{
	/** Notifies the user to restart the editor before Play after an importer upgrade. */
	void ShowPluginUpgradeRestartNotice()
	{
		// Skip headless imports (commandlets).
		if (IsRunningCommandlet() || GIsRunningUnattendedScript || !FSlateApplication::IsInitialized())
		{
			return;
		}

		FNotificationInfo Info(LOCTEXT("PluginUpgradeRestart",
			"The articy:draft X importer was updated since the last import.\n"
			"Please restart the Unreal editor before entering Play to avoid a known hot-reload crash."));
		Info.bFireAndForget = false;
		Info.bUseLargeFont = false;
		Info.bUseThrobber = false;
		Info.FadeOutDuration = 0.5f;

		// Captured so the Dismiss button can fade the item out.
		const TSharedRef<TSharedPtr<SNotificationItem>> ItemHolder = MakeShared<TSharedPtr<SNotificationItem>>();
		Info.ButtonDetails.Add(FNotificationButtonInfo(
			LOCTEXT("PluginUpgradeRestartDismiss", "Dismiss"),
			FText::GetEmpty(),
			FSimpleDelegate::CreateLambda([ItemHolder]()
			{
				if (ItemHolder->IsValid())
				{
					(*ItemHolder)->ExpireAndFadeout();
				}
			}),
			SNotificationItem::CS_None));

		*ItemHolder = FSlateNotificationManager::Get().AddNotification(Info);
	}
}

FString FArticyEditorFunctionLibrary::ForcedArticyDirectory;

void FArticyEditorFunctionLibrary::SetForcedArticyDirectory(const FString& InPath)
{
	ForcedArticyDirectory = InPath;
}

/**
 * Returns the current plugin version.
 *
 * @return The plugin version, or empty if unresolved.
 */
FString FArticyEditorFunctionLibrary::GetCurrentPluginVersion()
{
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ArticyXImporter")))
	{
		return Plugin->GetDescriptor().VersionName;
	}
	return FString();
}

/**
 * Forces a complete reimport of the Articy data.
 * Resets all hashes and package definitions, ensuring that all changes are reimported.
 *
 * @param ImportData The Articy import data object to reimport.
 * @return The number of changes reimported, or -1 if the operation failed.
 */
int32 FArticyEditorFunctionLibrary::ForceCompleteReimport(UArticyImportData* ImportData)
{
	FArticyImportScope ImportScope(EArticyImportKind::FullReimport);

	// A full reimport clears hashes and package definitions and rebuilds the
	// project from scratch, so it can only succeed when a full articy export is
	// available. Selective (partial) exports omit package data by design and
	// are only valid as incremental "Import Changes" merges, so proceeding with
	// one here would leave the generated assets missing packages.
	{
		const FString ArticyDirectory = GetDefault<UArticyPluginSettings>()->ArticyDirectory;
		FString ArticyDirectoryNonVirtual = ArticyDirectory;
		ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/Game"));
		ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/"));
		const FString AbsoluteDirectoryPath =
			IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(
				*(FPaths::ProjectContentDir() + ArticyDirectoryNonVirtual));

		TArray<FString> ArticyImportFiles;
		IFileManager::Get().FindFiles(ArticyImportFiles, *AbsoluteDirectoryPath, TEXT("articyue"));

		if (ArticyImportFiles.Num() > 0)
		{
			bool bHasFullExport = false;
			for (const FString& Candidate : ArticyImportFiles)
			{
				if (UArticyJSONFactory::IsFullArticyExport(AbsoluteDirectoryPath / Candidate))
				{
					bHasFullExport = true;
					break;
				}
			}

			if (!bHasFullExport)
			{
				const FText Message = LOCTEXT("FullReimportRequiresFullExport",
					"Full Reimport aborted: no full articy export was found in the articy "
					"directory. The available .articyue files are selective (partial) "
					"exports, which carry only a subset of the package data and can only "
					"be used with 'Import Changes'. Export the full project from "
					"articy:draft X and try again.");
				UE_LOG(LogArticyEditor, Error, TEXT("%s"), *Message.ToString());
				FArticyImportProgress::Get().Fail(LOCTEXT("FullReimportRequiresFullExportShort",
					"No full articy export found. Selective exports can only be used with Import Changes."));
				if (!GIsRunningUnattendedScript)
				{
					FMessageDialog::Open(EAppMsgType::Ok, Message);
				}
				return -1;
			}
		}
	}

	const EImportDataEnsureResult Result = EnsureImportDataAsset(&ImportData);
	if (Result == Failure)
	{
		return -1;
	}

	ImportData->Settings.GlobalVariablesHash.Reset();
	ImportData->Settings.ObjectDefinitionsHash.Reset();
	ImportData->Settings.ObjectDefinitionsTextHash.Reset();
	ImportData->Settings.ScriptFragmentsHash.Reset();
	ImportData->PackageDefs.ResetPackages();

	// Stamp upfront so the nested ReimportChanges does not re-detect an upgrade.
	ImportData->LastImporterPluginVersion = GetCurrentPluginVersion();

	return ReimportChanges(ImportData);
}

/**
 * Reimports changes from the Articy data without resetting all data.
 *
 * @param ImportData The Articy import data object to reimport.
 * @return The number of changes reimported, or -1 if the operation failed.
 */
int32 FArticyEditorFunctionLibrary::ReimportChanges(UArticyImportData* ImportData)
{
	FArticyImportScope ImportScope(EArticyImportKind::ImportChanges);

	const EImportDataEnsureResult Result = EnsureImportDataAsset(&ImportData);
	// if we generated the import data asset we will cause a full reimport, so stop here
	if (Result == EImportDataEnsureResult::Generation)
	{
		return 0;
	}
	if (Result == EImportDataEnsureResult::Failure)
	{
		return -1;
	}

	// Plugin upgrade: escalate to a full reimport.
	const FString CurrentPluginVersion = GetCurrentPluginVersion();
	const bool bHadPriorImport = !ImportData->GetProject().Guid.IsEmpty();
	if (bHadPriorImport && !ImportData->LastImporterPluginVersion.Equals(CurrentPluginVersion))
	{
		UE_LOG(LogArticyEditor, Log,
			TEXT("Articy importer plugin upgraded (was '%s', now '%s'); forcing full reimport."),
			*ImportData->LastImporterPluginVersion, *CurrentPluginVersion);
		// The reimport below hot-reloads regenerated code; advise a restart before Play.
		ShowPluginUpgradeRestartNotice();
		return ForceCompleteReimport(ImportData);
	}

	TArray<FString> ArticyImportFiles;
	// path is virtual in the beginning
	const FString ArticyDirectory = GetDefault<UArticyPluginSettings>()->ArticyDirectory;
	// remove /Game/ so that the non-virtual part remains
	FString ArticyDirectoryNonVirtual = ArticyDirectory;
	ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/Game"));
	ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/"));
	const FString AbsoluteDirectoryPath =
		IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(
			*(FPaths::ProjectContentDir() + ArticyDirectoryNonVirtual));
	IFileManager::Get().FindFiles(ArticyImportFiles, *AbsoluteDirectoryPath, TEXT("articyue"));

	if (ArticyImportFiles.Num() > 1)
	{
		const bool bOk = ImportAllArticyFilesIntoExistingImportData(
			ImportData, AbsoluteDirectoryPath, ArticyImportFiles);

		return bOk ? 0 : -1;
	}

	const auto& Factory = NewObject<UArticyJSONFactory>();
	if (Factory)
	{
		return Factory->Reimport(ImportData) - 1;
		//GC will destroy factory
	}

	return -1;
}

/**
 * Regenerates assets from the given Articy import data.
 *
 * @param ImportData The Articy import data object from which assets are regenerated.
 * @return -1 if the operation failed.
 */
int32 FArticyEditorFunctionLibrary::RegenerateAssets(UArticyImportData* ImportData)
{
	FArticyImportScope ImportScope(EArticyImportKind::RegenerateAssets);

	const EImportDataEnsureResult Result = EnsureImportDataAsset(&ImportData);
	if (Result == EImportDataEnsureResult::Failure)
	{
		UE_LOG(LogArticyEditor, Error, TEXT("RegenerateAssets: could not load import data"));
		return -1;
	}

	// Always generate assets, even if we just created the import data
	CodeGenerator::GenerateAssets(ImportData);
	FArticyImportProgress::Get().Finish();

	return 0;
}

/**
 * Ensures that the Articy import data asset is valid and available.
 * Generates a new import data asset if necessary.
 *
 * @param ImportData A pointer to a pointer of the Articy import data object.
 * @return The result of the ensure operation.
 */
EImportDataEnsureResult FArticyEditorFunctionLibrary::EnsureImportDataAsset(UArticyImportData** ImportData)
{
	EImportDataEnsureResult Result;

	if (*ImportData)
	{
		Result = Success;
	}
	else
	{
		TWeakObjectPtr<UArticyImportData> ImportDataAsset = UArticyImportData::GetImportData();

		if (!ImportDataAsset.IsValid())
		{
			UE_LOG(LogArticyEditor, Warning, TEXT("Attempting to create from .articyue export file"));
			ImportDataAsset = GenerateImportDataAsset();

			if (ImportDataAsset.IsValid())
			{
				*ImportData = ImportDataAsset.Get();
				Result = Generation;
			}
			else
			{
				Result = Failure;
			}
		}
		else
		{
			*ImportData = ImportDataAsset.Get();
			Result = AssetRegistry;
		}
	}

	return Result;
}

bool FArticyEditorFunctionLibrary::ImportAllArticyFilesIntoExistingImportData(
	UArticyImportData* ImportData,
	const FString& AbsoluteDirectoryPath,
	const TArray<FString>& ArticyImportFiles)
{
	if (!ImportData) return false;

	UArticyJSONFactory* Factory = NewObject<UArticyJSONFactory>();
	if (!Factory) return false;

	// Choose base file
	FString BaseArticyFile;
	if (ArticyImportFiles.Num() == 1)
	{
		BaseArticyFile = ArticyImportFiles[0];
	}
	else
	{
		for (const FString& Candidate : ArticyImportFiles)
		{
			const FString FullCandidatePath = AbsoluteDirectoryPath / Candidate;
			if (UArticyJSONFactory::IsFullArticyExport(FullCandidatePath))
			{
				BaseArticyFile = Candidate;
				break;
			}
		}

		if (BaseArticyFile.IsEmpty())
		{
			BaseArticyFile = ArticyImportFiles[0];
		}
	}

	// Multi-file merge mode
	ImportData->bMultiFileMerge = true;
	ImportData->bDeferGeneration = true;
	FArticyImportProgress::Get().SetExpectedFileCount(ArticyImportFiles.Num());

	// Drop stale entries so auto-reimport matches only the current export set.
	if (ImportData->ImportData)
	{
		ImportData->ImportData->SourceData.SourceFiles.Reset();
	}

	const FString BaseFullPath = AbsoluteDirectoryPath / BaseArticyFile;
	if (!Factory->ImportFromFile(BaseFullPath, ImportData))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Failed to import base file '%s'."), *BaseFullPath);
		FArticyImportProgress::Get().Fail(FText::Format(LOCTEXT("BaseFileUnreadable", "The export file {0} could not be read."), FText::FromString(BaseArticyFile)));
		return false;
	}

	for (const FString& File : ArticyImportFiles)
	{
		if (File == BaseArticyFile) continue;

		const FString FullPath = AbsoluteDirectoryPath / File;
		UE_LOG(LogArticyEditor, Log, TEXT("Merging '%s'..."), *FullPath);

		if (!Factory->ImportFromFile(FullPath, ImportData))
		{
			UE_LOG(LogArticyEditor, Warning, TEXT("Failed to merge '%s'."), *FullPath);
		}
	}

	ImportData->bDeferGeneration = false;

	const bool bAllowRemovalFinal = false;
	if (!ImportData->FinalizeImport(bAllowRemovalFinal))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("FinalizeImport failed."));
		return false;
	}

	// Mark dirty + save existing package
	UPackage* Outer = ImportData->GetOutermost();
	Outer->MarkPackageDirty();

	TArray<UPackage*> FailedToSavePackages;
	FEditorFileUtils::PromptForCheckoutAndSave({ Outer }, false, false, &FailedToSavePackages);

	if (FailedToSavePackages.Contains(Outer))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Package failed to save: %s"), *Outer->GetName());
		return false;
	}

	return true;
}

/**
 * Generates a new Articy import data asset.
 * Searches for an existing .articyue file in the specified directory and imports it.
 *
 * @return A pointer to the generated Articy import data asset, or nullptr if the operation failed.
 */
UArticyImportData* FArticyEditorFunctionLibrary::GenerateImportDataAsset()
{
	UArticyJSONFactory* Factory = NewObject<UArticyJSONFactory>();

	TArray<FString> ArticyImportFiles;
	// path is virtual in the beginning
	const FString ArticyDirectory = ForcedArticyDirectory.IsEmpty()
		? GetDefault<UArticyPluginSettings>()->ArticyDirectory
		: ForcedArticyDirectory;
	// remove /Game/ so that the non-virtual part remains
	FString ArticyDirectoryNonVirtual = ArticyDirectory;
	ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/Game"));
	ArticyDirectoryNonVirtual.RemoveFromStart(TEXT("/"));
	// attach the non-virtual path to the content directory, then convert it to absolute
	const FString AbsoluteDirectoryPath =
		IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(
			*(FPaths::ProjectContentDir() + ArticyDirectoryNonVirtual));

	IFileManager::Get().FindFiles(ArticyImportFiles, *AbsoluteDirectoryPath, TEXT("articyue"));
	if (ArticyImportFiles.Num() == 0)
	{
		UE_LOG(LogArticyEditor, Error,
			TEXT("Failed creation of import data asset. No .articyue file found in directory %s. Please check the plugin settings for the correct articy directory and try again."),
			*ArticyDirectory);
		FArticyImportProgress::Get().Fail(FText::Format(LOCTEXT("NoExportInDirectory",
			"No .articyue export file found in {0}. Check the articy directory in the plugin settings."), FText::FromString(ArticyDirectory)));
		return nullptr;
	}
	FArticyImportProgress::Get().SetExpectedFileCount(ArticyImportFiles.Num());

	// Choose a base file for initial asset creation
	FString BaseArticyFile;

	if (ArticyImportFiles.Num() == 1)
	{
		BaseArticyFile = ArticyImportFiles[0];
	}
	else
	{
		// Prefer a full export as the base (all packages IsIncluded == true)
		for (const FString& Candidate : ArticyImportFiles)
		{
			const FString FullCandidatePath = AbsoluteDirectoryPath / Candidate;
			if (UArticyJSONFactory::IsFullArticyExport(FullCandidatePath))
			{
				BaseArticyFile = Candidate;
				UE_LOG(LogArticyEditor, Log,
					TEXT("Selected %s as base Articy export for import data asset."),
					*BaseArticyFile);
				break;
			}
		}

		if (BaseArticyFile.IsEmpty())
		{
			// Fallback: just pick the first file
			BaseArticyFile = ArticyImportFiles[0];
			UE_LOG(LogArticyEditor, Warning,
				TEXT("Multiple .articyue files found but no full export detected; using %s as base."),
				*BaseArticyFile);
		}
	}

	const FString BaseFileName = FPaths::GetBaseFilename(BaseArticyFile, false);
	const FString PackagePath = ArticyDirectory + TEXT("/") + BaseFileName;
	const FString CleanedPackagePath =
		PackagePath.Replace(TEXT(" "), TEXT("_")).Replace(TEXT("."), TEXT("_"));

	// @TODO Engine Versioning
#if ENGINE_MAJOR_VERSION >= 5 || (ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION >= 26)
	UPackage* Outer = CreatePackage(*CleanedPackagePath);
#else
	UPackage* Outer = CreatePackage(nullptr, *CleanedPackagePath);
#endif

	Outer->FullyLoad();

	// Create the asset without importing yet
	const FName AssetName(*FPaths::GetBaseFilename(CleanedPackagePath));
	UArticyImportData* ImportData = NewObject<UArticyImportData>(
		Outer,
		UArticyImportData::StaticClass(),
		AssetName,
		RF_Standalone | RF_Public
	);

	if (!ImportData)
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Failed to create empty import data asset."));
		return nullptr;
	}

	// Ensure it shows up in content browser
	FAssetRegistryModule::AssetCreated(ImportData);
	Outer->MarkPackageDirty();

	// Multi-file merge mode: merge only, no generation during merges
	ImportData->bMultiFileMerge = true;
	ImportData->bDeferGeneration = true;

	// Import base first
	const FString BaseFullPath = AbsoluteDirectoryPath / BaseArticyFile;
	if (!Factory->ImportFromFile(BaseFullPath, ImportData))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Failed to import base file '%s'."), *BaseFullPath);
		FArticyImportProgress::Get().Fail(FText::Format(LOCTEXT("BaseFileUnreadable", "The export file {0} could not be read."), FText::FromString(BaseArticyFile)));
		return nullptr;
	}

	// Merge remaining files
	for (const FString& File : ArticyImportFiles)
	{
		if (File == BaseArticyFile) continue;

		const FString FullPath = AbsoluteDirectoryPath / File;
		UE_LOG(LogArticyEditor, Log, TEXT("Merging '%s'..."), *FullPath);

		if (!Factory->ImportFromFile(FullPath, ImportData))
		{
			UE_LOG(LogArticyEditor, Warning, TEXT("Failed to merge '%s'."), *FullPath);
		}
	}

	ImportData->bDeferGeneration = false;
	const bool bAllowRemovalFinal = false;

	if (!ImportData->FinalizeImport(bAllowRemovalFinal))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("FinalizeImport failed."));
		return nullptr;
	}

	// Save the resulting combined import data asset
	TArray<UPackage*> FailedToSavePackages;
	FEditorFileUtils::PromptForCheckoutAndSave({ Outer }, false, false, &FailedToSavePackages);

	UE_LOG(LogArticyEditor, Warning,
		TEXT("Successfully created import data asset from '%s' and merged %d additional file(s)."),
		*BaseArticyFile, ArticyImportFiles.Num() - 1);

	return ImportData;
}

#undef LOCTEXT_NAMESPACE
