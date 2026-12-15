#include "PFMovementCubeCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

APFMovementCubeCharacter::APFMovementCubeCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(50.0f, 50.0f);
	GetMesh()->SetHiddenInGame(true);
	GetMesh()->SetVisibility(false);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.0f, 720.0f, 0.0f);
	Movement->MaxWalkSpeed = 500.0f;
	Movement->BrakingDecelerationWalking = 1600.0f;

	CubeVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CubeVisual"));
	CubeVisual->SetupAttachment(GetCapsuleComponent());
	CubeVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		CubeVisual->SetStaticMesh(CubeMesh.Object);
	}

	SteamIdLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SteamIdLabel"));
	SteamIdLabel->SetupAttachment(GetCapsuleComponent());
	SteamIdLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 95.0f));
	SteamIdLabel->SetHorizontalAlignment(EHTA_Center);
	SteamIdLabel->SetVerticalAlignment(EVRTA_TextCenter);
	SteamIdLabel->SetWorldSize(28.0f);
	SteamIdLabel->SetTextRenderColor(FColor::White);
	SteamIdLabel->SetText(FText::FromString(TEXT("Connecting...")));

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->TargetArmLength = 700.0f;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
}

void APFMovementCubeCharacter::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateLabelFacingCamera();
}

void APFMovementCubeCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();

	if (Controller)
	{
		Controller->SetControlRotation(FRotator(-35.0f, GetActorRotation().Yaw, 0.0f));
	}
}

void APFMovementCubeCharacter::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APFMovementCubeCharacter, SteamId);
}

void APFMovementCubeCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	const APlayerState* CurrentPlayerState = GetPlayerState();
	if (CurrentPlayerState && CurrentPlayerState->GetUniqueId().IsValid())
	{
		SteamId = CurrentPlayerState->GetUniqueId()->ToString();
	}
	else if (CurrentPlayerState)
	{
		SteamId = CurrentPlayerState->GetPlayerName();
	}
	else
	{
		SteamId = TEXT("Unknown Player");
	}

	RefreshSteamIdLabel();
	ForceNetUpdate();
}

void APFMovementCubeCharacter::OnRep_SteamId()
{
	RefreshSteamIdLabel();
}

void APFMovementCubeCharacter::RefreshSteamIdLabel()
{
	if (SteamIdLabel)
	{
		SteamIdLabel->SetText(FText::FromString(SteamId.IsEmpty() ? TEXT("Unknown Player") : SteamId));
	}
}

void APFMovementCubeCharacter::UpdateLabelFacingCamera()
{
	if (!SteamIdLabel)
	{
		return;
	}

	const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!CameraManager)
	{
		return;
	}

	const FVector ToCamera = CameraManager->GetCameraLocation() - SteamIdLabel->GetComponentLocation();
	if (!ToCamera.IsNearlyZero())
	{
		SteamIdLabel->SetWorldRotation(ToCamera.Rotation());
	}
}

void APFMovementCubeCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	check(PlayerInputComponent);
	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &APFMovementCubeCharacter::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &APFMovementCubeCharacter::MoveRight);
	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &APawn::AddControllerYawInput);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &APawn::AddControllerPitchInput);
}

void APFMovementCubeCharacter::MoveForward(const float Value)
{
	if (Controller == nullptr || FMath::IsNearlyZero(Value))
	{
		return;
	}

	const FRotator ControlRotation = Controller->GetControlRotation();
	const FRotator YawRotation(0.0f, ControlRotation.Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), Value);
}

void APFMovementCubeCharacter::MoveRight(const float Value)
{
	if (Controller == nullptr || FMath::IsNearlyZero(Value))
	{
		return;
	}

	const FRotator ControlRotation = Controller->GetControlRotation();
	const FRotator YawRotation(0.0f, ControlRotation.Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), Value);
}
