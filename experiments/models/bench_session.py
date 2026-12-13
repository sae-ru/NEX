#!/usr/bin/env python3
"""Run paired, warmed host-to-host inference sessions, using the same model and fixtures."""
import hashlib
import json
import os
from pathlib import Path
import random
import statistics
import subprocess
import argparse

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def summarize(rows, frames, blocks):
    """Use launches as independent units, even in long sessions."""
    if type(frames) is not int or frames not in (1, 8):
        raise ValueError("expected one or eight frames per call")
    if type(blocks) is not int or not 1 <= blocks <= 32:
        raise ValueError("expected 1 to 32 blocks")
    calls = 320 // frames
    if not isinstance(rows, list) or len(rows) < 2:
        raise ValueError("expected at least two pairs")
    for row in rows:
        for key in ('cpp', 'nex'):
            ns = row.get(key) if isinstance(row, dict) else None
            if (not isinstance(ns, list) or len(ns) != blocks * calls or
                    not all(type(v) is int and 0 < v < 2**63 for v in ns)):
                raise ValueError(f"invalid {key} sample series")

    med = statistics.median

    def compare(span):
        times = {k: [med(r[k][span]) for r in rows] for k in ('cpp', 'nex')}
        ratios = [n/c for n, c in zip(times['nex'], times['cpp'])]
        return dict(median_us={k: med(v)/(1000*frames) for k, v in times.items()},
                    ratio=med(ratios)), ratios, times

    full, ratios, times = compare(slice(None))
    rng = random.Random(216)
    boot = sorted(med(rng.choices(ratios, k=len(rows))) for _ in range(10000))
    jitter = {}
    for key, launches in times.items():
        center = med(launches)
        jitter[key] = med(abs(v-center) for v in launches)/center
    # Block positions show changing latency within a launch. They never
    # change the confidence interval or exclude part of a run.
    trend = [compare(slice(i*calls, (i+1)*calls))[0] for i in range(blocks)]
    return dict(**full, ci95=[boot[249], boot[9749]], ratios=ratios,
                by_order={'cpp_first': med(ratios[::2]), 'nex_first': med(ratios[1::2])},
                relative_mad=jitter, block_medians=trend)


def measure(commands, rounds=10, frames=1, cpu=None, blocks=1):
    if type(blocks) is not int or not 1 <= blocks <= 32:
        raise ValueError('choose 1 to 32 measured blocks')
    if rounds < 2 or frames not in (1, 8):
        raise ValueError('at least two rounds, with one or eight frames')
    if cpu is not None:
        if not hasattr(os, 'sched_getaffinity') or cpu not in os.sched_getaffinity(0):
            raise ValueError('choose an available Linux CPU')
        # Pin both children, never change the caller or system CPU policy.
        commands = {k: ['taskset','-c',str(cpu),*cmd] for k,cmd in commands.items()}
    if sha('model.bin') != sha('bundle/model.bin'):
        raise ValueError('reference and NEX models differ')
    env = dict(os.environ, NEX_FILES_ROOT=str(Path.cwd()))
    env.pop("NEX_MODEL_TRACE_FILE", None)
    rows = []
    for cycle in range(rounds):
        row = {}
        for key in (['cpp', 'nex'] if cycle % 2 == 0 else ['nex', 'cpp']):
            run = subprocess.run(commands[key], env=env, capture_output=True, text=True, errors='replace', timeout=120)
            samples = [int(s) for s in run.stdout.splitlines() if s.isdecimal()]
            if run.returncode or len(samples) != blocks * 320 // frames or min(samples) <= 0:
                raise RuntimeError((key, run.returncode, run.stdout[-240:], run.stderr[:600]))
            row[key] = samples
            hashes = {p: sha(p) for p in ['x0','x1','y0','y1','bundle/model.bin']}
            if not rows and key == 'cpp':
                original = hashes
            if hashes != original or hashes['y0']==hashes['y1']:
                raise ValueError('inputs, model or oracle changed')
        rows.append(row)
    return dict(frames=frames, blocks=blocks, rounds=rounds, cpu=cpu,
                **summarize(rows, frames, blocks),
                files=original, manifest=sha('bundle/manifest.json'), binary=sha('bench'),
                cpp=sha('direct'), samples_ns=rows)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--batch", action="store_true")
    parser.add_argument("--rounds", type=int, default=10)
    parser.add_argument("--cpu", type=int, help="same logical CPU for both runners (Linux and WSL)")
    parser.add_argument("--summary", action="store_true",
                        help="recompute an existing report from its samples without running the model")
    args = parser.parse_args()
    if args.summary:
        try:
            saved = json.loads(args.output.read_bytes())
            samples = saved["samples_ns"]
            result = summarize(samples, saved.get("frames", 1), saved.get("blocks", 1))
            if saved.get("rounds", len(samples)) != len(samples):
                raise ValueError("incomplete paired launch count")
        except (OSError, KeyError, TypeError, ValueError) as error:
            parser.error(str(error))
        print(json.dumps(result))
        raise SystemExit(0)
    if args.rounds < 2 or args.output.exists():
        parser.error("choose a fresh output and at least two rounds")
    commands = {'cpp': ['./direct'], 'nex': ['./bench', '--nex-foreign', 'host.json']}
    receipt = Path("preparation.json")
    details = json.loads(receipt.read_bytes()) if receipt.exists() else {}
    frames = 8 if args.batch else 1
    if details.get("benchmark_frames_per_call", frames) != frames:
        parser.error("use the same --batch setting as preparation")
    result = measure(commands, args.rounds, frames, args.cpu, details.get("benchmark_blocks", 1))
    with open(args.output, 'x') as f:
        json.dump(result, f)
    print(json.dumps({k: result[k] for k in ['median_us','ratio','ci95']}))
