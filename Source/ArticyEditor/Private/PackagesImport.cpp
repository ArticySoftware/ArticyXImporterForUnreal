//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#include "PackagesImport.h"
#include "ArticyEditorModule.h"
#include "ArticyImporterHelpers.h"
#include "ArticyImportData.h"
#include "ArticyImportProgress.h"
#include "CodeGeneration/CodeGenerator.h"
#include "ArticyObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "UObject/ConstructorHelpers.h"
#include <string>

#include "ArticyArchiveReader.h"
#include "ArticyPluginSettings.h"

#define STRINGIFY(x) #x

/**
 * Imports model definition data from a JSON object.
 *
 * @param JsonModel A shared pointer to the JSON object containing the model definition.
 */
void FArticyModelDef::ImportFromJson(const TSharedPtr<FJsonObject> JsonModel)
{
	JSON_TRY_FNAME(JsonModel, Type);
	JSON_TRY_STRING(JsonModel, AssetRef);

	FString Category;
	JSON_TRY_STRING(JsonModel, Category);
	this->AssetCategory = GetAssetCategoryFromString(Category);

	{
		PropertiesJsonString = "";
		TSharedPtr<FJsonObject> Properties = JsonModel->GetObjectField(TEXT("Properties"));
		if (Properties.IsValid())
		{
			JSON_TRY_STRING(Properties, TechnicalName);
			JSON_TRY_HEX_ID(Properties, Id);
			JSON_TRY_HEX_ID(Properties, Parent);

			FString stringId;
			Properties->TryGetStringField(TEXT("Id"), stringId);
			NameAndId = FString::Printf(TEXT("%s_%s"), *TechnicalName, *stringId);

			// Serialize the Properties to string, using the condensed writer to save memory
			TSharedRef< TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>> > Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&PropertiesJsonString);
			FJsonSerializer::Serialize(Properties.ToSharedRef(), Writer);
		}
	}

	{
		TemplateJsonString = "";
		const TSharedPtr<FJsonObject>* Template;
		if (JsonModel->TryGetObjectField(TEXT("Template"), Template))
		{
			TSharedRef< TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>> > Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&TemplateJsonString);
			FJsonSerializer::Serialize(Template->ToSharedRef(), Writer);
		}
	}
}

/**
 * Gathers scripts from the model definition and adds them to the ArticyImportData.
 *
 * @param Data A pointer to the UArticyImportData object.
 */
void FArticyModelDef::GatherScripts(UArticyImportData* Data) const
{
	Data->GetObjectDefs().GatherScripts(*this, Data);
}

/**
 * Generates a sub-asset from the model definition.
 *
 * @param Data A pointer to the UArticyImportData object.
 * @param Outer The outer object for the sub-asset.
 * @return A pointer to the generated UArticyObject sub-asset.
 */
UArticyObject* FArticyModelDef::GenerateSubAsset(const UArticyImportData* Data, UObject* Outer) const
{
	// The class is found by taking the CPP name and removing the first character
	auto className = Data->GetObjectDefs().GetCppType(Type, Data, false);
	className.RemoveAt(0);

	// Generate the asset
	auto fullClassName = FString::Printf(TEXT("Class'/Script/%s.%s'"), FApp::GetProjectName(), *className);
	auto uclass = ConstructorHelpersInternal::FindOrLoadClass(fullClassName, UArticyObject::StaticClass());
	if (uclass)
	{
		// Try to reuse existing asset
		if (UArticyObject* Existing = UArticyObject::FindAsset(GetId()))
		{
			// Reattach if outer changed
			if (Existing->GetOuter() != Outer)
			{
				Existing->Rename(nullptr, Outer);
			}

			// Reinitialize with new data
			Existing->Initialize();
			Data->GetObjectDefs().InitializeModel(Existing, *this, Data, Outer->GetName());

			Existing->MarkPackageDirty();
			return Existing;
		}

		// Otherwise create new
		auto obj = ArticyImporterHelpers::GenerateSubAsset<UArticyObject>(
			*className, FApp::GetProjectName(), GetNameAndId(), Outer);

		FAssetRegistryModule::AssetCreated(Cast<UObject>(obj));
		if (ensure(obj))
		{
			obj->Initialize();
			Data->GetObjectDefs().InitializeModel(obj, *this, Data, Outer->GetName());

			// SAVE!!
			obj->MarkPackageDirty();
		}

		return obj;
	}
	return nullptr;
}

