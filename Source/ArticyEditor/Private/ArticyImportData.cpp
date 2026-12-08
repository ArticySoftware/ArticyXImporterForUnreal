//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#include "ArticyImportData.h"
#include "ArticyEditorFunctionLibrary.h"
#include "ArticyImportProgress.h"
#include "EditorFramework/AssetImportData.h"
#include "CodeGeneration/CodeGenerator.h"
#include "ArticyPluginSettings.h"
#include "Internationalization/Regex.h"
#include "ArticyEditorModule.h"
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
#include "Dialogs/Dialogs.h"
#else
#include "Misc/MessageDialog.h"
#endif
#include "ArticyArchiveReader.h"
#include "ArticyHierarchyNode.h"
#include "ISourceControlModule.h"
#include "SourceControlHelpers.h"
#include "StringTableGenerator.h"
#include "BuildToolParser/BuildToolParser.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Factories/SoundFactory.h"
#include "UObject/SavePackage.h"
#include "UObject/MetaData.h"
#include "Misc/AutomationTest.h"

#define LOCTEXT_NAMESPACE "ArticyImportData"

#if WITH_AUTOMATION_TESTS
TFunction<bool(UArticyImportData*, bool)> UArticyImportData::Test_FinalizeImportOverride;
#endif

/**
 * Imports settings from a JSON object.
 *
 * @param Json The JSON object to import from.
 */
void FAdiSettings::ImportFromJson(TSharedPtr<FJsonObject> Json)
{
	if (!Json.IsValid())
		return;

	JSON_TRY_STRING(Json, set_IncludedNodes);
	if (!set_IncludedNodes.Contains(TEXT("Settings")))
		return;

	const FArticyId OldRuleSetId = RuleSetId;
	JSON_TRY_HEX_ID(Json, RuleSetId);
	if (RuleSetId != OldRuleSetId)
	{
		// Different rule set, start over
		UE_LOG(LogArticyEditor, Warning, TEXT("Ruleset mismatch, starting over."));
		GlobalVariablesHash.Reset();
		ObjectDefinitionsHash.Reset();
		ObjectDefinitionsTextHash.Reset();
		ScriptFragmentsHash.Reset();
	}

	JSON_TRY_BOOL(Json, set_Localization);
	JSON_TRY_STRING(Json, set_TextFormatter);
	JSON_TRY_BOOL(Json, set_UseScriptSupport);
	JSON_TRY_STRING(Json, ExportVersion);
}

/**
 * Imports project definition from a JSON object.
 *
 * @param Json The JSON object to import from.
 * @param Settings The settings to be updated.
 */
void FArticyProjectDef::ImportFromJson(const TSharedPtr<FJsonObject> Json, FAdiSettings& Settings)
{
	if (!Json.IsValid())
		return;

	const FString OldGuid = Guid;
	const FString OldTechnicalName = TechnicalName;
	JSON_TRY_STRING(Json, Guid);
	JSON_TRY_STRING(Json, TechnicalName);

	if (!Guid.Equals(OldGuid) || !TechnicalName.Equals(OldTechnicalName))
	{
		// Treat as different export
		Settings.GlobalVariablesHash.Reset();
		Settings.ObjectDefinitionsHash.Reset();
		Settings.ObjectDefinitionsTextHash.Reset();
		Settings.ScriptFragmentsHash.Reset();
	}

	JSON_TRY_STRING(Json, Name);
	JSON_TRY_STRING(Json, DetailName);
}

/**
 * Retrieves the C++ type string representation for the global variable.
 *
 * @return The C++ type string.
 */
FString FArticyGVar::GetCPPTypeString() const
{
	switch (Type)
	{
	case EArticyType::ADT_Boolean:
		return TEXT("UArticyBool");

	case EArticyType::ADT_Integer:
		return TEXT("UArticyInt");

	case EArticyType::ADT_String:
		return TEXT("UArticyString");

	default:
		return TEXT("Cannot get CPP type string, unknown type!");
	}
}

/**
 * Retrieves the C++ value string representation for the global variable.
 *
 * @return The C++ value string.
 */
FString FArticyGVar::GetCPPValueString() const
{
	FString value;
	switch (Type)
	{
	case EArticyType::ADT_Boolean:
		value = FString::Printf(TEXT("%s"), BoolValue ? TEXT("true") : TEXT("false"));
		break;

	case EArticyType::ADT_Integer:
		value = FString::Printf(TEXT("%d"), IntValue);
		break;

	case EArticyType::ADT_String:
		value = FString::Printf(TEXT("\"%s\""), *StringValue);
		break;

	case EArticyType::ADT_MultiLanguageString:
		value = FString::Printf(TEXT("\"%s\""), *StringValue);
		break;

	default:
		value = TEXT("Cannot get CPP init string, unknown type!");
	}

	return value;
}

/**
 * Imports global variable data from a JSON object.
 *
 * @param JsonVar The JSON object representing the variable.
 */
void FArticyGVar::ImportFromJson(const TSharedPtr<FJsonObject> JsonVar)
{
	if (!JsonVar.IsValid())
		return;

	JSON_TRY_STRING(JsonVar, Variable);
	JSON_TRY_STRING(JsonVar, Description);

	FString typeString;
	if (JsonVar->TryGetStringField(TEXT("Type"), typeString))
	{
		if (typeString == TEXT("Boolean"))
			Type = EArticyType::ADT_Boolean;
		else if (typeString == TEXT("Integer"))
			Type = EArticyType::ADT_Integer;
		else
		{
			if (typeString != TEXT("String"))
				UE_LOG(LogArticyEditor, Error, TEXT("Unknown GlobalVariable type '%s', falling back to String."),
					*typeString);

			Type = EArticyType::ADT_String;
		}
	}

	switch (Type)
	{
	case EArticyType::ADT_Boolean: JsonVar->TryGetBoolField(TEXT("Value"), BoolValue);
		break;
	case EArticyType::ADT_Integer: JsonVar->TryGetNumberField(TEXT("Value"), IntValue);
		break;
	case EArticyType::ADT_String: JsonVar->TryGetStringField(TEXT("Value"), StringValue);
		break;
	case EArticyType::ADT_MultiLanguageString: JsonVar->TryGetStringField(TEXT("Value"), StringValue);
		break;
	default: break;
	}
}

/**
 * Imports namespace data from a JSON object.
 *
 * @param JsonNamespace The JSON object representing the namespace.
 * @param Data The import data object.
 */
void FArticyGVNamespace::ImportFromJson(const TSharedPtr<FJsonObject> JsonNamespace, const UArticyImportData* Data)
{
	if (!JsonNamespace.IsValid())
		return;

	JSON_TRY_STRING(JsonNamespace, Namespace);
	CppTypename = CodeGenerator::GetGVNamespaceClassname(Data, Namespace);
	JSON_TRY_STRING(JsonNamespace, Description);

	const TArray<TSharedPtr<FJsonValue>>* varsJson;
	if (!JsonNamespace->TryGetArrayField(TEXT("Variables"), varsJson))
		return;
	for (const auto& varJson : *varsJson)
	{
		const auto& obj = varJson->AsObject();
		if (!obj.IsValid())
			continue;

		FArticyGVar var;
		var.ImportFromJson(obj);
		Variables.Add(var);
	}
}

/**
 * Imports global variable information from a JSON array.
 *
 * @param Json The JSON array representing the global variables.
 * @param Data The import data object.
 */
void FArticyGVInfo::ImportFromJson(const TArray<TSharedPtr<FJsonValue>>* Json, const UArticyImportData* Data)
{
	Namespaces.Reset(Json ? Json->Num() : 0);

	if (!Json)
		return;

	for (const auto& nsJson : *Json)
	{
		const auto& obj = nsJson->AsObject();
		if (!obj.IsValid())
			continue;

		FArticyGVNamespace ns;
		ns.ImportFromJson(obj, Data);
		Namespaces.Add(ns);
	}
}

