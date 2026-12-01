//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#include "CodeGenerator.h"
#include "ArticyImportData.h"
#include "ArticyImportProgress.h"
#include "DatabaseGenerator.h"
#include "GlobalVarsGenerator.h"
#include "InterfacesGenerator.h"
#include "Developer/HotReload/Public/IHotReload.h"
#include "ArticyGlobalVariables.h"
#include "ObjectDefinitionsGenerator.h"
#include "PackagesGenerator.h"
#include "ArticyDatabase.h"
#include "ExpressoScriptsGenerator.h"
#include "FileHelpers.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "ArticyEditorModule.h"
#include "ArticyPluginSettings.h"
#include "ArticyTypeGenerator.h"
#include "ArticyLocalizerGenerator.h"
#include "AssetToolsModule.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectHash.h"
#include "Misc/FileHelper.h"
#include "ObjectTools.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "Dialogs/Dialogs.h"
#include "ISourceControlModule.h"
#if WITH_LIVE_CODING && ENGINE_MAJOR_VERSION == 4
#include "Windows/LiveCoding/Public/ILiveCodingModule.h"
#endif

//---------------------------------------------------------------------------//
//---------------------------------------------------------------------------//
//---------------------------------------------------------------------------// 
#define LOCTEXT_NAMESPACE "CodeGenerator"

TMap<FString, FString> CodeGenerator::CachedFiles;

/**
 * @brief Retrieves the main source folder for all generated code.
 *
 * The source folder is determined based on the game's source directory and project name.
 *
 * @return The path to the source folder.
 */
FString CodeGenerator::GetSourceFolder()
{
	return FPaths::GameSourceDir() / FApp::GetProjectName() / TEXT("ArticyGenerated");
}

/**
 * @brief Gets the filename for the generated interfaces based on import data.
 *
 * @param Data The import data containing project details.
 * @return The filename for the generated interfaces.
 */
FString CodeGenerator::GetGeneratedInterfacesFilename(const UArticyImportData* Data)
{
	return Data->GetProject().TechnicalName + "Interfaces";
}

/**
 * @brief Gets the filename for the generated types based on import data.
 *
 * @param Data The import data containing project details.
 * @return The filename for the generated types.
 */
FString CodeGenerator::GetGeneratedTypesFilename(const UArticyImportData* Data)
{
	return Data->GetProject().TechnicalName + "ArticyTypes";
}

/**
 * @brief Gets the class name for global variables based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for global variables.
 */
FString CodeGenerator::GetGlobalVarsClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "GlobalVariables";
}

/**
 * @brief Gets the class name for a global variable namespace based on import data.
 *
 * @param Data The import data containing project details.
 * @param Namespace The namespace for the global variables.
 * @return The class name for the global variable namespace.
 */
FString CodeGenerator::GetGVNamespaceClassname(const UArticyImportData* Data, const FString& Namespace)
{
	return "U" + Data->GetProject().TechnicalName + Namespace + "Variables";
}

/**
 * @brief Gets the class name for the database based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for the database.
 */
FString CodeGenerator::GetDatabaseClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "Database";
}

/**
 * @brief Gets the class name for the methods provider based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for the methods provider.
 */
FString CodeGenerator::GetMethodsProviderClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "MethodsProvider";
}

/**
 * @brief Gets the class name for expresso scripts based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for expresso scripts.
 */
FString CodeGenerator::GetExpressoScriptsClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "ExpressoScripts";
}

/**
 * @brief Gets the class name for a feature interface based on import data.
 *
 * @param Data The import data containing project details.
 * @param Feature The feature definition.
 * @param bOmittPrefix Whether to omit the "I" prefix.
 * @return The class name for the feature interface.
 */
FString CodeGenerator::GetFeatureInterfaceClassName(const UArticyImportData* Data, const FArticyTemplateFeatureDef& Feature, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "I") + Data->GetProject().TechnicalName + "ObjectWith" + Feature.GetTechnicalName() + "Feature";
}

/**
 * @brief Gets the class name for the Articy type system based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for the Articy type system.
 */
FString CodeGenerator::GetArticyTypeClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "TypeSystem";
}

/**
 * @brief Gets the class name for the Articy localizer system based on import data.
 *
 * @param Data The import data containing project details.
 * @param bOmittPrefix Whether to omit the "U" prefix.
 * @return The class name for the Articy localizer system.
 */
FString CodeGenerator::GetArticyLocalizerClassname(const UArticyImportData* Data, const bool bOmittPrefix)
{
	return (bOmittPrefix ? "" : "U") + Data->GetProject().TechnicalName + "LocalizerSystem";
}

/**
 * @brief Deletes generated code files in the source folder.
 *
 * If the filename is empty, deletes the entire folder recursively.
 *
 * @param Filename The name of the file to delete, or empty to delete the whole folder.
 * @return true if the deletion was successful, false otherwise.
 */
bool CodeGenerator::DeleteGeneratedCode(const FString& Filename)
{
	if (Filename.IsEmpty())
		return FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*GetSourceFolder());

	return FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*(GetSourceFolder() / Filename));
}

/**
 * @brief Deletes extra generated code files that are not in the provided list.
 *
 * Iterates through the source folder and deletes files not matching any prefix from the generated files list.
 *
 * @param GeneratedFiles A list of prefixes for the generated files to keep.
 * @return true if all non-matching files were successfully deleted, false otherwise.
 */
