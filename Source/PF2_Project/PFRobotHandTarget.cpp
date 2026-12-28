#include "PFRobotHandTarget.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

APFRobotHandPad::APFRobotHandPad()
{
	bReplicates = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("PadRoot")));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Steel(TEXT("/Game/PF2/Maps/RobotTest/Materials/MI_RT_Steel.MI_RT_Steel"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Track(TEXT("/Game/PF2/Maps/RobotTest/Materials/MI_RT_Track.MI_RT_Track"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Pressed(TEXT("/Game/PF2/Maps/RobotTest/Materials/MI_RT_Gap.MI_RT_Gap"));
	IdleMaterial = Track.Object;
	ActiveMaterial = Pressed.Object;
	auto Part = [this](FName Name, FVector Position, FVector Scale)
	{
		UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Mesh->SetupAttachment(RootComponent);
		Mesh->SetStaticMesh(Cube.Object);
		Mesh->SetRelativeLocation(Position);
		Mesh->SetRelativeScale3D(Scale);
		Mesh->SetMaterial(0, Steel.Object);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Mesh;
	};
	Part(TEXT("Post"), FVector(9, 0, -132), FVector(.09, .09, 2.62));
	Part(TEXT("Base"), FVector(9, 0, -261), FVector(.45, .45, .04));
	Part(TEXT("Plate"), FVector(8, 0, 0), FVector(.08, .61, .61));
	Face = Part(TEXT("Button"), FVector::ZeroVector, FVector(.10, .50, .50));
	Face->SetCollisionObjectType(ECC_WorldDynamic);
	Face->SetCollisionResponseToAllChannels(ECR_Overlap);
	Face->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Face->SetGenerateOverlapEvents(false);
	Face->SetMaterial(0, IdleMaterial);
}

void APFRobotHandPad::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APFRobotHandPad, PressedHands);
}

void APFRobotHandPad::RobotHandContact_Implementation(APFRobotTestPawn* Robot, bool bRightHand, bool bPressed)
{
	if (!HasAuthority()) return;
	const uint8 Mask = bRightHand ? 2 : 1;
	PressedHands = bPressed ? (PressedHands | Mask) : (PressedHands & ~Mask);
	RefreshPad();
	ForceNetUpdate();
}

void APFRobotHandPad::RefreshPad()
{
	Face->SetMaterial(0, IsPressed() ? ActiveMaterial : IdleMaterial);
}