//---------------------------------------------------------------------------//

/**
 * Retrieves the C++ return type string for the script method.
 *
 * @return The C++ return type string.
 */
const FString& FAIDScriptMethod::GetCPPReturnType() const
{
	//TODO change this once the ReturnType is changed from C#-style ('System.Void' ecc.) to something more generic!
	if (ReturnType == "string")
	{
		const static auto String = FString{ "const FString" };
		return String;
	}
	if (ReturnType == "object")
	{
		// object is pretty much all encompassing. We only support them as UArticyPrimitives right now, which means GetObj(...) and self works.
		const static auto ArticyPrimitive = FString{ "UArticyPrimitive*" };
		return ArticyPrimitive;
	}

	return ReturnType;
}

/**
 * Retrieves the default C++ return value string for the script method.
 *
 * @return The default C++ return value string.
 */
const FString& FAIDScriptMethod::GetCPPDefaultReturn() const
{
	//TODO change this once the ReturnType is changed from C#-style ('System.Void' ecc.) to something more generic!
	if (ReturnType == "bool")
	{
		const static auto True = FString{ "true" };
		return True;
	}
	if (ReturnType == "int" || ReturnType == "float")
	{
		const static auto Zero = FString{ "0" };
		return Zero;
	}
	if (ReturnType == "string")
	{
		const static auto EmptyString = FString{ "\"\"" };
		return EmptyString;
	}
	if (ReturnType == "ArticyObject")
	{
		const static auto ArticyObject = FString{ "nullptr" };
		return ArticyObject;
	}
	if (ReturnType == "ArticyString")
	{
		const static auto ArticyObject = FString{ "nullptr" };
		return ArticyObject;
	}
	if (ReturnType == "ArticyMultiLanguageString")
	{
		const static auto ArticyObject = FString{ "nullptr" };
		return ArticyObject;
	}

	const static auto Nothing = FString{ "" };
	return Nothing;
}

/**
 * Retrieves the C++ parameters string for the script method.
 *
 * @return The C++ parameters string.
 */
const FString FAIDScriptMethod::GetCPPParameters() const
{
	FString Parameters = "";

	for (const auto& Parameter : ParameterList)
	{
		FString Type = Parameter.Type;

		if (Type.Equals("string"))
		{
			Type = TEXT("const FString&");
		}
		else if (Type.Equals("object"))
		{
			Type = TEXT("UArticyPrimitive*");
		}

		Parameters += Type + TEXT(" ") + Parameter.Name + TEXT(", ");
	}

	return Parameters.LeftChop(2);
}

/**
 * Retrieves the argument string for the script method.
 *
 * @return The argument string.
 */
const FString FAIDScriptMethod::GetArguments() const
{
	FString Parameters = "";

	for (const auto& Argument : ArgumentList)
	{
		Parameters += Argument + TEXT(", ");
	}

	return Parameters.LeftChop(2);
}

/**
 * Retrieves the original parameters string for display name generation.
 *
 * @return The original parameters string.
 */
const FString FAIDScriptMethod::GetOriginalParametersForDisplayName() const
{
	FString DisplayNameSuffix = "";

	for (const auto& OriginalParameterType : OriginalParameterTypes)
	{
		DisplayNameSuffix += OriginalParameterType + TEXT(", ");
	}

	return DisplayNameSuffix.LeftChop(2);
}

/**
 * Imports script method data from a JSON object.
 *
 * @param Json The JSON object representing the script method.
 * @param OverloadedMethods Set of overloaded method names.
 */
void FAIDScriptMethod::ImportFromJson(TSharedPtr<FJsonObject> Json, TSet<FString>& OverloadedMethods)
{
	JSON_TRY_STRING(Json, Name);
	JSON_TRY_STRING(Json, ReturnType);

	BlueprintName = Name + TEXT("_");
	ParameterList.Empty();
	OriginalParameterTypes.Empty();

	const TArray<TSharedPtr<FJsonValue>>* items;

	if (Json->TryGetArrayField(TEXT("Parameters"), items))
	{
		for (const auto& item : *items)
		{
			const TSharedPtr<FJsonObject>* obj;
			if (!ensure(item->TryGetObject(obj))) continue;

			//import parameter name and type
			FString Param, Type;
			JSON_TRY_STRING((*obj), Param);
			JSON_TRY_STRING((*obj), Type);

			// append param types to blueprint names
			FString formattedType = Type;
			formattedType[0] = FText::FromString(Type).ToUpper().ToString()[0];
			BlueprintName += formattedType;

			OriginalParameterTypes.Add(Type);

			//append to parameter list
			ParameterList.Emplace(Type, Param);
			ArgumentList.Add(Param);
		}
	}

	if (BlueprintName.EndsWith("_"))
		BlueprintName.RemoveAt(BlueprintName.Len() - 1);

	// determine if this is an overloaded blueprint function
	static TMap<FString, FString> UsedBlueprintMethodsNames;
	if (UsedBlueprintMethodsNames.Contains(Name))
	{
		if (UsedBlueprintMethodsNames[Name] != BlueprintName)
			OverloadedMethods.Add(Name);
	}
	else
	{
		UsedBlueprintMethodsNames.Add(Name, BlueprintName);
	}
}

/**
 * Imports user-defined script methods from a JSON array.
 *
 * @param Json The JSON array representing the script methods.
 */
void FAIDUserMethods::ImportFromJson(const TArray<TSharedPtr<FJsonValue>>* Json)
{
	ScriptMethods.Reset(Json ? Json->Num() : 0);

	if (!Json)
		return;

	TSet<FString> OverloadedMethods;

	for (const auto& smJson : *Json)
	{
		const auto& obj = smJson->AsObject();
		if (!obj.IsValid())
			continue;

		FAIDScriptMethod sm;
		sm.ImportFromJson(obj, OverloadedMethods);
		ScriptMethods.Add(sm);
	}

	// mark overloaded methods
	for (auto& scriptMethod : ScriptMethods)
		scriptMethod.bIsOverloadedFunction = OverloadedMethods.Contains(scriptMethod.Name);
}

//---------------------------------------------------------------------------//

/**
 * Creates a hierarchy object from a JSON object.
 *
 * @param Outer The outer object.
 * @param JsonObject The JSON object representing the hierarchy.
 * @return The created hierarchy object.
 */
UADIHierarchyObject* UADIHierarchyObject::CreateFromJson(UObject* Outer, const TSharedPtr<FJsonObject> JsonObject)
{
	if (!JsonObject.IsValid())
		return nullptr;

	//extract properties
	FString Id;
	JSON_TRY_STRING(JsonObject, Id);
	FString TechnicalName;
	JSON_TRY_STRING(JsonObject, TechnicalName);
	FString Type;
	JSON_TRY_STRING(JsonObject, Type);

	//create new object, referenced by Outer (otherwise it is transient!), with name TechnicalName
	auto obj = NewObject<UADIHierarchyObject>(Outer, *TechnicalName);
	obj->Id = Id;
	obj->TechnicalName = TechnicalName;
	obj->Type = Type;

	//fill in children
	const TArray<TSharedPtr<FJsonValue>>* jsonChildren;
	if (JsonObject->TryGetArrayField(TEXT("Children"), jsonChildren) && jsonChildren)
	{
		obj->Children.Reset(jsonChildren->Num());
		for (auto& jsonChild : *jsonChildren)
		{
			auto child = CreateFromJson(obj, jsonChild->AsObject());
			obj->Children.Add(child);
		}
	}

	return obj;
}

/**
 * Imports hierarchy data from a JSON object.
 *
 * @param ImportData The import data object.
 * @param Json The JSON object representing the hierarchy.
 */
