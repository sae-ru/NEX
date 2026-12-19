# Video batches in NEX SDK 2.4

Use the native server [tensor adapter](tensor.md) to decode a group of
nearby frames with one open FFmpeg session. It returns owned tensors in
memory. It needs no Python or external FFmpeg process during decoding.
A decoder is stateful. Give independent streams separate handles.

## Build and run

Use a matching SDK, a C++20 compiler, pkg-config, OpenSSL and development
libraries for libavformat, libavcodec, libavutil and libswscale. A JPEG
request needs the FFmpeg MJPEG encoder. The native [builder](../tools/tensor/build.sh)
includes only selected providers. On macOS set SDKROOT with xcrun, plus
OPENSSL_INCLUDE and CRYPTO_LIB for a non-system OpenSSL.

```sh
export NEX="$NEX_SDK/bin/nex"
export NEX_TENSOR_MODEL_DIR="$PWD/media"
tools="$NEX_SDK/share/nex/tools/tensor"
NX_FEATURES=ffmpeg bash "$tools/build.sh" reader "$NEX_TENSOR_MODEL_DIR/clip.mp4"
cp "$tools/video_example.nex" reader/main.nex
cd reader
"$NEX" build main.nex --profile release -o reader
./reader --nex-foreign "$PWD/foreign.json"
```

The [example](../tools/tensor/video_example.nex) needs a video at least
one second long. The builder pins a file by name and SHA-256. For dynamic
content, give `open_video_tensor` or `open_tensor_backend` a dense one-dimensional
CPU u8 tensor. The decoder retains its storage. For live sources use
`open_rtsp_backend("CAM", -1, 10000, "cpu")` with a configured NEX_VIDEO_CAM
RTSP URL. RTSP uses TCP. Live sources support sequential reads only.

## Select frames

Run `nex find frames_at_jpeg --limit 1` for a complete example and its run
command. The FFmpeg test builds and executes the source returned by this query.

| Call | Semantics |
| --- | --- |
| `seek_us(video, time)` | Seek backwards to a keyframe, decode up to the first eligible presentation time and return its offset. The next sequential read returns that frame. |
| `frames_at(video, times)` | One seek for the earliest requested time followed by forward decoding. Return dense BGR u8 frames in caller order. |
| `frames_at_jpeg(video, times, qscale)` | Same selection, with an in-memory JPEG u8 tensor per result. FFmpeg qscale is 1–31, lower means higher quality. Full-range 4:2:0 sources can go straight to MJPEG. |
| `decode_batch(video, maximum)` | Return up to the next 1–256 BGR frames. A short final batch succeeds. An empty read at EOF returns E_VIDEO_EOF. |
| `video_batch_size(batch)`, `video_batch_pts(batch)` | Number of frames and actual presentation offsets in microseconds. |
| `video_batch_frame(batch, i)` | A retained tensor at zero-based position i. Close it when done. It remains valid after closing the batch. |
| `video_batch_hashes(batch)` | SHA-256 of each returned byte buffer. Useful for diagnostics outside the timed loop. |
| `video_stats(video)` | Cumulative seeks, decoded frames and completed batches on this decoder. |
| `jpeg_frame(image, qscale)` | Encode a dense BGR u8 tensor to JPEG bytes via FFmpeg. |

Use nonnegative microseconds relative to the selected stream's start.
The first frame with presentation time greater than or equal to each
requested offset wins. Selection uses the rational stream time base.
A request may contain 1–256 positions, including repeats. Internally they
are sorted. Positions resolving to the same frame share storage. The
decoder is left after the latest selected frame. Invalid targets or EOF
return an error for the whole indexed request. Reposition before retrying.
Long gaps still decode the intervening frames. Use separate groups for
sparse positions. Missing timestamps fail indexed selection. Sequential
batches report INT64_MIN for a missing presentation time.

The input file is held in memory. Output tensors share the configured
NEX_TENSOR_POOL_BYTES budget. Fifty full HD BGR frames alone require
311,040,000 bytes. Request JPEG directly when that is the desired output.
NEX_VIDEO_THREADS selects 1–32 software decoder threads per handle
(default 1). Configure it before opening decoders.

## Reuse and concurrency

Create a `video_cache(max_entries, max_bytes)`, then use
`open_cached_video(cache, alias, timeout_ms, backend)` or
`open_cached_tensor(cache, tensor, stream, timeout_ms, backend)`.
A file alias is immutable within the pinned adapter. Encoded input buffers
are keyed by their SHA-256, stream and backend. A hit resets the cursor.
A checked-out decoder is exclusive. Releasing the last reference returns it
to the idle LRU unless it was cancelled. The cache holds 1–64 idle entries.
Its byte budget charges retained input storage, the reader and a decoded
surface allowance. Internal codec and driver memory can differ from that
estimate. Active decoders are outside this idle budget.
`video_cache_stats` returns hits, misses, evictions, idle count and charged
idle bytes. `trim_video_cache` releases idle entries.

