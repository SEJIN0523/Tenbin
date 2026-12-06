# 결과 동기화 (비공개 GitHub 저장소)

여러 OS와 여러 PC의 결과를 **비공개 GitHub 저장소 하나**에 모읍니다. 파일을 손으로 옮길 필요가 없고,
결과가 올라갈 때마다 GitHub가 보고서(OS별 점수, 용도별 추천, 스트레스 결과)를 자동으로 다시 만듭니다.

```
PC (Hiyori / Windows / Kokage)                     GitHub: SEJIN0523/tenbin-results (비공개)
  tenbin run   →  결과 JSON (내 PC에 저장)
  tenbin sync  →  받아오기 + 올리기  ───────────→  runs/  ──(Actions)──→  README.md = 보고서
                                                                          report/index.html, CSV
                                                                          SQLite DB (Artifacts)
```

- 결과는 **항상 내 PC에 먼저 저장**됩니다. GitHub는 백업과 공유용입니다. 인터넷이 없거나 계정에 문제가 생겨도 기록은 남습니다.
- Tenbin은 **`tenbin sync`를 입력할 때만** 인터넷을 씁니다. 측정 중에는 쓰지 않고, 몰래 올리지도 않습니다.
- 통신은 PC에 설치된 `git`이 합니다. Tenbin은 비밀번호나 토큰을 저장하지 않습니다.

## 1. Git 설치 (한 번)

| OS | 방법 |
|---|---|
| Hiyori OS (Fedora Kinoite) | 이미 들어 있습니다. `git --version`으로 확인 |
| Kokage OS (Debian) | `sudo apt install git` |
| Windows | [Git for Windows](https://git-scm.com/download/win) 설치 (기본 옵션 그대로), 또는 `winget install Git.Git` |

## 2. 저장소 전용 토큰 만들기 (한 번, 가장 중요)

계정 비밀번호 대신 **tenbin-results 저장소 하나에만 쓸 수 있는 토큰**을 씁니다. 토큰이 새도 다른 저장소나 계정은 안전합니다.

1. GitHub → 오른쪽 위 프로필 → **Settings** → 맨 아래 **Developer settings**
2. **Personal access tokens → Fine-grained tokens → Generate new token**
3. 설정
   - Token name: `tenbin-sync`
   - Expiration: 1년 (만료되면 같은 방법으로 다시 만들면 됩니다)
   - Repository access: **Only select repositories → `SEJIN0523/tenbin-results`**
   - Permissions → Repository permissions → **Contents: Read and write** (나머지는 건드리지 않음)
4. **Generate token** → 나온 토큰(`github_pat_...`)을 복사해 둡니다. 이 화면을 닫으면 다시 볼 수 없습니다.

## 3. 로그인 정보 보관 방법 정하기 (OS마다 한 번)

처음 올릴 때 git이 사용자 이름과 비밀번호를 묻습니다. **사용자 이름은 `SEJIN0523`, 비밀번호 자리에 토큰**을 붙여 넣습니다.
다음부터 다시 묻지 않도록 OS의 보관함에 저장합니다.

| OS | 설정 |
|---|---|
| Windows | Git for Windows의 자격 증명 관리자가 자동으로 저장합니다. 로그인 창이 뜨면 **Token** 탭에 토큰을 붙여 넣으세요 (브라우저 로그인보다 권한이 좁습니다) |
| Hiyori OS (KDE) | `git config --global credential.helper libsecret` — KDE 지갑에 암호화 저장 |
| Kokage OS | `git config --global credential.helper store` — `~/.git-credentials`에 저장 (본인만 읽을 수 있는 파일, 암호화는 아님) |

## 4. Tenbin과 연결 (OS마다 한 번)

```bash
tenbin sync --setup https://github.com/SEJIN0523/tenbin-results.git
```

- 저장소를 받아 둘 위치가 자동으로 정해집니다: Linux `~/.local/share/tenbin/results`, Windows `%LOCALAPPDATA%\tenbin\results`
- 이후 `tenbin run` 결과는 그 폴더의 `runs/<기계>/` 아래에 저장됩니다.
- 설정 확인: `tenbin config`

이미 `tenbin-results` 폴더에 쌓인 예전 결과가 있으면 한 번 옮겨 넣습니다.

```bash
tenbin sync --import tenbin-results/*.json
```

## 5. 평소 사용

```bash
tenbin run --label "Hiyori 0.3"     # 측정 (결과는 내 PC에 저장)
tenbin sync                         # 다른 PC 결과 받아오기 + 내 결과 올리기
```

1분쯤 뒤 https://github.com/SEJIN0523/tenbin-results 첫 화면이 최신 보고서로 바뀝니다. 휴대폰에서도 볼 수 있습니다.

모인 결과는 명령줄에서도 바로 볼 수 있습니다 (받아온 결과 포함).

```bash
tenbin history                          # 측정 목록
tenbin compare --latest windows hiyori  # 각 OS 최근 3회 중간값끼리 비교
tenbin recommend                        # 이 PC의 OS들을 용도별로 순위
```

## 보안 정리

| 항목 | 내용 |
|---|---|
| 올라가는 것 | OS·하드웨어 모델명과 버전, 측정값, 측정 시각, 직접 붙인 이름표 |
| 올라가지 않는 것 | 비밀번호, 시리얼 번호, IP 주소, 컴퓨터 이름, 파일 내용 |
| 계정 이름 | 경로 속 홈 폴더(`/home/이름`, `C:\Users\이름`)는 저장할 때 `~`로 바뀝니다 |
| 저장소 | 비공개. 공개로 바꾸지 마세요 |
| 토큰 | 이 저장소의 내용 읽기/쓰기만 가능. 의심되면 GitHub Settings에서 바로 **Revoke** 하고 새로 만드세요 |
| 자동 작업 | 결과 저장소의 Actions는 공개 Tenbin 저장소의 `tools/build_report.py`만 받아 실행하고, 저장소 내용만 고칩니다 |
| 회사 PC | 쓰지 마세요. 하드웨어 정보 반출 자체가 사내 규정에 걸릴 수 있습니다 |

## 문제 해결

| 증상 | 해결 |
|---|---|
| `git was not found` | 1번의 Git 설치 |
| `upload failed` / 403 / Authentication failed | 토큰 만료 또는 권한 부족. 2번대로 새로 만들고, Windows는 "자격 증명 관리자"에서 `git:https://github.com` 항목을 지운 뒤 다시 `tenbin sync` |
| `could not download` 경고 | 인터넷 연결 확인. 결과는 내 PC에 남아 있으니 나중에 다시 `tenbin sync` |
| 보고서가 안 바뀜 | 결과 저장소의 **Actions** 탭에서 `report` 실행이 실패했는지 확인 |
| 다른 PC에서 잰 결과가 `recommend`에 안 나옴 | 하드웨어가 다르면 따로 묶입니다. 같은 PC의 OS끼리만 순위를 매깁니다 |
| 배터리로 잰 결과가 안 보임 | AC와 배터리 결과는 절대 섞지 않습니다. `tenbin recommend --power battery`, 보고서의 "배터리" 칸을 보세요 |
