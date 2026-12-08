//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "ArticyLocalizerSystem.h"
#include "ArticyPluginSettings.h"
#include "ArticyRuntimeModule.h"
#include "Engine/Engine.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Logging/MessageLog.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "ArticyLocalizerSystem"

FString UArticyLocalizerSystem::GetCurrentLanguage()
{
	return FInternationalization::Get().GetCurrentCulture()->GetName();
}

void UArticyLocalizerSystem::OnLanguageChanged()
{
	ReportedMissingKeys.Empty();

	if (GetDefault<UArticyPluginSettings>()->bClearLocalizationOnLanguageSwitch)
	{
		RetainedTexts.Empty();
	}
}

void UArticyLocalizerSystem::ClearLocalizationDatabase()
{
	RetainedTexts.Empty();
	ReportedMissingKeys.Empty();

	for (const FName& TableId : LoadedCultureTables)
	{
		FStringTableRegistry::Get().UnregisterStringTable(TableId);
	}
	LoadedCultureTables.Empty();
	ResolvedCultures.Empty();

	Reload();
}

bool UArticyLocalizerSystem::FindTableText(const FName TableId, const FString& Key, FText& OutText)
{
	FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(TableId);
	if (!Table.IsValid())
	{
		return false;
	}

	FStringTableEntryConstPtr Entry = Table->FindEntry(FTextKey(Key));
	if (!Entry.IsValid() || Entry->GetSourceString().IsEmpty() || Entry->GetSourceString().Equals(Key))
	{
		return false;
	}

	OutText = FText::FromString(Entry->GetSourceString());
	return true;
}

FName UArticyLocalizerSystem::GetCultureTableId(const FString& Culture)
{
	return FName(*FString::Printf(TEXT("ARTICY.%s"), Culture.IsEmpty() ? TEXT("Invariant") : *Culture));
}

FString UArticyLocalizerSystem::GetCultureTablePath(const FString& Culture) const
{
	const FString Generated = TEXT("ArticyContent/Generated/ARTICY.csv");
	return Culture.IsEmpty()
		? FPaths::ProjectContentDir() / Generated
		: FPaths::ProjectContentDir() / TEXT("L10N") / Culture / Generated;
}

FName UArticyLocalizerSystem::FindOrLoadCultureTable(const FString& Culture)
{
	if (const FName* Resolved = ResolvedCultures.Find(Culture))
	{
		return *Resolved;
	}

	FName Result = NAME_None;
	FString Candidate = Culture;
	while (true)
	{
		const FName TableId = GetCultureTableId(Candidate);
		if (FStringTableRegistry::Get().FindStringTable(TableId).IsValid())
		{
			Result = TableId;
			break;
		}

		const FString Path = GetCultureTablePath(Candidate);
		if (FPaths::FileExists(Path))
		{
			// Same call as the generated Reload(), so the editor reloads the table when the file changes
			FStringTableRegistry::Get().Internal_LocTableFromFile(TableId, *TableId.ToString(), FPaths::GetCleanFilename(Path), FPaths::GetPath(Path));
			LoadedCultureTables.Add(TableId);
			Result = TableId;
			break;
		}

		// Parent culture, e.g. "zh-Hans-CN" -> "zh-Hans" -> "zh"
		int32 Separator = INDEX_NONE;
		if (!Candidate.FindLastChar(TEXT('-'), Separator) && !Candidate.FindLastChar(TEXT('_'), Separator))
		{
			break;
		}
		Candidate.LeftInline(Separator);
	}

	ResolvedCultures.Add(Culture, Result);
	return Result;
}

bool UArticyLocalizerSystem::FindTextForCulture(const FString& Culture, const FString& Key, FText& OutText)
{
	const FName TableId = FindOrLoadCultureTable(Culture);
	return !TableId.IsNone() && FindTableText(TableId, Key, OutText);
}

FText UArticyLocalizerSystem::LocalizeStringForCulture(UObject* Outer, const FString& Culture, const FText& Key, bool ResolveTextExtension, const FText* BackupText)
{
	FText Text;
	if (!FindTextForCulture(Culture, Key.ToString(), Text))
	{
		Text = BackupText ? *BackupText : Key;
	}
	return ResolveTextExtension ? ResolveText(Outer, &Text) : Text;
}

FText UArticyLocalizerSystem::GetTextForCulture(UObject* WorldContext, const FString& Culture, const FString& Key, bool bResolveTextExtension)
{
	return LocalizeStringForCulture(WorldContext, Culture, FText::FromString(Key), bResolveTextExtension);
}

bool UArticyLocalizerSystem::FindTextInFallbackCulture(const FString& Key, FText& OutText)
{
	const FString& Fallback = GetDefault<UArticyPluginSettings>()->FallbackCulture;
	if (Fallback.IsEmpty() || Fallback.Equals(GetCurrentLanguage(), ESearchCase::IgnoreCase))
	{
		return false;
	}
	return FindTextForCulture(Fallback, Key, OutText);
}

void UArticyLocalizerSystem::ReleaseCulture(const FString& Culture)
{
	const FName* TableId = ResolvedCultures.Find(Culture);
	if (!TableId)
	{
		return;
	}

	const FName Released = *TableId;
	if (LoadedCultureTables.Remove(Released) > 0)
	{
		FStringTableRegistry::Get().UnregisterStringTable(Released);
	}

	// Other cultures may have resolved to the same table
	for (auto It = ResolvedCultures.CreateIterator(); It; ++It)
	{
		if (It.Value() == Released)
		{
			It.RemoveCurrent();
		}
	}
}

bool UArticyLocalizerSystem::ShouldReportMissingTexts() const
{
	if (!GEngine || !GetDefault<UArticyPluginSettings>()->bErrorOnMissingText)
	{
		return false;
	}

	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::PIE)
		{
			return true;
		}
	}

	return false;
}

void UArticyLocalizerSystem::RetainText(const FText& Key, const FText& Text)
{
	if (!GetDefault<UArticyPluginSettings>()->bClearLocalizationOnLanguageSwitch)
	{
		RetainedTexts.Add(Key.ToString(), Text);
	}
}

const FText* UArticyLocalizerSystem::FindRetainedText(const FText& Key) const
{
	if (RetainedTexts.Num() == 0 || GetDefault<UArticyPluginSettings>()->bClearLocalizationOnLanguageSwitch)
	{
		return nullptr;
	}

	return RetainedTexts.Find(Key.ToString());
}

void UArticyLocalizerSystem::ReportMissingText(const FText& Key)
{
	const FString KeyString = Key.ToString();

	// Keys have no whitespace; anything else is a literal text passed through
	if (KeyString.IsEmpty() || KeyString.EndsWith(TEXT(".PreviewText")) || KeyString.FindLastCharByPredicate(FChar::IsWhitespace) != INDEX_NONE)
	{
		return;
	}

	if (ReportedMissingKeys.Contains(KeyString) || !ShouldReportMissingTexts())
	{
		return;
	}
	ReportedMissingKeys.Add(KeyString);

	const FString Language = GetCurrentLanguage();
	UE_LOG(LogArticyRuntime, Error, TEXT("Missing text: no string table entry for '%s' in language '%s'."), *KeyString, *Language);

#if WITH_EDITOR
	FMessageLog("PIE").SuppressLoggingToOutputLog(true).Error(FText::Format(
		LOCTEXT("MissingText", "Articy: no string table entry for '{0}' in language '{1}'."),
		FText::FromString(KeyString), FText::FromString(Language)));
#endif
}

#undef LOCTEXT_NAMESPACE
