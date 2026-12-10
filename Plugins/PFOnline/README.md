# PFOnline

`PFOnline`은 UI를 포함하지 않는 Steam 온라인 Runtime 플러그인이다. 게임 Runtime 모듈의 Lobby Browser와 Steam Lobby UI는 `UPFOnlineSubsystem`만 호출하며, Steam API나 Online Subsystem Steam을 직접 참조하지 않는다.

## 용어

- **Lobby Browser**: 공개 Lobby 검색, Lobby ID 입력, Lobby 생성을 제공하는 게임 UI.
- **Steam Lobby**: Lobby Owner와 Lobby Members가 모여 게임 시작을 기다리는 Steam 객체.
- **Lobby Owner**: Steam Lobby를 만들고 Listen Server를 실행하는 플레이어.
- **Lobby Member**: Steam Lobby에 참가한 플레이어.
- **Listen Server**: Lobby Owner의 PC에서 실행되는 권위 게임 서버.

## 게임 모듈에서 접근하기

게임 UI는 `UGameInstance`에서 Subsystem을 가져온다.

```cpp
#include "PFOnlineSubsystem.h"

UPFOnlineSubsystem* Online = GetGameInstance()->GetSubsystem<UPFOnlineSubsystem>();
```

Blueprint에서는 `Get Game Instance Subsystem` 노드로 `PFOnlineSubsystem`을 선택한다.

## 공개 함수

| 함수 | UI 사용 위치 | 의미 |
|---|---|---|
| `CreateLobby` | Lobby Browser | Steam Lobby 생성 |
| `FindLobbies` | Lobby Browser | 공개 Steam Lobby 검색 |
| `JoinLobbyById` | Lobby Browser | 입력한 공개 Steam Lobby ID를 검색해 참가 |
| `JoinLobby` | Lobby Browser 결과 행 | 선택한 Steam Lobby 참가 |
| `LeaveLobby` | Steam Lobby | 게임 시작 전 Lobby 퇴장 |
| `OpenInviteUI` | Steam Lobby | Steam 친구 초대 UI 표시 |
| `SetLobbyJoinable` | Lobby Owner 제어 | 신규 참가 허용 여부 변경 |
| `SetMatchState` | Lobby Owner 제어 | `Waiting`, `Starting`, `InGame`, `Returning` 상태 변경 |
| `StartListenMatch` | Lobby Owner 시작 버튼 | Lobby를 닫고 Listen Server 맵 시작 |
| `ReturnToLobby` | 게임 종료 처리 | 같은 Steam Lobby와 멤버를 유지한 채 대기 맵 복귀 |

각 비동기 함수의 반환값은 요청이 시작됐는지를 나타낸다. 실제 완료 결과는 대응 이벤트로 처리한다.

- `CancelFindLobbies`도 비동기 요청이다. 취소 완료 이벤트가 올 때까지 새 검색은 거부된다.
- `StartListenMatch`와 `ReturnToLobby`의 완료 이벤트는 ServerTravel 요청 직후가 아니라 목적지 맵이 실제로 로드된 뒤 발생한다.
- Lobby Member의 연결 성공 이벤트도 `ClientTravel` 요청 직후가 아니라 클라이언트 월드가 실제로 로드된 뒤 발생한다.
- 이동 또는 네트워크 실패가 발생하면 진행 중인 연결/호스트 이동은 실패 이벤트로 종료되고 Lobby 상태 복구를 시도한다.
- Lobby 멤버 목록은 Steam Lobby의 실제 멤버 목록을 기준으로 갱신된다.

## 주요 이벤트

- `OnLobbyCreated`
- `OnLobbySearchCompleted`
- `OnLobbyJoined`
- `OnLobbyLeft`
- `OnLobbyMembersChanged`
- `OnInviteAccepted`
- `OnConnectionStateChanged`
- `OnOnlineError`

UI는 `EPFOnlineError`를 플레이어용 현지화 문구로 변환한다. `ProviderDiagnostic`은 로그용이며 그대로 화면에 표시하지 않는다.

## 상태 흐름

```text
Lobby Browser
  → Steam Lobby(Waiting)
  → Starting
  → Lobby Owner Listen Server / Lobby Members ClientTravel
  → InGame
  → Returning
  → 같은 Steam Lobby(Waiting)
```

`Starting` 이후에는 신규 Lobby 참가가 차단된다. 정상적인 매치 종료에서는 Steam Lobby를 파괴하거나 새로 만들지 않는다.

## Lobby ID 입력 제한

UE 5.8의 Online Subsystem Steam `FindSessionById`는 실제 Steam Lobby 조회를 구현하지 않는다. 현재 `JoinLobbyById`는 공개 Lobby 검색 결과에서 입력한 Steam Lobby ID를 정확히 매칭한다. Friends-only 및 Invite-only Lobby는 Steam 초대로 참가한다.

## 개발과 출시

- 개발 App ID는 Steam Spacewar의 `480`이다.
- 출시 전 `SteamDevAppId`와 Steamworks 설정을 실제 게임 App ID로 교체한다.
- Listen Server 전송은 `SteamSockets` NetDriver와 Steam relay networking을 사용한다.
- Shipping 빌드에서는 Target 설정의 `UE_PROJECT_STEAMSHIPPINGID`도 실제 App ID로 설정한다.
- Steam Client가 실행되고 로그인된 환경에서 패키지 빌드를 시험한다.
- 한 Steam 계정으로 같은 컴퓨터에서 실행한 PIE만으로 최종 검증하지 않는다.
