# Windows 로컬 검증 · 2026-10-30

> 2026-11-29부터 Deskflow 입력을 실제 사용자 키로 처리한다. 아래의 `GIKEY_TEST_INPUT_MARKER` 제한은 이 날짜의 과거 검증 조건이며 현재 실행본에는 적용되지 않는다. Gikey 자체 재전달 표식만 훅 재진입을 막는다.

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

## 2026-10-30 반복 사용과 워커 수명 감사

`3dc0455`의 Windows Release 실행 파일에 대해 실제 UIA 워커를 재사용하며 10,000회 반복했다. 매회 별도 테스트 프로세스의 보이는 Win32 버튼 12개를 수집하고, 대상 하나를 재검증하고, 비웹 창의 웹 문맥을 조회하고, 잘못된 창 요청의 오류 응답을 처리하고, 힌트를 렌더링·해제했다. 입력을 보내거나 다른 앱의 접근성 트리를 읽지 않았다. 테스트 창 활성화에는 desk를 사용했다.

| 지표 | 첫 요청 | 1,000회 | 10,000회 |
|---|---:|---:|---:|
| UIA 워커 private bytes | 4,792,320 | 5,541,888 | 5,902,336 |
| UIA 워커 핸들 | 306 | 305 | 300 |
| UIA 워커 스레드 | 12 | 11 | 10 |
| UIA 워커 GDI / USER 객체 | 0 / 3 | 0 / 3 | 0 / 3 |
| 진단 제어부 private bytes | 31,281,152 | 30,298,112 | 30,851,072 |
| 진단 제어부 핸들 | 897 | 900 | 894 |

진단 제어부는 QProcess와 실제 Overlay를 사용하는 별도 실행 파일이며 트레이 App 전체의 메모리 측정값은 아니다. 워커는 초기 할당 이후 1,000→10,000회 구간에서 약 0.34MiB 증가했다. 이 수치만으로 작은 누수와 할당자·UIA 내부 캐시를 구분하지 않는다. 요청 수에 비례하는 큰 메모리 증가, 핸들·GUI 객체 증가, 워커 프로세스 누적은 이 검사에서 관찰되지 않았다. 며칠간의 연속 상주나 모든 앱·웹 엔진의 누수 부재를 보증하는 결과는 아니다.

같은 실행에서 워커의 EOF 정상 종료와 강제 종료를 번갈아 100회 재시작했고, 매회 원래 프로세스 핸들이 종료 신호를 보이는지 확인했다. 테스트 종료 후 남은 워커는 없었다. EOF 보완 후 실행 파일도 1,000회와 100회 재시작을 통과했다(워커 핸들 306→305, private bytes 4,673,536→5,410,816).

실제 App 제어부는 별도 프로토콜 fixture 워커 두 개로 조회·취소·늦은 응답 처리를 각각 10,000회 반복했다. 두 워커 PID가 유지됐고 매회 대기 요청·응답 버퍼·힌트 상태가 비워졌다. 마지막에는 취소한 작업의 제한 시간이 멈춘 워커를 종료하는지 확인했다. `app-worker`와 `web-navigator-worker` 검사는 Windows/macOS에서도 빌드하도록 공통 테스트로 옮겼다.

발견한 공통 결함은 부모 프로세스가 사라졌을 때의 종료 경로였다. stdin EOF에서 이벤트 루프에 quit만 예약하므로 네이티브 접근성 호출이 멈추면 워커가 남을 수 있었다. 수정 전 소스와 60초 정지 fixture를 링크한 재현은 8초 제한에 실패했다. 입력 스레드가 EOF 이후 5초 동안 정상 종료를 기다리다가 프로세스를 직접 종료하도록 수정했다. 추가 스레드를 만들지 않으며, 접근성 객체 생성 전부터 stdin을 관찰하므로 초기화 정지도 포함한다. 정상 EOF는 예약된 응답을 처리하고 정상 종료한다. 초기화 실패는 stdin이 열려 있어도 종료한다.

최종 Windows Release 빌드와 자동 테스트 15개를 통과했다. 실제 macOS/Linux 빌드·자원 측정은 수행하지 않았다. 세 OS가 동일한 `worker.cpp`를 사용하며, 플랫폼별 UIA ComPtr·CFRef·GObject 소유권과 요청별 캐시 교체, QProcess 종료·응답 배출, 상한 4096개의 로그 큐와 24시간 로그 정리 경로는 코드로 확인했다.

