//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Engine/EngineTypes.h"
#include "Runtime/Launch/Resources/Version.h"
#include "ArticyPluginSettings.generated.h"

/**
 * UArticyPluginSettings is a class that manages configuration settings for the Articy plugin.
 * It handles settings related to import, runtime behavior, and other plugin-specific features.
 */
UCLASS(config = Engine, defaultconfig)
class ARTICYRUNTIME_API UArticyPluginSettings : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Default constructor for UArticyPluginSettings.
	 */
	UArticyPluginSettings();

	/**
	 * Exposes the generated method provider interface to Blueprint.
	 * INFO: Generated functions will be named according to the format <MethodName>_<ArgumentTypes>
	 * as a workaround to support overloaded functions in blueprint.
	 */
	UPROPERTY(EditAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Create Blueprint type for script method interface"))
	bool bCreateBlueprintTypeForScriptMethods;

	/**
	 * If true, will attempt to sort the children using the exported position properties.
	 * This can be slower.
	 */
	UPROPERTY(EditAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Sort children when importing"))
	bool bSortChildrenAtGeneration;

	/**
	 * If true, the importer will try to parse the Source/<ProjectName>/<ProjectName>.Build.cs file
	 * to find a reference to the ArticyRuntime inside it before importing.
	 * Proposes to the user to add it automatically if no reference is found.
	 */
	UPROPERTY(EditAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Verify ArticyRuntime reference inside Unreal Build tools before importing"))
	bool bVerifyArticyReferenceBeforeImport;

	/**
	 * If true, the old importer process will be used (Articy version < 3.2.3).
	 */
	UPROPERTY(EditAnywhere, Config, Category = ImportSettings, meta = (DisplayName = "Use legacy importer (prev. Articy 3.2.3)"))
	bool bUseLegacyImporter;

	/**
	 * The directory where ArticyContent will be generated and assets are looked for
	 * (when using ArticyAsset). Also used to search for the .articyue file to regenerate
	 * the import asset. Automatically set to the location of the import asset during import.
	 * Change only to manually apply a fix!
	 */
	UPROPERTY(VisibleAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Articy Directory", ContentDir, LongPackageName))
	FString ArticyDirectory;

	/**
	 * If true, text extension tokens inside articy object texts (DisplayName, Text, MenuText,
	 * template texts, ...) are resolved automatically when the text is read. Turn this off to
	 * get the raw strings and resolve them yourself through UArticyTextExtension.
	 */
	UPROPERTY(EditAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Resolve strings"))
	bool bResolveStrings;

	/**
	 * If true, a text extension token that cannot be resolved is replaced by an empty string.
	 * If false, an unresolvable token makes the whole text resolve to its (unresolved) input.
	 */
	UPROPERTY(EditAnywhere, config, Category = ImportSettings, meta = (DisplayName = "Allow invalid tokens"))
	bool bAllowInvalidTokens;


	/**
	 * Keeps one instance of the database for the whole game alive, even if the world changes.
	 */
	UPROPERTY(EditAnywhere, config, Category = RuntimeSettings, meta = (DisplayName = "Keep database between worlds"))
	bool bKeepDatabaseBetweenWorlds;

	/**
	 * Keeps one instance of the global variables for the whole game alive, even if the world changes.
	 */
	UPROPERTY(EditAnywhere, config, Category = RuntimeSettings, meta = (DisplayName = "Keep global variables between worlds"))
	bool bKeepGlobalVariablesBetweenWorlds;

	/**
	 * If true, converts Unity formatting in the exported articy:draft project into Unreal's rich text format.
	 * Hit "Import Changes" anytime you change this setting.
	 */
	UPROPERTY(EditAnywhere, config, Category = RuntimeSettings, meta = (DisplayName = "Convert Unity formatting to Unreal Rich Text"))
	bool bConvertUnityToUnrealRichText;

	/**
	 * If true, texts looked up before a language switch are forgotten. If false, they are
	 * kept for the keys the new language has no text for.
	 */
	UPROPERTY(EditAnywhere, config, Category = Localization, meta = (DisplayName = "Clear localization database on language switch"))
	bool bClearLocalizationOnLanguageSwitch;

	/**
	 * If true, a text without a string table entry is reported as an error while playing in the editor.
	 */
	UPROPERTY(EditAnywhere, config, Category = Localization, meta = (DisplayName = "Error on missing text (PIE)"))
	bool bErrorOnMissingText;

	/**
	 * Culture whose texts and VO assets are used when the current language has none, e.g. "en".
	 * Its string table is loaded on the first miss. Empty turns the fallback off.
	 */
	UPROPERTY(EditAnywhere, config, Category = Localization, meta = (DisplayName = "Fallback culture"))
	FString FallbackCulture;

	/**
	 * If true, the importer writes the text of the fallback culture, or of the primary language,
	 * into a language's string table where that language has no text. If false, those keys are
	 * left out and fall back at runtime. Run a full reimport after changing.
	 */
	UPROPERTY(EditAnywhere, config, Category = Localization, meta = (DisplayName = "Fill missing translations on import"))
	bool bFillMissingTranslations;

	/**
	 * If true, the Articy database view asks GitHub for the latest release of the plugin.
	 */
	UPROPERTY(EditAnywhere, config, Category = EditorSettings, meta = (DisplayName = "Check for plugin updates"))
	bool bCheckForPluginUpdates;

	/**
	 * Explicit per-user overrides of bIsDefaultPackage. Absence means "follow manifest".
	 */
	UPROPERTY(config)
	TMap<FString, bool> PackageLoadSettings;

	/**
	 * Checks if a package setting exists in the internal settings map.
	 *
	 * @param packageName The name of the package to check.
	 * @return True if the package setting exists, false otherwise.
	 */
	bool DoesPackageSettingExist(FString packageName);

	/**
	 * Retrieves the singleton instance of UArticyPluginSettings.
	 *
	 * @return A const pointer to the singleton instance of UArticyPluginSettings.
	 */
	static const UArticyPluginSettings* Get();

	/**
	 * Updates package settings based on the currently imported packages.
	 */
	void UpdatePackageSettings();

	/**
	 * Applies previously saved settings for packages to avoid resetting user-tweaked values.
	 */
	void ApplyPreviousSettings() const;

#if WITH_EDITOR
	/**
	 * Called after a property is edited in the editor.
	 *
	 * @param PropertyChangedEvent Contains details about the property that was changed.
	 */
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	/**
	 * Called after a config file is reloaded.
	 *
	 * @param PropertyThatWasLoaded The property that was reloaded.
	 */
	virtual void PostReloadConfig(class FProperty* PropertyThatWasLoaded) override;

	/**
	 * Called after properties are initialized.
	 */
	virtual void PostInitProperties() override;

	/**
	 * Called after a transaction occurs.
	 *
	 * @param TransactionEvent Contains details about the transaction.
	 */
	virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
#endif

};