/**
 * Gets the properties JSON object from the cached properties JSON string.
 *
 * @return A shared pointer to the properties JSON object.
 */
TSharedPtr<FJsonObject> FArticyModelDef::GetPropertiesJson() const
{
	if (!CachedPropertiesJson.IsValid())
	{
		TSharedRef<TJsonReader<TCHAR>> JsonReader = TJsonReaderFactory<TCHAR>::Create(PropertiesJsonString);
		FJsonSerializer::Deserialize(JsonReader, CachedPropertiesJson);

		if (!CachedPropertiesJson.IsValid())
			CachedPropertiesJson = MakeShareable(new FJsonObject);
	}

	return CachedPropertiesJson;
}

/**
 * Gets the templates JSON object from the cached templates JSON string.
 *
 * @return A shared pointer to the templates JSON object.
 */
TSharedPtr<FJsonObject> FArticyModelDef::GetTemplatesJson() const
{
	if (!CachedTemplateJson.IsValid())
	{
		TSharedRef<TJsonReader<TCHAR>> JsonReader = TJsonReaderFactory<TCHAR>::Create(TemplateJsonString);
		FJsonSerializer::Deserialize(JsonReader, CachedTemplateJson);

		if (!CachedTemplateJson.IsValid())
			CachedTemplateJson = MakeShareable(new FJsonObject);
	}

	return CachedTemplateJson;
}

/**
 * Converts a category string to an EArticyAssetCategory enum value.
 *
 * @param Category The category string.
 * @return The corresponding EArticyAssetCategory value.
 */
EArticyAssetCategory FArticyModelDef::GetAssetCategoryFromString(const FString Category)
{
	if (Category == "Image") return EArticyAssetCategory::Image;
	else if (Category == "Video") return EArticyAssetCategory::Video;
	else if (Category == "Audio") return EArticyAssetCategory::Audio;
	else if (Category == "Document") return EArticyAssetCategory::Document;
	else if (Category == "Misc") return EArticyAssetCategory::Misc;
	else if (Category == "All") return EArticyAssetCategory::All;
	else return EArticyAssetCategory::None;
}

//---------------------------------------------------------------------------//

/**
 * Imports package definition data from a JSON object.
 *
 * @param Archive A reference to the ArticyArchiveReader object.
 * @param JsonPackage A shared pointer to the JSON object containing the package definition.
 */
void FArticyPackageDef::ImportFromJson(const UArticyArchiveReader& Archive, const TSharedPtr<FJsonObject>& JsonPackage)
{
	if (!JsonPackage.IsValid())
		return;

	JSON_TRY_HEX_ID(JsonPackage, Id);
	JSON_TRY_BOOL(JsonPackage, IsIncluded);
	JSON_TRY_STRING(JsonPackage, Name);
	JSON_TRY_STRING(JsonPackage, Description);
	JSON_TRY_BOOL(JsonPackage, IsDefaultPackage);
	JSON_TRY_STRING(JsonPackage, ScriptFragmentHash);

	if (!IsIncluded)
		return;

	TSharedPtr<FJsonObject> Files;
	JSON_TRY_OBJECT(JsonPackage, Files, {
		TSharedPtr<FJsonObject> Objects;
		if (!Archive.FetchJson(
			*obj,
			JSON_SUBSECTION_OBJECTS,
			PackageObjectsHash,
			Objects))
		{
			return;
		}

		Models.Reset();
		JSON_TRY_ARRAY(Objects, Objects,
		{
			auto innerObj = item->AsObject();
			if (innerObj.IsValid())
			{
				FArticyModelDef model;
				model.ImportFromJson(innerObj);
				Models.Add(model);
			}
		});

		TSharedPtr<FJsonObject> TextData;
		if (!Archive.FetchJson(
			*obj,
			JSON_SUBSECTION_TEXTS,
			PackageTextsHash,
			TextData))
		{
			return;
		}

		GatherText(TextData);
		});
}

/**
 * Gathers scripts from the package definition and adds them to the ArticyImportData.
 *
 * @param Data A pointer to the UArticyImportData object.
 */
void FArticyPackageDef::GatherScripts(UArticyImportData* Data) const
{
	for (const auto& model : Models)
		Data->GetObjectDefs().GatherScripts(model, Data);
}

