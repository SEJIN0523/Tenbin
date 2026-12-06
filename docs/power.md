# 전력 측정

Tenbin은 전력 센서가 **없어도** 동작합니다. 센서가 있으면 효율 점수에 유휴 전력과 줄당 작업량이 더해집니다.
`tenbin sensors`로 지금 어떤 센서가 잡히는지 확인할 수 있습니다.

## 자동 선택 순서 (`--power-sensor auto`)

1. **배터리 방전율** — 노트북이 배터리로 돌고 있을 때. 시스템 전체 전력이라 OS 비교에 가장 알맞습니다.
2. **RAPL** (Linux만) — CPU 패키지 에너지 카운터. AMD Zen과 Intel 모두 `/sys/class/powercap/intel-rapl:0`으로 보입니다.
   CPU만 재므로 화면·SSD·보드 전력은 빠집니다.

`--power-sensor none | rapl | battery`로 직접 고를 수 있습니다.
**서로 다른 방법으로 잰 전력은 비교하지 마세요.** 결과의 `system.sensors.power.method`에 방법이 기록됩니다.

## Linux에서 RAPL 읽기 권한

보안 문제(PLATYPUS 공격) 때문에 최근 커널은 `energy_uj`를 root만 읽게 합니다. 셋 중 하나를 고르세요.

```bash
# 1) 이번 측정만 root로
sudo ./tenbin run

# 2) 재부팅 전까지만 읽기 허용
sudo chmod a+r /sys/class/powercap/intel-rapl:0/energy_uj

# 3) 항상 허용 (벤치마크 전용 PC에서만 권장)
echo 'ACTION=="add", SUBSYSTEM=="powercap", KERNEL=="intel-rapl:*", RUN+="/bin/chmod a+r /sys%p/energy_uj"' \
  | sudo tee /etc/udev/rules.d/90-tenbin-rapl.rules
```

3번은 일반 프로그램도 CPU 전력을 읽을 수 있게 되어 부채널 공격 위험이 조금 생깁니다. 벤치마크 전용 설치에서만 쓰세요.

## Windows

- 노트북 + 배터리 사용 중: 배터리 드라이버의 방전율(mW)을 읽습니다. 관리자 권한은 필요 없습니다.
- 데스크탑: Windows는 RAPL을 일반 프로그램에 열어 주지 않아 Phase 1에서는 전력 측정이 없습니다.
  공정성을 위해 **벽 콘센트 전력계(스마트 플러그)** 연동을 Phase 4에서 추가할 예정입니다.
  그 방법은 OS와 상관없이 같은 장치로 재므로 데스크탑 OS 비교에 가장 정확합니다.
