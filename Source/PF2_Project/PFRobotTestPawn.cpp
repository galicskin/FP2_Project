#include "PFRobotTestPawn.h"

#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
struct FLegBones
{
	FName Hip, Thigh, Knee, Roll, Foot;
};

const FLegBones Legs[] = {
	{TEXT("hip_l"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("ankle_roll_l"), TEXT("foot_l")},
	{TEXT("hip_r"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("ankle_roll_r"), TEXT("foot_r")}
};

const FName UpperLeft(TEXT("upperarm_l")), UpperRight(TEXT("upperarm_r"));
const FName LowerLeft(TEXT("lowerarm_l")), LowerRight(TEXT("lowerarm_r"));

void ConfigureHipRange(FConstraintInstance& Joint, float MaxDegrees)
{
	// Keep zero on the inner stop. The v02 child frame maps positive rig X to twist.
	const float Half = MaxDegrees * 0.5f;
	FTransform Child = Joint.GetRefFrame(EConstraintFrame::Frame1);
	const float Offset = Joint.GetAngularTwistLimit() - Half;
	Child.SetRotation(Child.GetRotation() * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Offset)));
	Joint.SetRefFrame(EConstraintFrame::Frame1, Child);
	Joint.SetAngularTwistLimit(ACM_Limited, Half);
	// A narrow cone permits SLERP to track the combined pitch and abduction quaternion.
	Joint.SetAngularSwing1Limit(ACM_Limited, 3.f);
}

void SetJointTarget(FConstraintInstance& Joint, const FQuat& Local)
{
	const FQuat Child = Joint.GetRefFrame(EConstraintFrame::Frame1).GetRotation();
	const FQuat Parent = Joint.GetRefFrame(EConstraintFrame::Frame2).GetRotation();
	Joint.SetAngularOrientationTarget((Parent.Inverse() * Local * Child).GetNormalized());
}

FQuat ReadDelta(USkeletalMeshComponent& Mesh, FName Bone)
{
	const FReferenceSkeleton& Skeleton = Mesh.GetSkeletalMeshAsset()->GetRefSkeleton();
	const int32 Index = Skeleton.FindBoneIndex(Bone);
	const FName Parent = Skeleton.GetBoneName(Skeleton.GetParentIndex(Index));
	const FQuat ParentQ = Mesh.GetBodyInstance(Parent)->GetUnrealWorldTransform().GetRotation();
	const FQuat ChildQ = Mesh.GetBodyInstance(Bone)->GetUnrealWorldTransform().GetRotation();
	return Skeleton.GetRefBonePose()[Index].GetRotation().Inverse() * ParentQ.Inverse() * ChildQ;
}

float RigX(const FQuat& Q)
{
	return -FMath::RadiansToDegrees(FMath::Atan2(Q.GetAxisY().Z, Q.GetAxisZ().Z));
}

// Interpolate in normalized input space so both joints cross neutral together on reversal.
float AdvanceAngle(float Angle, float Step, float Back, float Forward)
{
	if (Step == 0.f) return Angle;
	const float Alpha = FMath::Clamp(Angle / (Angle < 0.f ? Back : Forward) + Step, -1.f, 1.f);
	return Alpha * (Alpha < 0.f ? Back : Forward);
}
}

APFRobotTestPawn::APFRobotTestPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TestStand")));
	Robot = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Robot"));
	Robot->SetupAttachment(RootComponent);
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Mesh(
		TEXT("/Game/PF2/Characters/Robot/GameV02/SK_Robot_GameV02.SK_Robot_GameV02"));
	Robot->SetSkeletalMesh(Mesh.Object);
	Robot->SetCollisionProfileName(TEXT("Ragdoll"));
	Robot->SetEnableGravity(false);
	Robot->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetFieldOfView(56.f);
}

void APFRobotTestPawn::BeginPlay()
{
	Super::BeginPlay();
	UpdateCamera();
	bReady = InitializePhysics();
	if (!bReady)
	{
		Robot->SetAllBodiesSimulatePhysics(false);
		UE_LOG(LogTemp, Error, TEXT("Robot test requires GameV02 with valid arm and leg constraints."));
		return;
	}
	DriveLeg(false);
	DriveLeg(true);
	UE_LOG(LogTemp, Display, TEXT("Robot test ready at %s"), *GetActorLocation().ToString());
}