bool CodeGenerator::DeleteExtraCode(const TArray<FString>& GeneratedFiles)
{
	const auto& SourceFolder = GetSourceFolder();
	IFileManager& FileManager = IFileManager::Get();

	// Create a directory visitor class
	class FDirectoryVisitor : public IPlatformFile::FDirectoryVisitor
	{
	public:
		TArray<FString> const& GeneratedFiles;
		IFileManager& FileManager;

		FDirectoryVisitor(TArray<FString> const& InGeneratedFiles, IFileManager& InFileManager)
			: GeneratedFiles(InGeneratedFiles), FileManager(InFileManager) {}

		virtual bool Visit(const TCHAR* FilenameOrDirectory, bool bIsDirectory) override
		{
			if (bIsDirectory)
			{
				// Continue searching
				return true;
			}

			FString FilePath(FilenameOrDirectory);
			FString FileName = FPaths::GetCleanFilename(FilePath);

			// Only applies to .h files - though there should not be anything else
			if (FileName.EndsWith(TEXT(".h")))
			{
				// Check if the filename starts with any of the strings from the generated files
				bool bShouldKeep = false;
				for (const FString& Prefix : GeneratedFiles)
				{
					if (FileName.StartsWith(Prefix))
					{
						bShouldKeep = true;
						break;
					}
				}

				// Delete file if it does not match any prefix
				if (!bShouldKeep)
				{
					return FileManager.Delete(*FilePath);
				}
			}

			// Continue searching
			return true;
		}
	};

	// Use the directory visitor to iterate through the files in the source folder
	FDirectoryVisitor Visitor(GeneratedFiles, FileManager);
	return FileManager.IterateDirectory(*SourceFolder, Visitor);
}

/**
 * @brief Caches the content of code files in the source folder.
 *
 * Loads the content of each file into memory for later restoration if needed.
 */
void CodeGenerator::CacheCodeFiles()
{
	TArray<FString> FileNames;
	IFileManager::Get().FindFiles(FileNames, *GetSourceFolder());
	TArray<FString> FileContents;
	FileContents.SetNumZeroed(FileNames.Num());

	for (int32 i = 0; i < FileNames.Num(); i++)
	{
		FileNames[i] = GetSourceFolder() / FileNames[i];
	}

	for (int32 i = 0; i < FileNames.Num(); i++)
	{
		FFileHelper::LoadFileToString(FileContents[i], *FileNames[i]);
		CachedFiles.Add(FileNames[i], FileContents[i]);
	}
}

/**
 * @brief Generates code files based on the provided import data.
 *
 * This function manages the code generation process for various components such as global variables, databases, and scripts.
 *
 * @param Data The import data used for code generation.
 * @return true if code was generated successfully, false otherwise.
 */
bool CodeGenerator::GenerateCode(UArticyImportData* Data, bool bAllowRemoval)
{
	if (!Data)
		return false;

	bool bCodeGenerated = false;
	FArticyImportProgress& Progress = FArticyImportProgress::Get();

	CacheCodeFiles();

	// Generate all files if ObjectDefs or GVs changed
	if (Data->GetSettings().DidObjectDefsOrGVsChange())
	{
		FArticyImportStageScope StageScope(EArticyImportStage::GenerateCode, 7.f);
		TArray<FString> OutFiles;
		FString OutFile;

		Progress.Step(LOCTEXT("WritingGlobalVariables", "Writing global variables"));
		GlobalVarsGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		Progress.Step(LOCTEXT("WritingDatabase", "Writing database"));
		DatabaseGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		Progress.Step(LOCTEXT("WritingInterfaces", "Writing interfaces"));
		InterfacesGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		Progress.Step(LOCTEXT("WritingObjectTypes", "Writing object types"));
		ObjectDefinitionsGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		/* Generate scripts as well due to them including the generated global variables
		 * if we remove a GV set but don't regenerate expresso scripts, the resulting class won't compile */
		Progress.Step(LOCTEXT("WritingExpressoScripts", "Writing expresso scripts"));
		ExpressoScriptsGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		Progress.Step(LOCTEXT("WritingTypeSystem", "Writing type system"));
		ArticyTypeGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);
		Progress.Step(LOCTEXT("WritingLocalizer", "Writing localizer"));
		ArticyLocalizerGenerator::GenerateCode(Data, OutFile);
		OutFiles.Add(OutFile);

		Progress.SetSummary(EArticyImportStage::GenerateCode, FText::Format(
			LOCTEXT("GenerateCodeSummary", "{0} {0}|plural(one=file,other=files) in Source/{1}/ArticyGenerated"), OutFiles.Num(), FText::FromString(FApp::GetProjectName())));

		bCodeGenerated = true;
		if (bAllowRemoval)
		{
			DeleteExtraCode(OutFiles);
		}
	}
	// If object defs or GVs didn't change, but scripts changed, regenerate only expresso scripts
	else if (Data->GetSettings().DidScriptFragmentsChange())
	{
		FArticyImportStageScope StageScope(EArticyImportStage::GenerateCode, 1.f);
		Progress.Step(LOCTEXT("WritingExpressoScripts", "Writing expresso scripts"));

		FString OutFile;
		ExpressoScriptsGenerator::GenerateCode(Data, OutFile);
		Progress.SetSummary(EArticyImportStage::GenerateCode, LOCTEXT("GenerateScriptsSummary", "Expresso scripts only"));
		bCodeGenerated = true;
	}

	return bCodeGenerated;
}

/**
 * @brief Initiates the recompilation process for the generated code.
 *
 * @param Data The import data used for recompilation.
 */
void CodeGenerator::Recompile(UArticyImportData* Data)
{
	Compile(Data);
}

