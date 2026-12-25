// The title screen (remaster presentation, I): the name over the world, and what to do.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ASHRUNTIME_API SAshTitleWindow : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnChoice, int32 /*index into Choices*/);

	SLATE_BEGIN_ARGS(SAshTitleWindow) {}
		SLATE_ARGUMENT(TArray<FString>, Choices)
		SLATE_EVENT(FOnChoice, OnChoice)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }

private:
	FOnChoice OnChoice;
};
