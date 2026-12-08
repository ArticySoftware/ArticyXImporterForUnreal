//  
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.  
//

#pragma once

#include "ArticyObjectWith_Base.h"
#include "UObject/TextProperty.h"
#include "Engine/Engine.h"
#include "Internationalization/StringTable.h"
#include "ArticyAsset.h"
#include "ArticyDatabase.h"
#include "ArticyTextExtension.h"
#include "ArticyLocalizerSystem.h"
#include "UObject/Interface.h"
#include "ArticyObjectWithText.generated.h"

UINTERFACE(MinimalAPI, BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class UArticyObjectWithText : public UArticyObjectWith_Base { GENERATED_BODY() };

/**
 * All objects that have a property called 'Text' implement this interface.
 */
class IArticyObjectWithText : public IArticyObjectWith_Base
{
	GENERATED_BODY()

public:
	
	UFUNCTION(BlueprintCallable, Category="ArticyObjectWithText")
	virtual FText GetText()
	{
		static const auto& PropName = FName("Text");
		return GetStringText(PropName);
	}

	virtual FText GetText() const
	{
		return const_cast<IArticyObjectWithText*>(this)->GetText();
	}
	
	//---------------------------------------------------------------------------//

	UFUNCTION(BlueprintCallable, Category="ArticyObjectWithText")
	virtual FText SetText(UPARAM(ref) const FText& Text)
	{
		static const auto& PropName = FName("Text");
		return SetStringText(PropName, Text);
	}

	UFUNCTION(BlueprintCallable, Category = "ArticyObjectWithText")
	virtual USoundWave* GetVOAsset(UObject* WorldContext)
	{
		const FString VOKey = GetVOAssetKey();
		if (VOKey.IsEmpty())
		{
			return nullptr;
		}

		FText AssetString;
		if (!UArticyLocalizerSystem::FindTableText(TEXT("ARTICY"), VOKey, AssetString))
		{
			UArticyLocalizerSystem* Localizer = UArticyLocalizerSystem::Get();
			if (!Localizer || !Localizer->FindTextInFallbackCulture(VOKey, AssetString))
			{
				return nullptr;
			}
		}
		return LoadVOAsset(WorldContext, AssetString);
	}

	/**
	 * @brief Gets the VO asset of the text in a culture other than the current one.
	 *
	 * @param WorldContext The world context used to find the database.
	 * @param Culture The culture name, e.g. "en"; empty for the default table.
	 * @return The sound wave, or nullptr if the culture has no VO asset for the text.
	 */
	UFUNCTION(BlueprintCallable, Category = "ArticyObjectWithText")
	virtual USoundWave* GetVOAssetForCulture(UObject* WorldContext, const FString& Culture)
	{
		const FString VOKey = GetVOAssetKey();
		UArticyLocalizerSystem* Localizer = UArticyLocalizerSystem::Get();
		FText AssetString;
		if (VOKey.IsEmpty() || !Localizer || !Localizer->FindTextForCulture(Culture, VOKey, AssetString))
		{
			return nullptr;
		}
		return LoadVOAsset(WorldContext, AssetString);
	}

	/**
	 * @brief Gets the text in a culture other than the current one.
	 *
	 * @param Culture The culture name, e.g. "en"; empty for the default table.
	 * @return The text, or the text of the current language if the culture has none.
	 */
	UFUNCTION(BlueprintCallable, Category = "ArticyObjectWithText")
	virtual FText GetTextForCulture(const FString& Culture)
	{
		static const auto& PropName = FName("Text");
		if (ArticyHelpers::GetTextPropertyKind(GetStringProperty(PropName)) != ArticyHelpers::EArticyTextPropertyKind::LocalizedText)
		{
			return GetText();
		}

		UArticyLocalizerSystem* Localizer = UArticyLocalizerSystem::Get();
		FText Text;
		if (!Localizer || !Localizer->FindTextForCulture(Culture, GetStringKey(PropName), Text))
		{
			return GetText();
		}
		return ArticyHelpers::ShouldResolveStrings() ? ResolveText(GetReflectedObject(), &Text) : Text;
	}

	virtual FText ResolveText(UObject* Outer, const FText* SourceText)
	{
		return ArticyHelpers::ResolveText(Outer, SourceText);
	}

private:
	/** Gets the string table key of the VO asset of the text, or empty for a plain string. */
	FString GetVOAssetKey()
	{
		static const auto& PropName = FName("Text");

		// VO assets are exported alongside the localized texts, so a plain ArticyString never has one
		if (ArticyHelpers::GetTextPropertyKind(GetStringProperty(PropName)) != ArticyHelpers::EArticyTextPropertyKind::LocalizedText)
		{
			return FString();
		}
		return GetStringKey(PropName) + TEXT(".VOAsset");
	}

	/** Loads the VO asset an asset ID string from the string table points to. */
	USoundWave* LoadVOAsset(UObject* WorldContext, const FText& AssetString)
	{
		const FArticyId AssetId{ ResolveText(WorldContext, &AssetString).ToString() };
		const UArticyDatabase* Database = UArticyDatabase::Get(WorldContext);
		const UArticyAsset* Asset = Database ? Cast<UArticyAsset>(Database->GetObject(AssetId)) : nullptr;
		return Asset ? Asset->LoadAsSoundWave() : nullptr;
	}
};
