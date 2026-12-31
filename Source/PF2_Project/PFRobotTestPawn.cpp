#include "PFRobotTestPawn.h"
#include "PFRobotGrounding.h"
#include "PFRobotCoopPilot.h"
#include "PFRobotHandTarget.h"

#include "Camera/CameraComponent.h"
#include "Curves/CurveFloat.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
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

// Game v02, thumb to ring. The manual finger pose is zero, so positive
// grip drives each phalanx to grip * its upper limit (robot_rig_v02.json).
constexpr float FingerMax[] = {30, 26, 20, 51, 50, 26, 49, 49, 25, 47, 47, 26};
struct FArmBones
{
	FName Shoulder, Upper, Lower, Palm;
	FName Fingers[12];
	explicit FArmBones(const TCHAR* Suffix)
	{
		auto Bone = [Suffix](const TCHAR* Base) { return FName(*(FString(Base) + Suffix)); };
		Shoulder = Bone(TEXT("clavicle"));
		Upper = Bone(TEXT("upperarm"));
		Lower = Bone(TEXT("lowerarm"));
		Palm = Bone(TEXT("hand"));
		int32 Index = 0;
		for (const TCHAR* Digit : {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring")})
		{
			for (int32 Segment = 1; Segment <= 3; ++Segment)
			{
				Fingers[Index++] = FName(*FString::Printf(TEXT("%s_0%d%s"), Digit, Segment, Suffix));
			}
		}
	}
};
const FArmBones ArmBones[] = { FArmBones(TEXT("_l")), FArmBones(TEXT("_r")) };

constexpr float ArmOutwardLimit = 70.f;

void ConfigureUpperArmRange(FConstraintInstance& Joint, const FQuat& Ref, bool bRightArm, float Inward)
{
	// The v02 upper arm maps local -Z to twist. Center the symmetric twist
	// limit on the mirrored midpoint of [-Inward, ArmOutwardLimit].
	const float Mid = (ArmOutwardLimit - Inward) * .5f;
	const FQuat Center = Ref * FQuat(FVector::UpVector, FMath::DegreesToRadians(bRightArm ? -Mid : Mid));
	const FQuat Child = Joint.GetRefFrame(EConstraintFrame::Frame1).GetRotation();
	FTransform Parent = Joint.GetRefFrame(EConstraintFrame::Frame2);
	Parent.SetRotation((Center * Child).GetNormalized());
	Joint.SetRefFrame(EConstraintFrame::Frame2, Parent);
	Joint.SetAngularTwistLimit(ACM_Limited, (ArmOutwardLimit + Inward) * .5f);
}

constexpr float HipOutward = 45.f;
constexpr float HipInward = 25.f;

void ConfigureHipRange(FConstraintInstance& Joint, const FQuat& Ref)
{
	// Both v02 hips have local +Z along the upright mesh axis. Make this the
	// twist axis. Preserve the joint pivots and center at the reference pose.
	FTransform Child = Joint.GetRefFrame(EConstraintFrame::Frame1);
	FTransform Parent = Joint.GetRefFrame(EConstraintFrame::Frame2);
	Child.SetRotation(FQuat(FVector::RightVector, -UE_HALF_PI));
	Parent.SetRotation((Ref * Child.GetRotation()).GetNormalized());
	Joint.SetRefFrame(EConstraintFrame::Frame1, Child);
	Joint.SetRefFrame(EConstraintFrame::Frame2, Parent);
	// 45 degrees each of pitch and IK roll combine to 60 degrees of swing
	// and up to 19.5 degrees of extra twist. Motor targets limit each axis.
	Joint.SetAngularTwistLimit(ACM_Limited, HipOutward + 20.f);
	Joint.SetAngularSwing1Limit(ACM_Limited, 61.f);
	Joint.SetAngularSwing2Limit(ACM_Limited, 61.f);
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

// Game v02 has offset hip/thigh pivots and oblique knee axes. Solve in the actual
// reference chain, including the offset from the foot bone to the Sole box.
struct FRobotLegIK
{
	FTransform Hip, Thigh, Calf, Ankle, Foot, Sole;
	FQuat Pelvis;
	FVector Normal;
	float Sign;
	float MaxSplay;

	struct FResult
	{
		FPFLegAngles Pose;
		FVector Position;
		float Roll, Pitch;
	};

	static FTransform Joint(FTransform Local, float X, float Y = 0.f, float Yaw = 0.f)
	{
		Local.SetRotation(Local.GetRotation() * FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))
			* FQuat(FVector::RightVector, FMath::DegreesToRadians(Y))
			* FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-X)));
		return Local;
	}

	FResult Evaluate(const FPFLegAngles& Pose) const
	{
		const FTransform H = Joint(Hip, Pose.Splay, Pose.HipY, Pose.Yaw) * FTransform(Pelvis);
		const FTransform T = Joint(Thigh, Pose.Thigh) * H;
		const FTransform K = Joint(Calf, Pose.Knee) * T;
		const FQuat Neutral = K.GetRotation() * Ankle.GetRotation() * Foot.GetRotation() * Sole.GetRotation();
		const FVector N = Neutral.UnrotateVector(Normal);
		const double R = FMath::RadiansToDegrees(FMath::Atan2(N.Y, N.Z));
		const double P = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(N.X, -1., 1.)));
		const float Roll = FMath::Clamp(R, -8., 8.);
		const float Pitch = FMath::Clamp(P, -25., 30.);
		const FTransform Lower = Joint(Ankle, Roll) * K;
		const FVector Point = (Sole * (Joint(Foot, Pitch) * Lower)).GetLocation();
		return {Pose, Point, Roll, Pitch};
	}

	FResult Solve(const FPFLegAngles& Base) const
	{
		if (Base.Knee <= 0.f) return Evaluate(Base);

		// The straight leg defines the sole's horizontal goal. Keep this pilot's
		// knee angle fixed throughout IK, even when the ankle reaches its limit.
		FPFLegAngles Straight = Base;
		Straight.Knee = 0.f;
		const FVector Goal = Evaluate(Straight).Position;

		// Pitch is shared between both forward joints. Redistribute at a stop.
		auto At = [&](double Forward, double Spread)
		{
			FPFLegAngles Pose = Base;
			const double HipBase = Sign * Base.HipY;
			const double ThighDelta = FMath::Clamp(.25 * Forward, Base.Thigh - 18., Base.Thigh + 15.);
			const double HipDelta = FMath::Clamp(Forward - ThighDelta, HipBase - 24., HipBase + 45.);
			Pose.HipY = Sign * (HipBase - HipDelta);
			Pose.Thigh = FMath::Clamp(Base.Thigh - (Forward - HipDelta), -15., 18.);
			Pose.Splay = FMath::Clamp(Base.Splay + Spread, 0., double(MaxSplay));
			return Evaluate(Pose);
		};

		const double MinPitch = Sign * Base.HipY + Base.Thigh - 42.;
		const double MaxPitch = Sign * Base.HipY + Base.Thigh + 60.;
		double Pitch = FMath::Min(.55 * Base.Knee, MaxPitch);
		double Spread = 0.;
		FResult Best = At(Pitch, Spread);
		// Damped least squares in the horizontal plane. Only height is free.
		for (int32 Pass = 0; Pass < 6; ++Pass)
		{
			const FVector2D Error(Goal - Best.Position);
			if (Error.SizeSquared() < .01 * .01) break;
			const double DP = Pitch + .1 > MaxPitch ? -.1 : .1;
			const double DS = Base.Splay + Spread + .1 > MaxSplay ? -.1 : .1;
			const FVector2D X((At(Pitch + DP, Spread).Position - Best.Position) / DP);
			const FVector2D Y((At(Pitch, Spread + DS).Position - Best.Position) / DS);
			const double A = X.SizeSquared() + .01, B = X | Y, C = Y.SizeSquared() + .01;
			const double Det = A * C - B * B;
			const double U = ((Error | X) * C - (Error | Y) * B) / Det;
			const double V = ((Error | Y) * A - (Error | X) * B) / Det;
			Pitch = FMath::Clamp(Pitch + FMath::Clamp(U, -12., 12.), MinPitch, MaxPitch);
			Spread = FMath::Clamp(Spread + FMath::Clamp(V, -8., 8.), -double(Base.Splay), double(MaxSplay - Base.Splay));
			const FResult Next = At(Pitch, Spread);
			if (FVector::DistSquared2D(Next.Position, Goal) >= Error.SizeSquared()) break;
			Best = Next;
		}
		return Best;
	}
};

