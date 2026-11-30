"""Measure one independent Codex repair per condition; report incomplete usage explicitly."""
import argparse
import difflib
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "codex-multimodule"))
import run as previous

START = HERE / "starter"
PRODUCTION = {"app.nex", "cards.nex", "board.nex", "receipts.nex"}
PROMPT = """Fix the reported incident in this unfamiliar NEX 0.30 task board. A delayed server response can undo a more recent move. Preserve the public contract in README.md and repair production code. Leave all tests, manifest, documentation and the SDK launcher unchanged. Run ./nex test checks.nex --json. Work only in this directory with these files and ./nex, without external sources or other trials. Give a short repair and verification summary. Initial SDK diagnostic follows.
"""
ORDER = ("brief", "plain")
LIMIT = 2  # A second fresh session is charged only if the first patch fails acceptance.
def save(path, obj):
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n")

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def process(argv, cwd, *, timeout=120):
    return subprocess.run(argv, cwd=cwd, capture_output=True, text=True, timeout=timeout)

def populate(root, nex):
    for source in START.iterdir():
        if source.is_file():
            shutil.copyfile(source, root/source.name)
    (root/"nex").write_text("#!/bin/sh\nexec " + shlex.quote(str(nex)) + ' "$@"\n')
    (root/"nex").chmod(0o700)

def grade(root, args):
    with tempfile.TemporaryDirectory(prefix="shift-check-") as tmp:
        check = Path(tmp)
        populate(check, args.nex)
        diff = []
        for file in list(check.iterdir()):
            submitted = root/file.name
            if not submitted.is_file() or submitted.is_symlink():
                return {"ok":False,"reason":"missing file","file":file.name}, ""
            if file.name not in PRODUCTION:
                if file.read_bytes() != submitted.read_bytes():
                    return {"ok":False,"reason":"protected file changed","file":file.name}, ""
            else:
                diff.extend(difflib.unified_diff(file.read_text().splitlines(True), submitted.read_text().splitlines(True),
                                                  fromfile="a/"+file.name,tofile="b/"+file.name))
                shutil.copyfile(submitted, file)
        shutil.copyfile(HERE/"acceptance.nex", check/"acceptance.nex")
        status = {}
        for name in ("checks", "acceptance"):
            run = process([args.nex,"test",name+".nex","--json"],check)
            data=json.loads(run.stdout)
            status[name]={"ok": run.returncode==0, "diagnostic":data.get("code"), "tests":data.get("tests"), "message":data.get("message")}
        web = check/"webdist"
        run = process([args.nex,"web","app.nex","--directory",web,"--json"],check)
        if run.returncode:
            status["web"]={"ok":False, "diagnostic":json.loads(run.stdout).get("code")}
        else:
            if (web/"package-lock.json").read_bytes() != (args.modules.parent/"package-lock.json").read_bytes():
                raise RuntimeError("Cached browser dependencies have a different lock")
            (web/"node_modules").symlink_to(args.modules, target_is_directory=True)
            build=process(["npm","run","build"],web)
            if build.returncode:
                raise RuntimeError((build.stdout+build.stderr)[-1800:])
            trial=process(["node",HERE/"browser.mjs",web/"dist",args.modules,args.chrome],check)
            if not trial.stdout.strip().startswith("{"):
                raise RuntimeError((trial.stderr+trial.stdout)[-2000:])
            status["web"]={"ok":trial.returncode==0,**json.loads(trial.stdout)}
        return {"ok":all(t["ok"] for t in status.values()),"checks":status}, "".join(diff)

def controls(args):
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="shift-before-") as tmp:
        root=Path(tmp)
        populate(root,args.nex)
        before,_=grade(root,args)
        source=root/"receipts.nex"
        source.write_text(source.read_text().replace("reply.edition > card.edition","reply.edition != card.edition"))
        after,_=grade(root,args)
        save(args.out/"controls.json", {"starter":before,"reference":after})
        for case in ("checks","acceptance"):
            assert before["checks"][case]["diagnostic"]=="E_ASSERT",before
        observed=before["checks"]["web"]["results"]
        assert len(observed)==2 and all(not r["pass"] and "Expected values" in r["detail"] and not r["faults"] for r in observed),observed
        assert after["ok"],after
    files = [f for f in START.iterdir() if f.is_file()] + [HERE/"acceptance.nex",HERE/"browser.mjs",Path(__file__)]
    save(args.out/"protocol.json",{"hashes":{str(f.relative_to(HERE)):sha(f) for f in files},"sdk_sha256":sha(args.nex),
        "cli":subprocess.check_output(["codex","--version"],text=True).strip(),"model":previous.MODEL,"policy":previous.POLICY,
        "source_language":"0.30","order":ORDER,"max_attempts_each":LIMIT,"prompt":PROMPT,
        "criterion":"unchanged visible and held-out NEX tests and both headless Chrome scenarios on rebuilt release JS",
        "measure":"sum input_tokens (includes cached_input_tokens) plus output_tokens across attempts / accepted fixes"})
    print("Starter failed and reference passed in all three gates.",flush=True)

