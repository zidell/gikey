# Windows 로컬 검증 · 2026-10-30

Windows 11 25H2, 2560×1440·100% 배율, MSVC 19.44, Qt 6.10.1 x64 Release에서 확인했다. 기존 `~/Sites/gikey` 클론을 `origin/main`의 `26aa9f9`까지 fast-forward한 뒤 작업했다. GitHub Actions는 실행하지 않았다.

## 수정과 자동 검사

- 한글 IME의 `VK_HANGUL`(0x15) 비동기 모드 상태 때문에 `otherHeld=true`가 되어 Ctrl 두 번 탭이 거부되는 문제를 수정했다. IME 모드 가상 키는 비동기 누름 판정에서 제외하고 실제 keydown은 계속 추적한다. 회귀 검사에 한글/IME 상태와 실제 Shift·문자·Hanja 누름의 구분을 넣었다.
- UIA ListItem/TreeItem/DataItem·Slider·SplitButton 역할과 실제 동작 능력을 반영했다. 설정 사이드바·탐색기 항목을 포함하고, 일반 구조용 컨테이너를 버튼으로 만들지 않는다. ScrollPattern의 존재만으로 스크롤 후보를 만들지 않고 실제 수평/수직 스크롤 가능 여부를 확인한다. Chromium/Gecko 웹 문서는 별도의 휠 영역으로 제공한다.
- 탭 제목의 메모리 사용량·로딩 표시가 바뀌어도 같은 runtime ID·타입·위치의 탭을 재검증할 수 있도록 공통 `matchesTargetLabel` 규칙을 적용했다.
- Windows 웹 자동 탐색 어댑터를 연결했다. UIA GetFocusedElement와 문서 ancestry, 문서 URL, TextPattern의 IsReadOnly, viewport와 hit 위치를 확인한다. TextEditPattern의 존재만으로 일반 웹 문서를 편집기로 판정하지 않는다. 클릭·단축키·재전달·휠은 UIA 액션 호출 없이 SendInput으로 보낸다. 공유 ScrollPolicy를 그대로 사용한다.
- Windows 마우스 설정에서 **아래로 동작 시 위로 스크롤**이 선택된 것을 화면으로 확인했다. `HKCU\Control Panel\Mouse\ReverseMouseWheelDirection=1`을 읽어 전송 휠의 부호를 보정했다. 시스템 설정은 변경하지 않았다. 표준/자연 스크롤 양방향 회귀 검사를 추가했다.
- `run.ps1 -QtRoot ... -Test`로 빌드·자동 검사·배포·정상 교체를 한 번에 수행한다. 실행본은 `%LOCALAPPDATA%\gikey\local-run\gikey.exe`, 소스 설정은 `~/Sites/gikey/config.toml`이다. 빌드 폴더와 실행 폴더를 분리하고 새 앱 시작 뒤 셸 명령이 반환되도록 했다.
- CTest **12/12 통과**: web-input / web / decoration / terminal / logging / core / instance / worker / input / coordinate / overlay / settings. 기존 web-input 검사를 Windows에서도 빌드·실행하도록 포함했다.
- 의도적으로 실패하는 cmake 명령을 주입한 스크립트 실행이 실패하고, 실행 중인 앱과 worker PID 집합은 그대로 유지되는 것을 확인했다.

## 실제 앱 화면 검사

모든 조작은 desk의 보이는 커서·키보드와 화면 캡처로 수행했다. 접근성 조회와 클릭 전 재검증 시간은 앱 로그로 교차 확인했다. 일반 권한 창에서 진행했으며 별도 권한 승인이나 관리자 승격은 필요하지 않았다.

| 설치된 앱 | 확인한 결과 |
|---|---|
| 메모장 | 한글 입력기 상태에서도 Ctrl 두 번 탭으로 22개 후보 표시, 힌트 SG 선택으로 사용자 아바타 팝오버 열림. 원래 문서를 편집하지 않고 새 빈 탭을 사용했다. 조회부터 표시까지 50ms. |
| Windows 설정 | 사이드바 ListItem에 힌트가 표시되고 AX 선택으로 홈으로 이동. 초기 디스플레이 화면은 24개 후보·62ms. 값이나 스위치는 변경하지 않았다. |
| 파일 탐색기 | 홈의 다운로드 항목을 SR 힌트로 한 번 클릭해 선택됨. 하단 상태 표시의 선택 1개 확인. 탐색 트리와 파일 ListItem 후보 표시, 43개 후보·137ms. 파일을 열거나 삭제하지 않았다. |
| 계산기 | SD 힌트로 숫자 7을 한 번 클릭, 표시값 7을 화면 이미지로 확인. 비활성 메모리 버튼에는 힌트가 표시되지 않음. |
| Edge | 로컬 web-hints fixture의 사용자 정의 버튼을 SG로 선택해 `PASS: custom` 표시. iframe·Shadow DOM·빈 부모 밖의 자식 후보를 확인. 문서 전체만 hit하는 가려진 버튼을 보수적으로 제외. 본문 R 새로고침, W/E 탭 이동, X 테스트 탭 닫기, T 복원, Q 뒤로 가기 확인. |
| Chrome | 로컬 AJAX fixture의 SC 힌트로 댓글 더보기 클릭. 기존 버튼이 사라지고 비편집 그룹으로 포커스가 옮겨간 뒤 F로 0→700→1400px 이동, `Site F/D keys: 0` 유지. 포커스가 화면 밖에 남아도 다음 명령을 처리했다. |

