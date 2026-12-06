# 결과 형식 v1 (`tenbin-result`)

`tenbin run` 한 번 = JSON 파일 하나. 형식이 바뀌면 `format_version`이 올라가고,
점수 계산 방식이 바뀌면 `scores.scoring_version`이 올라갑니다. 둘은 따로 움직입니다.

정식 정의는 [JSON Schema](../schema/tenbin-result-v1.schema.json)이고, 이 문서는 읽기 쉬운 설명입니다.

## 최상위

```jsonc
{
  "$schema": "https://raw.githubusercontent.com/SEJIN0523/Tenbin/main/schema/tenbin-result-v1.schema.json",
  "format": "tenbin-result",
  "format_version": 1,
  "tool":       { ... },   // 어떤 Tenbin으로 쟀나
  "run":        { ... },   // 이번 실행의 조건과 이름표
  "system":     { ... },   // OS · 하드웨어 · 전원 · 센서 스냅숏
  "conditions": { ... },   // 시작 전 배경 부하, 온도, 경고
  "tests":      [ ... ],   // 테스트별 결과 (원시 샘플 포함)
  "scores":     { ... }    // 성능 / 효율 / 반응성 점수
}
```

## `tool`

| 필드 | 예 | 뜻 |
|---|---|---|
| `version` | `"0.1.0"` | Tenbin 버전 |
| `git_commit` | `"3f2a…"` | 빌드한 커밋 |
| `compiler` | `"clang 18.1.3"` | 컴파일러. OS끼리 CPU 처리량을 비교할 땐 같은 계열이 좋습니다 |
| `build_type`, `arch` | `"Release"`, `"x86_64"` | |

## `run`

| 필드 | 뜻 |
|---|---|
| `id` | 16자리 16진수 실행 ID |
| `started_at`, `finished_at` | UTC ISO 8601 |
| `duration_s` | 전체 실행 시간 |
| `profile` | `smoke` / `quick` / `standard` / `full` — 프로필이 같아야 비교 가능 |
| `label` | 자유 이름표 (`--label`) |
| `tags` | 분류용 태그 (`--tag`, 여러 번) — 예: `before-update`, `battery` |
| `power_mode_label` | 사용자가 붙인 전원 모드 이름 (`--power-mode-label`) |
| `threads` | 다중 스레드 테스트에 쓴 스레드 수 |
| `stress_s` | stress 프로필의 부하 시간(초), 다른 프로필은 null |
| `work_dir` | 파일 시스템 테스트 위치 |
| `command_line` | 실행한 명령 |

## `system`

- `os`: `family`(linux/windows), `name`, `pretty_name`, `id`, `version`, `variant`(Kinoite면 `kinoite`),
  `build`, `kernel`, `desktop`, `session_type`(wayland/x11), `details`(ostree 배포 해시, debian_version,
  패키지 DB 변경 시각 등), **`update_marker`** — OS 이미지·커널·패키지가 바뀌면 달라지는 16자리 해시.
  업데이트 전후 결과를 구분하는 데 씁니다.
- `hardware`: `cpu`(model, vendor, logical/physical cores), `memory_bytes`, 메인보드/제품명, BIOS 버전,
  **`fingerprint`** — CPU 이름 + 논리 코어 수 + 보드 + 제품명의 해시. Linux와 Windows에서 같은 값이 나오도록
  같은 SMBIOS 정보를 씁니다. 지문이 다르면 `compare`가 "공정한 비교 아님" 경고를 냅니다.
- `hardware.details`: `tenbin hwinfo`와 같은 상세 정보 — `cpu`(name, vendor, family, model_id, stepping, signature,
  cores, threads, max_mhz, current_mhz, microcode, socket, caches[], features[], isa_level), `bios`, `system`, `board`,
  `memory`(total_bytes, modules[] — locator, size_mb, type, speed_mts, configured_mts, manufacturer, part_number —
  slots_total, slots_used, summary), `gpus[]`(name, vendor_id, device_id, driver), `storage[]`(model, size_bytes, kind, bus),
  `smbios`(available, note). 시리얼 번호는 없습니다. `compare`는 이 값으로 바뀐 부품을 찾습니다(GPU는 PCI ID, 저장장치는 용량 기준).
- `power`: `source`(ac/battery/unknown), `has_battery`, `battery_percent`,
  `mode.name`(power-saver/balanced/performance/unknown) + `mode.details`(Linux: platform_profile, EPP, governor,
  amd_pstate, boost / Windows: 전원 계획 GUID·이름, 전원 모드 오버레이 GUID).
- `sensors`: 전력(`available`, `method` rapl/battery, `scope`, `notes` — 왜 쓰였는지/안 쓰였는지),
  온도, 클럭 센서의 출처.

## `conditions`

| 필드 | 뜻 |
|---|---|
| `background_cpu_percent` | 시작 전 대기(settle) 동안의 시스템 CPU 사용률 |
| `start_temp_c`, `end_temp_c` | 시작/끝 CPU 온도 (없으면 null) |
| `warnings` | 결과를 해석할 때 알아야 할 경고 문장들 |

## `tests[]`

