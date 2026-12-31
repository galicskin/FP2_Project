#include "PFRobotGrounding.h"
#include "PFRobotTestPawn.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

namespace
{
constexpr double ContactBand = 0.7; // cm of compliance while changing support
constexpr double MaxGroundRise = 12.; // reject distant treads over the foot
constexpr double FootProbeDepth = 85.;
}

UPFRobotGrounding::UPFRobotGrounding()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

bool UPFRobotGrounding::Initialize(USkeletalMeshComponent* Mesh)
{
	Robot = Mesh;
	const UPhysicsAsset* Asset = Robot->GetPhysicsAsset();
	Start = GetOwner()->GetActorLocation();
	StartRotation = GetOwner()->GetActorQuat();
	Feet[0].Bone = TEXT("foot_l");
	Feet[1].Bone = TEXT("foot_r");
	for (FFoot& Foot : Feet)
	{
		const int32 BodyIndex = Asset->FindBodyIndex(Foot.Bone);
		if (!Asset->SkeletalBodySetups.IsValidIndex(BodyIndex)) return false;
		const auto& Boxes = Asset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
		const FKBoxElem* Sole = Boxes.FindByPredicate([](const FKBoxElem& Box)
		{
			return Box.GetName() == TEXT("Sole");
		});
		FBodyInstance* Body = Robot->GetBodyInstance(Foot.Bone);
		if (!Sole || !Body) return false;
		Foot.Box = Sole->GetTransform();
		Foot.HalfSize = FVector(Sole->X, Sole->Y, Sole->Z) * .5;
		Foot.StaticResponse = Body->GetResponseToChannel(ECC_WorldStatic);
	}
	Reset(true);
	return true;
}

void UPFRobotGrounding::Reset(bool bUseGround)
{
	Balance = FPFRobotBalance{};
	bGround = bUseGround;
	bBendOnly = false;
	Stability = FPFRobotStability{};
	GetOwner()->SetActorRotation(StartRotation, ETeleportType::TeleportPhysics);
	Robot->SetRelativeRotation(FQuat::Identity, false, nullptr, ETeleportType::TeleportPhysics);
	if (bGround && bFallsEnabled) Balance.Stability = EPFRobotStability::Supported;
	Support = INDEX_NONE;
	VerticalSpeed = 0.;
	for (FFoot& Foot : Feet)
	{
		Foot.bDown = false;
		Foot.Gap = 0.f;
		Foot.Normal = FVector::UpVector;
		Foot.ContactOffset = FVector::ZeroVector;
		// Resolve tread height once for the whole robot, without also kicking the ankle.
		Robot->GetBodyInstance(Foot.Bone)->SetResponseToChannel(ECC_WorldStatic,
			bGround ? ECR_Ignore : Foot.StaticResponse);
	}
	MoveRig(Start - GetOwner()->GetActorLocation());
	SetComponentTickEnabled(bGround);
}

FTransform UPFRobotGrounding::SoleLocal(int32 Index) const
{
	const FFoot& Foot = Feet[Index];
	return FTransform(Foot.Box.GetRotation(), Foot.Box.TransformPosition(FVector(0., 0., -Foot.HalfSize.Z)));
}

void UPFRobotGrounding::SetBendOnly(bool bEnabled)
{
	// Don't pay back a motor tracking error as a stride when directional input resumes.
	if (bBendOnly && !bEnabled && Support != INDEX_NONE) Plant(Support, ContactPosition(Support));
	bBendOnly = bEnabled;
}