// Keep hip and thigh synchronized across neutral despite their asymmetric limits.
float AdvanceAngle(FPFRobotStroke& Stroke, float Angle, float Direction, float Back, float Forward,
	const UCurveFloat* Curve, float Dt)
{
	if (Direction == 0.f)
	{
		Stroke.Stop();
		return Angle;
	}
	const float Current = Angle / (Angle < 0.f ? Back : Forward);
	const float Alpha = Stroke.Advance(Current, Direction, 1.f, Curve, Dt);
	return Alpha * (Alpha < 0.f ? Back : Forward);
}
}

float FPFRobotStroke::Advance(float Current, float Target, float Range, const UCurveFloat* Curve, float Dt)
{
	if (Current == Target)
	{
		Stop();
		return Target;
	}
	// Curve time is seconds for a full stroke. Shorten interrupted moves by the
	// remaining distance. Mouse aim uses a fixed short response window (Range = 0).
	if (TimeScale == 0.f || Goal != Target)
	{
		Start = Current;
		Goal = Target;
		Elapsed = 0.f;
		TimeScale = Range > 0.f ? FMath::Max(.1f, FMath::Abs(Goal - Start) / Range) : 1.f;
	}
	Elapsed += Dt / TimeScale;
	const bool bHasCurve = Curve && Curve->FloatCurve.GetNumKeys() >= 2;
	const float End = bHasCurve ? Curve->FloatCurve.GetLastKey().Time : .3f;
	if (Elapsed >= End)
	{
		Stop();
		return Target;
	}
	const float Alpha = bHasCurve ? Curve->GetFloatValue(Elapsed) : FMath::SmoothStep(0.f, End, Elapsed);
	return FMath::Lerp(Start, Goal, FMath::Clamp(Alpha, 0.f, 1.f));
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

	auto LoadMotion = [](const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/PF2/Characters/Robot/GameV02/ControlCurves/CF_Robot_%s.CF_Robot_%s"), Name, Name);
		ConstructorHelpers::FObjectFinder<UCurveFloat> Asset(*Path);
		return Asset.Object;
	};
	StrideCurve = LoadMotion(TEXT("Stride"));
	SplayCurve = LoadMotion(TEXT("Splay"));
	KneeBendCurve = LoadMotion(TEXT("KneeBend"));
	KneeExtendCurve = LoadMotion(TEXT("KneeExtend"));
	ShoulderCurve = LoadMotion(TEXT("Shoulder"));
	ElbowBendCurve = LoadMotion(TEXT("ElbowBend"));
	ElbowExtendCurve = LoadMotion(TEXT("ElbowExtend"));
	GripCurve = LoadMotion(TEXT("Grip"));
	ReleaseCurve = LoadMotion(TEXT("Release"));

	Robot->SetCollisionProfileName(TEXT("Ragdoll"));
	Robot->SetEnableGravity(false);
	Robot->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Grounding = CreateDefaultSubobject<UPFRobotGrounding>(TEXT("Grounding"));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetFieldOfView(56.f);
}

