# Steam Online Module Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a UI-free `PFOnline` runtime plugin that lets the game module create, discover, join, invite into, and retain Steam Lobbies while using the Lobby Owner as the listen-server host.

**Architecture:** `UPFOnlineSubsystem`, a `UGameInstanceSubsystem`, is the sole public service consumed by game UI. A private Online Subsystem Steam adapter maps project-owned Blueprint types to `IOnlineSession`, `IOnlineExternalUI`, and `SteamNetDriver`; Steam Lobby membership persists across match travel and returns to `Waiting` after a match.

**Tech Stack:** Unreal Engine 5.8.2, C++20, Online Subsystem Steam, OnlineSubsystemUtils, SteamNetDriver, Unreal Automation Tests

**Spec:** `docs/superpowers/specs/2026-12-09-steam-online-module-design.md`

## Global Constraints

- Windows PC and Steam are the only initial targets.
- Use an authoritative listen server owned by the Steam Lobby Owner; do not add dedicated-server behavior.
- Public headers expose no Steamworks types and the game module makes no direct Steam API calls.
- The plugin contains no UMG, localized strings, robot physics, role assignment, pause policy, or reconnect policy.
- Support Steam Lobby ID lookup, public Lobby discovery, Steam invitations, and retention of the same Lobby and members after a match.
- Prevent new Lobby members after the match enters `Starting`; keep the Lobby alive through `InGame` and `Returning`.
- Use Online Subsystem Steam Session/External UI interfaces and `OnlineSubsystemSteam.SteamNetDriver` with `IpNetDriver` fallback.

## Review Focus

- A stale public-search result must fail as `LobbyNotJoinable` or `MatchAlreadyStarted`, never travel into the match.
- An invalid, empty, or non-Steam Lobby ID must fail without starting an Online Subsystem request.
- Duplicate async operations must fail immediately as `OperationAlreadyActive` and must not overwrite delegate handles.
- Host travel failure must restore a coherent `Waiting` Lobby state or report an error without advertising an active match.
- Lobby/session delegates must be cleared during subsystem deinitialization and after every completion path.

---

### Task 1: Plugin scaffold and provider-neutral data contract

**Files:**
- Create: `Plugins/PFOnline/PFOnline.uplugin`
- Create: `Plugins/PFOnline/Source/PFOnline/PFOnline.Build.cs`
- Create: `Plugins/PFOnline/Source/PFOnline/Public/PFOnlineTypes.h`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineModule.cpp`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/Tests/PFOnlineTypesTests.cpp`
- Modify: `PF2_Project.uproject`

**Interfaces:**
- Produces: `EPFOnlineServiceState`, `EPFLobbyVisibility`, `EPFLobbyMatchState`, `EPFOnlineOperation`, `EPFOnlineError`, `FPFLobbyId`, `FPFUserId`, `FPFLobbyCreateRequest`, `FPFLobbySearchRequest`, `FPFLobbySummary`, `FPFOnlineResult`.
- `FPFLobbyId::TryParseSteamLobbyId(const FString&, FPFLobbyId&)` accepts a nonzero unsigned 64-bit decimal value and rejects all other input.
- `FPFOnlineResult` contains operation, success, stable error enum, and provider diagnostic text.

- [ ] **Step 1: Write failing type tests**
  Add automation tests named `PFOnline.Types.ValidSteamLobbyId`, `PFOnline.Types.InvalidSteamLobbyId`, and `PFOnline.Types.DefaultResult`. Assert that `"109775241012345678"` parses, empty/nonnumeric/zero/overflow values fail, and a default result is unsuccessful with `UnknownProviderFailure`.

- [ ] **Step 2: Run the tests and verify the plugin/types are missing**
  Run `D:\work\Unreal5E\UE_5.8\Engine\Build\BatchFiles\Build.bat PF2_ProjectEditor Win64 Development -Project="E:\UnrealProject\PF2_Project\PF2_Project.uproject" -WaitMutex -NoHotReloadFromIDE`.
  Expected: FAIL because the plugin and types are not implemented.

- [ ] **Step 3: Create the runtime plugin and data types**
  Add `PFOnline` as a Runtime module. Public dependencies are `Core`, `CoreUObject`, and `Engine`; keep `OnlineSubsystem`, `OnlineSubsystemUtils`, and `OnlineSubsystemSteam` private. Implement the exact types and parser above with Blueprint-visible enums/structs where consumed by UI.

- [ ] **Step 4: Enable `PFOnline` and `OnlineSubsystemSteam` in the project descriptor**
  Add both plugin entries to `PF2_Project.uproject` without changing existing editor-plugin settings.