void UPFRobotGrounding::TurnBody(float Degrees)
{
	if (!bGround || BothDown() || HasFallen()) return;
	SetBendOnly(false);
	AActor* Rig = GetOwner();
	const FQuat LocalTurn(FVector::UpVector, FMath::DegreesToRadians(Degrees));
	const FQuat Mesh = Robot->GetComponentQuat();
	const FQuat WorldTurn = Mesh * LocalTurn * Mesh.Inverse();
	const FVector Pivot = Support != INDEX_NONE ? SolePosition(Support) :
		Robot->GetBodyInstance(TEXT("pelvis"))->GetUnrealWorldTransform().GetLocation();
	const FVector Origin = Pivot + WorldTurn.RotateVector(Rig->GetActorLocation() - Pivot);

	// Keep the camera level. With mesh rotation Tilt * Facing, postmultiplying
	// Facing by LocalTurn also turns the mesh about its own tilted up axis.
	const FQuat Facing = (Rig->GetActorQuat() * LocalTurn).GetNormalized();
	Rig->SetActorLocationAndRotation(Origin, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	if (bFallsEnabled)
	{
		Robot->SetRelativeRotation((Facing.Inverse() * Mesh * LocalTurn).GetNormalized(),
			false, nullptr, ETeleportType::TeleportPhysics);
		Stability.RotateSamples(LocalTurn);
	}
	// Keep the planted anchor. Post-physics grounding corrects motor lag.
}

FVector UPFRobotGrounding::SolePosition(int32 Index) const
{
	const FFoot& Foot = Feet[Index];
	const FTransform Box = Foot.Box * Robot->GetBodyInstance(Foot.Bone)->GetUnrealWorldTransform();
	return Box.TransformPosition(FVector(0., 0., -Foot.HalfSize.Z));
}

FVector UPFRobotGrounding::ContactPosition(int32 Index) const
{
	const FFoot& Foot = Feet[Index];
	const FTransform Box = Foot.Box * Robot->GetBodyInstance(Foot.Bone)->GetUnrealWorldTransform();
	return Box.TransformPosition(Foot.ContactOffset - FVector::UpVector * Foot.HalfSize.Z);
}

UPFRobotGrounding::FSurface UPFRobotGrounding::Probe(int32 Index, FVector Offset, double Drop) const
{
	const FFoot& Foot = Feet[Index];
	const FTransform Box = Foot.Box * Robot->GetBodyInstance(Foot.Bone)->GetUnrealWorldTransform();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(RobotSole), false, GetOwner());
	const FCollisionObjectQueryParams Terrain(ECC_WorldStatic);
	FSurface Surface;
	double CenterLift = -BIG_NUMBER;
	// Evaluate the underside, not the ankle pivot. The highest required correction
	// wins so the toe or heel can catch an edge even with the center over a gap.
	for (int32 X = -1; X <= 1; ++X)
	{
		for (int32 Y = -1; Y <= 1; ++Y)
		{
			const FVector Point = Offset + Box.TransformPosition(Foot.HalfSize * FVector(X, Y, -1));
			FSurface::FSample& Sample = Surface.Samples[(X + 1) * 3 + Y + 1];
			Sample.Point = Point;
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByObjectType(Hit, Point + FVector::UpVector * MaxGroundRise,
				Point - FVector::UpVector * Drop, Terrain, Params)
				&& !Hit.bStartPenetrating && Hit.ImpactNormal.Z >= 0.65)
			{
				const double Lift = Hit.ImpactPoint.Z - Point.Z;
				Sample.Lift = Lift;
				if (X == 0 && Y == 0) CenterLift = Lift;
				if (Lift > Surface.Lift)
				{
					Surface.Lift = Lift;
					Surface.Normal = Hit.ImpactNormal;
					Surface.ContactOffset = Foot.HalfSize * FVector(X, Y, 0.);
				}
			}
		}
	}
	// Avoid changing pivots for sub-centimeter solver noise on a flat sole.
	if (Surface.Lift - CenterLift <= ContactBand) Surface.ContactOffset = FVector::ZeroVector;
	return Surface;
}

void UPFRobotGrounding::Plant(int32 Index, FVector Position)
{
	Support = Index;
	Anchor = Position;
}

void UPFRobotGrounding::PrepareInput(bool bRight, bool bLifting, bool bPitching)
{
	if (!BothDown()) return;
	const int32 Selected = bRight ? 1 : 0;
	// With two contacts, flexion unloads the knee. Pitch pushes off the selected foot.
	const int32 Next = bLifting ? 1 - Selected : (bPitching ? Selected : Support);
	if (Next != Support && Next != INDEX_NONE) Plant(Next, ContactPosition(Next));
}

