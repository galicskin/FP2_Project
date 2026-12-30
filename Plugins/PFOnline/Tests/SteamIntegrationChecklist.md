# Steam Integration Checklist

두 개의 Windows 환경과 서로 다른 Steam 계정으로 패키지 Development 빌드를 실행한다. 각 항목에 날짜, 빌드 커밋, 계정 역할, 결과 및 실패 로그 경로를 기록한다.

| 상태 | 항목 | 기대 결과 |
|---|---|---|
| 미실행 | 공개 Lobby 생성 | Lobby Owner가 생성하고 Lobby ID와 멤버 1명이 표시된다. |
| 미실행 | 공개 Lobby 검색 | 다른 계정의 Lobby Browser에 호환되는 `Waiting` Lobby가 표시된다. |
| 미실행 | 공개 Lobby 선택 참가 | Lobby Member가 선택한 Lobby에 들어가 양쪽 멤버 목록이 갱신된다. |
| 미실행 | Lobby ID 입력 참가 | 공개 Lobby ID를 입력하면 같은 Lobby에 참가한다. |
| 미실행 | 잘못된 Lobby ID | provider 호출 없이 `InvalidRequest`가 반환된다. |
| 미실행 | 친구 초대와 수락 | Steam 초대를 수락한 계정이 같은 Lobby에 참가한다. |
| 미실행 | 시작 전 퇴장 | Lobby Member가 나가고 Lobby Browser에서 다시 검색할 수 있다. |
| 미실행 | 게임 시작 참가 차단 | 상태가 `Starting`이 되기 전에 Lobby가 닫히며 신규 참가가 거절된다. |
| 미실행 | Listen Server 연결 | Lobby Owner가 Listen Server를 열고 기존 Lobby Members가 게임 맵으로 이동한다. |
| 미실행 | 로봇 시험 선택 | 방장을 포함해 두 명일 때만 방장의 로봇 2인 시작 버튼이 활성화된다. 기존 게임 시작은 큐브 맵으로 이동한다. |
| 미실행 | 로봇 협동 | 방장이 Space를 누른 채 왼쪽 무릎을 굽히고 참가자가 S로 밀면 양쪽에서 오른발로 지지하고 같은 로봇이 전진한다. Tab으로 담당을 바꿀 수 없고 V는 각자 시점만 바꾼다. |
| 미실행 | 팔과 손 분담 | 방장이 우클릭을 유지하고 참가자가 좌클릭을 유지하면 양쪽 화면에서 왼팔만 굽혀지고 오른손만 닫힌다. 각각 놓으면 왼팔과 오른손이 펴진다. 역할을 바꿔 반복한다. |
| 미실행 | 패드 접촉 | 시작 위치에서 팔을 뻗고 Up 70°, Out 25° 부근에서 좌클릭하면 담당 쪽 패드가 양쪽 화면에서 반응한다. 손을 놓거나 대상을 벗어나면 해제된다. |
| 미실행 | 매치 종료 후 Lobby 유지 | 동일한 Lobby ID, Lobby Owner, Lobby Members가 유지된 채 `Waiting`으로 복귀한다. |
| 미실행 | 오래된 검색 결과 참가 | 시작된 Lobby 참가는 `MatchAlreadyStarted` 또는 `LobbyNotJoinable`로 실패한다. |
| 미실행 | 가득 찬 Lobby | 최대 인원 Lobby 참가는 `LobbyFull`로 실패한다. |
| 미실행 | 프로토콜 불일치 | 다른 프로토콜 버전 Lobby는 검색/참가에서 제외된다. |
| 미실행 | Lobby Owner 종료 | Lobby가 더 이상 정상 Lobby로 유지되지 않으며 Member에게 연결 오류가 전달된다. |
| 미실행 | 연결 실패 | 잘못된/중단된 Listen Server 연결이 `ConnectionFailure` 또는 `TravelFailure`로 전달된다. |

## 기록

- 빌드 커밋:
- Steam App ID:
- 실행 날짜:
- Lobby Owner 환경:
- Lobby Member 환경:
- 결과 요약:
- 실패 로그:
