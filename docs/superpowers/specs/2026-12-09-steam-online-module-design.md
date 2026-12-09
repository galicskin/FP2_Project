# Steam Online Module Design

## Intent

Create a UI-free Unreal Engine runtime plugin for the PC Steam release. The plugin exposes lobby, invitation, public-room discovery, joining, and listen-server connection operations to the game runtime module. Game UI calls the plugin API and reacts to plugin events without referencing Steam APIs directly.

## Goals

- Create, update, and leave Steam lobbies.
- Support public, friends-only, and invite-only lobby visibility.
- Search public lobbies and return display-ready lobby records to game UI.
- Join a selected public lobby.
- Open Steam's friend invitation UI and handle accepted invitations.
- Connect lobby members to the lobby owner's Unreal listen server.
- Use Steam networking/relay through Unreal's configured Steam network driver rather than operating a custom relay.
- Expose asynchronous results, connection state, and normalized error information to C++ and Blueprint callers.
- Keep public API types independent of Steam types where practical.

## Non-goals

- No UMG widgets, lobby screens, strings, or presentation logic.
- No robot physics, replication, player-role assignment, pause behavior, or reconnect gameplay policy.
- No dedicated server support in the first version.
- No console, EOS, cross-play, host migration, matchmaking ranking, or custom backend.
- No new players may join after the match starts.

## Constraints

- Unreal Engine 5.8.2 project, declared as `5.8` in `PF2_Project.uproject`.
- Windows PC and Steam are the initial shipping targets.
- The match host is an authoritative listen server.
- Steam supplies lobby discovery, invitations, and supported connection/relay facilities.
- The existing project contains only the `PF2_Project` runtime module, so the plugin can be introduced without migrating existing online code.
- The first implementation uses the established `Online Subsystem Steam` Session and External UI interfaces rather than UE Online Services Lobbies. The plugin's public API remains provider-neutral enough to permit a later internal migration.
- The initial transport is Unreal's `OnlineSubsystemSteam.SteamNetDriver` configuration with `IpNetDriver` fallback for development. Adopting a different Steam sockets driver is outside the first implementation.

## Approaches Considered

### Put Steam calls directly in the game runtime module

Fastest initial implementation, but UI and gameplay code would gain Steam dependencies and become difficult to test or replace. Rejected.

### Add a second project runtime module

Provides a compile-time boundary, but remains project-specific and is less self-contained for configuration, enablement, and automated tests. Viable, but not selected.

### Create a UI-free runtime plugin

Selected. The plugin owns online integration and exposes a small game-facing API. It can be enabled independently, contain its own tests, and keep Steam dependencies private.

## Plugin Structure

Initial implementation uses one runtime module to avoid premature abstraction:

```text
Plugins/PFOnline/
├─ PFOnline.uplugin
└─ Source/PFOnline/
   ├─ PFOnline.Build.cs
   ├─ Public/
   │  ├─ PFOnlineSubsystem.h
   │  ├─ PFOnlineTypes.h
   │  └─ PFOnlineEvents.h
   └─ Private/
      ├─ PFOnlineModule.cpp
      ├─ PFOnlineSubsystem.cpp
      └─ PFOnlineSteamAdapter.*
```

`PFOnline` is a runtime plugin module. `UPFOnlineSubsystem`, implemented as a `UGameInstanceSubsystem`, is the sole game-facing service. Steam-specific implementation remains private. If another provider is ever required, the private adapter can later become a separate provider module without changing the game-facing API.

## Responsibility Boundary

### PFOnline owns

- Online service initialization and availability state.
- Lobby create, find, update, join, and leave operations.
- Steam invitation UI requests and invitation acceptance events.
- Lobby member snapshots and lobby metadata.
- Listen-server session registration and connection-string resolution.
- Travel request initiation or provision of a resolved travel target, as selected during implementation.
- Normalized operation results and errors.
- Preventing overlapping incompatible operations.

### Game runtime owns

- All UI and localized text.
- Ready state and role selection unless explicitly stored as opaque lobby metadata.
- Deciding when a match starts.
- Authoritative validation that the connecting user belongs to the locked match roster.
- Gameplay disconnect, pause, reconnect timeout, and match termination rules.
- Robot physics and gameplay replication.

## Public API Shape

The exact Unreal signatures are left to implementation, but the service must expose equivalent operations:

