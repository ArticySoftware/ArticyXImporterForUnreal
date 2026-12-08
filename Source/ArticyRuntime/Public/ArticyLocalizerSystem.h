//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#pragma once

#include "CoreMinimal.h"
#include "ArticyType.h"
#include "ArticyTextExtension.h"
#include "Internationalization/StringTableRegistry.h"
#include "UObject/UObjectIterator.h"
#include "UObject/Package.h"
#include "Internationalization/StringTableCore.h"
#include "ArticyLocalizationSubsystem.h"
#include "ArticyLocalizerSystem.generated.h"

UCLASS(BlueprintType)
class ARTICYRUNTIME_API UArticyLocalizerSystem : public UObject
{
	GENERATED_BODY()

public:
	static UArticyLocalizerSystem* Get()
	{
		if (UArticyLocalizationSubsystem* Subsys = UArticyLocalizationSubsystem::Get())
		{
			return Subsys->GetLocalizer();
		}
		return nullptr;
	}

	virtual void Reload() {};

	inline FText ResolveText(UObject* Outer, const FText* SourceText)
	{
		return UArticyTextExtension::Get()->Resolve(Outer, SourceText);
	}

	inline FText LocalizeString(UObject* Outer, const FText& Key, bool ResolveTextExtension = true, const FText* BackupText = nullptr, bool bReportMissing = false)
	{
		if (!bDataLoaded)
		{
			// Either return BackupText or Key.
			if (BackupText) return *BackupText;
			return Key;
		}

		const FText MissingEntry = FText::FromString("<MISSING STRING TABLE ENTRY>");

		// Default to key
		FText SourceString = Key;

		// Look up entry in specified string table
		const FString TableName = TEXT("ARTICY");

		// Find the table
		bool bHasEntry = false;
		FStringTableConstPtr TablePtr = FStringTableRegistry::Get().FindStringTable(FName(TableName));
		if (TablePtr.IsValid())
		{
			// Find the entry
			const FStringTable* Table = TablePtr.Get();
			FStringTableEntryConstPtr EntryPtr = Table->FindEntry(FTextKey(Key.ToString()));
			if (EntryPtr.IsValid())
			{
				const FStringTableEntry* TableEntry = EntryPtr.Get();
				SourceString = FText::FromString(TableEntry->GetSourceString());
				bHasEntry = true;
			}
		}

		if (!SourceString.IsEmpty() && !SourceString.EqualTo(MissingEntry) && !SourceString.EqualTo(Key))
		{
			RetainText(Key, SourceString);

			if (ResolveTextExtension)
			{
				return ResolveText(Outer, &SourceString);
			}
			return FText(SourceString);
		}

		FText FallbackText;
		if (FindTextInFallbackCulture(Key.ToString(), FallbackText))
		{
			return ResolveTextExtension ? ResolveText(Outer, &FallbackText) : FallbackText;
		}

		if (!bHasEntry)
		{
			// A text of the previous language stands in, if those are kept
			if (const FText* Retained = FindRetainedText(Key))
			{
				return ResolveTextExtension ? ResolveText(Outer, Retained) : *Retained;
			}

			// Only where a text is expected; other callers just try whether a name is a key
			if (bReportMissing)
			{
				ReportMissingText(Key);
			}
		}

		// The key has no usable table entry, so fall back to the backup text if the caller
		// gave one. Resolving the key instead would hide it behind the raw key string.
		const FText& Fallback = BackupText ? *BackupText : Key;

		if (ResolveTextExtension && !Key.ToString().EndsWith(".PreviewText"))
		{
			return ResolveText(Outer, &Fallback);
		}

		return Fallback;
	}

	/**
	 * @brief Finds the text of a key in the string table of a culture, without changing the language.
	 *
	 * The table is loaded on first use and kept until ReleaseCulture() or ClearLocalizationDatabase().
	 * A culture without an exported table falls back to its parents, e.g. "pt-BR" to "pt".
	 *
	 * @param Culture The culture name, e.g. "en"; empty for the default table.
	 * @param Key The string table key.
	 * @param OutText Receives the unresolved text if one is found.
	 * @return True if the culture has a non-empty text for the key.
	 */
	bool FindTextForCulture(const FString& Culture, const FString& Key, FText& OutText);

