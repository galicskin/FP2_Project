#include "PFServerTestWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PFOnlineSubsystem.h"

#define LOCTEXT_NAMESPACE "PFServerTestWidget"

void UPFServerTestWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureDirectJoinPanel();
	EnsureJoinLobbyButtonLabel();
	EnsureLobbyMembersPanel();
	EnsureStartGameButton();
	EnsureQuitGameButton();
	ConfigureMouseInput();
	LobbyIdInput->SetSelectAllTextWhenFocused(true);

	CreateLobbyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCreateLobbyClicked);
	FindLobbyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleFindLobbiesClicked);
	JoinLobbyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleJoinLobbyByIdClicked);
	QuitGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleQuitGameClicked);
	if (StartGameButton)
	{
		StartGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartGameClicked);
	}
	if (StartRobotButton)
	{
		StartRobotButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartRobotClicked);
	}

	OnlineSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPFOnlineSubsystem>() : nullptr;
	BindOnlineEvents();

	if (OnlineSubsystem)
	{
		SetStatus(DescribeServiceState(OnlineSubsystem->GetServiceState()));
		UpdateLobbyMembers(OnlineSubsystem->GetLobbyMembers());
		UpdateStartGameButton();
	}
	else
	{
		SetStatus(LOCTEXT("MissingSubsystem", "PFOnline 서브시스템을 찾을 수 없습니다."));
	}
}

void UPFServerTestWidget::EnsureStartGameButton()
{
	if (!WidgetTree)
	{
		return;
	}

	StartGameButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartGameButton")));
	StartRobotButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartRobotButton")));
	if (StartGameButton && StartRobotButton)
	{
		return;
	}

	UWidget* MembersBorder = WidgetTree->FindWidget(TEXT("LobbyMembersBorder"));
	UVerticalBox* ParentBox = MembersBorder
		? Cast<UVerticalBox>(MembersBorder->GetParent())
		: nullptr;
	if (!ParentBox)
	{
		return;
	}

	auto AddButton = [this, ParentBox](FName Name, const FText& Text, FLinearColor Color)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetBackgroundColor(Color);
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(Text);
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		Button->SetContent(Label);
		UVerticalBoxSlot* Slot = ParentBox->AddChildToVerticalBox(Button);
		Slot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		Slot->SetHorizontalAlignment(HAlign_Fill);
		Button->SetVisibility(ESlateVisibility::Collapsed);
		return Button;
	};
	if (!StartGameButton)
	{
		StartGameButton = AddButton(TEXT("StartGameButton"), LOCTEXT("StartGameButtonLabel", "  게임 시작  "),
			FLinearColor(0.05f, 0.45f, 0.12f));
	}
	if (!StartRobotButton)
	{
		StartRobotButton = AddButton(TEXT("StartRobotButton"), LOCTEXT("RobotStart", "  로봇 2인 시작  "),
			FLinearColor(0.03f, 0.30f, 0.64f));
	}
}

void UPFServerTestWidget::EnsureLobbyMembersPanel()
{
	if (!WidgetTree)
	{
		return;
	}

	LobbyMembersText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("LobbyMembersText")));
	if (LobbyMembersText)
	{
		return;
	}

	UWidget* DirectJoinBorder = WidgetTree->FindWidget(TEXT("DirectJoinBorder"));
	UVerticalBox* ParentBox = DirectJoinBorder
		? Cast<UVerticalBox>(DirectJoinBorder->GetParent())
		: nullptr;
	if (!ParentBox)
	{
		return;
	}

	UBorder* MembersBorder = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(),
		TEXT("LobbyMembersBorder"));
	MembersBorder->SetPadding(FMargin(12.0f));
	MembersBorder->SetBrushColor(FLinearColor(0.035f, 0.045f, 0.065f, 0.92f));

	UVerticalBox* MembersBox = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(),
		TEXT("LobbyMembersBox"));
	MembersBorder->SetContent(MembersBox);
	if (UVerticalBoxSlot* MembersBorderSlot = ParentBox->AddChildToVerticalBox(MembersBorder))
	{
		MembersBorderSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
	}

	UTextBlock* MembersTitle = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("LobbyMembersTitle"));
	MembersTitle->SetText(LOCTEXT("LobbyMembersTitle", "연결된 Steam ID"));
	MembersTitle->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	if (UVerticalBoxSlot* TitleSlot = MembersBox->AddChildToVerticalBox(MembersTitle))
	{
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}

	LobbyMembersText = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("LobbyMembersText"));
	LobbyMembersText->SetColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.85f, 0.95f, 1.0f)));
	MembersBox->AddChildToVerticalBox(LobbyMembersText);
	UpdateLobbyMembers({});
}

