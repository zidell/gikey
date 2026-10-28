# Gikey

키보드 힌트로 **현재 활성 창**의 버튼을 클릭하고 스크롤 영역을 조작하는 로컬 데스크톱 앱. C++20 + Qt 6으로 만들었으며 트레이·메뉴바에 상주합니다.

| OS | 트리거 | 요소 조회 / 입력 |
|---|---|---|
| Linux KDE Wayland | 같은 쪽 Ctrl 두 번 탭 | AT-SPI / 세션 한정 KWin 어댑터 |
| Windows 10/11 | 같은 쪽 Ctrl 두 번 탭 | UI Automation / 전역 키 훅·SendInput |
| macOS 12+ | 같은 쪽 Cmd 두 번 탭 | Accessibility / 이벤트 탭·CGEvent |

외부 API·네트워크 추론·LLM을 사용하지 않습니다. 현재는 OS 접근성 API만 사용하며 OCR·아이콘 검출은 연결하지 않았습니다. OS별 네이티브 코드는 구현되어 있지만 실제 권한·입력·배율 테스트는 해당 OS에서 마무리해야 합니다. [검증 기록](VALIDATION.md)을 참고하세요.

## 실행과 빌드

Linux KDE Wayland:

```sh
cd ~/Sites/gikey
./run.sh
./run.sh --fixture   # 별도 터미널에서 테스트 창
```

Linux 기본 실행은 빌드 후 사용자 systemd 서비스에서 트레이 앱을 실행하므로 빌드 터미널이 종료되어도 유지됩니다. 비정상 종료 시 2초 후 재시작합니다. systemd가 없는 환경에서는 `nohup`으로 분리 실행합니다. 진단·테스트 창은 기존처럼 직접 실행합니다.

- macOS: [설치·권한·최종 테스트](docs/macos.md), `./build-macos.sh` → `build/gikey.app`
- Windows: [설치·권한·최종 테스트](docs/windows.md), `./run.ps1 -BuildOnly` → `build/Release/gikey.exe`
- 빌드·테스트는 각 로컬 OS에서 수행합니다. GitHub Actions 워크플로는 사용하지 않습니다. 기본 빌드 스크립트는 성공 후 기존 앱을 정상 종료하고 새 버전으로 재실행합니다. 실패하면 기존 앱을 유지합니다.

필요한 의존성을 자동으로 시스템에 설치하지 않습니다. Linux는 CMake·컴파일러·Qt 6·KWin SDK·AT-SPI/GObject·LayerShellQt·KDecoration3 개발 패키지가 필요합니다. Windows·macOS 빌드는 KWin·AT-SPI 패키지에 의존하지 않습니다. 실행에 Python은 필요하지 않습니다.

## 조작

1. 같은 쪽 Ctrl 또는 Cmd를 두 번 눌렀다 떼면 현재 창에 힌트가 표시됩니다.
2. **노란 힌트**를 입력하면 해당 대상을 한 번 클릭하고 종료합니다. 위치는 각 요소의 **좌상단**이며, 작은 버튼과 제목 표시줄 버튼은 아이콘을 가리지 않도록 버튼 아래쪽 경계에 반쯤 걸쳐 표시합니다.
3. **파란 힌트**를 입력하면 그 영역의 스크롤 모드입니다. 위치는 **우상단**이고, 영역 전체에 파란 테두리를 표시합니다.
4. 스크롤 모드에서 **D = 위 / F = 아래**입니다.
5. **Esc**는 인식 대기·힌트·스크롤 모드 취소, **Backspace**는 힌트 한 글자 취소입니다. 스크롤 모드의 Backspace는 종료합니다.

좌우 modifier를 섞거나 길게 누르면 트리거하지 않습니다. Ctrl+C·Cmd+C 같은 기존 조합키는 유지하고, 선택 문자는 힌트 모드에서만 가로챕니다. 물리 QWERTY 위치 기준이므로 입력 언어에 따라 후보 키가 바뀌지 않습니다. Caps Lock 설정은 변경하지 않으며 Caps Lock→Esc 등의 리매핑은 OS별 최종 확인 대상입니다.

스크롤 영역 선택 자체로 클릭하지 않습니다. D/F를 누를 때 영역 중앙으로 포인터를 옮겨 휠 입력을 보냅니다. 키보드 입력 포커스는 유지합니다. D/F는 후보 문자열에도 들어 있지만, 영역 선택 후 별도 모드에서만 방향키가 되므로 충돌하지 않습니다.

## 설정 GUI와 권한

트레이·메뉴바 메뉴:

