# macOS 개발 빌드와 최종 확인

macOS 12 이상, Xcode Command Line Tools, CMake, Qt 6.5 이상이 필요합니다. Qt는 Cocoa/Widgets 빌드와 `macdeployqt`를 포함해야 합니다. 예를 들어 Homebrew로 준비할 수 있습니다.

```sh
brew install cmake qt
export CMAKE_PREFIX_PATH="$(brew --prefix qt)"
export PATH="$(brew --prefix qt)/bin:$PATH"
./build-macos.sh
```

각 Mac에서 로컬 빌드합니다. 스크립트는 빌드·Qt 배포·ad-hoc 서명이 성공한 뒤 기존 앱을 정상 종료하고 `~/Library/Caches/gikey/local-run/gikey.app`으로 복사해 재실행합니다. 빌드만 하려면 `./build-macos.sh --build-only`를 사용합니다. GitHub Actions는 사용하지 않습니다. 정식 Developer ID 서명·공증 빌드는 아니므로 실행은 Gatekeeper가 안내하는 사용자 승인 절차를 따르세요.

## 권한

메뉴바의 **권한 확인…** 또는 첫 실행 안내에서 다음 버튼을 사용합니다.

- **손쉬운 사용 설정 열기**: macOS의 권한 요청과 해당 개인정보 보호 설정 화면을 엽니다.
- **입력 모니터링 설정 열기**: 입력 모니터링 권한 요청과 해당 설정 화면을 엽니다.
- 사용자가 시스템 설정에서 Gikey를 허용한 뒤 **다시 확인**을 누릅니다. OS가 재실행을 요구하면 앱을 종료 후 다시 실행하세요.

Gikey가 권한을 직접 승인하지는 않습니다. 권한이 없으면 조작을 시작하지 않고 메뉴바에 남습니다. 설정 화면 딥링크는 OS 버전에 따라 이동 위치가 달라질 수 있어 최종 확인이 필요합니다. 화면 녹화·Apple Events 자동화·관리자 권한은 기본 인식 경로에서 사용하지 않습니다.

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
