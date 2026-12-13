"""Paired NEX and C++20 measurements. Validate checksums on every process run."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import tempfile

NUMERIC = """module scalar;
import "std/time.nex" as t;

fn floating(n:i64) -> f32 {
  var x:f32 = 0.375;
  var i = 0;
  while i<n {
    x = x * 0.99999952 + 0.000001;
    i = i + 1;
  }
  return x;
}
fn integers(n:i64) -> i32 {
  var x:i32=1;
  var i=0;
  while i<n {
    x=x+719;
    if x>=100003 {x=x-100003;}
    i=i+1;
  }
  return x;
}
fn octets(n:i64) -> u8 {
  var x:u8=3;
  var i=0;
  while i<n {
    x=x+7;
    if x>=241 {x=x-241;}
    i=i+1;
  }
  return x;
}
fn sum(v:Array<i32,4096>, n:i64)->i32 {
  var x:i32=0;
  var i=0;
  while i<n {
    var j=0;
    while j<4096 {
      x=x+v[j];
      j=j+1;
    }
    i=i+1;
  }
  return x;
}
fn main()->unit !{io} {
  let data:Array<i32,4096> = list(4096,fn(i:i64)->i32{return i32(i%97);});
  let start=t::monotonic();
  let f=floating(1000000);
  let a=t::monotonic();
  let k=integers(1000000);
  let b=t::monotonic();
  let u=octets(1000000);
  let c=t::monotonic();
  let s=sum(data,256);
  let end=t::monotonic();
  print(unwrap(as_i64(f64(f)*16777216.0)));print(unwrap(t::elapsed(start,a)));
  print(i64(k));print(unwrap(t::elapsed(a,b)));
  print(i64(u));print(unwrap(t::elapsed(b,c)));
  print(i64(s));print(unwrap(t::elapsed(c,end)));
}
"""

COMMON = r"""#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <unordered_map>
#include <deque>
using Clock=std::chrono::steady_clock;
using Tick=Clock::time_point;
void report(long long answer,Tick a,Tick b){
  std::printf("%lld\n%lld\n",answer,(long long)std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count());
}
template<class T> T add(T a,T b) {
#ifdef NEX_BENCH_PLAIN
  return a+b;
#else
  T out;if(__builtin_add_overflow(a,b,&out))std::abort();return out;
#endif
}
template<class T> T sub(T a,T b) {
#ifdef NEX_BENCH_PLAIN
  return a-b;
#else
  T out;if(__builtin_sub_overflow(a,b,&out))std::abort();return out;
#endif
}
"""
CPP_NUM = COMMON + r"""
volatile int64_t iterations=1000000;
volatile int64_t passes=256;
__attribute__((noinline)) float floating(int64_t n){
  float x=0.375f;
  for(int64_t i=0;i<n;++i){
    float p=x*0.99999952f;
#ifdef NEX_BENCH_PLAIN
    x=p+0.000001f;
#else
    if(!std::isfinite(p))std::abort();
    // Canonicalize -0 after the multiply, as in the NEX release loop.
    x=(p+0.0f)+0.000001f;
    if(!std::isfinite(x))std::abort();
#endif
  }
  return x;
}
template<class T,T seed,T step,T limit> __attribute__((noinline)) T integers(int64_t n){
  T x=seed;
  for(int64_t i=0;i<n;++i){
    x=add(x,step);
    if(x>=limit)x=sub(x,limit);
  }
  return x;
}
__attribute__((noinline)) int32_t sum(const std::array<int32_t,4096>& v,int64_t n){
  int32_t x=0;
  for(int64_t i=0;i<n;++i)for(auto item:v)x=add(x,item);
  return x;
}
int main(){
  std::array<int32_t,4096> data;
  for(int i=0;i<4096;++i)data[i]=i%97;
  auto start=Clock::now();auto f=floating(iterations);
  auto a=Clock::now();auto k=integers<int32_t,1,719,100003>(iterations);
  auto b=Clock::now();auto u=integers<uint8_t,3,7,241>(iterations);
  auto c=Clock::now();auto s=sum(data,passes);
  auto end=Clock::now();
  report((long long)(double(f)*16777216.0),start,a);
  report(k,a,b);report(u,b,c);report(s,c,end);
}
"""

OWNED = """module collections;
import "std/mutable.nex" as m;
import "std/time.nex" as t;
struct Key { id: i64; }
struct Row { id: i64; value: i64; }
fn hash(key: Key)->i64 {return key.id;}
fn equal(a:Key,b:Key)->bool {return a.id==b.id;}
fn main()->unit !{state,io} {
  let start=t::monotonic();
  let v=m::vector<Row>();
  var i=0;
  while i<256 {
    m::push_back(v, Row(i, i*3));
    i=i+1;
  }
  var s=0;
  while i>0 {
    let r=unwrap(m::pop_front(v));
    s=s+r.value*i;
    i=i-1;
  }
  let mid=t::monotonic();
  let table=m::table<Key,Row>(hash,equal);
  while i<256 {
    m::map_put(table, Key(i), Row(i, i*3));
    i=i+1;
  }
  var total=0;
  while i>0 {
    i=i-1;
    let key=Key(i);
    total=total+unwrap(m::map_get(table,key)).value;
    m::map_remove(table,key);
  }
  let end=t::monotonic();
  print(s);print(unwrap(t::elapsed(start,mid)));
  print(total);print(unwrap(t::elapsed(mid,end)));
}
"""
CPP_OWNED=COMMON+r"""
struct Key { int64_t id; bool operator==(const Key&)const=default; };
struct Hash {size_t operator()(const Key& k)const{return k.id;}};
struct Row {int64_t id,value;};
int main(){
  const auto start=Clock::now();
  std::deque<Row> v;
  for(int64_t i=0;i<256;++i)v.push_back({i,i*3});
  int64_t s=0;
  for(int64_t i=256;i>0;--i){
    if(v.empty())std::abort();
    s=add(s,v.front().value*i);v.pop_front();
  }
  const auto mid=Clock::now();
  std::unordered_map<Key,Row,Hash> table;
  for(int64_t i=0;i<256;++i)table[Key{i}]={i,i*3};
  int64_t total=0;
  for(int64_t i=255;i>=0;--i){
    total=add(total,table.at(Key{i}).value);table.erase(Key{i});
  }
  const auto end=Clock::now();
  report(s,start,mid);report(total,mid,end);
}
"""

MAPPING="""module mapping;
import "std/mapped.nex" as mapped;
import "std/time.nex" as t;
server fn main()->unit !{io,fs}{
  var i=0;
  var total=0;
  let start=t::monotonic();
  while i<128 {
    let b=unwrap(mapped::region("true",29,65537));
    total=total+b[0]+b[16384]+b[65536];
    i=i+1;
  }
  let end=t::monotonic();
  print(total);print(unwrap(t::elapsed(start,end)));
}
"""
CPP_MAPPING=COMMON+r"""
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <unistd.h>
int main(){
  int root=open("/usr/bin",O_RDONLY|O_DIRECTORY);
  if(root<0)return 2;
  const auto start=Clock::now();
  int64_t total=0;
  for(int i=0;i<128;++i){
    const int fd=openat(root,"true",O_RDONLY|O_NOFOLLOW);
    struct stat st{};struct statfs fs{};
    if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<65566||fstatfs(fd,&fs)||!(fs.f_flags&MNT_RDONLY))return 3;
    auto view=mmap(nullptr,65566,PROT_READ,MAP_PRIVATE,fd,0);
    close(fd);
    if(view==MAP_FAILED)return 4;
    const auto *p=static_cast<const unsigned char*>(view)+29;
    total+=p[0]+p[16384]+p[65536];
    if(munmap(view,65566)!=0)return 5;
  }
  const auto end=Clock::now();
  close(root);report(total,start,end);
}
""".replace('#include <sys/mount.h>','#include <sys/mount.h>\n#include <sys/stat.h>')


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def measure(args, path, name, nex, cpp, rows):
    directory = path / name
    directory.mkdir()
    for filename, content in [('main.nex', nex), ('main.cpp', cpp)]:
        (directory/filename).write_text(content,encoding='utf-8')
    (directory/'nex.json').write_text(json.dumps(
        {'schema':'nex.project/1','language':'0.30','entry':'main.nex'}))
    env=dict(os.environ,NEX_RESOURCE_DIR=str(args.sdk/'share/nex'))
    if name=='file':
        env['NEX_FILES_ROOT']='/usr/bin'
        env.pop('NEX_FILES_WRITE',None)
    def run(command):
        return subprocess.check_output(command,cwd=directory,env=env,timeout=420,text=True)
    ext='.exe' if os.name=='nt' else ''
    apps={key:directory/(key+'-app'+ext) for key in ('nex','cpp')}
    compiler=args.sdk/'bin'/('nex'+ext)
    built=json.loads(run([compiler,'build','--profile','release','-o',apps['nex'],'--json']))
    if sha(apps['nex'])!=built['binary_sha256']:
        raise RuntimeError('NEX binary differs from build receipt')
    flags=['-std=c++20','-O2','-ffp-contract=off','-fno-fast-math']
    if args.plain_cpp:
        flags.append('-DNEX_BENCH_PLAIN')
    run([args.cxx,*flags,'main.cpp','-o',apps['cpp']])
    stats={row:{'samples_ns':[]} for row in rows}
    rng=random.Random(2081)
    for iteration in range(args.trials+1):
        data={key:list(map(int,run([apps[key]]).splitlines())) for key in rng.sample(list(apps),2)}
        if any(len(values)!=len(rows)*2 for values in data.values()) or data['cpp'][::2]!=data['nex'][::2]:
            raise ValueError((name,iteration,data))
        for i,row in enumerate(rows):
            result=stats[row]
            if result.setdefault('checksum',data['nex'][2*i])!=data['nex'][2*i]:
                raise ValueError('non-repeatable computation')
            pair=[data['nex'][2*i+1],data['cpp'][2*i+1]]
            if min(pair)<=0:raise ValueError('insufficient clock resolution')
            if iteration:result['samples_ns'].append(pair)
    for row,result in stats.items():
        ratios=[n/c for n,c in result['samples_ns']]
        boot=sorted(statistics.median(rng.choices(ratios,k=args.trials)) for _ in range(10000))
        result.update(median_ns=dict(zip(('nex','cpp'),map(statistics.median,zip(*result['samples_ns'])))),
                      paired_ratio=statistics.median(ratios),ci95=[boot[249],boot[9749]])
        print(row,result['median_ns'],result['paired_ratio'],result['ci95'],flush=True)
    return {'nex_build_key':built['build_key'],'flags':flags,'rows':stats,
            'compiler_sha256':sha(compiler),'cxx':run([args.cxx,'--version']).splitlines()[0],
            'sha256':{f.name:sha(f) for f in [*apps.values(),directory/'main.nex',directory/'main.cpp']}}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--cxx',default='clang++')
    parser.add_argument('--trials',type=int,default=30)
    parser.add_argument('--only',choices=('numbers','collections','file'))
    parser.add_argument('--plain-cpp',action='store_true',
                        help='Also allow ordinary unchecked C++ arithmetic on the bounded numeric fixtures')
    args=parser.parse_args()
    if args.trials<3:parser.error('at least three pairs required')
    if args.plain_cpp and args.only!='numbers':
        parser.error('--plain-cpp requires --only numbers')
    if any(os.getenv('NEX_NATIVE_'+key) for key in ['LTO','OPT','PGO','CPU']):
        parser.error('clear NEX_NATIVE_* overrides for the default release comparison')
    args.sdk=args.sdk.resolve()
    cases={'numbers':(NUMERIC,CPP_NUM,['f32','i32','u8','fixed_i32']),
           'collections':(OWNED,CPP_OWNED,['deque','map'])}
    if platform.system()=='Darwin':
        cases['file']=(MAPPING,CPP_MAPPING,['map_readonly'])
    if args.only and args.only not in cases:parser.error('file fixture requires macOS')
    results={'schema':'nex.fixed-vs-cpp/1','host':platform.platform(),'trials':args.trials,
             'cpp_arithmetic':'plain' if args.plain_cpp else 'checked','cases':{}}
    with tempfile.TemporaryDirectory(prefix='fixed-vs-cpp-') as temp:
        for name,(nex,cpp,rows) in cases.items():
            if args.only and args.only!=name:continue
            results['cases'][name]=measure(args,Path(temp),name,nex,cpp,rows)
            args.output.write_text(json.dumps(results,indent=2)+'\n',encoding='utf-8')


if __name__=='__main__':
    main()