void UPFServerTestWidget::EnsureQuitGameButton()
{
	if (!WidgetTree)
	{
		return;
	}

	QuitGameButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("QuitGameButton")));
	if (QuitGameButton)
	{
		return;
	}

	UWidget* ExistingRoot = WidgetTree->RootWidget;
	UCanvasPanel* RootCanvas = Cast<UCanvasPanel>(ExistingRoot);
	UOverlay* RootOverlay = Cast<UOverlay>(ExistingRoot);
	if (!RootCanvas && !RootOverlay)
	{
		RootOverlay = WidgetTree->ConstructWidget<UOverlay>(
			UOverlay::StaticClass(),
			TEXT("ServerTestRootOverlay"));
		WidgetTree->RootWidget = RootOverlay;

		if (ExistingRoot)
		{
			if (UOverlaySlot* ContentSlot = RootOverlay->AddChildToOverlay(ExistingRoot))
			{
				ContentSlot->SetHorizontalAlignment(HAlign_Fill);
				ContentSlot->SetVerticalAlignment(VAlign_Fill);
			}
		}
	}

	QuitGameButton = WidgetTree->ConstructWidget<UButton>(
		UButton::StaticClass(),
		TEXT("QuitGameButton"));
	QuitGameButton->SetBackgroundColor(FLinearColor(0.55f, 0.04f, 0.04f, 1.0f));

	UTextBlock* QuitButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("QuitGameButtonLabel"));
	QuitButtonLabel->SetText(LOCTEXT("QuitGameButtonLabel", "  게임 종료  "));
	QuitButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	QuitGameButton->SetContent(QuitButtonLabel);

	if (RootCanvas)
	{
		if (UCanvasPanelSlot* QuitButtonSlot = RootCanvas->AddChildToCanvas(QuitGameButton))
		{
			QuitButtonSlot->SetAnchors(FAnchors(1.0f, 0.0f));
			QuitButtonSlot->SetAlignment(FVector2D(1.0f, 0.0f));
			QuitButtonSlot->SetPosition(FVector2D(-20.0f, 20.0f));
			QuitButtonSlot->SetAutoSize(true);
			QuitButtonSlot->SetZOrder(100);
		}
	}
	else if (UOverlaySlot* QuitButtonSlot = RootOverlay->AddChildToOverlay(QuitGameButton))
	{
		QuitButtonSlot->SetHorizontalAlignment(HAlign_Right);
		QuitButtonSlot->SetVerticalAlignment(VAlign_Top);
		QuitButtonSlot->SetPadding(FMargin(0.0f, 20.0f, 20.0f, 0.0f));
	}
}

void UPFServerTestWidget::ConfigureMouseInput()
{
	APlayerController* PlayerController = GetOwningPlayer();
	if (!PlayerController)
	{
		return;
	}

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(TakeWidget());
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);
	PlayerController->bEnableClickEvents = true;
	PlayerController->bEnableMouseOverEvents = true;
}

void UPFServerTestWidget::EnsureDirectJoinPanel()
{
	if (!WidgetTree || WidgetTree->FindWidget(TEXT("DirectJoinBorder")))
	{
		return;
	}

	UVerticalBox* ParentBox = Cast<UVerticalBox>(LobbyIdInput->GetParent());
	if (!ParentBox || JoinLobbyButton->GetParent() != ParentBox)
	{
		return;
	}

	const int32 InsertIndex = ParentBox->GetChildIndex(LobbyIdInput);
	ParentBox->RemoveChild(LobbyIdInput);
	ParentBox->RemoveChild(JoinLobbyButton);

	UBorder* DirectJoinBorder = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(),
		TEXT("DirectJoinBorder"));
	DirectJoinBorder->SetPadding(FMargin(12.0f));
	DirectJoinBorder->SetBrushColor(FLinearColor(0.035f, 0.045f, 0.065f, 0.92f));

	UVerticalBox* DirectJoinBox = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(),
		TEXT("DirectJoinBox"));
	DirectJoinBorder->SetContent(DirectJoinBox);
	ParentBox->InsertChildAt(InsertIndex, DirectJoinBorder);

	UTextBlock* DirectJoinTitle = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("DirectJoinTitle"));
	DirectJoinTitle->SetText(LOCTEXT("DirectJoinTitle", "로비 ID로 직접 참가"));
	DirectJoinTitle->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	if (UVerticalBoxSlot* TitleSlot = DirectJoinBox->AddChildToVerticalBox(DirectJoinTitle))
	{
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	DirectJoinBox->AddChildToVerticalBox(LobbyIdInput);
	if (UVerticalBoxSlot* JoinButtonSlot = DirectJoinBox->AddChildToVerticalBox(JoinLobbyButton))
	{
		JoinButtonSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
	}
}