- **설정…**: 후보 문자, 트리거 키 위치, 탭 간격, 누름 시간, 인식 제한 시간, 스크롤 키·양, 크기·여백·색상·테두리·접두 문자 투명도
- **권한 확인…**: OS별 권한 상태와 필요한 조치 안내
- **종료**

설정 저장 시 검증 후 `config.toml`을 원자적으로 갱신하고 입력 어댑터를 다시 시작해 적용합니다. 알 수 없는 사용자 정의 키는 유지하지만 TOML 주석·서식은 재작성될 수 있습니다. 활성 설정 파일 경로를 설정 창에 표시합니다. 패키지로 실행하면 기본 설정을 쓰기 가능한 사용자 설정 폴더에 복사하며, 소스 폴더 실행 또는 `--config` 지정 시 해당 파일을 사용합니다.

**로그인 시 자동 실행** 체크는 기존 OS 설정에 등록합니다. 초기 실행에서 자동으로 켜지지 않으며 체크할 때만 등록하고, 해제하면 해당 등록을 삭제합니다.

| OS | 현재 사용자에게 등록하는 위치 |
|---|---|
| Linux | `~/.config/autostart/org.gikey.desktop` (`XDG_CONFIG_HOME` 존중) |
| Windows | `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`의 `Gikey` 값 |
| macOS | `~/Library/LaunchAgents/org.gikey.login.plist` |

자동 실행 등록에는 현재 실행 파일과 config 경로를 보존합니다. 앱 이동 후에는 다시 등록하세요. 이 체크는 OS 설정에 저장하고, 나머지 앱 동작 설정은 TOML에 저장합니다. 실제 다음 로그인과 OS가 별도로 관리하는 시작 앱·백그라운드 항목 승인은 각 기기에서 확인해야 합니다.

macOS에서 손쉬운 사용·입력 모니터링이 필요하면 첫 실행에 안내합니다. **설정 열기** 버튼은 시스템의 권한 요청과 해당 설정 화면을 열며, 실제 승인은 사용자가 OS에서 합니다. 권한 미승인 상태에서도 메뉴바 설정·안내는 사용할 수 있습니다. Windows 일반 앱과 현재 KDE 경로에는 같은 종류의 별도 승인 창이 없습니다. 관리자 앱·UAC 등 실제 OS 권한 경계를 우회하지 않습니다.

## config.toml

```toml
trigger = "double_ctrl"
alphabet = "asdfgqwertzxcvb"
ctrl_side = "either" # left / right / either; macOS에서는 Cmd 쪽 선택

[timing]
double_tap_ms = 320
max_hold_ms = 220
recognition_timeout_ms = 4500

[scroll]
up = "d"
down = "f"
steps = 3

[appearance]
font_size = 11
padding_x = 2
padding_y = 2
matched_opacity = 0.3
scroll_border_width = 2
click_color = "#ffdf64"
scroll_color = "#69c9ff"

[platform.linux]
trigger = "double_ctrl"
[platform.windows]
trigger = "double_ctrl"
[platform.macos]
trigger = "double_cmd"
```

12개까지는 한 글자, 13~144개는 두 글자입니다. 같은 길이의 고유 코드로 접두사 충돌을 막고 표시 도중 재배정하지 않습니다. 일치한 접두 문자는 반투명으로, 불일치 후보는 숨깁니다. 투명 표면을 유지하고 내용만 바꾸므로 진입·취소에 fade/zoom을 추가하지 않습니다.

## 범위와 한계

활성 창의 보이는 컨트롤만 읽고 모든 부모 viewport 경계로 좌표를 자릅니다. 스크롤 밖 항목은 제외하고, 일부만 보이면 보이는 부분 안을 클릭합니다. 다른 창과의 가림 관계는 계산하지 않습니다. 별도 팝업·모달·브라우저 접근성 지원은 OS와 앱마다 달라 실기 검증이 필요합니다.

KDE Wayland에서는 창 관리자가 제공하는 제목 표시줄 버튼(최소화·최대화·닫기·창 메뉴 등)도 노란 힌트에 포함합니다. 현재 테마가 공개하는 실제 버튼 중 보이고 활성화된 버튼만 사용하며, 선택 시 창·버튼 위치와 입력 대상을 재확인합니다. 앱이 직접 그리는 제목 표시줄은 기존 접근성 조회를 사용합니다.

일반 텍스트·아이콘·패널은 클릭 대상으로 만들지 않고, 같은 동작의 중첩 노드와 중복 경계를 합칩니다. 탭 안 닫기 버튼 같은 독립 동작은 접근성으로 제공될 때 유지합니다. 캔버스·커스텀 컨트롤·숨김 스크롤바 등은 누락될 수 있습니다.