void APFRobotTestPawn::BeginPlay()
{
	Super::BeginPlay();
	UpdateCamera();
	bReady = InitializePhysics() && Grounding->Initialize(Robot);
	if (!bReady)
	{
		Robot->SetAllBodiesSimulatePhysics(false);
		UE_LOG(LogTemp, Error, TEXT("Robot test requires GameV02 with valid limb constraints and Sole boxes."));
		return;
	}
	DriveLeg(false);
	DriveLeg(true);
	for (FPFArmState& Arm : Arms) Arm.Elbow = ExtendedElbow;
	UpdateArms(0.f);
	UE_LOG(LogTemp, Display, TEXT("Robot test ready at %s"), *GetActorLocation().ToString());
}

bool APFRobotTestPawn::InitializePhysics(bool bRestore)
{
	if (!Robot->GetSkeletalMeshAsset() || !Robot->GetPhysicsAsset())
	{
		return false;
	}
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	UPhysicsAsset* RigAsset = Robot->GetPhysicsAsset();
	if (!bRestore)
	{
		// A fully spread leg sweeps through the same-side arm's workspace.
		// Keep the authored asset and world collisions intact for all other users.
		RigAsset = DuplicateObject<UPhysicsAsset>(RigAsset, this);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 Upper = Skeleton.FindBoneIndex(ArmBones[Side].Upper);
			const int32 Hip = Skeleton.FindBoneIndex(Legs[Side].Hip);
			if (Upper == INDEX_NONE || Hip == INDEX_NONE) return false;
			TArray<int32> ArmBodies, LegBodies;
			for (int32 Index = 0; Index < RigAsset->SkeletalBodySetups.Num(); ++Index)
			{
				const int32 Bone = Skeleton.FindBoneIndex(RigAsset->SkeletalBodySetups[Index]->BoneName);
				if (Bone == INDEX_NONE) return false;
				if (Bone == Upper || Skeleton.BoneIsChildOf(Bone, Upper)) ArmBodies.Add(Index);
				if (Bone == Hip || Skeleton.BoneIsChildOf(Bone, Hip)) LegBodies.Add(Index);
			}
			for (int32 Arm : ArmBodies)
			{
				for (int32 Leg : LegBodies) RigAsset->DisableCollision(Arm, Leg);
			}
		}
	}
	Robot->SetPhysicsAsset(RigAsset, true);
	for (FName Start : {Legs[0].Hip, Legs[1].Hip, ArmBones[0].Shoulder, ArmBones[1].Shoulder})
	{
		if (!Robot->GetBodyInstance(Start)) return false;
		Robot->SetAllBodiesBelowSimulatePhysics(Start, true);
		Robot->SetAllBodiesBelowPhysicsBlendWeight(Start, 1.f);
	}
	// Initialize every rigid body before Chaos takes its first step, including the kinematic parents.
	MaxArmInward = FMath::Clamp(MaxArmInward, 0.f, 60.f);
	TArray<FTransform> World;
	World.Reserve(Skeleton.GetNum());
	for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
	{
		const int32 Parent = Skeleton.GetParentIndex(Index);
		const FTransform Base = Parent == INDEX_NONE ? Robot->GetComponentTransform() : World[Parent];
		const FName Bone = Skeleton.GetBoneName(Index);
		FTransform Local = Skeleton.GetRefBonePose()[Index];
		if (Bone == ArmBones[0].Lower || Bone == ArmBones[1].Lower)
		{
			Local.SetRotation(Local.GetRotation() * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-ExtendedElbow)));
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
			ConfigureHipRange(*Joint, Local.GetRotation());
		}
		else if (Bone == ArmBones[0].Upper || Bone == ArmBones[1].Upper)
		{
			ConfigureUpperArmRange(*Joint, Local.GetRotation(), Bone == ArmBones[1].Upper, MaxArmInward);
		}
		// Contact reactions are solved on the whole rig in the post-physics tick.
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

