# Windows 개발 빌드와 최종 확인

Windows 10/11, Visual Studio 2022의 C++ 데스크톱 개발 도구와 Windows SDK, CMake, Qt 6.5 이상 MSVC 64비트 빌드가 필요합니다. Linux/KWin·AT-SPI 개발 패키지는 필요하지 않습니다.

Qt 환경이 설정된 Developer PowerShell에서:

```powershell
$env:CMAKE_PREFIX_PATH = 'C:\Qt\6.8.3\msvc2022_64'
.\run.ps1
# 빌드만 하려면: .\run.ps1 -BuildOnly
# 자동 테스트: ctest --test-dir build -C Release --output-on-failure
# 진단 출력은 GUI subsystem 실행 파일이므로 파이프로 기다립니다.
.\build\Release\gikey.exe --doctor | Out-Host
.\build\Release\gikey.exe --fixture
```

배포용 개발 폴더는 `windeployqt --release path\to\gikey.exe`로 Qt DLL·플러그인을 함께 준비합니다. `run.ps1`은 이 작업을 수행하고 빌드·검증이 성공한 뒤 기존 앱을 정상 종료합니다. `%LOCALAPPDATA%\gikey\local-run`의 고정 실행 폴더를 갱신하고 재실행하므로 다음 빌드가 실행 중인 EXE를 덮어쓰지 않습니다. GitHub Actions는 사용하지 않습니다. 파일을 분리하지 말고 폴더 전체로 옮기세요. 정식 설치 프로그램이나 코드 서명은 아직 포함하지 않습니다.

## 권한과 한계

일반 앱에는 별도 입력·접근성 권한 승인 화면이 없습니다. 트레이 **권한 확인…**에서 필요한 조건을 안내합니다. 관리자 권한 앱을 조작하려면 Gikey도 같은 권한 수준으로 실행해야 합니다. UIPI로 차단된 SendInput을 우회하지 않으며 UAC·잠금 보안 데스크톱은 조작하지 않습니다. 불필요한 관리자 권한을 자동 요청하지 않습니다.

UI Automation을 MTA 작업 프로세스에서 조회하고, 캐시 요청으로 여러 속성을 묶어 읽습니다. 활성 HWND만 탐색하고 IsOffscreen·부모 경계를 확인합니다. 실제 입력은 키보드·마우스 low-level hook과 SendInput을 사용합니다. 선택 문자는 힌트 모드에서만 가로채며 UIA Invoke로 클릭하지 않습니다.

## 설정과 자동 실행

트리거는 **같은 쪽 Ctrl 두 번 탭**, 스크롤은 영역 선택 후 **D 위 / F 아래**입니다. 트레이 **설정…**에서 기존 config.toml 항목을 편집합니다. 패키지 기본 설정은 필요 시 사용자 설정 폴더로 복사하며, 실제 사용 파일은 설정 창에 표시합니다. `--config`로 다른 파일을 지정할 수도 있습니다.

**로그인 시 자동 실행**은 현재 사용자 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`의 `Gikey` 값에 실행 파일과 config 경로를 등록합니다. 체크 해제 시 해당 값만 삭제합니다. 다른 사용자·시스템 서비스·관리자 레지스트리는 바꾸지 않습니다. 앱을 옮긴 뒤에는 다시 등록하세요. 다음 로그인 실행 여부와 Windows 시작 앱 설정에서의 비활성화는 실기 확인이 필요합니다.

## 최종 테스트

1. Ctrl 두 번 탭, 좌우 혼합·긴 누름·Ctrl+C 등의 조합과 오작동 여부.
2. 인식 중·힌트·스크롤 모드 Esc 취소와 키 리매핑 프로그램의 호환성.
3. 메모장·설정·브라우저·터미널 등 앱별 후보 누락과 중첩 정리.
4. 스크롤 viewport 밖 항목 제외, 일부 보이는 항목의 실제 클릭 위치.
5. 100/125/150/200% 배율, 서로 다른 배율의 모니터, 음수 좌표와 모니터 사이 창 이동.
6. 노란 좌상단·파란 우상단 힌트, 전체 스크롤 테두리, 즉시 표시·취소, 원래 포커스 유지.
7. 관리자 권한 경계·UAC·잠금·원격 세션에서 잘못된 입력을 보내지 않는지.
8. 설정 GUI 저장·반영·실패 처리, 자동 실행 체크와 다음 로그인 실행.

물리 픽셀과 Qt 논리 좌표를 모니터별로 변환합니다. 여러 배율의 모니터를 가로지르는 요소는 가장 크게 보이는 모니터 조각으로 제한합니다. 한 사각형에 전역 배율 하나를 적용하지 않습니다. 긴 UIA 호출은 작업 프로세스 시간 제한으로 중단하지만 입력 훅 자체는 OS timeout·보안 경계에 영향을 받으므로 최종 실기 검증이 필요합니다.
