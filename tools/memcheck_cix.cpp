// Keep the vendor runtime (including its private LLVM) in an isolated process.
#include "zhouyi_provider_factory.h"
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
const OrtApi *api;
void check(OrtStatus *status) {
  if (!status)
    return;
  std::string message = api->GetErrorMessage(status);
  api->ReleaseStatus(status);
  throw std::runtime_error(message);
}
struct Cycle {
  OrtEnv *env{};
  OrtSessionOptions *options{};
  OrtSession *session{};
  OrtMemoryInfo *memory{};
  OrtValue *input{}, *output{};
  std::array<float, 6> values{1, 2, 3, 4, 5, 6};
  ~Cycle() {
    if (output)
      api->ReleaseValue(output);
    if (input)
      api->ReleaseValue(input);
    if (memory)
      api->ReleaseMemoryInfo(memory);
    if (session)
      api->ReleaseSession(session);
    if (options)
      api->ReleaseSessionOptions(options);
    if (env)
      api->ReleaseEnv(env);
  }
  void run() {
    check(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "memcheck", &env));
    check(api->CreateSessionOptions(&options));
    check(api->SetIntraOpNumThreads(options, 1));
    check(api->SetInterOpNumThreads(options, 1));
    check(api->AddSessionConfigEntry(options, "session.disable_cpu_ep_fallback",
                                     "1"));
    check(OrtSessionOptionsAppendExecutionProvider_Zhouyi(options));
    check(api->CreateSession(env, "test.onnx", options, &session));
    check(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault,
                                   &memory));
    const int64_t shape[] = {3, 2};
    check(api->CreateTensorWithDataAsOrtValue(
        memory, values.data(), sizeof(values), shape, 2,
        ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input));
    const char *x = "X", *y = "Y";
    const OrtValue *in = input;
    check(api->Run(session, nullptr, &x, &in, 1, &y, 1, &output));
    OrtTensorTypeAndShapeInfo *info{};
    check(api->GetTensorTypeAndShape(output, &info));
    size_t size = 0;
    auto status = api->GetTensorShapeElementCount(info, &size);
    api->ReleaseTensorTypeAndShapeInfo(info);
    check(status);
    if (size != 6)
      throw std::runtime_error("wrong result shape");
    void *data{};
    check(api->GetTensorMutableData(output, &data));
    for (size_t i = 0; i < size; ++i)
      if (static_cast<float *>(data)[i] != values[i] * values[i])
        throw std::runtime_error("wrong NPU result");
    for (const auto &fd :
         std::filesystem::directory_iterator("/proc/self/fd")) {
      std::error_code ec;
      if (std::filesystem::read_symlink(fd.path(), ec) == "/dev/aipu" && !ec)
        return;
    }
    throw std::runtime_error("AIPU device not opened");
  }
};
} // namespace
int main(int argc, char **argv) try {
  api = OrtGetApiBase()->GetApi(ORT_API_VERSION);
  if (!api || argc != 2)
    return 2;
  int n = std::atoi(argv[1]);
  if (n < 1 || n > 1000)
    return 2;
  for (int i = 0; i < n; ++i)
    Cycle{}.run();
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