void UPFRobotGrounding::MoveRig(FVector Delta)
{
	if (!Delta.IsNearlyZero(0.0001))
	{
		GetOwner()->AddActorWorldOffset(Delta, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void UPFRobotGrounding::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (!bGround || !Robot || HasFallen() || DeltaTime <= 0.f) return;

	if (bFallsEnabled) ApplyLean();
	FVector Delta = FVector::ZeroVector;
	// Space changes height. Small transient toe/heel offsets must not propel the rig.
	if (Support != INDEX_NONE && !bBendOnly)
	{
		Delta = Anchor - ContactPosition(Support);
		Delta.Z = 0.;
	}
	const double Dt = FMath::Min(double(DeltaTime), 0.1);
	const double FallSpeed = FMath::Max(VerticalSpeed + GetWorld()->GetGravityZ() * Dt, -1800.);
	const double IncomingSpeed = Support == INDEX_NONE ? -FallSpeed : 0.;
	const double Drop = FMath::Max(FootProbeDepth, -FallSpeed * Dt + 5.);
	FSurface Ground[2] = {Probe(0, Delta, Drop), Probe(1, Delta, Drop)};
	const int32 Deepest = Ground[1].Lift > Ground[0].Lift ? 1 : 0;
	const double Lift = Ground[Deepest].Lift;
	// A foot can move upward several cm in one physics step. Only follow a
	// previously planted foot down within that reach, never snap down a gap.
	const double Reach = Support == INDEX_NONE ? -FallSpeed * Dt : FMath::Min(14., 1. + 480. * Dt);
	if (Ground[Deepest].Found() && Lift >= -Reach - ContactBand)
	{
		Delta.Z = Lift;
		const int32 Next = Support == INDEX_NONE || Ground[Support].Lift + ContactBand < Lift ? Deepest : Support;
		// When rolling onto a toe or heel, lock the new material point at its
		// current world location, preserving the previous pivot through this step.
		if (Next != Support || Feet[Next].ContactOffset != Ground[Next].ContactOffset)
		{
			Feet[Next].ContactOffset = Ground[Next].ContactOffset;
			Plant(Next, ContactPosition(Next) + Delta);
		}
		VerticalSpeed = 0.;
	}
	else
	{
		Support = INDEX_NONE;
		VerticalSpeed = FallSpeed;
		Delta.Z = VerticalSpeed * Dt;
	}
	MoveRig(Delta);
	for (int32 I = 0; I < 2; ++I)
	{
		FFoot& Foot = Feet[I];
		Foot.ContactOffset = Ground[I].ContactOffset;
		Foot.Gap = Ground[I].Found() ? FMath::Max(0., Delta.Z - Ground[I].Lift) : Drop;
		Foot.bDown = Support != INDEX_NONE && Foot.Gap <= ContactBand;
		Foot.Normal = Foot.Gap < 45.f ? Ground[I].Normal : FVector::UpVector;
	}
	MeasureBalance(Ground, Delta.Z);
	if (bFallsEnabled) UpdateStability(Ground, Delta.Z, Support == INDEX_NONE ? 0. : IncomingSpeed, Dt);
}

void UPFRobotGrounding::ToggleFalls()
{
	bFallsEnabled = !bFallsEnabled;
	Stability = FPFRobotStability{};
	if (HasFallen()) return; // ResetPose rebuilds the released pelvis first.
	ApplyLean();
	Balance.DangerPercent = Balance.PosturePercent = Balance.ShockPercent = 0;
	Balance.LeanDegrees = 0.f;
	Balance.Stability = bFallsEnabled ? EPFRobotStability::Supported : EPFRobotStability::Safe;
}

void UPFRobotGrounding::ApplyLean()
{
	// Rotate the whole physical mesh around the planted material point. The actor
	// and both cameras stay level. Probe the resulting pose before judging contact.
	const FQuat Base = GetOwner()->GetActorQuat();
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Stability.Lean.GetSafeNormal());
	const FQuat Tilt = Stability.Lean.IsNearlyZero() ? FQuat::Identity :
		FQuat(Axis, FMath::DegreesToRadians(Stability.Lean.Size()));
	const FQuat NewRotation = Tilt * Base;
	const FQuat OldRotation = Robot->GetComponentQuat();
	if (OldRotation.Equals(NewRotation, 1.e-7)) return;
	const FVector Pivot = Support == INDEX_NONE ? FVector::ZeroVector : ContactPosition(Support) - Robot->GetComponentLocation();
	Robot->SetRelativeRotation(Base.Inverse() * NewRotation, false, nullptr, ETeleportType::TeleportPhysics);
	MoveRig(Pivot - (NewRotation * OldRotation.Inverse()).RotateVector(Pivot));
}

void UPFRobotGrounding::UpdateStability(const FSurface (&Ground)[2], double VerticalCorrection, double LandingSpeed, double Dt)
{
	const auto* Pawn = CastChecked<APFRobotTestPawn>(GetOwner());
	FPFRobotStance Stance;
	Stance.Support = Support;
	Stance.bBendOnly = bBendOnly;
	Stance.LandingSpeed = LandingSpeed;
	Stance.Overhang = Balance.Measure().Overhang;
	const FTransform Mesh = Robot->GetComponentTransform();
	auto LevelPosition = [&](FName Bone) -> FVector
	{
		const FVector P = Robot->GetBodyInstance(Bone)->GetUnrealWorldTransform().GetLocation();
		return Pawn->GetActorQuat().RotateVector(Mesh.InverseTransformPosition(P));
	};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		// The ankle joint and hand are sampled relative to the un-tilted rig.
		// Do not count our own balance correction as fresh player acceleration.
		Stance.Ankle[Side] = LevelPosition(Side ? TEXT("ankle_roll_r") : TEXT("ankle_roll_l"));
		Stance.Hand[Side] = LevelPosition(Side ? TEXT("hand_r") : TEXT("hand_l"));
		const FPFLegAngles A = Pawn->ReadAngles(Side == 1);
		const double Hip = Side ? -A.HipY : A.HipY;
		const double Pitch = .5 * (Hip / (Hip < 0. ? 45. : 24.) + A.Thigh / (A.Thigh < 0.f ? 15. : 18.));
		Stance.Angles[Side] = FVector(Pitch, A.Splay / 45., A.Knee / 70.);
		if (!Feet[Side].bDown) continue;

		Stance.Contacts |= 1 << Side;
		const auto& Samples = Ground[Side].Samples;
		auto Touches = [&](int32 I) { return FMath::Abs(Samples[I].Lift - VerticalCorrection) <= ContactBand; };
		const bool bCentre = Touches(4);
		const bool bLength = Touches(1) || Touches(7);
		const bool bWidth = Touches(3) || Touches(5);
		if (bCentre && bLength && bWidth) Stance.Planted |= 1 << Side;

		FVector Sum = FVector::ZeroVector;
		int32 Count = 0;
		for (int32 I = 0; I < 9; ++I)
		{
			if (!Touches(I)) continue;
			Sum += Samples[I].Point;
			++Count;
		}
		if (Count == 0) continue;
		const double Quality = (bCentre ? .5 : 0.) + (bLength ? .1 : 0.) + (bWidth ? .1 : 0.) + .3 * Count / 9.;
		Stance.Footing = FMath::Max(Stance.Footing, Quality);
		if (!bCentre) Stance.Edge += Samples[4].Point - Sum / Count;
	}

	Balance.LeanDegrees = Stability.Lean.Size();
	const bool bFall = Stability.Step(Stance, Dt);
	auto Percent = [](double Amount) -> uint8 { return FMath::Clamp(FMath::RoundToInt(Amount * 100.), 0, 100); };
	Balance.PosturePercent = Percent(Stability.Posture);
	Balance.ShockPercent = Percent(Stability.Shock);
	Balance.DangerPercent = Percent(Balance.LeanDegrees / 30.);
	Balance.Stability = Support == INDEX_NONE ? EPFRobotStability::Airborne :
		Balance.LeanDegrees >= 5.f ? EPFRobotStability::Recovering : EPFRobotStability::Supported;
	if (bFall) StartFall();
}

