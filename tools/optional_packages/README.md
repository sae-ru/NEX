# Optional CLI adapters

The [NEX declarations](../../packages/nex_adapters/services.nex) use `nex_json_tool` to call one operator-selected executable per operation. Each call starts a Python process. This path suits small CLI jobs. It requires POSIX, Python and the selected dependencies on the target. HTTP handlers cannot launch these tools. For in-process libraries, see [native bindings](../../docs/native-packages.md).

## Try OpenCV

Run from a source checkout or the installed `share/nex` directory. Use absolute paths without spaces for the Python environment. Keep the policy and launchers under operator control, outside application input directories. Use a trusted sample image named `input.png`.

```sh
python3.12 -m venv .venv
.venv/bin/python -m pip install --only-binary=:all: opencv-python-headless==5.1.0.95 numpy==2.5.5
mkdir -p samples
.venv/bin/python -c 'import json, pathlib; print(json.dumps({"OPENCV":{"root":str(pathlib.Path("samples").resolve())}}))' > policy.json
.venv/bin/python -B tools/optional_packages/configure.py policy.json launchers
export NEX_PROCESS_TOOL_NEX_OPENCV="$PWD/launchers/opencv"
export REGISTRY="$PWD/registry"
```

Copy your image to `samples/input.png`. In a separate new NEX project, run `nex dep add nex_adapters@0.1.0 --registry "$REGISTRY"`. The command also pins `nex_json_tool@0.1.0`. Save the following as `checks.nex` and run `nex test checks.nex` from the same shell.

```nex
module checks;
import "nex_adapters/services.nex" as adapters;

server test fn thumbnail() -> unit !{io} {
  assert(is_ok(adapters::opencv_gray_png("input.png")));
}
```

`configure.py` creates a new directory and reports the environment variables for selected actions. Grant only the tools your program needs. Each launcher uses isolated Python mode and reads the policy on each call. Use non-secret inputs. The JSON argument is visible in the process list and limited to 4,096 bytes, including base64 overhead. The adapters request a 15-second timeout and a 2 MiB output ceiling. Keep binary replies within 1 MiB. Use trusted input fixtures and separately control process resources for larger workloads.

| Policy key | Function | Operator settings and scope |
| --- | --- | --- |
| OPENCV | `opencv_gray_png` | `root` for input JPEG or PNG |
| AV | `ffmpeg_streams` | `root` for PyAV stream and codec inspection |
| PDFIUM | `pdfium_pages` | `root` for PDF page count |
| XLSX, DOCX | `xlsx_rows`, `docx_text` | `root` for the active sheet up to 10,000 cells or document paragraphs |
| SODIUM | `sodium_blake2b` | Empty settings object, 32-byte digest as hex |
| DUCKDB | `duckdb_rows` | `database` path and fixed parameterized `query`, read-only connection |
| MYSQL | `mysql_rows` | Connector `connection` settings and fixed `query`. Use a read-only account. Optional `password_socket` supplies the password at invocation time. |
| GRPC | `grpc_unary` | `address` and `method`, TLS by default, serialized Protobuf input and output |
| MQTT, KAFKA | `mqtt_publish`, `kafka_publish` | Fixed `topic` and client `connection` settings, single-message sends |
| QT | `qt_text_png` | Empty settings object, offscreen rendering of a label with Qt 6 |

For MySQL, set `password_socket` beside `connection` in the operator policy.
Use an absolute Unix socket path in a private directory. The credential provider
sends 1–512 UTF-8 bytes without a trailing newline and closes the connection.
The worker connects once per call. Do not combine this option with `password`
or `passwd` in `connection`. The local MySQL check uses this interface so the
temporary password stays out of the policy and generated launcher.

File operations accept a single filename under the selected root and read at most 16 MiB. Database calls accept string parameters and return at most 1,000 rows of non-null strings. Map nulls in the configured query. Keep database credentials out of version control.

## Repeat the checks

The full optional test set uses [pinned dependencies](requirements.txt). Wheel availability depends on platform. `verify.py` starts local gRPC and MQTT fixtures and uses librdkafka's mock broker. `verify_mysql.py` uses Docker to run a temporary MySQL 8.4 on loopback. It may need to download the image.

```sh
.venv/bin/python -m pip install --only-binary=:all: -r tools/optional_packages/requirements.txt
.venv/bin/python -B tools/optional_packages/verify.py --nex "$SDK/bin/nex"
.venv/bin/python -B tools/optional_packages/verify_mysql.py --nex "$SDK/bin/nex"
```

The separate [linear algebra example](../../examples/native-packages/linalg/verify.py) uses wheels to obtain headers and shared libraries at build time. The resulting NEX functions call Eigen and OpenBLAS in process.

```sh
.venv/bin/python -m pip install --only-binary=:all: cmeel-eigen==3.4.1 scipy-openblas32==0.3.34.481.6
.venv/bin/python -B examples/native-packages/linalg/verify.py --nex "$SDK/bin/nex" --directory ./catalog
```
