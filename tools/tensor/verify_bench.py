"""Recompute paired performance gates from raw tensor benchmarks."""
import argparse
import json
from pathlib import Path
from statistics import median


def verify(report):
    rows = report["samples_ns"]
    if len(rows) < 5 or len(rows) != report.get("rounds", 5):
        raise ValueError("need at least five complete rounds")
    size = report.get("count", 160)  # Earlier RKNN reports used 160 calls.
    if type(size) is not int or size < 1:
        raise ValueError("invalid number of samples")
    medians = {lang: [] for lang in ("cpp", "nex", "python")}
    for row in rows:
        if set(row) != set(medians):
            raise ValueError("expected NEX, direct C++ and Python")
        for key, series in row.items():
            if len(series) != size or any(type(ns) is not int or ns <= 0 for ns in series):
                raise ValueError("invalid sample count or time")
            medians[key].append(median(series))
    ratios = [a / b for a, b in zip(medians["nex"], medians["cpp"])]
    if report["ratios"] != ratios or report["ratio"] != median(ratios):
        raise ValueError("stored ratios differ from raw samples")
    elapsed = {k: median(v) / 1000 for k, v in medians.items()}
    if any(abs(report["median_us"][k] - v) > 0.00051 for k, v in elapsed.items()):
        raise ValueError("stored times differ from raw samples")
    passed = sum(r <= 1.05 for r in ratios)
    ok = median(ratios) <= 1.05 and passed * 5 >= 4 * len(rows)
    if report["within_5_percent"] is not ok:
        raise ValueError("stored decision differs from measured decision")
    return {"median_us": elapsed, "delta_percent": (median(ratios) - 1) * 100,
            "passed": passed, "rounds": len(rows), "count": size,
            "worst_delta_percent": (max(ratios) - 1) * 100, "ok": ok}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", nargs="+", type=Path)
    parser.add_argument("--every-round", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.reports:
        result = verify(json.loads(path.read_text(encoding="utf-8")))
        if args.every_round:
            result["ok"] = result["passed"] == result["rounds"]
        print(json.dumps(dict(report=str(path), **result)))
        failed |= not result["ok"]
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