/**
 * @brief Deletes generated assets not retained by the package definitions.
 *
 * Match key is FArticyId; falls back to Name for pre-1.6.0 assets without PackageId.
 *
 * @param PackageDefs The package definitions used to determine which assets to delete.
 * @return true if all invalid assets were successfully deleted, false otherwise.
 */
bool CodeGenerator::DeleteGeneratedAssets(const FArticyPackageDefs& PackageDefs)
{
	FAssetRegistryModule& AssetRegistry = FModuleManager::Get().GetModuleChecked<FAssetRegistryModule>("AssetRegistry");
	TArray<FAssetData> OutAssets;
	AssetRegistry.Get().GetAssetsByPath(FName(*ArticyHelpers::GetArticyGeneratedFolder()), OutAssets, true, false);

	TArray<UObject*> ExistingAssets;
	TArray<FAssetData> InvalidAssets;
	for (const FAssetData& Data : OutAssets)
	{
		if (Data.IsValid())
		{
			// Classify via the registry, not GetAsset(): loading a just-hot-reloaded
			// generated-class asset crashes in UObjectAnnotation.
			const UClass* AssetClass = Data.GetClass();

			// No resolvable class = generated code was deleted.
			if (!AssetClass)
			{
				InvalidAssets.Add(Data);
				continue;
			}

			if (!AssetClass->IsChildOf(UArticyPackage::StaticClass()) &&
				!AssetClass->IsChildOf(UArticyObject::StaticClass()))
			{
				continue;
			}

			UObject* Asset = Data.GetAsset();
			if (!Asset)
			{
				InvalidAssets.Add(Data);
				continue;
			}

			bool ExcludeAsset = false;

			// Match by PackageId; fall back to Name for legacy assets.
			FArticyId TargetPackageId;
			FString TargetPackageName = TEXT("");

			if (const UArticyPackage* PackageAsset = Cast<UArticyPackage>(Asset))
			{
				TargetPackageId = PackageAsset->PackageId;
				TargetPackageName = PackageAsset->Name;
			}
			else if (const UArticyObject* ArticyObject = Cast<UArticyObject>(Asset))
			{
				if (const UArticyPackage* ParentPackage = Cast<UArticyPackage>(ArticyObject->GetOuter()))
				{
					TargetPackageId = ParentPackage->PackageId;
					TargetPackageName = ParentPackage->Name;
				}
			}

			const bool bHasId = !TargetPackageId.IsNull();
			if (bHasId || !TargetPackageName.IsEmpty())
			{
				for (const FArticyPackageDef& PackageDef : PackageDefs.GetPackages())
				{
					if (PackageDef.GetIsIncluded())
						continue;

					const bool bMatches = bHasId
						? (PackageDef.GetId() == TargetPackageId)
						: TargetPackageName.Equals(PackageDef.GetName());

					if (bMatches)
					{
						ExcludeAsset = true;
						break;
					}
				}
			}

			if (!ExcludeAsset)
			{
				ExistingAssets.Add(Asset);
			}
		}
	}

	bool bInvalidDeletionSuccess = true;
	if (InvalidAssets.Num() > 0)
	{
		bInvalidDeletionSuccess = InvalidAssets.Num() == ObjectTools::DeleteAssets(InvalidAssets, false);
	}

	if (ExistingAssets.Num() > 0)
	{
		// Sever strong UArticyPackage::Assets references first; a stale package still
		// pointing at a doomed sub-object triggers the "asset is in use" dialog.
		TSet<UObject*> Doomed(ExistingAssets);
		for (UObject* Asset : ExistingAssets)
		{
			if (UArticyPackage* Pack = Cast<UArticyPackage>(Asset))
			{
				TArray<UObject*> Inner;
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8)
				GetObjectsWithOuter(Pack, Inner, EGetObjectsFlags::None);
#else
				GetObjectsWithOuter(Pack, Inner, false);
#endif
				Doomed.Append(Inner);
				Pack->Clear();
			}
		}

		// A surviving package may still list a doomed sub-object; strip it.
		for (const FAssetData& AD : OutAssets)
		{
			if (!AD.IsValid())
				continue;

			// Same crash guard as above.
			const UClass* AssetClass = AD.GetClass();
			if (!AssetClass || !AssetClass->IsChildOf(UArticyPackage::StaticClass()))
				continue;

			UArticyPackage* Pack = Cast<UArticyPackage>(AD.GetAsset());
			if (!Pack || Doomed.Contains(Pack))
				continue;

			for (UArticyObject* Sub : Pack->GetAssets())
			{
				if (Sub && Doomed.Contains(Sub))
					Pack->RemoveAsset(Sub);
			}
		}

		return ObjectTools::ForceDeleteObjects(ExistingAssets, false) > 0 && bInvalidDeletionSuccess;
	}

	// Returns true if there is nothing to delete to not trigger the ensure
	return true;
}

/**
 * @brief Migrates package assets to the canonical Id-based path (GetAssetFileName).
 *
 * Match by PackageId; falls back to Name for legacy assets pre-Id naming.
 *
 * @param PackageDefs The package definitions containing the canonical Id-based names.
 * @return true if all renaming operations succeeded, false otherwise.
 */
