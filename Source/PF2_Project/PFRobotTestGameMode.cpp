#include "PFRobotTestGameMode.h"

#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "PFRobotCoopPilot.h"
#include "PFRobotHandTarget.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "PFMovementPlayerController.h"
#include "PFRobotTestPawn.h"
#include "PFRobotGrounding.h"

APFRobotTestGameMode::APFRobotTestGameMode()
{
	DefaultPawnClass = APFRobotTestPawn::StaticClass();
	PlayerControllerClass = APFMovementPlayerController::StaticClass();
	HUDClass = APFRobotTestHUD::StaticClass();
}

void APFRobotTestGameMode::StartPlay()
{
	Super::StartPlay();
	for (TActorIterator<APlayerStart> Start(GetWorld()); Start; ++Start)
	{
		const FVector Origin = Start->GetActorLocation();
		FHitResult Floor;
		if (!GetWorld()->LineTraceSingleByObjectType(Floor, Origin, Origin - FVector(0, 0, 400),
			FCollisionObjectQueryParams(ECC_WorldStatic))) continue;
		const FRotator Facing(0, Start->GetActorRotation().Yaw, 0);
		for (double Side : {-1., 1.})
		{
			const FVector Location = Floor.ImpactPoint + Facing.RotateVector(FVector(111, Side * 140, 263));
			GetWorld()->SpawnActor<APFRobotHandPad>(Location, Facing);
		}
		break;
	}
}

void APFRobotTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	if (UGameplayStatics::ParseOption(Options, TEXT("RobotCoop")) == TEXT("1"))
	{
		DefaultPawnClass = APFRobotCoopPilot::StaticClass();
	}
}

void APFRobotTestGameMode::PreLogin(const FString& Options, const FString& Address,
	const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty() && SharedRig && SharedRig->HasPilot(true))
	{
		ErrorMessage = TEXT("Robot seats full");
	}
}

APawn* APFRobotTestGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	if (DefaultPawnClass != APFRobotCoopPilot::StaticClass())
	{
		return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
	}

	const bool bGuest = !NewPlayer->IsLocalController();
	if (!SharedRig)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SharedRig = GetWorld()->SpawnActor<APFRobotTestPawn>(APFRobotTestPawn::StaticClass(), SpawnTransform, Params);
		if (!SharedRig) return nullptr;
		SharedRig->SetReplicates(false);
	}
	if (SharedRig->HasPilot(bGuest)) return nullptr;
	APFRobotCoopPilot* Pilot = Cast<APFRobotCoopPilot>(
		Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform));
	if (Pilot)
	{
		Pilot->AttachToRig(SharedRig, bGuest);
	}
	return Pilot;
}