void FADIHierarchy::ImportFromJson(UArticyImportData* ImportData, const TSharedPtr<FJsonObject> Json)
{
	RootObject = nullptr;

	//find the "Hierarchy" section
	if (!Json.IsValid())
		return;

	RootObject = UADIHierarchyObject::CreateFromJson(ImportData, Json);
}

namespace
{
	void AddRuntimeHierarchyNode(const UADIHierarchyObject* Object, const FArticyId& ParentId, TArray<FArticyHierarchyNodeData>& OutNodes)
	{
		const int32 NodeIndex = OutNodes.AddDefaulted();
		FArticyHierarchyNodeData& Node = OutNodes[NodeIndex];
		Node.Id = Object->Id;
		Node.Parent = ParentId;
		Node.TechnicalName = Object->TechnicalName;
		Node.ArticyType = Object->Type;

		// Count only the children actually written, so the list stays consistent with ChildCount.
		int32 ChildCount = 0;
		for (const UADIHierarchyObject* Child : Object->Children)
		{
			if (!Child)
				continue;
			AddRuntimeHierarchyNode(Child, Node.Id, OutNodes);
			++ChildCount;
		}
		// OutNodes may have reallocated; don't use the Node reference past this point.
		OutNodes[NodeIndex].ChildCount = ChildCount;
	}
}

/**
 * Flattens the hierarchy into the pre-order node list stored by UArticyHierarchyManager.
 * The project (root) node gets a null parent id; every other node gets its parent's id.
 *
 * @param OutNodes Receives the nodes; empty if no hierarchy was imported.
 */
void FADIHierarchy::BuildRuntimeNodes(TArray<FArticyHierarchyNodeData>& OutNodes) const
{
	OutNodes.Reset();
	if (RootObject)
	{
		AddRuntimeHierarchyNode(RootObject, FArticyId(), OutNodes);
	}
}

/**
 * Imports language definition data from a JSON object.
 *
 * @param Json The JSON object representing the language definition.
 */
void FArticyLanguageDef::ImportFromJson(const TSharedPtr<FJsonObject>& Json)
{
	if (!Json.IsValid())
		return;

	JSON_TRY_STRING(Json, CultureName);
	JSON_TRY_STRING(Json, ArticyLanguageId);
	JSON_TRY_STRING(Json, LanguageName);
	JSON_TRY_BOOL(Json, IsVoiceOver);
}

/**
 * Imports language data from a JSON object.
 *
 * @param Json The JSON object representing the languages.
 */
void FArticyLanguages::ImportFromJson(const TSharedPtr<FJsonObject>& Json)
{
	if (!Json.IsValid())
		return;

	JSON_TRY_ARRAY(Json, Languages, {
		FArticyLanguageDef def;
		def.ImportFromJson(item->AsObject());
		Languages.Add(def.CultureName, def);
		});
}

//---------------------------------------------------------------------------//
//---------------------------------------------------------------------------//

/**
 * Initializes properties after construction.
 */
void UArticyImportData::PostInitProperties()
{
	Super::PostInitProperties();

#if WITH_EDITORONLY_DATA
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		ImportData = NewObject<UAssetImportData>(this, TEXT("ImportData"));
	}
#endif
}

void UArticyImportData::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	// Migrate legacy ".articyue4" source paths so UE's auto-reimport can match today's
	// ".articyue" exports back to this asset.
	if (ImportData)
	{
		bool bUpdated = false;
		for (FAssetImportInfo::FSourceFile& SourceFile : ImportData->SourceData.SourceFiles)
		{
			if (SourceFile.RelativeFilename.EndsWith(TEXT(".articyue4")))
			{
				SourceFile.RelativeFilename.RemoveFromEnd(TEXT("4"));
				bUpdated = true;
			}
		}

		if (bUpdated)
		{
			MarkPackageDirty();
		}
	}
#endif
}

#if WITH_EDITORONLY_DATA
/**
 * Retrieves asset registry tags for the import data.
 *
 * @param OutTags The array to fill with asset registry tags.
 */
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 4)
void UArticyImportData::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	if (ImportData)
	{
		Context.AddTag(FAssetRegistryTag(SourceFileTagName(), ImportData->GetSourceData().ToJson(),
			FAssetRegistryTag::TT_Hidden));
	}

	Super::GetAssetRegistryTags(Context);
}
#else
void UArticyImportData::GetAssetRegistryTags(TArray<FAssetRegistryTag>& OutTags) const
{
	if (ImportData)
	{
		OutTags.Add(FAssetRegistryTag(SourceFileTagName(), ImportData->GetSourceData().ToJson(),
			FAssetRegistryTag::TT_Hidden));
	}

	Super::GetAssetRegistryTags(OutTags);
}
#endif
#endif

/**
 * Handles actions to perform after importing data.
 */
void UArticyImportData::PostImport()
{
	FArticyImportProgress::Get().Finish();

	FArticyEditorModule& ArticyEditorModule = FModuleManager::Get().GetModuleChecked<FArticyEditorModule>(
		"ArticyEditor");
	ArticyEditorModule.OnImportFinished.Broadcast();
}

/**
 * Imports data from a JSON object using the specified archive.
 *
 * @param Archive The archive reader.
 * @param RootObject The root JSON object.
 * @return True if import was successful, false otherwise.
 */
