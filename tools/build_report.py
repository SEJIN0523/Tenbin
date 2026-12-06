#!/usr/bin/env python3
"""Build the Tenbin report from a folder of result files.

usage: python3 tools/build_report.py RUNS_DIR --out OUT_DIR [--readme README.md] [--runs 3]

Writes:
  OUT_DIR/tenbin.db   SQLite database (runs, tests, hardware)
  OUT_DIR/index.html  report page (open in a browser)
  OUT_DIR/runs.csv    one row per run
  OUT_DIR/tests.csv   one row per test result
  README.md           (with --readme) the same report as Markdown, shown on the GitHub repository page

Standard library only. Merging and ranking follow src/core/library.cpp and
src/core/scoring.cpp exactly (scoring v1, presets, 3 % ties).
"""
import argparse
import csv
import html
import json
import math
import pathlib
import sqlite3
import statistics
import sys
from collections import Counter, defaultdict
from datetime import datetime, timezone

PRESETS = [  # id, Korean name, performance, efficiency, responsiveness
    ("balanced", "일상 · 균형", 0.30, 0.30, 0.40),
    ("performance", "작업 · 게임", 0.60, 0.10, 0.30),
    ("battery", "배터리 오래", 0.20, 0.65, 0.15),
    ("responsive", "빠릿함 우선", 0.20, 0.20, 0.60),
]
TIE = 0.03
CATS = ("performance", "efficiency", "responsiveness")
CAT_KO = {"performance": "성능", "efficiency": "효율", "responsiveness": "반응성", "stress": "스트레스"}
COLORS = {"performance": "#2F5FD0", "efficiency": "#0E7C66", "responsiveness": "#D9692F"}


# ------------------------------------------------------------------ helpers
def get(d, path, default=None):
    for part in path.split("."):
        if not isinstance(d, dict) or part not in d:
            return default
        d = d[part]
    return d


def fmt(v, digits=None):
    if v is None:
        return "-"
    if isinstance(v, str):
        return v
    a = abs(v)
    if digits is None and float(v).is_integer() and a < 1e15:
        return f"{v:,.0f}"
    if digits is not None:
        return f"{v:,.{digits}f}"
    if a >= 1000:
        return f"{v:,.0f}"
    if a >= 100:
        return f"{v:.1f}"
    if a >= 10:
        return f"{v:.2f}"
    return f"{v:.3f}"


def test_score(value, reference, higher):
    if not reference or reference <= 0:
        return 10.0
    if not value or value <= 0:
        return 10.0 if higher else 10000.0
    ratio = value / reference if higher else reference / value
    return 1000.0 * min(10.0, max(0.01, ratio))


def compute_scores(tests):
    acc = {c: [0.0, 0, 0] for c in CATS}
    peak = [0.0, 0]
    power_skipped = 0
    for t in tests:
        cat = t.get("category")
        if cat not in acc:
            continue
        acc[cat][2] += 1
        if t.get("status") != "ok":
            if t.get("skip_reason") == "no_power_sensor" and cat == "efficiency":
                power_skipped += 1
            continue
        v, ref = t.get("value"), t.get("reference")
        if not isinstance(v, (int, float)) or not isinstance(ref, (int, float)):
            continue
        higher = t.get("direction") == "higher_is_better"
        s = test_score(v, ref, higher)
        acc[cat][0] += math.log(s)
        acc[cat][1] += 1
        if cat == "performance":
            best = get(t, "stats.max" if higher else "stats.min", v)
            peak[0] += math.log(test_score(best, ref, higher))
            peak[1] += 1
    out = {}
    for c, (ls, used, total) in acc.items():
        out[c] = {"value": round(math.exp(ls / used)) if used else None, "tests_used": used, "tests_total": total}
    out["performance"]["peak"] = round(math.exp(peak[0] / peak[1])) if peak[1] else None
    out["efficiency"]["power_based"] = power_skipped == 0 and acc["efficiency"][1] > 0
    return out


def os_key(d):
    k = get(d, "system.os.id") or get(d, "system.os.family") or "unknown"
    v = get(d, "system.os.variant")
    return f"{k}/{v}" if v else k


def os_name(d):
    return get(d, "system.os.pretty_name") or get(d, "system.os.name") or os_key(d)


