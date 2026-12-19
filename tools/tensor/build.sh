#!/usr/bin/env bash
# Build a pinned module and source binding with native tools only.
set -euo pipefail
export LC_ALL=C
src=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$src/../.." && pwd)
nex=${NEX:-nex}
out=${1:?usage: bash build.sh NEW_DIRECTORY [model.onnx ...]}
shift
features=" base ${NX_FEATURES:-} "
has() { [[ "$features" == *" $1 "* ]]; }
fail() { printf '%s\n' "$*" >&2; exit 1; }
if command -v sha256sum >/dev/null; then
  digest() { sha256sum | cut -d' ' -f1; }
else
  digest() { shasum -a 256 | cut -d' ' -f1; }
fi
if has outputs; then fail 'Select torch or ort to enable output sets'; fi
if has torch || has ort;then features+=" outputs ";fi
if has nvdec;then features+=" ffmpeg cuda ";fi
if has nvjpeg;then features+=" cuda ";fi
for key in $features; do
  [[ $key =~ ^[a-z]+$ ]] && grep -q "^$key|" "$src/api.def" || fail "Unknown adapter: $key"
done
mkdir "$out"
out=$(cd "$out" && pwd)
mkdir "$out/bundle"
flags=(-std=c++20 -fvisibility=hidden -fPIC -pthread -O3 -I"$root/runtime" -I"$out" -I"$src")
libs=(-pthread)
case $(uname -s) in
 Darwin) os=macos; flags+=(-dynamiclib -Wl,-exported_symbol,_nex_ffi_module_entry); module=tensor.dylib;;
 Linux) os=linux; flags+=(-shared -Wl,-z,defs); module=tensor.so;;
 *) fail "Unsupported module host";;
esac
case $(uname -m) in
 arm64|aarch64) arch=arm64;;
 x86_64) arch=x86_64;;
 *) fail "Unsupported CPU";;
