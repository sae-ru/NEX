"""Verify all twelve trial receipts and compute the predeclared SDK decision."""
import argparse
from datetime import datetime, timedelta
import json
import math
from pathlib import Path
import re

import campaign


ARMS = ("plain", "brief")
TIMES = ("packet_seconds", "agent_seconds", "end_to_end_seconds")
TOKENS = ("input_tokens", "cached_input_tokens", "uncached_input_tokens",
          "output_tokens", "total_tokens", "uncached_input_plus_output")
PILOT = campaign.pilot


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load(path):
    return json.loads(path.read_bytes())


def hex_digest(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9a-f]{64}", value), "invalid SHA256")
    return value


def check_protocol(protocol):
    paths = [Path(campaign.__file__), campaign.HERE / "README.md", Path(campaign.prior.__file__),
             Path(PILOT.__file__), Path(campaign.prior.fixture.__file__),
             *(Path(m.__file__) for m in campaign.CASES.values())]
    sources = {p.relative_to(campaign.prior.ROOT).as_posix(): PILOT.digest(p) for p in paths}
    intended = {"order": json.loads(json.dumps(campaign.ORDER)), "model": campaign.prior.MODEL,
                "source_hashes": sources, "timeout": campaign.TIMEOUT, "policy": campaign.prior.POLICY,
                "min_speedup": 0.15, "prompt": campaign.PROMPT}
    require(all(protocol[k] == v for k, v in intended.items()), "campaign source or design differs from protocol")
    require(re.fullmatch(r"[0-9a-f]{40}", protocol["source_base"]), "invalid base revision")
    require(re.fullmatch(r"[A-Za-z0-9_ .+\-]{1,100}", protocol["cli_version"]), "invalid CLI version")
    return dict(intended, source_base=protocol["source_base"], cli_version=protocol["cli_version"],
                cli_sha256=hex_digest(protocol["cli_sha256"]), sdk_sha256=hex_digest(protocol["sdk_sha256"]))


def check_grade(grade, case):
    require(type(grade["ok"]) is bool, "invalid verification status")
    if "reason" in grade:
        names = set(case.SOURCES) | {"entry.nex", "nex", "nex.json", "README.md"}
        require(not grade["ok"] and grade["reason"] in ("invalid source", "protected file changed")
                and grade["file"] in names, "invalid verification rejection")
        return {k: grade[k] for k in ("ok", "reason", "file")}
    changed = grade["changed"]
    require(isinstance(changed, list) and len(changed) == len(set(changed))
            and set(changed) <= case.SOURCES.keys(), "unknown or duplicate source")
    require(grade["held_out"] == case.HELD_OUT, "held-out case count changed")
    checks = {}
    for name in ("visible", "hidden"):
        item = grade["checks"][name]
        code = item.get("code")
        require(type(item["ok"]) is bool and (code is None or re.fullmatch(r"[A-Z][A-Z0-9_]*", code)),
                "invalid compiler check")
        checks[name] = {"ok": item["ok"], "code": code}
        if "exit" in item:
            require(type(item["exit"]) is int, "invalid compiler exit")
            checks[name]["exit"] = item["exit"]
        if item["ok"]:
            require(item.get("exit") == 0, "failed subprocess reported a passed test")
    require(all(c["ok"] for c in checks.values()) == grade["ok"], "inconsistent grade")
    return {"ok": grade["ok"], "changed": changed, "held_out": case.HELD_OUT, "checks": checks}


def check_controls(data):
    require(set(data) == campaign.CASES.keys(), "incorrect set of controls")
    controls = {}
    for task, case in campaign.CASES.items():
        record = data[task]
        starter, fixed = (check_grade(record[k], case) for k in ("starter", "fixed"))
        comparison = {k: record["comparison"][k] for k in ("type", "operator", "left", "right")}
        require(all(not c["ok"] and c["code"] == "E_ASSERT" for c in starter["checks"].values())
                and not starter["changed"] and fixed["ok"] and set(fixed["changed"]) == set(case.FIXED),
                "incorrect control outcome")
        require(comparison["type"] == "i64" and comparison["operator"] == "=="
                and all(re.fullmatch(r"-?\d+", comparison[k]) for k in ("left", "right"))
                and comparison["left"] != comparison["right"], "invalid control comparison")
        require(record["selected_file"] in case.SOURCES and re.fullmatch(r"\w+(?:::\w+)+", record["selected"]),
                "unknown SDK selection")
        controls[task] = dict(starter=starter, fixed=fixed, comparison=comparison,
                              selected=record["selected"], selected_file=record["selected_file"])
    return controls