/**
 * Generates a package asset from the package definition.
 *
 * @param Data A pointer to the UArticyImportData object.
 * @return A pointer to the generated UArticyPackage asset.
 */
UArticyPackage* FArticyPackageDef::GeneratePackageAsset(UArticyImportData* Data) const
{
	const FString PackageFolder = GetFolder();
	const FString PackagePath = ArticyHelpers::GetArticyGeneratedFolder() / PackageFolder;

	// @TODO Engine Versioning
#if ENGINE_MAJOR_VERSION >= 5 || (ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION >= 26)
	UPackage* AssetPackage = CreatePackage(*PackagePath);
#else
	UPackage* AssetPackage = CreatePackage(nullptr, *PackagePath);
#endif

	AssetPackage->FullyLoad();

	// Filename is Id-derived; articy:draft renames don't relocate the asset.
	const FString AssetName = GetAssetFileName();

	// Partial export: skip data regen but still refresh manifest flags on the existing asset.
	if (!IsIncluded)
	{
		const FString ObjectPath = PackagePath + TEXT(".") + AssetName;
		UArticyPackage* ExistingPackage = LoadObject<UArticyPackage>(nullptr, *ObjectPath);
		if (ExistingPackage && ExistingPackage->bIsDefaultPackage != IsDefaultPackage)
		{
			ExistingPackage->bIsDefaultPackage = IsDefaultPackage;
			ExistingPackage->MarkPackageDirty();
		}
		return ExistingPackage;
	}

	UArticyPackage* ArticyPackage = ArticyImporterHelpers::GenerateAsset<UArticyPackage>(*UArticyPackage::StaticClass()->GetName(), TEXT("ArticyRuntime"), *AssetName, "Packages");

	ArticyPackage->Clear();
	ArticyPackage->PackageId = Id;
	ArticyPackage->Name = Name;
	ArticyPackage->Description = Description;
	ArticyPackage->bIsDefaultPackage = IsDefaultPackage;

	const TMap<FArticyId, FArticyId>& LatestOwnerByObjectId = Data->GetLatestOwnerByObjectId();

	// Report progress in batches, a step per object would only slow the loop down.
	const int32 ProgressBatch = 32;
	int32 NumUnreported = 0;

	// Create all contained subassets and register them in the package
	for (const auto& model : Models)
	{
		if (++NumUnreported == ProgressBatch)
		{
			FArticyImportProgress::Get().Advance(static_cast<float>(NumUnreported));
			NumUnreported = 0;
		}

		const FArticyId ObjId = model.GetId();

		if (const FArticyId* Owner = LatestOwnerByObjectId.Find(ObjId))
		{
			if (*Owner != this->Id)
			{
				continue;
			}
		}

		UArticyObject* asset = model.GenerateSubAsset(Data, ArticyPackage); //MM_CHANGE

		if (asset)
		{
			FString id = ArticyHelpers::Uint64ToHex(asset->GetId());
			ArticyPackage->AddAsset(asset);
			Data->AddChildToParentCache(model.GetParent(), model.GetId());
		}
	}

	FArticyImportProgress::Get().Advance(static_cast<float>(NumUnreported));

	FAssetRegistryModule::AssetCreated(ArticyPackage);

	AssetPackage->MarkPackageDirty();

	return ArticyPackage;
}

/**
 * Gets the folder path for the package. Keyed by FArticyId, not Name.
 *
 * @return The folder path as a string.
 */
FString FArticyPackageDef::GetFolder() const
{
	return FString(TEXT("Packages")) / GetAssetFileName();
}

/**
 * Gets the canonical Id-derived on-disk asset name.
 *
 * @return The asset file name as a string.
 */
FString FArticyPackageDef::GetAssetFileName() const
{
	return FString::Printf(TEXT("Pkg_%016llX"), Id.Get());
}

/**
 * Gets the folder name for the package.
 *
 * @return The folder name as a string.
 */
FString FArticyPackageDef::GetFolderName() const
{
	int32 pathCutOffIndex = INDEX_NONE;
	FString folder = this->GetFolder();
	folder.FindLastChar('/', pathCutOffIndex);

	if (pathCutOffIndex != INDEX_NONE)
	{
		return this->GetFolder().RightChop(pathCutOffIndex);
	}
	else
	{
		UE_LOG(LogArticyEditor, Error, TEXT("Could not retrieve folder name for package %s! Did GetFolder() method change?"), *this->Name);
		return FString(TEXT("Invalid"));
	}
}

