#if WITH_DEV_AUTOMATION_TESTS

#include "PFRobotTestPawn.h"
#include "PFRobotTestGameMode.h"
#include "PFRobotGrounding.h"
#include "PFRobotHandTarget.h"
#include "Engine/SkeletalMesh.h"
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
	auto WaitFor = [&](float Seconds)
	{
		Queue(Seconds, [](APFRobotTestPawn&) {});
	};
	auto Hold = [&](FKey K, float Duration)
	{
		Key(K, true);
		WaitFor(Duration);
		Key(K, false);
	};
	auto Snapshot = [&](FString Label, int32 Expected)
	{
		Queue(.7f, [this, Label, Expected](APFRobotTestPawn& Pawn)
		{
			const UPFRobotGrounding* Ground = Pawn.GetGrounding();
			const FVector L = Ground->SolePosition(0);
			const FVector R = Ground->SolePosition(1);
			UE_LOG(LogTemp, Display, TEXT("WalkCheck %s support=%s travel=%.2f slip=%.3f rootZ=%.2f L=%s R=%s"),
				*Label, Ground->ContactName(), Ground->Travel(), Ground->Slip(), Pawn.GetActorLocation().Z, *L.ToString(), *R.ToString());
			if (Expected == INDEX_NONE) TestTrue(Label + TEXT(" double support"), Ground->BothDown());
			else TestEqual(Label + TEXT(" support"), Ground->SupportIndex(), Expected);
			TestTrue(Label + TEXT(" slip"), Ground->Slip() < .5f);
			TestTrue(Label + TEXT(" sole clearance"), L.Z > -.5 && R.Z > -.5);
			const FPFRobotBalance& B = Ground->GetBalance();
			const FPFSupportArea Area = B.Measure();
			UE_LOG(LogTemp, Display, TEXT("BalanceCheck %s mass=%.2f COM=%s left=%d right=%d margin=%.2f"),
				*Label, B.MassKg, *B.Center.ToString(), B.Left.Num(), B.Right.Num(), Area.Margin);
			TestTrue(TEXT("COM above ground"), B.Center.Z > 100 && B.Center.Z < 300);
			TestEqual(TEXT("Mass excludes the reference root"), B.MassKg, 414.4f, .2f);
			TestTrue(TEXT("Support polygon"), Area.Boundary.Num() >= 3);
			if (Label == TEXT("landing") || Label == TEXT("lift"))
			{
				const bool bStanding = Label == TEXT("landing");
				TestTrue(TEXT("Projected COM relative to active feet"), bStanding ? Area.Margin > 10. : Area.Margin < -5.);
				TestEqual(TEXT("Left support included"), !B.Left.IsEmpty(), bStanding || Expected == 0);
				TestEqual(TEXT("Right support included"), !B.Right.IsEmpty(), bStanding || Expected == 1);
				if ((bStanding || Expected == 1) && FParse::Param(FCommandLine::Get(), TEXT("CaptureBalance")))
				{
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("RobotPhysicsQA/Visual") / (Label + TEXT(".png")), false, false);
				}
			}
		});
	};
	if (!Robot->GetGrounding()->IsEnabled()) Tap(EKeys::G);
	if (Robot->IsRightSelected()) Tap(EKeys::Tab);
	Tap(EKeys::Three);
	const auto* HUD = Cast<APFRobotTestHUD>(PC->GetHUD());
	const bool bEnabledOverlay = HUD && !HUD->IsBalanceVisible();
	if (bEnabledOverlay) Tap(EKeys::B);
	WaitFor(.1f);
	Queue(0.f, [this](APFRobotTestPawn& Pawn)
	{
		const auto* Overlay = Cast<APFRobotTestHUD>(CastChecked<APlayerController>(Pawn.GetController())->GetHUD());
		TestTrue(TEXT("B enables diagnostics"), Overlay && Overlay->IsBalanceVisible());
	});
	Tap(EKeys::R);
	Snapshot(TEXT("landing"), INDEX_NONE);
	Hold(EKeys::A, .3f);
	Queue(.2f, [this](APFRobotTestPawn& Pawn)
	{
		TestEqual(TEXT("Block splay with both feet down"), Pawn.GetTarget(false).Splay, 0.f);
		TestTrue(TEXT("PlayerStart settles on the deck"), FMath::Abs(Pawn.GetActorLocation().Z) < .5);
	});
	auto Anchor = MakeShared<FVector>();
	for (int32 Step = 0; Step < 2; ++Step)
	{
		const int32 Stance = 1 - Step;
		Key(EKeys::SpaceBar, true);
		WaitFor(.65f);
		Snapshot(TEXT("lift"), Stance);
		if (Step == 1) Hold(EKeys::W, .26f);
		Queue(.35f, [Anchor, Stance](APFRobotTestPawn& Pawn)
		{
			*Anchor = Pawn.GetGrounding()->SolePosition(Stance);
		});
		Tap(EKeys::Tab);
		Key(EKeys::SpaceBar, false);
		Key(EKeys::S, true);
		Queue(.1f, [this, Anchor, Stance](APFRobotTestPawn& Pawn)
		{
			TestTrue(TEXT("Planted sole XY during motion"),
				FVector::Dist2D(*Anchor, Pawn.GetGrounding()->SolePosition(Stance)) < .5);
		});
		WaitFor(.16f);
		Key(EKeys::S, false);
		Snapshot(TEXT("push"), Stance);
		Queue(0.f, [this, Anchor, Stance, Step](APFRobotTestPawn& Pawn)
		{
			const UPFRobotGrounding* Ground = Pawn.GetGrounding();
			TestTrue(TEXT("Same sole stays fixed during push"), FVector::Dist(*Anchor, Ground->SolePosition(Stance)) < 1.);
			TestTrue(TEXT("Forward displacement"), Ground->Travel() > 25.f * (Step + 1));
			if (Step == 0 && FParse::Param(FCommandLine::Get(), TEXT("CaptureRobotWalk")))
			{
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("RobotPhysicsQA/Visual/Walk.png"), false, false);
			}
		});
		Tap(EKeys::Tab);
		WaitFor(.5f);
		Snapshot(TEXT("plant"), Step);
		Tap(EKeys::Tab);
	}
	Tap(EKeys::R);
	WaitFor(1.f);
	Key(EKeys::SpaceBar, true);
	WaitFor(.75f);
	Tap(EKeys::Tab);
	Key(EKeys::SpaceBar, false);
	Hold(EKeys::W, .2f);
	Snapshot(TEXT("reverse"), 1);
	Queue(0.f, [this](APFRobotTestPawn& Pawn)
	{
		TestTrue(TEXT("Planted W reverses"), Pawn.GetGrounding()->Travel() < -25.f);
	});
	Tap(EKeys::Tab);
	// Verify against actual L_RobotTest terrain, including an unsupported landing over the recovery floor.
	auto DropAt = [&](FVector Location)
	{
		Tap(EKeys::R);
		// Wait for the R event to be consumed before moving away from PlayerStart.
		Queue(.1f, [Location](APFRobotTestPawn& Pawn)
		{
			Pawn.SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		});
	};
	// Let the motors finish returning from the previous one-legged push
	// before placing the toes on a specific edge of the first step.
	Tap(EKeys::R);
	WaitFor(1.f);
	DropAt(FVector(-28., 0., 155.));
	Queue(1.4f, [this](APFRobotTestPawn& Pawn)
	{
		const auto& B = Pawn.GetGrounding()->GetBalance();
		const auto Area = B.Measure();
		double MinX = BIG_NUMBER, MaxX = -BIG_NUMBER;
		for (const FVector& P : Area.Boundary)
		{
			MinX = FMath::Min(MinX, P.X + Pawn.GetActorLocation().X);
			MaxX = FMath::Max(MaxX, P.X + Pawn.GetActorLocation().X);
		}
		UE_LOG(LogTemp, Display, TEXT("BalanceCheck toe minX=%.2f maxX=%.2f margin=%.2f root=%s"), MinX, MaxX, Area.Margin, *Pawn.GetActorLocation().ToString());
		TestEqual(TEXT("Toes on the 30 cm tread"), Pawn.GetActorLocation().Z, 30., 1.);
		TestTrue(TEXT("Partial soles stop at the first riser"), MinX >= -1. && MinX < 1.5 && MaxX > 15. && MaxX < 40.);
		TestTrue(TEXT("COM behind the toes"), Area.Margin < 0.);
		if (FParse::Param(FCommandLine::Get(), TEXT("CaptureBalance")))
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("RobotPhysicsQA/Visual/toe.png"), false, false);
		}
	});
	WaitFor(.15f);
	DropAt(FVector(87.5, 0., 155.));
	Queue(1.4f, [this](APFRobotTestPawn& Pawn)
	{
		TestTrue(TEXT("First 30 cm stair tread"), FMath::Abs(Pawn.GetActorLocation().Z - 30.) < 1.
			&& Pawn.GetGrounding()->BothDown());
	});
	DropAt(FVector(600., -4160., 230.));
	Queue(1.5f, [this](APFRobotTestPawn& Pawn)
	{
		const UPFRobotGrounding* Ground = Pawn.GetGrounding();
		const FVector L = Ground->SolePosition(0);
		const FVector R = Ground->SolePosition(1);
		UE_LOG(LogTemp, Display, TEXT("WalkCheck slope support=%s L=%s R=%s"), Ground->ContactName(), *L.ToString(), *R.ToString());
		TestTrue(TEXT("10 deg ramp support"), Ground->SupportIndex() != INDEX_NONE);
		TestTrue(TEXT("Ramp produces ground contacts"), !Ground->GetBalance().Measure().Boundary.IsEmpty());
		const double Grade = FMath::Tan(FMath::DegreesToRadians(10.));
		TestTrue(TEXT("Ankles align to ramp"), FMath::Abs(L.Z - L.X * Grade) < 2. && FMath::Abs(R.Z - R.X * Grade) < 2.);
	});
	DropAt(FVector(850., 4820., 110.));
	Queue(.65f, [this](APFRobotTestPawn& Pawn)
	{
		TestEqual(TEXT("No anchor over gap"), Pawn.GetGrounding()->SupportIndex(), INDEX_NONE);
		TestTrue(TEXT("Falling"), Pawn.GetActorLocation().Z < -25.);
		const auto& B = Pawn.GetGrounding()->GetBalance();
		TestTrue(TEXT("No stale support while falling"), B.MassKg > 0.f && B.Measure().Boundary.IsEmpty());
	});
	Queue(.9f, [this](APFRobotTestPawn& Pawn)
	{
		UE_LOG(LogTemp, Display, TEXT("WalkCheck recovery %s"), *Pawn.GetActorLocation().ToString());
		TestTrue(TEXT("Lands on recovery floor"), FMath::Abs(Pawn.GetActorLocation().Z + 450.) < 1.);
	});
	Tap(EKeys::G);
	WaitFor(1.f);
	Queue(0.f, [this](APFRobotTestPawn& Pawn)
	{
		const auto& B = Pawn.GetGrounding()->GetBalance();
		TestTrue(TEXT("Suspended mode clears readings"), B.MassKg == 0.f && B.Measure().Boundary.IsEmpty());
	});
	if (bEnabledOverlay) Tap(EKeys::B);
	WaitFor(.1f);
	Queue(0.f, [this, bEnabledOverlay](APFRobotTestPawn& Pawn)
	{
		const auto* Overlay = Cast<APFRobotTestHUD>(CastChecked<APlayerController>(Pawn.GetController())->GetHUD());
		TestTrue(TEXT("B restores previous visibility"), Overlay && Overlay->IsBalanceVisible() != bEnabledOverlay);
	});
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
		Queue(.33f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Splay midway through curve"), Pawn.GetTarget(bRight).Splay, 26.f, 5.f);
		});
		Queue(.7f, [](APFRobotTestPawn&) {});
		Key(Out, false);
		Key(EKeys::SpaceBar, true);
		Queue(.25f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			const float Partial = Pawn.GetTarget(bRight).Knee;
			TestTrue(TEXT("Partial bend while held"), Partial > 20.f && Partial < 55.f);
		});
		Key(EKeys::SpaceBar, false);
		Check(.8f, TEXT("auto extend after partial bend"), {0.f, 45.f}, -3.f);
		Key(EKeys::SpaceBar, true);
		Check(2.f, TEXT("bend"), {0.f, 45.f, 0.f, 70.f}, 0.f);
		Tap(EKeys::Tab);
		Key(EKeys::SpaceBar, false);
		Queue(.5f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Hold inactive knee"), Pawn.ReadAngles(bRight).Knee, 70.f, 1.f);
			TestEqual(TEXT("No input transferred to new knee"), Pawn.GetTarget(!bRight).Knee, 0.f);
		});
		Tap(EKeys::Tab);
		Check(2.f, TEXT("extend"), {0.f, 45.f}, -3.f);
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
	Tap(EKeys::G);
	Snapshot(TEXT("return"), INDEX_NONE);
	for (bool bRight : {false, true})
	{
		Queue(0.f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Arm selection"), Pawn.IsRightSelected(), bRight);
			auto* PC = CastChecked<APlayerController>(Pawn.GetController());
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX, IE_Axis, bRight ? 60.f : -60.f, 1));
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseY, IE_Axis, 100.f, 1));
		});
		Queue(.2f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			const auto& Arm = Pawn.GetArm(bRight);
			TestTrue(TEXT("Mouse moves outward and up"), Arm.Spread > 0.f && Arm.Raise > 0.f);
			TestEqual(TEXT("Other shoulder unchanged"), Pawn.GetArm(!bRight).Raise, 0.f);
			Pawn.AimArm(bRight, bRight ? 100.f : -100.f, 0.f);
		});
		Key(EKeys::RightMouseButton, true);
		Queue(.7f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Abduction reduces elbow limit"), Pawn.GetArm(bRight).Elbow, 58.f);
		});
		Key(EKeys::RightMouseButton, false);
		Tap(EKeys::R);
		Queue(.15f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Elbow starts extended"), Pawn.GetArm(bRight).Elbow, 2.f);
		});
		Key(EKeys::RightMouseButton, true);
		Queue(.18f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestTrue(TEXT("Folding while held"), Pawn.GetArm(bRight).Elbow < 70 && Pawn.GetArm(bRight).Elbow > 5);
		});
		Key(EKeys::RightMouseButton, false);
		Queue(.55f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestEqual(TEXT("Release reverses fold"), Pawn.GetArm(bRight).Elbow, 2.f);
			Pawn.AimArm(bRight, bRight ? 10.f : -10.f, 28.f);
		});
		WaitFor(1.f);
		Key(EKeys::LeftMouseButton, true);
		Queue(.7f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			const auto& Arm = Pawn.GetArm(bRight);
			const auto* Pad = Cast<APFRobotHandPad>(Arm.Contact.Get());
			TestTrue(TEXT("Hand presses pad"), Pad && Pad->IsPressed());
			TestEqual(TEXT("Other fingers open"), Pawn.GetArm(!bRight).Grip, 0.f);
			auto* Mesh = Pawn.GetRobotMesh();
			auto Angle = [Mesh, bRight](const TCHAR* Bone)
			{
				const int32 Index = Mesh->GetBoneIndex(FName(*(FString(Bone) + (bRight ? TEXT("_r") : TEXT("_l")))));
				const auto& Ref = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton().GetRefBonePose()[Index];
				return FMath::RadiansToDegrees(Ref.GetRotation().AngularDistance(Mesh->GetBoneSpaceTransformsView()[Index].GetRotation()));
			};
			UE_LOG(LogTemp, Display, TEXT("ArmCheck R=%d raise=%.1f out=%.1f elbow=%.1f index=%.1f pad=%d"),
				bRight, Angle(TEXT("clavicle")), Angle(TEXT("upperarm")), Angle(TEXT("lowerarm")), Angle(TEXT("index_01")), Pad != nullptr);
			TestEqual(TEXT("Shoulder pose"), Angle(TEXT("clavicle")), 70., 2.);
			TestEqual(TEXT("Upper arm pose"), Angle(TEXT("upperarm")), 25., 2.);
			TestEqual(TEXT("Extended elbow"), Angle(TEXT("lowerarm")), 2., 2.);
			TestEqual(TEXT("Closed index"), Angle(TEXT("index_01")), 51., 2.);
			TestEqual(TEXT("Closed thumb"), Angle(TEXT("thumb_01")), 30., 2.);
			const auto& B = Pawn.GetGrounding()->GetBalance();
			TestTrue(TEXT("Weight follows extended arm"), bRight ? B.Center.Y > .1 : B.Center.Y < -.1);
			if (FParse::Param(FCommandLine::Get(), TEXT("CaptureRobotHands")))
			{
				const TCHAR* File = bRight ? TEXT("RobotPhysicsQA/Visual/RightHand.png") : TEXT("RobotPhysicsQA/Visual/LeftHand.png");
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / File, false, false);
			}
		});
		WaitFor(.15f);
		Key(EKeys::LeftMouseButton, false);
		Queue(.4f, [this, bRight](APFRobotTestPawn& Pawn)
		{
			TestFalse(TEXT("Released pad"), Pawn.GetArm(bRight).Contact.IsValid());
			TestEqual(TEXT("Grip opens"), Pawn.GetArm(bRight).Grip, 0.f);
		});
		Tap(EKeys::R);
		Tap(EKeys::Tab);
		WaitFor(.7f);
	}
	return true;
}

#endif
