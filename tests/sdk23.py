"""Exercise SDK 2.3 in a fresh application, outside the source tree."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile

sdk = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="nex-json-") as scratch:
    app = Path(scratch)
    (app/"nex.json").write_text('{"schema":"nex.project/1","language":"0.30","entry":"main.nex"}')
    source = app/"main.nex"
    source.write_bytes((root/"examples/external-json/main.nex").read_bytes())

    def run(*args, success=True):
        result = subprocess.run([sdk,*args,"--json"],cwd=app,text=True,capture_output=True,timeout=200)
        assert (result.returncode==0)==success,(args,result.stdout,result.stderr)
        return json.loads(result.stdout)

    assert run("test")["tests"][0]["native"]
    assert run("eval")["stdout"] == '{"id":7,"title":"blue","priority":null}\n'
    source.write_text('module illegal;\nimport "std/json.nex" as json;\n'
                      'client fn read() -> result<i64> { return json::decode<i64>("1"); }\n')
    assert run("check",success=False)["code"]=="E_REALM"
    source.write_text('module illegal;\nserver fn read() -> result<i64> { return read_external_json("1"); }\n')
    assert not run("check",success=False)["ok"]
    assert run("model","inspect","missing.onnx",success=False)["code"]=="E_MODEL"
    assert run("model","verify","file.onnx",success=False)["code"]=="E_MODEL"
    assert run("find","external JSON numeric id","--limit","1")["results"][0]["imports"]==["std/json.nex"]
    assert run("find","safetensors weights","--limit","1")["results"][0]["declarations"][0]["symbol"]=="tensor::load_weight"
    api=run("find","NATS JetStream fetch batch","--limit","1")["results"][0]
    assert api["imports"]==["./bindings.nex"]
    assert api["declarations"][0]["symbol"]=="jetstream_bindings::fetch_raw"
    assert "NEX_JETSTREAM_ENDPOINTS" in api["description"]
    print("external JSON, native JetStream discovery and model CLI OK")