bool UArticyImportData::ImportFromJson(const UArticyArchiveReader& Archive, const TSharedPtr<FJsonObject> RootObject)
{
	// Abort if we will have broken packages
	const TArray<TSharedPtr<FJsonValue>>* PackagesJson =
		&RootObject->GetArrayField(JSON_SECTION_PACKAGES);

	const bool bAllowRemoval = !bMultiFileMerge;
	/* if (!PackageDefs.ValidateImport(Archive, PackagesJson, bAllowRemoval))
		return false; */

	// record old hashes before merge
	TMap<FArticyId, FString> OldScriptHashByPackageId;
	for (const auto& ExistingPackage : PackageDefs.GetPackages())
	{
		OldScriptHashByPackageId.Add(ExistingPackage.GetId(), ExistingPackage.GetScriptFragmentHash());
	}

	// Steps add up to ImportFromJsonWork.
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	Progress.Step(LOCTEXT("ReadingSettings", "Reading project settings"));

	// import the main sections
	Settings.ImportFromJson(RootObject->GetObjectField(JSON_SECTION_SETTINGS));

	if (Settings.set_IncludedNodes.Contains(TEXT("Project")))
		Project.ImportFromJson(RootObject->GetObjectField(JSON_SECTION_PROJECT), Settings);

	Languages.ImportFromJson(RootObject);

	Progress.Step(FText::Format(LOCTEXT("ReadingPackages", "Reading {0} {0}|plural(one=package,other=packages)"), PackagesJson->Num()), 4.f);
	if (Settings.set_IncludedNodes.Contains(TEXT("Packages")))
		PackageDefs.ImportFromJson(Archive, &RootObject->GetArrayField(JSON_SECTION_PACKAGES), Settings, bAllowRemoval);

	Progress.Step(LOCTEXT("ReadingHierarchy", "Reading project hierarchy"));
	if (Settings.set_IncludedNodes.Contains(TEXT("Hierarchy")))
	{
		TSharedPtr<FJsonObject> HierarchyObject;
		if (
			Archive.FetchJson(
				RootObject,
				JSON_SECTION_HIERARCHY,
				Settings.HierarchyHash,
				HierarchyObject))
		{
			Hierarchy.ImportFromJson(this, HierarchyObject);
		}
	}

	Progress.Step(LOCTEXT("ReadingScriptMethods", "Reading script methods"));
	TSharedPtr<FJsonObject> UserMethodsObject;
	if (
		Archive.FetchJson(
			RootObject,
			JSON_SECTION_SCRIPTMEETHODS,
			Settings.ScriptMethodsHash,
			UserMethodsObject))
	{
		UserMethods.ImportFromJson(&UserMethodsObject->GetArrayField(JSON_SECTION_SCRIPTMEETHODS));
		Settings.SetScriptFragmentsNeedRebuild();
	}

	bool bNeedsCodeGeneration = false;

	ParentChildrenCache.Empty();

	Progress.Step(LOCTEXT("ReadingGlobalVariables", "Reading global variables"));
	TSharedPtr<FJsonObject> GvObject;
	if (Archive.FetchJson(
		RootObject,
		JSON_SECTION_GLOBALVARS,
		Settings.GlobalVariablesHash,
		GvObject))
	{
		GlobalVariables.ImportFromJson(&GvObject->GetArrayField(JSON_SECTION_GLOBALVARS), this);
		Settings.SetObjectDefinitionsNeedRebuild();
		bNeedsCodeGeneration = true;
	}

	Progress.Step(LOCTEXT("ReadingObjectDefinitions", "Reading object definitions"), 2.f);
	const TSharedPtr<FJsonObject> ObjectDefs = RootObject->GetObjectField(JSON_SECTION_OBJECTDEFS);
	TSharedPtr<FJsonObject> ObjTypes;
	if (Archive.FetchJson(
		RootObject->GetObjectField(JSON_SECTION_OBJECTDEFS),
		JSON_SUBSECTION_TYPES,
		Settings.ObjectDefinitionsHash,
		ObjTypes))
	{
		ObjectDefinitions.ImportFromJson(&ObjTypes->GetArrayField(JSON_SECTION_OBJECTDEFS), this);
		Settings.SetObjectDefinitionsNeedRebuild();
		bNeedsCodeGeneration = true;
	}

	const FString OldObjectDefintionsTextHash = Settings.ObjectDefinitionsTextHash;
	TSharedPtr<FJsonObject> ObjTexts;
	if (Archive.FetchJson(
		RootObject->GetObjectField(JSON_SECTION_OBJECTDEFS),
		JSON_SUBSECTION_TEXTS,
		Settings.ObjectDefinitionsTextHash,
		ObjTexts))
	{
		ObjectDefinitions.GatherText(ObjTexts);
		Settings.SetObjectDefinitionsNeedRebuild();
		bNeedsCodeGeneration = true;
	}

	const auto& Packages = PackageDefs.GetPackages();
	if (OldScriptHashByPackageId.Num() == Packages.Num())
	{
		bool bScriptFragmentsChanged = false;
		for (const auto& Package : PackageDefs.GetPackages())
		{
			const FString* OldHash = OldScriptHashByPackageId.Find(Package.GetId());
			if (!OldHash || *OldHash != Package.GetScriptFragmentHash())
			{
				bScriptFragmentsChanged = true;
				break;
			}
		}
		if (bScriptFragmentsChanged)
		{
			Settings.SetScriptFragmentsNeedRebuild();
		}
	}
	else
	{
		// Different number of packages -> definitely changed
		Settings.SetScriptFragmentsNeedRebuild();
	}

	Progress.Step(LOCTEXT("GatheringScripts", "Gathering script fragments"));
	if (Settings.DidScriptFragmentsChange() && this->GetSettings().set_UseScriptSupport)
	{
		this->GatherScripts();
		bNeedsCodeGeneration = true;
	}
	//===================================//

	// ArticyRuntime reference check, ask user to add "ArticyRuntime" Reference to Unreal build tool if needed.
	if (UArticyPluginSettings::Get()->bVerifyArticyReferenceBeforeImport)
	{
		FString path = FPaths::GameSourceDir() / FApp::GetProjectName() / FApp::GetProjectName() + TEXT(".Build.cs");
		// TEXT("");
		BuildToolParser RefVerifier = BuildToolParser(path);
		if (!RefVerifier.VerifyArticyRuntimeRef())
		{
			const FText RuntimeRefNotFoundTitle = FText::FromString(TEXT("ArticyRuntime reference not found."));
			const FText RuntimeRefNotFound = LOCTEXT("ArticyRuntimeReferenceNotFound",
				"The \"ArticyRuntime\" reference needs to be added inside the Unreal build tool.\nDo you want to add the reference automatically ?\nIf you use a custom build system or a custom build file, you can disable automatic reference verification inside the Articy Plugin settings from the Project settings.\n");
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
			EAppReturnType::Type ReturnType = OpenMsgDlgInt(EAppMsgType::Ok, RuntimeRefNotFound, RuntimeRefNotFoundTitle);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
			EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::YesNoCancel, RuntimeRefNotFound,
				RuntimeRefNotFoundTitle);
#else
			EAppReturnType::Type ReturnType = FMessageDialog::Open(EAppMsgType::YesNoCancel, RuntimeRefNotFound,
				&RuntimeRefNotFoundTitle);
#endif
			if (ReturnType == EAppReturnType::Yes)
			{
				RefVerifier.AddArticyRuntimmeRef();
			}
			else if (ReturnType == EAppReturnType::Cancel)
			{
				// Abort code generation
				bNeedsCodeGeneration = false;
			}
		}
	}

	// Add invariant if it does not exist
	if (!Languages.Languages.Contains(TEXT("")))
	{
		const auto& Iterator = Languages.Languages.CreateConstIterator();
		const auto& Elem = *Iterator;
		Languages.Languages.Add(TEXT(""), Elem.Value);
	}

	// Create string tables
	TArray<const TMap<FString, FArticyTexts>*> TextSets{ &GetObjectDefs().GetTexts() };
	for (const auto& Package : Packages)
	{
		TextSets.Add(&Package.GetTexts());
	}
	const UArticyPluginSettings* PluginSettings = GetDefault<UArticyPluginSettings>();
	const FString FillLanguage = FindFillLanguage(TextSets, PluginSettings->FallbackCulture);
	const bool bFillMissing = PluginSettings->bFillMissingTranslations;

	TSet<FString> GeneratedCsvPaths;
	for (const auto& Language : Languages.Languages)
	{
		Progress.Step(FText::Format(LOCTEXT("WritingStringTable", "Writing string table {0}"),
			FText::FromString(Language.Key.IsEmpty() ? Language.Value.CultureName : Language.Key)), 2.f / Languages.Languages.Num());
		StringTableGenerator(TEXT("ARTICY"), Language.Key,
			[&](StringTableGenerator* CsvOutput)
			{
				// Track even when no rows are written, so a partial import keeps unchanged files.
				GeneratedCsvPaths.Add(FPaths::ConvertRelativePathToFull(CsvOutput->GetPath()));

				// Collect everything into a map to de-dupe keys
				TMap<FString, FArticyCsvRow> Combined;

				// Load existing rows first
				LoadExistingRows(CsvOutput->GetPath(), Combined);

				TSet<FString> UpdatedPackages;

				for (const auto& Package : Packages)
				{
					if (Package.GetIsIncluded())
					{
						UpdatedPackages.Add(Package.GetId().ToAssetFriendlyString());
					}
				}

				for (auto It = Combined.CreateIterator(); It; )
				{
					if (UpdatedPackages.Contains(It.Value().PackageId))
					{
						It.RemoveCurrent();
					}
					else
					{
						++It;
					}
				}

				// 1) Object definitions text (if applicable)
				if (!OldObjectDefintionsTextHash.Equals(Settings.ObjectDefinitionsTextHash))
				{
					TArray<FArticyCsvRow> ObjRows;
					ProcessStrings(ObjRows, GetObjectDefs().GetTexts(), Language.Key, TEXT("ObjectDefs"), FillLanguage, bFillMissing);
					AddRowsUnique(Combined, ObjRows);
				}

				// 2) All included packages
				for (const auto& Package : Packages)
				{
					const FString PackageName = Package.GetName();
					if (!Package.GetIsIncluded() || PackageName.IsEmpty())
						continue;

					TArray<FArticyCsvRow> PkgRows;
					ProcessStrings(PkgRows, Package.GetTexts(), Language.Key, Package.GetId().ToAssetFriendlyString(), FillLanguage, bFillMissing);

					AddRowsUnique(Combined, PkgRows);
				}

				// 3) Write out combined rows
				Combined.KeySort([](const FString& A, const FString& B) { return A < B; });

				int32 LinesWritten = 0;
				for (const auto& It : Combined)
				{
					CsvOutput->Line(It.Key, It.Value.SourceString, It.Value.PackageId);
					++LinesWritten;
				}

				return LinesWritten;
			});
	}

	// Drop stale string table .csv files from older imports.
	CleanupStaleStringTableFiles(GeneratedCsvPaths);

	// Import Unreal audio assets
	Progress.Step(LOCTEXT("ImportingAudio", "Importing audio assets"));
	FString AssetBaseDirectory = FPaths::ProjectContentDir() + TEXT("ArticyContent/Resources/Assets/");
	ImportAudioAssets(AssetBaseDirectory);

	return true;
}