def token_metrics(usage):
    values = dict.fromkeys(TOKENS)
    if usage is None:
        return values
    inp, out, cache = usage["input_tokens"], usage["output_tokens"], usage.get("cached_input_tokens")
    require(all(type(x) is int and x >= 0 for x in (inp, out)), "invalid token count")
    values.update(input_tokens=inp, output_tokens=out, total_tokens=inp + out)
    if cache is not None:
        require(type(cache) is int and 0 <= cache <= inp, "invalid cached input")
        values.update(cached_input_tokens=cache, uncached_input_tokens=inp-cache,
                      uncached_input_plus_output=inp-cache+out)
    return values


def summary(rows):
    accepted = sum(r["accepted"] for r in rows)
    result = {}
    for key in (*TIMES, *TOKENS):
        vals = [r["metrics"][key] for r in rows if r["metrics"][key] is not None]
        measured = round(math.fsum(vals), 3) if key in TIMES else sum(vals)
        total = measured if len(vals) == len(rows) else None
        result[key] = {"observed_attempts": len(vals), "observed_sum": measured, "total": total,
                       "per_accepted": round(total / accepted, 6) if accepted and total is not None else None}
    return {"attempts": len(rows), "accepted": accepted, "metrics": result}


def gate(groups, per_task):
    plain, brief = (groups[arm] for arm in ARMS)
    complete = all(g["metrics"]["uncached_input_plus_output"]["observed_attempts"] == g["attempts"]
                   for g in groups.values())
    available = all(g["accepted"] > 0 for g in groups.values())
    covered = all(g["accepted"] > 0 for t in per_task.values() for g in t.values())
    acceptance = all(t["brief"]["accepted"] >= t["plain"]["accepted"] for t in per_task.values())
    time_ok = gross_ok = time_saving = token_saving = None
    if available:
        # Compute the 15% boundary using integer milliseconds, before rounding the means.
        p_ms, b_ms = (round(g["metrics"]["end_to_end_seconds"]["total"] * 1000) for g in (plain, brief))
        p, b = p_ms * brief["accepted"], b_ms * plain["accepted"]
        require(p > 0, "no measured reference time")
        time_ok = 100 * b <= 85 * p
        time_saving = round(100 * (p-b) / p, 6)
        p_tokens, b_tokens = (g["metrics"]["total_tokens"]["total"] for g in (plain, brief))
        if p_tokens is not None and b_tokens is not None:
            p, b = p_tokens * brief["accepted"], b_tokens * plain["accepted"]
            gross_ok = b <= p
            token_saving = round(100 * (p-b) / p, 6) if p else None
    return {"met": bool(complete and covered and acceptance and time_ok and gross_ok),
            "acceptance_preserved_each_task": acceptance, "accepted_observations_each_cell": covered,
            "complete_token_and_cache_usage": complete, "time_reduced_at_least_15pct": time_ok,
            "gross_tokens_did_not_increase": gross_ok, "time_saving_pct": time_saving,
            "gross_tokens_saving_pct": token_saving}


def check_prompt(folder, receipt, control, case):
    packet = (folder / "prompt.txt").read_bytes()
    require(receipt["prompt_sha256"] == PILOT.sha(packet) and packet.startswith(campaign.PROMPT.encode()),
            "prompt bytes changed")
    diagnostic, marker, context = packet[len(campaign.PROMPT.encode()):].partition(b"\nSDK repair context:\n")
    require(PILOT.sha(diagnostic) == receipt["diagnostic_sha256"], "diagnostic bytes changed")
    failure = json.loads(diagnostic)
    info = failure["test_failure"]
    require(failure["code"] == "E_ASSERT" and info["comparison"] == control["comparison"]
            and info["symbol"] == campaign.test_symbol(case.VISIBLE, "regression"), "different initial failure")
    expected = receipt["arm"] == "brief"
    require(bool(marker) == expected and len(context) == receipt["context_bytes"]
            and (PILOT.sha(context) if expected else None) == receipt["context_sha256"], "different brief exposure")
    if expected:
        brief = json.loads(context)
        require(brief["file"] == control["selected_file"] and brief["symbol"] == control["selected"]
                and brief["source"] and brief["source"] in case.SOURCES[brief["file"]],
                "brief is not from the selected application function")
        callees = filter(None, (campaign.callee_name(x) for x in brief["callees"][:3]))
        commands = [["./nex", "context", campaign.ENTRY, "--kind", "brief", "--symbol", s, "--json"] for s in callees]
        require(brief["inspect"] == commands, "unexpected follow-up commands")