void UPFRobotGrounding::StartFall()
{
	// Keep the unweighted reference root kinematic for the camera and networking.
	// Free the pelvis only on this runtime instance, never on the authored asset.
	const FName Pelvis(TEXT("pelvis"));
	FConstraintInstance* Mount = Robot->FindConstraintInstance(Pelvis);
	if (Mount && Mount->IsValidConstraintInstance()) Mount->TermConstraint();
	for (const FFoot& Foot : Feet)
	{
		Robot->GetBodyInstance(Foot.Bone)->SetResponseToChannel(ECC_WorldStatic, Foot.StaticResponse);
	}
	Robot->SetAllBodiesBelowSimulatePhysics(Pelvis, true);
	Robot->SetAllBodiesBelowPhysicsBlendWeight(Pelvis, 1.f);
	Robot->SetEnableGravityOnAllBodiesBelow(true, Pelvis);

	// Continue the measured tipping motion around the support without an extra kick.
	const FVector Spin = FVector::CrossProduct(FVector::UpVector, Stability.Rate) * (UE_PI / 180.);
	for (const auto& Setup : Robot->GetPhysicsAsset()->SkeletalBodySetups)
	{
		const FName Bone = Setup->BoneName;
		if (Bone == TEXT("root")) continue;
		if (Bone != Pelvis)
		{
			FConstraintInstance* Joint = Robot->FindConstraintInstance(Bone);
			if (Joint && Joint->IsValidConstraintInstance())
			{
				Joint->SetParentDominates(false);
				Joint->SetAngularDriveParams(0.f, 6.f, 0.f);
			}
		}
		if (FBodyInstance* Body = Robot->GetBodyInstance(Bone))
		{
			Body->SetLinearVelocity(FVector::CrossProduct(Spin, Body->GetCOMPosition() - Anchor), false);
			Body->SetAngularVelocityInRadians(Spin, false);
		}
	}
	Robot->WakeAllRigidBodies();
	Support = INDEX_NONE;
	for (FFoot& Foot : Feet) Foot.bDown = false;
	Balance = FPFRobotBalance{};
	Balance.Stability = EPFRobotStability::Fallen;
	Balance.DangerPercent = 100;
}

