#pragma once
#include "artifact.hpp"
#include "third_party/json.hpp"
#include <bit>
#include <set>

namespace nx {
// A single immutable CPU tensor, copied once from an operator-pinned artifact.
// Validate the entire offset table before exposing even the requested tensor.
inline Tensor loadWeight(const string &alias, const string &key) {
  using Json = nlohmann::json;
  auto raw = artifact(alias);
  auto validate = [](bool ok) {
    need(ok, "E_TENSOR_WEIGHTS",
         "invalid SafeTensors layout or unsupported tensor");
  };
  validate(std::endian::native == std::endian::little && raw.size() >= 10);
  uint64_t length = 0;
  std::memcpy(&length, raw.data(), 8);
  validate(length <= 16 * 1024 * 1024 && length <= raw.size() - 8 &&
           length > 1 && raw[8] == '{');
  auto base = raw.data() + 8 + length;
  auto n = raw.size() - 8 - length;
  std::vector<std::set<string>> names;
  try {
    auto header =
        Json::parse(raw.data() + 8, base,
                    [&](int depth, Json::parse_event_t event, Json &v) {
                      validate(depth <= 4);
                      if (event == Json::parse_event_t::object_start)
                        names.emplace_back();
                      if (event == Json::parse_event_t::object_end)
                        names.pop_back();
                      if (event == Json::parse_event_t::key)
                        validate(names.back().insert(v.get<string>()).second);
                      return true;
                    });
    validate(header.is_object() && header.size() <= 100000);
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    Shape shape;
    DLDataType type{};
    uint64_t offset = 0;
    for (const auto &[name, entry] : header.items()) {
      validate(entry.is_object());
      if (name == "__metadata__") {
        for (const auto &value : entry)
          validate(value.is_string());
        continue;
      }
      const auto &indices = entry.at("data_offsets"), &dims = entry.at("shape");
      validate(indices.is_array() && indices.size() == 2 &&
               indices[0].is_number_unsigned() &&
               indices[1].is_number_unsigned() && dims.is_array() &&
               dims.size() <= 8);
      auto begin = indices[0].get<uint64_t>(), end = indices[1].get<uint64_t>();
      validate(begin <= end && end <= n);
      auto label = entry.at("dtype").get<string>();
      for (auto &c : label)
        if (c >= 'A' && c <= 'Z')
          c = char(c + 'a' - 'A');
      auto kind = dtype(label);
      Shape current;
      uint64_t count = 1;
      for (const auto &d : dims) {
        validate(d.is_number_unsigned() &&
                 d.get<uint64_t>() <= uint64_t(INT64_MAX));
        current.push_back(d.get<int64_t>());
        count = mul(count, current.back());
      }
      validate(end - begin == mul(count, kind.bits / 8));
      ranges.emplace_back(begin, end);
      if (name == key) {
        shape = std::move(current);
        type = kind;
        offset = begin;
      }
    }
    std::sort(ranges.begin(), ranges.end());
    uint64_t cursor = 0;
    for (auto [start, end] : ranges) {
      validate(start == cursor);
      cursor = end;
    }
    validate(cursor == n);
    need(type.bits != 0, "E_TENSOR_WEIGHT_KEY",
         "no tensor with the requested key");
    bytes(shape, type);
    return Tensor::cpu(shape, type, base + offset);
  } catch (const Json::exception &) {
    throw Error("E_TENSOR_WEIGHTS", "invalid SafeTensors header");
  }
}
} // namespace nx
