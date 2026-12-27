#include "PFRobotTestGameMode.h"

#include "Engine/Canvas.h"
#include "PFMovementPlayerController.h"
#include "PFRobotTestPawn.h"

APFRobotTestGameMode::APFRobotTestGameMode()
{
	DefaultPawnClass = APFRobotTestPawn::StaticClass();
	PlayerControllerClass = APFMovementPlayerController::StaticClass();
	HUDClass = APFRobotTestHUD::StaticClass();
}

void APFRobotTestHUD::DrawHUD()
{
	Super::DrawHUD();
	const APFRobotTestPawn* Pawn = Cast<APFRobotTestPawn>(GetOwningPawn());
	if (!Pawn || !Canvas)
	{
		return;
	}

	const float Scale = FMath::Clamp(Canvas->SizeX / 1350.f, 0.78f, 1.5f);
	const bool bRight = Pawn->IsRightSelected();
	const FLinearColor Accent = bRight ? FLinearColor(1.f, 0.61f, 0.18f) : FLinearColor(0.23f, 0.86f, 1.f);
	float Y = 22.f;
	auto Line = [&](const FString& Text, FLinearColor Color = FLinearColor::White)
	{
		DrawText(Text, Color, 26.f, Y, nullptr, Scale);
		Y += 19.f * Scale;
	};
	if (!Pawn->IsRigReady())
	{
		Line(TEXT("Game v02   |   Check physics setup in Output Log"), FLinearColor::Red);
		return;
	}

	DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, 14.f, 310.f * Scale, 179.f * Scale + 8.f);
	Line(FString::Printf(TEXT("GAME  v02    /    %s    /    %s"), bRight ? TEXT("RIGHT") : TEXT("LEFT"), Pawn->GetDriveModeName()), Accent);
	const FPFLegAngles& Goal = Pawn->GetTarget(bRight);
	const FPFLegAngles Actual = Pawn->ReadAngles(bRight);
	Line(TEXT("Suspended    |    Target  /  Actual  (deg)"));
	Line(FString::Printf(TEXT("Hip Y             %+.2f  /  %+.2f"), Goal.HipY, Actual.HipY));
	Line(FString::Printf(TEXT("Hip X             %+.2f  /  %+.2f"), Goal.Splay, Actual.Splay));
	Line(FString::Printf(TEXT("Thigh X          %+.2f  /  %+.2f"), Goal.Thigh, Actual.Thigh));
	Line(FString::Printf(TEXT("Knee X          %+.2f  /  %+.2f"), Goal.Knee, Actual.Knee));
	const float OtherSplay = Pawn->ReadAngles(!bRight).Splay;
	Line(FString::Printf(TEXT("Spread L + R    %.1f deg"), Actual.Splay + OtherSplay), Accent);
	const FVector Foot = Pawn->ReadFootPosition(bRight);
	Line(FString::Printf(TEXT("Foot XYZ    %.1f   %.1f   %.1f  cm"), Foot.X, Foot.Y, Foot.Z), Accent);
	Line(TEXT("1 Hip    2 Thigh    3 Both    V View"));
	Y = Canvas->SizeY - 38.f * Scale;
	DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, Y - 6.f, 580.f * Scale, 29.f * Scale);
	Line(TEXT("W/S Forward/Back    A/D Spread    LCtrl Bend    Space Extend    Tab Side    R Reset"));
}