void UArticyImportData::CleanupStaleStringTableFiles(const TSet<FString>& KeepCsvFullPaths) const
{
	auto NormalizeKey = [](const FString& InPath) -> FString
	{
		FString Full = FPaths::ConvertRelativePathToFull(InPath);
		FPaths::NormalizeFilename(Full);
		return Full.ToLower();
	};

	TSet<FString> Keep;
	Keep.Reserve(KeepCsvFullPaths.Num());
	for (const FString& P : KeepCsvFullPaths)
	{
		Keep.Add(NormalizeKey(P));
	}

	IFileManager& FileManager = IFileManager::Get();

	ISourceControlModule& SCModule = ISourceControlModule::Get();
	const bool bSourceControl = SCModule.IsEnabled() && SCModule.GetProvider().UsesCheckout();

	// Generated tables live in ArticyContent/Generated and its per-culture L10N mirror.
	const FString GeneratedRel = TEXT("ArticyContent/Generated");

	TArray<FString> DirsToScan;
	DirsToScan.Add(FPaths::ProjectContentDir() / GeneratedRel);

	const FString L10NRoot = FPaths::ProjectContentDir() / TEXT("L10N");
	if (FileManager.DirectoryExists(*L10NRoot))
	{
		TArray<FString> CultureDirs;
		FileManager.FindFiles(CultureDirs, *(L10NRoot / TEXT("*")), false, true);
		for (const FString& Culture : CultureDirs)
		{
			DirsToScan.Add(L10NRoot / Culture / GeneratedRel);
		}
	}

	for (const FString& Dir : DirsToScan)
	{
		if (!FileManager.DirectoryExists(*Dir))
			continue;

		TArray<FString> CsvFiles;
		FileManager.FindFiles(CsvFiles, *(Dir / TEXT("*.csv")), true, false);

		for (const FString& Leaf : CsvFiles)
		{
			const FString FullPath = Dir / Leaf;
			if (Keep.Contains(NormalizeKey(FullPath)))
				continue;

			bool bDeleted = false;
			if (bSourceControl)
			{
				bDeleted = USourceControlHelpers::MarkFileForDelete(FullPath);
			}

			if (!bDeleted)
			{
				bDeleted = FileManager.Delete(*FullPath, false, true, true);
			}

			if (bDeleted)
			{
				UE_LOG(LogArticyEditor, Log, TEXT("Removed stale Articy string table file %s."), *FullPath);
			}
			else
			{
				UE_LOG(LogArticyEditor, Warning, TEXT("Could not remove stale Articy string table file %s."), *FullPath);
			}
		}
	}
}

bool UArticyImportData::FinalizeImport(bool bAllowRemovalFinal)
{
	FArticyImportProgress& Progress = FArticyImportProgress::Get();
	{
		int32 NumIncluded = 0;
		int32 NumObjects = 0;
		const TArray<FArticyPackageDef> AllPackages = PackageDefs.GetPackages();
		for (const FArticyPackageDef& Pack : AllPackages)
		{
			if (Pack.GetIsIncluded())
			{
				++NumIncluded;
				NumObjects += Pack.GetModels().Num();
			}
		}

		Progress.SetSummary(EArticyImportStage::ReadExport, FText::Format(
			LOCTEXT("ReadExportSummary", "{0} {0}|plural(one=file,other=files), {1} of {2} {2}|plural(one=package,other=packages), {3} {3}|plural(one=object,other=objects)"),
			Progress.GetExpectedFileCount(), NumIncluded, AllPackages.Num(), NumObjects));
	}

	// A not-included package without an on-disk asset would break codegen mid-flight.
	{
		TArray<FString> MissingPackageNames;
		if (!PackageDefs.ValidateAssetsExist(MissingPackageNames))
		{
			const FString Joined = FString::Join(MissingPackageNames, TEXT(", "));
			UE_LOG(LogArticyEditor, Error,
				TEXT("Aborting Articy import: package(s) [%s] are not included in the export and have no previously imported asset. ")
				TEXT("Re-export from articy:draft with these package(s) included at least once."), *Joined);

			Progress.Fail(FText::Format(LOCTEXT("ArticyImportAbortedShort",
				"The export omits package(s) that were never imported: {0}."), FText::FromString(Joined)));

			const FText Title = LOCTEXT("ArticyImportAbortedTitle", "Articy Import Aborted");
			const FText Message = FText::Format(
				LOCTEXT("ArticyImportAborted",
					"The Articy export omits the following package(s), but no previously imported asset exists for them:\n\n{0}\n\n"
					"Re-export from articy:draft with these package(s) included at least once before performing a partial export.\n\n"
					"No changes have been made."),
				FText::FromString(Joined));
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
			OpenMsgDlgInt(EAppMsgType::Ok, Message, Title);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
			FMessageDialog::Open(EAppMsgType::Ok, Message, Title);
#else
			FMessageDialog::Open(EAppMsgType::Ok, Message, &Title);
#endif
			return false;
		}
	}

	// Not-included assets serialized against the old types would deserialize as garbage
	// against the regenerated classes.
	if (GetSettings().DidObjectDefsOrGVsChange())
	{
		TArray<FString> NotIncludedPackageNames;
		for (const FArticyPackageDef& Pack : PackageDefs.GetPackages())
		{
			if (!Pack.GetIsIncluded())
			{
				NotIncludedPackageNames.Add(Pack.GetName());
			}
		}

		if (NotIncludedPackageNames.Num() > 0)
		{
			const FString Joined = FString::Join(NotIncludedPackageNames, TEXT(", "));
			UE_LOG(LogArticyEditor, Error,
				TEXT("Aborting Articy import: object definitions changed but the export omits package(s) [%s]. ")
				TEXT("Their on-disk assets were serialized against the previous types and would no longer match. ")
				TEXT("Re-export from articy:draft with all packages included."), *Joined);

			Progress.Fail(FText::Format(LOCTEXT("ArticyImportAbortedDefsChangedShort",
				"Object or global variable definitions changed, but the export omits package(s): {0}."), FText::FromString(Joined)));

			const FText Title = LOCTEXT("ArticyImportAbortedDefsChangedTitle", "Articy Import Aborted");
			const FText Message = FText::Format(
				LOCTEXT("ArticyImportAbortedDefsChanged",
					"The Articy export changes object/global-variable definitions but omits the following package(s):\n\n{0}\n\n"
					"Their on-disk assets were serialized against the previous types and would deserialize incorrectly "
					"against the regenerated types — properties may return values that were never set in articy.\n\n"
					"Re-export from articy:draft with all packages included.\n\n"
					"No changes have been made."),
				FText::FromString(Joined));
#if ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION <= 24
			OpenMsgDlgInt(EAppMsgType::Ok, Message, Title);
#elif ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
			FMessageDialog::Open(EAppMsgType::Ok, Message, Title);
#else
			FMessageDialog::Open(EAppMsgType::Ok, Message, &Title);
#endif
			return false;
		}
	}

	// Stamp so the next "Import Changes" can detect a plugin upgrade.
	LastImporterPluginVersion = FArticyEditorFunctionLibrary::GetCurrentPluginVersion();

#if WITH_AUTOMATION_TESTS
	// Lets the specs drive the import entry points without compiling or writing assets.
	if (Test_FinalizeImportOverride)
	{
		return Test_FinalizeImportOverride(this, bAllowRemovalFinal);
	}
#endif

	bool bNeedsCodeGeneration = GetSettings().DidObjectDefsOrGVsChange()
		|| (GetSettings().DidScriptFragmentsChange() && GetSettings().set_UseScriptSupport);

	if (bNeedsCodeGeneration)
	{
		const bool bAnyCodeGenerated = CodeGenerator::GenerateCode(this, bAllowRemovalFinal);
		if (bAnyCodeGenerated)
		{
			static FDelegateHandle PostImportHandle;
			if (PostImportHandle.IsValid())
			{
				FArticyEditorModule::Get().OnCompilationFinished.Remove(PostImportHandle);
				PostImportHandle.Reset();
			}

			PostImportHandle = FArticyEditorModule::Get().OnCompilationFinished.AddLambda(
				[this, bAllowRemovalFinal](UArticyImportData* Data)
				{
					BuildCachedVersion();
					CodeGenerator::GenerateAssets(Data, bAllowRemovalFinal);
					PostImport();
				});

			CodeGenerator::Recompile(this);
			return true;
		}
	}

	// no codegen needed or nothing generated
	Progress.SkipStage(EArticyImportStage::GenerateCode, LOCTEXT("NoCodeChanges", "No changes to the generated code"));
	Progress.SkipStage(EArticyImportStage::Compile, LOCTEXT("NoCompileNeeded", "Nothing to compile"));
	BuildCachedVersion();
	CodeGenerator::GenerateAssets(this, bAllowRemovalFinal);
	PostImport();
	return true;
}

