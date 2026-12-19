#pragma once
#include "tensor.hpp"
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
namespace nx::vision {
inline cv::Mat image(const Tensor &x) {
  need(x.device.device_type == kDLCPU && x.shape.size() == 3 &&
           name(x.type) == "u8" &&
           (x.shape[2] == 1 || x.shape[2] == 3 || x.shape[2] == 4) &&
           x.steps[1] == x.shape[2] && x.steps[2] == 1 &&
           x.steps[0] >= x.steps[1] * x.shape[1],
       "E_IMAGE_LAYOUT", "expected HWC u8, packed pixels");
  x.wait();
  return cv::Mat(int(x.shape[0]), int(x.shape[1]), CV_8UC(int(x.shape[2])),
                 x.data(), x.steps[0]);
}
inline Tensor owned(cv::Mat mat) {
  need(!mat.empty() && mat.isContinuous(), "E_IMAGE_DECODE", "invalid image");
  auto out = Tensor::layout({mat.rows, mat.cols, mat.channels()}, dtype("u8"));
  out.storage->ptr =
      std::shared_ptr<void>(std::make_shared<cv::Mat>(mat), mat.data);
  return out;
}
inline Tensor decode(const uint8_t *data, uint64_t n) {
  need(n >= 4 && data[0] == 255 && data[1] == 216 && data[n - 2] == 255 &&
           data[n - 1] == 217,
       "E_IMAGE_DECODE", "expected complete JPEG");
  // Bound the allocation before the codec sees the image, including progressive
  // SOF.
  uint64_t pos = 2;
  bool found = false;
  while (pos + 4 < n && data[pos] == 255) {
    while (pos < n && data[pos] == 255)
      ++pos;
    if (pos + 3 > n)
      break;
    auto tag = data[pos++];
    size_t size = size_t(data[pos]) * 256 + data[pos + 1];
    if (tag == 0xda || size < 2 || size > n - pos)
      break;
    if ((tag == 0xc0 || tag == 0xc1 || tag == 0xc2) && size >= 8) {
      volume({data[pos + 3] * 256 + data[pos + 4],
              data[pos + 5] * 256 + data[pos + 6], 3});
      found = true;
      break;
    }
    pos += size;
  }
  need(found, "E_IMAGE_DECODE", "unsupported JPEG header");
  return owned(
      cv::imdecode(cv::Mat(1, int(n), CV_8U, const_cast<uint8_t *>(data)),
                   cv::IMREAD_COLOR | cv::IMREAD_IGNORE_ORIENTATION));
}
inline Tensor jpeg(const Tensor &x, int64_t quality) {
  need(quality >= 1 && quality <= 100, "E_IMAGE_ARGUMENT",
       "JPEG quality must be 1..100");
  auto data = std::make_shared<std::vector<uint8_t>>();
  need(cv::imencode(".jpg", image(x), *data,
                    {cv::IMWRITE_JPEG_QUALITY, int(quality)}),
       "E_IMAGE_ENCODE", "cannot encode JPEG");
  auto out = Tensor::layout({int64_t(data->size())}, dtype("u8"));
  out.storage->ptr = std::shared_ptr<void>(data, data->data());
  return out;
}
inline Tensor color(const Tensor &x, const string &code) {
  static const struct {
    const char *s;
    int mode, channels;
  } table[] = {
      {"BGR_RGB", cv::COLOR_BGR2RGB, 3},   {"RGB_BGR", cv::COLOR_RGB2BGR, 3},
      {"BGR_GRAY", cv::COLOR_BGR2GRAY, 1}, {"RGB_GRAY", cv::COLOR_RGB2GRAY, 1},
      {"GRAY_BGR", cv::COLOR_GRAY2BGR, 3}, {"BGR_HSV", cv::COLOR_BGR2HSV, 3},
      {"HSV_BGR", cv::COLOR_HSV2BGR, 3},   {"BGR_RGBA", cv::COLOR_BGR2RGBA, 4},
      {"RGBA_BGR", cv::COLOR_RGBA2BGR, 3}, {"RGBA_RGB", cv::COLOR_RGBA2RGB, 3}};
  auto input = image(x);
  for (auto &op : table)
    if (op.s == code) {
      auto out =
          Tensor::cpu({input.rows, input.cols, op.channels}, dtype("u8"));
      auto dst = image(out);
      cv::cvtColor(input, dst, op.mode);
      need(dst.data == out.data(), "E_IMAGE_LAYOUT",
           "unexpected conversion output");
      return out;
    }
  throw Error("E_IMAGE_ARGUMENT", "unknown color conversion");
}
inline Tensor resize(const Tensor &x, int64_t h, int64_t w,
                     const string &method) {
  int mode = method == "linear"    ? cv::INTER_LINEAR
             : method == "area"    ? cv::INTER_AREA
             : method == "nearest" ? cv::INTER_NEAREST
             : method == "cubic"   ? cv::INTER_CUBIC
                                   : -1;
  need(mode >= 0, "E_IMAGE_ARGUMENT", "unknown interpolation");
  auto src = image(x);
  auto out = Tensor::cpu({h, w, src.channels()}, dtype("u8"));
  cv::resize(src, image(out), cv::Size(int(w), int(h)), 0, 0, mode);
  return out;
}
inline cv::Scalar pixel(const Shape &bgr) {
  need(bgr.size() == 3 &&
           std::all_of(bgr.begin(), bgr.end(),
                       [](auto n) { return n >= 0 && n <= 255; }),
       "E_IMAGE_ARGUMENT", "expected BGR triplet");
  return {double(bgr[0]), double(bgr[1]), double(bgr[2])};
}
inline Tensor pad(const Tensor &x, const Shape &b, const Shape &bgr) {
  need(b.size() == 4 &&
           std::all_of(b.begin(), b.end(),
                       [](auto n) { return n >= 0 && n <= 65536; }),
       "E_IMAGE_ARGUMENT", "expected top, bottom, left, right");
  auto src = image(x);
  auto y = Tensor::cpu(
      {src.rows + b[0] + b[1], src.cols + b[2] + b[3], src.channels()},
      dtype("u8"));
  cv::copyMakeBorder(src, image(y), b[0], b[1], b[2], b[3], cv::BORDER_CONSTANT,
                     pixel(bgr));
  return y;
}
inline Tensor normalize(const Tensor &x, const string &layout,
                        const std::vector<double> &mean,
                        const std::vector<double> &scale) {
  auto src = image(x);
  int c = src.channels(), h = src.rows, w = src.cols;
  need((layout == "NCHW" || layout == "NHWC") && mean.size() == size_t(c) &&
           scale.size() == size_t(c),
       "E_IMAGE_ARGUMENT",
       "expected NCHW or NHWC with per-channel mean and scale");
  bool planar = layout == "NCHW";
  auto y =
      Tensor::cpu(planar ? Shape{1, c, h, w} : Shape{1, h, w, c}, dtype("f32"));
  auto *dst = reinterpret_cast<float *>(y.data());
  for (int r = 0; r < h; ++r) {
    auto p = src.ptr<uint8_t>(r);
    for (int k = 0; k < w; ++k)
      for (int j = 0; j < c; ++j)
        dst[planar ? (j * h + r) * w + k : (r * w + k) * c + j] =
            float((p[k * c + j] - mean[j]) * scale[j]);
  }
  return y;
}
inline Tensor warp(const Tensor &x, std::vector<double> m, int64_t h,
                   int64_t w) {
  need(m.size() == 6, "E_IMAGE_ARGUMENT", "expected affine matrix 2x3");
  auto src = image(x);
  auto y = Tensor::cpu({h, w, src.channels()}, dtype("u8"));
  cv::warpAffine(src, image(y), cv::Mat(2, 3, CV_64F, m.data()),
                 cv::Size(int(w), int(h)));
  return y;
}
inline Tensor laplacian(const Tensor &x) {
  auto src = image(x);
  auto y = Tensor::cpu(x.shape, dtype("f32"));
  cv::Laplacian(src,
                cv::Mat(src.rows, src.cols, CV_32FC(src.channels()), y.data()),
                CV_32F);
  return y;
}
inline Tensor histogram(const Tensor &x, int64_t chan, int64_t bins) {
  auto src = image(x);
  need(chan >= 0 && chan < src.channels() && bins >= 1 && bins <= 65536,
       "E_IMAGE_ARGUMENT", "invalid histogram parameters");
  int c = chan, n = bins;
  float endpoints[] = {0, 256};
  const float *ranges[] = {endpoints};
  auto y = Tensor::cpu({bins}, dtype("f32"));
  cv::Mat dst(n, 1, CV_32F, y.data());
  cv::calcHist(&src, 1, &c, cv::Mat(), dst, 1, &n, ranges);
  return y;
}
inline Tensor statistics(const Tensor &x) {
  auto src = image(x);
  cv::Scalar mean, sd;
  cv::meanStdDev(src, mean, sd);
  auto y = Tensor::cpu({2, src.channels()}, dtype("f64"));
  auto data = reinterpret_cast<double *>(y.data());
  for (int i = 0; i < src.channels(); ++i) {
    data[i] = mean[i];
    data[src.channels() + i] = sd[i];
  }
  return y;
}
inline Tensor blend(const Tensor &a, const Tensor &b, double alpha) {
  need(a.shape == b.shape && alpha >= 0 && alpha <= 1, "E_IMAGE_ARGUMENT",
       "image or alpha mismatch");
  auto x = image(a), z = image(b);
  auto y = Tensor::cpu(a.shape, a.type);
  cv::addWeighted(x, alpha, z, 1 - alpha, 0, image(y));
  return y;
}
inline Tensor rectangle(const Tensor &x, const Shape &box, const Shape &bgr) {
  auto src = image(x);
  need(box.size() == 4 && box[0] >= 0 && box[1] >= 0 && box[2] > box[0] &&
           box[3] > box[1] && box[2] <= src.cols && box[3] <= src.rows,
       "E_IMAGE_ARGUMENT", "expected in-bounds xyxy box");
  auto dst = src.clone();
  stats.host += x.size();
  cv::rectangle(dst, cv::Rect(box[0], box[1], box[2] - box[0], box[3] - box[1]),
                pixel(bgr));
  return owned(dst);
}
inline cv::Mat matrix(const Tensor &x) {
  host_dense(x);
  need(x.shape.size() == 2 && (name(x.type) == "f32" || name(x.type) == "f64"),
       "E_TENSOR_ARGUMENT", "expected a dense f32 or f64 matrix");
  return cv::Mat(x.shape[0], x.shape[1], x.type.bits == 32 ? CV_32F : CV_64F,
                 x.data());
}
inline Tensor matmul(const Tensor &x, const Tensor &y) {
  auto a = matrix(x), b = matrix(y);
  need(a.type() == b.type() && a.cols == b.rows, "E_TENSOR_SHAPE",
       "incompatible matrix shapes or dtypes");
  auto out = Tensor::cpu({a.rows, b.cols}, x.type);
  auto target = matrix(out);
  cv::gemm(a, b, 1.0, cv::noArray(), 0.0, target);
  return out;
}
inline Tensor svd(const Tensor &x, const string &part) {
  host_dense(x);
  need(part == "s" || part == "u" || part == "vt", "E_TENSOR_ARGUMENT",
       "expected s, u or vt");
  cv::SVD result(matrix(x), part == "s" ? cv::SVD::NO_UV : 0);
  cv::Mat m = part == "s" ? result.w : part == "u" ? result.u : result.vt;
  auto y = Tensor::layout({m.rows, m.cols}, x.type);
  need(m.isContinuous(), "E_TENSOR_LAYOUT", "SVD output not contiguous");
  y.storage->ptr = std::shared_ptr<void>(std::make_shared<cv::Mat>(m), m.data);
  return y;
}
} // namespace nx::vision