/**
 * Gets the name of the package.
 *
 * @return The package name as a string.
 */
const FString& FArticyPackageDef::GetName() const
{
	return Name;
}

/**
 * Gets the previous name of the package.
 *
 * @return The previous package name as a string.
 */
const FString FArticyPackageDef::GetPreviousName() const
{
	if (PreviousName.Len() == 0)
	{
		return Name;
	}

	return PreviousName;
}

/**
 * Sets the name of the package.
 *
 * @param NewName The new name for the package.
 */
void FArticyPackageDef::SetName(const FString& NewName)
{
	PreviousName = Name;
	Name = NewName;
}

/**
 * Gets the ID of the package.
 *
 * @return The package ID as an FArticyId.
 */
FArticyId FArticyPackageDef::GetId() const
{
	return Id;
}

/**
 * Checks if the package is included.
 *
 * @return True if the package is included, false otherwise.
 */
bool FArticyPackageDef::GetIsIncluded() const
{
	return IsIncluded;
}

//---------------------------------------------------------------------------//

/**
 * Imports package definitions from a JSON array.
 *
 * @param Archive A reference to the ArticyArchiveReader object.
 * @param Json A pointer to the JSON array containing the package definitions.
 * @param Settings A reference to the FADISettings object.
 */
void FArticyPackageDefs::ImportFromJson(
	const UArticyArchiveReader& Archive,
	const TArray<TSharedPtr<FJsonValue>>* Json,
	FAdiSettings& Settings,
	bool bAllowRemoval)
{
	if (!Json)
		return;

	TSet<FString> OldPackageScriptHashes;
	TArray<FArticyPackageDef> PackagesToRemove;

	// Iterate over existing packages
	for (int32 i = 0; i < Packages.Num(); ++i)
	{
		FArticyPackageDef& ExistingPackage = Packages[i];
		OldPackageScriptHashes.Add(ExistingPackage.GetScriptFragmentHash());

		bool bExistingPackageFound = false;

		// Iterate over new package list
		for (const auto& pack : *Json)
		{
			const auto& obj = pack->AsObject();
			if (!obj.IsValid())
				continue;

			FArticyPackageDef TempMeta;
			TempMeta.ImportFromJson(Archive, obj);

			// If package with the same Id is found
			if (ExistingPackage.GetId() == TempMeta.GetId())
			{
				bExistingPackageFound = true;

				// Supplemental merges OR; a base/single-file pass overwrites.
				const bool bMergedIsIncluded = bAllowRemoval
					? TempMeta.GetIsIncluded()
					: (ExistingPackage.GetIsIncluded() || TempMeta.GetIsIncluded());
				ExistingPackage.SetIsIncluded(bMergedIsIncluded);

				const FString OldName = ExistingPackage.GetName();
				const FString NewName = TempMeta.GetName();

				// If IsIncluded is set on the new package, replace the existing package
				if (TempMeta.GetIsIncluded())
				{
					ExistingPackage = TempMeta;
				}
				else
				{
					// Propagate manifest-level flags on partial reimports too.
					ExistingPackage.SetIsDefaultPackage(TempMeta.GetIsDefaultPackage());
				}

				if (!NewName.Equals(OldName))
				{
					// Name has changed
					ExistingPackage.SetName(NewName);
				}

				break;
			}
		}

		// If existing package was not found in the new package list, mark it for removal
		if (!bExistingPackageFound && bAllowRemoval)
		{
			PackagesToRemove.Add(ExistingPackage);
		}
	}

	// Remove packages that don't exist in the new package list
	if (bAllowRemoval)
	{
		for (const auto& PackageToRemove : PackagesToRemove)
		{
			Packages.RemoveSingle(PackageToRemove);
		}
	}

	// Iterate over new package list
	for (const auto& pack : *Json)
	{
		const auto& obj = pack->AsObject();
		if (!obj.IsValid())
			continue;

		FArticyPackageDef NewPackage;
		NewPackage.ImportFromJson(Archive, obj);

		bool bExistingPackageFound = false;

		// Check if package already exists in the Packages array
		for (const auto& ExistingPackage : Packages)
		{
			if (ExistingPackage.GetId() == NewPackage.GetId())
			{
				bExistingPackageFound = true;
				break;
			}
		}

		// If package doesn't exist, add it to the Packages array
		if (!bExistingPackageFound)
		{
			Packages.Add(NewPackage);
		}
	}

	// Check if set of hashes are the same
	if (OldPackageScriptHashes.Num() == Packages.Num())
	{
		bool bScriptFragmentsChanged = false;

		for (auto& Package : Packages)
		{
			if (!OldPackageScriptHashes.Contains(Package.GetScriptFragmentHash()))
			{
				bScriptFragmentsChanged = true;
				break;
			}
		}

		if (!bScriptFragmentsChanged)
		{
			// Skip rebuilding script fragments - they are the same
			return;
		}
	}

	Settings.SetScriptFragmentsNeedRebuild();
}

