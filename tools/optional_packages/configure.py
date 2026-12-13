"""Prepare POSIX launchers from an operator-owned policy. No package installation or network calls."""
import argparse
import json
import os
from pathlib import Path
import sys

from worker import ACTIONS, FILE_TOOLS


def configure(policy_file, folder):
    policy = policy_file.resolve(strict=True)
    data = json.loads(policy.read_text(encoding="utf8"))
    if not isinstance(data, dict) or not data or not data.keys() <= ACTIONS:
        raise ValueError("unknown or empty adapter selection")
    if os.name != "posix" or any(c.isspace() for c in sys.executable):
        raise ValueError("select a POSIX interpreter without whitespace in its path")
    for kind, item in data.items():
        if not isinstance(item, dict):
            raise ValueError("expected a settings object for " + kind)
        if kind in FILE_TOOLS and not Path(item["root"]).is_absolute():
            raise ValueError("file adapters need an absolute read root")
    folder.mkdir(mode=0o700, exist_ok=False)
    code = Path(__file__).with_name("worker.py").read_text(encoding="utf8")
    grants = {}
    for kind in sorted(data):
        launcher = folder / kind.lower()
        launcher.write_text(f"#!{sys.executable} -I\n" + code +
                            f"\nrun({kind!r}, {str(policy)!r})\n", encoding="utf8")
        launcher.chmod(0o700)
        grants["NEX_PROCESS_TOOL_NEX_" + kind] = str(launcher.resolve())
    return grants


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("policy", type=Path)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    print(json.dumps(configure(args.policy, args.directory), indent=2))
