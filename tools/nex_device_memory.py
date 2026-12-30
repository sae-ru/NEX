"""Run one hardware resource probe in a disposable process, never emulate."""
import base64
import ctypes as C
import json
import os
from pathlib import Path
import subprocess
import sys

P, I, U, Z, Q = C.c_void_p, C.c_int, C.c_uint, C.c_size_t, C.c_uint64
SIZE = 1 << 20


def require(ok, name):
    if not ok:
        raise RuntimeError(name)


def bind(lib, name, result, *types):
    fn = getattr(lib, name)
    fn.argtypes, fn.restype = types, result
    return fn


def checked(lib, name, *types):
    fn = bind(lib, name, I, *types)

    def call(*args):
        rc = fn(*args)
        require(rc == 0, '%s returned %d' % (name, rc))
    return call


def metal(n):
    lib = C.CDLL('/System/Library/Frameworks/Metal.framework/Metal')
    objc = C.CDLL('/usr/lib/libobjc.A.dylib')
    sel = bind(objc,'sel_registerName',P,C.c_char_p)
    def send(obj, method, result=P, signature=(), *args):
        require(obj, 'missing Metal object')
        return bind(objc,'objc_msgSend',result,P,P,*signature)(obj,sel(method.encode()),*args)
    class Range(C.Structure):
        _fields_ = [('location',Z), ('length',Z)]
    pool = bind(objc,'objc_autoreleasePoolPush',P)
    pop = bind(objc,'objc_autoreleasePoolPop',None,P)
    outer = pool()
    try:
        device = bind(lib,'MTLCreateSystemDefaultDevice',P)()
        queue = send(device,'newCommandQueue')
        before = send(device,'currentAllocatedSize',Z)
        for i in range(n):
            token = pool()
            buf = send(device,'newBufferWithLength:options:',P,(Z,Z),SIZE,0)
            require(buf,'Metal allocation failed')
            try:
                cmd = send(queue,'commandBuffer')
                enc = send(cmd,'blitCommandEncoder')
                send(enc,'fillBuffer:range:value:',None,(P,Range,C.c_uint8),buf,Range(0,SIZE),i%251+1)
                send(enc,'endEncoding',None)
                send(cmd,'commit',None)
                send(cmd,'waitUntilCompleted',None)
                require(send(cmd,'status',Z)==4,'Metal blit failed')
                ptr = send(buf,'contents')
                require(ptr and C.string_at(ptr,SIZE)==bytes([i%251+1])*SIZE,'Metal buffer mismatch')
            finally:
                send(buf,'release',None)
                pop(token)
        send(queue,'release',None)
        after = send(device,'currentAllocatedSize',Z)
        send(device,'release',None)
        return dict(backend='metal',bytes_per_buffer=SIZE, device_delta_bytes=after-before)
    finally:
        pop(outer)


def cuda(n):
    lib = C.WinDLL('nvcuda.dll') if os.name=='nt' else C.CDLL('libcuda.so.1')
    checked(lib,'cuInit',U)(0)
    dev,ctx = I(),P()
    checked(lib,'cuDeviceGet',P,I)(C.byref(dev),0)
    checked(lib,'cuDevicePrimaryCtxRetain',P,I)(C.byref(ctx),dev)
    try:
        checked(lib,'cuCtxSetCurrent',P)(ctx)
        free = checked(lib,'cuMemFree_v2',Q)
        host = C.create_string_buffer(SIZE)
        for i in range(n):
            p = Q()
            checked(lib,'cuMemAlloc_v2',P,Z)(C.byref(p),SIZE)
            try:
                checked(lib,'cuMemsetD8_v2',Q,C.c_ubyte,Z)(p,i%251+1,SIZE)
                checked(lib,'cuMemcpyDtoH_v2',P,Q,Z)(host,p,SIZE)
                checked(lib,'cuCtxSynchronize')()
                require(host.raw==bytes([i%251+1])*SIZE,'CUDA readback mismatch')
            finally:
                free(p)
    finally:
        checked(lib,'cuDevicePrimaryCtxRelease_v2',I)(dev)
    return dict(backend='cuda',bytes_per_buffer=SIZE)


