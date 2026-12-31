"""Dedicated subprocess adapters. The operator fixes one operation and its policy per launcher."""
import base64
import io
import json
import os
from pathlib import Path
import stat
import sys

LIMIT = 16 * 1024 * 1024
FILE_TOOLS = {"OPENCV", "AV", "PDFIUM", "XLSX", "DOCX"}
ACTIONS = FILE_TOOLS | {"SODIUM", "DUCKDB", "MYSQL", "GRPC", "KAFKA", "MQTT", "QT"}


def input_file(directory, name):
    if not isinstance(name, str) or Path(name).name != name or name in ("", ".", ".."):
        raise ValueError("expected a single file name")
    with os.fdopen(os.open(Path(directory) / name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as f:
        if not stat.S_ISREG(os.fstat(f.fileno()).st_mode):
            raise ValueError("expected a regular file")
        data = f.read(LIMIT + 1)
        if len(data) > LIMIT:
            raise ValueError("input exceeds 16 MiB")
        return data


def b64(data):
    if len(data) > 1024 * 1024:
        raise ValueError("binary reply exceeds 1 MiB")
    return base64.b64encode(data).decode("ascii")


def document(kind, data):
    if kind == "OPENCV":
        os.environ["OPENCV_IO_MAX_IMAGE_PIXELS"] = "16777216"
        import cv2
        import numpy
        gray = cv2.imdecode(numpy.frombuffer(data, dtype=numpy.uint8), cv2.IMREAD_GRAYSCALE)
        if gray is None:
            raise ValueError("invalid image")
        success, encoded = cv2.imencode(".png", gray)
        if not success:
            raise ValueError("PNG encoding failed")
        return b64(encoded.tobytes())
    if kind == "PDFIUM":
        import pypdfium2
        pdf = pypdfium2.PdfDocument(data)
        try:
            return str(len(pdf))
        finally:
            pdf.close()
    stream = io.BytesIO(data)
    if kind == "AV":
        import av
        with av.open(stream, options={"protocol_whitelist": "pipe"}) as container:
            return [s.type + "/" + s.codec_context.name for s in container.streams
                    if s.type in ("audio", "video")]
    if kind == "XLSX":
        from openpyxl import load_workbook
        workbook = load_workbook(stream, read_only=True, data_only=True)
        try:
            sheet = workbook.active
            if sheet.max_row is None or sheet.max_column is None or sheet.max_row * sheet.max_column > 10000:
                raise ValueError("expected a small worksheet with known dimensions")
            return [["" if x is None else str(x) for x in row] for row in sheet.values]
        finally:
            workbook.close()
    from docx import Document
    return [p.text for p in Document(stream).paragraphs]


def mysql_connection(policy):
    options = dict(policy["connection"])
    if "password_socket" not in policy:
        return options
    import socket
    path = Path(policy["password_socket"])
    if not path.is_absolute() or "password" in options or "passwd" in options:
        raise ValueError("expected an absolute credential socket and one password source")
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as channel:
        channel.settimeout(2)
        channel.connect(str(path))
        with channel.makefile("rb") as stream:
            value = stream.read(513)
    if not value or len(value) > 512:
        raise ValueError("expected 1..512 bytes from the credential socket")
    options["password"] = value.decode("utf-8")
    return options


def database(kind, policy, args):
    if not isinstance(args, list) or any(not isinstance(x, str) for x in args):
        raise ValueError("expected string parameters")
    if kind == "DUCKDB":
        import duckdb
        conn = duckdb.connect(policy["database"], read_only=True, config={"enable_external_access": "false"})
    else:
        import mysql.connector
        conn = mysql.connector.connect(**mysql_connection(policy))
    try:
        cursor = conn.cursor()
        try:
            cursor.execute(policy["query"], args)
            rows = cursor.fetchmany(1001)
            if len(rows) > 1000 or any(v is None for r in rows for v in r):
                raise ValueError("use at most 1000 rows and map nulls in the configured query")
            return [[str(v) for v in row] for row in rows]
        finally:
            cursor.close()
    finally:
        conn.close()


def request(kind, policy, data):
    if kind == "SODIUM":
        from nacl.hash import blake2b
        return blake2b(data, digest_size=32).decode("ascii")
    if kind == "MQTT":
        from paho.mqtt.publish import single
        single(policy["topic"], payload=data, qos=1, **policy["connection"])
        return True
    if kind == "KAFKA":
        from confluent_kafka import Producer
        result = []
        producer = Producer(policy["connection"])
        producer.produce(policy["topic"], value=data, on_delivery=lambda err, msg: result.append(err is None))
        return producer.flush(8) == 0 and result == [True]
    if kind == "GRPC":
        import grpc
        address = policy["address"]
        if policy.get("loopback_plaintext") and address.startswith("127.0.0.1:"):
            channel = grpc.insecure_channel(address)
        else:
            channel = grpc.secure_channel(address, grpc.ssl_channel_credentials())
        with channel:
            return b64(channel.unary_unary(policy["method"])(data, timeout=8))
    raise ValueError("unsupported operation")


def label(text):
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    from PySide6.QtCore import QBuffer, QIODevice, Qt
    from PySide6.QtGui import QGuiApplication, QImage, QPainter
    app = QGuiApplication([])
    image = QImage(480, 72, QImage.Format.Format_RGB32)
    image.fill(Qt.GlobalColor.white)
    painter = QPainter(image)
    painter.drawText(image.rect(), Qt.AlignmentFlag.AlignCenter, text)
    painter.end()
    stream = QBuffer()
    stream.open(QIODevice.OpenModeFlag.WriteOnly)
    if not image.save(stream, "PNG"):
        raise ValueError("Qt could not encode the image")
    return b64(bytes(stream.data()))


def run(kind, policy_path):
    try:
        policy = json.loads(Path(policy_path).read_text(encoding="utf8"))[kind]
        value = json.loads(sys.argv[1])
        if kind in FILE_TOOLS:
            result = document(kind, input_file(policy["root"], value))
        elif kind in ("DUCKDB", "MYSQL"):
            result = database(kind, policy, value)
        elif kind == "QT":
            result = label(value)
        else:
            result = request(kind, policy, base64.b64decode(value, validate=True))
        print(json.dumps(result, ensure_ascii=True, allow_nan=False))
    except Exception as error:
        print(kind, type(error).__name__, file=sys.stderr)
        raise SystemExit(1)
