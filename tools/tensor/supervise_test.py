"""Exercise timeout, restart budget and argument forwarding, on POSIX or Win32."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    marker = Path(tmp) / "worker started"
    arg = 'a b "no shell" &\\'
    code = ("import pathlib,sys,time\n"
            "assert sys.argv[2]==" + repr(arg) + "\n"
            "m=pathlib.Path(sys.argv[1])\n"
            "if not m.exists(): m.touch();time.sleep(15)\n")
    cmd = [sys.argv[1], "--timeout-ms", "1200", "--restarts", "1", "--backoff-ms", "5",
           "--", sys.executable, "-c", code, str(marker), arg]
    trial = subprocess.run(cmd, timeout=6, text=True, capture_output=True)
    assert trial.returncode == 0 and marker.exists(), trial
    assert [json.loads(x) for x in trial.stderr.splitlines()] == [
        dict(attempt=1, exit=124, timeout=True), dict(attempt=2, exit=0, timeout=False)]
    trial = subprocess.run(cmd[:8] + [sys.executable, "-c", "import time;time.sleep(15)"],
                           timeout=6, text=True, capture_output=True)
    assert trial.returncode == 124 and len(trial.stderr.splitlines()) == 2, trial
    print("isolation, bounded recovery and argument forwarding OK")
