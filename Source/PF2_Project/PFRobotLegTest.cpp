#if WITH_DEV_AUTOMATION_TESTS

#include "PFRobotTestPawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPFRobotLegTest, "PF2.Robot.LegMotors",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FRobotStep, TFunction<bool()>, Step);
bool FRobotStep::Update()
{
	return Step();
}
}

bool FPFRobotLegTest::RunTest(const FString& Parameters)
{
	UWorld* World = AutomationCommon::GetAnyGameWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APFRobotTestPawn* Robot = PC ? Cast<APFRobotTestPawn>(PC->GetPawn()) : nullptr;
	if (!Robot || !Robot->IsRigReady())
	{
		AddError(TEXT("Launch /Game/PF2/Maps/RobotTest/L_RobotTest in -game with an initialized Game v02 pawn."));
		return false;
	}

	const TWeakObjectPtr<APFRobotTestPawn> WeakRobot(Robot);
	auto Queue = [this, WeakRobot](float Wait, TFunction<void(APFRobotTestPawn&)> Action)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FRobotStep([this, WeakRobot, Wait, Action, Start = -1.]() mutable
		{
			if (!WeakRobot.IsValid() || !WeakRobot->GetController())
			{
				AddError(TEXT("Lost robot during drive test"));
				return true;
			}
			const double Now = WeakRobot->GetWorld()->GetTimeSeconds();
			if (Start < 0.) Start = Now;
			if (Now - Start < Wait) return false;
			Action(*WeakRobot.Get());
			return true;
		}));
	};
	auto Key = [&](FKey K, bool bDown)
	{
		Queue(0.f, [K, bDown](APFRobotTestPawn& Pawn)
		{
			CastChecked<APlayerController>(Pawn.GetController())->InputKey(
				FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
		});
	};
	auto Tap = [&](FKey K)
	{
		Key(K, true);
		Key(K, false);
	};
	Queue(0.f, [](APFRobotTestPawn& Pawn)
	{
		auto* Controller = CastChecked<APlayerController>(Pawn.GetController());
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::S, IE_Pressed, 1.f));
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::S, IE_Released, 0.f));
	});
	Queue(.1f, [this](APFRobotTestPawn& Pawn)
	{
		TestTrue(TEXT("Same-frame S tap moves left leg back"), Pawn.GetTarget(false).HipY > 0.f && Pawn.GetTarget(false).Thigh > 0.f);
	});
	for (bool bRight : {false, true})
	{
		const float Sign = bRight ? -1.f : 1.f;
		auto Check = [&](float Wait, FString Label, FPFLegAngles Expected, float FootX)
		{
			Queue(Wait, [this, bRight, Label, Expected, FootX](APFRobotTestPawn& Pawn)
			{
				const FPFLegAngles Actual = Pawn.ReadAngles(bRight);
				const FPFLegAngles Goal = Pawn.GetTarget(bRight);
				const FVector Foot = Pawn.ReadFootPosition(bRight);
				const FName Bone = bRight ? TEXT("foot_r") : TEXT("foot_l");
				const FVector Visible = Pawn.FindComponentByClass<USkeletalMeshComponent>()->GetBoneTransform(Bone, RTS_Actor).GetLocation();
				const FString Name = (bRight ? FString(TEXT("R ")) : FString(TEXT("L "))) + Label;
				UE_LOG(LogTemp, Display, TEXT("LegCheck %s hipY=%.2f splay=%.2f thigh=%.2f knee=%.2f foot=%s visible=%s"),
					*Name, Actual.HipY, Actual.Splay, Actual.Thigh, Actual.Knee, *Foot.ToString(), *Visible.ToString());
				TestEqual(Name + TEXT(" selected"), Pawn.IsRightSelected(), bRight);
				TestTrue(Name + TEXT(" target"), FMath::IsNearlyEqual(Goal.HipY, Expected.HipY, .01f)
					&& FMath::IsNearlyEqual(Goal.Thigh, Expected.Thigh, .01f)
					&& FMath::IsNearlyEqual(Goal.Knee, Expected.Knee, .01f)
					&& FMath::IsNearlyEqual(Goal.Splay, Expected.Splay, .01f));
				TestEqual(Name + TEXT(" hip"), Actual.HipY, Expected.HipY, 1.f);
				TestEqual(Name + TEXT(" thigh"), Actual.Thigh, Expected.Thigh, 1.f);
				TestEqual(Name + TEXT(" knee"), Actual.Knee, Expected.Knee, 1.f);
				TestEqual(Name + TEXT(" splay"), Actual.Splay, Expected.Splay, .3f);
				TestTrue(Name + TEXT(" mesh follows physics"), FVector::Dist(Visible, Foot) < 2.);
				if (FootX != 0.f) TestEqual(Name + TEXT(" foot X"), Foot.X, double(FootX), 4.);
				TestTrue(Name + TEXT(" other leg stays neutral"), FMath::Abs(Pawn.ReadFootPosition(!bRight).X + 3.) < 3.);
			});
		};
		if (bRight) Tap(EKeys::Tab);
		Tap(EKeys::R);
		Check(1.5f, TEXT("neutral"), {}, -3.f);
		Tap(EKeys::One);
		Key(EKeys::S, true);
		Check(2.f, TEXT("hip"), {Sign * 24.f}, -68.5f);
		Key(EKeys::S, false);
		Tap(EKeys::R);
		Tap(EKeys::Two);
		Key(EKeys::S, true);
		Check(2.f, TEXT("thigh"), {0.f, 0.f, 18.f}, -52.f);
		Key(EKeys::S, false);
		Tap(EKeys::Three);
		Key(EKeys::S, true);
		Check(2.f, TEXT("S"), {Sign * 24.f, 0.f, 18.f}, -111.f);
		Key(EKeys::S, false);
		Key(EKeys::W, true);
		Check(3.f, TEXT("W"), {-Sign * 45.f, 0.f, -15.f}, 132.f);
		Key(EKeys::W, false);
		Tap(EKeys::R);
		const FKey Out = bRight ? EKeys::D : EKeys::A;
		const FKey In = bRight ? EKeys::A : EKeys::D;
		Key(Out, true);
		Check(2.f, TEXT("spread"), {0.f, 45.f}, -3.f);
		Key(Out, false);
		Key(EKeys::W, true);
		Check(2.f, TEXT("wide forward"), {-Sign * 45.f, 45.f, -15.f}, 0.f);
		Key(EKeys::W, false);
		Key(EKeys::S, true);
		Check(3.f, TEXT("wide back"), {Sign * 24.f, 45.f, 18.f}, 0.f);
		Key(EKeys::S, false);
		Tap(EKeys::R);
		Key(Out, true);
		Queue(.4f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Splay at 60 degrees/sec"), Pawn.GetTarget(bRight).Splay, 24.f, 4.f);
		});
		Queue(.7f, [](APFRobotTestPawn&) {});
		Key(Out, false);
		Key(EKeys::LeftControl, true);
		Queue(.3f, [](APFRobotTestPawn&) {});
		Key(EKeys::LeftControl, false);
		Queue(.6f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			const float Held = Pawn.GetTarget(bRight).Knee;
			TestTrue(TEXT("Partial bend holds on release"), Held > 24.f && Held < 40.f);
			TestEqual(TEXT("Partial bend actual"), Pawn.ReadAngles(bRight).Knee, Held, 1.f);
		});
		Key(EKeys::LeftControl, true);
		Check(2.f, TEXT("bend"), {0.f, 45.f, 0.f, 70.f}, 0.f);
		Key(EKeys::LeftControl, false);
		Tap(EKeys::Tab);
		Queue(.5f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Hold inactive knee"), Pawn.ReadAngles(bRight).Knee, 70.f, 1.f);
		});
		Tap(EKeys::Tab);
		Check(.5f, TEXT("hold"), {0.f, 45.f, 0.f, 70.f}, 0.f);
		Key(EKeys::SpaceBar, true);
		Check(2.f, TEXT("extend"), {0.f, 45.f}, -3.f);
		Key(EKeys::SpaceBar, false);
		Key(In, true);
		Check(2.f, TEXT("release"), {}, -3.f);
		Key(In, false);
	}
	Key(EKeys::D, true);
	Queue(1.5f, [](APFRobotTestPawn&) {});
	Key(EKeys::D, false);
	Tap(EKeys::Tab);
	Key(EKeys::A, true);
	Queue(1.5f, [this](APFRobotTestPawn& Pawn)
	{
		const float Spread = Pawn.ReadAngles(false).Splay + Pawn.ReadAngles(true).Splay;
		UE_LOG(LogTemp, Display, TEXT("LegCheck both spread %.2f"), Spread);
		TestEqual(TEXT("Combined splay"), Spread, 90.f, .6f);
		TestTrue(TEXT("Both feet move outward"), Pawn.ReadFootPosition(false).Y < -145. && Pawn.ReadFootPosition(true).Y > 145.);
		if (FParse::Param(FCommandLine::Get(), TEXT("CaptureRobotSpread")))
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("RobotPhysicsQA/Visual/Spread90.png"), false, false);
		}
	});
	Key(EKeys::A, false);
	// Allow the requested game viewport frame to render before resetting the targets.
	Queue(.2f, [](APFRobotTestPawn&) {});
	Tap(EKeys::R);
	return true;
}

#endif
