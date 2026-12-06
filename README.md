# Tenbin (天秤)

**같은 하드웨어 위에서 운영체제를 공정하게 저울질하는 벤치마크.**

Tenbin은 "이 CPU가 얼마나 빠른가"보다 **"이 OS가 같은 하드웨어를 얼마나 잘 쓰는가"** 를 잽니다.
Hiyori OS(Fedora Kinoite/KDE), Kokage OS(Debian 13/LXQt), Windows 10/11을 한 PC에서 번갈아 부팅해
같은 프로그램으로 측정하고, 결과를 JSON으로 남겨 비교합니다.

| 점수 | 무엇을 보나 | 대표 테스트 |
|---|---|---|
| **성능** (performance) | 작업 처리량, 최고성능(peak) | 정수/실수 1·전체 스레드, 메모리 대역폭·지연, 새 메모리 첫 접근, 작은 파일, 순차 쓰기 |
| **효율** (efficiency) | 유휴 효율, 전성비, 지속 부하 유지율 | 유휴 CPU 사용률, 유휴 전력, 지속 부하 유지율, 줄당 작업량(Mops/J) |
| **반응성** (responsiveness) | OS가 얼마나 빨리 반응하나 | 1 ms 대기 정확도, 전체 부하 중 깨어남(p95), 스레드 핑퐁, 스레드·프로세스 시작 |

- 점수 1000 = 기준값(scoring v1). 높을수록 좋습니다. 카테고리 점수는 테스트 점수의 기하평균입니다.
- **전력 센서가 없어도** 성능·반응성과 효율의 일부(유휴 CPU, 유지율)는 그대로 측정됩니다.
  전력 테스트만 `skipped`로 남고 효율 점수에 `partial` 표시가 붙습니다.
- 성능 점수에는 중앙값 기준 점수와 함께 **최고성능(peak)** 점수가 같이 나옵니다.

## 데스크탑 앱

측정·결과·비교·추천·기록·하드웨어 여섯 화면의 Qt Quick 앱(`tenbin-gui`)이 있습니다. Windows는 설치 없는 폴더,
Linux는 KDE/LXQt에 이미 있는 Qt 6로 실행됩니다. 받기와 사용법: **[docs/gui.md](docs/gui.md)**

## 명령줄

```
tenbin run      벤치마크 실행 → JSON 결과 파일
tenbin list     테스트·프로필 목록
tenbin info     OS / 하드웨어 / 전원 모드 / 센서 요약
tenbin hwinfo   CPU-Z처럼 하드웨어 상세 (CPU·캐시·명령어, 메모리 모듈, 보드·BIOS, GPU, 저장장치)
tenbin sensors  전력·온도·클럭 센서 실시간 확인
tenbin compare  두 결과 비교 — OS끼리 / 하드웨어 변경 / 업데이트 전후 / 전원 모드를 자동으로 구분
                (--latest windows hiyori: 저장된 결과에서 OS마다 최근 3회 중간값끼리)
tenbin history  저장된 결과 목록
tenbin recommend 이 PC에서 잰 OS들을 용도별(일상·작업·배터리·빠릿함)로 순위
tenbin sync     비공개 GitHub 저장소로 결과 동기화 (자동 보고서)
tenbin validate 결과 파일 형식 검사
```

### 설치

설치 프로그램 없이 실행 파일 하나를 받아 터미널에서 실행합니다. 받는 곳, Windows·Linux별 첫 실행, 측정 순서, 문제 해결은
**[docs/install.md](docs/install.md)** 에 정리해 두었습니다.

### 빠른 사용법

```bash
# 표준 측정 (약 8~10분). 측정 중에는 PC를 만지지 마세요.
tenbin run --label "Hiyori 0.3" --tag ac

# 짧게 (약 2분)
tenbin run --profile quick

# 업데이트 전후 비교
tenbin run --label "업데이트 전" --tag before-update --out before.json
#   ... OS 업데이트 후 재부팅 ...
tenbin run --label "업데이트 후" --tag after-update --out after.json
tenbin compare before.json after.json

# 전원 모드별 비교 (모드 이름을 직접 붙일 수도 있음)
tenbin run --power-mode-label "절전" --out saver.json
tenbin run --power-mode-label "성능" --out perf.json
tenbin compare saver.json perf.json
```

프로필: `smoke`(CI용, 수 초) · `quick`(~2분) · `standard`(기본, ~8분) · `full`(~25분, 지속 부하 10분) · `stress`(고부하, 기본 10분)

### 고부하 스트레스 — 하드웨어를 바꿨을 때

쿨러·메모리·BIOS를 바꾸거나 PBO/커브 옵티마이저/EXPO를 만졌을 때 씁니다.

```bash
tenbin run --profile stress --label "기본 쿨러" --out cooler-old.json     # 기본 10분, --minutes 로 조절
#   ... 쿨러 교체 ...
tenbin run --profile stress --label "새 쿨러" --out cooler-new.json
tenbin compare cooler-old.json cooler-new.json
```

- 정수 + 실수 + 메모리 복사를 모든 스레드에 섞어 계속 돌립니다.
- **계산 검증**: 부하 중에 정답을 아는 계산을 계속 다시 해서 틀린 답이 나오면 셉니다. 0이 아니면 오버클럭·언더볼트·메모리 설정이 불안정하다는 뜻입니다.
- **유지율, 스로틀 시작 시점, 안정 상태 클럭·온도·전력, 부하 중 반응 지연(p99)** 을 기록합니다.
- 스트레스 결과는 세 점수에 섞지 않고 따로 보여 줍니다.