/**
 * Validates the import of package definitions from a JSON array.
 *
 * @param Archive A reference to the ArticyArchiveReader object.
 * @param Json A pointer to the JSON array containing the package definitions.
 * @return True if the import is valid, false otherwise.
 */
bool FArticyPackageDefs::ValidateImport(
	const UArticyArchiveReader& Archive,
	const TArray<TSharedPtr<FJsonValue>>* Json)
{
	if (!Json)
		return false;

	const bool bHasExistingData = Packages.Num() > 0;
	if (!bHasExistingData)
	{
		for (const auto& pack : *Json)
		{
			const auto& obj = pack->AsObject();
			if (!obj.IsValid())
				continue;

			FArticyPackageDef package;
			package.ImportFromJson(Archive, obj);

			if (!package.GetIsIncluded())
			{
				UE_LOG(LogArticyEditor, Error,
					TEXT("Initial import contains package '%s' without data. Partial exports are not allowed on first import."),
					*package.GetName());
				return false;
			}
		}

		// First import, manifest is complete: OK
		return true;
	}

	// Iterate over existing packages
	for (auto& ExistingPackage : Packages)
	{
		// Old package has data
		if (ExistingPackage.GetIsIncluded())
			continue;

		bool bPackageDataFound = false;

		// Iterate over new package list
		for (const auto& pack : *Json)
		{
			const auto& obj = pack->AsObject();
			if (!obj.IsValid())
				continue;

			FArticyPackageDef package;
			package.ImportFromJson(Archive, obj);

			// If package with the same Id is found
			if (ExistingPackage.GetId() == package.GetId())
			{
				// If IsIncluded is set on the new package, we are safe to continue
				if (package.GetIsIncluded())
				{
					bPackageDataFound = true;
				}

				break;
			}
		}

		if (!bPackageDataFound)
		{
			UE_LOG(LogArticyEditor, Error, TEXT("No data for package %s"), *ExistingPackage.GetName());
			return false;
		}
	}

	// Iterate over new package list
	for (const auto& pack : *Json)
	{
		const auto& obj = pack->AsObject();
		if (!obj.IsValid())
			continue;

		FArticyPackageDef package;
		package.ImportFromJson(Archive, obj);

		// New package has data
		if (package.GetIsIncluded())
			continue;

		bool bPackageDataFound = false;

		// Check if package already exists in the Packages array
		for (const auto& ExistingPackage : Packages)
		{
			if (ExistingPackage.GetId() == package.GetId())
			{
				// Old package has data
				if (ExistingPackage.GetIsIncluded())
				{
					bPackageDataFound = true;
				}
				break;
			}
		}

		if (!bPackageDataFound)
		{
			UE_LOG(LogArticyEditor, Error, TEXT("No data for package %s"), *package.GetName());
			return false;
		}
	}

	// All checks passed - safe to import
	return true;
}

/**
 * Verifies every not-included package has an existing on-disk asset to refresh.
 *
 * @param OutMissingPackageNames Names of packages with no on-disk asset.
 * @return True if all not-included packages have an asset on disk.
 */
bool FArticyPackageDefs::ValidateAssetsExist(TArray<FString>& OutMissingPackageNames) const
{
	OutMissingPackageNames.Reset();

	for (const FArticyPackageDef& Pack : Packages)
	{
		if (Pack.GetIsIncluded())
			continue;

		const FString PackagePath = ArticyHelpers::GetArticyGeneratedFolder() / Pack.GetFolder();
		const FString ObjectPath = PackagePath + TEXT(".") + Pack.GetAssetFileName();
		if (!LoadObject<UArticyPackage>(nullptr, *ObjectPath))
		{
			OutMissingPackageNames.Add(Pack.GetName());
		}
	}

	return OutMissingPackageNames.Num() == 0;
}

