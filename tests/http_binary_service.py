"""Release test for native API routes, WebSockets and binary task FFI (Linux/macOS)."""
import base64
import concurrent.futures
import hashlib
import http.client
import json
import os
from pathlib import Path
import platform
import re
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(sys.argv[1]).resolve()
APP = '''module bridge;
import "std/http.nex" as http;
server extern fn echo(data: bytes, headers: list<str>) -> result<bytes> !{ffi} = foreign("calls", "echo", "@PIN@");

fn answer(status: i64, text: str) -> http::ApiResponse {
  return http::ApiResponse(status, utf8_bytes(text), "text/plain", []);
}

server fn handle(request: http::ApiRequest) -> http::ApiResponse !{task, ffi} {
  if request.method == "WS_UPGRADE" {
    let auth = http::header_values(request, "authorization");
    let cookie = http::header_values(request, "cookie");
    let origin = http::header_values(request, "origin");
    if len(auth) != 1 || auth[0] != "Bearer test" || len(cookie) != 1 || cookie[0] != "sid=test" || len(origin) != 1 || origin[0] != "https://example.org" {
      return answer(401, "");
    }
    return http::ApiResponse(204, utf8_bytes(""), "text/plain", [http::Header("X-NEX-Principal", "alice")]);
  }
  if request.path == "/ws" {
    assert(request.user == "alice" && len(http::header_values(request, "x-nex-peer")) == 1);
    if request.method == "WS_TEXT" || request.method == "WS_BINARY" {
      if request.method == "WS_BINARY" {
        return http::ApiResponse(200, request.body, "application/octet-stream", []);
      }
      return http::ApiResponse(200, request.body, "text/plain", []);
    }
    return answer(204, "");
  }
  if request.path == "/v1/empty" && request.method == "DELETE" {
    return http::ApiResponse(204, utf8_bytes(""), "", [http::Header("Cache-Control", "private"), http::Header("X-Deleted", "yes")]);
  }
  if request.path == "/v1/cached" {
    return http::ApiResponse(304, utf8_bytes(""), "", [http::Header("Cache-Control", "max-age=12")]);
  }
  if request.path == "/v1/typed" {
    return answer(204, "");
  }
  if request.path == "/v1/invalid204" {
    return answer(204, "body");
  }
  if request.path == "/v1/invalid304" {
    return http::ApiResponse(304, utf8_bytes("body"), "", []);
  }
  if request.path == "/v1/invalid200" {
    return http::ApiResponse(200, utf8_bytes(""), "", []);
  }
  if request.path == "/v1/conflict" {
    return http::ApiResponse(204, utf8_bytes(""), "", [http::Header("Content-Type", "text/plain")]);
  }
  if request.path == "/v1/json" {
    return http::ApiResponse(200, utf8_bytes("{}"), "application/json", []);
  }
  if request.path == "/v1/binary" {
    return http::ApiResponse(200, unwrap(bytes([0, 255])), "application/octet-stream", []);
  }
  if request.method == "POST" {
    let result_bytes = echo(request.body, http::header_values(request, "content-type"));
    if !is_ok(result_bytes) {
      return answer(413, error_code(result_bytes));
    }
    return http::ApiResponse(200, unwrap(result_bytes), "application/octet-stream", []);
  }
  return answer(200, request.path);
}
'''
MODULE = '''
#include "nex_ffi_module.h"
#include <time.h>
static nex_ffi_status echo(const nex_ffi_api_v1 *api,nex_ffi_call call,const nex_ffi_ref *args,uint64_t count,nex_ffi_ref *out,void *user){
  if(count!=2)return NEX_FFI_ARGUMENT;
  struct timespec delay={0, 10000000};
  for(int i=0;i<15;i++){
    nex_ffi_status status=api->poll(call);
    if(status)return status;
    nanosleep(&delay,0);
  }
  return api->make_success(call,args[0],out);
}
NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi,uint32_t size){
  static const nex_ffi_export_v1 exports[]={{sizeof(nex_ffi_export_v1),0,"echo","@HASH@",echo,0}};
  static const nex_ffi_module_v1 module={NEX_FFI_MODULE_ABI_V1,sizeof(nex_ffi_module_v1),1,sizeof(nex_ffi_export_v1),exports};
  return abi==NEX_FFI_ABI_V1&&size>=NEX_FFI_V1_TYPED_SIZE?&module:0;
}
'''

