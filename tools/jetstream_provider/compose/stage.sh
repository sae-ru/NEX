#!/usr/bin/env bash
# Stage a source-free Linux smoke container from a matching SDK and static nats.c.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?pass a new directory}
mkdir "$out"
out=$(cd "$out" && pwd)
bash "$here/../build.sh" "$out/kit"
cp "$here/../smoke.nex" "$out/kit"
cd "$out/kit"
"${NEX:-nex}" build smoke.nex --profile release -o "$PWD/jet-check" --json > "$out/receipt.json"
mkdir -p "$out/image/check" "$out/image/tmp"
chmod 1777 "$out/image/tmp"
cp -R jet-check jet-check.THIRD_PARTY_NOTICES.txt bundle foreign.json "$here/endpoints.json" "$out/image/check/"
"${CXX:-c++}" -std=c++20 -O2 -I"$NATS_ROOT/include" "$here/seed.cpp" "$NATS_ROOT/lib/libnats_static.a" -lssl -lcrypto -lpthread -ldl -o "$out/image/seed"
cd "$out"
for exe in image/check/jet-check image/check/bundle/jetstream.so image/seed; do
  ldd "$exe" >runtime-libs.txt
  if grep -q 'not found' runtime-libs.txt; then cat runtime-libs.txt >&2; exit 1; fi
  while read -r f; do cp -L --parents "$f" image/; done < <(awk '{if($1~/^\//)print $1; if($3~/^\//)print $3}' runtime-libs.txt)
done
cp "$here/compose.yaml" .
printf 'FROM scratch\nCOPY image/ /\nWORKDIR /check\n' > Dockerfile
