# 웹 입력과 자동완성의 포커스 보호

2026-11-17: 네이버 메일의 메일쓰기 ‘받는사람’에서 영문 주소를 타이핑하는 중
탭이 바뀌었다는 보고를 조사했다.
처음에는 이 칸이 접근성 입력칸으로 확인됐고 시험한 W/E/T/X도 그대로 들어갔다.
추가 시험에서 자동완성 후보가 뜬 뒤 E를 누르자 실제로 다음 탭으로 전환됐다.
그때 포커스 경로는 `AXStaticText → AXList → AXGroup … → AXWebArea`였고,
기존 검증은 이를 `safe=true`인 본문으로 허용했다.

## 자동완성 목록의 키보드 입력

선택 목록(`list box`)은 옵션 텍스트에 접근성 포커스를 두고도 타이핑·검색 키를
직접 처리한다. 공통 입력 분류에서 이를 입력 영역으로 취급해 원본 키를 전달한다.
macOS에서 `AXList`는 읽기 목록과 선택 목록에 공통으로 쓰인다. 일반 읽기 목록의
`AXContentList`·`AXDefinitionList` subrole을 구별하고 나머지는 선택 목록으로 매핑한다.
Windows는 UIA List에 Selection 패턴이 있는 경우 선택 목록으로 분류한다.
Linux는 기존부터 AT-SPI `list box`를 본문에서 제외했으며, 이제 같은 공통
입력 분류에서 처리한다. 일반 읽기 목록의 웹 탐색은 유지한다.

## macOS 원본 이벤트 재전달

실제 화면 시험에서 E 한 번의 down/up이 수백 번 보류·재검증되는 현상을
확인했다. 첫 입력과 반복된 입력 모두 원래 이벤트 소스 PID·state·표식을
유지했다. 접근성 판정은 매번 `AXTextArea`, `textInput=true`로 정상적이었다.
복사본 이벤트에 Gikey 표식만 설정한 기존 재전달은 원래 이벤트 소스를 유지했다.
따라서 이벤트를 재전달할 때 Gikey의 재사용 private source에 다시 연결하고,
이벤트와 source 양쪽에 Gikey 표식을 설정한다. 키 코드·Unicode·수정키·repeat·
down/up·timestamp는 보존한다. 이 보존과 source 재연결을 native 회귀 테스트로 검사한다.
반복 재검증과 별개로, 위 자동완성 목록의 본문 오분류에서 실제 탭 전환을 재현했다.

macOS의 웹 포커스 검증은 포커스에서 창까지 부모를 따라가며 입력 역할과
`AXEditable` boolean을 검사했으나, `AXEditableAncestor` 참조는 검사하지 않았다.
Chromium은 편집 가능한 하위 요소에 이 참조를 제공한다. 입력 역할이 아닌
그룹이나 서식 있는 텍스트도 이 참조가 있으면 입력으로 분류하도록 보완했다.
참조의 존재와 AXUIElement 타입만 확인하고 편집 내용은 읽지 않는다.
일반 그룹에도 설정 가능한 `AXValue`가 있으므로 그 속성은 판정에 사용하지 않는다.

근거: [Chromium의 AXEditableAncestor 구현과 속성 노출 조건](https://github.com/chromium/chromium/blob/main/ui/accessibility/platform/ax_platform_node_cocoa.mm).

선택 목록의 입력 보호는 공통 정책이며, 이벤트 source 재연결과 editable 참조 처리는
macOS 전용이다. Linux는 부모 경로의 AT-SPI `EDITABLE` 상태도 검사하며,
Windows는 Edit/Value와 Text 패턴의 읽기 전용 속성도 검사한다. 두 OS는 코드로 확인했으며
이번 작업 환경에서 빌드하거나 실행하지 않았다.

수동 재현 페이지 `tests/fixtures/on-demand-web-input.html`에 textbox 역할 없는
중첩 `contenteditable` 편집기와 `plaintext-only` 편집기를 추가했다.
굵은 글씨·링크·중첩 그룹에서 W/E/T/X, 한글 조합을 입력하고 탭 전환이나
명령 실행 없이 입력되는지 확인한다. 본문에서는 기존 웹 단축키가 동작해야 한다.

`web.action`에 실제 접근성 분류(`safe`, `textInput`, `reason`), 역할 경로와
검증 시간을 기록한다. 입력 문자열이나 수신자 주소는 기록하지 않는다.
원인 확인에 사용한 `web.native_retained` 임시 계측은 제거했다.

## 검증

- macOS Release 빌드·Developer ID 서명·서명 검증 성공.
- CTest 전체 19개 통과. source 재연결 후 원본 키 payload 보존과 선택 목록/읽기 목록 구분을 포함한다.
- LaunchServices로 실제 사용 경로 `~/Library/Caches/gikey/local-run/gikey.app`을 교체·재실행하고, 호출 셸 종료 후 독립 프로세스 생존을 확인했다.
- 네이버 자동완성 후보에서 E가 다음 탭으로 전환되는 수정 전 현상을 직접 재현했다.
- source 재연결 수정 후 일반 입력칸의 E는 검증 한 번으로 끝나며 재전달 반복이 사라졌다.