void APFRobotTestHUD::DrawHUD()
{
	Super::DrawHUD();
	const APFRobotTestPawn* Pawn = Cast<APFRobotTestPawn>(GetOwningPawn());
	const APFRobotCoopPilot* Pilot = Cast<APFRobotCoopPilot>(GetOwningPawn());
	if ((!Pawn && !Pilot) || !Canvas)
	{
		return;
	}

	const float Scale = FMath::Clamp(Canvas->SizeX / 1350.f, 0.78f, 1.5f);
	const FPFRobotBalance& State = Pilot ? Pilot->GetFrame().Balance : Pawn->GetGrounding()->GetBalance();
	const bool bGuest = Pilot && Pilot->IsRightSide();
	if (Pilot || Pawn->GetGrounding()->IsEnabled())
	{
		const bool bSafe = State.Stability == EPFRobotStability::Safe;
		const bool bFallen = State.Stability == EPFRobotStability::Fallen;
		const bool bEdge = State.Stability == EPFRobotStability::Recovering;
		const bool bAir = State.Stability == EPFRobotStability::Airborne;
		const bool bDanger = bFallen || bEdge || bAir;
		const FLinearColor Color = bFallen || State.DangerPercent >= 75 ? FLinearColor(1.f, .28f, .17f) :
			bDanger ? FLinearColor(1.f, .75f, .18f) : FLinearColor(.28f, .9f, .82f);
		const float W = 292.f * Scale;
		const float X = (Canvas->SizeX - W) * .5f;
		const float Top = Canvas->SizeY - 90.f * Scale;
		FString Label = bSafe ? TEXT("SAFE") : TEXT("FALLS ON");
		Label += bGuest ? TEXT("     Host controls mode") : TEXT("     F  Toggle falls");
		if (bAir) Label = TEXT("AIRBORNE    Align feet to land");
		if (bEdge)
		{
			const TCHAR* Advice = State.LeanDegrees < 12.f ? TEXT("Steady") :
				State.LeanDegrees < 20.f ? TEXT("Counter lean") : TEXT("Plant a foot");
			Label = FString::Printf(TEXT("LEAN  %.1f deg     %s"), State.LeanDegrees, Advice);
		}
		if (bFallen) Label = bGuest ? TEXT("FALLEN    Waiting for host reset") : TEXT("FALLEN    R  Reset     F  Safe mode");
		DrawRect(FLinearColor(.008f, .015f, .024f, .92f), X, Top, W, 34.f * Scale);
		DrawText(Label, Color, X + 12.f * Scale, Top + 6.f * Scale, nullptr, Scale);
		DrawRect(Color, X, Top + 30.f * Scale, W * (bSafe ? 1.f : State.DangerPercent * .01f), 4.f * Scale);
		if (bFallen) return;
	}
	if (bShowBalance)
	{
		if (Pilot) DrawBalance(Pilot->GetFrame().Balance, Pilot->GetActorTransform(), Scale);
		else if (Pawn->IsRigReady()) DrawBalance(Pawn->GetGrounding()->GetBalance(), Pawn->GetActorTransform(), Scale);
	}
	const bool bRight = Pilot ? Pilot->IsRightSide() : Pawn->IsRightSelected();
	const FLinearColor Accent = bRight ? FLinearColor(1.f, 0.61f, 0.18f) : FLinearColor(0.23f, 0.86f, 1.f);
	float Y = 22.f;
	auto Line = [&](const FString& Text, FLinearColor Color = FLinearColor::White)
	{
		DrawText(Text, Color, 26.f, Y, nullptr, Scale);
		Y += 19.f * Scale;
	};
	auto ArmInfo = [&](float Raise, float Spread, float Elbow, float Grip, bool bContact)
	{
		const TCHAR* Direction = Spread < 0.f ? TEXT("In") : TEXT("Out");
		Line(FString::Printf(TEXT("Arm target   Up %+.0f   %s %.0f   Elbow %.0f"), Raise, Direction, FMath::Abs(Spread), Elbow), Accent);
		Line(FString::Printf(TEXT("Hand   %.0f%%    %s"), 100.f * Grip, bContact ? TEXT("CONTACT") : TEXT("")), bContact ? FLinearColor::Green : Accent);
		Line(TEXT("Mouse  Aim    Hold RMB  Bend   LMB  Grip"));
	};
	if (Pilot)
	{
		const FPFRobotFrame& Frame = Pilot->GetFrame();
		DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, 14.f, 330.f * Scale, 168.f * Scale);
		Line(bRight ? TEXT("ROBOT  CO-OP    /    RIGHT  SIDE") : TEXT("ROBOT  CO-OP    /    LEFT  SIDE"), Accent);
		Line(Frame.bPaired ? TEXT("2 / 2    Connected") : TEXT("1 / 2    Waiting for partner..."));
		Line(FString::Printf(TEXT("Knee    L %.1f    R %.1f deg"), Frame.LeftKnee, Frame.RightKnee));
		const TCHAR* Foot = Frame.Support < 0 ? TEXT("Air") : (Frame.Support == 0 ? TEXT("Left") : TEXT("Right"));
		Line(FString::Printf(TEXT("Support    %s%s    Travel  %+.1f cm"), Frame.bBothDown ? TEXT("Both / ") : TEXT(""), Foot, Frame.Travel));
		Line(FString::Printf(TEXT("A/D Turn   Hip %+.1f   Body %+.1f   V View%s"),
			Frame.HipYaw, Frame.Facing.Yaw, bRight ? TEXT("") : TEXT("   R Reset")), Accent);
		ArmInfo(Frame.ArmRaise, Frame.ArmSpread, Frame.Elbow, Frame.Grip, Frame.bContact);
		Y = Canvas->SizeY - 38.f * Scale;
		DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, Y - 6.f, 540.f * Scale, 29.f * Scale);
		Line(TEXT("W/S Forward/Back    Hold Space to bend   Both to squat    B Balance   Esc Menu"));
		return;
	}
	if (!Pawn->IsRigReady())
	{
		Line(TEXT("Game v02   |   Check physics setup in Output Log"), FLinearColor::Red);
		return;
	}

	const UPFRobotGrounding* Ground = Pawn->GetGrounding();
	DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, 14.f, 330.f * Scale, 282.f * Scale);
	Line(FString::Printf(TEXT("GAME  v02    /    %s    /    %s"), bRight ? TEXT("RIGHT") : TEXT("LEFT"), Pawn->GetDriveModeName()), Accent);
	const FPFLegAngles& Goal = Pawn->GetTarget(bRight);
	const FPFLegAngles Actual = Pawn->ReadAngles(bRight);
	Line(FString::Printf(TEXT("%s    |    Target  /  Actual  (deg)"), Ground->IsEnabled() ? TEXT("Ground") : TEXT("Suspended")));
	Line(FString::Printf(TEXT("Hip Y             %+.2f  /  %+.2f"), Goal.HipY, Actual.HipY));
	if (Ground->IsEnabled()) Line(FString::Printf(TEXT("Hip yaw         %+.2f  /  %+.2f"), Goal.Yaw, Actual.Yaw));
	else Line(FString::Printf(TEXT("Hip X             %+.2f  /  %+.2f"), Goal.Splay, Actual.Splay));
	Line(FString::Printf(TEXT("Thigh X          %+.2f  /  %+.2f"), Goal.Thigh, Actual.Thigh));
	Line(FString::Printf(TEXT("Knee X          %+.2f  /  %+.2f"), Goal.Knee, Actual.Knee));
	if (Ground->IsEnabled()) Line(FString::Printf(TEXT("Body yaw       %+.1f deg"), Pawn->GetActorRotation().Yaw), Accent);
	else Line(FString::Printf(TEXT("Spread L + R    %.1f deg"), Actual.Splay + Pawn->ReadAngles(!bRight).Splay), Accent);
	const FVector Foot = Pawn->ReadFootPosition(bRight);
	Line(FString::Printf(TEXT("Foot XYZ    %.1f   %.1f   %.1f  cm"), Foot.X, Foot.Y, Foot.Z), Accent);
	Line(FString::Printf(TEXT("Support   %s     Slip   %.2f cm"), Ground->ContactName(), Ground->Slip()), Accent);
	Line(FString::Printf(TEXT("Travel  %+.1f cm    L/R gap  %.1f / %.1f"), Ground->Travel(), Ground->Clearance(0), Ground->Clearance(1)));
	Line(TEXT("1 Hip   2 Thigh   3 Both   V View   G Mode"));
	const auto& Arm = Pawn->GetArm(bRight);
	ArmInfo(Arm.Raise, Arm.Spread, Arm.Elbow, Arm.Grip, Arm.Contact.IsValid());
	Y = Canvas->SizeY - 38.f * Scale;
	DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.84f), 14.f, Y - 6.f, 720.f * Scale, 29.f * Scale);
	Line(FString::Printf(TEXT("W/S Forward/Back    A/D %s    Hold Space to bend leg    Tab Side    R Reset    B Balance"),
		Ground->IsEnabled() ? TEXT("Turn") : TEXT("Spread")));
}