접근성은 상주 작업 프로세스에서 조회하고 입력 처리는 분리합니다. 선택 직전에 해당 노드와 부모 경계를 재검증합니다. 창 변경·마우스 활동·잠금·인식 중 새 키는 취소 조건이며, 작업 프로세스 timeout은 중단·재시작합니다. OS 입력 훅의 timeout과 검사 직후 발생하는 앱 내부 변경까지 완전히 없앨 수는 없습니다.

## 검증 도구

```sh
./run.sh --doctor
./run.sh --check-config
./run.sh --probe
QT_QPA_PLATFORM=offscreen ./run.sh --render-demo /tmp/hints.png --demo-prefix q
QT_QPA_PLATFORM=offscreen ./run.sh --render-settings /tmp/settings.png
ctest --test-dir ~/.cache/gikey/cpp-build --output-on-failure
```

`--probe`는 조회만 하며 전역 입력 훅을 활성화하지 않습니다. `--fixture`는 직접 조작할 수 있는 별도 테스트 창입니다. macOS·Windows의 실행 경로와 테스트 명령은 OS 문서를 따르세요.

### 로컬 빌드 후 재실행

- Linux: `./run.sh`
- macOS: `./build-macos.sh` (빌드만: `./build-macos.sh --build-only`)
- Windows: `.\run.ps1` (빌드만: `.\run.ps1 -BuildOnly`)

진단·미리보기·테스트 창 명령은 현재 트레이 앱을 종료하지 않습니다. 재실행은 동일 사용자 전용 로컬 제어 채널로 정상 종료를 요청하며, 강제 종료하지 않습니다. 이 제어 채널이 없는 이전 버전은 최초 한 번 수동 종료가 필요합니다.

Windows와 macOS는 빌드 폴더와 실행용 폴더를 분리합니다. 실행 중인 EXE/DLL 또는 앱 번들을 빌드 중에 덮어쓰지 않으며, macOS 실행 번들 경로도 일정하게 유지합니다. 로그인 자동 실행을 이미 켜둔 경우 새 실행 경로로 갱신하지만, 꺼져 있으면 켜지 않습니다.

### 진단 로그

트레이 메뉴의 **로그 폴더 열기…**에서 로컬 JSONL 로그를 확인할 수 있습니다.
Linux 기본 경로는 `~/.cache/gikey/logs/`이며 외부로 전송하지 않습니다.
앱과 접근성 워커 로그를 `request_id`로 연결하여 Ctrl/Cmd 탭 판정, 활성창의
PID와 좌표, 접근성 탐색 시간·방문 수·실패 코드, 후보 필터링 및 힌트 표시,
클릭·스크롤 요청, 취소·타임아웃·워커 종료를 추적합니다.
일반 타이핑, 창 제목, 접근성 레이블, 클립보드 내용은 기록하지 않습니다.
파일은 시간별로 분리하며 실행 중 30초마다와 시작 시 정리해 최근 약 23–24시간만
유지합니다. 앱이 종료된 동안 만료된 파일은 다음 실행 때 삭제됩니다.
로그 쓰기는 별도 스레드에서 처리하고 KWin 입력 훅은 파일에 직접 쓰지 않습니다.

KDE에서는 AT-SPI 서비스가 꺼져 있으면 앱 시작 시 활성화합니다(스크린 리더는
켜지 않습니다). 해당 앱이 접근성 트리를 제공하지 않으면
`a11y_app_not_registered` 등의 실패 코드와 화면 안내를 남깁니다.
이 경우 키 트리거를 감지했어도 클릭 힌트를 만들 수 없습니다.

Linux의 실제 확인 범위와 미지원 조건은 [앱별 검증 기록](docs/linux-validation.md)을 참고하세요.

Ghostty의 기존 프로세스가 접근성을 제공하지 않아도 `Ctrl × 2 → Q → D/F`로
터미널 전체를 스크롤할 수 있습니다. 접근성에 연결된 GTK 창은 제공된 스크롤
영역을 사용합니다. 파일 목록·트리·사이드바 항목도 힌트에 포함하며 표의 다른
열에 같은 파일의 힌트를 중복 할당하지 않습니다.

기본 인식 제한은 4500ms이며 결과가 준비되면 즉시 표시합니다. 설정 GUI 또는
`config.toml`의 `timing.recognition_timeout_ms`에서 조정할 수 있습니다.
