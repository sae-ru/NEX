#pragma once
#include "../buffers.hpp"
#include <png.h>

namespace nexkit {
struct Image {
  png_image value{};
  Image() { value.version = PNG_IMAGE_VERSION; }
  ~Image() { png_image_free(&value); }
};

inline Buffer encode_rgba(const uint8_t* data, size_t count, int width, int height) {
  check(count == image_size(width, height, 4));
  Image img;
  img.value.width = width;
  img.value.height = height;
  img.value.format = PNG_FORMAT_RGBA;
  size_t length = 0;
  check(png_image_write_to_memory(&img.value, nullptr, &length, 0, data, 0, nullptr));
  Buffer out(bounded(length));
  check(png_image_write_to_memory(&img.value, out.data(), &length, 0, data, 0, nullptr));
  out.resize(length);
  return out;
}

inline Buffer decode_rgba(const uint8_t* data, size_t count) {
  Image img;
  check(png_image_begin_read_from_memory(&img.value, data, bounded(count)));
  img.value.format = PNG_FORMAT_RGBA;
  Buffer out(image_size(img.value.width, img.value.height, 4));
  check(png_image_finish_read(&img.value, nullptr, out.data(), 0, nullptr));
  return out;
}
} // namespace nexkit
