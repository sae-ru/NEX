#pragma once

#include "nex_http_files.h"
#include <array>
#include <optional>
#include <cstdint>
#include <string_view>

namespace nexrt::http_files {

enum class MediaFormat { Unknown, Jpeg, Gif, Avi, Matroska, Mp3, Mp4 };

inline unsigned octet(char ch) { return static_cast<unsigned char>(ch); }

inline uint32_t mediaWord(std::string_view data) {
  return (octet(data[0]) << 24) | (octet(data[1]) << 16) |
    (octet(data[2]) << 8) | octet(data[3]);
}

inline bool mp4Header(std::string_view header, size_t fileSize) {
  size_t offset = 0;
  while (header.size() - offset >= 8) {
    const auto box = header.substr(offset);
    const auto size = mediaWord(box);
    if (size < 8 || size > box.size()) return false;
    const auto type = box.substr(4, 4);
    if (type == "ftyp") {
      if (size < 16 || size % 4 || fileSize - offset - size < 8) return false;
      const auto brand = box.substr(8, 4);
      // Image formats and QuickTime also use ISO media file type boxes.
      return brand == "isom" || brand == "mp41" || brand == "mp42" ||
        (brand.starts_with("iso") && brand[3] >= '2' && brand[3] <= '9') ||
        brand == "avc1" || brand == "dash" || brand == "M4V " || brand == "M4A " ||
        brand == "MSNV" || brand == "cmfc" || brand == "cmfs";
    }
    if (type != "free" && type != "skip" && type != "wide") return false;
    offset += size;
  }
  return false;
}

inline std::optional<uint64_t> ebmlInteger(std::string_view &bytes, bool size) {
  if (bytes.empty() || bytes.front() == 0) return std::nullopt;
  unsigned mask = 0x80;
  size_t length = 1;
  const auto first = octet(bytes.front());
  while (!(first & mask)) {
    mask >>= 1;
    ++length;
  }
  if (length > bytes.size() || (!size && length > 4)) return std::nullopt;
  uint64_t value = size ? first & (mask - 1) : first;
  for (size_t i = 1; i < length; ++i) value = (value << 8) | octet(bytes[i]);
  bytes.remove_prefix(length);
  return value;
}

inline bool matroskaHeader(std::string_view header) {
  header.remove_prefix(4);
  const auto size = ebmlInteger(header, true);
  if (!size || *size > header.size()) return false;
  header = header.substr(0, size_t(*size));
  while (!header.empty()) {
    const auto element = ebmlInteger(header, false);
    const auto length = ebmlInteger(header, true);
    if (!element || !length || *length > header.size()) return false;
    if (*element == 0x4282) return header.substr(0, size_t(*length)) == "matroska";
    header.remove_prefix(size_t(*length));
  }
  return false;
}

struct Mp3Frame {
  unsigned rate;
  size_t length;
};

inline std::optional<Mp3Frame> mp3Frame(std::string_view data) {
  if (data.size() < 4) return std::nullopt;
  const auto word = mediaWord(data);
  const auto version = (word >> 19) & 3;
  const auto layer = (word >> 17) & 3;
  const auto bitrate = (word >> 12) & 15;
  const auto rate = (word >> 10) & 3;
  if ((word >> 21) != 0x7ff || version == 1 || layer != 1 ||
      bitrate == 0 || bitrate == 15 || rate == 3 || (word & 3) == 2) return std::nullopt;
  constexpr unsigned rates[] = {44100, 48000, 32000};
  constexpr unsigned high[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
  constexpr unsigned low[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
  const auto frequency = rates[rate] / (version == 3 ? 1 : version == 2 ? 2 : 4);
  const auto bitsPerSecond = 1000 * (version == 3 ? high[bitrate] : low[bitrate]);
  return Mp3Frame{frequency, (version == 3 ? 144 : 72) * bitsPerSecond / frequency + ((word >> 9) & 1)};
}

inline bool mp3Header(const OpenFile &file, std::string_view header) {
  size_t offset = 0;
  if (header.starts_with("ID3")) {
    if (header.size() < 10 || octet(header[3]) < 2 || octet(header[3]) > 4 ||
        octet(header[4]) == 0xff) return false;
    size_t tag = 0;
    for (const auto byte : header.substr(6, 4)) {
      if (octet(byte) > 0x7f) return false;
      tag = (tag << 7) | octet(byte);
    }
    offset = 10 + tag + ((octet(header[3]) == 4 && (octet(header[5]) & 0x10)) ? 10 : 0);
  }
  if (offset > file.size || file.size - offset < 4) return false;
  std::array<char, 4> frame{};
  if (readAt(file.fd.get(), frame, offset) != frame.size()) return false;
  const auto first = mp3Frame({frame.data(), frame.size()});
  if (!first || first->length > file.size - offset) return false;
  offset += first->length;
  if (offset == file.size) return true;
  if (readAt(file.fd.get(), frame, offset) != frame.size()) return false;
  const std::string_view next(frame.data(), frame.size());
  if (file.size - offset == 128 && next.starts_with("TAG")) return true;
  const auto second = mp3Frame(next);
  return second && second->rate == first->rate && second->length <= file.size - offset;
}

inline MediaFormat probeMedia(const OpenFile &file) {
  // Inspect container headers only. Payload remains in the open file and is
  // streamed by the HTTP file sender or passed to the configured decoder.
  std::array<char, 4096> buffer{};
  const auto bytes = readAt(file.fd.get(), std::span(buffer).first(std::min(file.size, buffer.size())), 0);
  const std::string_view header(buffer.data(), bytes);
  if (header.size() >= 6 && header.starts_with("\xff\xd8\xff")) {
    const auto marker = octet(header[3]);
    const auto size = (octet(header[4]) << 8) | octet(header[5]);
    if (((marker >= 0xc0 && marker <= 0xcf) || marker == 0xdb || marker == 0xdd ||
         (marker >= 0xe0 && marker <= 0xef) || marker == 0xfe) &&
        size >= 2 && size < file.size - 4) return MediaFormat::Jpeg;
  }
  if (header.size() >= 14 && (header.starts_with("GIF87a") || header.starts_with("GIF89a")) &&
      (header[6] || header[7]) && (header[8] || header[9])) {
    const auto flags = octet(header[10]);
    const auto block = 13 + ((flags & 0x80) ? (3u << ((flags & 7) + 1)) : 0);
    if (block < header.size() && (header[block] == ',' || header[block] == '!')) return MediaFormat::Gif;
  }
  if (header.size() >= 20 && header.starts_with("RIFF") && header.substr(8, 4) == "AVI ") {
    const auto size = octet(header[4]) | (octet(header[5]) << 8) |
      (octet(header[6]) << 16) | (octet(header[7]) << 24);
    if (size >= 12 && size <= file.size - 8) return MediaFormat::Avi;
  }
  if (header.starts_with("\x1a\x45\xdf\xa3") && matroskaHeader(header)) return MediaFormat::Matroska;
  if (mp4Header(header, file.size)) return MediaFormat::Mp4;
  if (mp3Header(file, header)) return MediaFormat::Mp3;
  return MediaFormat::Unknown;
}

} // namespace nexrt::http_files
