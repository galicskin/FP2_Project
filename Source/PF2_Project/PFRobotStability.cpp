#include "PFRobotStability.h"

FVector FPFRobotStability::FSample::Sample(const FVector& Current, double Dt, bool bSeed)
{
	const FVector Old = Velocity;
	const FVector Raw = (Current - Position) / Dt;
	Position = Current;
	// Filter derivative noise from Chaos before comparing the actual acceleration.
	Velocity = bSeed ? FVector::ZeroVector : FMath::Lerp(Old, Raw, 1. - FMath::Exp(-Dt / .055));
	return bSeed ? FVector::ZeroVector : (Velocity - Old) / Dt;
}

void FPFRobotStability::RotateSamples(const FQuat& Delta)
{
	// Measurements are stored in the level facing frame. Do not interpret
	// an A/D change of heading as a sudden swing of every limb.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		for (FSample* Sample : {&Legs[Side], &Hands[Side]})
		{
			Sample->Position = Delta.RotateVector(Sample->Position);
			Sample->Velocity = Delta.RotateVector(Sample->Velocity);
		}
	}
}

bool FPFRobotStability::Step(const FPFRobotStance& Stance, double Dt)
{
	const bool bAir = Stance.Support == INDEX_NONE;
	const bool bPlantedNow = (Stance.Planted & ~LastPlanted) != 0;
	const bool bTwoFeet = Stance.Contacts == 3;
	const bool bSeed = !bInitialized || bAir || LastSupport == INDEX_NONE;
	// A normal one-legged pose has the COM outside its support. Give it extra reach.
	const double Offset = FMath::SmoothStep(bTwoFeet ? 3. : 32., bTwoFeet ? 65. : 105., Stance.Overhang.Size());
	const double Split = FMath::Abs(Stance.Angles[0].X - Stance.Angles[1].X) * .5;
	const double Splay = (Stance.Angles[0].Y + Stance.Angles[1].Y) * .5;
	Posture = bAir ? 0. : .35 * Offset + .30 * (1. - Stance.Footing)
		+ .20 * FMath::SmoothStep(.4, 1., Split)
		+ .15 * FMath::SmoothStep(.44, 1., Splay) * (Stance.Planted == 3 ? .35 : 1.);

	FVector BodyShock = FVector::ZeroVector;
	FVector LegShock = FVector::ZeroVector;
	FVector ArmShock = FVector::ZeroVector;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		// Coordinated vertical bending is not horizontal propulsion. Keep sampling
		// the current pose so resuming W/S or A/D cannot replay the IK changes.
		const FVector FootAcc = Legs[Side].Sample(Stance.Ankle[Side], Dt, bSeed || Stance.bBendOnly);
		const FVector HandAcc = Hands[Side].Sample(Stance.Hand[Side], Dt, bSeed);
		const FVector JointAcc = Angles[Side].Sample(Stance.Angles[Side], Dt, bSeed || Stance.bBendOnly);
		const bool bSupport = Stance.Support == Side;
		// With a fixed contact the pelvis accelerates opposite the support leg.
		// Never differentiate across a change of support or use the yawing camera.
		if (bSupport && LastSupport == Side)
		{
			BodyShock = FootAcc.GetSafeNormal2D() * FMath::SmoothStep(380., 2100., FootAcc.Size2D());
		}
		const double LegStrength = FMath::SmoothStep(4., 23., JointAcc.Size());
		LegShock += FootAcc.GetSafeNormal2D() * (bSupport ? LegStrength : -LegStrength);
		ArmShock -= HandAcc.GetSafeNormal2D() * FMath::SmoothStep(1400., 7000., HandAcc.Size2D());
	}
	bInitialized = true;
	LastSupport = Stance.Support;
	LastPlanted = Stance.Planted;
	if (bAir)
	{
		// No support torque or failure clock in flight. Keep the pose for touchdown.
		Rate = FVector::ZeroVector;
		Shock = 0.;
		return false;
	}

	LegShock = LegShock.GetClampedToMaxSize(1.);
	ArmShock = ArmShock.GetClampedToMaxSize(1.);
	const double Impact = FMath::SmoothStep(140., 780., Stance.LandingSpeed);
	const FVector Kick = .40 * BodyShock + .30 * LegShock + .10 * ArmShock;
	Shock = .40 * BodyShock.Size() + .30 * LegShock.Size() + .10 * ArmShock.Size() + .20 * Impact;

	// A new secure plant can catch an existing lean before the fall decision.
	if (bPlantedNow && Lean.Size() > 5.)
	{
		Rate = Rate * .18 - Lean * 2.5;
	}
	const double Angle = Lean.Size();
	const FVector Outward = Lean.GetSafeNormal();
	const double AwaySpeed = FVector::DotProduct(Rate, Outward);
	if (Angle >= 30. && AwaySpeed > 5. && (Stance.Planted == 0 || AwaySpeed > 32.))
	{
		return true;
	}

	// A bad stance multiplies a disturbance, but cannot generate one by itself.
	const double Gain = .045 + 2.1 * FMath::Square(Posture);
	const FVector WeakSide = (Stance.Overhang + Stance.Edge).GetSafeNormal2D();
	// Apply impact once, in degrees/sec, independent of simulation frame length.
	Rate += WeakSide * (.20 * Impact * 1100. * Gain);
	FVector Drive = Kick * (1900. * Gain);
	// At larger angles a corrective movement should still work on a secure foot.
	if (Angle > 5. && FVector::DotProduct(Kick, Outward) < 0.)
	{
		Drive += Kick * (850. * FMath::SmoothStep(5., 20., Angle));
	}

	// Damped return with weaker assistance in a deep lean. No gravity term that
	// could tip an idle stance on a timer. Integrate in bounded substeps.
	const double StablePose = 1. - .95 * FMath::SmoothStep(.25, .75, Posture);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt * 120.));
	const double H = Dt / Steps;
	for (int32 I = 0; I < Steps; ++I)
	{
		const double SmallLean = 1. - FMath::SmoothStep(5., 20., Lean.Size());
		const double Help = FMath::Max(SmallLean * StablePose, Stance.Planted ? (1. - Posture) * .85 : 0.);
		// On an edge past 20 degrees, dissipate momentum but require an actual
		// correction or a planted foot to pull the body back towards upright.
		const double Spring = 33. * Help;
		const double Damping = FMath::Lerp(2.2, 8., Help);
		Rate += (Drive - Lean * Spring - Rate * Damping) * H;
		Rate = Rate.GetClampedToMaxSize(175.);
		Lean += Rate * H;
	}
	if (Lean.Size() < .025 && Rate.Size() < .15) Lean = Rate = FVector::ZeroVector;
	return false;
}
