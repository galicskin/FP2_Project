#include "PFRobotTestGameMode.h"
#include "PFRobotBalance.h"
#include "Components/InputComponent.h"
#include "Engine/Canvas.h"
#include "GameFramework/PlayerController.h"

void APFRobotTestHUD::BeginPlay()
{
	Super::BeginPlay();
	if (PlayerOwner && PlayerOwner->IsLocalController())
	{
		EnableInput(PlayerOwner);
		InputComponent->BindKey(EKeys::B, IE_Pressed, this, &ThisClass::ToggleBalance);
	}
}

void APFRobotTestHUD::ToggleBalance()
{
	if (PlayerOwner && !PlayerOwner->IsMoveInputIgnored()) bShowBalance = !bShowBalance;
}

void APFRobotTestHUD::DrawBalance(const FPFRobotBalance& Balance, const FTransform& Rig, float Scale)
{
	const FLinearColor Blue(.07f, .78f, 1.f), Orange(1.f, .43f, .06f), Gold(1.f, .86f, .09f);
	const FLinearColor Mint(.18f, 1.f, .65f), Red(1.f, .18f, .14f), Gray(.61f, .71f, .8f);
	const FLinearColor Ink(.004f, .012f, .024f, .92f);
	const FPFSupportArea Area = Balance.Measure();
	const bool bContact = !Area.Boundary.IsEmpty();
	const bool bEdge = FMath::Abs(Area.Margin) < .1;
	const FLinearColor Status = !bContact ? Gray : bEdge ? Gold : Area.Margin > 0. ? Mint : Red;
	const float S = FMath::Min(Scale, Canvas->SizeY / 450.f);
	const float X = Canvas->SizeX - 14.f - 256.f * S;
	const float Y = 14.f;
	auto Text = [&](float Left, float Top, const FString& Label, FLinearColor Color)
	{
		DrawText(Label, Color, X + Left * S, Y + Top * S, nullptr, S);
	};
	const bool bShowLean = Balance.Stability != EPFRobotStability::Safe;
	DrawRect(Ink, X, Y, 256 * S, (Balance.MassKg > 0.f ? (bShowLean ? 301 : 254) : 70) * S);
	DrawRect(Status, X, Y, 256 * S, 3 * S);
	Text(13, 11, TEXT("BALANCE    /    TOP VIEW"), FLinearColor::White);
	Text(192, 11, TEXT("B  Hide"), Gray);
	if (Balance.MassKg <= 0.f)
	{
		Text(13, 42, TEXT("Waiting for ground mode"), Gray);
		return;
	}

	auto Screen = [&](const FVector& P)
	{
		return FVector2D(Project(Rig.GetLocation() + P));
	};
	const FVector2D Chart(X + 128 * S, Y + 117 * S);
	auto Local = [&](const FVector& Point)
	{
		const FVector V = Rig.InverseTransformVectorNoScale(Point);
		return FVector2D(V.Y, -V.X);
	};
	double Range = 100.;
	for (const FVector& P : Area.Boundary) Range = FMath::Max(Range, Local(P).GetAbsMax());
	Range = FMath::Max(Range, Local(Balance.Center).GetAbsMax());
	auto Map = [&](const FVector& P) { return Chart + Local(P) * (71. * S / Range); };
	auto Line = [&](FVector2D A, FVector2D B, FLinearColor Color, float Width)
	{
		DrawLine(A.X, A.Y, B.X, B.Y, Color, Width * S);
	};
	auto Dot = [&](FVector2D P, FLinearColor Color, float Size)
	{
		const float R = Size * S * .5f;
		DrawRect(Ink, P.X - R - 1, P.Y - R - 1, 2 * R + 2, 2 * R + 2);
		DrawRect(Color, P.X - R, P.Y - R, R * 2, R * 2);
	};
	const FLinearColor Grid(.12f, .19f, .26f, .8f);
	for (int32 I = -2; I <= 2; ++I)
	{
		const double D = I * 36. * S;
		Line(Chart + FVector2D(D, -72 * S), Chart + FVector2D(D, 72 * S), Grid, 1);
		Line(Chart + FVector2D(-72 * S, D), Chart + FVector2D(72 * S, D), Grid, 1);
	}
	Text(112, 27, TEXT("FWD"), Gray);
	Text(16, 109, Balance.Left.IsEmpty() ? TEXT("L  -") : TEXT("L  +"), Blue);
	Text(216, 109, Balance.Right.IsEmpty() ? TEXT("R  -") : TEXT("R  +"), Orange);
	auto Outline = [&](const auto& Points, FLinearColor Color, float Width)
	{
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			const FVector& A = Points[I];
			const FVector& B = Points[(I + 1) % Points.Num()];
			Line(Map(A), Map(B), Color, Width);
			Line(Screen(A), Screen(B), Ink, Width + 2);
			Line(Screen(A), Screen(B), Color, Width);
			if (Points.Num() == 1)
			{
				Dot(Screen(A), Color, 7);
				Dot(Map(A), Color, 6);
			}
		}
	};
	Outline(Area.Boundary, Mint, 4);
	Outline(Balance.Left, Blue, 2);
	Outline(Balance.Right, Orange, 2);

	const FVector2D Mass = Screen(Balance.Center);
	if (bContact)
	{
		const FVector2D Floor = Screen(FVector(Balance.Center.X, Balance.Center.Y, Area.PlaneZ));
		Line(Mass, Floor, Ink, 4);
		Line(Mass, Floor, Gold, 1.6f);
		Dot(Floor, Status, 11);
		Dot(Floor, Gold, 5);
	}
	Dot(Mass, Gold, 10);
	DrawRect(Ink, Mass.X + 10 * S, Mass.Y - 10 * S, 41 * S, 20 * S);
	DrawText(TEXT("COM"), Gold, Mass.X + 15 * S, Mass.Y - 8 * S, nullptr, S);
	Dot(Map(Balance.Center), Gold, 9);
	const TCHAR* State = !bContact ? TEXT("AIR") : bEdge ? TEXT("EDGE") : Area.Margin > 0. ? TEXT("INSIDE") : TEXT("OUTSIDE");
	Text(13, 199, State, Status);
	Text(105, 199, bContact ? FString::Printf(TEXT("Margin   %+.1f cm"), Area.Margin) : FString(TEXT("No support")), Status);
	Text(13, 225, TEXT("COM"), Gold);
	Text(58, 225, FString::Printf(TEXT("%.1f kg"), Balance.MassKg), Gray);
	Text(147, 225, TEXT("Support hull"), Mint);
	if (bShowLean)
	{
		Text(13, 249, FString::Printf(TEXT("Posture  %d%%     Shock  %d%%"), Balance.PosturePercent, Balance.ShockPercent), Gray);
		Text(13, 272, FString::Printf(TEXT("Lean   %.1f deg"), Balance.LeanDegrees), Balance.LeanDegrees >= 20.f ? Red : Gold);
	}
}
