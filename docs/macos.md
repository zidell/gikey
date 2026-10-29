# macOS 개발 빌드와 최종 확인

macOS 12 이상, Xcode Command Line Tools, CMake, Qt 6.5 이상이 필요합니다. Qt는 Cocoa/Widgets 빌드와 `macdeployqt`를 포함해야 합니다. 예를 들어 Homebrew로 준비할 수 있습니다.

```sh
brew install cmake qt
export CMAKE_PREFIX_PATH="$(brew --prefix qt)"
export PATH="$(brew --prefix qt)/bin:$PATH"
./build-macos.sh
```

각 Mac에서 로컬 빌드합니다. 스크립트는 빌드·Qt 배포·Developer ID 서명과 검증이 성공한 뒤 기존 앱을 정상 종료하고 `~/Library/Caches/gikey/local-run/gikey.app`으로 복사해 LaunchServices로 재실행합니다. 로그인 시 자동 실행 선호는 바꾸지 않습니다. `./build-macos.sh --build-only`는 배포·서명까지 검증하고 실행 중인 앱을 유지합니다. 진단·미리보기 인수도 기존 앱을 재시작하지 않습니다. GitHub Actions는 사용하지 않으며 공증은 별도입니다.

첫 빌드에는 키체인의 유효한 Developer ID Application 인증서가 하나 필요합니다. 여러 개라면 `GIKEY_SIGN_IDENTITY`에 사용할 인증서의 SHA-1 지문을 지정합니다. 성공한 서명의 인증서 지문과 팀은 gitignored `local/macos-signing-identity`에 고정됩니다. 빌드 디렉터리를 지워도 이 핀은 유지되며, 기존 실행본의 팀과도 대조합니다. 이후 인증서가 없거나 다른 identity·팀으로 바뀌면 실행 중인 앱을 종료하기 전에 실패하며, 임시 서명으로 대체하지 않습니다. 인증서 갱신은 이 핀을 명시적으로 갱신한 뒤 진행합니다.