	/**
	 * @brief Gets the text of a key in a culture, like LocalizeString() does for the current one.
	 *
	 * @param Outer The object context used for text extension.
	 * @param Culture The culture name, e.g. "en"; empty for the default table.
	 * @param Key The string table key.
	 * @param ResolveTextExtension Whether to resolve text extension tokens.
	 * @param BackupText Returned if the culture has no text for the key; the key if not given.
	 * @return The text.
	 */
	FText LocalizeStringForCulture(UObject* Outer, const FString& Culture, const FText& Key, bool ResolveTextExtension = true, const FText* BackupText = nullptr);

	/**
	 * @brief Gets the text of a key in a culture.
	 *
	 * @param WorldContext The object context used for text extension.
	 * @param Culture The culture name, e.g. "en"; empty for the default table.
	 * @param Key The string table key.
	 * @param bResolveTextExtension Whether to resolve text extension tokens.
	 * @return The text, or the key if the culture has none.
	 */
	UFUNCTION(BlueprintCallable, Category = "Articy|Localization", meta = (WorldContext = "WorldContext"))
	FText GetTextForCulture(UObject* WorldContext, const FString& Culture, const FString& Key, bool bResolveTextExtension = true);

	/**
	 * @brief Finds the text of a key in the fallback culture of the plugin settings.
	 *
	 * @param Key The string table key.
	 * @param OutText Receives the unresolved text if one is found.
	 * @return False if no fallback culture is set, it is the current language, or it has no text.
	 */
	bool FindTextInFallbackCulture(const FString& Key, FText& OutText);

	/**
	 * @brief Unloads the string table loaded for a culture by FindTextForCulture().
	 *
	 * @param Culture The culture name as it was passed to FindTextForCulture().
	 */
	UFUNCTION(BlueprintCallable, Category = "Articy|Localization")
	void ReleaseCulture(const FString& Culture);

	/** @brief Gets the number of culture string tables this localizer has loaded. */
	int32 GetNumLoadedCultures() const { return LoadedCultureTables.Num(); }

	/**
	 * @brief Finds a non-empty entry of a registered string table.
	 *
	 * @param TableId The ID the table is registered under.
	 * @param Key The string table key.
	 * @param OutText Receives the entry's source string.
	 * @return True if the entry exists and is not empty.
	 */
	static bool FindTableText(const FName TableId, const FString& Key, FText& OutText);

	/**
	 * @brief Gets the ID a culture's string table is registered under, e.g. "ARTICY.en".
	 *
	 * @param Culture The culture name; empty for the default table.
	 */
	static FName GetCultureTableId(const FString& Culture);

	/** @brief Gets the name of the culture the texts are loaded for, e.g. "en". */
	static FString GetCurrentLanguage();

	/** @brief Called when the language changed. */
	void OnLanguageChanged();

	/** @brief Reloads the string tables and forgets the retained texts. */
	void ClearLocalizationDatabase();

	/** @brief Gets the number of texts kept from before a language switch. */
	int32 GetNumRetainedTexts() const { return RetainedTexts.Num(); }

protected:
	/** @brief Returns true if missing texts are reported: the setting is on and a PIE session is running. */
	virtual bool ShouldReportMissingTexts() const;

	/**
	 * @brief Gets the absolute path of the string table file exported for a culture.
	 *
	 * @param Culture The culture name; empty for the default table.
	 */
	virtual FString GetCultureTablePath(const FString& Culture) const;

	bool bDataLoaded = false;
	bool bListenerSet = false;

private:
	/** Remembers a text, unless texts are cleared on a language switch. */
	void RetainText(const FText& Key, const FText& Text);
	/** Returns the remembered text of a key, or nullptr. */
	const FText* FindRetainedText(const FText& Key) const;
	/** Reports a key without a string table entry, once per key and language. */
	void ReportMissingText(const FText& Key);

	/** Finds the table of a culture or one of its parents, loading it if needed. NAME_None if none is exported. */
	FName FindOrLoadCultureTable(const FString& Culture);

	TMap<FString, FText> RetainedTexts;
	TSet<FString> ReportedMissingKeys;

	/** The table each requested culture resolved to, NAME_None for none. */
	TMap<FString, FName> ResolvedCultures;
	/** The culture tables this localizer registered. */
	TSet<FName> LoadedCultureTables;
};
