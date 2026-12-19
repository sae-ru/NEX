"""Compare warmed, in-memory CPU batches using one FFmpeg build.

Pass a full-range 4:2:0 MP4 with a single video stream and increasing
microsecond offsets selecting distinct frames. See docs/video.md.
"""
import argparse
import hashlib
import io
import itertools
import json
import os
from pathlib import Path
import shlex
import statistics
import subprocess
import sys
import tempfile
from fractions import Fraction
from time import perf_counter_ns

HERE = Path(__file__).resolve().parent
FF = ("libavformat", "libavcodec", "libavutil", "libswscale")


def pyav(path, mode, threads, runs, offsets):
    import av
    av.logging.set_level(av.logging.ERROR)
    with av.open(io.BytesIO(path.read_bytes()), buffer_size=32768) as video:
        stream = video.streams.video[0]
        stream.thread_count = threads
        stream.thread_type = "AUTO"
        origin = stream.start_time or 0
        num, den = stream.time_base.numerator, stream.time_base.denominator
        encoder = None
        seq = 0
        for iteration in range(runs):
            started = perf_counter_ns()
            frames, pts = [], []
            video.seek(origin + offsets[0]*den//(num*1000000), stream=stream,
                       any_frame=False, backward=True)
            for frame in video.decode(stream):
                ticks = frame.pts - origin
                if ticks*num*1000000 < offsets[len(frames)]*den:
                    continue
                pts.append((ticks*num*1000000 + den//2)//den)
                if mode == "jpeg":
                    if encoder is None:
                        encoder = av.CodecContext.create("mjpeg","w")
                        encoder.width,encoder.height = frame.width,frame.height
                        encoder.pix_fmt = "yuvj420p"
                        encoder.time_base = Fraction(1,25)
                        encoder.framerate = Fraction(25,1)
                        encoder.thread_count = 1
                        encoder.options = {"global_quality":"354", "qmin":"3", "qmax":"3"}
                        encoder.flags |= 2  # AV_CODEC_FLAG_QSCALE
                        encoder.open()
                    frame.pts = seq
                    seq += 1
                    frame.time_base = encoder.time_base
                    frame.pict_type = 0
                    packet, = encoder.encode(frame)
                    frames.append(bytes(packet))
                else:
                    frames.append(frame.to_ndarray(format="bgr24"))
                if len(frames) == len(offsets):
                    break
            elapsed = perf_counter_ns() - started
            if len(frames) != len(offsets):
                raise RuntimeError("incomplete PyAV batch")
            print(elapsed)
            if iteration + 1 == runs:
                for value in pts:
                    print(value)
                for data in frames:
                    print(hashlib.sha256(data).hexdigest())
            del frames, pts


def invoke(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, stdout=subprocess.PIPE, **kwargs).stdout


def prepare(nex, kit, clip, offsets, mode, runs):
    source = (HERE/"video_bench.nex.in").read_text()
    call = "t::frames_at_jpeg(v,times,3)" if mode=="jpeg" else "t::frames_at(v,times)"
    for key,value in {"FILE":clip.name, "BACKEND":"cpu", "EXTRACT":call,
                      "RUNS":str(runs),"TIMES":",".join(map(str,offsets))}.items():
        source=source.replace("@"+key+"@",value)
    filename = "bench_"+mode
    (kit/(filename+".nex")).write_text(source)
    invoke(nex,"build",filename+".nex","--profile","release","-o",filename,cwd=kit)
    return [str(kit/filename),"--nex-foreign",str(kit/"foreign.json")]


def cli_reference(clip, offsets, reference, runs):
    """One fresh CLI process and temporary JPEG for each offset."""
    totals=[]
    with tempfile.TemporaryDirectory(prefix="video-cli-") as folder:
        image=Path(folder)/"frame.jpg"
        for i in range(runs+1):
            elapsed=0
            for offset,expected in zip(offsets,reference):
                args=["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                      "-protocol_whitelist","file,crypto","-ss",f"{offset/1e6:.6f}",
                      "-i",str(clip),"-frames:v","1","-q:v","3","-y",str(image)]
                started=perf_counter_ns()
                subprocess.run(args,check=True)
                elapsed+=perf_counter_ns()-started
                if hashlib.sha256(image.read_bytes()).hexdigest()!=expected:
                    raise RuntimeError(f"CLI JPEG differs at {offset} us")
                image.unlink()
            if i:
                totals.append(elapsed)
    return {"samples_ns":totals,"median_batch_ms":statistics.median(totals)/1e6,
            "ffmpeg":invoke("ffmpeg","-version").splitlines()[0]}


def benchmark(a):
    import av
    if not __debug__:
        raise ValueError("run without -O")
    versions = {}
    for lib in FF:
        version = invoke("pkg-config","--modversion",lib).strip()
        if version!=".".join(map(str,av.library_versions[lib])):
            raise RuntimeError("different FFmpeg versions: "+lib)
        versions[lib] = version
    clip=a.input.resolve(strict=True)
    kit=a.kit.resolve(strict=True)
    offsets=json.loads(a.offsets.read_text())
    if not (1<=len(offsets)<=256 and all(type(t) is int and 0<=t<=2**63-1 for t in offsets)
            and offsets==sorted(set(offsets)) and 1<=a.threads<=32 and a.rounds>=1 and a.samples>=1):
        raise ValueError("expected ordered, unique, nonnegative offsets and positive sample counts")
    env={**os.environ,"NEX_VIDEO_THREADS":str(a.threads),"NEX_TENSOR_MODEL_DIR":str(clip.parent)}
    flags=shlex.split(invoke("pkg-config","--cflags","--libs",*FF,"openssl"))
    invoke(os.environ.get("CXX","c++"),"-std=c++20","-O3",str(HERE/"video_bench.cpp"),
           *flags,"-o",str(kit/"direct-video"))
    nex=os.environ.get("NEX","nex")
    doc=json.loads(invoke(nex,"doctor","--json",cwd=kit))
    report={"schema":"nex.video-bench/1","toolchain":doc["version"],"host":doc["host"],"cpu":doc["cpu"],
            "input_sha256":hashlib.sha256(clip.read_bytes()).hexdigest(),"offsets_us":offsets,
            "ffmpeg":versions,"python":sys.version.split()[0],"pyav":av.__version__,"decoder_threads":a.threads,
            "warmups_per_process":1,"rounds":a.rounds,"samples_per_round":a.samples,"modes":{}}
    runs=a.samples+1
    for mode in a.modes:
        nexcmd=prepare(nex,kit,clip,offsets,mode,runs)
        spec=[str(clip),mode,str(a.threads),str(runs),*map(str,offsets)]
        commands={"nex":nexcmd, "cpp":[str(kit/"direct-video"),*spec],
                  "pyav":[sys.executable,"-IB",str(Path(__file__).resolve()),"--worker",*spec]}
        values={name:[] for name in commands}
        orders=list(itertools.permutations(commands))
        reference=None
        for round_id in range(a.rounds):
            for name in orders[round_id%len(orders)]:
                result=invoke(*commands[name],env=env,cwd=kit).splitlines()
                if len(result)!=runs+2*len(offsets):
                    raise RuntimeError(name+" incomplete result: "+str(result[:3]))
                elapsed=list(map(int,result[1:runs]))
                pts=list(map(int,result[runs:runs+len(offsets)]))
                hashes=result[runs+len(offsets):]
                if len(set(pts))!=len(pts) or any(p<t for p,t in zip(pts,offsets)):
                    raise RuntimeError("select distinct presentation timestamps")
                if reference is None:
                    reference=(pts,hashes)
                if reference!=(pts,hashes):
                    for i,(p,h) in enumerate(zip(pts,hashes)):
                        if (p,h)!=(reference[0][i],reference[1][i]):
                            raise RuntimeError(f"{name} {mode} mismatch at index {i}: PTS {p}, {h} vs {reference[0][i]}, {reference[1][i]}")
                values[name].append(elapsed)
        medians={k:statistics.median(itertools.chain.from_iterable(v))/1e6 for k,v in values.items()}
        record={"pts_us":pts,"sha256":hashes,"samples_ns":values,"median_batch_ms":medians,
                "relative_to_cpp":{k:v/medians["cpp"] for k,v in medians.items()}}
        report["modes"][mode]=record
        a.report.write_text(json.dumps(report,indent=2)+"\n")
        print(mode,medians,flush=True)
    if a.cli:
        baseline=cli_reference(clip,offsets,report["modes"]["jpeg"]["sha256"],a.rounds)
        report["separate_processes"]=baseline
        a.report.write_text(json.dumps(report,indent=2)+"\n")
        print("FFmpeg CLI",baseline["median_batch_ms"],flush=True)


if __name__=="__main__":
    if sys.argv[1:2]==["--worker"]:
        pyav(Path(sys.argv[2]),sys.argv[3],int(sys.argv[4]),int(sys.argv[5]),list(map(int,sys.argv[6:])))
    else:
        parser=argparse.ArgumentParser(description=__doc__)
        for item in ("input","offsets","kit","report"):
            parser.add_argument("--"+item,required=True,type=Path)
        parser.add_argument("--cli",action="store_true",help="also validate JPEG output against independent ffmpeg invocations")
        parser.add_argument("--threads",type=int,default=1)
        parser.add_argument("--rounds",type=int,default=6)
        parser.add_argument("--samples",type=int,default=3)
        parser.add_argument("--modes",nargs="+",choices=["jpeg","bgr"],default=["jpeg","bgr"])
        options=parser.parse_args()
        if options.cli and "jpeg" not in options.modes:
            parser.error("--cli requires jpeg")
        benchmark(options)