void APFRobotTestPawn::ReadLocalAim(const APlayerController* PC, bool bRightArm, uint8 Keys)
{
	if (!PC || PC->IsMoveInputIgnored() || PC->IsLookInputIgnored()) return;
	float X = 0.f, Y = 0.f;
	PC->GetInputMouseDelta(X, Y);
	AimArm(bRightArm, X, Y);
	if (!bCoop && !bArmView && (X != 0.f || Y != 0.f || (Keys & (FPFRobotInput::Grip | FPFRobotInput::Fold))))
	{
		bArmView = true;
		UpdateCamera();
	}
}

void APFRobotTestPawn::AimArm(bool bRightArm, float MouseX, float MouseY)
{
	if (Grounding->HasFallen() || (MouseX == 0.f && MouseY == 0.f)) return;
	// Accumulate relative mouse movement against the destination, not the lagging motor.
	FPFRobotSideMotion& Move = Motion[bRightArm ? 1 : 0];
	Move.AimRaise = FMath::Clamp(Move.AimRaise + MouseY * MouseDegreesPerUnit,
		-FMath::Clamp(MaxArmBack, 0.f, 55.f), FMath::Clamp(MaxArmRaise, 0.f, 105.f));
	Move.AimSpread = FMath::Clamp(Move.AimSpread + (bRightArm ? MouseX : -MouseX) * MouseDegreesPerUnit,
		-MaxArmInward, FMath::Clamp(MaxArmSpread, 0.f, ArmOutwardLimit));
}

void APFRobotTestPawn::UpdateArms(float DeltaSeconds)
{
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FPFArmState& Arm = Arms[Side];
		FPFRobotSideMotion& Move = Motion[Side];
		const float Raise = Move.Raise.Advance(Arm.Raise, Move.AimRaise, 0.f, ShoulderCurve, DeltaSeconds);
		const float Spread = Move.Spread.Advance(Arm.Spread, Move.AimSpread, 0.f, ShoulderCurve, DeltaSeconds);
		const float A = FMath::Abs(Spread);
		const float Limit = FMath::Min3(84.f, 103.f - .63f * A, 128.f - A);
		const float Elbow = Move.Elbow.Advance(Arm.Elbow, Arm.bFolding ? FoldedElbow : ExtendedElbow,
			FoldedElbow - ExtendedElbow, Arm.bFolding ? ElbowBendCurve : ElbowExtendCurve, DeltaSeconds);
		const float Grip = Move.Grip.Advance(Arm.Grip, Arm.bClosing ? 1.f : 0.f, 1.f,
			Arm.bClosing ? GripCurve : ReleaseCurve, DeltaSeconds);
		// Restart at the actual limited pose when the shoulder frees up the elbow again.
		if (Elbow > Limit) Move.Elbow.Stop();
		const float SafeElbow = FMath::Clamp(Elbow, 0.f, Limit);
		if (DeltaSeconds == 0.f || Raise != Arm.Raise || Spread != Arm.Spread || SafeElbow != Arm.Elbow || Grip != Arm.Grip)
		{
			Arm.Raise = Raise;
			Arm.Spread = Spread;
			Arm.Elbow = SafeElbow;
			Arm.Grip = Grip;
			DriveArm(Side == 1);
		}
		UpdateContact(Side == 1);
	}
}

