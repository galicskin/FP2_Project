#if WITH_DEV_AUTOMATION_TESTS
#include "PFRobotBalance.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPFRobotBalanceTest, "PF2.Robot.SupportArea",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FPFRobotBalanceTest::RunTest(const FString& Parameters)
{
	FPFRobotBalance B;
	TestTrue(TEXT("Air"), B.Measure().Boundary.IsEmpty());
	B.Left.Emplace(3., 4., 20.);
	B.Left.Emplace(3., 4., 20.);
	TestEqual(TEXT("One contact point"), B.Measure().Margin, -5., 1.e-6);
	B.Left.Emplace(-3., 4., 10.);
	B.Left.Emplace(0., 4., 15.);
	TestEqual(TEXT("Collinear contact"), B.Measure().Boundary.Num(), 2);
	TestEqual(TEXT("Nearest point on edge"), B.Measure().Margin, -4., 1.e-6);
	B.Right.Emplace(-3., -4., 0.);
	B.Right.Emplace(3., -4., 0.);
	B.Right.Emplace(0., -2., 0.);
	TestEqual(TEXT("Combined convex hull"), B.Measure().Boundary.Num(), 4);
	TestEqual(TEXT("Positive margin between feet"), B.Measure().Margin, 3., 1.e-6);
	B.Center = FVector(3., 0., 200.);
	TestEqual(TEXT("On boundary"), B.Measure().Margin, 0., 1.e-6);
	B.Center = FVector(6., 8., 200.);
	TestEqual(TEXT("Beyond corner"), B.Measure().Margin, -5., 1.e-6);
	return true;
}
#endif
