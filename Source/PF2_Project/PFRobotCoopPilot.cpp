#include "PFRobotCoopPilot.h"

#include "Camera/CameraComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "PFRobotGrounding.h"
#include "PFRobotTestPawn.h"

APFRobotCoopPilot::APFRobotCoopPilot()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(30.f);
	SetMinNetUpdateFrequency(20.f);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("ViewRoot")));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetFieldOfView(56.f);
}

void APFRobotCoopPilot::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(APFRobotCoopPilot, Frame, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(APFRobotCoopPilot, bRightSide, COND_InitialOnly);
}

void APFRobotCoopPilot::AttachToRig(APFRobotTestPawn* Rig, bool bGuest)
{
	ServerRig = Rig;
	bRightSide = bGuest;
	Rig->AssignPilot(bGuest, this);
	AddTickPrerequisiteComponent(Rig->GetGrounding());
	UE_LOG(LogTemp, Display, TEXT("Robot co-op seat %s on %s"), bGuest ? TEXT("RIGHT") : TEXT("LEFT"), *Rig->GetName());
}

void APFRobotCoopPilot::ServerHoldChanged_Implementation(uint8 Keys, uint16 Sequence, uint16 MouseX, uint16 MouseY)
{
	ServerSetKeys_Implementation(Keys, Sequence, MouseX, MouseY);
}

void APFRobotCoopPilot::ServerSetKeys_Implementation(uint8 Keys, uint16 Sequence, uint16 MouseX, uint16 MouseY)
{
	if (!bRightSide || !GetController() || !ServerRig || (Keys & 0x80)) return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (static_cast<int16>(Sequence - KeySequence) <= 0) return;
	// Accumulated fixed-point deltas recover motion after a lost packet, including wrap.
	ServerRig->AimArm(true, static_cast<int16>(MouseX - MouseTotalX) / 64.f,
		static_cast<int16>(MouseY - MouseTotalY) / 64.f);
	MouseTotalX = MouseX;
	MouseTotalY = MouseY;
	KeySequence = Sequence;
	LastInputTime = Now;
	LastKeys = Keys;
}

uint8 APFRobotCoopPilot::GetRemoteKeys() const
{
	return GetWorld()->GetTimeSeconds() - LastInputTime < 0.30 ? LastKeys : 0;
}

void APFRobotCoopPilot::CaptureFrame()
{
	const UPFRobotGrounding* Ground = ServerRig->GetGrounding();
	Frame.Origin = ServerRig->GetViewOrigin();
	Frame.Facing = ServerRig->GetActorRotation();
	Frame.MeshTilt = ServerRig->GetRobotMesh()->GetRelativeRotation();
	Frame.Travel = Ground->Travel();
	Frame.Support = Ground->SupportIndex();
	Frame.bBothDown = Ground->BothDown();
	Frame.Balance = Ground->GetBalance();
	Frame.LeftKnee = ServerRig->ReadAngles(false).Knee;
	Frame.RightKnee = ServerRig->ReadAngles(true).Knee;
	Frame.HipYaw = ServerRig->GetTarget(bRightSide).Yaw;
	Frame.bPaired = ServerRig->HasPilot(false) && ServerRig->HasPilot(true);
	const FPFArmState& Arm = ServerRig->GetArm(bRightSide);
	Frame.ArmRaise = Arm.Raise;
	Frame.ArmSpread = Arm.Spread;
	Frame.Elbow = Arm.Elbow;
	Frame.Grip = Arm.Grip;
	Frame.bContact = Arm.Contact.IsValid();
	SetActorLocationAndRotation(Frame.Origin, Frame.Facing);
	if (!bRightSide) return;

	// The rigid v02 skeleton has fixed bone lengths. Send local rotations after Chaos.
	const auto Local = ServerRig->GetRobotMesh()->GetBoneSpaceTransformsView();
	Frame.Bones.SetNum(Local.Num());
	for (int32 Index = 0; Index < Local.Num(); ++Index)
	{
		Frame.Bones[Index] = Local[Index].Rotator();
	}
}