For independent sources start `frames_at_async(video, times, qscale)`
(zero selects BGR) or `decode_batch_async(video, maximum)` on each handle.
Use `video_ready`, `video_collect(job, timeout_ms)` and `video_cancel_job`.
A collector timeout leaves the job available to collect again. A completed
result can be collected once. Closing a pending job requests cancellation.
Use `cancel_video` to stop the whole source. Cancellation and decode timeouts
are cooperative. A codec stalled inside vendor code may require the
[supervisor](tensor.md). Always close jobs, batches, retained tensors, videos
and the cache. Applications should handle failed results before unwrapping.

One job may be outstanding per decoder. A second request while scheduled
returns E_VIDEO_BUSY. The dedicated video executor uses NEX_TENSOR_WORKERS
and NEX_TENSOR_QUEUE. A full waiting queue returns E_VIDEO_QUEUE. These
limits are independent of the inference executor.

## Hardware profiles

Use `open_video_backend(alias, timeout_ms, backend)` to request an exact
backend. The choices apply to the tensor and RTSP variants too. The
native library, hardware, driver and source codec must support the selected
combination. The provider checks the returned frame format.

| Backend | Requirements |
| --- | --- |
| cpu | FFmpeg software decoder. |
| videotoolbox | Apple VideoToolbox and compatible FFmpeg hardware acceleration. |
| qsv | Intel Quick Sync with the corresponding FFmpeg QSV decoder and device. |
| rkmpp | Rockchip MPP decoder returning readable DRM PRIME frames. |
| nvdec | NVIDIA CUDA hardware decoding through FFmpeg. |

BGR and MJPEG batches are host results. For CUDA inference keep using
[the NV12 GPU path](tensor.md#gpu-video-and-metrics) with `next_cuda_rgb`.
`encode_video(batch, encoder, fps, bitrate)` encodes a BGR batch with
`h264_nvenc` or `hevc_nvenc` into an elementary bitstream. This path converts
even-sized frames to NV12 on the host and uses the encoder in FFmpeg. It
uses a constant frame rate (1–240), bitrate in bits per second and no audio
or MP4 muxer.

Select NX_FEATURES="ffmpeg nvjpeg" with a CUDA installation including nvJPEG.
NVJPEG_ROOT can point to a separate nvJPEG prefix. On Windows use
-FfmpegDir, -CudaDir and -NvJpeg with build.ps1. `nvjpeg_decode(data, stream)`
reads host JPEG bytes into CUDA BGR u8. `nvjpeg_encode(image, quality, stream)`
takes dense CUDA BGR u8 and returns host JPEG bytes. Quality is 1–100.
Each operation waits for its stream. The engine retains per-stream codec
state. Check support on the target before deployment.

## Check NVIDIA video on Windows

The [NEX check](../tools/tensor/video_nvidia.nex) uses an H.264 test pattern,
50 indexed frames, and a second pass to check JPEG. It compares all BGR
hashes with the software decoder, exercises nvJPEG on streams 0 and 1, then
reopens both NVENC streams and verifies their frame counts and dimensions.
The example requires a driver supporting the FFmpeg build, CUDA with nvJPEG,
and FFmpeg libraries including the H.264 and HEVC decoders, MOV, H.264 and
HEVC demuxers and parsers, NVDEC, both NVENC encoders and the MJPEG encoder.
Use a current FFmpeg CLI for the one-time synthetic fixture.

```powershell
$env:NEX = "$env:NEX_SDK\bin\nex.exe"
$tools = "$env:NEX_SDK\share\nex\tools\tensor"
$env:NEX_TENSOR_MODEL_DIR = $PWD.Path
ffmpeg -nostdin -f lavfi -i "testsrc2=size=640x360:rate=25" -frames:v 60 -pix_fmt yuv420p -c:v h264_nvenc -preset p4 -bf 0 -g 25 -b:v 1600k -n clip.mp4
& "$tools\build.ps1" -Output video-test -FfmpegDir $ff -CudaDir $env:CUDA_PATH -NvJpeg -Models @("$PWD\clip.mp4")
Copy-Item "$tools\video_nvidia.nex" video-test
Set-Location video-test
& $env:NEX run video_nvidia.nex --profile release --foreign foreign.json
```

The BGR and JPEG APIs copy decoded device frames to the host. Prefer
`next_cuda_rgb` for GPU inputs when a normalized RGB tensor is required.
Measure both paths with the intended codec and output location. Host
conversion, transfer and GPU scheduling affect the result.

## Reproduce a comparison

See [the 50-frame measurements and limitations](sdk-2.4-checks.md).

Use the same shared FFmpeg libraries for all three programs. Build PyAV
against these libraries and install NumPy. Set NEX to the compiler path.
Supply a single-track, full-range 4:2:0 clip, the generated kit, and a
JSON array of increasing microsecond offsets that select distinct frames.

```sh
python "$tools/video_bench.py" --input media/clip.mp4 --kit reader \
  --offsets offsets.json --report results.json --rounds 6 --samples 3 --threads 4 --cli
```

The [driver](../tools/tensor/video_bench.py) alternates all six execution
orders. It uses one warm-up per process and times seeking, decoding and
materializing the batch in memory. Opening the input, startup, hashes and
cleanup are outside the timed interval. Every process reports timestamps
and hashes for its last batch. A mismatch aborts the comparison. The
[standalone C++ baseline](../tools/tensor/video_bench.cpp) calls FFmpeg
directly. The optional CLI comparison starts a separate process per
position and writes a temporary JPEG. It measures that different workflow.
