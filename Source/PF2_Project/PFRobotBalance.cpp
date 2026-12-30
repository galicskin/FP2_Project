#include "PFRobotBalance.h"

namespace
{
double Turn(const FVector& A, const FVector& B, const FVector& C)
{
	return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
}
}

// Andrew's monotone chain on the gravity projection. Retain the Z of each
// selected point so the in-world outlines still follow steps and inclines.
TArray<FVector> FPFRobotBalance::Hull(TArray<FVector> Points)
{
	Points.Sort([](const FVector& A, const FVector& B)
	{
		return A.X == B.X ? A.Y < B.Y : A.X < B.X;
	});
	TArray<FVector> Result;
	auto Append = [&Result](const FVector& Point, int32 Base)
	{
		if (!Result.IsEmpty() && FVector::DistSquared2D(Result.Last(), Point) < 1.e-6) return;
		while (Result.Num() >= Base + 2 && Turn(Result.Last(1), Result.Last(), Point) <= 1.e-6)
		{
			Result.Pop(EAllowShrinking::No);
		}
		Result.Add(Point);
	};
	for (const FVector& Point : Points) Append(Point, 0);
	if (Result.Num() < 2) return Result;
	const int32 Base = Result.Num() - 1;
	for (int32 I = Points.Num() - 2; I >= 0; --I) Append(Points[I], Base);
	Result.Pop(EAllowShrinking::No); // duplicate first vertex
	return Result;
}

FPFSupportArea FPFRobotBalance::Measure() const
{
	FPFSupportArea Area;
	TArray<FVector> Points;
	Points.Reserve(Left.Num() + Right.Num());
	for (const FVector& P : Left) Points.Add(P);
	for (const FVector& P : Right) Points.Add(P);
	if (Points.IsEmpty()) return Area;
	for (const FVector& P : Points) Area.PlaneZ += P.Z;
	Area.PlaneZ /= Points.Num();
	Area.Boundary = Hull(MoveTemp(Points));

	const int32 Count = Area.Boundary.Num();
	bool bInside = Count >= 3;
	double Distance = BIG_NUMBER;
	const FVector2D Projected(Center);
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector& A = Area.Boundary[I];
		const FVector& B = Area.Boundary[(I + 1) % Count];
		if (Turn(A, B, Center) < 0.) bInside = false;
		const FVector2D Segment(B - A);
		const FVector2D Offset = Projected - FVector2D(A);
		const double T = Segment.IsNearlyZero() ? 0. : FMath::Clamp((Offset | Segment) / Segment.SizeSquared(), 0., 1.);
		const FVector2D Outside = Offset - T * Segment;
		if (Outside.Size() < Distance)
		{
			Distance = Outside.Size();
			Area.Overhang = FVector(Outside, 0.);
		}
	}
	Area.Margin = bInside ? Distance : -Distance;
	if (bInside) Area.Overhang = FVector::ZeroVector;
	return Area;
}