void UPFRobotGrounding::MeasureFoot(const FSurface& Surface, double VerticalCorrection, TArray<FVector_NetQuantize10>& Outline) const
{
	const FVector Origin = GetOwner()->GetActorLocation();
	const FVector Shift(0., 0., VerticalCorrection);
	TArray<FVector> Contact;
	Contact.Reserve(16);
	auto Touching = [VerticalCorrection](const FSurface::FSample& Sample)
	{
		return FMath::Abs(Sample.Lift - VerticalCorrection) <= ContactBand;
	};
	// At a ledge the three probes in one row may be all that touched. Refine
	// transitions only, without changing the height or contact chosen by Probe.
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(RobotSoleBoundary), false, GetOwner());
	const FCollisionObjectQueryParams Terrain(ECC_WorldStatic);
	auto Refine = [&](const FSurface::FSample& A, const FSurface::FSample& B)
	{
		if (Touching(A) == Touching(B)) return;
		FVector In = (Touching(A) ? A : B).Point + Shift;
		FVector Out = (Touching(A) ? B : A).Point + Shift;
		for (int32 Pass = 0; Pass < 6; ++Pass)
		{
			const FVector Mid = (In + Out) * .5;
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByObjectType(Hit, Mid + FVector(0, 0, MaxGroundRise),
				Mid - FVector(0, 0, ContactBand), Terrain, Params) && !Hit.bStartPenetrating &&
				Hit.ImpactNormal.Z >= .65 && FMath::Abs(Hit.ImpactPoint.Z - Mid.Z) <= ContactBand)
			{
				In = Mid;
			}
			else Out = Mid;
		}
		Contact.Add(In - Origin);
	};
	for (int32 I = 0; I < 9; ++I)
	{
		const auto& Sample = Surface.Samples[I];
		if (Touching(Sample)) Contact.Add(Sample.Point + FVector(0, 0, Sample.Lift) - Origin);
		if (I % 3 != 2) Refine(Sample, Surface.Samples[I + 1]);
		if (I < 6) Refine(Sample, Surface.Samples[I + 3]);
	}
	for (const FVector& Point : FPFRobotBalance::Hull(MoveTemp(Contact))) Outline.Emplace(Point);
}

void UPFRobotGrounding::MeasureBalance(const FSurface (&Ground)[2], double VerticalCorrection)
{
	Balance.Left.Reset();
	Balance.Right.Reset();
	if (Feet[0].bDown) MeasureFoot(Ground[0], VerticalCorrection, Balance.Left);
	if (Feet[1].bDown) MeasureFoot(Ground[1], VerticalCorrection, Balance.Right);

	// Include the kinematic torso as well as the driven limbs. The non-colliding
	// root is a reference body at the pelvis, not a second piece of the robot.
	const FVector Origin = GetOwner()->GetActorLocation();
	FVector Weighted = FVector::ZeroVector;
	double Mass = 0.;
	for (const auto& Setup : Robot->GetPhysicsAsset()->SkeletalBodySetups)
	{
		if (Setup->BoneName == TEXT("root")) continue;
		const FBodyInstance* Body = Robot->GetBodyInstance(Setup->BoneName);
		if (!Body || !Body->IsValidBodyInstance()) continue;
		const double Kg = Body->GetBodyMass();
		Weighted += (Body->GetCOMPosition() - Origin) * Kg;
		Mass += Kg;
	}
	Balance.MassKg = Mass;
	Balance.Center = Mass > 0. ? Weighted / Mass : FVector::ZeroVector;
}

float UPFRobotGrounding::Slip() const
{
	return Support == INDEX_NONE ? 0.f : FVector::Dist2D(Anchor, ContactPosition(Support));
}

float UPFRobotGrounding::Travel() const
{
	return FVector::DotProduct(GetOwner()->GetActorLocation() - Start, GetOwner()->GetActorForwardVector());
}

const TCHAR* UPFRobotGrounding::ContactName() const
{
	if (!bGround) return TEXT("Suspended");
	if (HasFallen()) return TEXT("Fallen");
	if (Support == INDEX_NONE) return TEXT("Air");
	if (BothDown()) return Support == 0 ? TEXT("Both / L") : TEXT("Both / R");
	return Support == 0 ? TEXT("Left") : TEXT("Right");
}