bool CodeGenerator::RenameGeneratedAssets(const FArticyPackageDefs& PackageDefs)
{
	const FAssetRegistryModule& AssetRegistry = FModuleManager::Get().GetModuleChecked<FAssetRegistryModule>("AssetRegistry");
	TArray<FAssetData> OutAssets;
	AssetRegistry.Get().GetAssetsByPath(FName(*ArticyHelpers::GetArticyGeneratedFolder()), OutAssets, true, false);

	// GetPackages() returns by value; bind to a local so MatchingDef doesn't dangle.
	const TArray<FArticyPackageDef> AllPackageDefs = PackageDefs.GetPackages();

	for (const FAssetData& Data : OutAssets)
	{
		if (Data.IsValid())
		{
			// Only packages are renamed. Filter via the registry, not GetAsset():
			// loading a just-hot-reloaded generated-class asset crashes in
			// UObjectAnnotation.
			const UClass* AssetClass = Data.GetClass();
			if (!AssetClass || !AssetClass->IsChildOf(UArticyPackage::StaticClass()))
			{
				continue;
			}

			UArticyPackage* PackageAsset = Cast<UArticyPackage>(Data.GetAsset());
			if (!PackageAsset)
			{
				continue;
			}

			// Match by PackageId; fall back to Name for legacy assets.
			const FArticyPackageDef* MatchingDef = nullptr;
			for (const FArticyPackageDef& PackageDef : AllPackageDefs)
			{
				if (!PackageAsset->PackageId.IsNull())
				{
					if (PackageDef.GetId() == PackageAsset->PackageId)
					{
						MatchingDef = &PackageDef;
						break;
					}
				}
				else if (PackageDef.GetName().Equals(PackageAsset->Name))
				{
					MatchingDef = &PackageDef;
					break;
				}
			}

			if (!MatchingDef)
			{
				continue;
			}

			// RenameAssets wants the destination folder, not the package's long name.
			// Passing the long name nested assets an extra "/Pkg_<Id>" level, leaving a
			// stale duplicate that diverges from what GeneratePackageAsset recreates.
			const FString CanonicalName = MatchingDef->GetAssetFileName();
			const FString CanonicalPackageName = ArticyHelpers::GetArticyGeneratedFolder() / MatchingDef->GetFolder();
			const FString CanonicalFolder = FPackageName::GetLongPackagePath(CanonicalPackageName);
			const FString CurrentName = PackageAsset->GetName();
			const FString CurrentFolder = FPackageName::GetLongPackagePath(PackageAsset->GetOutermost()->GetName());

			if (CanonicalName.Equals(CurrentName) && CanonicalFolder.Equals(CurrentFolder))
			{
				continue;
			}

			// Canonical path already taken: this is a stale duplicate. Renaming would
			// only make a "_1" clone, so clear it and let DeleteGeneratedAssets remove it.
			const FString CanonicalObjectPath = CanonicalPackageName + TEXT(".") + CanonicalName;
			if (UArticyPackage* CanonicalExisting = LoadObject<UArticyPackage>(nullptr, *CanonicalObjectPath))
			{
				if (CanonicalExisting != PackageAsset)
				{
					PackageAsset->Clear();
					PackageAsset->MarkPackageDirty();
					continue;
				}
			}

			FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
			TArray<FAssetRenameData> AssetsAndNames;
			new(AssetsAndNames)FAssetRenameData(PackageAsset, CanonicalFolder, CanonicalName);
			AssetToolsModule.Get().RenameAssets(AssetsAndNames);

			FAssetRegistryModule::AssetRenamed(PackageAsset, CurrentFolder / CurrentName);
			PackageAsset->MarkPackageDirty();
			PackageAsset->GetOuter()->MarkPackageDirty();
		}
	}

	// Returns true if there are no failures
	return true;
}

/**
 * @brief Removes empty package subfolders left by older (mis-nested) imports.
 *
 * Only directories that recursively contain no files are removed.
 *
 * @return true if the cleanup ran (or had nothing to do), false on failure.
 */
bool CodeGenerator::CleanupEmptyPackageFolders()
{
	const FString PackagesLong = ArticyHelpers::GetArticyGeneratedFolder() / TEXT("Packages");

	FString PackagesDir;
	if (!FPackageName::TryConvertLongPackageNameToFilename(PackagesLong, PackagesDir))
	{
		return false;
	}

	IFileManager& FileManager = IFileManager::Get();
	if (!FileManager.DirectoryExists(*PackagesDir))
	{
		return true;
	}

	// Immediate subdirectories of .../Generated/Packages.
	TArray<FString> SubDirs;
	FileManager.FindFiles(SubDirs, *(PackagesDir / TEXT("*")), false, true);

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");

	for (const FString& SubDir : SubDirs)
	{
		const FString AbsSubDir = PackagesDir / SubDir;

		// Skip folders that still hold any file.
		TArray<FString> Files;
		FileManager.FindFilesRecursive(Files, *AbsSubDir, TEXT("*"), true, false);
		if (Files.Num() > 0)
		{
			continue;
		}

		if (FileManager.DeleteDirectory(*AbsSubDir, false, true))
		{
			AssetRegistryModule.Get().RemovePath(PackagesLong / SubDir);
		}
		else
		{
			UE_LOG(LogArticyEditor, Warning, TEXT("Could not remove empty Articy package folder %s."), *AbsSubDir);
		}
	}

	return true;
}

/**
 * @brief Compiles the generated code using the hot-reload interface.
 *
 * This function handles the compilation process, including handling any failures.
 *
 * @param Data The import data used for compilation.
 */