def machine_name(d):
    cpu = get(d, "system.hardware.cpu.model") or "unknown CPU"
    board = get(d, "system.hardware.product_name") or get(d, "system.hardware.board_name")
    return f"{cpu} / {board}" if board else cpu


def merge(runs):
    """Median of each test over the runs (newest first); same as merge_runs() in C++."""
    newest = runs[0]
    tests = []
    for t in newest.get("tests", []):
        vals = []
        for r in runs:
            for x in r.get("tests", []):
                if x.get("id") == t.get("id") and x.get("status") == "ok" and isinstance(x.get("value"), (int, float)):
                    vals.append(x["value"])
        e = dict(t)
        if vals:
            e["status"], e["value"] = "ok", statistics.median(vals)
            e["stats"] = {"min": min(vals), "max": max(vals), "n": len(vals),
                          "cv": (statistics.stdev(vals) / abs(statistics.mean(vals)))
                          if len(vals) > 1 and statistics.mean(vals) else 0.0}
        tests.append(e)
    return {"os": os_name(newest), "runs": len(runs), "tests": tests, "scores": compute_scores(tests),
            "last": get(newest, "run.started_at"), "power_method": get(newest, "system.sensors.power.method")}


def rank(merged, preset):
    _, _, wp, we, wr = preset
    rows = []
    for m in merged:
        s = [get(m, f"scores.{c}.value") for c in CATS]
        if not all(isinstance(x, (int, float)) and x > 0 for x in s):
            continue
        total = math.exp(wp * math.log(s[0]) + we * math.log(s[1]) + wr * math.log(s[2]))
        rows.append({"os": m["os"], "total": total, "scores": s, "runs": m["runs"],
                     "partial": not get(m, "scores.efficiency.power_based", False)})
    rows.sort(key=lambda r: -r["total"])
    for i, r in enumerate(rows):
        tie_prev = i > 0 and (rows[i - 1]["total"] - r["total"]) / rows[i - 1]["total"] < TIE
        r["rank"] = rows[i - 1]["rank"] if tie_prev else i + 1
        r["tied"] = tie_prev
        if tie_prev:
            rows[i - 1]["tied"] = True
    return rows


# ------------------------------------------------------------------ load
def load(runs_dir):
    docs = []
    for p in sorted(pathlib.Path(runs_dir).rglob("*.json")):
        try:
            d = json.loads(p.read_text(encoding="utf-8-sig"))
        except (OSError, json.JSONDecodeError):
            continue
        if isinstance(d, dict) and d.get("format") == "tenbin-result":
            d["_file"] = str(p)
            docs.append(d)
    docs.sort(key=lambda d: get(d, "run.started_at", ""))
    return docs


def power_of(d):
    p = get(d, "system.power.source") or "ac"
    return "ac" if p == "unknown" else p


def analyse(docs, n_runs):
    """Per machine, per power source (AC and battery are never mixed): newest N runs per OS, merged."""
    machines = []
    by_fp = defaultdict(list)
    for d in docs:
        by_fp[get(d, "system.hardware.fingerprint", "?")].append(d)
    for fp, ds in sorted(by_fp.items(), key=lambda kv: -len(kv[1])):
        profiles = Counter(get(d, "run.profile") for d in ds if get(d, "run.profile") != "stress")
        profile = "standard" if "standard" in profiles else (profiles.most_common(1)[0][0] if profiles else None)
        views = []
        for power in ("ac", "battery"):
            groups = defaultdict(list)
            for d in reversed(ds):  # newest first
                if get(d, "run.profile") == profile and power_of(d) == power and len(groups[os_key(d)]) < n_runs:
                    groups[os_key(d)].append(d)
            if not groups:
                continue
            merged = sorted((merge(g) for g in groups.values()), key=lambda m: m["os"])
            views.append({"power": power, "merged": merged,
                          "rankings": [(p, rank(merged, p)) for p in PRESETS] if len(merged) >= 2 else []})
        machines.append({
            "fingerprint": fp, "name": machine_name(ds[-1]), "profile": profile, "docs": ds, "views": views,
            "stress": [d for d in reversed(ds) if get(d, "run.profile") == "stress"],
            "details": get(ds[-1], "system.hardware.details"),
        })
    return machines


def test_value(doc, tid, key=None):
    for t in doc.get("tests", []):
        if t.get("id") == tid:
            if key:
                return get(t, "extra." + key)
            return t.get("value") if t.get("status") == "ok" else None
    return None


