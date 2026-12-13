"""Rebuild the isolated AVX2 comparison using the SDK's actual kernel."""
import argparse
import hashlib
import json
import platform
from pathlib import Path
import random
import statistics
import subprocess
import tempfile


PROGRAM = r"""// Test the exact AVX2 function extracted by bench_sdk_avx2.py against an
// independent, vectorizable C++ reference. Both use caller-owned storage.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

@KERNEL@

__attribute__((noinline,target("avx2")))
uint32_t reference(const float *src,float *dst,size_t count,float scale,float bias) {
  uint32_t bad=0;
  for(size_t i=0;i<count;++i) {
    const float value=src[i]*scale+bias;
    bad|=!std::isfinite(value);
    dst[i]=value==0.0f?0.0f:value;
  }
  return bad;
}

__attribute__((noinline))
uint32_t kernel(const float *src,float *dst,size_t count,float scale,float bias) {
  uint32_t bad=0;
  auto transform=bias!=0 && scale==-1?affineAvx2<-1>:
                 bias!=0 && scale==1?affineAvx2<1>:affineAvx2<0>;
  const size_t done=transform(reinterpret_cast<const uint8_t*>(src),
                         reinterpret_cast<uint8_t*>(dst),count,scale,bias,bad);
  if(done!=count)std::abort();
  return bad;
}

int main(){
  if(!__builtin_cpu_supports("avx2"))return 2;
  constexpr size_t n=16384;
  constexpr int passes=256;
  std::vector<float> x(n+1),y(n+1),z(n+1);
  for(size_t i=0;i<n;++i)x[i+1]=float(int(i%2053)-1026)*0.03125f;
  x[1]=-0.0f;
  auto verify=[&](float a,float b){
    if(kernel(x.data()+1,y.data()+1,n,a,b) || reference(x.data()+1,z.data()+1,n,a,b)
        || std::memcmp(y.data()+1,z.data()+1,n*sizeof(float)))std::abort();
  };
  verify(1.0f,-0.0f);
  verify(1.0f,-1.0f);
  verify(-1.0f,1.0f);
  verify(-1.125f,0.25f);
  for(size_t width=0;width<=65;++width){
    std::fill(y.begin(),y.end(),42.0f);
    uint32_t bad=0;
    size_t done=affineAvx2<0>(reinterpret_cast<uint8_t*>(x.data()+1),
                      reinterpret_cast<uint8_t*>(y.data()+1),width,-1.125f,0.25f,bad);
    if(done!=width/8*8 || bad || y[0]!=42.0f || y[done+1]!=42.0f ||
       std::memcmp(y.data()+1,z.data()+1,done*sizeof(float)))return 5;
  }
  y[0]=0.0f; // The sentinel is outside the timed, offset output.
  for(size_t lane=0;lane<40;++lane){
    float saved=x[lane+1];
    x[lane+1]=std::numeric_limits<float>::max();
    if(!kernel(x.data()+1,y.data()+1,40,2.0f,0.0f))return 6;
    x[lane+1]=saved;
  }
  x[n]=std::numeric_limits<float>::max();
  if(!kernel(x.data()+1,y.data()+1,n,2.0f,0.0f))return 3;
  x[n]=1.0f;
  using Clock=std::chrono::steady_clock;
  auto time=[&](auto op,auto &out){
    const auto start=Clock::now();
    uint32_t error=0;
    for(int p=0;p<passes;++p) {
      error|=op(x.data()+1,out.data()+1,n,-1.125f,float(p%7)*0.25f);
      asm volatile(""::"r"(out.data()):"memory");
    }
    if(error)std::abort();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
  };
  for(int i=-1;i<30;++i) {
    long long a,b;
    if(i%2){a=time(kernel,y);b=time(reference,z);}
    else{b=time(reference,z);a=time(kernel,y);}
    if(a<=0||b<=0||std::memcmp(y.data(),z.data(),y.size()*sizeof(float)))return 4;
    if(i>=0)std::printf("%lld %lld\n",a,b);
  }
  return 0;
}"""


def source():
    path = Path(__file__).resolve().parents[1] / 'runtime' / 'sdk_dense.cpp'
    text = path.read_text(encoding='utf-8')
    start = text.index('template<int Unit>\n__attribute__((target("avx2")))')
    stop = text.index('\n}\n#endif\n\nValue run(', start) + 2
    code = text[start:stop]
    if 'affineAvx2(' not in code:
        raise RuntimeError('AVX2 source layout changed')
    return PROGRAM.replace('@KERNEL@', code).encode('utf-8')


def measure(samples):
    if len(samples) != 30 or any(len(pair) != 2 or min(pair) <= 0 for pair in samples):
        raise ValueError('expected 30 nonzero AVX2 pairs')
    ratios = [a/b for a, b in samples]
    rng = random.Random(828)
    boot = sorted(statistics.median(rng.choices(ratios, k=len(samples))) for _ in range(10000))
    return {'items': 16384, 'iterations': 256, 'samples_ns': samples,
            'median_ns': dict(zip(('nex_kernel', 'cpp'), map(statistics.median, zip(*samples)))),
            'paired_ratio': statistics.median(ratios), 'ci95': [boot[249], boot[9749]]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default='clang++')
    parser.add_argument('--emit', type=Path, help='Only write the C++ source for another host')
    args = parser.parse_args()
    code = source()
    if args.emit:
        args.emit.write_bytes(code)
        return
    if platform.machine().lower() not in ('x86_64', 'amd64'):
        parser.error('execute on x86-64 or use --emit')
    with tempfile.TemporaryDirectory(prefix='avx2-vs-cpp-') as directory:
        root = Path(directory)
        cpp = root / 'avx2.cpp'
        cpp.write_bytes(code)
        exe = root / ('avx2.exe' if platform.system() == 'Windows' else 'avx2')
        flags = ['-std=c++20', '-ffp-contract=off', '-fno-fast-math', '-O3']
        subprocess.run([args.cxx, *flags, cpp, '-o', exe], check=True)
        test = subprocess.run([exe], text=True, stdout=subprocess.PIPE, timeout=120)
        if test.returncode == 2:
            parser.error('AVX2 is not enabled by this CPU and OS')
        test.check_returncode()
        results = measure([list(map(int, row.split())) for row in test.stdout.splitlines()])
        results.update(test='isolated AVX2 kernel', flags=flags, host=platform.platform(),
                       compiler=subprocess.check_output([args.cxx, '--version'], text=True).splitlines()[0],
                       sha256={'source': hashlib.sha256(code).hexdigest(),
                               'executable': hashlib.sha256(exe.read_bytes()).hexdigest()})
        print(json.dumps(results, indent=2))


if __name__ == '__main__':
    main()