def opencl(n):
    lib = C.CDLL('libOpenCL.so.1')
    platforms = (P*32)()
    count = U()
    checked(lib,'clGetPlatformIDs',U,P,P)(32,platforms,C.byref(count))
    devices = bind(lib,'clGetDeviceIDs',I,P,Q,U,P,P)
    device = P()
    for platform in platforms[:count.value]:
        if devices(platform,4,1,C.byref(device),None)==0:
            break
    else:
        raise RuntimeError('no OpenCL GPU')
    err = I()
    ctx = bind(lib,'clCreateContext',P,P,U,P,P,P,P)(None,1,C.byref(device),None,None,C.byref(err))
    require(ctx and not err.value,'clCreateContext')
    try:
        q = bind(lib,'clCreateCommandQueue',P,P,P,Q,P)(ctx,device,0,C.byref(err))
        require(q and not err.value,'clCreateCommandQueue')
        try:
            host = C.create_string_buffer(SIZE)
            for i in range(n):
                buf = bind(lib,'clCreateBuffer',P,P,Q,Z,P,P)(ctx,1,SIZE,None,C.byref(err))
                require(buf and not err.value,'clCreateBuffer')
                try:
                    v = C.c_ubyte(i%251+1)
                    checked(lib,'clEnqueueFillBuffer',P,P,P,Z,Z,Z,U,P,P)(
                        q,buf,C.byref(v),1,0,SIZE,0,None,None)
                    checked(lib,'clEnqueueReadBuffer',P,P,U,Z,Z,P,U,P,P)(
                        q,buf,1,0,SIZE,host,0,None,None)
                    checked(lib,'clFinish',P)(q)
                    require(host.raw==bytes([v.value])*SIZE,'OpenCL readback mismatch')
                finally:
                    checked(lib,'clReleaseMemObject',P)(buf)
        finally:
            checked(lib,'clReleaseCommandQueue',P)(q)
    finally:
        checked(lib,'clReleaseContext',P)(ctx)
    return dict(backend='opencl-gpu',bytes_per_buffer=SIZE)


def rknn(n, model, scratch):
    if not model:
        include = Path(os.environ.get('NEX_RKNN_INCLUDE','/usr/include'))
        require(include.is_absolute() and (include/'rknn_matmul_api.h').is_file(),
                'set NEX_RKNN_INCLUDE to the RKNN SDK header directory or pass --device-model')
        exe = scratch/'matmul'
        source = Path(__file__).resolve().with_name('memcheck_rknn.cpp')
        subprocess.run(['c++','-std=c++17','-I',str(include),str(source),'-lrknnrt',
                        '-o',str(exe)],check=True,cwd=scratch)
        subprocess.run([str(exe),str(n)],check=True,cwd=scratch)
        return dict(backend='rknn', resource='matmul context and three buffers', bytes_per_cycle=1184)
    path = Path(model)
    require(path.is_file() and 0 < path.stat().st_size <= 512<<20,'provide a local RKNN --device-model')
    data = path.read_bytes()
    lib = C.CDLL('librknnrt.so')
    ctx = Q()
    checked(lib,'rknn_init',P,P,U,U,P)(C.byref(ctx),data,len(data),0,None)
    try:
        alloc = bind(lib,'rknn_create_mem',P,Q,U)
        for _ in range(n):
            mem = alloc(ctx,SIZE)
            require(mem,'rknn_create_mem failed')
            try:
                checked(lib,'rknn_mem_sync',Q,P,I)(ctx,mem,1)
            finally:
                checked(lib,'rknn_destroy_mem',Q,P)(ctx,mem)
    finally:
        checked(lib,'rknn_destroy',Q)(ctx)
    return dict(backend='rknn',bytes_per_buffer=SIZE)


def cix(n, scratch):
    tools = Path(__file__).resolve().parent
    fixture = tools.parent/'experiments/cix-p1'
    model = json.loads((fixture/'model.json').read_bytes())
    (scratch/'test.onnx').write_bytes(base64.b64decode(model['model_base64'],validate=True))
    lib = Path('/usr/share/cix/lib/onnxruntime')
    exe = scratch/'check'
    subprocess.run(['c++','-std=c++17','-I',str(fixture/'include'),str(tools/'memcheck_cix.cpp'),
                    '-L'+str(lib),'-Wl,-rpath,'+str(lib),'-lonnxruntime','-o',str(exe)],
                   check=True,cwd=scratch)
    subprocess.run([str(exe),str(n)],check=True,cwd=scratch,
                   env=dict(os.environ,OPERATOR_PATH=str(lib/'operator')+'/',OMP_NUM_THREADS='1'))
    return dict(backend='zhouyi',resource='ONNX session and tensor pair',cpu_fallback=False)


def probe(kind, n, path, model):
    if kind=='gpu':
        if sys.platform=='darwin':
            return metal(n)
        if os.name=='nt' or Path('/dev/nvidiactl').exists():
            return cuda(n)
        return opencl(n)
    if Path('/dev/aipu').exists():
        require(not model,'CIX uses the SDK multiplication fixture')
        return cix(n,path.parent)
    return rknn(n,model,path.parent)


if __name__=='__main__':
    kind, num, dest, model = sys.argv[1:]
    path, n = Path(dest).resolve(), int(num)
    try:
        require(1<=n<=1000 and kind in ('gpu','npu'),'invalid device check')
        result = probe(kind,n,path,model)
        result.update(ok=True,device=kind,cycles=n,completed_releases=n)
    except (RuntimeError,OSError,AttributeError,ValueError,subprocess.SubprocessError) as exc:
        result = dict(ok=False,error=str(exc))
    path.write_text(json.dumps(result),encoding='utf-8')
    sys.exit(0 if result['ok'] else 2)
