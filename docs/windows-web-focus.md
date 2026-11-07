# Windows 웹 포커스 차단 조사 — 2026-11-07

Chrome에서 이미 열려 있던 다모앙 자유게시판(`https://damoang.net/free`)을 대상으로 조사했다. 탭 이동·본문 클릭 없이 창만 활성화한 상태에서 웹 단축키 활성화가 `hidden-node`로 거부됐다. 재빌드 전 실행본에서도 같은 상태가 기록됐다.

기존 `focusPath=["document web"]`는 거부된 노드를 포함하지 않아 정확한 원인을 구분할 수 없었다. Windows 웹 포커스 거부 결과의 `diagnostics`에 검사 깊이·역할·ControlType·IsEnabled·IsOffscreen·물리 좌표·노드/포커스/문서 RuntimeId를 추가했다. 기존 워커의 결과 로그가 이를 기록한다. 노드 이름·URL·편집기 텍스트는 수집하지 않는다.

2026-11-07 08:03:00~01 UTC 측정 결과:

- 포커스와 문서는 같은 노드였고, 문서 자체의 활성·표시 검사는 통과했다.
- 바로 위 조상(depth=1)은 UIA Pane(ControlType=50033)이었다.
- 이 Pane은 `enabled=false`, `offscreen=false`, 물리 좌표 `[0,0,1760,1217]`을 보고했다.
- 기존 코드는 모든 조상의 `!enabled`를 문서 숨김과 같은 `hidden-node`로 거부했다.

Windows 어댑터에서 활성 문서 위의 Pane에 한해, 공통 `webHintLayout` 정책상 스크롤 경계가 아닌 레이아웃 호스트이면 `IsEnabled=false`만으로 거부하지 않도록 수정했다. 포커스/문서 자체의 비활성, 화면 밖 문서·조상, 실제 스크롤 경계와 비활성 Window의 거부 조건은 유지한다. 문서 URL, 편집 가능한 포커스, 활성 창까지의 연결, viewport 및 실제 UIA hit point 검증도 그대로 수행한다.

08:03:48 UTC 수정 실행본에서는 본문 클릭·탭 이동 없이 같은 창과 탭이 `body`로 분류됐다. 원인이 된 Windows UIA 활성 상태 해석만 수정했다. macOS는 AXHidden, Linux는 AT-SPI의 VISIBLE/SHOWING/DEFUNCT로 판정하며 이 `IsEnabled` 경로를 쓰지 않는 것을 코드로 확인했다. macOS/Linux 실기 빌드·검증은 수행하지 않았다.

Windows Release 빌드와 자동 테스트 18개가 통과했다. 실행본은 `run.ps1 -Test`로 교체했고, Explorer 바로가기로 시작한 프로세스가 빌드 호출 종료 후 유지되는지와 실행 EXE의 SHA-256 일치를 확인했다. 물리 F/D 키에 의한 최종 스크롤 확인은 별도로 구분한다. `desk`의 합성 키 입력은 일반 실행본에서 의도적으로 무시하므로 물리 입력 성공의 근거로 사용하지 않는다.