FString UArticyImportData::FindFillLanguage(const TArray<const TMap<FString, FArticyTexts>*>& TextSets, const FString& FallbackCulture)
{
	TMap<FString, int32> FirstCounts;
	bool bHasFallback = false;
	for (const TMap<FString, FArticyTexts>* Texts : TextSets)
	{
		for (const auto& Text : *Texts)
		{
			if (Text.Value.Content.Num() == 0)
			{
				continue;
			}
			bHasFallback |= !FallbackCulture.IsEmpty() && Text.Value.Content.Contains(FallbackCulture);
			FirstCounts.FindOrAdd(Text.Value.Content.CreateConstIterator()->Key)++;
		}
	}

	if (bHasFallback)
	{
		return FallbackCulture;
	}

	FString Primary;
	int32 BestCount = 0;
	for (const auto& Count : FirstCounts)
	{
		if (Count.Value > BestCount)
		{
			Primary = Count.Key;
			BestCount = Count.Value;
		}
	}
	return Primary;
}

int UArticyImportData::ProcessStrings(TArray<FArticyCsvRow>& OutRows, const TMap<FString, FArticyTexts>& Data, const FString& Culture, const FString& PackageId, const FString& FillLanguage, bool bFillMissing)
{
	int Counter = 0;

	for (const auto& Text : Data)
	{
		if (Text.Value.Content.Num() == 0)
		{
			continue;
		}

		const FArticyTextDef* Def = Text.Value.Content.Find(Culture);
		if (!Def)
		{
			// The default table has no texts of its own, so it is always filled
			if (!bFillMissing && !Culture.IsEmpty())
			{
				continue;
			}
			Def = Text.Value.Content.Find(FillLanguage);
			if (!Def)
			{
				Def = &Text.Value.Content.CreateConstIterator()->Value;
			}
		}

		OutRows.Add(FArticyCsvRow{ Text.Key, Def->Text, PackageId });
		if (!Def->VoAsset.IsEmpty())
		{
			OutRows.Add(FArticyCsvRow{ Text.Key + TEXT(".VOAsset"), Def->VoAsset, PackageId });
		}
		Counter++;
	}

	return Counter;
}

/**
 * Imports audio assets from a directory.
 *
 * @param BaseContentDir The base content directory.
 */
void UArticyImportData::ImportAudioAssets(const FString& BaseContentDir)
{
	TArray<FString> FilesToImport;

	// Recursively find all .wav and .ogg files in the base directory
	IFileManager& FileManager = IFileManager::Get();
	FileManager.FindFilesRecursive(FilesToImport, *BaseContentDir, TEXT("*.wav"), true, false, false);
	FileManager.FindFilesRecursive(FilesToImport, *BaseContentDir, TEXT("*.ogg"), true, false, false);

	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");

	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	// Metadata helpers
	auto GetMetaValue = [](UPackage* Package, UObject* Object, const TCHAR* Key) -> FString
		{
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6)
			if (!Package) return FString();
			return Package->GetMetaData().GetValue(Object, Key);
#else
			if (!Package) return FString();
			UMetaData* MetaData = Package->GetMetaData();
			return MetaData ? MetaData->GetValue(Object, Key) : FString();
#endif
		};

	auto SetMetaValue = [](UPackage* Package, UObject* Object, const TCHAR* Key, const FString& Value)
		{
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6)
			if (!Package) return;
			Package->GetMetaData().SetValue(Object, Key, *Value);
#else
			if (!Package) return;
			UMetaData* MetaData = Package->GetMetaData();
			if (MetaData)
			{
				MetaData->SetValue(Object, Key, *Value);
			}
#endif
		};

	for (const FString& FilePath : FilesToImport)
	{
		// Calculate the relative path from the base directory
		FString RelativePath = FilePath;
		FPaths::MakePathRelativeTo(RelativePath, *BaseContentDir);

		// Determine the package path based on the relative path
		FString PackagePath = TEXT("/Game/ArticyContent/Resources/Assets/") + FPaths::GetPath(RelativePath);
		FString FileName = FPaths::GetBaseFilename(FilePath);

		FString PackageName = PackagePath / FileName;
		FString ObjectPath = PackageName + TEXT(".") + FileName;

		// Compute source hash
		const FString SourceHash = LexToString(FMD5Hash::HashFile(*FilePath));

		// Lookup via AssetRegistry first
#if ENGINE_MAJOR_VERSION >= 5 && ENGINE_MINOR_VERSION >= 1
		FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
#else
		FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FName(*ObjectPath));
