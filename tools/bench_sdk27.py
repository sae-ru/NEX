"""Paired timings of compiled NEX and independent C++20 programs, SDK 2.7."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import sys
import tempfile

# Every iteration consumes the result. Generation and process startup are outside
# the clock in both executables. Keep the raw timings, including slow samples.
CASES = [
    ('matrix_sum', 2048, 'unwrap(m::sum_i32(view))', 'rows(data)'),
    ('filter_sum', 1024, 'unwrap(p::sum_above_i32(col, i % 11, 65536))', 'above(data, i%11)'),
    ('top_k', 160, 'score(unwrap(p::top_k_i32(col, 32)))', 'top(data)'),
    ('nth', 24, 'unwrap(p::nth_i32(col, 17000 + i))', 'nth(data, 17000+i)'),
    ('lower_bounds', 24, 'finger(unwrap(p::lower_bounds_i32(sorted, keys)))', 'bounds(ordered, queries)'),
    ('popcount', 1024, 'unwrap(b::count_bits(col))', 'bits(data)'),
    ('parse', 24, 'finger(unwrap(p::parse_lines_i32(lines)))', 'parse(text)'),
    ('format', 24, 'finger(unwrap(p::format_lines_i32(col)))', 'format(data)'),
    ('log1p', 32, 'unwrap(as_i64(unwrap(p::log1p_sum_f32(floats)) * 1000.0))', 'logsum(values)'),
    ('arena', 1024, 'fill_sum(scratch, i % 31)', 'fill_sum(scratch, i%31)'),
]
NEX = '''module sdk27_bench;
import "std/time.nex" as t;
import "std/matrix.nex" as m;
import "std/dense.nex" as d;
import "std/packed.nex" as p;
import "std/arena.nex" as a;
import "std/binary.nex" as b;

fn finger(value: bytes) -> i64 {
  return len(value) * 1000 + value[0] + 3 * value[len(value) / 2] + 7 * value[len(value) - 1];
}
fn score(indices: list<i64>) -> i64 {
  var total = 0;
  var i = 0;
  for pos in indices {
    i = i + 1;
    total = total + pos * i;
  }
  return total;
}
fn fill_sum(s: a::I32, value: i64) -> i64 !{state} {
  assert(unwrap(a::fill_i32(s, value)));
  return unwrap(a::sum_i32(s));
}
fn main() -> unit !{state, io} {
  let col = unwrap(d::pack_i32(list(65536, fn(i: i64) -> i64 {
    return (i * 7919 + 17) % 65521 - 32760;
  }))).data;
  let view = unwrap(m::view(col, 4, 0, [512, 127], [128, 1]));
  let sorted = unwrap(d::pack_i32(list(65536, fn(i: i64) -> i64 {return i / 2;}))).data;
  let keys = unwrap(d::pack_i32(list(8192, fn(i: i64) -> i64 {return (i * 7919 + 17) % 32771;}))).data;
  let floats = unwrap(d::pack_f32(list(65536, fn(i: i64) -> f64 {return as_f64(i % 256) / 256.0;}))).data;
  let lines = unwrap(p::format_lines_i32(col));
  assert(unwrap(p::parse_lines_i32(lines)) == col);
  let owner = unwrap(a::create(262144));
  let scratch = unwrap(a::alloc_i32(owner, 65536));
  var sum = 0;
  var i = 0;
  var start = t::monotonic();
  MEASURE
  assert(unwrap(a::close(owner)));
}
'''
CPP = r'''#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <numeric>
#include <span>
#include <vector>
using I = int64_t;
using Col = std::vector<int32_t>;
using Bytes = std::vector<uint8_t>;
using Ids = std::vector<uint32_t>;
using Clock = std::chrono::steady_clock;
static_assert(std::endian::native == std::endian::little);

template<typename T> I finger(const std::vector<T>& v){
  auto bytes = std::as_bytes(std::span(v));
  return I(bytes.size()) * 1000 + I(bytes.front()) + 3*I(bytes[bytes.size()/2]) + 7*I(bytes.back());
}
I rows(const Col& a){
  I total=0;
  for(int row=0;row<512;++row)
    for(int col=0;col<127;++col)total+=a[128*row+col];
  return total;
}
I above(const Col& a,I threshold){
  I total=0;
  for(auto v:a)if(v>threshold)total+=v;
  return total;
}
auto cmp(const Col& a){
  return [&a](auto i,auto j){return a[i]==a[j]?i<j:a[i]>a[j];};
}
I top(const Col& a){
  Ids heap(32);
  std::iota(heap.begin(),heap.end(),0);
  auto before=cmp(a);
  std::make_heap(heap.begin(),heap.end(),before);
  auto threshold=a[heap.front()];
  for(uint32_t i=32;i<a.size();++i){
    if(a[i]<=threshold)continue;
    std::pop_heap(heap.begin(),heap.end(),before);
    heap.back()=i;
    std::push_heap(heap.begin(),heap.end(),before);
    threshold=a[heap.front()];
  }
  std::sort_heap(heap.begin(),heap.end(),before);
  I sum=0;
  for(size_t i=0;i<heap.size();++i)sum+=I(i+1)*heap[i];
  return sum;
}
I nth(const Col& a,I k){
  Ids ids(a.size());
  std::iota(ids.begin(),ids.end(),0);
  std::nth_element(ids.begin(),ids.begin()+k,ids.end(),cmp(a));
  return ids[k];
}
I bounds(const Col& a, const Col& keys){
  Col result(keys.size());
  for(size_t i=0;i<keys.size();++i)
    result[i]=int32_t(std::lower_bound(a.begin(),a.end(),keys[i])-a.begin());
  return finger(result);
}
I bits(const Col& a){
  I total=0;
  auto buf=std::as_bytes(std::span(a));
  size_t i=0;
  for(;i+8<=buf.size();i+=8){
    uint64_t v;
    std::memcpy(&v,buf.data()+i,8);
    total+=std::popcount(v);
  }
  for(;i<buf.size();i++)total+=std::popcount(uint8_t(buf[i]));
  return total;
}
Bytes print_lines(const Col& a){
  Bytes text;
  text.reserve(a.size()*12);
  for(int32_t v:a){
    char temp[12];
    char* end=std::to_chars(temp,temp+11,v).ptr;
    *end++='\n';
    text.insert(text.end(),temp,end);
  }
  return text;
}
I format(const Col& a){return finger(print_lines(a));}
I parse(const Bytes& text){
  Col values;
  values.reserve(text.size()/4);
  auto p=reinterpret_cast<const char*>(text.data());
  const auto end=p+text.size();
  while(p<end){
    int32_t v;
    auto r=std::from_chars(p,end,v);
    if(r.ec!=std::errc{}||(r.ptr!=end&&*r.ptr!='\n'))std::abort();
    values.push_back(v);
    p=r.ptr+(r.ptr!=end);
  }
  return finger(values);
}
I logsum(const std::vector<float>& values){
  double total=0;
  for(float x:values)total+=std::log1p(double(x));
  return I(total*1000);
}
I fill_sum(Col& scratch, I x){
  std::fill(scratch.begin(),scratch.end(),int32_t(x));
  return std::accumulate(scratch.begin(),scratch.end(),I(0));
}
int main(){
  Col data(65536),ordered(65536),queries(8192),scratch(65536);
  std::vector<float> values(65536);
  for(int i=0;i<65536;++i){
    data[i]=(i*7919+17)%65521-32760;
    ordered[i]=i/2;
    values[i]=(i%256)/256.0f;
  }
  for(int i=0;i<8192;++i)queries[i]=(i*7919+17)%32771;
  auto text=print_lines(data);
  if(parse(text)!=finger(data))return 2;
  MEASURE
}
'''

def programs():
    nex, cpp = [], []
    for name, repeats, expr, reference in CASES:
        nex.append(f'''i = 0;
  sum = 0;
  start = t::monotonic();
  while i < {repeats} {{
    sum = sum + {expr};
    i = i + 1;
  }}
  let elapsed_{name} = unwrap(t::elapsed(start, t::monotonic()));
  print(sum);
  print(elapsed_{name});''')
        # Compiler barriers prevent the independent optimizer from hoisting a pure kernel
        # out of the measurement loop. No machine instructions are emitted by the barrier.
        cpp.append(f'''{{
    I total=0;
    auto start=Clock::now();
    for(I i=0;i<{repeats};++i){{
      asm volatile("" ::: "memory");
      total+={reference};
    }}
    auto stop=Clock::now();
    std::cout<<total<<'\\n'<<std::chrono::duration_cast<std::chrono::nanoseconds>(stop-start).count()<<'\\n';
  }}''')
    return NEX.replace('MEASURE','\n  '.join(nex)), CPP.replace('MEASURE','\n  '.join(cpp))

def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nex',type=Path,required=True)
    parser.add_argument('--cxx',help='defaults to the compiler reported by nex doctor')
    parser.add_argument('--sysroot',type=Path)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--trials',type=int,default=15)
    parser.add_argument('--work',type=Path)
    parser.add_argument('--extend',type=Path,help='retain all pairs from a previous report on the same binaries')
    args=parser.parse_args()
    if args.extend and (not args.work or args.output.resolve()==args.extend.resolve()):
        parser.error('--extend requires the original --work directory and a distinct --output')
    if args.trials<3:parser.error('need at least three samples')
    if args.work:
        args.work.mkdir(parents=True,exist_ok=True)
        root=args.work.resolve()
    else:
        temp=tempfile.TemporaryDirectory(prefix='nex-bench27-')
        root=Path(temp.name).resolve()
    nex=args.nex.resolve()
    opt='2' if os.name=='nt' else '3'
    env=dict(os.environ)
    env.pop('NEX_NATIVE_OPT',None)
    if opt=='3':env['NEX_NATIVE_OPT']=opt
    nx,cpp=programs()
    if args.extend:
        for file,source in (('main.nex',nx),('main.cpp',cpp)):
            if (root/file).read_text(encoding='utf8')!=source:
                raise ValueError('generated benchmark sources have changed')
    else:
        (root/'main.nex').write_text(nx,encoding='utf-8')
        (root/'main.cpp').write_text(cpp,encoding='utf-8')
        (root/'nex.json').write_text(json.dumps(dict(schema='nex.project/1',entry='main.nex',language='0.30')))
    def run(*cmd):
        p=subprocess.run(cmd,cwd=root,env=env,stdout=subprocess.PIPE,timeout=600)
        if p.returncode:
            print(p.stdout[-1500:].decode(errors='replace'),file=sys.stderr)
            p.check_returncode()
        return p.stdout
    suffix='.exe' if os.name=='nt' else ''
    apps={'nex':root/('native'+suffix),'cpp':root/('baseline'+suffix)}
    flags=['-std=c++20','-O'+opt,'-ffp-contract=off','-fno-fast-math']
    if args.extend:
        report=json.loads(args.extend.read_text())
        if (report.get('schema')!='nex.sdk27-comparison/1' or report['nex_sha256']!=sha(nex)
                or report['binaries']!={lang:sha(path) for lang,path in apps.items()}
                or report['sources']!={'cpp':sha(root/'main.cpp'),'nex':sha(root/'main.nex')}
                or report['os']!=platform.system() or report['machine']!=platform.machine()):
            raise ValueError('benchmarks must have matching SDK, sources, executables and platform')
        report.setdefault('extensions',[]).append(dict(previous_pairs=len(report['pairs']),
                                                       previous_sha256=sha(args.extend),warmups=2))
    else:
        if not args.cxx:
            doctor=json.loads(run(nex,'doctor','--json'))
            args.cxx=doctor['native_compiler']
            if doctor.get('native_sysroot') and not args.sysroot:
                args.sysroot=Path(doctor['native_sysroot'])
        if args.sysroot:flags.append('--sysroot='+args.sysroot.resolve().as_posix())
        if os.name=='nt':flags.extend(['--target=x86_64-w64-windows-gnu','-static'])
        compiler=run(args.cxx,'--version').decode().splitlines()[0]
        run(args.cxx,*flags,'main.cpp','-o',apps['cpp'])
        receipt=json.loads(run(nex,'build','main.nex','--profile','release','-o',apps['nex'],'--json'))
        if sha(apps['nex'])!=receipt['binary_sha256']:raise ValueError('wrong executable')
        report=dict(schema='nex.sdk27-comparison/1',os=platform.system(),machine=platform.machine(),
                    compiler=compiler,flags=flags,nex_sha256=sha(nex),nex_opt=opt,build_key=receipt['build_key'],
                    binaries={name:sha(p) for name,p in apps.items()},
                    sources={'cpp':sha(root/'main.cpp'),'nex':sha(root/'main.nex')},
                    results={},pairs=[],warmups=2)
    rng=random.Random(270+len(report['pairs']))
    expected={key:value['checksum'] for key,value in report['results'].items()}
    for trial in range(args.trials+2):
        row={}
        for language in rng.sample(list(apps),2):
            values=list(map(int,run(apps[language]).splitlines()))
            if len(values)!=2*len(CASES):raise ValueError('unexpected output')
            row[language]={}
            for i,(key,*_) in enumerate(CASES):
                checksum,elapsed=values[2*i:2*i+2]
                if elapsed<=0 or expected.setdefault(key,checksum)!=checksum:
                    raise ValueError(f'{key} {language}: {checksum} versus {expected[key]}, time {elapsed}')
                row[language][key]=elapsed
        if trial>=2:report['pairs'].append(row)
    for key,repeats,*_ in CASES:
        ratios=[p['nex'][key]/p['cpp'][key] for p in report['pairs']]
        samples=sorted(statistics.median(rng.choices(ratios,k=len(ratios))) for _ in range(4000))
        r=dict(repeats=repeats,checksum=expected[key],ratio=statistics.median(ratios),
               ci95=[samples[99],samples[3899]],ns_per_call={
                lang:statistics.median(p[lang][key] for p in report['pairs'])/repeats for lang in apps})
        r['within_5pct']=r['ratio']<=1.05
        r['confirmed']=r['ci95'][1]<=1.05
        report['results'][key]=r
        print(key,round(r['ratio'],4),[round(x,3) for x in r['ci95']],flush=True)
    args.output.write_text(json.dumps(report,indent=2)+'\n')
if __name__=='__main__':main()
