"""Paired, checksum-verified SDK / C++ timings for stateful and mixed binaries."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, contextmanager
import hashlib
import http.client
import json
import os
from pathlib import Path
import platform
import queue
import random
import re
import statistics
import subprocess
import tempfile
import threading

from bench_fixed_cpp import (NUMERIC, CPP_NUM, OWNED, CPP_OWNED, MAPPING, CPP_MAPPING,
                             COMMON, sha)

NUMBERS = ('f32', 'i32', 'u8', 'fixed_i32')
FLAGS = ['-std=c++20', '-O2', '-ffp-contract=off', '-fno-fast-math']
MANIFEST = {'schema': 'nex.project/1', 'language': '0.30', 'entry': 'main.nex'}
# Combine queue, hash map, fixed arrays and mutable state inside the timed
# region. Input creation and its initial packing precede the first timer.
STREAM = """module batches;
import "std/time.nex" as t;
import "std/mutable.nex" as m;
struct Reading {id: i64; value: i64;}
fn hash(k:i64)->i64 {return k;}
fn equal(a:i64,b:i64)->bool {return a==b;}
fn main()->unit !{io,state} {
  let data:Array<i32,4096> = list(4096,fn(i:i64)->i32{return i32(i%97);});
  let start=t::monotonic();
  let pending=m::vector<Reading>();
  let grouped=m::table<i64,i64>(hash,equal);
  let count=cell_new(0);
  var i=0;
  while i<64 {m::map_put(grouped,i,0);i=i+1;}
  var batch=0;
  while batch<64 {
    var j=0;
    while j<4096 {
      m::push_back(pending,Reading((j+batch)%64,i64(data[j])));
      j=j+1;
    }
    while m::length(pending)>0 {
      let row=unwrap(m::pop_front(pending));
      let before=unwrap(m::map_get(grouped,row.id));
      m::map_put(grouped,row.id,before+row.value);
    }
    cell_write(count,cell_read(count)+j);
    batch=batch+1;
  }
  var digest=cell_read(count);
  while i>0 {
    i=i-1;
    digest=digest+unwrap(m::map_get(grouped,i))*(i+1);
  }
  let finish=t::monotonic();
  print(digest);print(unwrap(t::elapsed(start,finish)));
}
"""

CPP_STREAM = COMMON + r"""
struct Reading {int64_t id,value;};
int main(){
  std::array<int32_t,4096> data;
  for(int i=0;i<4096;++i)data[i]=i%97;
  auto start=Clock::now();
  std::deque<Reading> pending;
  std::unordered_map<int64_t,int64_t> grouped;
  int64_t count=0;
  for(int64_t i=0;i<64;++i)grouped[i]=0;
  for(int64_t batch=0;batch<64;++batch){
    int64_t j=0;
    for(;j<4096;++j)pending.push_back({(j+batch)%64,data[j]});
    while(!pending.empty()){
      const auto row=pending.front();pending.pop_front();
      auto before=grouped.at(row.id);
      grouped[row.id]=add(before,row.value);
    }
    count=add(count,j);
  }
  auto digest=count;
  for(int64_t i=63;i>=0;--i)digest=add(digest,grouped.at(i)*(i+1));
  auto finish=Clock::now();
  report(digest,start,finish);
}
"""

# Scalar SDK storage uses a separate quota and may start with an arbitrary
# capacity. Measure the public operations, including construction and growth.
PACKED = """module packed;
import "std/storage.nex" as s;
import "std/time.nex" as t;
fn main()->unit !{io,state}{
  let start=t::monotonic();
  let q=unwrap(s::deque(0));
  var i=0;
  while i<4096 {assert(unwrap(s::push_back(q,i*3)));i=i+1;}
  var total=0;
  while i>0 {total=total+unwrap(s::pop_front(q))*i;i=i-1;}
  let mid=t::monotonic();
  let table=unwrap(s::int_map(0));
  while i<4096 {assert(unwrap(s::map_set(table,i,i*3)));i=i+1;}
  var checksum=0;
  while i>0 {i=i-1;checksum=checksum+unwrap(s::map_get(table,i));}
  i=4096;
  while i>0 {i=i-1;assert(unwrap(s::map_erase(table,i)));}
  let finish=t::monotonic();
  assert(unwrap(s::map_length(table))==0);
  print(total);print(unwrap(t::elapsed(start,mid)));
  print(checksum);print(unwrap(t::elapsed(mid,finish)));
}
"""

CPP_PACKED = COMMON + r"""
int main(){
  auto start=Clock::now();
  std::deque<int64_t> q;
  for(int64_t i=0;i<4096;++i)q.push_back(i*3);
  int64_t total=0;
  for(int64_t i=4096;i>0;--i){
    if(q.empty())std::abort();
    total=add(total,q.front()*i);
    q.pop_front();
  }
  auto mid=Clock::now();
  std::unordered_map<int64_t,int64_t> table;
  for(int64_t i=0;i<4096;++i)if(!table.emplace(i,i*3).second)std::abort();
  int64_t checksum=0;
  for(int64_t i=4096;i>0;--i)checksum=add(checksum,table.at(i-1));
  for(int64_t i=4096;i>0;--i)if(!table.erase(i-1))std::abort();
  auto finish=Clock::now();
  if(!table.empty())std::abort();
  report(total,start,mid);
  report(checksum,mid,finish);
}
"""

# Keep the original file test intact. Advance through three distinct byte
# ranges so a cached constant, or an all-zero file header, cannot pass.
WINDOW = """module windows;
import "std/mapped.nex" as mapped;
import "std/time.nex" as t;

