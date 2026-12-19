"""Run a client against a private H.264 RTSP/TCP loopback test source."""
import base64
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import threading
import time


def packets(nal):
    if len(nal) <= 1400:
        yield nal
        return
    for offset in range(1, len(nal), 1398):
        flag = (128 if offset == 1 else 0) | (64 if offset + 1398 >= len(nal) else 0)
        yield bytes([(nal[0] & 0xe0) | 28, (nal[0] & 31) | flag]) + nal[offset:offset+1398]


def stream(conn, url, data, stop):
    units = [x for x in re.split(rb'\x00\x00(?:\x00)?\x01', data) if x]
    frames = []
    for nal in units:
        if nal[0] & 31 == 9:
            frames.append([])
        if frames:
            frames[-1].extend(packets(nal))
    if len(frames) < 12:
        raise ValueError("input needs AUDs and at least 12 pictures")
    sps, pps = [next(x for x in units if x[0] & 31 == t) for t in (7, 8)]
    params = ",".join(base64.b64encode(x).decode() for x in (sps, pps))
    sdp = ("\r\n".join([
        "v=0", "o=- 1 1 IN IP4 127.0.0.1", "s=NEX", "c=IN IP4 127.0.0.1",
        "t=0 0", "a=control:*", "m=video 0 RTP/AVP 96", "a=rtpmap:96 H264/90000",
        "a=fmtp:96 packetization-mode=1;profile-level-id="+sps[1:4].hex()+
        ";sprop-parameter-sets="+params, "a=control:trackID=0", ""])).encode()
    conn.settimeout(25)
    with conn.makefile("rb") as reader:
        while True:
            header = reader.readline(4096)
            if not header:
                raise ValueError("missing PLAY")
            method = header.split()[0]
            headers = {}
            while True:
                line = reader.readline(4096)
                if not line.strip():
                    break
                key, val = line.decode().split(":", 1)
                headers[key.lower()] = val.strip()
            reply = ["RTSP/1.0 200 OK", "CSeq: "+headers["cseq"]]
            body = b""
            if method == b"OPTIONS":
                reply += ["Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN"]
            elif method == b"DESCRIBE":
                reply += ["Content-Type: application/sdp", "Content-Base: "+url+"/"]
                body = sdp
            elif method == b"SETUP":
                if "interleaved=0-1" not in headers["transport"]:
                    raise ValueError("expected RTSP interleaved video")
                reply += ["Transport: RTP/AVP/TCP;unicast;interleaved=0-1", "Session: 11223344"]
            elif method == b"PLAY":
                reply += ["Session: 11223344", "Range: npt=0.000-",
                          "RTP-Info: url="+url+"/trackID=0;seq=1;rtptime=90000"]
            else:
                raise ValueError(method)
            reply += ["Content-Length: "+str(len(body)), "", ""]
            conn.sendall("\r\n".join(reply).encode()+body)
            if method == b"PLAY":
                break
    seq = 1
    start = time.monotonic()
    for idx in range(1800):
        if stop.wait(max(0, start + idx/15 - time.monotonic())):
            break
        parts = frames[idx % len(frames)]
        for j, data in enumerate(parts):
            payload = struct.pack("!BBHII", 128, 96 | (128 if j == len(parts)-1 else 0),
                                  seq & 65535, 90000+6000*idx, 0x4e4558) + data
            conn.sendall(struct.pack("!ccH", b"$", b"\0", len(payload)) + payload)
            seq += 1


def run(path, command):
    stop = threading.Event()
    errors = []
    connected = threading.Event()
    with socket.socket() as server:
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(0.2)
        url = f"rtsp://127.0.0.1:{server.getsockname()[1]}/sample"

        def serve():
            try:
                while not stop.is_set():
                    try:
                        conn, _ = server.accept()
                    except socket.timeout:
                        continue
                    with conn:
                        connected.set()
                        stream(conn, url, path.read_bytes(), stop)
                    return
            except (BrokenPipeError, ConnectionResetError):
                return
            except Exception as e:
                errors.append(e)

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        try:
            subprocess.run(command, env=dict(os.environ, NEX_VIDEO_TEST=url), check=True, timeout=120)
        finally:
            stop.set()
            thread.join(2)
        if errors:
            raise errors[0]
        if not connected.is_set() or thread.is_alive():
            raise RuntimeError("expected one completed client connection")


if __name__ == "__main__":
    run(Path(sys.argv[1]), sys.argv[2:])