bool APFRobotTestPawn::InitializePhysics()
{
	if (!Robot->GetSkeletalMeshAsset() || !Robot->GetPhysicsAsset())
	{
		return false;
	}
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	for (FName Start : {Legs[0].Hip, Legs[1].Hip, UpperLeft, UpperRight})
	{
		if (!Robot->GetBodyInstance(Start)) return false;
		Robot->SetAllBodiesBelowSimulatePhysics(Start, true);
		Robot->SetAllBodiesBelowPhysicsBlendWeight(Start, 1.f);
	}
	// Initialize every rigid body before Chaos takes its first step, including the kinematic parents.
	TArray<FTransform> World;
	World.Reserve(Skeleton.GetNum());
	for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
	{
		const int32 Parent = Skeleton.GetParentIndex(Index);
		const FTransform Base = Parent == INDEX_NONE ? Robot->GetComponentTransform() : World[Parent];
		const FName Bone = Skeleton.GetBoneName(Index);
		FTransform Local = Skeleton.GetRefBonePose()[Index];
		// Hanging fingers contact the shins from about 25 degrees of abduction.
		if (Bone == UpperLeft || Bone == UpperRight)
		{
			const double Angle = Bone == UpperLeft ? 35. : -35.;
			Local.ConcatenateRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Angle)));
		}
		else if (Bone == LowerLeft || Bone == LowerRight)
		{
			Local.ConcatenateRotation(FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-80.)));
		}
		World.Add(Local * Base);
		FBodyInstance* Body = Robot->GetBodyInstance(Bone);
		if (!Body) return false;
		Body->SetBodyTransform(World.Last(), ETeleportType::TeleportPhysics);
		if (!Body->IsInstanceSimulatingPhysics()) continue;
		FConstraintInstance* Joint = Robot->FindConstraintInstance(Bone);
		if (!Joint || !Joint->IsValidConstraintInstance()) return false;
		Body->SetEnableGravity(false);
		const bool bHip = Bone == Legs[0].Hip || Bone == Legs[1].Hip;
		if (bHip)
		{
			ConfigureHipRange(*Joint, MaxSplayDegrees);
		}
		// Isolate the drives on the test stand. Ground support will need two-way reactions.
		Joint->SetParentDominates(true);
		Joint->SetAngularDriveMode(bHip ? EAngularDriveMode::SLERP : EAngularDriveMode::TwistAndSwing);
		Joint->SetAngularDriveAccelerationMode(true);
		Joint->SetAngularDriveParams(1800.f, 100.f, 0.f);
		if (bHip)
		{
			Joint->SetOrientationDriveSLERP(true);
			Joint->SetAngularVelocityDriveSLERP(true);
		}
		else
		{
			Joint->SetOrientationDriveTwistAndSwing(true, false);
			Joint->SetAngularVelocityDriveTwistAndSwing(true, false);
		}
		SetJointTarget(*Joint, Local.GetRotation());
	}
	return true;
}

void APFRobotTestPawn::DriveLeg(bool bRightLeg)
{
	const FLegBones& Leg = Legs[bRightLeg ? 1 : 0];
	const FPFLegAngles& Goal = GetTarget(bRightLeg);
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	auto Drive = [&](FName Bone, float X, float Y = 0.f)
	{
		FConstraintInstance* Joint = Robot->FindConstraintInstance(Bone);
		if (!Joint || !Joint->IsValidConstraintInstance())
		{
			bReady = false;
			return;
		}
		// Game v02 rig coordinates -> UE local -> centered Physics Asset frames.
		const FQuat Delta = FQuat(FVector::RightVector, FMath::DegreesToRadians(Y))
			* FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-X));
		const FQuat Ref = Skeleton.GetRefBonePose()[Skeleton.FindBoneIndex(Bone)].GetRotation();
		SetJointTarget(*Joint, Ref * Delta);
	};
	Drive(Leg.Hip, Goal.Splay, Goal.HipY);
	Drive(Leg.Thigh, Goal.Thigh);
	Drive(Leg.Knee, Goal.Knee);
	Drive(Leg.Roll, 0.f);
	Drive(Leg.Foot, 0.f);
	Robot->WakeAllRigidBodies();
}

void APFRobotTestPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!bReady || !PC || !PC->IsLocalController() || PC->IsMoveInputIgnored())
	{
		return;
	}

	if (PC->WasInputKeyJustPressed(EKeys::Tab))
	{
		bRight = !bRight;
		UpdateCamera();
	}
	if (PC->WasInputKeyJustPressed(EKeys::V))
	{
		bSideCamera = !bSideCamera;
		UpdateCamera();
	}
	if (PC->WasInputKeyJustPressed(EKeys::One)) Mode = EDriveMode::Hip;
	if (PC->WasInputKeyJustPressed(EKeys::Two)) Mode = EDriveMode::Thigh;
	if (PC->WasInputKeyJustPressed(EKeys::Three)) Mode = EDriveMode::Combined;
	if (PC->WasInputKeyJustPressed(EKeys::R))
	{
		Targets[0] = Targets[1] = FPFLegAngles{};
		DriveLeg(false);
		DriveLeg(true);
		return;
	}

	// Press and release can both arrive before the same physics tick.
	auto Active = [PC](const FKey& Key)
	{
		return PC->IsInputKeyDown(Key) || PC->WasInputKeyJustPressed(Key);
	};
	// Positive rig pitch sends the suspended foot backwards.
	const float Backward = int32(Active(EKeys::S)) - int32(Active(EKeys::W));
	const float Out = int32(Active(EKeys::A)) - int32(Active(EKeys::D));
	const float Sign = bRight ? -1.f : 1.f;
	const float Step = DeltaSeconds / FMath::Max(SecondsToEnd, 0.01f);
	FPFLegAngles& Goal = Targets[bRight ? 1 : 0];
	const FPFLegAngles Old = Goal;
	if (Mode != EDriveMode::Thigh)
	{
		Goal.HipY = Sign * AdvanceAngle(Sign * Goal.HipY, Step * Backward, 45.f, 24.f);
	}
	if (Mode != EDriveMode::Hip)
	{
		Goal.Thigh = AdvanceAngle(Goal.Thigh, Step * Backward, 15.f, 18.f);
	}
	Goal.Splay = FMath::Clamp(Goal.Splay + Sign * Out * DeltaSeconds * SplayDegreesPerSecond, 0.f, MaxSplayDegrees);
	const bool bBend = Active(EKeys::LeftControl);
	const bool bExtend = Active(EKeys::SpaceBar);
	if (bBend != bExtend)
	{
		const float Speed = bBend ? KneeDegreesPerSecond : -ExtendDegreesPerSecond;
		Goal.Knee = FMath::Clamp(Goal.Knee + DeltaSeconds * Speed, 0.f, 70.f);
	}
	if (Goal.Knee != Old.Knee || Goal.HipY != Old.HipY || Goal.Thigh != Old.Thigh || Goal.Splay != Old.Splay)
	{
		DriveLeg(bRight);
	}
}

void APFRobotTestPawn::UpdateCamera()
{
	const float Side = bRight ? 1.f : -1.f;
	const FVector Eye = bSideCamera ? FVector(0, Side * 830, 180) : FVector(-630, Side * 580, 365);
	Camera->SetRelativeLocationAndRotation(Eye, (FVector(0, 0, 160) - Eye).Rotation());
}

const TCHAR* APFRobotTestPawn::GetDriveModeName() const
{
	switch (Mode)
	{
	case EDriveMode::Hip: return TEXT("Hip");
	case EDriveMode::Thigh: return TEXT("Thigh");
	default: return TEXT("Hip + Thigh");
	}
}

FPFLegAngles APFRobotTestPawn::ReadAngles(bool bRightLeg) const
{
	const FLegBones& Leg = Legs[bRightLeg ? 1 : 0];
	const FQuat HipQ = ReadDelta(*Robot, Leg.Hip);
	FPFLegAngles Result;
	Result.HipY = FMath::RadiansToDegrees(FMath::Asin(-HipQ.GetAxisX().Z));
	Result.Splay = RigX(HipQ);
	Result.Thigh = RigX(ReadDelta(*Robot, Leg.Thigh));
	Result.Knee = RigX(ReadDelta(*Robot, Leg.Knee));
	return Result;
}

FVector APFRobotTestPawn::ReadFootPosition(bool bRightLeg) const
{
	const FName Foot = Legs[bRightLeg ? 1 : 0].Foot;
	return GetActorTransform().InverseTransformPosition(Robot->GetBodyInstance(Foot)->GetUnrealWorldTransform().GetLocation());
}
