# macOS 메모리 진단 (2026-11-15)

macOS 15.3 / Apple Silicon, Qt 6.11.2의 실행본(PID 84979, 실행 약 33시간)을
`vmmap -summary`와 `footprint`로 측정했다. physical footprint는 424.8MiB였다.

- 209.2MiB: Qt Raster Backingstore IOSurface. 6016×3384와 3360×2100 BGRA
  버퍼가 화면마다 두 장이다. 공통 Overlay는 창 애니메이션을 피하려고 투명한
  전체 화면 창을 계속 매핑하며, clear는 내용만 지운다. 이 부분은 고정 버퍼다.
- 191.0MiB: 약 12,000개의 작은 공유 메모리 영역. 합성 입력마다 private Quartz
  event source를 생성·해제하는 패턴으로 재현됐다.
- malloc의 실제 할당은 약 12.8MiB였다. 제한된 서명 프로세스에 대한 leaks의
  0건 결과로 공유 VM 누수를 배제할 수 없다.

## 원인 분리와 재현

별도 Objective-C++ 프로그램에서 반복마다 autorelease pool을 비우고 Create의
반환값을 모두 CFRelease했다. 입력 이벤트는 생성만 하고 게시하지 않았다.

| 반복 경로 | 반복 수 | 결과 |
| --- | ---: | --- |
| 키 상태 128개 조회 | 20,000 | 3.02MiB, VM 영역 60개로 유지 |
| CGWindowListCopyWindowInfo / CFRelease | 20,000 | 4.70MiB, VM 영역 89개로 유지 |
| NSWorkspace frontmostApplication 조회 | 20,000 | 2.64MiB, VM 영역 55개로 유지 |
| CGEvent 생성·복사·해제 | 20,000 | 5.42MiB, VM 영역 99개로 유지 |
| private source 생성·해제만 | 20,000 | VM 영역이 반복마다 하나씩 증가 |
| private source와 wheel 생성·해제 | 20,000 | 2MiB → 317.55MiB, VM 영역 약 20,000개 증가 |
| private source 하나 재사용, wheel 생성·해제 | 20,000 | 3.30MiB, VM 영역 63개로 유지 |

Qt 투명 창 10,000회 갱신은 약 15MiB에서 안정됐고, 기존 비동기 로그 구현의
10,000회 기록도 약 5MiB에서 안정됐다. macOS 15.3에서 private source의 공유
상태 영역이 소스 해제 뒤에도 남고, wheel에 사용하면 16KiB 페이지가 footprint에
누적되는 현상이다. 사용자 코드의 CFRelease 누락은 아니다.

## 수정 및 검증

MacPlatform의 MacEventSource가 private source 하나를 지연 생성해 보관한다.
웹·힌트 스크롤, 일반·좌표 클릭, 브라우저 단축키, 텍스트 재전달이 모두 재사용한다.
이벤트별 CFRelease와 수정키·소유권 표식 설정은 유지한다. Windows와 Linux는
Quartz private source를 사용하지 않으므로 변경 대상이 아니다.

mac-scroll 테스트는 같은 공급자를 매 프레임 호출해 wheel 20,000개를 생성하고,
워밍업 이후 footprint 증가가 2MiB 이내인지 확인한다. 사용자 화면에 이벤트를
게시하지 않는다. 이미 누적된 공유 영역은 기존 프로세스를 종료해야 회수된다.

macOS 로컬 빌드와 CTest 17개가 통과했다. 테스트 전용 공급자를 이전의 매번 생성
방식으로 바꿔 동일 회귀 테스트가 `Private wheel sources accumulated shared memory`로
실패하는 것도 확인했다. Windows·Linux 실행 검증은 수행하지 않았다.

기본 `build-macos.sh`로 Qt 배포·Developer ID 서명을 검증한 후 LaunchServices로
실행본을 교체했다(PID 22302, 부모 launchd). 빌드 명령 종료 후에도 실행되며
로그의 `준비 · Cmd 두 번 탭` 상태를 확인했다. 교체 후 footprint는 226.7~227.1MiB,
IOSurface는 209.2MiB, 공유 메모리는 1MiB 미만이었다. desk로 확인한 활성 상태
보기에도 Gikey 227.0MB로 표시됐다. 실제 브라우저의 반복 스크롤 검증은 사용자
화면 조작과 겹쳐 수행하지 않았으며, 누수 회귀 검증은 위의 비게시 이벤트 테스트다.