def build(d):
    def cli(*args):
        proc = subprocess.run([SDK,*args,'--json'], cwd=d, stdout=subprocess.PIPE, timeout=900)
        assert proc.returncode==0, proc.stdout[-2500:]
        return json.loads(proc.stdout)
    def sha(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()
    src=d/'main.nex'
    (d/"nex.json").write_text(json.dumps(dict(schema="nex.project/1",language="0.30",entry="main.nex")))
    src.write_text(APP.replace('@PIN@','0'*64))
    cli('check','main.nex')
    signature=cli('ffi','--symbol','bridge::echo')
    h=hashlib.sha256(json.dumps(signature,sort_keys=True,separators=(',',':')).encode()).hexdigest()
    module=d/'provider'
    module.mkdir(exist_ok=True)
    lib=module/('provider.dylib' if sys.platform=='darwin' else 'provider.so')
    (d/'provider.c').write_text(MODULE.replace('@HASH@',h))
    subprocess.run([os.getenv('CC','cc'),'-shared','-fPIC','-I',ROOT/'runtime',d/'provider.c','-o',lib],check=True)
    (module/'NOTICE').write_text('NEX binary echo fixture\n')
    host=('macos' if sys.platform=='darwin' else 'linux')+('-arm64' if platform.machine() in ('arm64','aarch64') else '-x86_64')
    meta=module/'manifest.json'
    meta.write_text(json.dumps(dict(schema='nex.foreign-bundle/1',platform=host,entry=lib.name,
        files=[dict(path=f.name,sha256=sha(f)) for f in (lib,module/'NOTICE')],exports={'echo':h},notices=['NOTICE'])))
    pin=sha(meta)
    (d/'host.json').write_text(json.dumps(dict(schema='nex.foreign-host/1',module_limit=16,task_bytes=8388608,
        libraries={'calls':dict(directory=str(module),manifest_sha256=pin,exports=['echo'])})))
    src.write_text(APP.replace('@PIN@',pin))
    return cli('build','main.nex','--target','server','--profile','release')['executable']


def verify(d,exe):
    env=dict(os.environ)
    flags=['--port','0','--workers','4','--api-get','/','--api-path','/exact','--api-prefix','/v1',
           '--api-prefix','/files','--api-auth','handler','--api-body-limit','12582912',
           '--api-websocket','/ws','--api-origin','https://example.org','--foreign',str(d/'host.json')]
    for option in ('/health','/metrics','/metrics/trace'):
        denied=subprocess.run([exe,*flags,'--api-prefix',option],cwd=d,capture_output=True,timeout=5)
        assert denied.returncode and b'literal' in denied.stderr
    log=(d/'server.log').open('wb')
    proc=subprocess.Popen([exe,*flags],cwd=d,env=env,stdout=subprocess.PIPE,stderr=log)
    try:
        line=proc.stdout.readline()
        match=re.search(rb'127\.0\.0\.1:(\d+)',line)
        assert match,(line,(d/'server.log').read_text()[-900:])
        port=int(match[1])
        def request(path,body=None,method=None,headers=None):
            client=http.client.HTTPConnection('127.0.0.1',port,timeout=15)
            try:
                client.request(method or ('POST' if body is not None else 'GET'),path,body,
                               {'Content-Type':'application/octet-stream'})
                resp=client.getresponse()
                if headers is not None:
                    headers.update((k.lower(), v) for k,v in resp.getheaders())
                return resp.status,resp.read()
            finally:
                client.close()
        for path in ['/','/exact','/v1/items','/files/item']:
            assert request(path)==(200,path.encode()),path
        for path in ['/other','/exact/sub','/api','/v10','/metrics','/ws']:
            assert request(path)[0]==404,path
        assert request('/',b'')[0]==404
        assert request('/health')[0]==200
        for route,method,status,media,body in (
            ('empty','DELETE',204,None,b''), ('cached','GET',304,None,b''),
            ('typed','DELETE',204,'text/plain',b''), ('json','GET',200,'application/json',b'{}'),
            ('binary','GET',200,'application/octet-stream',bytes([0,255]))):
            headers={}
            assert request('/v1/'+route,method=method,headers=headers)==(status,body),route
            assert headers.get('content-type')==media,headers
            if route=='empty':
                assert headers['cache-control']=='private' and headers['x-deleted']=='yes'
            if route=='cached':
                assert headers['cache-control']=='max-age=12'
        for route in ('invalid204','invalid304','invalid200','conflict'):
            status,body=request('/v1/'+route)
            assert status==500 and b'E_RESPONSE' in body,(route,status,body)
        print('204, 304 and ordinary content types passed',flush=True)
        print('routes passed',flush=True)

        def connect(extra='',origin='https://example.org',auth='Bearer test',expected=101):
            sock=socket.create_connection(('127.0.0.1',port),timeout=12)
            key=base64.b64encode(os.urandom(16)).decode()
            sock.sendall(('GET /ws HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                          f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\nOrigin: {origin}\r\n'
                          f'Authorization: {auth}\r\nCookie: sid=test\r\n{extra}\r\n').encode())
            data=b''
            while b'\r\n\r\n' not in data:
                chunk=sock.recv(1)
                assert chunk and len(data)<8192,data
                data+=chunk
            assert int(data.split()[1])==expected,data
            if expected!=101:
                sock.close()
                return
            assert b'alice' not in data
            return sock
        def frame(stream,opcode,payload):
            mask=os.urandom(4)
            stream.sendall(bytes([128|opcode,128|len(payload)])+mask+bytes(b^mask[i%4] for i,b in enumerate(payload)))
            size=len(payload)+2
            data=b''
            while len(data)<size:
                part=stream.recv(size-len(data))
                assert part,data
                data+=part
            assert data==bytes([128|opcode,len(payload)])+payload,data
        connect(origin='https://wrong.example',expected=403)
        connect(auth='Bearer wrong',expected=401)
        for extra in ['Authorization: second','Cookie: sid=test','Origin: https://example.org']:
            connect(extra+'\r\n',expected=403)
        with connect() as sock:
            frame(sock,1,b'hello')
            frame(sock,2,b'\x00\xff')
            print('WebSocket authorization and frames passed',flush=True)
            def roundtrip(n,marker):
                body=(bytes([marker,0,255,19])*(n//4+1))[:n]
                status,received=request('/v1/items',body)
                assert status==200 and received==body,(status,len(received),received[:80],n)
            for n in (0,250000,1200000,8388608):
                roundtrip(n,17)
            for n in (8388609,):
                assert request('/v1/items',bytes(n))==(413,b'E_FFI_BYTES')
            with socket.create_connection(('127.0.0.1',port),timeout=10) as too_big:
                too_big.sendall(b'POST /files/item HTTP/1.1\r\nHost: localhost\r\nContent-Length: 12582913\r\n\r\n')
                assert b'413' in too_big.recv(128)
            print('binary buffers, HTTP and FFI budgets passed',flush=True)
            with concurrent.futures.ThreadPoolExecutor(4) as pool:
                group=[pool.submit(roundtrip,8388608,i) for i in range(4)]
                time.sleep(.06)
                frame(sock,1,b'concurrent')
                for job in group:
                    job.result()
                for i in range(4):
                    group=[pool.submit(roundtrip,1200000,k) for k in range(3)]
                    with socket.create_connection(('127.0.0.1',port),timeout=10) as cancel:
                        cancel.sendall(b'POST /files/item HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1200000\r\n\r\n'+bytes(1200000))
                        time.sleep(.04)
                    for job in group:
                        job.result()
            roundtrip(1200000,42)
            frame(sock,8,b'\x03\xe8')
        print('concurrent calls, disconnects and recovery passed',flush=True)
    finally:
        proc.terminate()
        proc.wait(timeout=15)
        log.close()
    assert proc.returncode==0,(proc.returncode,(d/'server.log').read_text()[-500:])


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='nex-api-ffi-') as tmp:
        path=Path(tmp)
        verify(path,build(path))