void CodeGenerator::Compile(UArticyImportData* Data)
{
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	Progress.EnterStage(EArticyImportStage::Compile);

#if WITH_LIVE_CODING && ENGINE_MAJOR_VERSION == 4
	ILiveCodingModule& LiveCodingModule = FModuleManager::LoadModuleChecked<ILiveCodingModule>("LiveCoding");
	if (LiveCodingModule.IsEnabledForSession())
	{
		// Cancel
		FText ErrorTitle = FText(LOCTEXT("LiveCodingErrorTitle", "Disable Experimental Live Coding"));
		FText ErrorText = FText(LOCTEXT("LiveCodingErrorMessage", "Unable to reimport Articy:Draft project changes because Experimental Live Coding is enabled. Please disable Live Coding and run a Full Reimport to continue."));
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
		EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, ErrorText, ErrorTitle);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
		EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, ErrorText, ErrorTitle);
#else
		EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, ErrorText, &ErrorTitle);
#endif
		Progress.Fail(ErrorText);
		return;
	}
#endif

	bool bWaitingForOtherCompile = false;

	// We can only hot-reload via DoHotReloadFromEditor when we already had code in our project
	IHotReloadInterface& HotReloadSupport = FModuleManager::LoadModuleChecked<IHotReloadInterface>("HotReload");
	if (HotReloadSupport.IsCurrentlyCompiling())
	{
		bWaitingForOtherCompile = true;
		UE_LOG(LogArticyEditor, Warning, TEXT("Already compiling, waiting until it's done."));
	}

	static FDelegateHandle AfterCompileLambda;
	if (AfterCompileLambda.IsValid())
	{
#if ENGINE_MAJOR_VERSION >= 5
		FCoreUObjectDelegates::ReloadCompleteDelegate.Remove(AfterCompileLambda);
#else
		IHotReloadModule::Get().OnHotReload().Remove(AfterCompileLambda);
#endif
		AfterCompileLambda.Reset();
	}

#if ENGINE_MAJOR_VERSION >= 5
	AfterCompileLambda = FCoreUObjectDelegates::ReloadCompleteDelegate.AddLambda([=](EReloadCompleteReason ReloadCompleteReason)
		{
			OnCompiled(Data);
		});
#else
	AfterCompileLambda = IHotReloadModule::Get().OnHotReload().AddLambda([=](bool bWasTriggeredAutomatically)
		{
			OnCompiled(Data);
		});
#endif


	// Register a lambda to handle failure in code generation (compilation failed due to generated Articy code)
	// Detection of faulty Articy code is a heuristic and not optimal!
	static FDelegateHandle RestoreCachedVersionHandle;
	if (RestoreCachedVersionHandle.IsValid())
	{
		IHotReloadModule::Get().OnModuleCompilerFinished().Remove(RestoreCachedVersionHandle);
		RestoreCachedVersionHandle.Reset();
	}
	RestoreCachedVersionHandle = IHotReloadModule::Get().OnModuleCompilerFinished().AddLambda([=](const FString& Log, ECompilationResult::Type Type, bool bSuccess)
		{
			FArticyImportProgress& CompileProgress = FArticyImportProgress::Get();
			if (Type == ECompilationResult::Succeeded || Type == ECompilationResult::UpToDate)
			{
				// Do nothing in case compilation succeeded without problems
				CompileProgress.SetActivity(LOCTEXT("ReloadingModule", "Reloading the game module"));
				CompileProgress.SetSummary(EArticyImportStage::Compile, LOCTEXT("CompileSummary", "Game module compiled and reloaded"));
			}
			else if (Type == ECompilationResult::OtherCompilationError)
			{
				/** If compile error is due to Articy, restore the previous data */
				const bool bErrorInGeneratedCode = ParseForError(Log);

				if (bErrorInGeneratedCode)
				{
					CompileProgress.Fail(LOCTEXT("CompileErrorGenerated", "The generated articy code did not compile. The previous import was restored."));
					const bool bCanContinue = RestorePreviousImport(Data, true, Type);
					if (bCanContinue)
					{
						OnCompiled(Data);
					}
				}
				else
				{
					CompileProgress.Fail(LOCTEXT("CompileErrorOther", "The project did not compile because of errors outside the generated articy code. Fix them and import again."));
				}
			}
			// In case the compilation was neither successful nor had compile errors, revert just to be safe
			else
			{
				CompileProgress.Fail(LOCTEXT("CompileAborted", "The compilation did not finish. The previous import was restored."));
				const bool bCanContinue = RestorePreviousImport(Data, true, Type);
				if (bCanContinue)
				{
					OnCompiled(Data);
				}
			}
		});

	if (!bWaitingForOtherCompile)
	{
		Progress.SetActivity(FText::Format(LOCTEXT("CompilingModule", "Compiling {0} (hot reload)"), FText::FromString(FApp::GetProjectName())));
		const ECompilationResult::Type StartResult = HotReloadSupport.DoHotReloadFromEditor(EHotReloadFlags::None /*async*/);
		if (StartResult != ECompilationResult::Succeeded && !HotReloadSupport.IsCurrentlyCompiling())
		{
			Progress.Fail(LOCTEXT("CompileNotStarted", "The compiler could not be started. See the Output Log for details."));
		}
	}
	else
	{
		Progress.SetActivity(LOCTEXT("WaitingForCompile", "Waiting for the running compilation"));
	}
}

/**
 * @brief Generates assets based on the provided import data.
 *
 * This function handles asset generation, including handling renaming and deletion of generated assets.
 *
 * @param Data The import data used for asset generation.
 */
