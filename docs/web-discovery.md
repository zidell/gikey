# 웹 힌트 탐색

Vimium의 `LocalHints`와 `DomUtils.getVisibleClientRect`를 참고한다.
참조 리비전은 `philc/vimium`의 `5aa29614bf1dce05e0d316f8c38722e17f9b38c3`이다.

- [클릭 후보·Shadow DOM·가림 검사](https://github.com/philc/vimium/blob/5aa29614bf1dce05e0d316f8c38722e17f9b38c3/content_scripts/link_hints.js)
- [보이는 사각형과 크기 없는 부모의 자식](https://github.com/philc/vimium/blob/5aa29614bf1dce05e0d316f8c38722e17f9b38c3/lib/dom_utils.js)

브라우저 확장 없이 각 OS의 접근성 정보를 사용한다. DOM 코드의 복사가
아니라, 같은 탐색 원칙을 플랫폼이 제공하는 정보로 구현한다.
`src/platform/web_hints.h`가 후보 판정, 부모/viewport 클리핑,
클릭 중심 hit test의 포함 관계와 탐색 한도를 공통으로 정의한다.

| OS | 수집하는 원시 정보 | 공통 정책 연결 |
| --- | --- | --- |
| Linux | AT-SPI 역할·기본 동작·문서·좌표 | 세 정책을 수집과 클릭 전 검증에서 사용 |
| macOS | AX 역할·액션·settable 속성·AXWebArea·좌표 | 세 정책을 수집과 클릭 전 검증에서 사용 |
| Windows | UIA ControlType·Invoke/Toggle/ExpandCollapse/SelectionItem/Value/RangeValue 지원·Document·좌표 | 세 정책을 수집과 클릭 전 검증에서 사용 |

OS 어댑터는 네이티브 역할을 공통 의미로 변환하고 API 호출을 수행한다.
공통 정책은 OS 조건부 컴파일 없이 동일한 테스트로 검증한다.

1. 기본 컨트롤 역할 외에 명시적인 기본 클릭 동작을 가진 요소도 수집한다.
   Chromium은 비대화형 요소에도 `doDefault`와 `showContextMenu`를 공개한다.
   이 두 이름이나 Action 인터페이스 존재 자체는 클릭 근거로 사용하지 않는다.
   실제 `click`/`press`/`jump` 등의 동작 이름이 필요하다.
2. 웹 문서 안의 일반 레이아웃 그룹은 자식의 클리핑 경계로 취급하지 않는다.
   문서, 스크롤 영역, 스크롤 동작이 있는 그룹은 경계를 유지한다.
3. 후보 중심의 접근성 hit test에서 다른 요소가 확인되면 제외한다. Gikey가
   실제 중심을 클릭하므로 모서리만 보이는 후보를 중심 클릭으로 승인하지 않는다.
   hit test가 후보의 부모를 반환하는 경우는 Vimium처럼 포함 관계를 허용한다.
   따라서 접근성 제공자가 가림 정보를 충분히 공개하지 않으면 모든 가림을 검출한다고
   보장할 수는 없다. 클릭 전에도 위치·역할·이름·명시적 동작과 가림을 재검증한다.
4. Linux·macOS 웹 모드 후보는 앱 이름으로 제한하지 않는다. 브라우저와
   내장 WebView 모두 URL·문서 ancestry·입력 포커스·좌표·hit test 검증을 거친다.
   앱 이름만으로 명령 키를 가로채지 않는다.
   Windows의 기존 단일 키 자동 탐색 미구현은 이번 웹 힌트 수집 정책과 별개다.

DOM의 이벤트 리스너, CSS 클래스, 닫힌 Shadow DOM 내부를 직접 읽는 것은 아니다.
브라우저가 접근성 트리에 공개하지 않는 요소는 이 방식으로 발견할 수 없다.
Vimium과 같은 수준의 DOM 탐색을 제공하려면 별도 브라우저 확장 연동이 필요하다.
macOS·Windows 어댑터에도 같은 정책을 연결했다. 이 Linux 환경에서 해당 OS의
네이티브 컴파일이나 실기 성공을 확인한 것은 아니며 각 기기에서 따로 검증한다.

## 실제 브라우저 회귀 검사

Chrome에서 `tests/fixtures/web-hints.html`을 열어 앞에 둔 뒤 실행한다.

```sh
python3 scripts/check-web-hints.py ~/.cache/gikey/cpp-build/gikey
```

네이티브·ARIA·onclick 컨트롤, 부모 밖의 자식, Shadow DOM, iframe을 확인하고
가려진 버튼과 비활성 버튼을 제외하는지 각 OS의 실제 수집 결과로 검사한다.
페이지를 다시 열거나 새로고침한 최초 조회와 반복 조회 모두 확인한다.
이 검사는 GUI 세션이 필요하므로 일반 CTest의 성공으로 대체하지 않는다.
진단은 실행 중인 Gikey를 재시작하거나 입력을 보내지 않는다.

macOS에서는 빌드한 `gikey.app/Contents/MacOS/gikey`, Windows에서는
`gikey.exe` 경로를 검사 스크립트에 전달한다. 각 기기에서 일반 탭과 별도
웹앱 창, 최초 조회와 반복 조회, 실제 힌트 선택까지 별도로 확인한다.

일반 웹 레이아웃이 `VISIBLE`이면서 `SHOWING`만 꺼진 경우에는 자식을 계속 탐색한다.
스크롤된 본문 부모가 화면 밖이어도 그 안의 페이지 번호 링크는 화면에 남을 수 있다.
이 예외는 부모 탐색과 클릭 전 조상 검증에만 적용하며, 링크 자체는 보이는 상태와
viewport·hit test 검증을 통과해야 한다. 명시적 숨김과 실제 스크롤 경계는 유지한다.
Linux 실제 FM코리아 댓글 페이지에서 숫자 3 링크는 VISIBLE/SHOWING이 모두 켜져 있었고,
상위 section 하나만 SHOWING이 꺼져 탐색이 중단되는 것을 확인했다.

### 2026-10-30 실제 스크롤·선택 회귀 검증 (Linux)

- Chrome에서 댓글 목록 하단까지 스크롤하고 페이지 번호 줄을 화면 안에 둔 상태로 검사했다.
  하단 `3`은 VISIBLE/SHOWING이 모두 켜져 있었으며, 상위 일반 section만 SHOWING이 꺼져 있었다.
- Chrome의 모든 최상위 창에서 ACTIVE가 누락되는 경우에는 같은 프로세스 안에서
  KWin의 현재 창 제목과 측정 크기에 유일하게 일치하는 창을 사용한다.
  일치 후보가 여러 개면 임의 선택하지 않는다. 누락·중복·숨김·크기 불일치 회귀 검사를 추가했다.
- 수정 앱에서 하단 `3`의 `DZ` 힌트 표시, 키 입력, 클릭 직전 재검증 통과,
  실제 `cpage=3` 이동을 화면과 앱 로그로 확인했다.
- 웹 회귀 페이지 최초/반복 조회 통과 (548ms/435ms): 일반·커스텀·ARIA 버튼,
  빈/화면 밖 레이아웃 부모의 보이는 자식, 숫자 링크, Shadow DOM, iframe을 발견하고
  가려진 버튼·비활성 버튼을 제외했다. CTest 18개 통과.
- Linux에서 빌드·실행했다. Windows에도 같은 offscreen 레이아웃 정책을 연결했지만
  Windows 네이티브 빌드/실행과 macOS 실기는 이 환경에서 확인하지 않았다.

수동 힌트는 웹 단축키의 스크롤 안전성 검증과 별도로 문서를 찾는다. 주소창이나
입력칸에 포커스가 있어도 보이는 문서의 힌트 수집을 시작할 수 있다. Linux에서는
조회별 캐시와 제한된 크기의 읽기 전용 AT-SPI 파이프라인을 사용한다. 클릭 직전에는
새 요청으로 위치·상태·이름·가림을 다시 확인하며 이전 조회의 좌표 캐시를 쓰지 않는다.

### 2026-12-19 Linux Chrome 창 식별

KWin과 Chrome AT-SPI가 같은 창에 서로 다른 제목을 제공한다. YouTube Music에서
재생 상태가 브라우저 이름 앞에, 프로필명이 뒤에 붙었다. 실제 Chrome 최상위 창
5개 모두 ACTIVE가 없었고 비활성 창 두 개에도 FOCUSED 자손이 남아 있었다.

- KWin이 지정한 PID 안에서 표시 중인 frame의 크기를 client·frame·buffer 실측값과
  비교한다. 유일하게 맞으면 제목이 달라도 선택한다. 같은 크기 후보는 제목으로
  구분하고, 동률이면 선택하지 않는다. ACTIVE만으로는 Chrome 창을 선택하지 않는다.
- 직전 KWin 창 ID·PID·앱과 연결한 접근성 frame이 유효하고 표시 중이며 크기가
  맞으면 탭 제목이 바뀌어도 재사용한다. 웹 문서·편집 가능 여부·포커스·스크롤
  위치는 매번 다시 검사한다.

실제 YouTube Music 창의 KWin client는 1920×1200, buffer와 AT-SPI frame은
1952×1242였다. 같은 창에서 별도 worker의 web-context 조회가 수정 전 3회 모두
창 선택에 실패했고 재시작 후 3회 모두 본문으로 판정됐다(75/39/36ms).
Linux CTest 21개 통과. 실제 탭 전환 키 입력은 수행하지 않았다.