void UPFServerTestWidget::EnsureJoinLobbyButtonLabel()
{
	if (JoinLobbyButton->GetContent() || !WidgetTree)
	{
		return;
	}

	UTextBlock* JoinButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("JoinLobbyButtonLabel"));
	JoinButtonLabel->SetText(LOCTEXT("JoinLobbyButtonLabel", "로비 ID로 참가"));
	JoinLobbyButton->SetContent(JoinButtonLabel);
}

void UPFServerTestWidget::NativeDestruct()
{
	UnbindOnlineEvents();
	if (StartGameButton)
	{
		StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartGameClicked);
	}
	if (StartRobotButton)
	{
		StartRobotButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartRobotClicked);
	}

	CreateLobbyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCreateLobbyClicked);
	FindLobbyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleFindLobbiesClicked);
	JoinLobbyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleJoinLobbyByIdClicked);
	if (QuitGameButton)
	{
		QuitGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleQuitGameClicked);
	}

	OnlineSubsystem = nullptr;
	Super::NativeDestruct();
}

void UPFServerTestWidget::HandleQuitGameClicked()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

void UPFServerTestWidget::HandleStartGameClicked()
{
	StartTest(false);
}

void UPFServerTestWidget::HandleStartRobotClicked()
{
	StartTest(true);
}

void UPFServerTestWidget::StartTest(bool bRobot)
{
	if (!OnlineSubsystem || !OnlineSubsystem->IsLobbyOwner())
	{
		SetStatus(LOCTEXT("StartGameOwnerOnly", "게임은 로비 방장만 시작할 수 있습니다."));
		UpdateStartGameButton();
		return;
	}

	if (bRobot && OnlineSubsystem->GetLobbyMembers().Num() != 2)
	{
		SetStatus(LOCTEXT("NeedTwo", "로봇 시험은 방장을 포함해 두 명일 때 시작할 수 있습니다."));
		UpdateStartGameButton();
		return;
	}
	StartGameButton->SetIsEnabled(false);
	if (StartRobotButton) StartRobotButton->SetIsEnabled(false);
	const FPFOnlineResult Result = OnlineSubsystem->StartListenMatch(
		bRobot ? TEXT("/Game/PF2/Maps/RobotTest/L_RobotTest") : TEXT("/Game/ServerTest/L_MovementTest"),
		bRobot ? TEXT("RobotCoop=1") : TEXT(""));
	HandleImmediateResult(Result, LOCTEXT("StartingGame", "게임을 시작하는 중..."));
	if (!Result.bSuccess)
	{
		UpdateStartGameButton();
	}
}

void UPFServerTestWidget::HandleCreateLobbyClicked()
{
	if (!OnlineSubsystem)
	{
		SetStatus(LOCTEXT("CreateMissingSubsystem", "로비를 생성할 수 없습니다: PFOnline 없음"));
		return;
	}

	FPFLobbyCreateRequest Request;
	Request.DisplayName = TEXT("PFOnline Test Lobby");
	Request.MaxMembers = 4;
	Request.Visibility = EPFLobbyVisibility::Public;
	Request.ProtocolVersion = TEXT("1");

	HandleImmediateResult(
		OnlineSubsystem->CreateLobby(Request),
		LOCTEXT("CreatingLobby", "공개 로비 생성 중..."));
}

void UPFServerTestWidget::HandleFindLobbiesClicked()
{
	if (!OnlineSubsystem)
	{
		SetStatus(LOCTEXT("FindMissingSubsystem", "로비를 검색할 수 없습니다: PFOnline 없음"));
		return;
	}

	FPFLobbySearchRequest Request;
	Request.MaxResults = 50;
	Request.ProtocolVersion = TEXT("1");

	HandleImmediateResult(
		OnlineSubsystem->FindLobbies(Request),
		LOCTEXT("FindingLobbies", "공개 로비 검색 중..."));
}

void UPFServerTestWidget::HandleJoinLobbyByIdClicked()
{
	if (!OnlineSubsystem)
	{
		SetStatus(LOCTEXT("JoinMissingSubsystem", "로비에 참가할 수 없습니다: PFOnline 없음"));
		return;
	}

	FString LobbyId = LobbyIdInput->GetText().ToString();
	LobbyId.TrimStartAndEndInline();
	HandleImmediateResult(
		OnlineSubsystem->JoinLobbyById(LobbyId),
		FText::Format(LOCTEXT("JoiningLobby", "로비 {0} 참가 요청 중..."), FText::FromString(LobbyId)));
}

