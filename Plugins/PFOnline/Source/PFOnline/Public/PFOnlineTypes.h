#pragma once

#include "CoreMinimal.h"
#include "PFOnlineTypes.generated.h"

UENUM(BlueprintType)
enum class EPFOnlineServiceState : uint8
{
    Unavailable,
    Initializing,
    Ready
};

UENUM(BlueprintType)
enum class EPFLobbyVisibility : uint8
{
    Public,
    FriendsOnly,
    InviteOnly
};

UENUM(BlueprintType)
enum class EPFLobbyMatchState : uint8
{
    Waiting,
    Starting,
    InGame,
    Returning
};

UENUM(BlueprintType)
enum class EPFOnlineOperation : uint8
{
    None,
    CreateLobby,
    FindLobbies,
    JoinLobby,
    LeaveLobby,
    OpenInviteUI,
    UpdateLobby,
    StartListenMatch,
    ReturnToLobby
};

UENUM(BlueprintType)
enum class EPFOnlineError : uint8
{
    None,
    ServiceUnavailable,
    NotLoggedIn,
    InvalidRequest,
    OperationAlreadyActive,
    LobbyNotFound,
    LobbyFull,
    IncompatibleBuild,
    LobbyNotJoinable,
    MatchAlreadyStarted,
    InviteRejected,
    ConnectionFailure,
    TravelFailure,
    Timeout,
    UnknownProviderFailure
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFLobbyId
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString Value;

    bool IsValid() const
    {
        return !Value.IsEmpty();
    }

    static bool TryParseSteamLobbyId(const FString& Text, FPFLobbyId& OutLobbyId)
    {
        OutLobbyId.Value.Reset();

        if (Text.IsEmpty())
        {
            return false;
        }

        uint64 ParsedValue = 0;
        for (const TCHAR Character : Text)
        {
            if (Character < TEXT('0') || Character > TEXT('9'))
            {
                return false;
            }

            const uint64 Digit = static_cast<uint64>(Character - TEXT('0'));
            if (ParsedValue > (TNumericLimits<uint64>::Max() - Digit) / 10)
            {
                return false;
            }

            ParsedValue = ParsedValue * 10 + Digit;
        }

        if (ParsedValue == 0)
        {
            return false;
        }

        OutLobbyId.Value = LexToString(ParsedValue);
        return true;
    }

    bool operator==(const FPFLobbyId& Other) const
    {
        return Value == Other.Value;
    }
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFUserId
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString Value;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString DisplayName;

    bool IsValid() const
    {
        return !Value.IsEmpty();
    }

    bool operator==(const FPFUserId& Other) const
    {
        return Value == Other.Value;
    }
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFLobbyCreateRequest
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online")
    FString DisplayName;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online", meta = (ClampMin = "2", ClampMax = "4"))
    int32 MaxMembers = 4;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online")
    EPFLobbyVisibility Visibility = EPFLobbyVisibility::Public;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online")
    FString ProtocolVersion = TEXT("1");
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFLobbySearchRequest
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online", meta = (ClampMin = "1"))
    int32 MaxResults = 50;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PF Online")
    FString ProtocolVersion = TEXT("1");
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFLobbySummary
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FPFLobbyId LobbyId;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FPFUserId OwnerId;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString OwnerDisplayName;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString DisplayName;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    EPFLobbyVisibility Visibility = EPFLobbyVisibility::Public;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    int32 CurrentMembers = 0;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    int32 MaxMembers = 0;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    EPFLobbyMatchState MatchState = EPFLobbyMatchState::Waiting;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString ProtocolVersion;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    bool bJoinable = false;
};

USTRUCT(BlueprintType)
struct PFONLINE_API FPFOnlineResult
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    EPFOnlineOperation Operation = EPFOnlineOperation::None;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    bool bSuccess = false;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    EPFOnlineError Error = EPFOnlineError::UnknownProviderFailure;

    UPROPERTY(BlueprintReadOnly, Category = "PF Online")
    FString ProviderDiagnostic;

    static FPFOnlineResult Success(const EPFOnlineOperation InOperation)
    {
        FPFOnlineResult Result;
        Result.Operation = InOperation;
        Result.bSuccess = true;
        Result.Error = EPFOnlineError::None;
        return Result;
    }

    static FPFOnlineResult Failure(
        const EPFOnlineOperation InOperation,
        const EPFOnlineError InError,
        FString InProviderDiagnostic = FString())
    {
        FPFOnlineResult Result;
        Result.Operation = InOperation;
        Result.Error = InError;
        Result.ProviderDiagnostic = MoveTemp(InProviderDiagnostic);
        return Result;
    }
};
