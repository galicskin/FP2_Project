#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PFMovementPauseMenu.generated.h"

class UTextBlock;

UCLASS()
class PF2_PROJECT_API UPFMovementPauseMenu : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStatus(const FText& Message);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UFUNCTION()
	void HandleQuitGameClicked();

	UFUNCTION()
	void HandleLeaveRoomClicked();

	UFUNCTION()
	void HandleReturnClicked();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;
};