void CodeGenerator::GenerateAssets(UArticyImportData* Data, bool bAllowRemoval)
{
	TGuardValue<bool> GuardIsInitialLoad(GIsInitialLoad, false);

	ensure(Data);

	// Objects dominate the work; the fixed steps get a small share each.
	int32 NumPackages = 0;
	int32 NumObjects = 0;
	for (const FArticyPackageDef& PackDef : Data->GetPackageDefs().GetPackages())
	{
		if (PackDef.GetIsIncluded())
		{
			++NumPackages;
			NumObjects += PackDef.GetModels().Num();
		}
	}
	const float FixedWork = FMath::Max(1.f, NumObjects * 0.02f);

	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	TOptional<FArticyImportStageScope> StageScope;
	StageScope.Emplace(EArticyImportStage::GenerateAssets, 7.f * FixedWork + NumObjects);
	Progress.Step(LOCTEXT("UpdatingExistingAssets", "Updating existing assets"), FixedWork);

	// Compiling is done!
	// Check if UArticyBaseGlobalVariables can be found, otherwise something went wrong!
	const auto& ClassName = GetGlobalVarsClassname(Data, true);
	auto FullClassName = FString::Printf(TEXT("Class'/Script/%s.%s'"), FApp::GetProjectName(), *ClassName);
	if (!ConstructorHelpersInternal::FindOrLoadClass(FullClassName, UArticyGlobalVariables::StaticClass()))
	{
		if (!ensure(ConstructorHelpersInternal::FindOrLoadClass(FullClassName, UArticyGlobalVariables::StaticClass())))
			UE_LOG(LogArticyEditor, Error, TEXT("Could not find generated global variables class after compile!"));
	}

	if (!ensureAlwaysMsgf(RenameGeneratedAssets(Data->GetPackageDefs()),
		TEXT("RenameGeneratedAssets() has failed. The Articy X Importer can not proceed without\n"
			"being able to rename previously generated assets for packages with new names.\n"
			"Please make sure the Generated folder in ArticyContent is editable.")))
	{
		// Failed to rename generated assets. We can't continue
		Progress.Fail(LOCTEXT("RenameAssetsFailed", "Previously generated assets could not be renamed. Make sure the Generated folder in ArticyContent is editable."));
		return;
	}

	Progress.Step(LOCTEXT("RemovingOutdatedAssets", "Removing outdated assets"), FixedWork);
	if (bAllowRemoval && !ensureAlwaysMsgf(DeleteGeneratedAssets(Data->GetPackageDefs()),
		TEXT("DeletedGeneratedAssets() has failed. The Articy X Importer can not proceed without\n"
			"being able to delete the previously generated assets to replace them with new ones.\n"
			"Please make sure the Generated folder in ArticyContent is editable.")))
	{
		// Failed to delete generated assets. We can't continue
		Progress.Fail(LOCTEXT("DeleteAssetsFailed", "Previously generated assets could not be deleted. Make sure the Generated folder in ArticyContent is editable."));
		return;
	}

	Progress.Step(LOCTEXT("RemovingDuplicates", "Removing duplicate objects"), FixedWork);
	TMap<FArticyId, FArticyId> LatestOwnerByObjectId;
	for (const FArticyPackageDef& PackDef : Data->GetPackageDefs().GetPackages())
	{
		if (!PackDef.GetIsIncluded())
			continue;

		const FArticyId PackId = PackDef.GetId();
		for (const FArticyModelDef& Model : PackDef.GetModels())
		{
			LatestOwnerByObjectId.Add(Model.GetId(), PackId);
		}
	}
	Data->SetLatestOwnerByObjectId(MoveTemp(LatestOwnerByObjectId));

	if (!ensureAlwaysMsgf(PurgeDuplicateGeneratedObjects(Data),
		TEXT("Failed to purge duplicate generated Articy objects by ID.")))
	{
		Progress.Fail(LOCTEXT("PurgeDuplicatesFailed", "Duplicate generated articy objects could not be removed."));
		return;
	}

	// Generate the global variables asset
	Progress.Step(LOCTEXT("GeneratingGlobalVariables", "Generating global variables"), FixedWork);
	GlobalVarsGenerator::GenerateAsset(Data);
	// Generate the database asset
	Progress.Step(LOCTEXT("GeneratingDatabase", "Generating database"), FixedWork);
	UArticyDatabase* ArticyDatabase = DatabaseGenerator::GenerateAsset(Data);
	if (!ensureAlwaysMsgf(ArticyDatabase != nullptr, TEXT("Could not create ArticyDatabase asset!")))
	{
		// Somehow, we failed to load the database. We just need to stop right here and right now.
		// In the future, it'd be nice to have a popup or notification here. For now, we'll
		//  have to settle with the ensures.
		Progress.Fail(LOCTEXT("DatabaseAssetFailed", "The articy database asset could not be created."));
		return;
	}
	Progress.Step(LOCTEXT("GeneratingTypeSystem", "Generating type system"), FixedWork);
	ArticyTypeGenerator::GenerateAsset(Data);

	// Generate assets for all the imported objects
	PackagesGenerator::GenerateAssets(Data);
	ArticyDatabase->SetLoadedPackages(Data->GetPackagesDirect());

	// Store the project hierarchy with the database
	Progress.Step(LOCTEXT("StoringHierarchy", "Storing project hierarchy"), FixedWork);
	if (UArticyHierarchyManager* HierarchyManager = ArticyDatabase->GetProjectHierarchy())
	{
		TArray<FArticyHierarchyNodeData> HierarchyNodes;
		Data->GetHierarchy().BuildRuntimeNodes(HierarchyNodes);
		HierarchyManager->SetSerializedNodes(MoveTemp(HierarchyNodes));
	}

	Progress.SetSummary(EArticyImportStage::GenerateAssets, FText::Format(
		LOCTEXT("GenerateAssetsSummary", "{0} {0}|plural(one=package,other=packages), {1} {1}|plural(one=object,other=objects)"), NumPackages, NumObjects));

	// Gather all Articy assets to save them
	StageScope.Reset();
	StageScope.Emplace(EArticyImportStage::SaveAssets, 3.f);
	Progress.Step(LOCTEXT("CollectingAssets", "Collecting assets to save"));

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	TArray<FAssetData> GeneratedAssets;
	AssetRegistryModule.Get().GetAssetsByPath(FName(*ArticyHelpers::GetArticyGeneratedFolder()), GeneratedAssets, true);

	TArray<UPackage*> PackagesToSave;

	PackagesToSave.AddUnique(Data->GetOutermost());
	for (const FAssetData& AssetData : GeneratedAssets)
	{
		// Skip stale on-disk assets; only save what's already in memory.
		if (!AssetData.IsAssetLoaded())
			continue;

		UObject* Asset = AssetData.GetAsset();
		if (!IsValid(Asset))
			continue;

		UPackage* Package = Asset->GetOutermost();
		if (!IsValid(Package) || Package == GetTransientPackage())
			continue;

		PackagesToSave.AddUnique(Package);
	}

	// Check out all the assets we want to save (if source control is enabled)
	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	if (SourceControlProvider.IsEnabled())
	{
		TArray<UPackage*> CheckedOutPackages;
		FEditorFileUtils::CheckoutPackages(PackagesToSave, &CheckedOutPackages, false);
	}

	// Save the packages to disk
	Progress.Step(FText::Format(LOCTEXT("SavingAssets", "Saving {0} asset {0}|plural(one=file,other=files)"), PackagesToSave.Num()));
	for (UPackage* Package : PackagesToSave) { Package->SetDirtyFlag(true); }
	if (!UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, true))
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Failed to save one or more generated Articy packages."));
		Progress.Fail(LOCTEXT("SaveAssetsFailed", "One or more generated asset files could not be saved."));
	}
	Progress.SetSummary(EArticyImportStage::SaveAssets, FText::Format(
		LOCTEXT("SaveAssetsSummary", "{0} asset {0}|plural(one=file,other=files) saved"), PackagesToSave.Num()));

	// Clean up empty package subfolders from older imports.
	Progress.Step(LOCTEXT("CleaningUp", "Cleaning up"));
	CleanupEmptyPackageFolders();

	FArticyEditorModule::Get().OnAssetsGenerated.Broadcast();

	// Update the internal save state of the package settings (add settings for new packages, remove outdated package settings, restore previous settings for still existing packages)
	UArticyPluginSettings* ArticyPluginSettings = GetMutableDefault<UArticyPluginSettings>();
	ArticyPluginSettings->UpdatePackageSettings();
}