esac
: > "$out/config.hpp"
for key in $features; do printf '#define NX_%s 1\n' "$(echo "$key" | tr '[:lower:]' '[:upper:]')" >> "$out/config.hpp"; done
if has ort || has torch || has ffmpeg || has rknn || has weights; then
  if has ort || has torch || has rknn || has weights;then
    [[ $# -ge 1 ]] || fail "Supply the files to authorize"
  fi
  echo '#define NX_ARTIFACTS 1' >> "$out/config.hpp"
  flags+=(-I"${OPENSSL_INCLUDE:-/usr/include}")
  libs+=("${CRYPTO_LIB:--lcrypto}")
fi
if has ort; then
  ort=${ORT_LIB:?Set ORT_LIB to the runtime shared library}
  [[ $ort == /* && -f $ort ]] || fail 'ORT_LIB must be an absolute file'
  flags+=(-I"$root/experiments/cix-p1/include" -I"$root/tools/owned-opencl/include")
  libs+=("$ort" "-Wl,-rpath,$(dirname "$ort")")
  # PyPI runtime wheels may omit the SONAME symlink. Resolve it in this
  # build only, without modifying vendor directories.
  if [[ $os == linux && ! -e $(dirname "$ort")/libonnxruntime.so.1 ]]; then
    mkdir "$out/ort-lib"
    ln -s "$ort" "$out/ort-lib/libonnxruntime.so.1"
    libs+=("-Wl,-rpath,$out/ort-lib")
  fi
  if [[ ${ZHOUYI:-0} == 1 ]]; then echo '#define NX_ZHOUYI 1' >> "$out/config.hpp"; fi
fi
if has cuda; then
  nv=${NVIDIA_ROOT:-/usr/local/cuda}
  if [[ -d "$nv/cuda_runtime" ]]; then
    for dir in "$nv"/{cuda_runtime,cudnn,cublas}; do
      flags+=(-I"$dir/include")
      libs+=("-Wl,-rpath,$dir/lib" -L"$dir/lib")
    done
    flags+=(-I"${NVCC_INCLUDE:-$nv/cuda_nvcc/include}")
    libs+=(-l:libcudart.so.12 -l:libcublas.so.12 -l:libcudnn.so.9)
  else
    flags+=(-I"$nv/include")
    libs+=(-L"$nv/lib64" "-Wl,-rpath,$nv/lib64" -lcudart -lcublas -lcudnn)
  fi
fi
if has nvdec;then
  if [[ -d "$nv/cuda_nvrtc" ]]; then
    flags+=(-I"$nv/cuda_nvrtc/include")
    libs+=(-L"$nv/cuda_nvrtc/lib" "-Wl,-rpath,$nv/cuda_nvrtc/lib" -l:libnvrtc.so.12)
  else
    libs+=(-lnvrtc)
  fi
  libs+=(-L"${CUDA_DRIVER_DIR:-/usr/lib/x86_64-linux-gnu}" -lcuda)
fi
if has nvjpeg; then
  if [[ -n "${NVJPEG_ROOT:-}" ]]; then
    flags+=(-I"$NVJPEG_ROOT/include")
    libs+=(-L"$NVJPEG_ROOT/lib64" -L"$NVJPEG_ROOT/lib" "-Wl,-rpath,$NVJPEG_ROOT/lib64" "-Wl,-rpath,$NVJPEG_ROOT/lib")
  fi
  libs+=(-lnvjpeg)
fi
if has torch; then
  torch=${TORCH_ROOT:?Set TORCH_ROOT to the LibTorch prefix}
  flags+=(-I"$torch/include" -I"$torch/include/torch/csrc/api/include")
  if [[ -n ${TORCH_ABI:-} ]]; then flags+=("-D_GLIBCXX_USE_CXX11_ABI=$TORCH_ABI"); fi
  libs+=(-L"$torch/lib" "-Wl,-rpath,$torch/lib" -ltorch -ltorch_cpu -lc10)
  if has cuda; then libs+=(-Wl,--no-as-needed -ltorch_cuda -lc10_cuda -Wl,--as-needed); fi
fi
if has rknn; then flags+=(-I"${RKNN_INCLUDE:?set RKNN_INCLUDE}"); libs+=(-lrknnrt); fi
packages=()
if has opencv; then packages+=(opencv4); fi
if has http; then packages+=(libcurl); fi
if has valkey; then
  prefix=${HIREDIS_ROOT:?Set HIREDIS_ROOT to a hiredis prefix}
  flags+=(-I"$prefix/include")
  libs+=("$prefix/lib/libhiredis.a")
  cp "${HIREDIS_LICENSE:?Supply the hiredis license}" "$out/bundle/HIREDIS-LICENSE"
fi
if has ffmpeg; then packages+=(libavcodec libavformat libswscale libavutil); fi
if (( ${#packages[@]} )); then
  pkg-config --exists "${packages[@]}" || fail "Missing development packages: ${packages[*]}"
  read -ra inc <<< "$(pkg-config --cflags "${packages[@]}")"
  read -ra ld <<< "$(pkg-config --libs "${packages[@]}")"
  flags+=("${inc[@]}"); libs+=("${ld[@]}")
fi
: > "$out/artifacts.inc"
for file in "$@"; do
  key=$(basename "$file")
  [[ -f $file && $key =~ ^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,127}$ ]] || fail "invalid artifact"
  if grep -Fq "\"$key\"" "$out/artifacts.inc"; then fail "duplicate artifact name"; fi
  printf '{"%s","%s"},\n' "$key" "$(digest < "$file")" >> "$out/artifacts.inc"
done
cd "$out"
printf '%s\n' '{"schema":"nex.project/1","language":"0.30","entry":"tensor.nex"}' > nex.json
printf 'module tensor;\n\n' > tensor.nex
for obj in Tensor Session Outputs Plan Torch Video VideoCache VideoBatch VideoJob Rockchip Pending Payload Download Hits; do
  printf 'pub server resource %s;\n' "$obj" >> tensor.nex
done
zero=$(printf '%064d' 0)
while IFS='|' read -r key name params result; do
  has "$key" || continue
  printf 'pub server extern fn %s(%s) -> result<%s> !{ffi} = foreign("tensor", "%s", "%s");\n' "$name" "$params" "$result" "$name" "$zero" >> tensor.nex
  count=0
  if [[ -n "$params" ]]; then count=$(awk -F, '{print NF}' <<< "$params"); fi
  printf '%s %s\n' "$name" "$count" >> operations
done < "$src/api.def"
"$nex" check --quiet
exports=''
names=''
while read -r name count; do
  # nex ffi emits sorted JSON. All strings in these signatures are identifiers.
  pin=$("$nex" ffi --symbol "$name" --json | tr -d '[:space:]' | digest)
  printf 'ENTRY(%s,%s,"%s")\n' "$name" "$count" "$pin" >> exports.inc
  exports="$exports${exports:+,}\"$name\":\"$pin\""
  names="$names${names:+,}\"$name\""
done < operations
incflags=()
for f in "${flags[@]}"; do if [[ $f == -I* || $f == -D* ]]; then incflags+=("$f"); fi; done
"${CXX:-c++}" "${flags[@]}" "$src/module.cpp" "${libs[@]}" -o "bundle/$module"
if has ort && [[ ${NX_BENCH:-0} == 1 ]]; then
  "${CXX:-c++}" -std=c++20 -O3 -pthread -I"$out" -I"$src" "${incflags[@]}" "$src/bench.cpp" "${libs[@]}" -o direct
fi
"${CXX:-c++}" -std=c++20 -O2 -pthread "$src/supervise.cpp" -o nex-supervise
cp "$root/LICENSE" bundle/NEX-LICENSE
cp "$src/dlpack/LICENSE" bundle/DLPACK-LICENSE
files=''
notices='"NEX-LICENSE","DLPACK-LICENSE"'
if has valkey; then notices+=',"HIREDIS-LICENSE"'; fi
for f in "$module" NEX-LICENSE DLPACK-LICENSE $(if has valkey; then echo HIREDIS-LICENSE; fi); do
  files="$files${files:+,}{\"path\":\"$f\",\"sha256\":\"$(digest < "bundle/$f")\"}"
done
printf '{"schema":"nex.foreign-bundle/1","platform":"%s-%s","entry":"%s","exports":{%s},"notices":[%s],"files":[%s]}\n' "$os" "$arch" "$module" "$exports" "$notices" "$files" > bundle/manifest.json
pin=$(digest < bundle/manifest.json)
sed "s/$zero/$pin/g" tensor.nex > pinned.nex
mv pinned.nex tensor.nex
printf '{"schema":"nex.foreign-host/1","module_limit":1,"resource_limit":512,"resource_bytes":1073741824,"libraries":{"tensor":{"directory":"bundle","manifest_sha256":"%s","exports":[%s]}}}\n' "$pin" "$names" > foreign.json
"$nex" foreign foreign.json --json > verified.json
"$nex" check --quiet
printf 'Tensor provider %s-%s %s %s\n' "$os" "$arch" "$pin" "$features"