`compare`는 두 결과에서 무엇이 바뀌었는지 보고 비교 종류를 스스로 정합니다
(예: "hardware change, same OS · changed BIOS: 3.10 → 3.16 · changed memory: 2 x 8 GiB DDR5-5600 → 2 x 16 GiB DDR5-6000").
하드웨어와 OS가 동시에 바뀌었으면 원인을 가를 수 없다고 경고합니다.

### 결과 모으기와 추천 (`sync`, `recommend`)

결과를 비공개 GitHub 저장소(`tenbin-results`)로 동기화하면 여러 OS·여러 PC의 결과가 한곳에 모이고,
GitHub가 올릴 때마다 보고서(OS별 점수, 용도별 추천, 스트레스 결과)와 SQLite DB를 만들어 줍니다.
측정 중에는 인터넷을 쓰지 않으며, 저장할 때 경로 속 계정 이름은 `~`로 바뀝니다.
설정(Git 설치, 저장소 전용 토큰, 연결)은 **[docs/sync.md](docs/sync.md)** 를 보세요.

용도별 추천 가중치 (성능 / 효율 / 반응성): 일상·균형 30/30/40 · 작업·게임 60/10/30 · 배터리 오래 20/65/15 · 빠릿함 우선 20/20/60.
가중 기하평균으로 순위를 매기고, 3 % 안의 차이는 공동 순위입니다. 같은 하드웨어·같은 프로필·같은 전원(AC / 배터리)의 결과만 비교합니다.
노트북은 AC로 성능·반응성을, 배터리(`--tag battery`)로 전력까지 포함한 효율을 따로 비교하세요(`--power battery`).

### 하드웨어 정보 (`tenbin hwinfo`)

CPU 이름·패밀리/모델/스테핑·마이크로코드, 코어/스레드, 최대 클럭, 캐시 구성(예: L2 8 x 1 MB), 명령어 집합(AVX2, AVX-512, x86-64-v3/v4),
메인보드·BIOS 버전과 날짜, 메모리 모듈별 용량·종류·정격/실행 속도·제조사·부품 번호, GPU, 저장장치를 보여 줍니다. `--json`으로 그대로 저장할 수도 있고,
`tenbin run` 결과에도 같은 정보가 `system.hardware.details`로 들어갑니다.

- Windows는 관리자 권한 없이 메모리 모듈까지 읽습니다.
- Linux는 메모리 모듈(SMBIOS)을 root만 읽을 수 있어 `sudo tenbin hwinfo`가 필요합니다. 나머지는 일반 권한으로 됩니다.
- 전압, 메모리 타이밍(SPD), CPU 코드네임은 커널 드라이버가 필요해 읽지 않습니다. 시리얼 번호는 일부러 읽지 않습니다.

### 공정한 비교를 위한 규칙 (요약)

1. 같은 PC, 같은 BIOS 설정, 같은 전원(AC 권장), 같은 프로필로 잽니다.
2. 부팅 후 몇 분 기다려 업데이트·색인 작업이 끝난 뒤 실행합니다. Tenbin이 시작 전 배경 CPU 사용률을 기록하고 5 %를 넘으면 경고합니다.
3. OS마다 **3번 이상** 재고 중간 결과를 쓰는 것을 권장합니다.
4. `tenbin compare`가 하드웨어 지문, 프로필, 전원, 컴파일러가 다르면 경고합니다.

자세한 내용: [docs/methodology.md](docs/methodology.md)

## 빌드

필요: CMake 3.21+, C++20 컴파일러 (GCC 11+, Clang 14+, MSVC 2022 / clang-cl). 외부 라이브러리 없음.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/tenbin run --profile quick
```

Windows(개발자 PowerShell):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -T ClangCL
cmake --build build --config Release
.\build\Release\tenbin.exe run --profile quick
```

- Linux 빌드는 libstdc++를 정적으로 묶어 **파일 하나**로 Kinoite·Debian 어디서든 돌아갑니다.
- Windows 빌드는 정적 런타임(/MT)이라 **설치 없는 포터블 EXE**입니다.
- GitHub Actions가 매 푸시마다 Linux(GCC·Clang)와 Windows(MSVC·clang-cl)에서 빌드·테스트·스모크 실행·스키마 검사를 하고 실행 파일을 Artifacts로 올립니다.

## 전력 측정

| 환경 | 방법 | 범위 |
|---|---|---|
| Linux 노트북, 배터리 사용 중 | `/sys/class/power_supply/BAT*` 방전율 | 시스템 전체 |
| Linux 데스크탑/노트북 | RAPL (`/sys/class/powercap`) — root 권한 필요 | CPU 패키지 |
| Windows 노트북, 배터리 사용 중 | 배터리 방전율 (IOCTL) | 시스템 전체 |
| Windows 데스크탑 | 없음 (Phase 4에서 외부 측정기 연동 예정) | — |

OS끼리 전력을 비교할 때는 **같은 방법**으로 잰 결과끼리만 비교하세요. 자세한 내용: [docs/power.md](docs/power.md)

## 결과 형식

결과는 사람이 읽을 수 있는 JSON 하나입니다. 모든 원시 샘플, 통계(중앙값, p95, p99, 변동계수), 시스템 스냅숏,
전원 모드, 센서 정보, 지속 부하 중 클럭·온도·전력 추이까지 들어 있어서 나중에 점수 방식이 바뀌어도 다시 계산할 수 있습니다.

- 설명: [docs/result-format.md](docs/result-format.md)
- 스키마: [schema/tenbin-result-v1.schema.json](schema/tenbin-result-v1.schema.json) (`python3 tools/check_schema.py 결과.json`)

## 로드맵

[docs/roadmap.md](docs/roadmap.md) — Phase 2 SQLite 이력 + HTML/CSV 보고서 + 용도별 OS 추천, Phase 3 Qt Quick GUI, Phase 4 AppImage/릴리스와 추가 측정.

## 라이선스

MIT — [LICENSE](LICENSE)