/**
 * @brief Callback function called when compilation is completed.
 *
 * This function updates the settings and broadcasts a notification for completed compilation.
 *
 * @param Data The import data used for compilation.
 */
void CodeGenerator::OnCompiled(UArticyImportData* Data)
{
	Data->GetSettings().SetObjectDefinitionsRebuilt();
	Data->GetSettings().SetScriptFragmentsRebuilt();
	// Broadcast that compilation has finished. ArticyImportData will then generate the assets and perform post import operations
	FArticyEditorModule::Get().OnCompilationFinished.Broadcast(Data);
}

/**
 * @brief Parses a log to detect errors related to Articy-generated code.
 *
 * @param Log The compilation log to parse.
 * @return true if errors related to Articy-generated code were found, false otherwise.
 */
bool CodeGenerator::ParseForError(const FString& Log)
{
	TArray<FString> Lines;
	// Parsing into individual FStrings for each line. Using \n as delimiter, should cover both Mac OSX and Windows
	Log.ParseIntoArray(Lines, TEXT("\n"));

	// Heuristic: error due to Articy?
	bool bErrorInGeneratedCode = false;
	for (const FString& Line : Lines)
	{
		if (Line.Contains(TEXT("error")) && Line.Contains(TEXT("ArticyGenerated")))
		{
			bErrorInGeneratedCode = true;
			break;
		}
	}

	return bErrorInGeneratedCode;
}

/**
 * @brief Restores the previous import session, including import data and code.
 *
 * This function attempts to restore cached import data and generated files.
 *
 * @param Data The import data to restore.
 * @param bNotifyUser Whether to notify the user about the restoration process.
 * @param Reason The reason for the restoration (e.g., compilation error).
 * @return true if the restoration was successful, false otherwise.
 */
bool CodeGenerator::RestorePreviousImport(UArticyImportData* Data, const bool& bNotifyUser, ECompilationResult::Type Reason)
{
	ensure(Data);

	const FText ArticyImportErrorText = FText::FromString(TEXT("Articy import error"));
	FText ReasonForRestoreText = FText::FromString(ECompilationResult::ToString(Reason));

	if (!Data->HasCachedVersion())
	{
		const FText CacheNotAvailableText = FText::Format(LOCTEXT("NoCacheAvailable", "Aborting import process. No cache available to restore. Deleting import asset but leaving generated code intact. Please delete manually in Source/ArticyGenerated if necessary and rebuild. Reason: {0}."), ReasonForRestoreText);
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
		EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, CacheNotAvailableText, ArticyImportErrorText);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
		EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheNotAvailableText, ArticyImportErrorText);
#else
		EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheNotAvailableText, &ArticyImportErrorText);