void APFRobotTestPawn::DriveArm(bool bRightArm)
{
	const FArmBones& Bones = ArmBones[bRightArm ? 1 : 0];
	const FPFArmState& Arm = GetArm(bRightArm);
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	auto Drive = [&](FName Bone, const FVector& Axis, float Degrees)
	{
		FConstraintInstance* Joint = Robot->FindConstraintInstance(Bone);
		const int32 Index = Skeleton.FindBoneIndex(Bone);
		if (!Joint || !Joint->IsValidConstraintInstance() || Index == INDEX_NONE)
		{
			bReady = false;
			return;
		}
		const FQuat Ref = Skeleton.GetRefBonePose()[Index].GetRotation();
		SetJointTarget(*Joint, Ref * FQuat(Axis, FMath::DegreesToRadians(Degrees)));
	};
	// Right side uses positive rig Y and Z. UE local quaternion signs are (-,+,-).
	const float Sign = bRightArm ? 1.f : -1.f;
	Drive(Bones.Shoulder, FVector::RightVector, Sign * Arm.Raise);
	Drive(Bones.Upper, FVector::UpVector, -Sign * Arm.Spread);
	Drive(Bones.Lower, FVector::ForwardVector, -Arm.Elbow);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(FingerMax); ++Index)
	{
		Drive(Bones.Fingers[Index], FVector::ForwardVector, -Arm.Grip * FingerMax[Index]);
	}
	Robot->WakeAllRigidBodies();
}

void APFRobotTestPawn::ReleaseContact(bool bRightArm)
{
	FPFArmState& Arm = Arms[bRightArm ? 1 : 0];
	if (AActor* Actor = Arm.Contact.Get())
	{
		Arm.Contact.Reset();
		IPFRobotHandTarget::Execute_RobotHandContact(Actor, this, bRightArm, false);
	}
}

void APFRobotTestPawn::UpdateContact(bool bRightArm)
{
	FPFArmState& Arm = Arms[bRightArm ? 1 : 0];
	if (!Arm.bClosing)
	{
		ReleaseContact(bRightArm);
		return;
	}

	// Query only the actual palm and finger boxes, with a small contact tolerance.
	const UPhysicsAsset* Asset = Robot->GetPhysicsAsset();
	const FArmBones& Bones = ArmBones[bRightArm ? 1 : 0];
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(RobotHand), false, this);
	TArray<FOverlapResult> Hits;
	AActor* Candidate = nullptr;
	auto Probe = [&](FName Bone)
	{
		const int32 Index = Asset->FindBodyIndex(Bone);
		FBodyInstance* Body = Robot->GetBodyInstance(Bone);
		if (!Body || Index == INDEX_NONE) return;
		for (const FKBoxElem& Box : Asset->SkeletalBodySetups[Index]->AggGeom.BoxElems)
		{
			const FTransform Shape = Box.GetTransform() * Body->GetUnrealWorldTransform();
			const FVector Extent = FVector(Box.X, Box.Y, Box.Z) * .5 + FVector(1.);
			Hits.Reset();
			GetWorld()->OverlapMultiByObjectType(Hits, Shape.GetLocation(), Shape.GetRotation(),
				FCollisionObjectQueryParams::AllObjects, FCollisionShape::MakeBox(Extent), Params);
			for (const FOverlapResult& Hit : Hits)
			{
				AActor* Other = Hit.GetActor();
				if (IsValid(Other) && Other->Implements<UPFRobotHandTarget>() && (!Candidate || Other == Arm.Contact.Get()))
				{
					Candidate = Other;
				}
			}
		}
	};
	Probe(Bones.Palm);
	for (FName Finger : Bones.Fingers)
	{
		if (Candidate && Candidate == Arm.Contact.Get()) break;
		Probe(Finger);
	}
	if (Candidate != Arm.Contact.Get())
	{
		ReleaseContact(bRightArm);
		if (IsValid(Candidate))
		{
			Arm.Contact = Candidate;
			IPFRobotHandTarget::Execute_RobotHandContact(Candidate, this, bRightArm, true);
		}
	}
}

void APFRobotTestPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseContact(false);
	ReleaseContact(true);
	Super::EndPlay(EndPlayReason);
}

void APFRobotTestPawn::DriveLeg(bool bRightLeg)
{
	const int32 Side = bRightLeg ? 1 : 0;
	const FLegBones& Leg = Legs[Side];
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	auto Ref = [&](FName Bone) { return Skeleton.GetRefBonePose()[Skeleton.FindBoneIndex(Bone)]; };
	auto Drive = [&](FName Bone, float X, float Y = 0.f, float Yaw = 0.f)
	{
		FConstraintInstance* Joint = Robot->FindConstraintInstance(Bone);
		if (!Joint || !Joint->IsValidConstraintInstance())
		{
			bReady = false;
			return;
		}
		SetJointTarget(*Joint, FRobotLegIK::Joint(Ref(Bone), X, Y, Yaw).GetRotation());
	};

	FPFLegAngles& Goal = Targets[Side];
	Goal = ManualPose[Side];
	float Roll = 0.f, Pitch = 0.f;
	if (Grounding->IsEnabled())
	{
		LastNormals[Side] = Grounding->SurfaceNormal(Side);
		LastMeshRotation[Side] = Robot->GetComponentQuat();
		const FRobotLegIK Chain{
			Ref(Leg.Hip), Ref(Leg.Thigh), Ref(Leg.Knee), Ref(Leg.Roll), Ref(Leg.Foot),
			Grounding->SoleLocal(Side), Robot->GetBodyInstance(TEXT("pelvis"))->GetUnrealWorldTransform().GetRotation(),
			LastNormals[Side], bRightLeg ? -1.f : 1.f, MaxSplayDegrees
		};
		const auto Solved = Chain.Solve(Goal);
		Goal = Solved.Pose;
		Roll = Solved.Roll;
		Pitch = Solved.Pitch;
	}
	Drive(Leg.Hip, Goal.Splay, Goal.HipY, Goal.Yaw);
	Drive(Leg.Thigh, Goal.Thigh);
	Drive(Leg.Knee, Goal.Knee);
	Drive(Leg.Roll, Roll);
	Drive(Leg.Foot, Pitch);
	Robot->WakeAllRigidBodies();
}

