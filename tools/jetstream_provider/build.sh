#!/usr/bin/env bash
# Build a relocatable application kit without Python, pip, a registry or a live broker.
set -euo pipefail
export LC_ALL=C
src=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$src/../.." && pwd)
nex=${NEX:-nex}
dest=${1:?Usage: bash build.sh NEW_DIRECTORY}
prefix=${NATS_ROOT:?Set NATS_ROOT to an absolute static PIC nats.c installation}
license=${NATS_LICENSE:?Set NATS_LICENSE to its license file}
test -r "$license" && test -r "$prefix/lib/libnats_static.a" || { echo 'Missing nats.c library or notice' >&2; exit 1; }
if command -v sha256sum >/dev/null; then
  digest(){ sha256sum | cut -d' ' -f1; }
else
  digest(){ shasum -a 256 | cut -d' ' -f1; }
fi
mkdir "$dest"
out=$(cd "$dest" && pwd)
mkdir "$out/bundle" "$out/nex_jetstream"
cp "$root/packages/nex_jetstream/queue.nex" "$out/nex_jetstream/"
cp "$root/LICENSE" "$out/bundle/NEX-LICENSE"
cp "$license" "$out/bundle/NATS-LICENSE"
cd "$out"
printf '%s\n' '{"schema":"nex.project/1","language":"0.30","entry":"bindings.nex","libraries":{"nex_jetstream":"nex_jetstream"}}' > nex.json
zero=$(printf '%064d' 0)
sed "s/@PIN@/$zero/g" "$src/bindings.nex.in" > bindings.nex
"$nex" check --quiet
printf '#pragma once\n#define NEX_JS_RUNTIME 1\n' > operator_endpoints.h
exports=''
names=''
while read -r name; do
  pin=$("$nex" ffi --symbol "jetstream_bindings::${name}_raw" --json | tr -d '[:space:]' | digest)
  code=$(printf '%s' "$name" | tr '[:lower:]' '[:upper:]')
  printf '#define PIN_%s "%s"\n' "$code" "$pin" >> operator_endpoints.h
  exports="$exports${exports:+,}\"$name\":\"$pin\""
  names="$names${names:+,}\"$name\""
done < <(sed -nE 's/^.*extern fn ([a-z_]+)_raw\(.*/\1/p' "$src/bindings.nex.in")
flags=(-std=c++20 -O2 -fPIC -fvisibility=hidden -pthread -I"$root/runtime" -I"$out" -I"$prefix/include")
libs=("$prefix/lib/libnats_static.a")
case $(uname -s) in
  Darwin) os=macos; entry=jetstream.dylib; flags+=(-dynamiclib -Wl,-exported_symbol,_nex_ffi_module_entry);;
  Linux) os=linux; entry=jetstream.so; flags+=(-shared -Wl,-z,defs -Wl,--exclude-libs,ALL);;
  *) echo "Unsupported host" >&2; exit 1;;
esac
case $(uname -m) in arm64|aarch64) arch=arm64;; x86_64) arch=x86_64;; *) exit 1;; esac
if [[ -n "${OPENSSL_LIB:-}" ]]; then
  libs+=("$OPENSSL_LIB/libssl.a" "$OPENSSL_LIB/libcrypto.a")
  cp "$OPENSSL_LICENSE_FILE" bundle/OPENSSL-LICENSE
  if [[ $os == macos ]]; then libs+=(-framework Security -framework CoreFoundation); else libs+=(-ldl); fi
else
  libs+=(-lssl -lcrypto)
fi
"${CXX:-c++}" "${flags[@]}" "$src/module.cpp" "${libs[@]}" -o "bundle/$entry"
files=''
notices=''
for f in bundle/*; do
  name=$(basename "$f")
  files="$files${files:+,}{\"path\":\"$name\",\"sha256\":\"$(digest < "$f")\"}"
  if [[ $name != "$entry" ]]; then notices="$notices${notices:+,}\"$name\""; fi
done
printf '{"schema":"nex.foreign-bundle/1","platform":"%s-%s","entry":"%s","exports":{%s},"notices":[%s],"files":[%s]}\n' "$os" "$arch" "$entry" "$exports" "$notices" "$files" > bundle/manifest.json
pin=$(digest < bundle/manifest.json)
sed "s/@PIN@/$pin/g" "$src/bindings.nex.in" > bindings.nex
printf '{"schema":"nex.foreign-host/1","module_limit":1,"resource_limit":32,"resource_bytes":67108864,"libraries":{"jetstream":{"directory":"bundle","manifest_sha256":"%s","exports":[%s]}}}\n' "$pin" "$names" > foreign.json
"$nex" check --quiet
"$nex" foreign foreign.json --json > verified.json
printf 'JetStream %s-%s %s\n' "$os" "$arch" "$pin"
