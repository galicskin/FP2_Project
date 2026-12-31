#if WITH_DEV_AUTOMATION_TESTS

#include "PFRobotCoopPilot.h"
#include "PFRobotTestPawn.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPFRobotCoopTest, "PF2.Coop.TwoSeats",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForRobotPair, TFunction<bool()>, Step);
bool FWaitForRobotPair::Update() { return Step(); }
}

// Run on both a RobotCoop listen host and its client. The client only pushes
// after receiving the raised left knee, so neither machine can pass alone.
bool FPFRobotCoopTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRobotPair([this, Start = FPlatformTime::Seconds(), Phase = 0]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APFRobotCoopPilot* Pilot = PC ? Cast<APFRobotCoopPilot>(PC->GetPawn()) : nullptr;
		auto Key = [PC](FKey K, bool bPressed)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bPressed ? IE_Pressed : IE_Released, bPressed ? 1.f : 0.f));
		};
		if (FPlatformTime::Seconds() - Start > 90.)
		{
			if (Pilot)
			{
				Key(Pilot->HasAuthority() ? EKeys::SpaceBar : EKeys::S, false);
				Key(EKeys::RightMouseButton, false);
				Key(EKeys::LeftMouseButton, false);
			}
			AddError(FString::Printf(TEXT("Timed out waiting for co-op step %d"), Phase));
			return true;
		}
		if (!Pilot) return false;
		const FPFRobotFrame& Frame = Pilot->GetFrame();
		const bool bHost = Pilot->HasAuthority();
		if (Phase == 0)
		{
			if (!Frame.bPaired || (!bHost && Frame.LeftKnee < 55.f)) return false;
			TestEqual(TEXT("Correct seat"), Pilot->IsRightSide(), !bHost);
			Key(EKeys::Tab, true);
			Key(EKeys::Tab, false);
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX, IE_Axis, bHost ? -60.f : 60.f, 1));
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseY, IE_Axis, 100.f, 1));
			if (bHost)
			{
				Key(EKeys::SpaceBar, true);
			}
			else
			{
				Key(EKeys::RightMouseButton, true);
				Key(EKeys::LeftMouseButton, true);
				Phase = 3;
				return false;
			}
			Phase = 1;
			return false;
		}
		if (Phase == 3)
		{
			if (Frame.Grip < .99f || Frame.Elbow < 52.f) return false;
			TestTrue(TEXT("Guest right hand closes"), Frame.Grip > .99f);
			Key(EKeys::S, true);
			Phase = 1;
			return false;
		}
		if (Phase == 1)
		{
			if (bHost ? Frame.LeftKnee < 64.f : Frame.Travel < 15.f) return false;
			if (!bHost) Key(EKeys::S, false);
			Phase = 2;
			return false;
		}
		if (Frame.Travel < 15.f || (bHost && Frame.bPaired)) return false;
		UE_LOG(LogTemp, Display, TEXT("CoopCheck %s L=%.1f R=%.1f travel=%.1f support=%d paired=%d"),
			bHost ? TEXT("Host") : TEXT("Guest"), Frame.LeftKnee, Frame.RightKnee, Frame.Travel, Frame.Support, Frame.bPaired);
		TestTrue(TEXT("Left knee only"), Frame.LeftKnee > 50.f && FMath::Abs(Frame.RightKnee) < 2.f);
		TestTrue(TEXT("Right foot supports"), Frame.Support == 1);
		const auto& Balance = Frame.Balance;
		TestTrue(TEXT("Shared right-foot support"), Balance.Left.IsEmpty() && !Balance.Right.IsEmpty());
		TestEqual(TEXT("Shared robot mass"), Balance.MassKg, 414.4f, .2f);
		UE_LOG(LogTemp, Display, TEXT("CoopCheck balance host=%d mass=%.1f margin=%.2f"),
			bHost, Balance.MassKg, Balance.Measure().Margin);
		UE_LOG(LogTemp, Display, TEXT("CoopCheck arm host=%d up=%.1f out=%.1f elbow=%.1f grip=%.2f"),
			bHost, Frame.ArmRaise, Frame.ArmSpread, Frame.Elbow, Frame.Grip);
		TestTrue(TEXT("Mouse controls assigned arm"), Frame.ArmRaise > 0 && Frame.ArmSpread > 0);
		TestTrue(TEXT("Only host extended"), bHost ? Frame.Elbow < 4.f : Frame.Elbow > 50.f);
		TestEqual(TEXT("Only guest grips"), Frame.Grip, bHost ? 0.f : 1.f);
		int32 Rigs = 0;
		for (TActorIterator<APFRobotTestPawn> It(World); It; ++It)
		{
			++Rigs;
			TestTrue(TEXT("Right player alone commanded pitch"), It->GetManualPose(true).HipY < -1.f && It->GetManualPose(false).HipY == 0.f);
			TestFalse(TEXT("Released guest seat"), It->HasPilot(true));
		}
		TestEqual(TEXT("Exactly one server rig"), Rigs, bHost ? 1 : 0);
		if (bHost) Key(EKeys::SpaceBar, false);
		else
		{
			Key(EKeys::RightMouseButton, false);
			Key(EKeys::LeftMouseButton, false);
		}
		if (!bHost)
		{
			const auto* Mesh = Pilot->FindComponentByClass<UPoseableMeshComponent>();
			if (!TestNotNull(TEXT("Guest visual"), Mesh)) return true;
			const int32 Knee = Mesh->GetBoneIndex(TEXT("calf_l"));
			if (!TestTrue(TEXT("Guest bone count"), Mesh->BoneSpaceTransforms.IsValidIndex(Knee))) return true;
			const FQuat Ref = Mesh->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose()[Knee].GetRotation();
			const double Degrees = FMath::RadiansToDegrees(Ref.AngularDistance(Mesh->BoneSpaceTransforms[Knee].GetRotation()));
			TestTrue(TEXT("Rendered knee follows server"), FMath::Abs(Degrees - Frame.LeftKnee) < 8.);
			for (FName Finger : {FName(TEXT("index_01_l")), FName(TEXT("index_01_r"))})
			{
				const int32 Index = Mesh->GetBoneIndex(Finger);
				if (!TestTrue(TEXT("Guest finger bone"), Mesh->BoneSpaceTransforms.IsValidIndex(Index))) continue;
				const FQuat Rest = Mesh->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose()[Index].GetRotation();
				const double Curl = FMath::RadiansToDegrees(Rest.AngularDistance(Mesh->BoneSpaceTransforms[Index].GetRotation()));
				TestEqual(TEXT("Replicated finger pose"), Curl, Finger == TEXT("index_01_r") ? 51. : 0., 6.);
			}
		}
		return true;
	}));
	return true;
}

#endif
