// Link the same vendor session and host buffers as the FFI module. No NEX
// runtime or FFI on the measured path. Only host input to host output is timed.
#include "session/module.cpp"
#include <array>
#include <iostream>

#ifndef NEX_BENCH_TOTAL
#define NEX_BENCH_TOTAL 352
#endif
static_assert(NEX_BENCH_TOTAL>32 && (NEX_BENCH_TOTAL-32)%320==0);
#ifdef NEX_BENCH_BATCH
constexpr int frames=8;
#else
constexpr int frames=1;
#endif

int main() try {
  State state;
  if (state.inputs.size()!=1 || state.outputs.size()!=1) return 2;
  state.engine=std::make_unique<Engine>();
  state.engine->open(state.inputs,state.outputs);
  std::array<Buffer,2> inputs, expected;
  for (int k=0;k<2;++k) {
    auto &x=inputs[k];
    x.resize(state.inputs[0].size());
    std::ifstream f("x"+std::to_string(k),std::ios::binary);
    if (!f.read(reinterpret_cast<char*>(x.data()),x.size()) || f.peek()!=EOF) return 3;
    validateBytes(x,config().at("inputs")[0]);
  }
  for (int base=0;base<NEX_BENCH_TOTAL;base+=frames) {
    std::array<Buffer,frames> outputs;
    auto start=std::chrono::steady_clock::now();
    for (int j=0;j<frames;++j) {
      const auto &x=inputs[(base+j)%2];
      std::memcpy(state.inputs[0].data(),x.data(),x.size());
      state.engine->run();
      outputs[j]=state.outputs[0];
    }
    auto end=std::chrono::steady_clock::now();
    for (int j=0;j<frames;++j) {
      int i=base+j, k=i%2;
      const auto &result=outputs[j];
      validateBytes(result,config().at("outputs")[0]);
      if (i<2) {
        expected[k]=result;
        std::ofstream file("y"+std::to_string(k),std::ios::binary);
        if (!file.write(reinterpret_cast<const char*>(result.data()),result.size())) return 4;
      }
      if (expected[k]!=result) return 5;
    }
    if (base>=32)
      std::cout<<std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count()<<'\n';
  }
  return expected[0]==expected[1]?6:0;
} catch (const std::exception &e) {
  std::cerr<<e.what()<<'\n';
  return 1;
}