#endif

		// Try to load existing asset
		USoundWave* ExistingSound = nullptr;

		if (AssetData.IsValid())
		{
			ExistingSound = Cast<USoundWave>(AssetData.GetAsset());
		}

		bool bNeedsImport = true;

		if (ExistingSound)
		{
			UPackage* Package = ExistingSound->GetOutermost();
			const FString StoredHash = GetMetaValue(Package, ExistingSound, TEXT("SourceHash"));

			if (StoredHash == SourceHash)
			{
				UE_LOG(LogArticyEditor, Verbose, TEXT("Skipping unchanged audio: %s"), *FileName);
				bNeedsImport = false;
			}
		}

		if (!bNeedsImport)
		{
			continue;
		}

		// Create or load package
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			UE_LOG(LogArticyEditor, Error, TEXT("Failed to create package: %s"), *PackageName);
			continue;
		}

		Package->FullyLoad();

		if (ExistingSound)
		{
			// Reimport existing
			UE_LOG(LogArticyEditor, Log, TEXT("Reimporting audio: %s"), *FileName);
			FArticyImportProgress::Get().SetActivity(FText::Format(LOCTEXT("ReimportingAudioFile", "Importing audio asset {0}"), FText::FromString(FileName)));

			// Snapshot required metadata
			const FString PreviousHash = GetMetaValue(ExistingSound->GetOutermost(), ExistingSound, TEXT("SourceHash"));

			ExistingSound->Modify();

			if (!ExistingSound->AssetImportData)
			{
				ExistingSound->AssetImportData = NewObject<UAssetImportData>(ExistingSound);
			}

			ExistingSound->AssetImportData->Update(FilePath);

			const bool bSuccess = FReimportManager::Instance()->Reimport(ExistingSound, true);

			if (!bSuccess)
			{
				UE_LOG(LogArticyEditor, Error, TEXT("Failed to reimport: %s"), *FilePath);
				continue;
			}

			// Update hash after restore
			SetMetaValue(Package, ExistingSound, TEXT("SourceHash"), SourceHash);

			Package->MarkPackageDirty();
		}
		else
		{
			// Import new
			UE_LOG(LogArticyEditor, Log, TEXT("Importing new audio: %s"), *FileName);
			FArticyImportProgress::Get().SetActivity(FText::Format(LOCTEXT("ImportingAudioFile", "Importing audio asset {0}"), FText::FromString(FileName)));

			USoundFactory* Factory = NewObject<USoundFactory>();
			if (!Factory)
			{
				UE_LOG(LogArticyEditor, Error, TEXT("Failed to create USoundFactory"));
				continue;
			}

			Factory->SuppressImportDialogs();
			Factory->bAutoCreateCue = false;

			bool bCancelled = false;

			UObject* ImportedObject = Factory->ImportObject(
				USoundWave::StaticClass(),
				Package,
				FName(*FileName),
				RF_Public | RF_Standalone,
				FilePath,
				nullptr,
				bCancelled
			);

			if (!ImportedObject || bCancelled)
			{
				UE_LOG(LogArticyEditor, Error, TEXT("Failed to import: %s"), *FilePath);
				continue;
			}

			USoundWave* NewSound = Cast<USoundWave>(ImportedObject);
			if (!NewSound)
			{
				UE_LOG(LogArticyEditor, Error, TEXT("Imported object is not USoundWave: %s"), *FileName);
				continue;
			}

			if (!NewSound->AssetImportData)
			{
				NewSound->AssetImportData = NewObject<UAssetImportData>(NewSound);
			}

			NewSound->AssetImportData->Update(FilePath);

			// Store hash
			SetMetaValue(Package, NewSound, TEXT("SourceHash"), SourceHash);

			FAssetRegistryModule::AssetCreated(NewSound);
			Package->MarkPackageDirty();
		}

		// Save package
		FString PackageFilename = FPackageName::LongPackageNameToFilename(
			Package->GetName(),
			FPackageName::GetAssetPackageExtension()
		);

#if ENGINE_MAJOR_VERSION >= 5
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GError;

		if (!UPackage::SavePackage(Package, nullptr, *PackageFilename, SaveArgs))
#else
		if (!UPackage::SavePackage(Package, nullptr, RF_Public | RF_Standalone, *PackageFilename, GError))
#endif
		{
			UE_LOG(LogArticyEditor, Error, TEXT("Failed to save package: %s"), *PackageFilename);
			continue;
		}

		UE_LOG(LogArticyEditor, Log, TEXT("Processed audio asset: %s"), *FileName);
	}
}

/**
 * Retrieves the import data object.
 *
 * @return The import data object.
 */
const TWeakObjectPtr<UArticyImportData> UArticyImportData::GetImportData()
{
	static TWeakObjectPtr<UArticyImportData> ImportData = nullptr;

	if (!ImportData.IsValid())
	{
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(
			"AssetRegistry");
		TArray<FAssetData> AssetData;

#if ENGINE_MAJOR_VERSION >= 5 && ENGINE_MINOR_VERSION > 0
		AssetRegistryModule.Get().GetAssetsByClass(UArticyImportData::StaticClass()->GetClassPathName(), AssetData);
#else
		AssetRegistryModule.Get().GetAssetsByClass(UArticyImportData::StaticClass()->GetFName(), AssetData);
#endif	

		if (!AssetData.Num())
		{
			UE_LOG(LogArticyEditor, Warning, TEXT("Could not find articy import data asset."));
		}
		else
		{
			ImportData = Cast<UArticyImportData>(AssetData[0].GetAsset());

			if (AssetData.Num() > 1)
#if ENGINE_MAJOR_VERSION >= 5 && ENGINE_MINOR_VERSION >0
				UE_LOG(LogArticyEditor, Error,
					TEXT(
						"Found more than one import file. This is not supported by the plugin. Using the first found file for now: %s"
					),
					*AssetData[0].GetObjectPathString());
#else
				UE_LOG(LogArticyEditor, Error,
					TEXT("Found more than one import file. This is not supported by the plugin. Using the first found file for now: %s"),
					*AssetData[0].ObjectPath.ToString());
#endif
		}
	}

	return ImportData;
}

/**
 * Retrieves the list of packages directly.
 *
 * @return The list of packages.
 */
TArray<UArticyPackage*> UArticyImportData::GetPackagesDirect()
{
	TArray<UArticyPackage*> Packages;

	for (auto& Package : ImportedPackages)
	{
		Packages.Add(Package.Get());
	}
	return Packages;
}

/**
 * Gathers scripts from the import data.
 */
void UArticyImportData::GatherScripts()
{
	ScriptFragments.Empty();
	PackageDefs.GatherScripts(this);
}

/**
 * Adds a script fragment to the import data.
 *
 * @param Fragment The script fragment to add.
 * @param bIsInstruction Whether the fragment is an instruction.
 */