def measure(args):
    protocol=json.loads((args.out/"protocol.json").read_text())
    assert all(sha(HERE/path)==digest for path,digest in protocol["hashes"].items())
    assert protocol["sdk_sha256"]==sha(args.nex)
    env={k:os.environ[k] for k in ("HOME","PATH","TMPDIR","LANG","LC_ALL","USER","SHELL","LOGNAME") if k in os.environ}
    env["NO_COLOR"]="1"
    for arm in ORDER:
        feedback=""
        for attempt in range(1,LIMIT+1):
            dest=args.out/(arm+"-"+str(attempt))
            dest.mkdir()
            with tempfile.TemporaryDirectory(prefix="shift-board-") as tmp:
                root=Path(tmp)
                populate(root,args.nex)
                run=process([args.nex,"test","checks.nex","--json"],root)
                ordinary=json.loads(run.stdout)
                assert run.returncode and ordinary["code"]=="E_ASSERT"
                extra=""
                if arm=="brief":
                    run=process([args.nex,"test","checks.nex","--repair-context","--json"],root)
                    packet=json.loads(run.stdout)
                    assert packet["code"]=="E_ASSERT" and packet["operation_site"]==ordinary["operation_site"]
                    extra="\nSDK repair context:\n"+json.dumps(packet["repair_context"],separators=(",",":"))
                prompt=PROMPT+json.dumps(ordinary,separators=(",",":"))+extra+feedback
                (dest/"prompt.txt").write_text(prompt)
                raw=dest/"events.jsonl"
                now=time.monotonic()
                timed=False
                with raw.open("xb") as events, (dest/"stderr.log").open("xb") as stderr:
                    proc=subprocess.Popen(["codex",*previous.POLICY,"-C",str(root),"-"],cwd=root,env=env,
                                          stdout=events,stderr=stderr,stdin=subprocess.PIPE,start_new_session=True)
                    try:
                        proc.communicate(prompt.encode(),timeout=360)
                    except subprocess.TimeoutExpired:
                        timed=True
                        previous.pilot.stop(proc)
                    except BaseException:
                        previous.pilot.stop(proc)
                        raise
                elapsed=round(time.monotonic()-now,2)
                meter=previous.pilot.metering(raw)
                result={"arm":arm,"attempt":attempt,"elapsed_agent_seconds":elapsed,"exit":proc.returncode,"timeout":timed,
                        "meter":meter,"diagnostic_sha256":hashlib.sha256(json.dumps(ordinary,sort_keys=True).encode()).hexdigest(),
                        "prompt_sha256":sha(dest/"prompt.txt"),"raw_sha256":sha(raw)}
                save(dest/"result.json",result)
                acceptance,patch=grade(root,args)
                (dest/"candidate.patch").write_text(patch)
                result.update(acceptance=acceptance,accepted=bool(acceptance["ok"] and not timed and proc.returncode==0 and meter["events"].get("turn.completed")==1))
                save(dest/"result.json",result)
                print(arm,attempt,result["accepted"],meter["usage"],flush=True)
                if result["accepted"]:
                    break
                if not meter["events"].get("turn.completed") and not meter["items_completed"]:
                    raise RuntimeError("Model failed to start. See recorded events and stderr.")
                feedback="\nA previous submission did not pass the independent acceptance check. Start from the supplied original sources again."
if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode",choices=("controls","measure"))
    for flag in ("nex","modules","chrome","out"):
        parser.add_argument("--"+flag,required=True,type=lambda x:Path(x).resolve())
    args=parser.parse_args()
    (controls if args.mode=="controls" else measure)(args)