# ------------------------------------------------------------------ outputs
def write_db(docs, path):
    if path.exists():
        path.unlink()
    db = sqlite3.connect(path)
    db.executescript("""
        CREATE TABLE runs (id TEXT PRIMARY KEY, started_at TEXT, profile TEXT, label TEXT, tags TEXT,
            os_key TEXT, os_name TEXT, os_build TEXT, kernel TEXT, update_marker TEXT,
            fingerprint TEXT, machine TEXT, power_source TEXT, power_mode TEXT, power_sensor TEXT,
            tool_version TEXT, compiler TEXT,
            performance REAL, performance_peak REAL, efficiency REAL, responsiveness REAL, file TEXT);
        CREATE TABLE tests (run_id TEXT, test_id TEXT, category TEXT, unit TEXT, direction TEXT,
            status TEXT, value REAL, value_stat TEXT, score REAL, cv REAL, energy_j REAL,
            PRIMARY KEY (run_id, test_id));
        CREATE TABLE hardware (fingerprint TEXT PRIMARY KEY, machine TEXT, details_json TEXT);
        CREATE VIEW latest_scores AS
            SELECT machine, os_name, profile, COUNT(*) AS runs, MAX(started_at) AS last_run,
                   AVG(performance) AS performance, AVG(efficiency) AS efficiency, AVG(responsiveness) AS responsiveness
            FROM runs GROUP BY fingerprint, os_key, profile;
    """)
    for d in docs:
        rid = get(d, "run.id")
        db.execute("INSERT OR REPLACE INTO runs VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", (
            rid, get(d, "run.started_at"), get(d, "run.profile"), get(d, "run.label"),
            ",".join(get(d, "run.tags", []) or []), os_key(d), os_name(d), get(d, "system.os.build"),
            get(d, "system.os.kernel"), get(d, "system.os.update_marker"), get(d, "system.hardware.fingerprint"),
            machine_name(d), get(d, "system.power.source"),
            get(d, "run.power_mode_label") or get(d, "system.power.mode.name"), get(d, "system.sensors.power.method"),
            get(d, "tool.version"), get(d, "tool.compiler"),
            get(d, "scores.performance.value"), get(d, "scores.performance.peak"),
            get(d, "scores.efficiency.value"), get(d, "scores.responsiveness.value"), d["_file"]))
        for t in d.get("tests", []):
            db.execute("INSERT OR REPLACE INTO tests VALUES (?,?,?,?,?,?,?,?,?,?,?)", (
                rid, t.get("id"), t.get("category"), t.get("unit"), t.get("direction"), t.get("status"),
                t.get("value"), t.get("value_stat"), t.get("score"), get(t, "stats.cv"), t.get("energy_j")))
        det = get(d, "system.hardware.details")
        db.execute("INSERT OR REPLACE INTO hardware VALUES (?,?,?)",
                   (get(d, "system.hardware.fingerprint"), machine_name(d), json.dumps(det, ensure_ascii=False)))
    db.commit()
    db.close()


