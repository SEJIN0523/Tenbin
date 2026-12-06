# 로드맵

## Phase 1 — 공통 명령줄 엔진 + JSON 결과 형식 ✅
- 의존성 없는 C++20 엔진 라이브러리 (`tenbin_core`) + `tenbin` 명령줄 도구
- 18개 테스트: 성능 9, 반응성 5, 효율 4 (전력 2개는 센서가 있을 때만)
- 결과 형식 v1 + JSON Schema, `validate`, `compare`
- 전력: Linux RAPL / Linux·Windows 배터리 방전율, 센서 없이도 동작
- 전원 모드 기록: Linux platform_profile/EPP/governor, Windows 전원 계획 + 전원 모드 슬라이더
- 업데이트 표시(`update_marker`), 하드웨어 지문(`fingerprint`)
- GitHub Actions: Linux GCC/Clang, Windows MSVC/clang-cl 빌드·테스트·스모크 실행·스키마 검사

## Phase 2 — 이력 저장과 보고서
- SQLite 결과 저장소 (`tenbin db import/list`), 같은 PC의 여러 OS·날짜 결과를 한곳에
- HTML 보고서 (점수 카드, OS별 막대 그래프, 지속 부하 클럭·온도·전력 그래프), CSV 내보내기
- 여러 번 측정한 결과 묶기 (중간값, 신뢰 구간)
- 실제 사용 PC 결과로 기준값 다시 맞추기 (scoring v2)

## Phase 3 — Qt 6 GUI
- 엔진 라이브러리를 그대로 쓰는 Qt 6 Widgets 앱: 실행, 진행 표시, 결과 비교 화면
- Hiyori(KDE)·Kokage(LXQt) 모두 Qt 기반이라 자연스럽게 어울림

## Phase 4 — 배포와 추가 측정
- Linux AppImage, Windows 포터블 ZIP, 태그 시 GitHub Release 자동 업로드
- 부분 부하 효율 (영상 재생처럼 주기적인 가벼운 작업에서의 전력·마감 시간 놓침)
- 앱 실행 시간, 화면 렌더링·입력 지연, 부팅 시간 기록
- 외부 전력계(스마트 플러그) 연동으로 데스크탑 OS 전력 비교
- Windows CPU 온도 (선택적 외부 도구 연동)
