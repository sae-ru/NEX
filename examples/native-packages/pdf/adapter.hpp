#pragma once
#include "../buffers.hpp"
#include <CoreGraphics/CoreGraphics.h>
#include <memory>

namespace nexkit {
inline size_t page_count(const uint8_t* data, size_t count) {
  auto provider = CGDataProviderCreateWithData(nullptr, data, bounded(count), nullptr);
  check(provider != nullptr);
  std::unique_ptr<CGDataProvider, decltype(&CGDataProviderRelease)> source(provider, CGDataProviderRelease);
  auto document = CGPDFDocumentCreateWithProvider(source.get());
  check(document != nullptr);
  std::unique_ptr<CGPDFDocument, decltype(&CGPDFDocumentRelease)> pdf(document, CGPDFDocumentRelease);
  check(CGPDFDocumentIsUnlocked(pdf.get()));
  return CGPDFDocumentGetNumberOfPages(pdf.get());
}
} // namespace nexkit
