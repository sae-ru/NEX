#pragma once
#include "cuda.hpp"
#include <cuda.h>
#ifndef NX_NV12_EMBEDDED_PTX
#include "nv12_kernel.h"
#include <nvrtc.h>
#endif
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}
namespace nx::gpu {
inline void driver(CUresult s) {
  need(s == CUDA_SUCCESS, "E_VIDEO_CUDA",
       "CUDA driver status " + std::to_string(int(s)));
}
struct Converter {
  CUmodule module = nullptr;
  CUfunction function = nullptr;
  Converter() {
#ifdef NX_NV12_EMBEDDED_PTX
    static constexpr unsigned char code[] = {
#include "nv12_ptx.inc"
    };
    driver(cuModuleLoadData(&module, code));
    try {
      driver(cuModuleGetFunction(&function, module, "convert"));
    } catch (...) {
      cuModuleUnload(module);
      throw;
    }
#else
    nvrtcProgram p = nullptr;
    auto compiled = [](nvrtcResult result) {
      if (result != NVRTC_SUCCESS)
        throw Error("E_VIDEO_NVRTC", nvrtcGetErrorString(result));
    };
    compiled(
        nvrtcCreateProgram(&p, convert_source, "rgb.cu", 0, nullptr, nullptr));
    try {
      compiled(nvrtcCompileProgram(p, 0, nullptr));
      size_t length = 0;
      compiled(nvrtcGetPTXSize(p, &length));
      std::vector<char> code(length);
      compiled(nvrtcGetPTX(p, code.data()));
      driver(cuModuleLoadData(&module, code.data()));
      driver(cuModuleGetFunction(&function, module, "convert"));
      nvrtcDestroyProgram(&p);
    } catch (...) {
      if (module)
        cuModuleUnload(module);
      nvrtcDestroyProgram(&p);
      throw;
    }
#endif
  }
  ~Converter() {
    if (module)
      cuModuleUnload(module);
  }
};
inline Tensor convert_frame(AVFrame *frame, int64_t height, int64_t width,
                            int64_t slot) {
  Device guard(0);
  check(cudaFree(nullptr));
  need(frame->hw_frames_ctx && frame->data[0] && frame->data[1] &&
           reinterpret_cast<AVHWFramesContext *>(frame->hw_frames_ctx->data)
                   ->sw_format == AV_PIX_FMT_NV12,
       "E_VIDEO_FORMAT", "expected CUDA NV12");
  need(frame->colorspace == AVCOL_SPC_UNSPECIFIED ||
           frame->colorspace == AVCOL_SPC_BT709 ||
           frame->colorspace == AVCOL_SPC_SMPTE170M ||
           frame->colorspace == AVCOL_SPC_BT470BG,
       "E_VIDEO_FORMAT", "expected BT.601 or BT.709");
  int w = frame->width, h = frame->height, yp = frame->linesize[0],
      up = frame->linesize[1];
  need(w > 0 && h > 0 && yp >= w && up >= (w + 1) / 2 * 2 &&
           int64_t(yp) * h <= INT_MAX && int64_t(up) * h <= INT_MAX,
       "E_VIDEO_FORMAT", "bad NV12 pitch");
  auto out = allocate({1, 3, height, width}, dtype("f32"), 0);
  auto owner = std::shared_ptr<AVFrame>(av_frame_clone(frame),
                                        [](AVFrame *p) { av_frame_free(&p); });
  if (!owner)
    throw std::bad_alloc();
  // Keep the frame pool reference through the CUDA event, including close.
  auto held = Tensor::layout({h, w}, dtype("u8"), {kDLCUDA, 0});
  held.storage->ptr = std::shared_ptr<void>(owner, frame->data[0]);
  static Converter code;
  return submit(
      std::move(out), 0, slot, {std::move(held)}, [&](Queue &q, Tensor &dst) {
        int ow = int(width), oh = int(height),
            full = frame->color_range == AVCOL_RANGE_JPEG,
            hd = frame->colorspace == AVCOL_SPC_BT709;
        void *target = dst.data();
        void *args[] = {&frame->data[0],
                        &frame->data[1],
                        &yp,
                        &up,
                        &w,
                        &h,
                        &ow,
                        &oh,
                        &full,
                        &hd,
                        &target};
        driver(cuLaunchKernel(code.function, (ow + 15) / 16, (oh + 15) / 16, 1,
                              16, 16, 1, 0, q.stream, args, nullptr));
      });
}
} // namespace nx::gpu