void APFRobotTestPawn::ResetPose(bool bGround)
{
	ManualPose[0] = ManualPose[1] = FPFLegAngles{};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		ReleaseContact(Side == 1);
		Arms[Side] = FPFArmState{};
		Arms[Side].Elbow = ExtendedElbow;
		Motion[Side] = FPFRobotSideMotion{};
	}
	bParkedKnee = false;
	SuppressedHolds = 0;
	// Mount and motor settings live on the instances. Rebuild them after ragdoll.
	if (Grounding->HasFallen())
	{
		Robot->SetAllBodiesBelowSimulatePhysics(TEXT("pelvis"), false);
		Robot->SetAllBodiesBelowPhysicsBlendWeight(TEXT("pelvis"), 0.f);
		bReady = InitializePhysics(true);
		if (!bReady)
		{
			UE_LOG(LogTemp, Error, TEXT("Could not restore robot constraints after fall"));
			return;
		}
	}
	Grounding->Reset(bGround);
	bArmView = false;
	UpdateArms(0.f);
	UpdateCamera();
	DriveLeg(false);
	DriveLeg(true);
}

uint8 FPFRobotInput::Read(const APlayerController& PC)
{
	if (PC.IsMoveInputIgnored()) return 0;
	// A tap may start and finish before the same physics tick.
	auto Active = [&PC](const FKey& Key) { return PC.IsInputKeyDown(Key) || PC.WasInputKeyJustPressed(Key); };
	return (Active(EKeys::W) ? Forward : 0) | (Active(EKeys::S) ? Back : 0)
		| (Active(EKeys::A) ? Left : 0) | (Active(EKeys::D) ? Right : 0)
		| (Active(EKeys::SpaceBar) ? Bend : 0)
		| (!PC.IsLookInputIgnored() && Active(EKeys::RightMouseButton) ? Fold : 0)
		| (!PC.IsLookInputIgnored() && Active(EKeys::LeftMouseButton) ? Grip : 0);
}

void APFRobotTestPawn::AssignPilot(bool bRightLeg, APFRobotCoopPilot* Pilot)
{
	bCoop = true;
	Pilots[bRightLeg ? 1 : 0] = Pilot;
}

bool APFRobotTestPawn::HasPilot(bool bRightLeg) const
{
	const APFRobotCoopPilot* Pilot = Pilots[bRightLeg ? 1 : 0].Get();
	return Pilot && Pilot->GetController();
}

void APFRobotTestPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady || !HasAuthority()) return;
	const APlayerController* PC = bCoop
		? (HasPilot(false) ? Cast<APlayerController>(Pilots[0]->GetController()) : nullptr)
		: Cast<APlayerController>(GetController());
	if (!bCoop && (!PC || !PC->IsLocalController())) return;

	if (PC && !PC->IsMoveInputIgnored())
	{
		const bool bToggleGround = !bCoop && PC->WasInputKeyJustPressed(EKeys::G);
		const bool bToggleFalls = Grounding->IsEnabled() && PC->WasInputKeyJustPressed(EKeys::F);
		if (bToggleFalls) Grounding->ToggleFalls();
		if (bToggleGround || PC->WasInputKeyJustPressed(EKeys::R) || (bToggleFalls && Grounding->HasFallen()))
		{
			ResetPose(bToggleGround ? !Grounding->IsEnabled() : Grounding->IsEnabled());
			return;
		}
		if (!bCoop && PC->WasInputKeyJustPressed(EKeys::V))
		{
			bSideCamera = !bSideCamera;
			UpdateCamera();
		}
	}
	if (Grounding->HasFallen())
	{
		ReleaseContact(false);
		ReleaseContact(true);
		if (!bCoop) UpdateCamera();
		return;
	}

	// Speed up motor targets only. Grounding, gravity and network time stay in real seconds.
	const float MotionDt = DeltaSeconds * FMath::Clamp(MotionRate, .1f, 3.f);
	if (bCoop)
	{
		const uint8 HostKeys = PC ? FPFRobotInput::Read(*PC) : 0;
		UpdateLegs(HostKeys, HasPilot(true) ? Pilots[1]->GetRemoteKeys() : 0, DeltaSeconds);
		ReadLocalAim(PC, false, HostKeys);
		UpdateArms(MotionDt);
		return;
	}

	uint8 Keys = FPFRobotInput::Read(*PC);
	if (PC->IsMoveInputIgnored())
	{
		SuppressedHolds = 0;
		bParkedKnee = false;
		UpdateLegs(0, 0, DeltaSeconds);
		UpdateArms(MotionDt);
		return;
	}
	SuppressedHolds &= Keys;
	if (PC->WasInputKeyJustPressed(EKeys::Tab))
	{
		// Park only a deliberately held knee. Do not transfer held buttons to the other side.
		bParkedKnee = (Keys & ~SuppressedHolds & FPFRobotInput::Bend) != 0;
		SuppressedHolds = Keys & FPFRobotInput::HoldMask;
		bRight = !bRight;
		bArmView = false;
		UpdateCamera();
	}
	if (PC->WasInputKeyJustPressed(EKeys::One)) Mode = EDriveMode::Hip;
	if (PC->WasInputKeyJustPressed(EKeys::Two)) Mode = EDriveMode::Thigh;
	if (PC->WasInputKeyJustPressed(EKeys::Three)) Mode = EDriveMode::Combined;

	Keys &= ~SuppressedHolds;
	UpdateLegs(bRight ? 0 : Keys, bRight ? Keys : 0, DeltaSeconds);
	ReadLocalAim(PC, bRight, Keys);
	UpdateArms(MotionDt);
}

