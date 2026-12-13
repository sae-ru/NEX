// Query only a trusted, compiled RKNN artifact on its target board.
// c++ -std=c++20 -I<rknn> -I<sdk>/share/nex/runtime inspect_rknn.cpp /path/to/librknnrt.so -o inspect
#include "rknn_api.h"
#include "third_party/json.hpp"
#include <iostream>
#include <stdexcept>

static void check(int status) {
  if (status != RKNN_SUCC)
    throw std::runtime_error("RKNN returned " + std::to_string(status));
}

int main(int argc, char **argv) try {
  if (argc != 2) throw std::runtime_error("expected model.rknn path");
  struct Session {
    rknn_context ctx{};
    ~Session() { if (ctx) rknn_destroy(ctx); }
  } session;
  check(rknn_init(&session.ctx, argv[1], 0, 0, nullptr));
  rknn_input_output_num n{};
  check(rknn_query(session.ctx, RKNN_QUERY_IN_OUT_NUM, &n, sizeof(n)));
  rknn_sdk_version version{};
  check(rknn_query(session.ctx, RKNN_QUERY_SDK_VERSION, &version, sizeof(version)));
  nlohmann::json result{{"runtime", version.api_version}, {"driver", version.drv_version}};
  for (bool input : {true, false}) {
    auto &ports = result[input ? "inputs" : "outputs"] = nlohmann::json::array();
    for (uint32_t i = 0; i < (input ? n.n_input : n.n_output); ++i) {
      rknn_tensor_attr attr{};
      attr.index = i;
      check(rknn_query(session.ctx, input ? RKNN_QUERY_INPUT_ATTR : RKNN_QUERY_OUTPUT_ATTR,
                       &attr, sizeof(attr)));
      if (attr.n_dims > RKNN_MAX_DIMS) throw std::runtime_error("invalid port rank");
      ports.push_back({{"index", i}, {"name", attr.name}, {"bytes", attr.size},
          {"shape", std::vector<uint32_t>(attr.dims, attr.dims + attr.n_dims)},
          {"format", get_format_string(attr.fmt)}, {"type", get_type_string(attr.type)},
          {"quantization", get_qnt_type_string(attr.qnt_type)}, {"scale", attr.scale},
          {"zero_point", attr.zp}});
    }
  }
  std::cout << result.dump() << '\n';
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
