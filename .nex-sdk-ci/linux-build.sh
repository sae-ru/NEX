#!/bin/sh
set -eu
arch=$1
case "$arch" in
  arm64) target=linux-arm64 ;;
  amd64) target=linux-x86_64 ;;
  *) exit 2 ;;
esac
export NEX_WASM_LD=/usr/lib/llvm-22/bin/wasm-ld
cmake -S /src -B /work/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++   -DCMAKE_C_COMPILER=clang -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld   -DLLVM_DIR=/usr/lib/llvm-22/lib/cmake/llvm -DMLIR_DIR=/usr/lib/llvm-22/lib/cmake/mlir   -DNEX_Z3_ROOT=/opt/z3 > "/out/$target-configure.log" 2>&1
cmake --build /work/build --target nex -j 2 > "/out/$target-build.log" 2>&1
cmake --install /work/build --prefix /work/installed > "/out/$target-install.log" 2>&1
printf '%s\n' '{"schema":"nex.sdk-notices/1","components":[{"name":"z3-official","version":"5.3.1","url":"https://github.com/Z3Prover/z3/releases/tag/z3-5.3.1","roots":["/opt/z3"],"license_files":["/opt/z3/LICENSE.txt"]}]}' > /work/notices.json
python3 -B /src/tools/sdk_bundle.py --sdk /work/installed --output /work/portable --notices /work/notices.json   --dpkg-notices > "/out/$target-package.log" 2>&1
PYTHONPATH=/src/tools python3 -B -c '
import json,sys
from pathlib import Path
from sdk_archive import create
name="nex-sdk-1.4.0-"+sys.argv[1]+""
print(json.dumps(create(Path("/work/portable"),Path("/out/assets")/(name+".tar.gz"),name)))
' "$target" > "/out/$target-archive.json"