void UArticyImportData::AddScriptFragment(const FString& Fragment, const bool bIsInstruction)
{
	//match any group of two words separated by a dot, that does not start with a double quote
	// (?<!["a-zA-Z])(\w+\.\w+)
	//NOTE: static is no good here! crashes on application quit...
	const FRegexPattern unquotedWordDotWord(TEXT("(?<![\"a-zA-Z_])([a-zA-Z_]{1}\\w+\\.\\w+)"));
	//match an assignment operator (an = sign that does not have any of [ = < > ] before it, and no = after it)
	const FRegexPattern assignmentOperator(TEXT("(?<![=<>])=(?!=)"));

	// regex pattern to find literal string, even if they contain escaped quotes (looks nasty if string escaped...): "([^"\\]|\\[\s\S])*" 
	const FRegexPattern literalStringPattern(TEXT("\"([^\"\\\\]|\\\\[\\s\\S])*\""));

	// regex patterns to match exact words "seen", "unseen" and "seenCounter"
	const FRegexPattern seenPattern(TEXT("\\bseen\\b"));
	const FRegexPattern unseenPattern(TEXT("\\bunseen\\b"));
	const FRegexPattern seenCounterPattern(TEXT("\\bseenCounter\\b"));

	// replace a whole-word shorthand keyword with its getSeenCounter() expansion, but not
	// inside a string literal (e.g. print text)
	auto replaceSeenKeyword = [&literalStringPattern](FString& Line, const FRegexPattern& Pattern,
		const FString& Replacement)
	{
		for (int32 searchStart = 0; searchStart <= Line.Len(); )
		{
			// re-scan from scratch after each edit, since replacements shift the string
			FRegexMatcher matcher(Pattern, Line);
			int32 kwStart = INDEX_NONE, kwEnd = INDEX_NONE;
			while (matcher.FindNext())
			{
				if (matcher.GetMatchBeginning() >= searchStart)
				{
					kwStart = matcher.GetMatchBeginning();
					kwEnd = matcher.GetMatchEnding();
					break;
				}
			}
			if (kwStart == INDEX_NONE)
				break;

			// don't touch the keyword if it appears inside a literal string (e.g. print text)
			bool inLiteral = false;
			FRegexMatcher literals(literalStringPattern, Line);
			while (literals.FindNext())
			{
				if (kwStart >= literals.GetMatchBeginning() && kwEnd <= literals.GetMatchEnding())
				{
					inLiteral = true;
					break;
				}
			}
			if (inLiteral)
			{
				searchStart = kwEnd;
				continue;
			}

			Line = Line.Left(kwStart) + Replacement + Line.Mid(kwEnd);
			searchStart = kwStart + Replacement.Len();
		}
	};

	bool bCreateBlueprintableUserMethods = UArticyPluginSettings::Get()->bCreateBlueprintTypeForScriptMethods;

	FString string = Fragment; //Fragment.Replace(TEXT("\n"), TEXT(""));

	if (string.Len() > 0)
	{
		static TArray<FString> lines;
		lines.Reset();
		//split into lines
		string.ParseIntoArray(lines, TEXT("\n"));

		string = TEXT("");
		FString comments = TEXT("");
		for (auto& line : lines)
		{
			//remove comment
			//NOTE: this breaks once // is allowed in a string (i.e. in an object name)
			auto doubleSlashPos = line.Find(TEXT("//"));
			if (doubleSlashPos != INDEX_NONE)
			{
				comments += line.Mid(doubleSlashPos) + TEXT("\n");
				line = line.Left(doubleSlashPos);
			}

			//re-compose lines
			string += line + TEXT(" ");
		}

		//now, split at semicolons, i.e. into statements
		string.TrimEndInline();
		string.ParseIntoArray(lines, TEXT(";"));

		//a script condition must not have more than one statement (semicolon)!
		ensure(bIsInstruction || lines.Num() <= 1);

		//re-assemble the string, putting all comments at the top
		string = comments;
		for (auto l = 0; l < lines.Num(); ++l)
		{
			auto& line = lines[l];

			// since "line" gets modified after the literalStrings matcher was created
			// we need to offset the values from the matcher based on the changes done to "line" in the loop
			auto offset = 0;

			// create FStrings from literal strings
			FRegexMatcher literalStrings(literalStringPattern, line);
			while (literalStrings.FindNext())
			{
				auto literalStart = literalStrings.GetMatchBeginning() + offset;
				auto literalEnd = literalStrings.GetMatchEnding() + offset;

				line = line.Left(literalStart) + TEXT("FString(TEXT(") + line.Mid(
					literalStart, literalEnd - literalStart) + TEXT("))") + line.Mid(literalEnd);
				offset += strlen("FString(TEXT(") + strlen("))");
			}

			//find all GV accesses (Namespace.Variable)
			FRegexMatcher gvAccess(unquotedWordDotWord, line);

			//find the last assignment operator in the line
			auto assignments = FRegexMatcher(assignmentOperator, line);
			auto lastAssignment = line.Len();
			while (assignments.FindNext())
				lastAssignment = assignments.GetMatchBeginning();

			offset = 0;

			//replace all remaining Namespace.Variable with *Namespace->Variable
			//note: if the variable appears to the right of an assignment operator,
			//write Namespace->Variable->Get() instead
			while (gvAccess.FindNext())
			{
				auto start = gvAccess.GetMatchBeginning() + offset;
				auto end = gvAccess.GetMatchEnding() + offset;

				literalStrings = FRegexMatcher(literalStringPattern, line);
				auto inLiteral = false;
				while (literalStrings.FindNext())
				{
					// no offset, since this line copy is the current up-to-date one
					auto literalStart = literalStrings.GetMatchBeginning();
					auto literalEnd = literalStrings.GetMatchEnding();

					if (start >= literalStart && end <= literalEnd)
					{
						inLiteral = true;
						break;
					}
				}

				if (!inLiteral)
				{
					// only to GV replacement if we are not within a literal string
					if (lastAssignment < start)
					{
						//there is an assignment operator to the left of this, thus get the raw value
						line = line.Left(start) + line.Mid(start, end - start).Replace(TEXT("."), TEXT("->")) +
							TEXT("->Get()") + line.Mid(end);

						offset += strlen(">") + strlen("->Get()");
					}
					else
					{
						//get the dereferenced variable
						line = line.Left(start) + TEXT("(*") + line.Mid(start, end - start).Replace(
							TEXT("."), TEXT("->")) + ")" + line.Mid(end);
						offset += strlen(".") + strlen(">") + strlen("()");
					}
				} // !inLiteral
			} // GV matching

			// replace "seen"/"unseen"/"seenCounter" with getSeenCounter() calls
			// (order is safe: none of the patterns match inside the others' output)
			replaceSeenKeyword(line, seenPattern, TEXT("(getSeenCounter() > 0)"));
			replaceSeenKeyword(line, unseenPattern, TEXT("(getSeenCounter() == 0)"));
			replaceSeenKeyword(line, seenCounterPattern, TEXT("getSeenCounter()"));

			//re-compose the string
			string += line;

			//script conditions don't have semicolons!
			if (bIsInstruction)
				string += TEXT(";");

			//the last statement does not need a newline
			if (l < lines.Num() - 1)
				string += TEXT("\n");
		}
	}

	FArticyExpressoFragment frag;
	frag.bIsInstruction = bIsInstruction;
	frag.OriginalFragment = *Fragment;
	frag.ParsedFragment = string;
	ScriptFragments.Add(frag);
}

/**
 * Adds a child to the parent-child cache.
 *
 * @param Parent The parent Articy ID.
 * @param Child The child Articy ID.
 */
void UArticyImportData::AddChildToParentCache(const FArticyId Parent, const FArticyId Child)
{
	// Changed because of the way Map.Find works. In original version there were cases, when first element wasn't added because children was declared out of the scope.
	// It lead to situation when first element of children array wasn't added and for example Codex Locations weren't properly initialized
	auto& childrenRef = ParentChildrenCache.FindOrAdd(Parent);
	childrenRef.Values.AddUnique(Child);
}

/**
 * Builds a cached version of the import data.
 */
void UArticyImportData::BuildCachedVersion()
{
	CachedData.Settings = this->Settings;
	CachedData.Project = this->Project;
	CachedData.GlobalVariables = this->GlobalVariables;
	CachedData.ObjectDefinitions = this->ObjectDefinitions;
	CachedData.PackageDefs = this->PackageDefs;
	CachedData.UserMethods = this->UserMethods;
	CachedData.Hierarchy = this->Hierarchy;
	CachedData.Languages = this->Languages;
	CachedData.ScriptFragments = this->ScriptFragments;
	CachedData.ImportedPackages = this->ImportedPackages;
	CachedData.ParentChildrenCache = this->ParentChildrenCache;
}

/**
 * Resolves the cached version of the import data.
 */
void UArticyImportData::ResolveCachedVersion()
{
	ensure(HasCachedVersion());

	this->Settings = CachedData.Settings;
	this->Project = CachedData.Project;
	this->GlobalVariables = CachedData.GlobalVariables;
	this->ObjectDefinitions = CachedData.ObjectDefinitions;
	this->PackageDefs = CachedData.PackageDefs;
	this->UserMethods = CachedData.UserMethods;
	this->Hierarchy = CachedData.Hierarchy;
	this->Languages = CachedData.Languages;
	this->ScriptFragments = CachedData.ScriptFragments;
	this->ImportedPackages = CachedData.ImportedPackages;
	this->ParentChildrenCache = CachedData.ParentChildrenCache;
	this->CachedData = FArticyImportDataStruct();
	this->bHasCachedVersion = false;
}

#undef LOCTEXT_NAMESPACE