server fn reopen()->i64 !{fs}{
  var i=0;
  var total=0;
  while i<128 {
    let data=unwrap(mapped::region("true",0,65566));
    total=total+data[i]+data[16384+i]+data[65438+i];
    i=i+1;
  }
  return total;
}
server fn reuse()->i64 !{fs}{
  var i=0;
  var total=0;
  let data=unwrap(mapped::region("true",0,65566));
  while i<128 {
    total=total+data[i]+data[16384+i]+data[65438+i];
    i=i+1;
  }
  return total;
}
server fn main()->unit !{io,fs}{
  let start=t::monotonic();
  let a=reopen();
  let mid=t::monotonic();
  let b=reuse();
  let end=t::monotonic();
  assert(a==b && b>0);
  print(a);print(unwrap(t::elapsed(start,mid)));
  print(b);print(unwrap(t::elapsed(mid,end)));
}
"""

CPP_WINDOW = COMMON + r"""
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
void *acquire(int root) {
  int fd=openat(root,"true",O_RDONLY|O_NOFOLLOW);
  struct stat st{};struct statfs fs{};
  if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<65566||
     fstatfs(fd,&fs)||!(fs.f_flags&MNT_RDONLY))std::abort();
  auto view=mmap(nullptr,65566,PROT_READ,MAP_PRIVATE,fd,0);
  close(fd);
  if(view==MAP_FAILED)std::abort();
  return view;
}
int64_t scan(int root,bool reuse){
  int64_t total=0;
  auto view=reuse?acquire(root):nullptr;
  for(int i=0;i<128;++i){
    if(!reuse)view=acquire(root);
    const auto *data=static_cast<const unsigned char*>(view);
    total+=data[i]+data[16384+i]+data[65438+i];
    if(!reuse && munmap(view,65566))std::abort();
  }
  if(reuse && munmap(view,65566))std::abort();
  return total;
}
int main(){
  int root=open("/usr/bin",O_RDONLY|O_DIRECTORY);
  if(root<0)return 2;
  auto start=Clock::now();
  auto a=scan(root,false);
  auto mid=Clock::now();
  auto b=scan(root,true);
  auto end=Clock::now();
  close(root);
  if(a!=b || b==0)return 3;
  report(a,start,mid);report(b,mid,end);
}
"""

# Keep the NEX sources, offsets, scan order and clock boundaries unchanged.
# The caller supplies the same immutable input to both implementations.
PORTABLE_FILE = COMMON + r"""
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <string>
struct Root {
  std::wstring path;
  Root(){
    const wchar_t *base=_wgetenv(L"NEX_FILES_ROOT");
    if(!base)std::abort();
    path=std::wstring(base)+L"\\true";
  }
};
struct View {
  const unsigned char *p;
  HANDLE file;
  explicit View(const Root &root){
    file=CreateFileW(root.path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                     FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    FILE_ATTRIBUTE_TAG_INFO tag{};
    LARGE_INTEGER size{};
    if(file==INVALID_HANDLE_VALUE||!GetFileInformationByHandleEx(file,FileAttributeTagInfo,&tag,sizeof(tag))||
       (tag.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
       !GetFileSizeEx(file,&size)||size.QuadPart<65566)std::abort();
    auto section=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
    if(!section)std::abort();
    p=static_cast<const unsigned char*>(MapViewOfFile(section,FILE_MAP_READ,0,0,65566));
    CloseHandle(section);
    if(!p)std::abort();
  }
  ~View(){if(!UnmapViewOfFile(p)||!CloseHandle(file))std::abort();}
};
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <linux/fs.h>
#else
#include <sys/mount.h>
#endif
struct Root {
  int fd;
  Root(){
    const char *base=std::getenv("NEX_FILES_ROOT");
    if(!base||(fd=open(base,O_RDONLY|O_DIRECTORY|O_CLOEXEC))<0)std::abort();
  }
  ~Root(){close(fd);}
};
struct View {
  const unsigned char *p;
  explicit View(const Root &root){
    int fd=openat(root.fd,"true",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    struct stat st{};
    if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<65566)std::abort();
#ifdef __linux__
    struct statvfs fs{};
    bool stable=fstatvfs(fd,&fs)==0&&(fs.f_flag&ST_RDONLY);
    int flags=0;
    if(!stable && ioctl(fd,FS_IOC_GETFLAGS,&flags)==0){
      stable|=(flags&FS_IMMUTABLE_FL)!=0;
#ifdef FS_VERITY_FL
      stable|=(flags&FS_VERITY_FL)!=0;
#endif
    }
#ifdef F_GET_SEALS
    auto seals=stable ? -1 : fcntl(fd,F_GET_SEALS);
    constexpr int mask=F_SEAL_WRITE|F_SEAL_SHRINK|F_SEAL_GROW;
    stable|=seals>=0&&(seals&mask)==mask;
#endif
#else
    struct statfs fs{};
    bool stable=(fstatfs(fd,&fs)==0&&(fs.f_flags&MNT_RDONLY))||
                (st.st_flags&(UF_IMMUTABLE|SF_IMMUTABLE));
#endif
    if(!stable)std::abort();
    p=static_cast<const unsigned char*>(mmap(nullptr,65566,PROT_READ,MAP_PRIVATE,fd,0));
    close(fd);
    if(p==MAP_FAILED)std::abort();
  }
  ~View(){if(munmap(const_cast<unsigned char*>(p),65566))std::abort();}
};
#endif
"""
PORTABLE_MAPPING = PORTABLE_FILE + r"""
int main(){
  Root root;
  auto start=Clock::now();
  int64_t total=0;
  for(int i=0;i<128;++i){
    View view(root);
    auto p=view.p+29;
    total+=p[0]+p[16384]+p[65536];
  }
  auto end=Clock::now();
  report(total,start,end);
}
"""
PORTABLE_WINDOW = PORTABLE_FILE + r"""
int64_t scan(const Root &root,bool reuse){
  int64_t total=0;
  if(reuse){
    View v(root);
    for(int i=0;i<128;++i)total+=v.p[i]+v.p[16384+i]+v.p[65438+i];
  }else{
    for(int i=0;i<128;++i){
      View v(root);
      total+=v.p[i]+v.p[16384+i]+v.p[65438+i];
    }
  }
  return total;
}
int main(){
  Root root;
  auto start=Clock::now();
  auto a=scan(root,false);
  auto mid=Clock::now();
  auto b=scan(root,true);
  auto end=Clock::now();
  if(a!=b||b==0)return 3;
  report(a,start,mid);report(b,mid,end);
}
"""


def file_fixture(root):
    path = root / 'true'
    if path.is_symlink() or not path.is_file():
        raise ValueError('--file-root needs a regular file named true')
    with path.open('rb') as source:
        data = source.read(65566)
    if len(data) != 65566:
        raise ValueError('the file fixture needs at least 65566 bytes')
    total = sum(sum(data[start:start+128]) for start in (0, 16384, 65438))
    if not total:
        raise ValueError('the window fixture must have a nonzero checksum')
    return {'prefix_sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data),
            'map_readonly': 128 * sum(data[i] for i in (29, 16413, 65565)),
            'reopen': total, 'reuse': total}


# The actual module is loaded and exercised before entering the timed loops.
ECHO_C = r'''#include "nex_ffi_module.h"
static nex_ffi_status echo(const nex_ffi_api_v1 *api,nex_ffi_call call,
    const nex_ffi_ref *v,uint64_t n,nex_ffi_ref *out,void *p) {
  if(n!=1)return NEX_FFI_ARGUMENT;
  *out=v[0];
  return NEX_FFI_OK;
}
NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi,uint32_t size){
  static const nex_ffi_export_v1 item={sizeof(nex_ffi_export_v1),0,"echo","DIGEST",echo,0};
  static const nex_ffi_module_v1 m={1,sizeof(nex_ffi_module_v1),1,sizeof(nex_ffi_export_v1),&item};
  return abi==1 && size>=sizeof(nex_ffi_api_v1)?&m:0;
}
'''


def numeric(name):
    if name == 'nums':
        return NUMERIC
    prefix, body = NUMERIC.split('fn main()->unit !{io} {\n')
    entry = 'fn main()->unit !{io,state} {\n'
    cell = '  let marker = cell_new(0); assert(cell_read(marker) == 0);\n'
    if name == 'effect':
        return prefix + entry + body
    if name == 'cell':
        return prefix + entry + cell + body
    if name == 'deque':
        prefix = prefix.replace('module scalar;', 'module scalar;\nimport "std/mutable.nex" as m;')
        return prefix + entry + ('  let tasks = m::vector<i64>(); m::push_back(tasks,7); '
                                 'assert(unwrap(m::pop_front(tasks)) == 7);\n') + body
    if name == 'task':
        return prefix + """fn main()->unit !{io,state,task,throw} {
  let ready=with_tasks(1,fn(scope:task_scope)->i64 !{task}{return 7;});
  let marker=cell_new(ready);
  assert(cell_read(marker)==7);
""" + body
    if name == 'ffi':
        return prefix + """server extern fn echo(i:i64)->i64 !{ffi}=foreign("probe","echo","@PIN@");
server fn main()->unit !{io,state,ffi} {
  let marker=cell_new(echo(7));
  assert(cell_read(marker)==7);
""" + body
    if name == 'http':
        prefix = prefix.replace('module scalar;', 'module scalar;\nimport "std/http.nex" as http;')
        return (prefix + 'server fn handle(req:http::Request)->http::Response !{io,state} {\n' +
                cell + body.split('  print(')[0] + """  let numbers=[
    unwrap(as_i64(f64(f)*16777216.0)),unwrap(t::elapsed(start,a)),
    i64(k),unwrap(t::elapsed(a,b)),i64(u),unwrap(t::elapsed(b,c)),i64(s),unwrap(t::elapsed(c,end))];
  return http::json_response(200,encode_json(numbers));
}
""")
    raise ValueError(name)


def run(command, cwd, env):
    p = subprocess.run(command, cwd=cwd, env=env, capture_output=True, text=True, timeout=420)
    if p.returncode:
        raise RuntimeError(f'{command[0]} exit {p.returncode}: {p.stderr[:600]} {p.stdout[-600:]}')
    return p.stdout


def ffi_bundle(folder, cli, resources, env, source, cxx):
    (folder/'main.nex').write_text(source.replace('@PIN@', '0'*64))
    signature = json.loads(run([cli, 'ffi', '--symbol', 'echo', '--json'], folder, env))
    canonical = json.dumps(signature, sort_keys=True, separators=(',', ':'), ensure_ascii=False)
    digest = hashlib.sha256(canonical.encode()).hexdigest()
    bundle = folder/'module-files'
    bundle.mkdir()
    (folder/'echo.c').write_text(ECHO_C.replace('DIGEST', digest))
    entry = 'module.dll' if os.name == 'nt' else 'module'
    flags = ['-static'] if os.name == 'nt' else ['-fPIC', '-fvisibility=hidden']
    run([cxx, '-x', 'c', '-std=c11', '-shared', *flags,
         '-I'+str(resources/'runtime'), 'echo.c', '-o', bundle/entry], folder, env)
    (bundle/'NOTICE').write_text('NEX benchmark identity function\n')
    cpu = {'aarch64': 'arm64', 'amd64': 'x86_64'}.get(platform.machine().lower(),
                                                     platform.machine().lower())
    system = {'Darwin': 'macos', 'Linux': 'linux', 'Windows': 'windows'}[platform.system()]
    manifest = {'schema': 'nex.foreign-bundle/1', 'platform': f'{system}-{cpu}', 'entry': entry,
                'files': [{'path': f, 'sha256': sha(bundle/f)} for f in (entry, 'NOTICE')],
                'exports': {'echo': digest}, 'notices': ['NOTICE']}
    (bundle/'manifest.json').write_text(json.dumps(manifest))
    pin = sha(bundle/'manifest.json')
    (folder/'host.json').write_text(json.dumps({
        'schema': 'nex.foreign-host/1', 'module_limit': 1,
        'libraries': {'probe': {'directory': bundle.name, 'manifest_sha256': pin, 'exports': ['echo']}}}))
    return source.replace('@PIN@', pin)


def compile_nex(folder, sdk, name, source, cxx, compiler=None, file_root=None):
    folder.mkdir(parents=True)
    (folder/'nex.json').write_text(json.dumps(MANIFEST))
    resources = sdk/'share/nex' if (sdk/'share/nex/runtime').is_dir() else sdk
    exe = '.exe' if os.name == 'nt' else ''
    cli = compiler or (sdk/'bin' if resources != sdk else sdk/'build')/('nex'+exe)
    env = dict(os.environ, NEX_RESOURCE_DIR=str(resources))
    args, options = [], []
    if name == 'ffi':
        source = ffi_bundle(folder, cli, resources, env, source, cxx)
        args = ['--nex-foreign', folder/'host.json']
    if name == 'task':
        options += ['--task-steps', '80000000', '--task-timeout-ms', '60000']
    if name == 'http':
        options += ['--target', 'server']
    if name in ('file', 'window'):
        env['NEX_FILES_ROOT'] = str(file_root or '/usr/bin')
        env.pop('NEX_FILES_WRITE', None)
    (folder/'main.nex').write_text(source)
    app = folder/('nexapp'+exe)
    raw = run([cli, 'build', '--profile', 'release', '-o', app, *options, '--json'], folder, env)
    receipt = json.loads(raw)
    (folder/'build.json').write_text(raw)
    if sha(app) != receipt['binary_sha256']:
        raise ValueError('executable differs from its receipt')
    info = {'compiler_sha256': sha(cli), 'build_key': receipt['build_key'],
            'binary_sha256': receipt['binary_sha256'], 'source_sha256': sha(folder/'main.nex')}
    if name == 'task':
        limited = subprocess.run([app, '--nex-task-steps', '100000'], cwd=folder, env=env,
                                 capture_output=True, timeout=30)
        if not limited.returncode or b'E_LIMIT' not in limited.stderr:
            raise ValueError('task loop failed to enforce its step budget')
    if name == 'http':
        token = json.loads(run([cli, 'token', '--user', 'measure', '--auth', 'auth.json', '--json'],
                               folder, env))['token']
        return info, lambda stack: stack.enter_context(http_runner(folder, app, token, env))

    def execute():
        return list(map(int, run([app, *args], folder, env).splitlines()))
    return info, lambda stack: execute

@contextmanager
def http_runner(folder, app, token, env, auth='auth.json'):
    proc = subprocess.Popen([app, '--auth', auth, '--database', 'bench.sqlite',
                             '--port', '0', '--workers', '1', '--budget', '80000000',
                             '--timeout-ms', '60000'], env=env, cwd=folder,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        lines = queue.Queue()
        threading.Thread(target=lambda: lines.put(proc.stdout.readline()), daemon=True).start()
        match = re.match(r'NEX server http://127\.0\.0\.1:(\d+)', lines.get(timeout=15))
        if not match:
            raise RuntimeError(proc.stderr.read()[:500] if proc.poll() is not None else 'no HTTP port')

        def execute():
            client = http.client.HTTPConnection('127.0.0.1', int(match[1]), timeout=65)
            try:
                client.request('GET', '/api/bench', headers={'Authorization': 'Bearer '+token})
                response = client.getresponse()
                payload = response.read()
                if response.status != 200:
                    raise ValueError((response.status, payload[:200]))
                return list(map(int, json.loads(payload)))
            finally:
                client.close()

        yield execute
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        proc.stdout.close()
        proc.stderr.close()


def prepare(args, root, name, nex_source, cpp_source, rows):
    info, runners = {}, {}
    for key, sdk in [('nex', args.sdk), ('before', args.baseline)]:
        if sdk:
            info[key], runners[key] = compile_nex(root/key/name, sdk, name, nex_source, args.cxx,
                                                  args.nex if key == 'nex' else None, args.file_root)
    cpp_dir = root/'cpp'/name
    cpp_dir.mkdir(parents=True)
    (cpp_dir/'main.cpp').write_text(cpp_source)
    cpp_env = dict(os.environ)
    if name in ('file', 'window') and args.file_root:
        cpp_env['NEX_FILES_ROOT'] = str(args.file_root)
    for label in (('cpp', 'plain') if rows == NUMBERS else ('cpp',)):
        binary = cpp_dir/(label+('.exe' if os.name == 'nt' else ''))
        flags = FLAGS + (['-DNEX_BENCH_PLAIN'] if label == 'plain' else [])
        if os.name == 'nt':
            flags.append('-static')
        run([args.cxx, *flags, 'main.cpp', '-o', binary], cpp_dir, os.environ)
        info[label] = {'source_sha256': sha(cpp_dir/'main.cpp'), 'binary_sha256': sha(binary),
                       'flags': flags}
        runners[label] = lambda stack, binary=binary: lambda: list(map(
            int, run([binary], cpp_dir, cpp_env).splitlines()))
    return info, runners, rows


def measure_suite(args, fixtures):
    # Each case keeps its original implementation order, independent of the
    # case shuffle. Alternating cases spreads expensive process/module starts
    # across the run. There is never more than one timed program executing.
    order = random.Random(3119)
    seeds = {name: random.Random(2081) for name in fixtures}
    samples = {name: {row: [] for row in rows} for name, (_, _, rows) in fixtures.items()}
    checksums = {}
    with ExitStack() as stack:
        jobs = {name: {k: start(stack) for k, start in runners.items()}
                for name, (_, runners, _) in fixtures.items()}
        for trial in range(-2, args.trials):
            for name in order.sample(list(jobs), len(jobs)):
                runs = jobs[name]
                rows = fixtures[name][2]
                results = {k: runs[k]() for k in seeds[name].sample(list(runs), len(runs))}
                expected = checksums.setdefault(name, results['cpp'][::2])
                for key, values in results.items():
                    # Closed-form counters may finish within one timer tick.
                    # Keep raw zeroes, but never divide by them or accept
                    # zeroes for a workload with unbounded measured work.
                    def valid(row, ns):
                        return ns > 0 or (ns == 0 and key == 'nex' and
                                          rows == NUMBERS and row in ('i32', 'u8'))
                    if (len(values) != 2*len(rows) or values[::2] != expected or
                            not all(valid(r, ns) for r, ns in zip(rows, values[1::2]))):
                        raise ValueError(f'{name}/{key} trial {trial}: {values}, expected {expected}')
                if trial >= 0:
                    for j, row in enumerate(rows):
                        samples[name][row].append({k: values[j*2+1] for k, values in results.items()})
    return {name: summarize(name, info, rows, jobs[name], samples[name], checksums[name], seeds[name])
            for name, (info, _, rows) in fixtures.items()}


def measure(args, name, info, runners, rows):
    return measure_suite(args, {name: (info, runners, rows)})[name]


def summarize(name, info, rows, jobs, samples, checksums, rng):
    stats = {}
    for i, row in enumerate(rows):
        data = samples[row]
        medians = {k: statistics.median(s[k] for s in data) for k in jobs}
        ratios = {}
        for ref in jobs:
            if ref == 'nex':
                continue
            # A full microsecond for a sub-tick event is conservative on
            # our hosts (monotonic clock resolution at most 100 ns).
            pairs = [(s['nex'] or 1000)/s[ref] for s in data]
            boot = sorted(statistics.median(rng.choices(pairs, k=len(pairs))) for _ in range(10000))
            ratios[ref] = {'median': statistics.median(pairs), 'ci95': [boot[249], boot[9749]]}
        stats[row] = {'checksum': checksums[i], 'median_ns': medians, 'nex_over': ratios,
                      'samples_ns': data}
        if any(s['nex'] == 0 for s in data):
            stats[row]['below_resolution'] = sum(s['nex'] == 0 for s in data)
            stats[row]['sub_tick_charge_ns'] = 1000
        print(name, row, medians, flush=True)
    return {'builds': info, 'rows': stats}


def pool_series(series):
    """Keep every pair, including slow rounds. Bootstrap the pooled ratios."""
    rng = random.Random(2804)
    pooled = {}
    for name, first in series[0].items():
        cases = [run[name] for run in series]
        if any(case['builds'] != first['builds'] or case['rows'].keys() != first['rows'].keys()
               for case in cases):
            raise ValueError(f'{name}: build or measurements changed between series')
        checksums, samples = [], {}
        for key, row in first['rows'].items():
            entries = [case['rows'][key] for case in cases]
            if any(entry['checksum'] != row['checksum'] for entry in entries):
                raise ValueError(f'{name}/{key}: result changed between series')
            checksums.append(row['checksum'])
            samples[key] = [pair for entry in entries for pair in entry['samples_ns']]
        builds = first['builds']
        pooled[name] = summarize(name, builds, first['rows'], builds, samples, checksums, rng)
        for key, row in pooled[name]['rows'].items():
            row['series_medians_ns'] = [case['rows'][key]['median_ns'] for case in cases]
    return pooled


def measure_series(args, fixtures):
    def one_series():
        if args.interleave:
            return measure_suite(args, fixtures)
        return {name: measure(args, name, *fixture) for name, fixture in fixtures.items()}

    return pool_series([one_series() for _ in range(args.series)])


def main():
    cases = ['nums', 'effect', 'cell', 'deque', 'both', 'stream', 'task', 'ffi', 'http', 'file', 'large', 'window',
             'storage', 'affine-f32']
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True, help='SDK prefix or built source checkout')
    parser.add_argument('--nex', type=Path, help='Override compiler path for an out-of-tree build')
    parser.add_argument('--baseline', type=Path, help='Optional earlier SDK prefix')
    parser.add_argument('--cxx', default='clang++')
    parser.add_argument('--trials', type=int, default=30)
    parser.add_argument('--series', type=int, default=1,
                        help='Reuse the same binaries for multiple series, with two warmups per series.')
    parser.add_argument('--jobs', type=int, default=1, help='Parallel case builds only. Timings stay serial.')
    parser.add_argument('--interleave', action='store_true',
                        help='Shuffle the case order each round, retaining the same paired inputs.')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--file-root', type=Path,
                        help='Directory containing a stable true file for both mapping benchmarks.')
    parser.add_argument('--artifacts', type=Path, help='Retain sources, binaries and receipts in a new directory')
    parser.add_argument('--cases', choices=cases, nargs='+',
                        help='HTTP explicitly opts into one local loopback server per SDK')
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    if args.series < 1:
        parser.error('--series must be positive')
    if args.trials < 3:
        parser.error('at least three pairs per case are required')
    if any(os.getenv('NEX_NATIVE_'+key) for key in ('LTO', 'OPT', 'PGO', 'CPU')):
        parser.error('clear NEX_NATIVE_* overrides for the default release comparison')
    args.sdk = args.sdk.resolve()
    if args.nex:
        args.nex = args.nex.resolve()
    if args.baseline:
        args.baseline = args.baseline.resolve()
    selected = args.cases or cases[:7]
    files = {'file', 'window'}.intersection(selected)
    if files and not args.file_root and platform.system() != 'Darwin':
        parser.error('file and window require --file-root outside macOS')
    if args.file_root:
        args.file_root = args.file_root.resolve()
    if len(set(selected)) != len(selected):
        parser.error('duplicate case')
    report = {'schema': 'nex.mixed-vs-cpp/1', 'host': platform.platform(), 'trials': args.trials,
              'warmups': 2, 'compiler': subprocess.check_output([args.cxx, '--version'],
                                                                  text=True).splitlines()[0],
              'cases': {}}
    if files:
        report['file_fixture'] = file_fixture(args.file_root or Path('/usr/bin'))
    with ExitStack() as stack:
        if args.artifacts:
            root = args.artifacts.resolve()
            root.mkdir(parents=True)
        else:
            root = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix='nex-mixed-')))
        # Finish all compilation before timing any process.
        def build_case(name):
            if name == 'both':
                params = OWNED, CPP_OWNED, ('queue', 'map')
            elif name == 'storage':
                params = PACKED, CPP_PACKED, ('queue', 'map')
            elif name == 'affine-f32':
                from bench_native_numeric import affine_f32_case
                (nex, cpp, _), _, _ = affine_f32_case()
                params = nex, cpp, ('affine_f32',)
            elif name == 'large':
                params = (OWNED.replace('256', '4096'),
                          CPP_OWNED.replace('256', '4096').replace('255', '4095'), ('queue', 'map'))
            elif name == 'stream':
                params = STREAM, CPP_STREAM, ('batches',)
            elif name == 'window':
                params = WINDOW, PORTABLE_WINDOW if args.file_root else CPP_WINDOW, ('reopen', 'reuse')
            elif name == 'file':
                params = MAPPING, PORTABLE_MAPPING if args.file_root else CPP_MAPPING, ('map_readonly',)
            else:
                params = numeric(name), CPP_NUM, NUMBERS
            print('Building', name, flush=True)
            return prepare(args, root, name, *params)

        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            fixtures = dict(zip(selected, pool.map(build_case, selected)))
        # Compare both programs to a direct byte-level oracle. A matching
        # answer from two programs alone cannot detect a wrong input window.
        for name in files:
            builds, runners, labels = fixtures[name]
            expected = [report['file_fixture'][key] for key in labels]
            for label, start in runners.items():
                def checked(stack, start=start, expected=expected, label=label):
                    run_one = start(stack)

                    def execute():
                        values = run_one()
                        if values[::2] != expected:
                            raise ValueError(f'{label}: unexpected mapped file checksum')
                        return values

                    return execute
                runners[label] = checked
        report['schedule'] = 'interleaved' if args.interleave else 'grouped'
        if args.series > 1:
            report.update(series=args.series, trials=args.series * args.trials,
                          cases=measure_series(args, fixtures))
            args.output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
        elif args.interleave:
            report['cases'] = measure_suite(args, fixtures)
            args.output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
        else:
            for name, fixture in fixtures.items():
                report['cases'][name] = measure(args, name, *fixture)
                args.output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')


if __name__ == '__main__':
    main()
