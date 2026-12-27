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
};

UCLASS()
class APFRobotTestHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
};