def write_csv(docs, out):
    with open(out / "runs.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["started_at", "profile", "os", "label", "machine", "power_mode", "performance",
                    "performance_peak", "efficiency", "responsiveness", "run_id"])
        for d in docs:
            w.writerow([get(d, "run.started_at"), get(d, "run.profile"), os_name(d), get(d, "run.label"),
                        machine_name(d), get(d, "run.power_mode_label") or get(d, "system.power.mode.name"),
                        get(d, "scores.performance.value"), get(d, "scores.performance.peak"),
                        get(d, "scores.efficiency.value"), get(d, "scores.responsiveness.value"), get(d, "run.id")])
    with open(out / "tests.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["run_id", "started_at", "os", "test", "category", "unit", "direction", "status", "value", "score"])
        for d in docs:
            for t in d.get("tests", []):
                w.writerow([get(d, "run.id"), get(d, "run.started_at"), os_name(d), t.get("id"), t.get("category"),
                            t.get("unit"), t.get("direction"), t.get("status"), t.get("value"), t.get("score")])


def short_date(s):
    return (s or "-").replace("T", " ")[:16]


def rank_label(r):
    return ("공동 " if r["tied"] else "") + f"{r['rank']}위"


POWER_KO = {"ac": "AC 전원", "battery": "배터리"}


def md_view(v):
    """Scores, recommendation and per-test medians for one power source."""
    merged, rankings = v["merged"], v["rankings"]
    L = [f"### {POWER_KO.get(v['power'], v['power'])} — OS별 점수", "",
         "| OS | 측정 | 성능 | 최고성능 | 효율 | 반응성 | 마지막 측정 |", "|---|---:|---:|---:|---:|---:|---|"]
    for x in merged:
        eff = fmt(get(x, "scores.efficiency.value"))
        if not get(x, "scores.efficiency.power_based"):
            eff += " (부분)"
        L.append(f"| {x['os']} | {x['runs']}회 | {fmt(get(x, 'scores.performance.value'))} | "
                 f"{fmt(get(x, 'scores.performance.peak'))} | {eff} | "
                 f"{fmt(get(x, 'scores.responsiveness.value'))} | {short_date(x['last'])} |")
    L.append("")
    if any(not get(x, "scores.efficiency.power_based") for x in merged):
        L += ["> (부분) = 전력 센서 없이 측정. AC 연결 중인 노트북은 전력을 잴 수 없어 효율에 유휴 CPU와 유지율만 들어갑니다. "
              "전력까지 비교하려면 배터리로 `--tag battery` 측정을 하세요.", ""]
    if rankings:
        L += [f"#### 용도별 추천 ({POWER_KO.get(v['power'], v['power'])})", "",
              "| 용도 | 가중치 (성능/효율/반응성) | 순위 |", "|---|---|---|"]
        for (pid, name, wp, we, wr), rows in rankings:
            order = " → ".join(f"**{rank_label(r)}** {r['os']} ({r['total']:,.0f})" for r in rows)
            L.append(f"| {name} | {wp*100:.0f} / {we*100:.0f} / {wr*100:.0f} | {order} |")
        L += ["", "> 차이가 3 % 안이면 공동 순위입니다. 앱 호환성(Windows 전용 프로그램, 안티치트 게임, HWP)은 "
                  "점수에 없으니 따로 판단하세요."]
        if any(x["runs"] < 3 for x in merged):
            L.append("> 3회 미만으로 잰 OS가 있습니다. OS마다 3번 재면 순위가 더 믿을 만해집니다.")
        L.append("")
    elif len(merged) == 1:
        L += ["> 추천 순위는 같은 기계에서 OS가 2개 이상 측정되면 나타납니다.", ""]
    ids = [t["id"] for t in merged[0]["tests"]]
    L += ["<details><summary>테스트별 중간값</summary>", "",
          "| 테스트 | 단위 | " + " | ".join(x["os"] for x in merged) + " |", "|---|---|" + "---:|" * len(merged)]
    for tid in ids:
        vals, unit, higher = [], "", True
        for x in merged:
            t = next((t for t in x["tests"] if t.get("id") == tid), {})
            unit, higher = t.get("unit", unit), t.get("direction") == "higher_is_better"
            vals.append(t.get("value") if t.get("status") == "ok" else None)
        nums = [n for n in vals if isinstance(n, (int, float))]
        best = (max(nums) if higher else min(nums)) if len(nums) > 1 else None
        cells = [f"**{fmt(n)}**" if n is not None and n == best else fmt(n) for n in vals]
        L.append(f"| {tid} | {unit} | " + " | ".join(cells) + " |")
    L += ["", "</details>", ""]
    return L


def markdown(machines, total, now):
    L = ["# Tenbin 결과 보고서", "",
         f"_자동 생성 {now} UTC · 결과 {total}개 · 기계 {len(machines)}대 · "
         "결과 파일이 올라올 때마다 GitHub Actions가 다시 만듭니다._", ""]
    if not machines:
        L += ["아직 결과가 없습니다. PC에서 `tenbin run` 후 `tenbin sync`를 실행하세요.", ""]
    for m in machines:
        L += [f"## {m['name']}", "",
              f"하드웨어 지문 `{m['fingerprint']}` · 비교 프로필 `{m['profile']}` · OS마다 최근 측정의 중간값", ""]
        mem = get(m, "details.memory.summary")
        gpus = ", ".join(g.get("name", "") for g in (get(m, "details.gpus") or []))
        if mem or gpus:
            L += [f"메모리 {mem or '-'} · GPU {gpus or '-'}", ""]
        for v in m["views"]:
            L += md_view(v)
        if m["stress"]:
            L += ["### 고부하 스트레스", "",
                  "| 날짜 | OS | 이름표 | 시간 | 계산 오류 | 유지율 | 스로틀 시작 | 안정 클럭 | 안정 / 최고 온도 | 안정 전력 | 지연 p99 |",
                  "|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
            for d in m["stress"][:10]:
                err = test_value(d, "stress.errors")
                err_s = "-" if err is None else ("0 (안정)" if err == 0 else f"**{err:.0f} (불안정)**")
                L.append(
                    f"| {short_date(get(d, 'run.started_at'))} | {os_name(d)} | {get(d, 'run.label') or '-'} | "
                    f"{fmt((get(d, 'run.stress_s') or 0) / 60, 0)}분 | {err_s} | "
                    f"{fmt(test_value(d, 'stress.retention'))} % | "
                    f"{fmt(test_value(d, 'stress.retention', 'throttle_after_s'))} s | "
                    f"{fmt(test_value(d, 'stress.retention', 'steady_freq_mhz'))} MHz | "
                    f"{fmt(test_value(d, 'stress.retention', 'steady_temp_c'))} / "
                    f"{fmt(test_value(d, 'stress.retention', 'max_temp_c'))} °C | "
                    f"{fmt(test_value(d, 'stress.retention', 'steady_power_w'))} W | "
                    f"{fmt(test_value(d, 'stress.latency_p99'))} µs |")
            L.append("")
        L += ["### 최근 측정", "", "| 날짜 (UTC) | 프로필 | 전원 | OS | 이름표 | 성능 | 효율 | 반응성 |",
              "|---|---|---|---|---|---:|---:|---:|"]
        for d in list(reversed(m["docs"]))[:15]:
            L.append(f"| {short_date(get(d, 'run.started_at'))} | {get(d, 'run.profile')} | "
                     f"{POWER_KO.get(power_of(d), power_of(d))} | {os_name(d)} | "
                     f"{get(d, 'run.label') or '-'} | {fmt(get(d, 'scores.performance.value'))} | "
                     f"{fmt(get(d, 'scores.efficiency.value'))} | {fmt(get(d, 'scores.responsiveness.value'))} |")
        L.append("")
    L += ["---", "", "**사용법** — PC에서 측정: `tenbin run --label \"이름\"` → 올리기: `tenbin sync` → 이 페이지가 1분 안에 갱신됩니다. "
          "설정 방법: [Tenbin docs/sync.md](https://github.com/SEJIN0523/Tenbin/blob/main/docs/sync.md)", "",
          "파일: [`report/index.html`](report/index.html) (내려받아 브라우저로 열기) · "
          "[`report/runs.csv`](report/runs.csv) · [`report/tests.csv`](report/tests.csv) · "
          "SQLite DB는 Actions 실행의 Artifacts(`tenbin-report`)에 있습니다.", ""]
    return "\n".join(L)


def html_page(machines, total, now):
    e = html.escape

    def bar(v, color):
        w = 0 if not isinstance(v, (int, float)) else max(2, min(100, v / 20))
        return (f'<div class="bar"><div style="width:{w:.0f}%;background:{color}"></div>'
                f'<i></i></div><b class="num">{e(fmt(v))}</b>')

    parts = []
    for m in machines:
        parts.append(f"<section><h2>{e(m['name'])}</h2><p class=sub>지문 {e(m['fingerprint'])} · 프로필 "
                     f"{e(str(m['profile']))} · OS마다 최근 측정의 중간값</p>")
        for v in m["views"]:
            pw = POWER_KO.get(v["power"], v["power"])
            parts.append(f"<h3>{e(pw)}</h3><div class=cards>")
            for x in v["merged"]:
                rows = "".join(f"<div class=row><span>{CAT_KO[c]}</span>{bar(get(x, f'scores.{c}.value'), COLORS[c])}</div>"
                               for c in CATS)
                part = "" if get(x, "scores.efficiency.power_based") else " · 효율 부분"
                parts.append(f"<div class=card><h3>{e(x['os'])}</h3><p class=sub>{x['runs']}회{part} · 마지막 "
                             f"{e(short_date(x['last']))}</p>{rows}</div>")
            parts.append("</div>")
            if v["rankings"]:
                parts.append(f"<h3>용도별 추천 ({e(pw)})</h3><table><tr><th>용도</th><th>1순위부터</th></tr>")
                for (pid, name, wp, we, wr), rows in v["rankings"]:
                    order = " → ".join(f"<b>{e(rank_label(r))}</b> {e(r['os'])} <span class=num>({r['total']:,.0f})</span>"
                                       for r in rows)
                    parts.append(f"<tr><td>{e(name)}<br><small>{wp*100:.0f}/{we*100:.0f}/{wr*100:.0f}</small></td>"
                                 f"<td>{order}</td></tr>")
                parts.append("</table><p class=sub>3 % 안의 차이는 공동 순위. 앱 호환성은 점수에 없습니다.</p>")
        parts.append("<h3>최근 측정</h3><table><tr><th>날짜 (UTC)</th><th>프로필</th><th>전원</th><th>OS</th><th>이름표</th>"
                     "<th>성능</th><th>효율</th><th>반응성</th></tr>")
        for d in list(reversed(m["docs"]))[:25]:
            parts.append("<tr>" + "".join(f"<td>{e(str(v))}</td>" for v in (
                short_date(get(d, "run.started_at")), get(d, "run.profile"), POWER_KO.get(power_of(d), power_of(d)),
                os_name(d), get(d, "run.label") or "-",
                fmt(get(d, "scores.performance.value")), fmt(get(d, "scores.efficiency.value")),
                fmt(get(d, "scores.responsiveness.value")))) + "</tr>")
        parts.append("</table></section>")
    body = "".join(parts) or "<p>아직 결과가 없습니다.</p>"
    return f"""<!doctype html><html lang="ko"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Tenbin 결과 보고서</title>
<link href="https://fonts.googleapis.com/css2?family=IBM+Plex+Sans+KR:wght@400;600;700&family=Space+Grotesk:wght@600;700&display=swap" rel="stylesheet">
<style>
body{{margin:0;background:#EEF0F3;color:#15171C;font-family:'IBM Plex Sans KR',system-ui,sans-serif}}
header{{background:#15171C;color:#F2F3F5;padding:24px 32px}}header h1{{margin:0;font-family:'Space Grotesk',sans-serif}}
main{{max-width:1180px;margin:0 auto;padding:24px 20px 48px}}
section{{background:#fff;border:1px solid #E2E5EA;border-radius:16px;padding:20px 24px;margin-bottom:20px}}
h2{{margin:0 0 4px}}.sub{{color:#5B6270;font-size:13px;margin:4px 0 12px}}
.cards{{display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:12px}}
.card{{border:1px solid #E2E5EA;border-radius:12px;padding:14px 16px}}.card h3{{margin:0}}
.row{{display:grid;grid-template-columns:56px 1fr 56px;align-items:center;gap:8px;font-size:13px;margin:6px 0}}
.bar{{position:relative;height:8px;background:#EEF0F3;border-radius:4px}}.bar div{{height:8px;border-radius:4px}}
.bar i{{position:absolute;left:50%;top:-4px;width:2px;height:16px;background:#15171C}}
.num{{font-family:'Space Grotesk',sans-serif;font-variant-numeric:tabular-nums;text-align:right}}
table{{border-collapse:collapse;width:100%;font-size:14px;margin:8px 0}}th,td{{text-align:left;padding:7px 8px;border-top:1px solid #F0F1F4;vertical-align:top}}
th{{color:#5B6270;font-weight:600}}
</style></head><body><header><h1>Tenbin</h1><div class=sub style="color:#C9CDD6">결과 {total}개 · {e(now)} UTC 생성 · 막대 가운데 선 = 기준 1000</div></header>
<main>{body}</main></body></html>
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("runs_dir")
    ap.add_argument("--out", default="report")
    ap.add_argument("--readme", help="also write the Markdown report to this file")
    ap.add_argument("--runs", type=int, default=3, help="newest runs per OS to merge (default 3)")
    a = ap.parse_args()

    docs = load(a.runs_dir)
    machines = analyse(docs, a.runs)
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    now = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M")
    write_db(docs, out / "tenbin.db")
    write_csv(docs, out)
    (out / "index.html").write_text(html_page(machines, len(docs), now), encoding="utf-8")
    md = markdown(machines, len(docs), now)
    if a.readme:
        pathlib.Path(a.readme).write_text(md, encoding="utf-8")
    print(f"{len(docs)} result(s), {len(machines)} machine(s) -> {out}/")
    return 0


if __name__ == "__main__":
    sys.exit(main())
