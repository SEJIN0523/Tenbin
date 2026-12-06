# 로드맵

## Phase 1 — 공통 명령줄 엔진 + JSON 결과 형식 ✅
- 의존성 없는 C++20 엔진 라이브러리 (`tenbin_core`) + `tenbin` 명령줄 도구
- 18개 테스트: 성능 9, 반응성 5, 효율 4 (전력 2개는 센서가 있을 때만)
- 결과 형식 v1 + JSON Schema, `validate`, `compare`
- 전력: Linux RAPL / Linux·Windows 배터리 방전율, 센서 없이도 동작
- 전원 모드 기록: Linux platform_profile/EPP/governor, Windows 전원 계획 + 전원 모드 슬라이더
- 업데이트 표시(`update_marker`), 하드웨어 지문(`fingerprint`)
- GitHub Actions: Linux GCC/Clang, Windows MSVC/clang-cl 빌드·테스트·스모크 실행·스키마 검사
- `stress` 프로필: 혼합 고부하 + 계산 검증 + 스로틀·안정 상태 기록 (하드웨어 변경용)
- `tenbin hwinfo`: CPU-Z식 하드웨어 상세 (CPUID, SMBIOS 메모리 모듈, 보드·BIOS, GPU, 저장장치)
- `compare` 비교 종류 자동 판별 (OS / 하드웨어 변경 / 업데이트 / 전원 모드 / 혼합)

## Phase 2 — 이력 저장과 보고서 (진행 중)
- ✅ 비공개 GitHub 저장소 동기화 `tenbin sync` (git 사용, 측정 중 인터넷 없음, 홈 경로 `~` 마스킹)
- ✅ 결과 저장소 Actions가 SQLite DB, README 보고서, HTML, CSV를 자동 생성 (`tools/build_report.py`)
- ✅ `tenbin history`, `tenbin compare --latest A B` (여러 번 측정 결과를 중간값으로 묶기)
- ✅ `tenbin recommend` — 아래 프리셋으로 용도별 순위
- HTML 보고서에 지속 부하 클럭·온도·전력 그래프 추가
- 실제 사용 PC 결과로 기준값 다시 맞추기 (scoring v2)
- ✅ **OS 추천** (`tenbin recommend`): 같은 하드웨어 지문·같은 프로필 결과만 모아 OS별 중간값으로 순위
  - 용도 프리셋 가중치: 일상·균형(성능 30/효율 30/반응성 40), 작업·게임(60/10/30),
    배터리 오래(20/65/15), 빠릿함 우선(20/20/60), 사용자 지정
  - 가중 기하평균으로 줄 세우기, 차이 3 % 안이면 공동 순위, 측정 횟수·변동으로 신뢰도 표시
  - 순위마다 이유 한 줄(가장 크게 앞선/뒤진 테스트), 전력 센서가 다르거나 없으면 효율 비교 제한 표시
  - 벤치마크로 못 재는 조건(Windows 전용 앱, 안티치트 게임, HWP)은 순위와 따로 알림

## Phase 3 — Qt 6 GUI (Qt Quick / QML) (첫 버전 ✅)
- ✅ 엔진 라이브러리를 그대로 쓰는 Qt Quick 앱: 측정, 측정 중(실시간 센서), 결과, OS 비교, OS 추천, 기록(동기화), 하드웨어
- ✅ Linux(시스템 Qt 6.4+) / Windows(Qt 6.8 포터블 폴더) 빌드, CI에서 모든 화면 스크린샷 검증
- 남은 것: 다크 모드, 결과 두 개 직접 골라 비교, 동기화 최초 설정을 앱에서, 측정 중 화면 갱신 부하 더 줄이기
- 디자인 시안: https://claude.ai/artifact/7vygBUGxBTadUD8DFyJaDn
  - 어두운 사이드바 + 밝은 본문, 성능 파랑 · 효율 초록 · 반응성 주황, 숫자 Space Grotesk · 한글 IBM Plex Sans KR
  - 비교 화면은 카테고리마다 기울어지는 저울과 좌우 막대
- HTML 보고서(Phase 2)도 같은 색·글꼴을 써서 앱과 한 세트로
- Hiyori(KDE)·Kokage(LXQt) 모두 Qt 기반이라 자연스럽게 어울림

## Phase 4 — 배포와 추가 측정
- Linux AppImage, Windows 포터블 ZIP, 태그 시 GitHub Release 자동 업로드
- 업데이트 확인: 자동 확인은 하지 않음(측정 방해·버전 일관성). 앱의 "업데이트 확인" 버튼과 `tenbin update --check`,
  그리고 `tenbin sync` 때 새 버전이 있으면 한 줄 알림. 설치는 사용자가 결정
- 부분 부하 효율 (영상 재생처럼 주기적인 가벼운 작업에서의 전력·마감 시간 놓침)
- 앱 실행 시간, 화면 렌더링·입력 지연, 부팅 시간 기록
- 외부 전력계(스마트 플러그) 연동으로 데스크탑 OS 전력 비교
- Windows CPU 온도 (선택적 외부 도구 연동)