void APFRobotCoopPilot::DisplayFrame(float DeltaSeconds)
{
	if (Frame.Bones.IsEmpty()) return;
	const bool bFirst = !Display;
	if (bFirst)
	{
		Display = NewObject<UPoseableMeshComponent>(this);
		Display->SetupAttachment(RootComponent);
		Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Display->SetSkinnedAssetAndUpdate(GetDefault<APFRobotTestPawn>()->GetRobotMesh()->GetSkeletalMeshAsset());
		Display->RegisterComponent();
	}
	if (Display->BoneSpaceTransforms.Num() != Frame.Bones.Num()) return;
	const float Alpha = bFirst || FVector::DistSquared(Frame.Origin, GetActorLocation()) > FMath::Square(75.f)
		? 1.f : 1.f - FMath::Exp(-32.f * DeltaSeconds);
	const FQuat Facing = FQuat::Slerp(GetActorQuat(), Frame.Facing.Quaternion(), Alpha);
	SetActorLocationAndRotation(FMath::Lerp(GetActorLocation(), FVector(Frame.Origin), Alpha), Facing);
	Display->SetRelativeRotation(FQuat::Slerp(Display->GetRelativeRotation().Quaternion(), Frame.MeshTilt.Quaternion(), Alpha));
	for (int32 Index = 0; Index < Frame.Bones.Num(); ++Index)
	{
		FTransform& Local = Display->BoneSpaceTransforms[Index];
		Local.SetRotation(FQuat::Slerp(Local.GetRotation(), Frame.Bones[Index].Quaternion(), Alpha));
	}
	Display->MarkRefreshTransformDirty();
}

void APFRobotCoopPilot::UpdateView()
{
	const double Side = bRightSide ? 1. : -1.;
	FVector Eye = bSideCamera ? FVector(0, Side * 830, 180) : FVector(-630, Side * 580, 365);
	if (Frame.Balance.Stability == EPFRobotStability::Fallen) Eye.Z += 170.;
	Camera->SetRelativeLocationAndRotation(Eye, (FVector(0, 0, 160) - Eye).Rotation());
}

void APFRobotCoopPilot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && ServerRig && ServerRig->IsRigReady()) CaptureFrame();

	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController()) return;
	if (!PC->IsMoveInputIgnored() && PC->WasInputKeyJustPressed(EKeys::V)) bSideCamera = !bSideCamera;
	UpdateView();
	if (HasAuthority() || !bRightSide) return;

	const uint8 Keys = FPFRobotInput::Read(*PC);
	if (!PC->IsMoveInputIgnored() && !PC->IsLookInputIgnored())
	{
		float X, Y;
		PC->GetInputMouseDelta(X, Y);
		PendingMouse += FVector2D(X, Y);
	}
	else
	{
		PendingMouse = FVector2D::ZeroVector;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// Send changes immediately, then repeat the full state to recover lost releases.
	if (Keys != LastKeys || Now - LastInputTime >= (PendingMouse.IsNearlyZero(.008) ? 0.05 : 1. / 40.))
	{
		const int32 DX = FMath::RoundToInt(PendingMouse.X * 64.);
		const int32 DY = FMath::RoundToInt(PendingMouse.Y * 64.);
		PendingMouse -= FVector2D(DX, DY) / 64.;
		MouseTotalX += DX;
		MouseTotalY += DY;
		++KeySequence;
		if ((Keys ^ LastKeys) & FPFRobotInput::HoldMask) ServerHoldChanged(Keys, KeySequence, MouseTotalX, MouseTotalY);
		else ServerSetKeys(Keys, KeySequence, MouseTotalX, MouseTotalY);
		LastKeys = Keys;
		LastInputTime = Now;
	}
	DisplayFrame(DeltaSeconds);
}