`run.ps1`로 `%LOCALAPPDATA%\gikey\local-run` 실행본도 갱신·재시작했다. 빌드 EXE와 실행본의 SHA-256 일치, 이전 앱과 진단 프로세스 종료, 새 앱 아래 워커 2개를 확인했다. 로그인 자동 실행은 기존의 꺼진 상태를 유지했다.

재현 명령(Qt DLL 경로가 PATH에 있는 개발 PowerShell):

```powershell
.\run.ps1 -BuildOnly -Test
cmake --build build --config Release --target gikey-resource-audit
.\build\Release\gikey-resource-audit.exe "$PWD\build\Release\gikey.exe" 10000
# 60초 안에 보이는 Gikey resource audit fixture 창을 활성화한다.
# 테스트 도중 다른 창이 활성화되면 다른 앱을 조회하지 않고 실패한다.

$env:QT_QPA_PLATFORM = 'offscreen'
$env:GIKEY_WORKER_STRESS_ITERATIONS = '10000'
.\build\Release\gikey-app-worker-tests.exe
Remove-Item Env:GIKEY_WORKER_STRESS_ITERATIONS, Env:QT_QPA_PLATFORM
```

## 2026-11-29 AutoHotkey 리매핑 뒤 Ctrl 트리거 복구

실행 로그에서 물리 Ctrl 두 번은 400ms 탭 제한과 220ms 누름 제한 안에 들어왔지만 `other_held=true`로 거부됐다. 차단 키는 Caps Lock(`VK 20`), 한/영(`VK 21`), 한자(`VK 25`)였고, `GetAsyncKeyState`에서는 이미 해제됐는데 훅의 `pressed` 집합에만 남아 있었다. 물리 keydown 뒤 AutoHotkey가 합성 keyup을 내보내는 리매핑에서 Gikey가 합성 입력을 조기에 반환해 내부 눌림 상태를 해제하지 않은 것이 원인이었다.

합성 keydown은 기존처럼 트리거 상태에 반영하지 않고, 합성 keyup은 같은 VK의 추적 상태를 해제하도록 Windows 훅 순서를 바꿨다. 실제 물리 키가 계속 눌린 경우에는 `GetAsyncKeyState`가 별도로 차단하므로 Ctrl 조합 보존 정책은 유지된다. 일반 물리 down/up, 합성 down, 물리 down 뒤 합성 up, 물리 hold 중 합성 down을 자동 검사에 추가했다.

Windows Release 빌드와 자동 테스트 19개를 통과했다. 변경은 Windows 네이티브 키 훅에 한정되며 macOS/Linux 입력 경로는 바뀌지 않는다.

## 2026-11-30 Windows 잔류 키 자동 복구

실행 중인 본체에는 크래시나 worker timeout이 없었지만, 왼쪽 Alt(`VK 164`)가 훅의 `pressed` 집합에만 최대 1,186,547ms 남아 Ctrl 판정을 110회 차단했다. 같은 시점의 `GetAsyncKeyState`는 Alt가 해제됐다고 보고했으므로 실제 조합키가 아니라 놓친 key-up으로 생긴 잔류 상태였다. 개별 리매핑 키 예외만으로는 다른 키에서 같은 고착이 반복된다.

Ctrl 이벤트 자체를 제외한 다른 키는 이전 훅 호출 뒤 Windows 비동기 상태가 갱신돼 있다. 따라서 Ctrl 판정 시 `pressed=true`이지만 유효한 비동기 down이 아닌 키를 잔류 상태로 분류해 `pressed`에서 제거하고, 현재 판정의 차단 키에서는 제외한다. 실제로 눌린 키와 비동기 상태만 있는 키는 계속 조합키로 판정한다.

Windows Release 빌드와 전체 테스트 19개를 통과했다. 기존 실행본을 정상 종료한 뒤 Explorer 바로가기로 배포본을 재실행했고, 새 본체와 접근성 worker가 호출 셸 종료 뒤에도 유지됐다. 빌드 EXE와 배포 EXE의 SHA-256 일치 및 `준비 · Ctrl 두 번 탭` 상태를 확인했다. 이 변경은 Windows 저수준 입력 훅에만 적용하며 공통 더블 탭 상태기와 macOS/Linux 입력 경로는 바뀌지 않는다.
