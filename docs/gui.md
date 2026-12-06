# 데스크탑 앱 (tenbin-gui)

명령줄 `tenbin`과 같은 엔진을 쓰는 Qt Quick 앱입니다. 화면은 여섯 개입니다.

| 화면 | 하는 일 |
|---|---|
| **측정** | 프로필(빠르게 / 표준 / 정밀 / 고부하 스트레스), 이름표, AC·배터리 태그를 고르고 시작. 측정 중에는 진행 링, 지금 테스트, CPU 사용률·클럭·온도·전력 실시간 그래프, 테스트 목록 |
| **결과** | 성능·효율·반응성 점수 카드(최고성능 포함), 테스트별 막대, 지속 부하 그래프, 측정 조건과 경고 |
| **비교** | 같은 PC에서 잰 두 OS(각 최근 3회 중간값)를 저울과 좌우 막대로 비교. AC / 배터리 따로 |
| **추천** | 일상·균형 / 작업·게임 / 배터리 오래 / 빠릿함 우선별 OS 순위. 점수로 못 재는 조건(Windows 전용 앱 등) 체크 |
| **기록** | 저장된 결과 목록(다른 PC 결과 포함), 누르면 결과 화면에서 열림. **GitHub와 동기화** 버튼 |
| **하드웨어** | CPU-Z처럼 CPU·캐시·명령어, 보드·BIOS, 메모리 모듈, GPU, 저장장치 |

결과 파일·저장 위치·동기화 설정은 명령줄과 같습니다. 앱에서 잰 결과도 `tenbin compare`, `tenbin recommend`, GitHub 보고서에 그대로 들어갑니다.

## 받기와 실행

[Actions](https://github.com/SEJIN0523/Tenbin/actions)의 최신 실행에서 받습니다.

### Windows — `tenbin-gui-windows-x64`

1. zip을 풉니다 (예: `C:\Tenbin`). 폴더 안에 `tenbin-gui.exe`, `tenbin.exe`, Qt 파일들이 같이 있어야 합니다.
2. `tenbin-gui.exe`를 더블클릭합니다. 설치는 필요 없습니다.
3. SmartScreen 경고가 뜨면 "추가 정보 → 실행".

### Linux (Hiyori OS / Kokage OS) — `tenbin-gui-linux-x86_64`

앱은 OS에 이미 깔린 Qt 6를 씁니다(KDE와 LXQt는 Qt 6로 만들어져 있습니다).

```bash
cd ~/Tenbin
python3 -m zipfile -e ~/다운로드/tenbin-gui-linux-x86_64.zip gui
chmod +x gui/tenbin-gui gui/tenbin
./gui/tenbin-gui
```

- **Hiyori OS (KDE)**: 그대로 실행됩니다.
- **Kokage OS (LXQt)**: Qt Quick 모듈이 없으면 한 번 설치합니다.
  ```bash
  sudo apt install qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript
  ```
- 오류 없이 창이 안 뜨면 터미널에서 실행해 출력되는 메시지를 확인하세요.

## 측정할 때: 조용한 측정 (기본)

앱이 화면을 그리면 그만큼 CPU·GPU를 써서 결과에 섞입니다. 그래서 앱은 측정을 직접 하지 않습니다.

1. **측정은 별도 프로그램이 합니다.** 앱과 같은 폴더의 명령줄 `tenbin`을 띄워 `tenbin run`과 똑같이 잽니다.
2. **앱은 그리기를 멈춥니다.** 실시간 그래프를 끄고, 테스트가 하나 끝날 때(30초에 한 번꼴)만 진행 링을 한 번 바꿉니다.
   유휴 측정 60초 동안은 아무것도 그리지 않습니다.
3. 결과에는 `run.frontend = "gui-quiet"`로 기록되며, 명령줄 결과와 같은 측정으로 취급합니다.

선택 사항 (측정 화면의 "측정하는 동안 이 창은"):
- **실시간 센서 그래프 보기**: CPU·클럭·온도·전력을 1초마다 그립니다. 측정에 약간 영향이 있어 `gui-live`로 기록되고,
  명령줄 결과와 비교하면 `compare`가 알려 줍니다.
- **창 최소화**: 측정이 시작되면 창을 내리고, 끝나면 다시 엽니다.

그 밖에
- 측정 중에는 절전과 화면 꺼짐을 막습니다.
- "측정 중단"은 지금 테스트가 끝난 뒤 멈추고, 거기까지의 결과를 저장합니다.
- `tenbin` 파일이 앱 옆에 없으면 앱 안에서 측정하고 `gui`로 기록합니다. 받은 zip을 그대로 풀면 둘이 같이 있습니다.

## 개발자용

```bash
# Linux (Ubuntu): sudo apt install qt6-base-dev qt6-declarative-dev qml6-module-qtquick-controls ...
cmake -S . -B build -DTENBIN_BUILD_GUI=ON
cmake --build build
./build/tenbin-gui --results-dir 결과폴더          # 다른 결과 폴더로 열기
./build/tenbin-gui --screenshots shots            # 모든 화면을 PNG로 저장하고 종료 (CI에서 사용)
```

- Qt 6.4 이상. Linux 배포판은 Qt 6.4로 빌드해 더 새로운 Qt에서도 돌아가게 합니다. Windows는 Qt 6.8 + `windeployqt` 포터블 폴더.
- 화면: `src/gui/qml/`, 엔진 연결: `src/gui/backend.cpp`. 색·글자 크기·한국어 이름은 `Theme.qml` 한 곳에 있습니다.
- CI는 매 푸시마다 두 OS에서 모든 화면을 찍어 `ci-screenshots-linux` / `ci-screenshots-windows` 브랜치에 올립니다.
