"""Native and reference acceptance on synthetic data with loopback MQTT and gRPC fixtures."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import wave
import zlib

from configure import configure
from docx import Document
import duckdb
import grpc
from google.protobuf.wrappers_pb2 import StringValue
from openpyxl import Workbook

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from build_native_packages import one_page_pdf


def fixtures(root):
    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
    header = struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)
    (root / "image.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                                     chunk(b"IDAT", zlib.compress(b"\0\xff\0\0")) + chunk(b"IEND", b""))
    (root / "page.pdf").write_text(one_page_pdf(), encoding="ascii")
    with wave.open(str(root / "tone.wav"), "wb") as output:
        output.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
        output.writeframes(b"\0" * 16000)
    sheet = Workbook()
    sheet.active.append(["item", 42])
    sheet.save(root / "book.xlsx")
    doc = Document()
    doc.add_paragraph("NEX")
    doc.save(root / "report.docx")
    with duckdb.connect(str(root / "prices.db")) as db:
        db.execute("create table prices as select 'box' as product, 42 as amount")


class Broker(socketserver.StreamRequestHandler):
    """Acknowledge the one short, local QoS 1 publish used by this test."""
    def handle(self):
        self.connection.settimeout(15)
        kind, size = self.rfile.read(2)
        assert kind == 16 and size < 128
        self.rfile.read(size)
        self.wfile.write(b"\x20\x02\x00\x00")
        kind, size = self.rfile.read(2)
        assert kind == 50 and size < 128
        frame = self.rfile.read(size)
        assert frame.startswith(b"\x00\x04test") and frame[8:] == b"hello"
        self.wfile.write(b"\x40\x02" + frame[6:8])
        self.server.received += 1


PROGRAM = '''module adapters_check;
import "nex_adapters/services.nex" as svc;

server test fn integrations() -> unit !{io} {
  assert(unwrap(svc::pdfium_pages("page.pdf")) == 1);
  assert(is_ok(svc::opencv_gray_png("image.png")));
  assert(unwrap(svc::ffmpeg_streams("tone.wav")) == ["audio/pcm_s16le"]);
  assert(unwrap(svc::docx_text("report.docx")) == ["NEX"]);
  assert(unwrap(svc::xlsx_rows("book.xlsx")) == [["item", "42"]]);
  assert(unwrap(svc::duckdb_rows(["box"])) == [["42"]]);
  assert(unwrap(svc::sodium_blake2b(utf8_bytes("abc"))) == "@HASH@");
  assert(unwrap(svc::mqtt_publish(utf8_bytes("hello"))));
  assert(unwrap(svc::kafka_publish(utf8_bytes("hello"))));
  let request: bytes = unwrap(bytes([10, 3, 110, 101, 120]));
  assert(unwrap(svc::grpc_unary(request)) == unwrap(bytes([10, 3, 78, 69, 88])));
  assert(len(unwrap(svc::qt_text_png("NEX"))) > 100);
}
'''


def verify(nex, root, broker, port):
    fixtures(root)
    policy = {name: {"root": str(root)} for name in ("OPENCV", "PDFIUM", "AV", "XLSX", "DOCX")}
    policy.update(SODIUM={}, QT={}, DUCKDB={"database": str(root / "prices.db"),
                  "query": "SELECT amount FROM prices WHERE product = ?"},
                  GRPC={"address": f"127.0.0.1:{port}", "method": "/example.Text/Upper", "loopback_plaintext": True},
                  MQTT={"topic": "test", "connection": {"hostname": "127.0.0.1", "port": broker.server_address[1]}},
                  KAFKA={"topic": "test", "connection": {"test.mock.num.brokers": 1,
                         "socket.timeout.ms": 3000, "message.timeout.ms": 5000}})
    settings = root / "policy.json"
    settings.write_text(json.dumps(policy))
    env = dict(os.environ, **configure(settings, root / "bin"))
    (root / "nex.json").write_text('{"schema":"nex.project/1","entry":"checks.nex","language":"0.30"}')
    (root / "checks.nex").write_text(PROGRAM.replace("@HASH@", hashlib.blake2b(b"abc", digest_size=32).hexdigest()))
    subprocess.run([nex, "dep", "add", "nex_adapters@0.1.0", "--registry", ROOT / "registry"],
                   cwd=root, env=env, check=True, timeout=60)
    subprocess.run([nex, "test"], cwd=root, env=env, check=True, timeout=600)
    assert broker.received >= 2


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--nex", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="nex-optional-") as directory, \
            socketserver.TCPServer(("127.0.0.1", 0), Broker) as broker, ThreadPoolExecutor(max_workers=2) as pool:
        broker.received = 0
        worker = threading.Thread(target=broker.serve_forever, daemon=True)
        worker.start()
        server = grpc.server(pool)
        method = grpc.unary_unary_rpc_method_handler(
            lambda request, context: StringValue(value=request.value.upper()),
            request_deserializer=StringValue.FromString, response_serializer=StringValue.SerializeToString)
        server.add_generic_rpc_handlers((grpc.method_handlers_generic_handler("example.Text", {"Upper": method}),))
        port = server.add_insecure_port("127.0.0.1:0")
        server.start()
        try:
            verify(args.nex.resolve(), Path(directory).resolve(), broker, port)
        finally:
            server.stop(0).wait()
            broker.shutdown()
            worker.join(3)


if __name__ == "__main__":
    main()
