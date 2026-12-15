#include "PFMovementTestGameMode.h"

#include "PFMovementCubeCharacter.h"
#include "PFMovementPlayerController.h"

APFMovementTestGameMode::APFMovementTestGameMode()
{
	DefaultPawnClass = APFMovementCubeCharacter::StaticClass();
	PlayerControllerClass = APFMovementPlayerController::StaticClass();
}