void APFRobotTestPawn::ApplyInput(bool bRightLeg, uint8 Keys, float DeltaSeconds)
{
	const int32 Index = bRightLeg ? 1 : 0;
	Arms[Index].bFolding = (Keys & FPFRobotInput::Fold) != 0;
	Arms[Index].bClosing = (Keys & FPFRobotInput::Grip) != 0;
	FPFRobotSideMotion& Move = Motion[Index];
	// Positive rig pitch sends the suspended foot backwards.
	const float Backward = int32(!!(Keys & FPFRobotInput::Back)) - int32(!!(Keys & FPFRobotInput::Forward));
	const float Sign = bRightLeg ? -1.f : 1.f;
	FPFLegAngles& Goal = ManualPose[Index];
	Goal.HipY = Sign * AdvanceAngle(Move.Hip, Sign * Goal.HipY, Mode == EDriveMode::Thigh ? 0.f : Backward,
		45.f, 24.f, StrideCurve, DeltaSeconds);
	Goal.Thigh = AdvanceAngle(Move.Thigh, Goal.Thigh, Mode == EDriveMode::Hip ? 0.f : Backward,
		15.f, 18.f, StrideCurve, DeltaSeconds);
	// G is the suspended joint inspection stand, separate from actual flight.
	if (!Grounding->IsEnabled())
	{
		const float Out = Sign * (int32(!!(Keys & FPFRobotInput::Left)) - int32(!!(Keys & FPFRobotInput::Right)));
		if (Out == 0.f) Move.Splay.Stop();
		else Goal.Splay = Move.Splay.Advance(Goal.Splay, Out > 0.f ? MaxSplayDegrees : 0.f,
			MaxSplayDegrees, SplayCurve, DeltaSeconds);
	}
	if (!bCoop && bRightLeg != bRight && bParkedKnee)
	{
		Move.Knee.Stop();
	}
	else
	{
		const bool bBend = (Keys & FPFRobotInput::Bend) != 0;
		Goal.Knee = Move.Knee.Advance(Goal.Knee, bBend ? 70.f : 0.f, 70.f,
			bBend ? KneeBendCurve : KneeExtendCurve, DeltaSeconds);
	}
}

