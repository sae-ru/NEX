"""Build the Eigen/OpenBLAS example using the optional binary Python distribution."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sysconfig
import tempfile

import scipy_openblas32 as blas

parser = argparse.ArgumentParser()
parser.add_argument("--nex", type=Path, required=True)
parser.add_argument("--directory", type=Path, required=True)
args = parser.parse_args()
registry = args.directory.resolve()
nex = args.nex.resolve(strict=True)
here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix="linear-checks-") as scratch:
    root = Path(scratch)
    eigen = Path(sysconfig.get_paths()["purelib"]) / "cmeel.prefix/include/eigen3"
    spec = json.loads((here / "bind.json").read_bytes())
    spec.update(header="scipy.hpp", notice=str(here / "NOTICE"),
                include_dirs=[str(here), str(eigen), blas.get_include_dir()],
                library_dirs=[blas.get_lib_dir()], bundle_dirs=[blas.get_lib_dir()], libraries=["scipy_openblas"])
    (root / "bind.json").write_text(json.dumps(spec))
    (root / "nex.json").write_text('{"schema":"nex.project/1","language":"0.30","entry":"checks.nex"}')
    shutil.copyfile(here / "checks.nex", root / "checks.nex")
    for command in [["bindgen", "bind.json", "--directory", registry],
                    ["dep", "add", "nex_linalg@1.0.0", "--registry", registry]]:
        subprocess.run([nex, *command], cwd=root, check=True, timeout=120)
    host = subprocess.check_output([nex, "dep", "host", "nex_linalg"], cwd=root, text=True).strip()
    subprocess.run([nex, "test", "--foreign", host], cwd=root, check=True, timeout=600)