void UPFServerTestWidget::HandleServiceStateChanged(const EPFOnlineServiceState State)
{
	SetStatus(DescribeServiceState(State));
}

void UPFServerTestWidget::HandleLobbyCreated(const FPFOnlineResult Result, const FPFLobbySummary Lobby)
{
	if (!Result.bSuccess)
	{
		SetStatus(DescribeResult(Result));
		return;
	}

	LobbyIdInput->SetText(FText::FromString(Lobby.LobbyId.Value));
	LobbyIdInput->SetKeyboardFocus();
	SetStatus(FText::Format(
		LOCTEXT("LobbyCreated", "로비 생성 완료\nLobby ID: {0}\n인원: {1}/{2}"),
		FText::FromString(Lobby.LobbyId.Value),
		FText::AsNumber(Lobby.CurrentMembers),
		FText::AsNumber(Lobby.MaxMembers)));
	UpdateStartGameButton();
}

void UPFServerTestWidget::HandleLobbySearchCompleted(
	const FPFOnlineResult Result,
	const TArray<FPFLobbySummary>& Lobbies)
{
	if (!Result.bSuccess)
	{
		SetStatus(DescribeResult(Result));
		return;
	}

	FString Summary = FString::Printf(TEXT("검색 완료: %d개"), Lobbies.Num());
	for (const FPFLobbySummary& Lobby : Lobbies)
	{
		Summary += FString::Printf(
			TEXT("\n%s | %s | %d/%d"),
			*Lobby.LobbyId.Value,
			*Lobby.DisplayName,
			Lobby.CurrentMembers,
			Lobby.MaxMembers);
	}
	SetStatus(FText::FromString(Summary));
}

void UPFServerTestWidget::HandleLobbyJoined(const FPFOnlineResult Result, const FPFLobbySummary Lobby)
{
	if (!Result.bSuccess)
	{
		SetStatus(DescribeResult(Result));
		return;
	}

	SetStatus(FText::Format(
		LOCTEXT("LobbyJoined", "로비 참가 완료\nLobby ID: {0}\n방장: {1}"),
		FText::FromString(Lobby.LobbyId.Value),
		FText::FromString(Lobby.OwnerDisplayName)));
	UpdateLobbyMembers(OnlineSubsystem ? OnlineSubsystem->GetLobbyMembers() : TArray<FPFUserId>());
	UpdateStartGameButton();
}

void UPFServerTestWidget::HandleLobbyMembersChanged(const TArray<FPFUserId>& Members)
{
	UpdateLobbyMembers(Members);
	UpdateLobbyStatus();
	UpdateStartGameButton();
}

void UPFServerTestWidget::HandleOnlineError(const FPFOnlineResult Result)
{
	SetStatus(DescribeResult(Result));
	UpdateStartGameButton();
}

void UPFServerTestWidget::BindOnlineEvents()
{
	if (!OnlineSubsystem)
	{
		return;
	}

	OnlineSubsystem->OnServiceStateChanged.AddUniqueDynamic(this, &ThisClass::HandleServiceStateChanged);
	OnlineSubsystem->OnLobbyCreated.AddUniqueDynamic(this, &ThisClass::HandleLobbyCreated);
	OnlineSubsystem->OnLobbySearchCompleted.AddUniqueDynamic(this, &ThisClass::HandleLobbySearchCompleted);
	OnlineSubsystem->OnLobbyJoined.AddUniqueDynamic(this, &ThisClass::HandleLobbyJoined);
	OnlineSubsystem->OnLobbyMembersChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyMembersChanged);
	OnlineSubsystem->OnOnlineError.AddUniqueDynamic(this, &ThisClass::HandleOnlineError);
}

void UPFServerTestWidget::UnbindOnlineEvents()
{
	if (!OnlineSubsystem)
	{
		return;
	}

	OnlineSubsystem->OnServiceStateChanged.RemoveDynamic(this, &ThisClass::HandleServiceStateChanged);
	OnlineSubsystem->OnLobbyCreated.RemoveDynamic(this, &ThisClass::HandleLobbyCreated);
	OnlineSubsystem->OnLobbySearchCompleted.RemoveDynamic(this, &ThisClass::HandleLobbySearchCompleted);
	OnlineSubsystem->OnLobbyJoined.RemoveDynamic(this, &ThisClass::HandleLobbyJoined);
	OnlineSubsystem->OnLobbyMembersChanged.RemoveDynamic(this, &ThisClass::HandleLobbyMembersChanged);
	OnlineSubsystem->OnOnlineError.RemoveDynamic(this, &ThisClass::HandleOnlineError);
}

