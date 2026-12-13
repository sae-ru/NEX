#!/usr/bin/env python3
"""Build a deterministic, lossless video and two small inference stages."""
import argparse
import subprocess
from pathlib import Path
from make_fixtures import model, node, tensor


def generate(folder, ffmpeg):
    folder.mkdir(parents=True, exist_ok=False)
    pixels = 64 * 64
    raw = b''.join(bytes([255*(i%2)])*pixels for i in range(32))
    subprocess.run([ffmpeg, '-nostdin', '-v', 'error', '-f', 'rawvideo', '-pix_fmt',
                    'gray', '-s', '64x64', '-r', '25', '-i', 'pipe:0', '-c:v', 'ffv1',
                    str(folder/'frames.mkv')], input=raw, check=True, timeout=30)
    # The first network computes the mean intensity. The second emits
    # three candidates, two overlapping, whose ranking depends on the frame.
    first = model("mean", [node("average","MatMul",["X","W"],["Y"])],
                  [("X",[1,pixels])],[("Y",[1,1])],
                  [tensor("W",[pixels,1],[1/pixels]*pixels)])
    bias = [0,0,3,1,0.9, 1,0,4,1,0.1, 9,0,12,1,0.05]
    gain = [0,0,0,0,-0.8, 0,0,0,0,0.8, 0,0,0,0,0]
    second = model("scores", [node("weights","MatMul",["X","G"],["V"]),
                              node("offset","Add",["V","B"],["Y"])],
                   [("X",[1,1])],[("Y",[1,15])],
                   [tensor("G",[1,15],gain),tensor("B",[1,15],bias)])
    (folder/'mean.onnx').write_bytes(first)
    (folder/'scores.onnx').write_bytes(second)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    generate(args.folder, args.ffmpeg)
