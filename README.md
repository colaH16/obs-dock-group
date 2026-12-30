# OBS Dock Group

macOS Apple Silicon용 독립 OBS 플러그인 · 0.1.0 빌드 3 · [개발 시험판](https://github.com/colaH16/obs-dock-group/releases/tag/v0.1.0-dev.3)

대상은 OBS Studio 33.1.0-beta1 및 Qt 6.11.1이다. 다른 버전에서는 로드를 거부한다. 빌드 3의 플러그인과 전용 도우미는 Developer ID로 서명하고 Apple 공증 티켓을 부착했다. 현재 실사용 OBS에서의 로드는 검증 전이다.

## Homebrew 개발 채널

**먼저 OBS를 완전히 종료한다.** 아래 명령으로 처음 설치한 다음 OBS를 열고 **도구 → 독 모으기…**를 선택한다. 실제 방송 전에 별도 장면 모음에서 동작을 확인하는 것을 권장한다.

```sh
brew install --cask colah16/tap/obs-dock-group@dev
```

새 빌드가 게시되면 다음 명령으로 업데이트한다.

```sh
brew upgrade --cask obs-dock-group@dev
```

- 기존 수동 설치본은 플러그인 폴더 밖으로 옮겨 보관한다. 설치 경로는 `~/Library/Application Support/obs-studio/plugins/OBSDockWindow.plugin`이다. 도우미는 Homebrew의 cask 보관 폴더에만 둔다.
- `brew upgrade`로 전체를 업데이트할 때도 이 cask 차례가 되면 방송·녹화(일시정지 포함)·리플레이 버퍼·가상 카메라가 끝나기를 기다린다. 여러 인스턴스나 응답이 없는 경우 직접 닫을 때까지 기다릴 수 있다. 대기 중 Ctrl+C로 취소할 수 있다.
- 같은 OBS가 약 2초 간격으로 두 번 유휴 상태를 알리면 정상 종료를 한 번 요청한다. 취소하면 다시 요청하지 않는다. 종료를 관측하고 약 1초 뒤에도 꺼져 있을 때만 파일을 교체한다. `--no-quit` 또는 GUI가 없는 경우 직접 닫아야 한다.
- 이 cask 처리 시작 때 OBS가 켜져 있었다면 직접 닫았어도 업그레이드 성공 후 brew가 끝날 때 한 번 다시 연다. 이미 실행 중이면 중복 실행하지 않는다. GUI가 없으면 자동으로 열지 않는다. 번들 ID로 열기 때문에 다른 사본이 선택되거나 기존 실행 인자가 사라질 수 있다. 재실행 성공과 플러그인 로드 성공은 따로 확인한다.
- 같은 빌드를 다시 설치할 때는 `brew reinstall --cask obs-dock-group@dev`, 제거할 때는 `brew uninstall --cask obs-dock-group@dev`를 쓴다. 두 작업 모두 종료를 확인하며 자동 재실행은 하지 않는다. 배치 설정은 보존한다.
- 정식판 `obs-dock-group`과 동시 설치할 수 없다. 두 채널이 게시된 뒤 대상 파일과 복구 방법을 확보하고 OBS를 직접 닫은 다음 기존 채널 제거와 새 채널 설치 순으로 전환한다. 보호 기능이 없는 구판도 먼저 직접 닫아야 한다.
- 번들이나 도우미를 직접 삭제했거나 서명이 일치하지 않으면 작업이 중단된다. OBS를 닫고 영수증에 기록된 버전·빌드와 같은 신뢰할 수 있는 원본을 해당 위치에 복구한 후 재시도한다. 복구 여부를 확인할 수 없으면 강제 옵션을 쓰지 않는다.

Homebrew 7.0.24에서 시험했다. 이 cask는 macOS의 /usr/bin/ruby를 사용한다. 설치 시 저장된 제거 단계는 현재 Homebrew 프로세스가 잠근 임시 파일을 통해 종료 정책을 읽는다. 정책을 확인할 수 없으면 직접 종료를 기다린다. 자동 재실행은 설치 영수증과 서명을 확인한 뒤에만 시도한다.

보호 대상은 OBS가 제공하는 상태다. 가상 카메라는 활성 여부만 제공한다. 외부 플러그인의 독자 출력, 마지막 확인 직후의 상태 변화, 다른 cask의 종료 동작은 보장 범위에서 제외한다. 평소 플러그인은 폴링하지 않는다. 요청이 오면 현재 사용자 전용 Unix 소켓을 통해 유휴 또는 사용 중 한 바이트만 보낸다.

## 동작

1. 독 잠금을 해제하고 **도구 → 독 모으기…**를 선택한다. 최초에는 화면에 켜 둔 지원 독이 체크된다. 이후에는 마지막으로 선택한 독을 우선 표시한다.
2. 장면, 소스, 오디오 믹서, 장면 전환, 통계, 제어와 **FrameRelay Monitor**를 선택할 수 있다. 각 행의 체크박스, 이름, 빈 곳을 누르거나 키보드로 이동해 Space를 누른다. **열기 (N개)**에서 선택 개수를 확인한다. 0개이면 열 수 없다.

   FrameRelay 설치는 선택 사항이다. 0.1.34 빌드 40에서 시험한 모니터 구조와 일치해야 이동한다. 기존 선택을 불러온 경우 모니터를 직접 체크하거나 **모두 선택**을 누른다. OBS 내장 브라우저 독인 YouTube Live Control Panel과 미지원 독은 본창에 남는다.
3. 제목 표시줄을 잡고 묶음 창을 옮긴다. 독 제목을 다른 독 중앙이나 가장자리로 끌어 탭이나 분할을 만든다. 독 묶음 안에서는 개별 플로팅을 제한한다. 독 잠금은 재배치를 막는다. 묶음 사용 중에는 OBS의 독 초기화를 잠시 막는다.
4. 창을 닫거나 **도구 → 본창으로 돌려놓기**를 선택한다. 묶기 전의 독 위치와 표시 상태로 돌아간다. 장면과 음량 편집은 유지한다. OBS 종료를 취소해도 독은 본창에 남는다.
5. 다시 열 때 선택 항목이 같으면 묶음 창 배치를 복원한다. 선택과 위치는 모듈 설정 폴더의 layout.json에만 저장한다. OBS 시작 시 자동으로 열지 않는다.

## 빌드

Xcode, CMake 3.28 이상, Ninja와 [OBS 33.1.0-beta1](https://github.com/obsproject/obs-studio/tree/33.1.0-beta1)의 소스가 필요하다. 해당 태그의 CMakePresets.json에서 해시를 확인한 [공식 의존성 2026-10-23](https://github.com/obsproject/obs-deps/releases/tag/2026-10-23)의 macos-deps-qt6 및 macos-deps universal 압축을 각각 별도 폴더에 푼다.

아래 변수에 소스와 SDK 루트, OBS 앱 경로를 지정한 후 프로젝트 최상위에서 실행한다.

```sh
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/odw.XXXXXXXX")"
cmake -S . -B "$build_dir" -G Ninja \
  -DODG_BUILD=3 -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DCMAKE_PREFIX_PATH="$QT_ROOT" -DOBS_SOURCE="$OBS_SOURCE" \
  -DOBS_DEPS="$OBS_DEPS" -DOBS_APP="$OBS_APP"
cmake --build "$build_dir" -j 4
ctest --test-dir "$build_dir" --output-on-failure
codesign --verify --strict "$build_dir/OBSDockWindow.plugin"
```

로컬 빌드는 임시 서명된 OBSDockWindow.plugin과 OBSDockGroupUpgrade.app을 만든다. 위의 공증 결과는 검증한 빌드 3 ZIP에만 해당한다. 빌드 과정에서 설치하지 않는다. Qt만 사용해 시험하려면 구성에 `-DODW_PLUGIN=OFF`를 지정한다. 이 경우 frontend-lifecycle은 제외된다.

## 격리 시험과 패키징

`python3 tests/brew.py "$build_dir"`는 GUI에 로그인한 Apple Silicon Mac에서 실행한다. /opt/homebrew의 Git 소스와 portable Ruby를 새 임시 디렉터리로 복사하고 HOME, prefix, 캐시와 테스트 tap을 분리한다. 폐기 가능한 시험용 빌드 101~106을 만든다. 실행 로그와 시험 폴더 경로를 출력한다. 로컬 테스트용 도우미는 실제 앱을 찾거나 제어할 수 없다. 테스트 cask는 내려받은 임시 서명 실행 파일의 경로를 로컬 드라이버로 바꾸며 서명 검사에서 Apple 인증서와 Team ID 조건만 뺀다. 최종 ZIP의 서명과 Gatekeeper는 별도로 검증한다.

최종 패키지는 두 번들을 각각 Developer ID로 서명하고 공증한 뒤 티켓을 붙여 ZIP 최상위에 담는다. 파일명은 `obs-dock-group-버전-빌드-arm64.zip`이다. `python3 packaging/render.py "$archive" --team-id "$team_id" --channel dev`는 ZIP에서 버전, 빌드와 해시를 읽어 cask 후보를 표준 출력으로 보낸다. 게시나 설치는 수행하지 않는다.

## 검증 범위

- dock-roundtrip은 화면에 표시하지 않는 모의 Qt 창을 사용한다. 100회 원복, 프리뷰 영역과 객체 동일성, 탭·분할, 표시·잠금, 외부 변경, 중간 취소, 독 파괴와 동일 ID 재등록, 화면 좌표와 손상된 저장 자료를 검사한다.
- upgrade-guard는 장기 대기, 출력 전환, PID 재사용, 종료 거부와 부재 재확인을 모의 시각으로 검사한다.
- frontend-lifecycle은 실제 모듈 진입 코드를 모의 OBS API에 연결한다. 버전 제한, 메뉴, 일반 저장, 창을 닫기 전과 닫은 직후의 모듈 해제, 종료 콜백, 출력 상태와 응답 지연을 검사한다.
- 실제 FrameRelay 빌드 40 모니터 코드를 별도 Qt 시험 창에 연결하고 소스 정보는 모의 데이터로 공급했다. 단독 이동, 기본 독과 함께 100회 왕복, 상태 갱신과 숨김 시 정지, 메뉴, 잠금, 제거와 재등록을 확인했다.
- 별도 실기 시험이 필요하다. 실제 OBS에서 ⌘Q와 세션 저장 전 복원, 재시작 배치, 단축키와 편집 동작, Spaces와 모니터 분리, 렌더링 부하, 실시간 FrameRelay 송수신 중 동작은 미확인이다. 강제 종료 또는 시스템 오류 때 복원 코드를 실행할 수 있다는 보장은 없다.