void UPFServerTestWidget::UpdateLobbyMembers(const TArray<FPFUserId>& Members)
{
	if (!LobbyMembersText)
	{
		return;
	}

	if (Members.IsEmpty())
	{
		LobbyMembersText->SetText(LOCTEXT("NoLobbyMembers", "현재 연결된 사용자가 없습니다."));
		return;
	}

	FString MemberList;
	for (const FPFUserId& Member : Members)
	{
		if (!Member.IsValid())
		{
			continue;
		}
		const FString Name = Member.DisplayName.IsEmpty() || Member.DisplayName == Member.Value
			? LOCTEXT("LoadingSteamName", "Steam 이름 불러오는 중...").ToString()
			: Member.DisplayName;
		MemberList += FString::Printf(TEXT("• %s\n"), *Name);
	}
	MemberList.RemoveFromEnd(TEXT("\n"));
	LobbyMembersText->SetText(MemberList.IsEmpty()
		? LOCTEXT("NoValidLobbyMembers", "현재 연결된 사용자가 없습니다.")
		: FText::FromString(MemberList));
}

void UPFServerTestWidget::UpdateLobbyStatus()
{
	if (!OnlineSubsystem)
	{
		return;
	}

	const FPFLobbySummary Lobby = OnlineSubsystem->GetCurrentLobby();
	if (!Lobby.LobbyId.IsValid())
	{
		return;
	}

	SetStatus(FText::Format(
		LOCTEXT("LobbyStatus", "로비 연결됨\nLobby ID: {0}\n방장: {1}\n인원: {2}/{3}"),
		FText::FromString(Lobby.LobbyId.Value),
		FText::FromString(Lobby.OwnerDisplayName),
		FText::AsNumber(Lobby.CurrentMembers),
		FText::AsNumber(Lobby.MaxMembers)));
}

void UPFServerTestWidget::UpdateStartGameButton()
{
	if (!StartGameButton)
	{
		return;
	}

	const bool bCanStart = OnlineSubsystem
		&& OnlineSubsystem->IsLobbyOwner()
		&& OnlineSubsystem->GetCurrentLobby().LobbyId.IsValid()
		&& OnlineSubsystem->GetCurrentLobby().MatchState == EPFLobbyMatchState::Waiting;
	StartGameButton->SetVisibility(bCanStart ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	StartGameButton->SetIsEnabled(bCanStart);
	if (StartRobotButton)
	{
		StartRobotButton->SetVisibility(bCanStart ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		StartRobotButton->SetIsEnabled(bCanStart && OnlineSubsystem->GetLobbyMembers().Num() == 2);
	}
}

void UPFServerTestWidget::HandleImmediateResult(const FPFOnlineResult& Result, const FText& PendingMessage)
{
	SetStatus(Result.bSuccess ? PendingMessage : DescribeResult(Result));
}

void UPFServerTestWidget::SetStatus(const FText& Message)
{
	StatusText->SetText(Message);
}

FText UPFServerTestWidget::DescribeResult(const FPFOnlineResult& Result)
{
	const UEnum* ErrorEnum = StaticEnum<EPFOnlineError>();
	const FString ErrorName = ErrorEnum
		? ErrorEnum->GetNameStringByValue(static_cast<int64>(Result.Error))
		: TEXT("Unknown");

	return Result.ProviderDiagnostic.IsEmpty()
		? FText::Format(LOCTEXT("OperationFailed", "온라인 작업 실패: {0}"), FText::FromString(ErrorName))
		: FText::Format(
			LOCTEXT("OperationFailedDiagnostic", "온라인 작업 실패: {0}\n진단: {1}"),
			FText::FromString(ErrorName),
			FText::FromString(Result.ProviderDiagnostic));
}

FText UPFServerTestWidget::DescribeServiceState(const EPFOnlineServiceState State)
{
	switch (State)
	{
	case EPFOnlineServiceState::Ready:
		return LOCTEXT("ServiceReady", "서비스 상태: 준비 완료");
	case EPFOnlineServiceState::Initializing:
		return LOCTEXT("ServiceInitializing", "서비스 상태: 초기화 중");
	case EPFOnlineServiceState::Unavailable:
	default:
		return LOCTEXT("ServiceUnavailable", "서비스 상태: 사용 불가");
	}
}

#undef LOCTEXT_NAMESPACE
