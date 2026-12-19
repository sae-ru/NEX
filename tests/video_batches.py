"""Optional end-to-end FFmpeg test of the generated NEX video API."""
from pathlib import Path
import json
import os
import shutil
import shlex
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
src = root / "tools/tensor"
nex, cxx = [str(Path(value).absolute()) for value in sys.argv[1:]]
if sys.platform not in {"darwin","linux"} or not shutil.which("ffmpeg") or not shutil.which("pkg-config"):
    sys.exit(77)
if subprocess.run(["pkg-config","--exists","libavformat","libavcodec","libavutil","libswscale","openssl"]).returncode:
    sys.exit(77)

with tempfile.TemporaryDirectory(prefix="nex-video-") as work:
    tmp = Path(work)
    kit = tmp / "kit"
    env = dict(os.environ, NEX=nex, CXX=cxx, NX_FEATURES="ffmpeg",
               NEX_FILES_ROOT=work, NEX_TENSOR_MODEL_DIR=work, NEX_TENSOR_WORKERS="2", NEX_VIDEO_THREADS="1")
    if sys.platform == "darwin":
        env["SDKROOT"] = subprocess.check_output(["xcrun","--sdk","macosx","--show-sdk-path"],text=True).strip()
    def run(*args, cwd=tmp):
        result=subprocess.run(args,cwd=cwd,env=env,stdout=subprocess.PIPE,text=True)
        if result.returncode:
            print(result.stdout[-3000:])
            result.check_returncode()
        return result.stdout
    def var(item):
        return run("pkg-config","--variable="+item,"openssl").strip()
    env["OPENSSL_INCLUDE"]=var("includedir")
    env["CRYPTO_LIB"]=str(Path(var("libdir"))/("libcrypto.dylib" if sys.platform=="darwin" else "libcrypto.so"))
    if " mpeg4 " not in run("ffmpeg","-hide_banner","-encoders"):
        sys.exit(77)
    info=json.loads(run(nex,"describe","--field","model.tensor_provider.video","--json"))["value"]
    assert info["max_batch"]==256 and info["async"]
    # No dependency on external recordings, capture devices or lavfi sources.
    pixels = b"".join(bytes([16+16*i])*(128*96)+bytes([128])*(128*96//2) for i in range(12))
    (tmp/"input.yuv").write_bytes(pixels)
    run("ffmpeg","-v","error","-nostdin","-f","rawvideo","-pixel_format","yuv420p",
        "-video_size","128x96","-framerate","25","-i","input.yuv","-frames:v","12",
        "-bf","2","-g","6","-c:v","mpeg4","sample.mp4")
    # Also exercise the source and command returned by discovery with a pinned clip.
    (tmp/"long.yuv").write_bytes(pixels*3)
    run("ffmpeg","-v","error","-nostdin","-f","rawvideo","-pixel_format","yuv420p",
        "-video_size","128x96","-framerate","25","-i","long.yuv","-c:v","mpeg4","clip.mp4")
    run("bash",src/"build.sh",kit,tmp/"sample.mp4",tmp/"clip.mp4")
    demo = json.loads(run(nex,"find","frames_at_jpeg","--limit","1","--json"))["results"][0]["example"]
    (kit/demo["file"]).write_text(demo["source"], encoding="utf8")
    assert demo["argv"] == ["nex","run","demo.nex","--foreign","foreign.json","--profile","release"]
    output = run(nex,*demo["argv"][1:],cwd=kit)
    assert "0\n200000\n400000\n600000" in output, output
    libs=shlex.split(run("pkg-config","--cflags","--libs","libavformat",
                         "libavcodec","libavutil","libswscale","openssl"))
    run(cxx,"-std=c++20","-O2","-I",kit,"-I",src,root/"tests/video_colors.cpp",
        *libs,"-o",tmp/"check-colors")
    assert "NV12 layout and range OK" in run(tmp/"check-colors")
    shutil.copy2(src/"video_batches.nex",kit)
    run(nex,"build","video_batches.nex","--profile","release","-o","test-video",cwd=kit)
    result = run("./test-video","--nex-foreign","foreign.json",cwd=kit)
    assert "native video batches OK" in result, result
    print(result)