/**
 * Gathers scripts from all package definitions and adds them to the ArticyImportData.
 *
 * @param Data A pointer to the UArticyImportData object.
 */
void FArticyPackageDefs::GatherScripts(UArticyImportData* Data) const
{
	for (const auto& pack : Packages)
		pack.GatherScripts(Data);
}

/**
 * Gathers text data from a JSON object and adds it to the package definition.
 *
 * @param Json A shared pointer to the JSON object containing the text data.
 */
void FArticyPackageDef::GatherText(const TSharedPtr<FJsonObject>& Json)
{
	Texts.Reset();

	for (auto JsonValue = Json->Values.CreateConstIterator(); JsonValue; ++JsonValue)
	{
		const FString KeyName = *(*JsonValue).Key;
		const TSharedPtr<FJsonValue> Value = (*JsonValue).Value;

		FArticyTexts Text;
		Text.ImportFromJson(Value->AsObject());
		Texts.Add(KeyName, Text);
	}
}

/**
 * Gets the texts map from the package definition.
 *
 * @return A map of text data.
 */
const TMap<FString, FArticyTexts>& FArticyPackageDef::GetTexts() const
{
	return Texts;
}

/**
 * Gets the texts map from a specific package definition.
 *
 * @param Package The package definition to retrieve texts from.
 * @return A map of text data.
 */
TMap<FString, FArticyTexts> FArticyPackageDefs::GetTexts(const FArticyPackageDef& Package)
{
	return Package.GetTexts();
}

/**
 * Generates assets for all package definitions and stores them in the ArticyImportData.
 *
 * @param Data A pointer to the UArticyImportData object.
 */
void FArticyPackageDefs::GenerateAssets(UArticyImportData* Data) const
{
	auto& ArticyPackages = Data->GetPackages();

	ArticyPackages.Reset(Packages.Num());

	int32 NumIncluded = 0;
	for (const FArticyPackageDef& Pack : Packages)
	{
		NumIncluded += Pack.GetIsIncluded() ? 1 : 0;
	}

	int32 PackageNumber = 0;
	for (auto pack : Packages)
	{
		if (pack.GetIsIncluded())
		{
			FArticyImportProgress::Get().Step(FText::Format(
				NSLOCTEXT("ArticyPackagesImport", "GeneratingPackage", "Generating package {0} ({1} of {2})"),
				FText::FromString(pack.GetName()), ++PackageNumber, NumIncluded), 0.f);
		}

		// Null when a not-included package has no existing asset to refresh.
		if (UArticyPackage* GeneratedPackage = pack.GeneratePackageAsset(Data))
		{
			ArticyPackages.Add(GeneratedPackage);
		}
	}

	// Store gathered information about who has which children in generated assets
	auto parentChildrenCache = Data->GetParentChildrenCache();
	const auto& childrenProp = FName{ TEXT("Children") };
	for (auto& pack : ArticyPackages)
	{
		for (auto obj : pack->GetAssets())
		{
			if (auto articyObj = Cast<UArticyObject>(obj))
			{
				if (auto children = parentChildrenCache.Find(articyObj->GetId()))
				{
					// If the setting is enabled, try to sort. Will only work with exported position properties.
					if (GetDefault<UArticyPluginSettings>()->bSortChildrenAtGeneration)
					{
						children->Values.Sort(ArticyImporterHelpers::FCompareArticyNodeXLocation());
					}
					articyObj->SetProp(childrenProp, children->Values);
				}
			}
		}
	}
}

/**
 * Gets a set of package names from the package definitions.
 *
 * @return A set of package names.
 */
TSet<FString> FArticyPackageDefs::GetPackageNames() const
{
	TSet<FString> outArray;
	for (const FArticyPackageDef& def : Packages)
	{
		outArray.Add(def.GetName());
	}

	return outArray;
}

/**
 * Gets an array of package definitions.
 *
 * @return An array of package definitions.
 */
TArray<FArticyPackageDef> FArticyPackageDefs::GetPackages() const
{
	return Packages;
}

/**
 * Resets the packages array, clearing all package definitions.
 */
void FArticyPackageDefs::ResetPackages()
{
	Packages.Empty();
}

/**
 * Gets the script fragment hash for the package definition.
 *
 * @return The script fragment hash as a string.
 */
FString FArticyPackageDef::GetScriptFragmentHash() const
{
	return ScriptFragmentHash;
}
