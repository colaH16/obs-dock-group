# OBS Dock Group

OBS의 독을 한 창에 모아 두 번째 모니터로 옮기는 macOS 플러그인입니다. 본창에는 바로 편집할 수 있는 프리뷰가 넓게 남습니다.

[설치](#설치) · [사용법](#사용법) · [배치 백업](#배치-백업과-이전) · [정식판 0.1.0](https://github.com/colaH16/obs-dock-group/releases/tag/v0.1.0) · [Homebrew cask](https://github.com/colaH16/homebrew-tap/blob/main/Casks/obs-dock-group.rb)

![독을 두 번째 모니터의 창으로 모으고 본창에 프리뷰를 남긴 배치](docs/layout.svg)

## 만든 이유

프리뷰 크기를 마음껏 조절하고 싶었습니다. 그래서 매번 프리뷰를 우클릭하고 **Open Preview Projector → New window**로 새 창을 띄웠습니다.

그렇게 쓰다 보니 한쪽 모니터에는 프리뷰가, 다른 쪽에는 가운데가 휑하고 가장자리에 독만 덕지덕지 붙은 OBS 본창이 남았습니다.

> 본창에서 저 프리뷰 자리만 없앨 수 없을까?

그러다 생각을 뒤집어 봤습니다. **프리뷰는 그대로 두고, 독을 한 창에 모아서 옮기면 어떨까?**

이제 본창 크기를 바꾸면 프리뷰도 함께 커지고 작아집니다. 그 자리에서 소스를 끌어 옮기거나 모서리를 잡아 크기를 조절할 수 있습니다. 장면을 바꾸고 오디오를 조절하는 독들은 제목 표시줄 하나를 잡고 다른 모니터로 옮깁니다.

## 설치

| 항목 | 요구 사항 |
| --- | --- |
| Mac | Apple Silicon |
| OBS Studio | 33.1.0-beta1 (Qt 6.11.1) |
| 현재 버전 | 0.1.0 빌드 4 |

다른 OBS 또는 Qt 버전에서는 플러그인이 로드를 거부합니다.

**OBS를 완전히 종료한 뒤** 실행하세요. 개발판을 사용 중이라면 [채널 전환 순서](#개발판에서-옮겨-오기)를 먼저 확인하세요.

```sh
brew install --cask colah16/tap/obs-dock-group
```

OBS에서 **Docks → Lock Docks**를 해제하고 **도구 → 독 모으기…**를 선택하면 시작할 수 있습니다. 방송에 쓰기 전에 별도의 장면 모음에서 먼저 확인해 주세요. 실제 OBS에서의 동작은 아직 검증 전이며, 자세한 내용은 [검증 범위](#검증-범위)에 적었습니다.

다음 버전부터는 한 줄로 업데이트할 수 있습니다.

```sh
brew upgrade --cask obs-dock-group
```

### 개발판에서 옮겨 오기

정식판과 개발판(`@dev`)은 동시에 설치할 수 없습니다. **OBS를 직접 종료한 다음** 순서대로 실행합니다. 저장된 배치는 그대로 유지됩니다. 기존 빌드 3에는 자동 복원 설정이 없어서 처음 한 번은 **독 모으기… → 열기**를 눌러 주세요.

```sh
brew uninstall --cask obs-dock-group@dev
brew install --cask colah16/tap/obs-dock-group
```

## 사용법

1. **모으기** — 독 잠금을 풀고 **도구 → 독 모으기…**에서 옮길 독을 고릅니다. 마지막 선택을 기억합니다.
2. **배치하기** — 묶음 창을 원하는 모니터로 옮깁니다. 독 제목을 끌어 탭으로 겹치거나 화면을 나눌 수 있습니다.
3. **이번만 본창으로** — 창을 닫거나 **도구 → 이번만 본창으로 돌려놓기**를 선택합니다. 독은 묶기 전의 위치와 표시 상태로 돌아갑니다. 다음에 OBS를 열면 다시 모입니다.
4. **자동 복원 끄기** — **도구 → 독 모으기 해제**를 선택합니다. 창을 닫은 뒤에도 쓸 수 있습니다. 마지막 배치는 그대로 남습니다.

장면, 소스, 오디오 믹서, 장면 전환, 통계, 제어와 FrameRelay Monitor를 지원합니다.

### 다음 실행 때 이어서 열기

한 번 모으면 배치가 자동 저장됩니다. 해제한 뒤에도 **독 모으기…**에서 이전 선택 그대로 **열기**를 누르면 마지막 탭과 분할, 창 위치가 돌아옵니다. 자동 복원도 다시 켜집니다.

- **독이 잠겨 있을 때**는 잠금을 유지한 채 이전 묶음을 엽니다. 새로 모으거나 독을 재배치하려면 잠금을 먼저 풀어 주세요.
- **일부 독이 없을 때**는 가능한 독부터 모으고 빠진 독을 알려 줍니다. 기존 전체 배치를 보존하기 위해 일부만 복원된 동안의 배치 변경은 저장하지 않습니다. 다음 실행 때 빠졌던 독이 돌아오면 다시 함께 엽니다. 사용 가능한 독만 직접 골라 새로 모으면 그 선택으로 기존 배치가 바뀝니다.

자동 복원 도중 OBS가 비정상 종료되면 다음 한 번은 복원을 건너뜁니다. **독 모으기…**에서 저장된 배치를 다시 열 수 있습니다.

종료할 때는 OBS가 원본 독을 본창에 저장하도록 잠시 돌려놓습니다. 플러그인이 없어도 독을 찾을 수 있습니다.

## 배치 백업과 이전

**OBS를 정상 종료**한 다음 아래 파일을 백업하세요. `obs-studio` 폴더를 통째로 백업해도 이 파일이 포함됩니다.

```text
~/Library/Application Support/obs-studio/plugin_config/OBSDockWindow/layout.json
```

복원할 때는 호환되는 버전의 플러그인을 설치하고, OBS를 종료한 상태에서 같은 위치에 파일을 넣습니다. 배치를 되살리려면 저장할 때와 같은 독이 있어야 합니다.

이 파일에 독 선택, 탭과 분할, 숨김 상태, 창 위치와 크기, 다음 실행 때 열지 여부가 함께 저장됩니다. 모니터 구성이 달라지면 창 위치가 보이는 화면 안으로 조정될 수 있습니다.

새 Mac에서는 Homebrew로 플러그인을 먼저 설치하고 설정 파일만 옮기는 편이 간단합니다. `obs-studio/plugins`에 복사한 번들이 이미 있으면 수동 설치본과 충돌할 수 있습니다. Homebrew 영수증은 OBS 폴더 밖에 있습니다.

## 자세한 안내

<details>
<summary><strong>업데이트 중 OBS 보호</strong></summary>

- **대기** · 전체 `brew upgrade`에서도 이 cask의 차례가 되면 방송, 녹화(일시정지 포함), 리플레이 버퍼, 가상 카메라가 끝나기를 기다립니다. OBS가 여러 개 실행 중이거나 응답하지 않으면 직접 닫을 때까지 기다릴 수 있습니다. Ctrl+C로 취소할 수 있습니다.
- **종료** · 같은 OBS가 약 2초 간격으로 두 번 유휴 상태를 알리면 정상 종료를 한 번 요청합니다. 취소하면 다시 요청하지 않습니다. 종료를 관측하고 약 1초 뒤에도 꺼져 있을 때만 파일을 교체합니다. `--no-quit`을 쓰거나 GUI가 없으면 직접 닫아야 합니다.
- **재실행** · 이 cask의 처리를 시작할 때 OBS가 켜져 있었다면, 직접 닫았더라도 업그레이드 성공 후 brew가 끝날 때 한 번 다시 엽니다. 이미 실행 중이면 중복 실행하지 않으며, GUI가 없으면 열지 않습니다. 번들 ID로 열기 때문에 다른 사본이 선택되거나 기존 실행 인자가 사라질 수 있습니다. 플러그인이 로드됐는지는 따로 확인해 주세요.
- **재설치와 제거** · `brew reinstall --cask obs-dock-group`과 `brew uninstall --cask obs-dock-group`도 OBS 종료를 확인합니다. 자동으로 다시 열지는 않으며 배치 설정은 보존합니다.

보호 대상은 OBS가 제공하는 상태입니다. 가상 카메라는 활성 여부만 확인할 수 있습니다. 외부 플러그인의 독자 출력, 마지막 확인 직후의 상태 변화, 다른 cask의 종료 동작은 보장하지 않습니다.

플러그인은 평소 폴링하지 않습니다. 요청이 오면 현재 사용자 전용 Unix 소켓으로 유휴 또는 사용 중을 나타내는 한 바이트만 보냅니다.

</details>

<details>
<summary><strong>수동 설치본과 설치 복구</strong></summary>

기존 수동 설치본은 플러그인 폴더 밖으로 옮겨 보관합니다. 설치 경로는 다음과 같습니다.

```text
~/Library/Application Support/obs-studio/plugins/OBSDockWindow.plugin
```

업데이트 도우미는 Homebrew의 cask 보관 폴더에만 둡니다. 보호 기능이 없는 구판을 바꿀 때는 먼저 OBS를 직접 닫아야 합니다.

번들이나 도우미를 직접 삭제했거나 서명이 일치하지 않으면 작업이 중단됩니다. OBS를 닫고, 영수증에 기록된 버전·빌드와 같은 신뢰할 수 있는 원본을 해당 위치에 복구한 뒤 다시 시도합니다. 복구 여부를 확인할 수 없다면 강제 옵션을 쓰지 마세요.

cask는 macOS의 `/usr/bin/ruby`를 사용합니다. 저장된 제거 단계는 현재 Homebrew 프로세스가 잠근 임시 파일에서 종료 정책을 읽고, 정책을 확인할 수 없으면 직접 종료를 기다립니다. 자동 재실행은 설치 영수증과 서명을 확인한 뒤에만 시도합니다. 보호 절차는 Homebrew 7.0.24에서 시험했습니다.

</details>

<details>
<summary><strong>독 지원 범위와 동작 제한</strong></summary>

- 처음에는 화면에 켜 둔 지원 독이 선택됩니다. 선택한 독이 없으면 열 수 없습니다.
- FrameRelay는 선택 사항입니다. 0.1.34 빌드 40에서 시험한 모니터 구조와 일치할 때만 이동합니다. 이전 선택에 모니터가 없다면 직접 체크하거나 **모두 선택**을 누릅니다.
- OBS 내장 브라우저 독인 YouTube Live Control Panel과 미지원 독은 본창에 남습니다.
- 묶음 창에서는 개별 독을 플로팅할 수 없습니다. 독 잠금은 재배치를 막고, 묶음을 쓰는 동안에는 OBS의 독 초기화도 잠시 막습니다.
- 돌려놓아도 장면과 음량 편집은 유지됩니다. OBS 종료를 취소하면 독은 본창에 남습니다.
- 선택한 독이 같으면 이전 묶음 창 배치를 복원합니다.
- 강제 종료나 시스템 오류가 발생하면 복원 코드의 실행을 보장할 수 없습니다.

</details>

<details>
<summary><strong>소스에서 빌드하기</strong></summary>

Xcode, CMake 3.28 이상, Ninja와 [OBS 33.1.0-beta1](https://github.com/obsproject/obs-studio/tree/33.1.0-beta1) 소스가 필요합니다. 해당 태그의 `CMakePresets.json`에서 해시를 확인한 뒤, [공식 의존성 2026-10-23](https://github.com/obsproject/obs-deps/releases/tag/2026-10-23)의 macos-deps-qt6 및 macos-deps universal 압축을 각각 별도 폴더에 풉니다.

아래 변수에 소스와 SDK 루트, OBS 앱 경로를 지정하고 프로젝트 최상위에서 실행합니다.

```sh
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/odw.XXXXXXXX")"
cmake -S . -B "$build_dir" -G Ninja \
  -DODG_BUILD=4 -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DCMAKE_PREFIX_PATH="$QT_ROOT" -DOBS_SOURCE="$OBS_SOURCE" \
  -DOBS_DEPS="$OBS_DEPS" -DOBS_APP="$OBS_APP"
cmake --build "$build_dir" -j 4
ctest --test-dir "$build_dir" --output-on-failure
codesign --verify --strict "$build_dir/OBSDockWindow.plugin"
```

로컬 빌드는 임시 서명된 `OBSDockWindow.plugin`과 `OBSDockGroupUpgrade.app`을 만들며, 설치는 하지 않습니다. Qt만으로 시험하려면 구성에 `-DODW_PLUGIN=OFF`를 지정합니다. 이 경우 frontend-lifecycle은 제외됩니다.

</details>

<details>
<summary><strong>격리 시험과 패키징</strong></summary>

GUI에 로그인한 Apple Silicon Mac에서 실행합니다.

```sh
python3 tests/brew.py "$build_dir"
```

`/opt/homebrew`의 Git 소스와 portable Ruby를 새 임시 디렉터리로 복사하고 HOME, prefix, 캐시와 테스트 tap을 분리합니다. 폐기 가능한 시험용 빌드 101~106을 만들고, 실행 로그와 시험 폴더 경로를 출력합니다.

로컬 테스트용 도우미는 실제 앱을 찾거나 제어할 수 없습니다. 테스트 cask는 내려받은 임시 서명 실행 파일의 경로를 로컬 드라이버로 바꾸고, 서명 검사에서 Apple 인증서와 Team ID 조건만 뺍니다. 최종 ZIP의 서명과 Gatekeeper는 별도로 검증합니다.

최종 패키지는 두 번들을 각각 Developer ID로 서명하고 공증한 뒤 티켓을 붙여 ZIP 최상위에 담습니다. 파일명은 `obs-dock-group-버전-빌드-arm64.zip`입니다.

```sh
python3 packaging/render.py "$archive" --team-id "$team_id" --channel stable
```

이 명령은 ZIP에서 버전, 빌드와 해시를 읽어 cask 후보를 표준 출력으로 보냅니다. 개발판에는 `--channel dev`를 사용합니다. 게시나 설치는 수행하지 않습니다.

</details>

## 검증 범위

빌드 4는 모의 OBS 환경에서 프로세스를 종료하고 새로 실행해 창을 닫은 뒤의 자동 복원과 명시적 해제 후 다시 모으기를 따로 시험했습니다. 다른 경로로 복사한 설정 폴더에서도 독 7개와 탭, 숨김, 창 위치가 복원됐습니다. 사용 중인 OBS에서의 로드와 동작은 아직 확인하지 않았습니다.

<details>
<summary><strong>시험 항목과 미확인 항목</strong></summary>

- **dock-roundtrip** · 화면에 표시하지 않는 모의 Qt 창에서 100회 원복, 프리뷰 영역과 객체 동일성, 탭·분할, 표시·잠금, 외부 변경, 중간 취소, 독 파괴와 동일 ID 재등록, 화면 좌표와 손상된 저장 자료를 검사합니다.
- **upgrade-guard** · 장기 대기, 출력 전환, PID 재사용, 종료 거부와 부재 재확인을 모의 시각으로 검사합니다.
- **frontend-lifecycle** · 실제 모듈 진입 코드를 모의 OBS API에 연결해 버전 제한, 메뉴, 일반 저장, 창을 닫기 전과 닫은 직후의 모듈 해제, 종료 콜백, 출력 상태와 응답 지연을 검사합니다.
- **FrameRelay Monitor** · 실제 FrameRelay 빌드 40의 모니터 코드를 별도 Qt 시험 창에 연결하고 소스 정보는 모의 데이터로 공급했습니다. 단독 이동, 기본 독과 함께 100회 왕복, 상태 갱신과 숨김 시 정지, 메뉴, 잠금, 제거와 재등록을 확인했습니다.

실제 OBS에서 ⌘Q와 세션 저장 전 복원, 재시작 후 배치와 자동 열기, 단축키와 편집 동작, Spaces와 모니터 분리, 렌더링 부하, 실시간 FrameRelay 송수신 중 동작은 별도 실기 시험이 필요합니다.

</details>
