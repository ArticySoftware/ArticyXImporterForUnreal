//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#pragma once

#include "CoreMinimal.h"
#include "Delegates/IDelegateInstance.h"

class SNotificationItem;

/**
 * @brief Shows the progress of the current import as an editor notification.
 */
class FArticyImportNotification
{
public:
	/** Starts listening to FArticyImportProgress. */
	void Initialize();
	/** Stops listening and removes a notification that is still showing. */
	void Shutdown();

private:
	/** Opens, updates or closes the notification to match the import state. */
	void OnProgressChanged();

	/** The notification of the current import. */
	TWeakPtr<SNotificationItem> Notification;
	/** Handle of the tracker subscription. */
	FDelegateHandle ProgressChangedHandle;
};