ad-hoc 서명에서 Developer ID로 처음 전환할 때는 시스템 설정의 기존 Gikey 항목을 한 번 제거하고 현재 실행 번들을 다시 추가해 승인합니다. 이후 동일 Developer ID·번들 ID로 빌드하면 코드 해시에 묶이지 않는 지정 요구 조건을 유지합니다. [Apple TN3127](https://developer.apple.com/documentation/technotes/tn3127-inside-code-signing-requirements)에 서명과 개인정보 권한의 관계가 설명돼 있습니다. 셸에서 별도로 실행한 `--doctor` 결과만으로 GUI의 권한을 판정하지 말고, 실제 앱의 준비 상태와 Cmd 두 번 → 힌트 표시까지 확인합니다.

## 권한

메뉴바의 **권한 확인…** 또는 첫 실행 안내에서 다음 버튼을 사용합니다.

- **손쉬운 사용 설정 열기**: macOS의 권한 요청과 해당 개인정보 보호 설정 화면을 엽니다.
- **입력 모니터링 설정 열기**: 입력 모니터링 권한 요청과 해당 설정 화면을 엽니다.
- 사용자가 시스템 설정에서 Gikey를 허용한 뒤 **다시 확인**을 누릅니다. OS가 재실행을 요구하면 앱을 종료 후 다시 실행하세요.

앱의 **권한 확인…**은 API 접근 가능 여부를 표시하며, 시스템 설정 목록에 등록됐다는 뜻은 아닙니다. 입력 모니터링 목록에 Gikey가 없으면 `+`로 현재 실행 중인 앱 번들을 선택해 추가하고 스위치를 켭니다. 개발 실행본은 `~/Library/Caches/gikey/local-run/gikey.app`입니다. macOS가 Touch ID나 암호를 요구하면 사용자가 직접 인증합니다.

시스템 설정에 표시되는 앱 로고는 번들의 `Contents/Resources/gikey.icns`와 `CFBundleIconFile`로 지정합니다. 기존 노란 G 모양을 사용하며, 원본 렌더러는 `scripts/macos-icon.swift`입니다. 갱신은 `swift scripts/macos-icon.swift /tmp/gikey.iconset && iconutil -c icns /tmp/gikey.iconset -o platform/macos/gikey.icns`로 합니다. 메뉴 막대는 별도 18pt·2배 해상도 아이콘을 사용합니다.

로고 변경 후에는 빌드 스크립트가 현재 실행 번들을 LaunchServices에 재등록합니다. 시스템 설정이 이미 열려 있었다면 완전히 종료한 뒤 다시 열어 실제 로고를 확인합니다. 권한 API가 허용됨을 반환하는 것과 목록에 앱·로고가 표시되는 것은 따로 검증합니다.

Gikey가 권한을 직접 승인하지는 않습니다. 권한이 없으면 조작을 시작하지 않고 메뉴바에 남습니다. 설정 화면 딥링크는 OS 버전에 따라 이동 위치가 달라질 수 있어 최종 확인이 필요합니다. 화면 녹화·Apple Events 자동화·관리자 권한은 기본 인식 경로에서 사용하지 않습니다.

권한 안내를 닫은 후 시스템 설정에서 승인한 경우에도 앱은 대기 중에 1.5초마다 권한을 확인해 입력 감지를 시작합니다. 시작에 실패하면 경고를 반복하지 않으며 트레이의 **권한 확인…**으로 다시 시도할 수 있습니다. 실제 준비 완료는 메뉴의 `준비 · Cmd 두 번 탭`과 힌트 표시로 확인합니다.

## 동작과 설정

트리거는 **같은 쪽 Cmd 두 번 탭**입니다. Cmd+C 등의 조합은 원래 앱으로 전달합니다. 메뉴바 **설정…**에서 후보 문자·키 위치·탭 간격·모양·D/F 스크롤을 바꿉니다. 일반 실행 시 번들 안의 기본 설정을 사용자 설정 폴더로 복사해 사용하므로 앱 서명을 깨뜨리며 번들을 수정하지 않습니다. 설정 창에 실제 파일 경로를 표시합니다. 소스 폴더에서 실행하거나 `--config`를 지정하면 해당 파일을 사용합니다.

**로그인 시 자동 실행**은 현재 사용자의 `~/Library/LaunchAgents/org.gikey.login.plist`에 등록합니다. 현재 바이너리 경로와 `--config` 경로를 보존하고, KeepAlive나 관리자 데몬은 사용하지 않습니다. 체크 해제 시 이 파일을 삭제합니다. 실행 중인 앱을 강제로 다시 띄우지는 않습니다. 실제 다음 로그인에서 실행되는지와 macOS의 백그라운드 항목 승인·알림은 해당 기기에서 확인해야 합니다. 앱을 다른 경로로 옮긴 뒤에는 체크를 해제하고 다시 등록하세요.

## 최종 테스트

```sh
build/gikey.app/Contents/MacOS/gikey --doctor
build/gikey.app/Contents/MacOS/gikey --probe
build/gikey.app/Contents/MacOS/gikey --fixture
ctest --test-dir build --output-on-failure
```

1. Cmd 두 번 탭이 동작하고 Cmd+C·Cmd+V 및 일반 타이핑을 방해하지 않는지.
2. 힌트·인식 대기·스크롤 모드에서 Esc와 Caps Lock→Esc 리매핑이 취소되는지.
3. 현재 창만 읽고 스크롤 밖 항목이 빠지는지. 특히 브라우저·네이티브 앱·모달 시트.
4. 클릭 힌트 좌상단, 스크롤 힌트 우상단, 전체 파란 테두리, 반투명 접두 문자, fade/zoom 없음.
5. Retina·외부 모니터·위/왼쪽 모니터 배치·전체 화면 Spaces에서 좌표와 표시가 맞는지.
6. 권한 취소·다시 승인, 보안 입력, 화면 잠금, 이벤트 탭 timeout 후 입력이 정상 복구되는지.
7. GUI 설정 저장·즉시 반영·잘못된 값 거부, 자동 실행 체크와 다음 로그인 동작.

AX API는 프로그램별 접근성 지원에 영향을 받습니다. 접근성 조회는 별도 상주 프로세스에서 수행하며, 기본 API timeout과 부모 viewport 경계로 범위를 제한합니다. 실제 포인터·휠 이벤트를 보내며 AXPress 등의 접근성 동작 호출은 사용하지 않습니다.

접근성 작업 프로세스는 QCoreApplication으로 실행되므로 활성 앱을 NSWorkspace의 AppKit 알림 상태에 의존해 조회하지 않습니다. 매 요청의 시작·끝과 클릭 직전 검증에서 요청 대상 앱의 `kAXFrontmostAttribute`가 참인지 새로 확인하고, 그 앱의 활성 창 일치를 확인합니다. 이 worker에서 실패하는 system-wide `kAXFocusedApplicationAttribute` 조회는 사용하지 않습니다. 앱을 바꾸면 이전 앱의 힌트를 취소하며, 다른 창에 클릭을 보내지 않습니다.

macOS 클릭 후보는 앱 이름이나 버튼·폴더 역할 목록으로 제한하지 않습니다. 보이고 활성화된 요소에서 주 동작(Press/Pick/Confirm), 선택·값 변경 가능 여부, 증감 동작을 조회하고 공통 `isClickCandidate`로 판정합니다. 포커스 설정 가능 여부만으로는 클릭 후보로 삼지 않습니다. 브라우저는 정적 글자에도 이 속성을 내보내므로 명시적인 동작·선택·값 변경 기능이 필요합니다. 역할은 표시 의미와 중복 정리에 사용합니다. 수집은 조회만 하고, 선택 후 현재 창·대상·상호작용 기능·좌표를 다시 검증한 다음 실제 마우스 클릭을 보냅니다. 사라진 개별 AX 요소는 수집에서 건너뛰며, 활성 창과 클릭 직전 검증 실패는 계속 취소합니다. Windows UIA와 Linux AT-SPI의 기존 수집 경로는 유지합니다.

기본 앱은 일부 이름/설명 속성 조회에 일반 AX 실패(-25200)를 반환하기도 합니다. 이름은 선택 정보이므로 해당 실패만 빈 문자열로 처리하고, 역할·좌표·부모·활성 창과 invalid element 오류는 계속 검증 실패로 처리합니다. 이미 얻은 자식은 부모의 선택 정보 조회 전에 큐에 넣어 개별 stale 노드가 하위 전체를 버리지 않게 합니다.

macOS Chrome/Chromium의 자동 단일키 웹 모드는 `[web].auto_navigation = true`일 때 웹 본문에서 작동합니다. 기본 키는 D/F 위·아래 스크롤, Q 뒤로, W/E 이전·다음 탭, X 현재 탭 닫기, T 닫은 탭 복구, R 새로고침입니다. 설정의 키 변경도 같은 입력 경로에 적용합니다. 본문 포커스와 문서 URL(http/https/file), 창·viewport·스크롤 위치를 AX worker에서 확인한 뒤에만 활성화합니다. 주소창·검색칸·textarea·contenteditable에서는 일반 입력을 유지합니다. 브라우저 내부 페이지나 포커스가 불명확한 화면에서는 비활성화됩니다.

단일키 명령은 실행 직전 포커스를 다시 조회합니다. 편집칸으로 바뀌었으면 보류한 원래 글자를 현재 입력기로 재전달하고, 다른 창으로 바뀌었으면 실행하지 않습니다. 힌트 모드는 웹 단일키보다 우선하며 Cmd 두 번 이후에는 힌트 선택 키로 동작합니다. D/F를 길게 누르면 약 16ms 간격의 작은 픽셀 이동으로 이어서 스크롤합니다. 접근성 재검증은 100ms 주기로 별도 수행하고, 200ms 넘게 새 검증이 없으면 이동을 멈춥니다. 키 해제·방향 전환·창이나 문맥 변경 때 밀린 이동을 보충하지 않습니다. 합성 브라우저 단축키의 수정키 상태는 각 명령 뒤 명시적으로 해제합니다. Mac Chrome의 실기 결과와 자동 테스트 범위는 [검증 기록](../VALIDATION.md)에 구분해서 기록합니다.

macOS 표준 창 버튼은 AXSubrole의 닫기·최소화·확대/전체 화면 역할로 구분합니다. 창 버튼과 가로·세로 40pt 이하의 작은 버튼은 기본적으로 힌트를 좌우 중앙, 위쪽 경계에 반쯤 걸쳐 배치해 버튼 아래쪽이 보이게 합니다. 화면 위쪽을 벗어나면 화면 안으로 제한합니다. 작은 버튼의 배치 규칙은 세 OS의 공통 렌더링 경로에 적용합니다.

큰 클릭 대상 안에 작은 독립 클릭 대상이 있고 힌트가 겹치면, 큰 대상의 힌트만 그 안의 빈 구간 중 중앙에 가까운 곳으로 옮깁니다. 자식·형제 노드로 공개하는 제공자의 차이를 수용하도록 역할명이나 앱 이름 대신 포함된 사각형과 클릭 종류를 사용합니다. 남은 작은 버튼 충돌은 각 버튼의 가로 위치를 유지하고 위아래로 나눠 묶습니다. 수직 공간이 부족하면 화면 안에서 줄바꿈합니다. 탭 선택과 탭 닫기의 동작·클릭 좌표는 각각 보존하며, 연결선은 그리지 않습니다. 이 배치는 세 OS 공통이며, 글자를 입력해 후보를 좁혀도 유지하고 후보·코드·화면 크기가 바뀔 때 다시 계산합니다.

### Caps Lock+Ctrl 트리거

설정의 트리거에서 **Caps Lock+Ctrl 눌렀다 떼기**를 선택할 수 있습니다.
Command 대신 실제 Control을 사용하며, Caps Lock의 기본 잠금 동작은 유지합니다.
이 옵션에서는 Caps Lock의 물리 입력을 읽는 관찰자만 추가로 시작하고,
기존 입력 모니터링 권한이 허용된 상태에서만 엽니다. 다른 트리거에서는 시작하지 않습니다.

macOS의 잠금 상태 이벤트와 물리 Caps Lock press/release는 일치하지 않으므로
([Karabiner 개발 문서](https://github.com/pqrs-org/Karabiner-Elements/blob/main/DEVELOPMENT.md#caps-lock-handling)),
공개 [IOHIDManager 입력 콜백](https://developer.apple.com/documentation/iokit/1438367-iohidmanagerregisterinputvalueca)으로
물리 입력을 전달합니다. 기기가 분리되면 진행 중인 조합은 취소합니다.
이 변경의 macOS 네이티브 빌드·실기 검증은 아직 수행하지 않았습니다.
