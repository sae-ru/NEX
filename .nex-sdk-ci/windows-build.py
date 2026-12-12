"""Build the exact Windows compiler revision with the pinned Windows host cohort."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import urllib.request

source, work, output = (Path(x).resolve() for x in sys.argv[1:])
revision = "86d428f49235f39c5cf20beafb3fa61170cfb640"
baseline_hash = "d211e69900f4d8f83ef83886f3d92e8acbef162d63a608d0bcf54a52e0722c61"
old_name = "nex-sdk-1.3.0-windows-x86_64.tar.gz"
name = "nex-sdk-1.4.0-windows-x86_64"
output.mkdir()
work.mkdir()
sys.path.insert(0, str(source/"tools"))
from sdk_archive import create, digest, restore

def log_run(label, argv, env=None, cwd=None):
    print(label, flush=True)
    log = output/(label+".log")
    with log.open("wb") as stream:
        value = subprocess.run(argv, env=env, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT)
    if value.returncode:
        for line in log.read_text(encoding="utf-8",errors="replace").splitlines()[-24:]:
            print(line)
        raise RuntimeError(f"{label} exited {value.returncode}")

def download(urls, destination, checksum):
    last = None
    for url in urls:
        try:
            for attempt in range(2):
                try:
                    with urllib.request.urlopen(url,timeout=45) as tx, destination.open("wb") as stream:
                        shutil.copyfileobj(tx,stream)
                    if digest(destination) != checksum:
                        raise ValueError(f"SHA-256 differs for {destination.name}")
                    return destination
                except (OSError, ValueError) as error:
                    last = error
        except Exception as error:
            last = error
    raise RuntimeError(f"Unable to fetch pinned {destination.name}: {last}")

assert subprocess.check_output(["git","-C",source,"rev-parse","HEAD"],text=True).strip()==revision
packages = json.loads((source/"tools/windows/host-dependencies.lock.json").read_bytes())["packages"]
dependency_folder = work/"packages"
dependency_folder.mkdir()
host_root = work/"host"
host_root.mkdir()
archive = work/old_name
with ThreadPoolExecutor(max_workers=5) as queue:
    base = queue.submit(download,["https://github.com/sae-ru/NEX/releases/download/v1.3.0/"+old_name],archive,baseline_hash)
    jobs=[]
    for package in packages:
        filename = package["file"]
        assert Path(filename).name==filename
        jobs.append(queue.submit(download,["https://repo.msys2.org/mingw/clang64/"+filename,
                                           package["url"]],dependency_folder/filename,package["sha256"]))
    zstd=shutil.which("zstd")
    if not zstd:
        raise RuntimeError("Expected zstd on the Windows 2025 runner")
    for job in jobs:
        package = job.result()
        print(f"Verified {package.name}",flush=True)
        tar = package.with_suffix("")
        subprocess.run([zstd,"-d","-q",package,"-o",tar],check=True)
        with tarfile.open(tar) as data:
            members=[member for member in data if member.name.startswith("clang64/")]
            data.extractall(host_root,members=members,filter="data")
        tar.unlink()
        package.unlink()
    base.result()
host = host_root/"clang64"
sdk = restore(archive,work/"base",baseline_hash)
env = dict(os.environ, PATH=str(host/"bin")+os.pathsep+os.environ["PATH"],
           NEX_WASM_LD=str(host/"bin/wasm-ld.exe"))
old_host=json.loads((sdk/"share/nex/sdk-host.json").read_bytes())
toolchain=work/"toolchain.json"
tools=old_host["tools"]
toolchain.write_text(json.dumps({
    "schema":"nex.toolchain/1","target":"x86_64-w64-windows-gnu",
    "compiler":(sdk/tools["compiler"]).as_posix(),
    "archiver":(sdk/tools["archiver"]).as_posix(),
    "linker":(sdk/tools["linker"]).as_posix(),
    "sysroot":(sdk/old_host["windows"]["sysroot"]).as_posix(),
    "windows":{"runtime":"ucrt-static","notices":(sdk/old_host["windows"]["notices"]).as_posix()},
    "sqlite":{"include":(sdk/old_host["sqlite"]["include"]).as_posix(),
              "library":(sdk/old_host["sqlite"]["library"]).as_posix()},
    "openssl":{"include":(host/"include").as_posix(),"ssl":(host/"lib/libssl.a").as_posix(),
               "crypto":(host/"lib/libcrypto.a").as_posix()}
}),encoding="utf-8")
cmake = shutil.which("cmake")
build = work/"build"
log_run("configure", [cmake,"-S",source,"-B",build,"-G","Ninja","-DCMAKE_BUILD_TYPE=Release",
    f"-DCMAKE_MAKE_PROGRAM={host/'bin/ninja.exe'}",f"-DCMAKE_C_COMPILER={host/'bin/clang.exe'}",
    f"-DCMAKE_CXX_COMPILER={host/'bin/clang++.exe'}",f"-DLLVM_DIR={host/'lib/cmake/llvm'}",
    f"-DMLIR_DIR={host/'lib/cmake/mlir'}",f"-DNEX_Z3_ROOT={host}",f"-DOPENSSL_ROOT_DIR={host}",
    f"-DSQLite3_INCLUDE_DIR={host/'include'}",f"-DSQLite3_LIBRARY={host/'lib/libsqlite3.dll.a'}",
    f"-DPython3_EXECUTABLE={sys.executable}",f"-DNEX_DEFAULT_TOOLCHAIN={toolchain}"],env)
log_run("build",[cmake,"--build",build,"--target","nex","-j","4"],env)
prefix = work/"installed"
log_run("install",[cmake,"--install",build,"--prefix",prefix],env)

old_manifest=json.loads((sdk/"share/nex/sdk-bundle.json").read_bytes())
old_licenses=[str(sdk/item["path"]) for component in old_manifest["components"]
              for item in component["license_files"]]
host_licenses=[]
for file in sorted((host/"share/licenses").rglob("*")):
    if file.is_file():
        try:
            file.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        host_licenses.append(str(file))
configuration=host/"etc/ssl/openssl.cnf"
if not configuration.is_file():
    configuration.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(sdk/"etc/ssl/openssl.cnf",configuration)
notices=work/"notices.json"
notices.write_text(json.dumps({"schema":"nex.sdk-notices/1","components":[
    {"name":"windows-target-sdk","version":"1.3.0","url":"https://github.com/sae-ru/NEX/releases/tag/v1.3.0",
     "roots":[str(sdk)],"license_files":old_licenses},
    {"name":"msys2-clang64-locked","version":"22.1.8","url":"https://repo.msys2.org/mingw/clang64/",
     "roots":[str(host)],"license_files":host_licenses}
]}),encoding="utf-8")
bundle=work/"portable"
log_run("package",[sys.executable,"-B",source/"tools/sdk_bundle.py","--sdk",prefix,"--output",bundle,
                   "--notices",notices,"--windows-openssl-prefix",host],env)
built=create(bundle,output/(name+".tar.gz"),name)
built.update(source_commit=revision, previously_qualified_runtime_archive_sha256=baseline_hash,
             previous_compiler_sha256=digest(sdk/"bin/nex.exe"), new_compiler_sha256=digest(bundle/"bin/nex.exe"))
(output/"windows-x86_64-archive.json").write_text(json.dumps(built,indent=2)+"\n",encoding="utf-8")
registry=work/"registry"
for package in ("workboard_pg","workboard_jobs"):
    shutil.copytree(source/"packages"/package,registry/package/"0.1.0")
log_run("windows-fresh",[sys.executable,"-B",Path(__file__).with_name("fresh-sdk.py"),
        "--archive",output/(name+".tar.gz"),"--scratch",work/"fresh","--tools",source/"tools",
        "--output",output/"windows-x86_64-fresh.json","--sha256",built["sha256"],"--commit",revision,
        "--host","x86_64-w64-windows-gnu","--registry",str(registry),
        "--plugin",source/"plugins/releases/nex-developer-tools-0.1.14-codex.zip"])
print("Windows x64 archive and source-free smoke passed.",flush=True)
