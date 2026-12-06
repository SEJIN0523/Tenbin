#!/usr/bin/env python3
"""Make a small results library for GUI screenshots in CI.

usage: make_demo_library.py OUT_DIR RESULT.json [...]

Copies the given (real) results as "Linux" runs and adds a second, made-up
OS ("Windows 11 DEMO") with slower responsiveness and file handling, so the
compare and recommend screens have two systems. Clearly labelled DEMO.
"""
import copy
import json
import pathlib
import random
import sys


def main(out, files):
    out = pathlib.Path(out)
    for i, f in enumerate(files):
        d = json.loads(pathlib.Path(f).read_text(encoding="utf-8"))
        fp = d["system"]["hardware"]["fingerprint"]
        dst = out / "runs" / fp
        dst.mkdir(parents=True, exist_ok=True)
        d["run"]["label"] = "Linux DEMO"
        (dst / f"linux-{i}.json").write_text(json.dumps(d), encoding="utf-8")

        w = copy.deepcopy(d)
        w["run"]["id"] = "%016x" % random.getrandbits(64)
        w["run"]["label"] = "Windows DEMO"
        w["run"]["started_at"] = w["run"]["started_at"][:11] + "00" + w["run"]["started_at"][13:]
        w["system"]["os"].update({"family": "windows", "id": "windows", "variant": "Professional",
                                  "name": "Windows 11", "pretty_name": "Windows 11 Pro 24H2 (DEMO)",
                                  "desktop": "explorer", "session_type": None})
        slow = {"resp.timer_sleep": 14.0, "resp.wake_under_load": 2.6, "resp.process_spawn": 3.5,
                "resp.thread_spawn": 2.5, "fs.small_files": 0.18, "eff.idle_cpu": 4.0, "mem.page_fault": 0.7}
        for t in w["tests"]:
            k = slow.get(t["id"])
            if k and isinstance(t.get("value"), (int, float)):
                t["value"] *= k
                if t.get("stats"):
                    for s in ("median", "mean", "min", "max", "p05", "p95", "p99"):
                        if isinstance(t["stats"].get(s), (int, float)):
                            t["stats"][s] *= k
        (dst / f"windows-{i}.json").write_text(json.dumps(w), encoding="utf-8")
    print("demo library:", out)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    main(sys.argv[1], sys.argv[2:])
