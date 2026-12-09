#pragma once

#include "CoreMinimal.h"

namespace PFOnline
{
    template <typename Signature>
    TFunction<Signature> TakeCompletion(TFunction<Signature>& StoredCompletion)
    {
        TFunction<Signature> Result = MoveTemp(StoredCompletion);
        StoredCompletion = nullptr;
        return Result;
    }

    inline bool CanAcceptInvite(
        const bool bLobbyOperationActive,
        const bool bSearchActive,
        const bool bSessionOperationActive)
    {
        return !bLobbyOperationActive && !bSearchActive && !bSessionOperationActive;
    }
}
