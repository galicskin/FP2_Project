#include "PFMovementTestGameMode.h"

#include "PFMovementCubeCharacter.h"

APFMovementTestGameMode::APFMovementTestGameMode()
{
	DefaultPawnClass = APFMovementCubeCharacter::StaticClass();
}