Edge의 held-scroll fixture에서 웹 자동 모드 F 한 번으로 7900→8600, D 한 번으로 8600→7900 이동했다. 휠은 여러 작은 이벤트로 전달되고 `LEAKED F/D: 0`을 유지했다. 파란 SW 문서 영역을 선택한 일반 스크롤 모드에서도 F로 8000→8700 이동하고 D로 복귀했다. 영역 선택 자체는 클릭하거나 스크롤하지 않았다. Esc로 해당 모드를 취소했다.

Edge AJAX fixture의 입력칸에서는 F/D/Q/X/W/E/T/R을 실제 키로 연속 입력해 문자열이 표시되고 탭 닫기·이동·새로고침이 발생하지 않는 것을 확인했다. 주소창에 로컬 fixture 경로를 입력하는 동안에도 자동 웹 명령이 실행되지 않았다.

별도 `windows-web-input.html`에서 Chrome의 일반 input·textarea·contenteditable 각각에 F/D/Q/X/W/E/T/R 8개 키를 실제 입력해 세 필드 모두 문자열이 보존되고 탭 명령이 실행되지 않는 것을 확인했다. 본문 명령 누출 수와 페이지 스크롤 값은 모두 0이었다. AJAX fixture의 키 누출 계측도 Caps Lock에 관계없이 대소문자를 모두 세도록 보완했다. TextPattern이 레이아웃 부모의 편집·비편집 텍스트를 함께 보고하는 mixed 값은 편집기 증거로 사용하지 않는다.

## 검증 방법과 한계

- 자동 GUI 입력은 기본적으로 제외되는 합성 입력이다. 이 검사에서만 Gikey 프로세스에 `GIKEY_TEST_INPUT_MARKER=4445534B`를 넣어 desk의 이벤트 표식만 허용했다. 표식이 다른 합성 키는 기존처럼 취소·통과하며, 일반 실행에는 이 환경변수를 넣지 않는다. UIPI·보안 데스크톱 제한은 변경하지 않았다.
- 메모장·설정·탐색기·계산기·Edge 초기 검사는 기본 탭 간격 400ms에서 수행했다. Chrome의 desk 대상 검사가 Ctrl 탭 사이에 약 470ms를 사용해, 후반 GUI 검사는 별도의 캐시 설정에서만 1000ms로 늘렸다. 저장소 설정의 400ms·220ms는 변경하지 않았으며 최종 실행도 원래 설정을 사용한다. 이는 물리 키 입력의 속도 측정이 아니다.
- desk는 WindowsTerminal·PowerShell·conhost 등 모든 터미널 창에 입력을 거부한다. 새 Windows Terminal/기본 콘솔 창까지 확인했지만 이 제한을 우회하지 않았고, 터미널의 클릭·스크롤 전체 흐름을 통과한 것으로 기록하지 않는다. `terminal` 자동 검사는 공통 viewport/프레임 정책 검사다.
- 125/150/200%·혼합 배율·음수 모니터 원점은 자동 좌표 검사만 통과했으며 실제 모니터 구성에서는 검사하지 않았다. 이번 기기 실기는 100% 단일 화면이다.
- 물리 키의 장시간 누름·장치 분리·Caps Lock→Esc 리매핑, 관리자 앱·UAC·잠금·원격 세션, Firefox·내장 WebView의 실제 조작과 다음 로그인 자동 실행은 실기 통과로 주장하지 않는다. 편집기/장시간 누름의 공통 입력 상태 머신 검사는 자동 테스트에 포함된다.
- UIA가 버튼 대신 문서 전체만 hit 결과로 반환하는 경우에는 유효한 버튼도 누락될 수 있다. 이 경우 Backspace 좌표 선택이 필요하다. 웹 자동 모드의 문서 중앙/가장자리 검증은 별도 경로다.
- macOS/Linux 네이티브 실행은 이 Windows 작업에서 검사하지 않았다. Windows 어댑터와 빌드 스크립트를 수정했고, 공통 웹 발견 함수의 Windows 차단 조건을 제거했으며 기존 macOS/Linux 조건은 유지했다.