- [ ] **Step 5: Build and run the type tests**
  Build with the command from Step 2, then run `D:\work\Unreal5E\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe "E:\UnrealProject\PF2_Project\PF2_Project.uproject" -ExecCmds="Automation RunTests PFOnline.Types;Quit" -unattended -nop4 -NullRHI -log`.
  Expected: build succeeds and all `PFOnline.Types` tests pass.

- [ ] **Step 6: Commit**
  Commit the plugin scaffold, types, descriptor change, and tests as `feat: scaffold PFOnline runtime plugin`.

### Task 2: Public GameInstance subsystem and deterministic operation state

**Files:**
- Create: `Plugins/PFOnline/Source/PFOnline/Public/PFOnlineSubsystem.h`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSubsystem.cpp`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineProvider.h`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/Tests/PFOnlineSubsystemTests.cpp`

**Interfaces:**
- Consumes: all Task 1 public types.
- Produces: `UPFOnlineSubsystem` with Blueprint-callable `CreateLobby`, `FindLobbies`, `JoinLobbyById`, `JoinLobby`, `LeaveLobby`, `OpenInviteUI`, `SetLobbyJoinable`, `SetMatchState`, `StartListenMatch`, `ReturnToLobby`, `CancelFindLobbies`, and read-only state/member accessors.
- Produces: dynamic multicast events `OnServiceStateChanged`, `OnLobbyCreated`, `OnLobbySearchCompleted`, `OnLobbyJoined`, `OnLobbyLeft`, `OnLobbyMembersChanged`, `OnInviteAccepted`, `OnConnectionStateChanged`, and `OnOnlineError`.
- Private `IPFOnlineProvider` owns provider calls; the subsystem owns operation admission and public event normalization.

- [ ] **Step 1: Write failing subsystem state tests**
  With a fake `IPFOnlineProvider`, test initialization state, rejection of two simultaneous searches, rejection of join while leave is active, invalid ID rejection before provider invocation, and delegate-safe deinitialization.

- [ ] **Step 2: Run `PFOnline.Subsystem` tests and verify failure**
  Use the editor automation command from Task 1 with `Automation RunTests PFOnline.Subsystem;Quit`.
  Expected: FAIL because the subsystem/provider boundary is absent.

- [ ] **Step 3: Implement the subsystem public contract and provider seam**
  Implement `UGameInstanceSubsystem::Initialize`/`Deinitialize`, deterministic operation guards, immediate acceptance results, completion broadcasts, cached Lobby/member snapshots, and cleanup. Do not reference UMG or game-module classes.

- [ ] **Step 4: Run subsystem and type tests**
  Run `Automation RunTests PFOnline.Types+PFOnline.Subsystem;Quit` after building.
  Expected: all tests pass; fake-provider call counts prove rejected operations did not reach the provider.

- [ ] **Step 5: Commit**
  Commit as `feat: add PFOnline game instance subsystem`.

### Task 3: Steam Lobby create, discovery, direct-ID lookup, join, and leave

**Files:**
- Create: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSteamProvider.h`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSteamProvider.cpp`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/Tests/PFOnlineSessionMappingTests.cpp`
- Modify: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSubsystem.cpp`

**Interfaces:**
- Consumes: `IPFOnlineProvider` and Task 1 request/result types.
- Produces: Online Subsystem Steam implementation using named session `PFGameLobby`.
- Direct ID flow: parse `FPFLobbyId`, create the Steam unique session ID, call `IOnlineSession::FindSessionById`, validate returned metadata, then call `JoinSession`.
- Public search flow: `FindSessions` with presence/Lobby search enabled and project protocol metadata; map valid results to `FPFLobbySummary`.

- [ ] **Step 1: Write failing metadata-mapping tests**
  Test visibility/search flags, maximum member count, `Waiting` filtering, protocol-version mismatch, full Lobby rejection, stale `Starting`/`InGame` rejection, and normalized search-result mapping.

- [ ] **Step 2: Run mapping tests and verify failure**
  Run `Automation RunTests PFOnline.SessionMapping;Quit`.
  Expected: FAIL because the Steam provider and metadata mapping do not exist.

- [ ] **Step 3: Implement create and update operations**
  Use `IOnlineSession::CreateSession`/`UpdateSession` with presence and Lobby-backed session settings, advertise public Lobbies, and store display name, protocol version, match state, and joinability as session settings.

- [ ] **Step 4: Implement public discovery and direct-ID lookup**
  Implement `FindSessions` and UE 5.8 `FindSessionById`; validate capacity, protocol, joinability, and `Waiting` state before exposing or joining results.

- [ ] **Step 5: Implement join and leave**
  Bind/clear completion delegates on all paths, use `JoinSession`, resolve the connect string only after successful join, and destroy the local named session on leave without destroying a remote host's Lobby.

- [ ] **Step 6: Build and run `PFOnline.Types`, `PFOnline.Subsystem`, and `PFOnline.SessionMapping`**
  Expected: build succeeds and all offline automation tests pass without a Steam login.

- [ ] **Step 7: Commit**
  Commit as `feat: implement Steam Lobby lifecycle`.

### Task 4: Steam invitations and listen-server travel

**Files:**
- Modify: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSteamProvider.h`
- Modify: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSteamProvider.cpp`
- Modify: `Plugins/PFOnline/Source/PFOnline/Private/PFOnlineSubsystem.cpp`
- Create: `Plugins/PFOnline/Source/PFOnline/Private/Tests/PFOnlineTravelTests.cpp`

**Interfaces:**
- Consumes: named session `PFGameLobby`, Lobby state operations, and resolved connect strings from Task 3.
- Produces: `OpenInviteUI` via `IOnlineExternalUI::ShowInviteUI`, accepted-invite routing through the same validation/join path, host `StartListenMatch(MapPath, Options)`, member client travel, and `ReturnToLobby(MapPath)` while retaining the Steam Lobby.

- [ ] **Step 1: Write failing travel-state tests**
  With fake provider/travel delegates, assert `Waiting → Starting → InGame`, no joinability during/after `Starting`, travel failure recovery to `Waiting`, `InGame → Returning → Waiting`, and preservation of the same `FPFLobbyId` across return.

- [ ] **Step 2: Run `PFOnline.Travel` and verify failure**
  Expected: FAIL because invitation/travel orchestration is absent.

- [ ] **Step 3: Implement invitation handling**
  Open Steam's invitation UI for `PFGameLobby`; bind accepted session invites once; pass accepted results through capacity, protocol, joinability, and state validation before joining.

- [ ] **Step 4: Implement host and member travel orchestration**
  Before host server travel, update the Lobby to non-joinable `Starting`; open the requested map with listen options; mark `InGame` only after travel succeeds. Members use the resolved session connect string. Normalize travel failures.

- [ ] **Step 5: Implement return to the retained Lobby**
  Transition `InGame → Returning`, travel the existing members to the waiting map without destroying `PFGameLobby`, and restore `Waiting` plus public joinability only after the host return completes.

- [ ] **Step 6: Build and run all `PFOnline` automation tests**
  Run `Automation RunTests PFOnline;Quit`.
  Expected: all offline tests pass.

- [ ] **Step 7: Commit**
  Commit as `feat: add Steam invites and listen travel`.

### Task 5: Steam project configuration and two-account integration verification

**Files:**
- Modify: `Config/DefaultEngine.ini`
- Create: `Plugins/PFOnline/README.md`
- Create: `Plugins/PFOnline/Tests/SteamIntegrationChecklist.md`

**Interfaces:**
- Consumes: completed `PFOnline` runtime plugin.
- Produces: Steam default platform service, `SteamNetDriver` with `IpNetDriver` fallback, development App ID, setup/usage documentation, and repeatable manual integration checks.

- [ ] **Step 1: Add Steam configuration**
  Configure `[OnlineSubsystem] DefaultPlatformService=Steam`, enable `[OnlineSubsystemSteam]` with development App ID `480`, initialize server-on-client for sessions, and add the documented `GameNetDriver`/`SteamNetConnection` entries without disturbing renderer settings.

- [ ] **Step 2: Document the game-module call surface**
  In `README.md`, show how Blueprint/C++ UI obtains `UPFOnlineSubsystem`, invokes each operation, subscribes to results, and avoids direct Steam dependencies. Use Steam terms: Lobby Browser, Steam Lobby, Lobby Owner, Lobby Member, Listen Server.

- [ ] **Step 3: Document two-account integration cases**
  Include create public Lobby, public search/join, exact Lobby ID join, invite/accept, pre-match leave, close-on-start, retained Lobby after match, stale result, full Lobby, incompatible protocol, host exit, and connection failure.

- [ ] **Step 4: Build Development Editor**
  Run the Task 1 build command.
  Expected: exit code 0 with `PFOnline` and `PF2_Project` compiled.

- [ ] **Step 5: Run all offline automation tests**
  Run `Automation RunTests PFOnline;Quit`.
  Expected: all tests pass with no delegate leak or ensure/error in the log.

- [ ] **Step 6: Package a Windows Development build**
  Run `D:\work\Unreal5E\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project="E:\UnrealProject\PF2_Project\PF2_Project.uproject" -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="E:\UnrealProject\PF2_Project\Saved\PFOnlinePackage"`.
  Expected: package succeeds and includes Online Subsystem Steam dependencies.

- [ ] **Step 7: Execute the two-account checklist**
  Run two packaged clients under separate Steam accounts on separate Windows user/machine environments. Record each case as pass/fail and attach relevant logs for failures.

- [ ] **Step 8: Commit**
  Commit configuration and documentation as `docs: configure and verify PFOnline Steam integration`.