```text
CreateLobby(CreateRequest)
FindLobbies(SearchRequest)
JoinLobby(LobbyId)
LeaveLobby()
OpenInviteUI()
UpdateLobbyMetadata(UpdateRequest)
SetLobbyJoinable(bool)
StartListenMatch(MapPath, Options)
GetCurrentLobby()
GetLobbyMembers()
GetServiceState()
CancelFindLobbies()
```

All potentially asynchronous calls return an immediate acceptance/rejection result and later emit a completion event. Only one operation of a given incompatible category may be active at a time.

Required events:

```text
OnServiceStateChanged
OnLobbyCreated
OnLobbySearchCompleted
OnLobbyJoined
OnLobbyLeft
OnLobbyUpdated
OnLobbyMembersChanged
OnInviteAccepted
OnConnectionStateChanged
OnOnlineError
```

Blueprint-facing records must use project-owned IDs and enums rather than exposing raw Steamworks types.

## Lobby Data

Minimum normalized lobby record:

- Lobby ID
- Lobby owner ID and display name
- Lobby display name
- Visibility
- Current and maximum member count
- Match state
- Build compatibility ID
- Joinability
- Search metadata needed by the game

Minimum match states:

```text
Waiting
Starting
InGame
Returning
```

Only `Waiting` public lobbies are returned as joinable search results. When the host starts a match, the plugin marks the lobby non-joinable before server travel. Stale search results must fail with a normalized `MatchAlreadyStarted` or `LobbyNotJoinable` result rather than attempting gameplay admission.

`Build compatibility ID` is an explicit project-maintained online protocol version, not an automatically inferred packaged build number. Builds with the same protocol version may connect; changing replicated protocol or incompatible lobby/travel behavior requires incrementing it.

## Invitations and Public Discovery

- Public search and friend invitations are both supported.
- An accepted invitation is routed through the same join validation and join operation as a public-room selection.
- Invite acceptance does not bypass build compatibility, lobby joinability, capacity, or match-state checks.
- The game UI decides how results and errors are presented.

## Listen-server Connection

The plugin integrates Steam lobby/session information with Unreal listen-server travel. The host remains authoritative. The plugin does not implement packet relay; Unreal's configured Steam network driver and Steam networking facilities carry the connection.

The design must keep lobby membership distinct from gameplay connection state. Joining a Steam lobby is not considered successful gameplay admission until the listen-server connection succeeds.

The Steam lobby remains alive for the complete match lifecycle. Starting a match changes it to non-joinable `Starting` and then `InGame`; it is not destroyed during server travel. At match completion, the existing host and members return to the waiting map, the lobby changes through `Returning` back to `Waiting`, and public joinability is restored only after the host has completed the return transition. The plugin must not create a replacement lobby for a normal post-match return.

If the host leaves or the Steam lobby is destroyed, preserving the party is not guaranteed because host migration is outside the first version.

## Failure Behavior

Every asynchronous operation reports a normalized result containing:

- Operation type
- Success/failure
- Stable project error enum
- Optional provider diagnostic text for logs

Required error categories include service unavailable, not logged in, invalid request, operation already active, lobby not found, lobby full, incompatible build, lobby not joinable, match already started, invite rejected, connection failure, travel failure, timeout, and unknown provider failure.

Provider diagnostics are not intended for direct display to players.

## Configuration

The plugin setup will enable the required Unreal Steam online plugin(s), set Steam as the default online platform service, configure the Steam network driver with an IP fallback for development, and provide a development App ID configuration. Shipping credentials and store setup remain deployment concerns.

## Validation

- Compile Development Editor and packaged Development builds.
- Exercise two separate Steam accounts; local single-account PIE is not sufficient for final integration tests.
- Verify public create/search/join and friend invite/accept flows.
- Verify full, closed, stale, incompatible-build, host-exit, and connection-failure cases.
- Verify the lobby becomes non-joinable before server travel and cannot be joined after match start.
- Verify the game runtime module has no direct Steamworks or Online Subsystem Steam calls.
- Verify plugin public headers do not expose Steam-specific types.

## Builder Decisions

- Choose concrete Unreal async/delegate types and internal operation queue/state implementation.
- Choose the minimum automated test seam and a development fallback/mock where practical.
- Choose whether `StartListenMatch` initiates travel itself or returns a resolved travel request, while preserving the responsibility boundary above.

