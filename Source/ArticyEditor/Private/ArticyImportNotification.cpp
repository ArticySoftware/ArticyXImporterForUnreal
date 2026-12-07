//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "ArticyImportNotification.h"
#include "ArticyImportProgress.h"
#include "Slate/SArticyImportProgress.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/App.h"
#include "Widgets/Notifications/INotificationWidget.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace
{
	/** Notification content showing the compact import progress. */
	class FArticyImportNotificationWidget : public INotificationWidget
	{
	public:
		virtual ~FArticyImportNotificationWidget() {}

		virtual void OnSetCompletionState(SNotificationItem::ECompletionState State) override {}

		virtual TSharedRef<SWidget> AsWidget() override
		{
			if (!Widget.IsValid())
			{
				Widget = SNew(SArticyImportProgress).Compact(true);
			}
			return Widget.ToSharedRef();
		}

	private:
		TSharedPtr<SWidget> Widget;
	};

	/** Nobody is watching a headless import. */
	bool CanShowNotification()
	{
		return !IsRunningCommandlet() && !GIsRunningUnattendedScript && !FApp::IsUnattended() && FSlateApplication::IsInitialized();
	}
}

void FArticyImportNotification::Initialize()
{
	ProgressChangedHandle = FArticyImportProgress::Get().OnChanged.AddRaw(this, &FArticyImportNotification::OnProgressChanged);
}

void FArticyImportNotification::Shutdown()
{
	FArticyImportProgress::Get().OnChanged.Remove(ProgressChangedHandle);
	ProgressChangedHandle.Reset();

	if (const TSharedPtr<SNotificationItem> Item = Notification.Pin())
	{
		Item->SetExpireDuration(0.f);
		Item->SetFadeOutDuration(0.f);
		Item->ExpireAndFadeout();
	}
	Notification.Reset();
}

void FArticyImportNotification::OnProgressChanged()
{
	if (!CanShowNotification())
	{
		return;
	}

	const FArticyImportProgress& Progress = FArticyImportProgress::Get();
	TSharedPtr<SNotificationItem> Item = Notification.Pin();

	switch (Progress.GetState())
	{
	case EArticyImportRunState::Running:
		// The content reads the tracker, so one notification serves the whole import.
		if (!Item.IsValid() || Item->GetCompletionState() != SNotificationItem::CS_Pending)
		{
			if (Item.IsValid())
			{
				Item->SetExpireDuration(0.f);
				Item->ExpireAndFadeout();
			}

			FNotificationInfo Info(MakeShared<FArticyImportNotificationWidget>());
			Info.bFireAndForget = false;
			Info.FadeOutDuration = 0.5f;
			Info.WidthOverride = 380.f;

			Item = FSlateNotificationManager::Get().AddNotification(Info);
			if (Item.IsValid())
			{
				Item->SetCompletionState(SNotificationItem::CS_Pending);
			}
			Notification = Item;
		}
		break;

	case EArticyImportRunState::Succeeded:
	case EArticyImportRunState::Failed:
		if (Item.IsValid() && Item->GetCompletionState() == SNotificationItem::CS_Pending)
		{
			const bool bSucceeded = Progress.GetState() == EArticyImportRunState::Succeeded;
			Item->SetCompletionState(bSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
			// Leave failures up long enough to be read.
			Item->SetExpireDuration(bSucceeded ? 5.f : 15.f);
			Item->ExpireAndFadeout();
		}
		break;

	default:
		// The tracker was reset.
		if (Item.IsValid() && Item->GetCompletionState() == SNotificationItem::CS_Pending)
		{
			Item->SetCompletionState(SNotificationItem::CS_None);
			Item->SetExpireDuration(0.f);
			Item->ExpireAndFadeout();
		}
		break;
	}
}
