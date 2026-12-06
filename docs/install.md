# 설치와 첫 실행

> 창으로 쓰는 앱은 [gui.md](gui.md)를 보세요. 이 문서는 명령줄(`tenbin`) 기준입니다.

Tenbin은 **설치 프로그램이 없는 실행 파일 하나**입니다. 받아서 풀고 터미널에서 실행하면 됩니다.
명령줄 프로그램이라 더블클릭하면 창이 잠깐 떴다 사라집니다. 반드시 터미널에서 실행하세요.

## 1. 파일 받기

1. GitHub에 로그인한 상태로 **[Actions](https://github.com/SEJIN0523/Tenbin/actions)** 페이지에 들어갑니다.
2. 맨 위의 초록색 체크(✓) 실행을 누릅니다.
3. 아래쪽 **Artifacts**에서 OS에 맞는 zip을 받습니다.

| OS | 받을 파일 |
|---|---|
| Windows 10 / 11 | `tenbin-windows-x64-clangcl` |
| Linux (Hiyori OS, Kokage OS 등) | `tenbin-linux-x86_64-clang` |

> OS끼리 비교할 때는 둘 다 **clang 빌드**를 쓰세요. 컴파일러 차이 없이 OS 차이만 볼 수 있습니다.
> (`msvc`, `gcc` 빌드도 있지만 비교용으로는 섞지 않는 것이 좋습니다.)
>
> Actions 파일은 GitHub 로그인이 필요하고 **90일 뒤 삭제**됩니다. 오래 보관할 버전은 따로 저장해 두세요.

## 2. Windows

1. zip을 원하는 곳에 풉니다. 예: `C:\Tenbin`
2. 그 폴더의 빈 곳에서 **Shift + 우클릭 → "터미널에서 열기"** (또는 "PowerShell 창 열기")
3. 처음 한 번, 인터넷에서 받은 파일 차단을 풉니다.

   ```powershell
   Unblock-File .\tenbin.exe
   ```

4. 실행합니다.

   ```powershell
   .\tenbin.exe version
   .\tenbin.exe hwinfo
   .\tenbin.exe run --profile quick
   ```

- 관리자 권한은 필요 없습니다. 메모리 모듈 정보도 일반 권한으로 읽힙니다.
- 서명 없는 프로그램이라 SmartScreen이나 백신 경고가 뜰 수 있습니다. "추가 정보 → 실행"을 누르세요.

## 3. Linux (Hiyori OS / Kokage OS)

1. zip을 홈 폴더 아래에 풉니다. 예: `~/Tenbin`
2. 그 폴더에서 터미널(Konsole, QTerminal 등)을 엽니다.
3. 처음 한 번, 실행 권한을 줍니다. zip을 거치면 실행 권한이 빠지기 때문입니다.

   ```bash
   chmod +x tenbin
   ```

4. 실행합니다.

   ```bash
   ./tenbin version
   ./tenbin hwinfo
   ./tenbin run --profile quick
   ```

- Fedora Kinoite(Hiyori OS)도 홈 폴더에서 바로 실행됩니다. `rpm-ostree`로 설치할 필요가 없습니다.
- 메모리 모듈 정보(용량·속도·부품 번호)는 Linux에서 root만 읽을 수 있습니다: `sudo ./tenbin hwinfo`
- CPU 전력(RAPL)을 재려면 권한이 필요합니다. 방법: [power.md](power.md)

## 4. 측정 순서 (권장)

1. **하드웨어 확인** — `hwinfo`로 CPU·메모리·보드가 제대로 읽히는지 봅니다.
2. **시험 실행** — `run --profile quick` (약 2분)으로 문제없이 끝나는지 봅니다.
3. **본 측정**
   - 부팅 후 5분쯤 기다립니다 (업데이트 확인, 파일 색인, 백신 검사가 끝나도록).
   - 브라우저, 메신저 등 다른 프로그램을 닫습니다.
   - 노트북은 AC 전원을 연결합니다 (배터리 효율을 볼 때는 예외).
   - 이름표를 붙여 실행합니다 (약 8분, 측정 중에는 PC를 만지지 마세요).

     ```bash
     ./tenbin run --label "Hiyori 0.3"          # Linux
     .\tenbin.exe run --label "Windows 11"      # Windows
     ```

4. **비교** — 두 결과 파일을 한 곳에 모아 비교합니다.

   ```bash
   ./tenbin compare tenbin-results/windows-....json tenbin-results/fedora-....json
   ```

OS마다 3번 이상 재서 중간 결과를 쓰면 더 믿을 만합니다. 자세한 규칙: [methodology.md](methodology.md)

## 5. 결과 파일

- 실행한 폴더 안의 **`tenbin-results`** 폴더에 JSON으로 저장됩니다.
  이름 예: `fedora-20261207-142000-standard.json`
- 직접 이름을 정하려면 `--out 경로.json`
- 여러 OS·여러 PC의 결과를 자동으로 모으려면 비공개 GitHub 저장소 동기화를 쓰세요: [sync.md](sync.md)
  (설정하면 결과 저장 위치가 그 저장소 폴더로 바뀝니다. `tenbin config`로 확인)
- 동기화 없이도 USB나 공용 폴더에 `--out`으로 저장해 한 PC에서 `compare`할 수 있습니다.
- 결과 형식 설명: [result-format.md](result-format.md)

## 6. 업데이트와 삭제

- **업데이트**: 새 버전을 받아서 `tenbin` / `tenbin.exe` 파일만 바꾸면 됩니다. 결과 파일은 그대로 둡니다.
- **삭제**: 폴더를 지우면 끝입니다. 레지스트리나 시스템 파일은 건드리지 않습니다.
  파일 테스트용 작업 폴더도 지워도 됩니다: Linux `~/.cache/tenbin`, Windows `%TEMP%\tenbin`

## 7. 문제 해결

| 증상 | 해결 |
|---|---|
| 더블클릭하면 창이 바로 닫힘 | 정상입니다. 터미널에서 실행하세요 (2·3번 참고) |
| Linux: `Permission denied` | `chmod +x tenbin` |
| Linux: `hwinfo`에 메모리 모듈이 안 나옴 | `sudo ./tenbin hwinfo` |
| Windows: 실행이 막힘 / 경고 | `Unblock-File .\tenbin.exe`, SmartScreen에서 "추가 정보 → 실행" |
| `background CPU use was … %` 경고 | 다른 프로그램을 닫고, 업데이트·색인이 끝날 때까지 기다린 뒤 다시 실행 |
| 전력 테스트가 `skipped` | 전력 센서가 없거나 권한이 없음. 나머지 측정은 정상입니다. [power.md](power.md) |
| 명령이 기억 안 남 | `tenbin help` |
