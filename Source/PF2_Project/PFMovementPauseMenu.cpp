#include "PFMovementPauseMenu.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "PFMovementPlayerController.h"

#define LOCTEXT_NAMESPACE "PFMovementPauseMenu"

namespace
{
	UButton* AddMenuButton(
		UWidgetTree* WidgetTree,
		UVerticalBox* Parent,
		const FName Name,
		const FText& Label,
		const FLinearColor& Color)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetBackgroundColor(Color);

		UTextBlock* ButtonLabel = WidgetTree->ConstructWidget<UTextBlock>();
		ButtonLabel->SetText(Label);
		ButtonLabel->SetJustification(ETextJustify::Center);
		ButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		Button->SetContent(ButtonLabel);

		if (UVerticalBoxSlot* Slot = Parent->AddChildToVerticalBox(Button))
		{
			Slot->SetPadding(FMargin(0.0f, 6.0f));
			Slot->SetHorizontalAlignment(HAlign_Fill);
		}
		return Button;
	}
}

TSharedRef<SWidget> UPFMovementPauseMenu::RebuildWidget()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return Super::RebuildWidget();
	}

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("PauseMenuRoot"));
	WidgetTree->RootWidget = Root;

	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PauseMenuPanel"));
	Panel->SetPadding(FMargin(28.0f));
	Panel->SetBrushColor(FLinearColor(0.025f, 0.03f, 0.045f, 0.96f));
	if (UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Panel))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
	}

	UVerticalBox* MenuBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PauseMenuBox"));
	Panel->SetContent(MenuBox);

	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PauseMenuTitle"));
	Title->SetText(LOCTEXT("PauseMenuTitle", "게임 메뉴"));
	Title->SetJustification(ETextJustify::Center);
	Title->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	if (UVerticalBoxSlot* TitleSlot = MenuBox->AddChildToVerticalBox(Title))
	{
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 14.0f));
	}

	UButton* QuitButton = AddMenuButton(
		WidgetTree, MenuBox, TEXT("QuitGameButton"), LOCTEXT("QuitGame", "게임 종료"),
		FLinearColor(0.55f, 0.04f, 0.04f, 1.0f));
	UButton* LeaveButton = AddMenuButton(
		WidgetTree, MenuBox, TEXT("LeaveRoomButton"), LOCTEXT("LeaveRoom", "방 나가기"),
		FLinearColor(0.35f, 0.18f, 0.03f, 1.0f));
	UButton* ReturnButton = AddMenuButton(
		WidgetTree, MenuBox, TEXT("ReturnButton"), LOCTEXT("Return", "돌아가기"),
		FLinearColor(0.05f, 0.28f, 0.5f, 1.0f));

	StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PauseMenuStatus"));
	StatusText->SetJustification(ETextJustify::Center);
	StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.65f, 0.25f, 1.0f)));
	if (UVerticalBoxSlot* StatusSlot = MenuBox->AddChildToVerticalBox(StatusText))
	{
		StatusSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
	}

	QuitButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleQuitGameClicked);
	LeaveButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleLeaveRoomClicked);
	ReturnButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleReturnClicked);

	return Super::RebuildWidget();
}

void UPFMovementPauseMenu::SetStatus(const FText& Message)
{
	if (StatusText)
	{
		StatusText->SetText(Message);
	}
}

void UPFMovementPauseMenu::HandleQuitGameClicked()
{
	if (APFMovementPlayerController* Controller = GetOwningPlayer<APFMovementPlayerController>())
	{
		Controller->QuitGameFromMenu();
	}
}

void UPFMovementPauseMenu::HandleLeaveRoomClicked()
{
	if (APFMovementPlayerController* Controller = GetOwningPlayer<APFMovementPlayerController>())
	{
		Controller->LeaveRoomFromMenu();
	}
}

void UPFMovementPauseMenu::HandleReturnClicked()
{
	if (APFMovementPlayerController* Controller = GetOwningPlayer<APFMovementPlayerController>())
	{
		Controller->ClosePauseMenu();
	}
}

#undef LOCTEXT_NAMESPACE