#endif
		ObjectTools::DeleteAssets({ Data }, false);

		return false;
	}

	// Transfer the cached data into the current one
	Data->ResolveCachedVersion();

	// Attempt to restore all generated files
	const bool bFilesRestored = RestoreCachedFiles();


	// Reason is "-1" for cancelled for some reason
	if (Reason == -1)
	{
		ReasonForRestoreText = FText::FromString(TEXT("Compilation cancelled"));
	}
	else if (Reason == ECompilationResult::OtherCompilationError)
	{
		ReasonForRestoreText = FText::FromString(TEXT("Error in compiled Articy code"));
	}

	// If we succeeded, tell the user and call OnCompiled - which will then create the assets
	if (bFilesRestored)
	{
		if (bNotifyUser)
		{
			const FText CacheRestoredText = FText::Format(LOCTEXT("ImportDataCacheRestoredText", "Restored previously generated Articy code. Reason: {0}. Continuing import with last valid state."), ReasonForRestoreText);
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
			EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, CacheRestoredText, ArticyImportErrorText);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
			EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheRestoredText, ArticyImportErrorText);
#else
			EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheRestoredText, &ArticyImportErrorText);
#endif
			return true;
		}
	}
	else
	{
		// If there were no previous files or not all files could be restored, delete them instead
		if (DeleteGeneratedCode())
		{
			if (bNotifyUser)
			{
				const FText CacheDeletedText = FText::Format(LOCTEXT("ImportDataCacheDeletedText", "Deleted generated Articy code. Reason: {0}. Aborting import process."), ReasonForRestoreText);
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
				EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, CacheDeletedText, ArticyImportErrorText);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
				EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheDeletedText, ArticyImportErrorText);
#else
				EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheDeletedText, &ArticyImportErrorText);
#endif
			}
		}
		// If deletion didn't work for some reason, notify the user
		else
		{
			if (bNotifyUser)
			{
				const FText CacheDeletionFailedText = FText::Format(LOCTEXT("ImportDataCacheDeletionFailedText", "Tried to delete generated Articy code. Reason: {0}. Failed to delete. Aborting import process."), ReasonForRestoreText);
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
				EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, CacheDeletionFailedText, ArticyImportErrorText);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
				EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheDeletionFailedText, ArticyImportErrorText);
#else
				EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::Ok, CacheDeletionFailedText, &ArticyImportErrorText);
#endif
			}
		}
	}

	return false;
}

/**
 * @brief Restores cached files from previous import sessions.
 *
 * This function attempts to write the cached file content back to disk.
 *
 * @return true if all files were restored successfully, false otherwise.
 */
bool CodeGenerator::RestoreCachedFiles()
{
	bool bFilesRestored = CachedFiles.Num() > 0 ? true : false;

	for (auto& CachedFile : CachedFiles)
	{
		bFilesRestored = bFilesRestored && FFileHelper::SaveStringToFile(CachedFile.Value, *CachedFile.Key);
	}

	return bFilesRestored;
}

bool CodeGenerator::PurgeDuplicateGeneratedObjects(UArticyImportData* Data)
{
	const TMap<FArticyId, FArticyId>& Latest = Data->GetLatestOwnerByObjectId();
	if (Latest.Num() == 0)
		return true;

	FAssetRegistryModule& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");

	TArray<FAssetData> OutAssets;
	AssetRegistry.Get().GetAssetsByPath(
		FName(*ArticyHelpers::GetArticyGeneratedFolder()),
		OutAssets,
		true
	);

	TArray<UObject*> ToDelete;
	TSet<UArticyPackage*> DirtyPackages;

	for (const FAssetData& AD : OutAssets)
	{
		if (!AD.IsValid())
			continue;

		// Filter via the registry.
		const UClass* AssetClass = AD.GetClass();
		if (!AssetClass || !AssetClass->IsChildOf(UArticyObject::StaticClass()))
			continue;

		UArticyObject* Obj = Cast<UArticyObject>(AD.GetAsset());
		if (!Obj)
			continue;

		const FArticyId ObjId = Obj->GetId();
		const FArticyId* WinningPackageId = Latest.Find(ObjId);
		if (!WinningPackageId)
			continue;

		UArticyPackage* OuterPack = Cast<UArticyPackage>(Obj->GetOuter());
		if (!OuterPack)
			continue;

		// PackageId was introduced for selective import.
		// Plugin versions prior to 1.6.0 did not have the PackageId UPROPERTY.
		// Skip the purge so FArticyPackageDef::GeneratePackageAsset
		// can populate PackageId and so FArticyModelDef::GenerateSubAsset can
		// reuse the existing sub-assets via FindAsset. Otherwise every
		// master-era object is force-deleted on first reimport, which either
		// fails the ensure in GenerateAssets or silently invalidates every
		// external FArticyRef/FArticyId the user has in blueprints and levels.
		if (OuterPack->PackageId.IsNull())
			continue;

		// Keep the winning instance; purge only losers
		if (OuterPack->PackageId == *WinningPackageId)
			continue;

		// Remove references from the package before deleting
		OuterPack->RemoveAssetById(ObjId);
		DirtyPackages.Add(OuterPack);

		ToDelete.Add(Obj);
	}

	for (UArticyPackage* Pack : DirtyPackages)
	{
		Pack->MarkPackageDirty();
	}

	if (ToDelete.Num() == 0)
		return true;

	const int32 Deleted = ObjectTools::ForceDeleteObjects(ToDelete, false);
	return Deleted == ToDelete.Num();
}

#undef LOCTEXT_NAMESPACE
