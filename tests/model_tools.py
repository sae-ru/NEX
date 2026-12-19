"""Optional offline conversion checks. Run with the trusted preparation environment."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if any(importlib.util.find_spec(p) is None for p in ("torch","numpy","onnx","onnxruntime","safetensors")):
    print("Requires the optional model preparation environment")
    sys.exit(77)

import numpy as np
from safetensors.numpy import save_file
import torch


class Pair(torch.nn.Module):
    def forward(self, left, right):
        return left+right, left-right


def check(nex, work):
    def run(action, filename, spec=None, dest=None, ok=True):
        command = [nex,"model",action,filename,"--json"]
        if spec is not None:
            (work/"settings.json").write_text(json.dumps(spec),encoding="utf-8")
            command.extend(["--manifest","settings.json"])
        if dest:
            command.extend(["--output",dest])
        result = subprocess.run(command, cwd=work, env=dict(os.environ,NEX_PYTHON=sys.executable),
                                capture_output=True, text=True, timeout=90)
        assert (result.returncode==0)==ok, (command,result.stdout,result.stderr)
        report=json.loads(result.stdout)
        assert report["ok"]==ok, report
        return report

    a=torch.full((2,2),2.0)
    b=torch.ones_like(a)
    torch.jit.trace(Pair().eval(),(a,b)).save(str(work/"pair.pt"))
    matrix, bias=a.numpy(),np.array([1,2],dtype=np.float32)
    save_file({"weight":matrix,"bias":bias},str(work/"linear.safetensors"))
    np.savez(work/"pair.npz",x=matrix,y=b.numpy())
    np.savez(work/"input.npz",x=b.numpy())
    np.savez(work/"expected.npz",y=b.numpy()@matrix.T+bias)
    np.savez(work/"wrong.npz",y=b.numpy()@matrix.T)
    np.savez(work/"empty.npz")
    assert run("inspect","linear.safetensors")["tensors"]["weight"]["shape"]==[2,2]
    assert run("inspect","pair.pt")["format"]=="torchscript"
    linear={"architecture":"linear"}
    run("import","linear.safetensors",linear,"linear.onnx")
    run("import","linear.safetensors",linear,"linear.onnx",ok=False)
    run("import","linear.safetensors",{"template":"linear.onnx"},"bound.onnx")
    torch.save({"weight":a,"bias":torch.from_numpy(bias)},work/"linear.pth")
    run("import","linear.pth",linear,"state.onnx")
    for path in ["bound.onnx","linear.onnx","state.onnx"]:
        assert run("inspect",path)["operations"]=={"Gemm":1}
        report=run("verify",path,{"inputs":"input.npz","reference":"expected.npz"})
        assert report["outputs"][0]["max_abs"]==0
    mismatch=run("verify","bound.onnx",{"inputs":"input.npz","reference":"wrong.npz"},ok=False)
    assert mismatch["outputs"][0]["max_abs"]==2
    run("verify","bound.onnx",{"inputs":"input.npz","reference":"empty.npz"},ok=False)
    run("import","linear.safetensors",{"template":"linear.onnx","mapping":{"bias":"weight","weight":"bias"}},
        "invalid.onnx",ok=False)
    assert not (work/"invalid.onnx").exists()
    run("import","pair.pt",{"inputs":"pair.npz","outputs":["sum","difference"]},"pair.onnx")
    report=run("verify","pair.onnx",{"inputs":"pair.npz","reference":"pair.pt"})
    assert [row["max_abs"] for row in report["outputs"]]==[0,0]
    print(json.dumps(report,indent=2))


if __name__=="__main__":
    with tempfile.TemporaryDirectory(prefix="nex-model-") as folder:
        check(Path(sys.argv[1]).absolute(),Path(folder))