def check_trial(folder, block, position, task, arm, control):
    record = load(folder / "result.json")
    start_record = load(folder / "start.json")
    case = campaign.CASES[task]
    keys = ("block", "position", "task", "arm", "started_utc", "starter_sha256")
    require(start_record == {k: record[k] for k in keys}
            and (record["block"], record["position"], record["task"], record["arm"]) == (block, position, task, arm),
            "receipt does not match assigned slot")
    start = datetime.fromisoformat(record["started_utc"].replace("Z", "+00:00"))
    require(start.utcoffset() == timedelta(0), "expected UTC start")
    raw = folder / "raw.jsonl"
    require(record["raw_sha256"] == PILOT.digest(raw) and record["patch_sha256"] == PILOT.digest(folder/"candidate.patch"),
            "raw transcript or patch digest mismatch")
    metered = PILOT.metering(raw)
    require(all(record[k] == v for k, v in metered.items()), "usage disagrees with raw transcript")
    grade = check_grade(record["acceptance"], case)
    require(type(record["exit_code"]) is int and type(record["timed_out"]) is bool, "invalid process status")
    ok = bool(grade["ok"] and record["exit_code"] == 0 and not record["timed_out"]
              and metered["events"].get("turn.completed") == 1 and not metered["events"].get("turn.failed"))
    require(record["accepted"] is ok, "inconsistent acceptance verdict")
    check_prompt(folder, record, control, case)
    metrics = token_metrics(metered["usage"])
    for key in TIMES:
        value = record[key]
        require(type(value) in (int, float) and math.isfinite(value) and value >= 0, "invalid duration")
        metrics[key] = value
    require(metrics["end_to_end_seconds"] + .002 >= metrics["agent_seconds"] + metrics["packet_seconds"],
            "inconsistent elapsed time")
    fields = (*keys, "raw_sha256", "patch_sha256", "prompt_sha256", "diagnostic_sha256", "context_bytes",
              "context_sha256", "timed_out", "exit_code")
    public = {k: record[k] for k in fields}
    hex_digest(public["starter_sha256"])
    raw_usage = metered["usage"]
    usage_keys = ("input_tokens", "cached_input_tokens", "cache_write_input_tokens", "output_tokens", "reasoning_output_tokens")
    usage = None if raw_usage is None else {k: raw_usage[k] for k in usage_keys if k in raw_usage}
    return start, dict(public, acceptance=grade, accepted=ok, metrics=metrics, usage=usage)


def analyze(directory):
    protocol = check_protocol(load(directory / "protocol.json"))
    controls = check_controls(load(directory / "controls.json"))
    order = [(b, p, t, a) for b, slots in enumerate(campaign.ORDER, 1) for p, (t, a) in enumerate(slots, 1)]
    folders = {f"b{b}-{p}-{t}-{a}" for b, p, t, a in order}
    require({x.parent.name for x in directory.glob("*/result.json")} == folders, "incomplete or duplicate trials")
    rows, pins = [], {}
    previous_end = None
    for block, position, task, arm in order:
        folder = directory / f"b{block}-{position}-{task}-{arm}"
        start, row = check_trial(folder, block, position, task, arm, controls[task])
        require(previous_end is None or start + timedelta(milliseconds=1) >= previous_end, "overlapping trial times")
        previous_end = start + timedelta(seconds=row["metrics"]["end_to_end_seconds"])
        ident = row["starter_sha256"], row["diagnostic_sha256"]
        require(pins.setdefault(task, ident) == ident, "changed starter or diagnostic between conditions")
        ident = row["prompt_sha256"], row["context_sha256"], row["context_bytes"]
        require(pins.setdefault((task, arm), ident) == ident, "changed packet between replicates")
        rows.append(row)
    by_arm = {a: summary([r for r in rows if r["arm"] == a]) for a in ARMS}
    by_task = {t: {a: summary([r for r in rows if r["task"] == t and r["arm"] == a]) for a in ARMS}
               for t in campaign.CASES}
    return {"schema": "nex.codex-repair-brief-results/1", "protocol": protocol, "controls": controls,
            "trials": rows, "by_arm": by_arm, "by_task": by_task, "gate": gate(by_arm, by_task),
            "currency_cost": None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        result = analyze(args.input)
        with args.output.open("x", encoding="utf-8") as out:
            json.dump(result, out, indent=2, allow_nan=False, ensure_ascii=False)
            out.write("\n")
    except (KeyError, OSError, TypeError, ValueError) as exc:
        parser.exit(1, str(exc) + "\n")


if __name__ == "__main__":
    main()
