#pragma once

#include "../buffers.hpp"
#include <podofo/podofo.h>
#include <span>

namespace nexkit {
namespace pdf {
inline constexpr unsigned max_pages = 512;

inline void load(PoDoFo::PdfMemDocument& document, std::span<const uint8_t> input) {
  check(!input.empty());
  document.LoadFromBuffer(PoDoFo::bufferview(reinterpret_cast<const char*>(input.data()),
                                             bounded(input.size())));
}

inline Buffer save(PoDoFo::PdfMemDocument& document) {
  Buffer output(limit);
  PoDoFo::SpanStreamDevice device(reinterpret_cast<char*>(output.data()), output.size());
  document.Save(device);
  output.resize(bounded(device.GetPosition()));
  return output;
}
} // namespace pdf

inline std::vector<uint8_t> blank_a4() {
  PoDoFo::PdfMemDocument document;
  document.GetPages().CreatePage(PoDoFo::PdfPageSize::A4);
  return pdf::save(document);
}

inline unsigned page_count(std::span<const uint8_t> input) {
  PoDoFo::PdfMemDocument document;
  pdf::load(document, input);
  return document.GetPages().GetCount();
}

inline std::vector<uint8_t> append_pages(std::span<const uint8_t> first,
                                         std::span<const uint8_t> second) {
  PoDoFo::PdfMemDocument document, extra;
  pdf::load(document, first);
  pdf::load(extra, second);
  const auto pages = document.GetPages().GetCount();
  check(pages <= pdf::max_pages && extra.GetPages().GetCount() <= pdf::max_pages - pages);
  document.GetPages().AppendDocumentPages(extra);
  return pdf::save(document);
}
} // namespace nexkit
