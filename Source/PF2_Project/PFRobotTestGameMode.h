#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "PFRobotTestGameMode.generated.h"

UCLASS()
class PF2_PROJECT_API APFRobotTestGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	APFRobotTestGameMode();
	virtual void StartPlay() override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<class APFRobotTestPawn> SharedRig;
};

UCLASS()
class APFRobotTestHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
	virtual void BeginPlay() override;
	bool IsBalanceVisible() const { return bShowBalance; }
private:
	bool bShowBalance = false;
	void ToggleBalance();
	void DrawBalance(const struct FPFRobotBalance& Balance, const FTransform& Rig, float Scale);
};