void APFRobotTestPawn::Steer(uint8 LeftKeys, uint8 RightKeys, float DeltaSeconds)
{
	// Integrate the existing lateral Bezier curve in 45-degree strokes.
	// Released, opposed and grounded inputs leave no pending rotation.
	auto TurnStep = [&](int32 Side, uint8 Keys)
	{
		float& Phase = Motion[Side].TurnPhase;
		const int32 Direction = int32(!!(Keys & FPFRobotInput::Right)) - int32(!!(Keys & FPFRobotInput::Left));
		if (!Direction || Grounding->IsFootDown(Side))
		{
			Phase = 0.f;
			return 0.f;
		}
		auto Sample = [&](float T)
		{
			if (!SplayCurve || SplayCurve->FloatCurve.GetNumKeys() < 2) return FMath::SmoothStep(0.f, 1.f, T);
			return FMath::Clamp(SplayCurve->GetFloatValue(T * SplayCurve->FloatCurve.GetLastKey().Time), 0.f, 1.f);
		};
		const float From = FMath::Max(0.f, Phase * Direction);
		const float To = From + DeltaSeconds / FMath::Max(.1f, TurnSecondsPer45);
		const float Cycles = FMath::FloorToFloat(To);
		Phase = Direction * (To - Cycles);
		return Direction * 45.f * (Cycles + Sample(To - Cycles) - Sample(From));
	};
	const float Left = TurnStep(0, LeftKeys);
	const float Right = TurnStep(1, RightKeys);
	if (Left == 0.f && Right == 0.f) return;

	// Store only the residual headings about their midpoint. No world Euler
	// angles, IK feedback or accumulation of last frame's turn enter the mean.
	const float Previous = ManualPose[0].Yaw;
	const float Split = .5f * (Left - Right);
	const float Next = FMath::Clamp(Previous + Split, -HipOutward, HipInward);
	float Turn = .5f * (Left + Right);
	if (Next != Previous + Split)
	{
		// At a stop, keep only the shared turn plus the allowed part of the
		// differential. A stationary foot can never be dragged past a limit.
		const float Common = Left * Right > 0.f ? FMath::Sign(Left) * FMath::Min(FMath::Abs(Left), FMath::Abs(Right)) : 0.f;
		Turn = Common + (Turn - Common) * ((Next - Previous) / Split);
	}
	ManualPose[0].Yaw = Next;
	ManualPose[1].Yaw = -Next;
	if (Turn != 0.f) Grounding->TurnBody(Turn);
}

void APFRobotTestPawn::UpdateLegs(uint8 LeftKeys, uint8 RightKeys, float DeltaSeconds)
{
	const FPFLegAngles Old[2] = {ManualPose[0], ManualPose[1]};
	const float MotionDt = DeltaSeconds * FMath::Clamp(MotionRate, .1f, 3.f);
	ApplyInput(false, LeftKeys, MotionDt);
	ApplyInput(true, RightKeys, MotionDt);
	if (Grounding->IsEnabled()) Steer(LeftKeys, RightKeys, DeltaSeconds);
	bool bBending = false;
	bool bSteering = false;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FPFLegAngles& Goal = ManualPose[Side];
		const bool bKneeChanged = Goal.Knee != Old[Side].Knee;
		bBending |= bKneeChanged;
		const bool bPitching = Goal.HipY != Old[Side].HipY || Goal.Thigh != Old[Side].Thigh;
		const bool bChangingDirection = bPitching || Goal.Yaw != Old[Side].Yaw || Goal.Splay != Old[Side].Splay;
		bSteering |= bChangingDirection;
		const bool bLifting = Goal.Knee > Old[Side].Knee && Goal.Knee > ManualPose[1 - Side].Knee;
		Grounding->PrepareInput(Side == 1, bLifting, bPitching);
		const bool bRelevelAnkle = Grounding->IsEnabled() &&
			(!LastNormals[Side].Equals(Grounding->SurfaceNormal(Side), .001) ||
			 !LastMeshRotation[Side].Equals(Robot->GetComponentQuat(), .0001));
		if (bChangingDirection || bKneeChanged || bRelevelAnkle) DriveLeg(Side == 1);
	}
	if (bBending || bSteering) Grounding->SetBendOnly(bBending && !bSteering);
}

FVector APFRobotTestPawn::GetViewOrigin() const
{
	if (!Grounding->HasFallen()) return GetActorLocation();
	// The reference root stays at the last standing position. Follow the freed pelvis
	// and send that displacement as the guest's mesh origin, preserving bone lengths.
	const FReferenceSkeleton& Skeleton = Robot->GetSkeletalMeshAsset()->GetRefSkeleton();
	const int32 Index = Skeleton.FindBoneIndex(TEXT("pelvis"));
	const auto& Pose = Skeleton.GetRefBonePose();
	const FVector Rest = (Pose[Index] * Pose[Skeleton.GetParentIndex(Index)]).GetLocation();
	const FVector Pelvis = Robot->GetBodyInstance(TEXT("pelvis"))->GetUnrealWorldTransform().GetLocation();
	return Pelvis - Robot->GetComponentTransform().TransformVector(Rest);
}

void APFRobotTestPawn::UpdateCamera()
{
	// Keep the horizon stable when switching legs mid-step.
	const float Side = bRight && (bArmView || !Grounding->IsEnabled()) ? 1.f : -1.f;
	const FVector Eye = bSideCamera ? FVector(0, Side * 830, 180) : FVector(-630, Side * 580, 365);
	const FVector Offset = GetActorTransform().InverseTransformPosition(GetViewOrigin());
	const FVector View = Grounding->HasFallen() ? Eye + FVector(0, 0, 170) : Eye;
	Camera->SetRelativeLocationAndRotation(Offset + View, (FVector(0, 0, 160) - View).Rotation());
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
	Result.Yaw = FMath::RadiansToDegrees(FMath::Atan2(HipQ.GetAxisX().Y, HipQ.GetAxisX().X));
	Result.HipY = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-HipQ.GetAxisX().Z, -1., 1.)));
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