```jsonc
{
  "id": "resp.wake_under_load",
  "category": "responsiveness",        // performance | efficiency | responsiveness | stress
  "title": "1 ms sleep under full load (p95)",
  "unit": "us",
  "direction": "lower_is_better",      // higher_is_better | lower_is_better
  "reference": 2000,                   // 점수 1000에 해당하는 값 (scoring v1)
  "status": "ok",                      // ok | skipped | failed
  "skip_reason": "no_power_sensor",    // 전력 센서가 없어 건너뛴 경우에만
  "message": null,                     // skipped/failed 이유
  "value": 1098.05,                    // 대표값
  "value_stat": "p95",                 // 대표값이 어떤 통계인지: median | mean | p95 | p99 | derived
  "score": 1821,
  "stats": { "n": 300, "min": …, "max": …, "mean": …, "median": …, "stddev": …,
             "cv": …, "p05": …, "p95": …, "p99": … },
  "samples": [ … ],                    // 원시 측정값 전부, unit 단위
  "duration_s": 0.53,
  "energy_j": null,                    // 이 테스트 동안 에너지 (측정된 경우)
  "avg_power_w": null,
  "extra": { … },                      // 테스트별 부가 정보 (파일 시스템 종류, 스레드 수 등)
  "traces": {                          // 일부 테스트만: 1초 간격 시계열
    "t_s": [], "cpu_busy_percent": [], "freq_mhz": [], "temp_c": [], "power_w": [],
    "throughput_mops": []              // eff.sustained_retention 만
  }
}
```

`value`는 기본적으로 샘플의 중앙값이고, 꼬리 지연이 중요한 `resp.wake_under_load`는 p95,
유휴 측정은 평균, 유지율·전성비는 여러 값에서 계산한 `derived`입니다.

## `scores`

```jsonc
{
  "scoring_version": 1,
  "performance":    { "value": 781, "tests_used": 9, "tests_total": 9, "complete": true, "peak": 817 },
  "efficiency":     { "value": 1558, "tests_used": 2, "tests_total": 4, "complete": false, "power_based": false },
  "responsiveness": { "value": 2064, "tests_used": 5, "tests_total": 5, "complete": true }
}
```

- 테스트 점수 = 1000 × 값/기준값 (높을수록 좋은 테스트) 또는 1000 × 기준값/값 (낮을수록 좋은 테스트), 10~10000으로 제한.
- 카테고리 점수 = 성공한 테스트 점수의 기하평균. `tests_used`가 다르면 점수끼리 직접 비교하지 마세요.
- `performance.peak` = 각 테스트의 최고 샘플(최대값 또는 최소값)로 계산한 최고성능 점수.
- `efficiency.power_based` = 전력 테스트까지 포함됐는지. `false`면 유휴 CPU와 유지율만으로 계산된 부분 점수입니다.

## 테스트 목록 (scoring v1)

| id | 분류 | 단위 | 방향 | 기준값 |
|---|---|---|---|---|
| cpu.int.single | 성능 | Mops/s | ↑ | 400 |
| cpu.int.multi | 성능 | Mops/s | ↑ | 4000 |
| cpu.float.single | 성능 | GFLOP/s | ↑ | 4 |
| cpu.float.multi | 성능 | GFLOP/s | ↑ | 40 |
| mem.bandwidth | 성능 | GB/s | ↑ | 15 |
| mem.latency | 성능 | ns | ↓ | 90 |
| mem.page_fault | 성능 | GB/s | ↑ | 4 |
| fs.small_files | 성능 | files/s | ↑ | 20000 |
| fs.seq_write | 성능 | MB/s | ↑ | 500 |
| resp.timer_sleep | 반응성 | µs | ↓ | 1100 |
| resp.wake_under_load | 반응성 | µs (p95) | ↓ | 2000 |
| resp.thread_pingpong | 반응성 | µs | ↓ | 10 |
| resp.thread_spawn | 반응성 | µs | ↓ | 50 |
| resp.process_spawn | 반응성 | ms | ↓ | 5 |
| eff.idle_cpu | 효율 | % | ↓ | 2 |
| eff.idle_power | 효율 | W | ↓ | 10 (센서 필요) |
| eff.sustained_retention | 효율 | % | ↑ | 95 |
| eff.work_per_joule | 효율 | Mops/J | ↑ | 100 (센서 필요) |

stress 프로필 전용 (점수에 들어가지 않음):

| id | 단위 | 방향 | 내용 |
|---|---|---|---|
| stress.retention | % | ↑ | 끝 25 % 처리량 / 시작 10 % 처리량. extra에 throttle_after_s, steady_freq_mhz, steady_temp_c, max_temp_c, steady_power_w |
| stress.errors | errors | ↓ | 부하 중 검증 계산이 틀린 횟수. 0이어야 정상 |
| stress.latency_p99 | µs | ↓ | 부하 내내 잰 1 ms 대기의 p99 |
| stress.work_per_joule | units/J | ↑ | 줄당 작업량 (센서 필요) |

기준값은 v1의 임시 고정값입니다. 실제 사용 PC(Ryzen 8600G 등)에서 모은 결과로 scoring v2에서 다시 맞출 예정입니다.
기준값이 바뀌어도 원시 샘플이 남아 있으므로 예전 결과를 다시 채점할 수 있습니다.
