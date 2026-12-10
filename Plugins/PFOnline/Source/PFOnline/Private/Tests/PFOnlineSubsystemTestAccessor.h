#pragma once

#include "PFOnlineProvider.h"
#include "PFOnlineSubsystem.h"

class FPFOnlineSubsystemTestAccessor
{
public:
    static void InstallProvider(
        UPFOnlineSubsystem& Subsystem,
        TSharedPtr<IPFOnlineProvider> Provider)
    {
        Subsystem.InstallProvider(MoveTemp(Provider));
    }

    static void Deinitialize(UPFOnlineSubsystem& Subsystem)
    {
        Subsystem.ResetProvider();
    }

    static void SetCurrentLobby(
        UPFOnlineSubsystem& Subsystem,
        const FPFLobbySummary& Lobby)
    {
        Subsystem.CurrentLobby = Lobby;
    }

    static void SetTravelExecutor(
        UPFOnlineSubsystem& Subsystem,
        TFunction<bool(const FString&, bool)> Executor)
    {
        Subsystem.TravelExecutor = MoveTemp(Executor);
    }

    static EPFOnlineOperation GetActiveOperation(const UPFOnlineSubsystem& Subsystem)
    {
        return Subsystem.ActiveOperation;
    }

    static void CompletePendingHostTravel(UPFOnlineSubsystem& Subsystem)
    {
        Subsystem.CompletePendingHostTravel();
    }

};
