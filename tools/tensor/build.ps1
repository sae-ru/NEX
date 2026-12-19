# Native x64 Windows. Use the SDK's llvm-mingw distribution. No WSL or Python.
[CmdletBinding()]
param(
  [Parameter(Mandatory)][string]$Output,
  [string]$LlvmBin,
  [string]$OrtDir,
  [string]$FfmpegDir,
  [string]$CudaDir,
  [string[]]$Models=@(),
  [switch]$NvJpeg,
  [switch]$Bench
)
$ErrorActionPreference="Stop"
$src=$PSScriptRoot
$root=(Resolve-Path "$src\..\..").Path
$bundled= -not $LlvmBin
if($bundled){$LlvmBin="$root\..\..\libexec\nex\native\bin"}
$bin=(Resolve-Path $LlvmBin).Path
$cxx="$bin\x86_64-w64-mingw32-clang++.exe"
if(!(Test-Path $cxx)){$cxx="$bin\clang++.exe"}
if(!(Test-Path $cxx)){throw "Specify the LLVM-MinGW bin directory with -LlvmBin"}
$nex=if ($env:NEX){$env:NEX}else{"nex"}
function Write-Source([string]$file,[string]$content) {
  [IO.File]::WriteAllText("$out\$file",$content,[Text.UTF8Encoding]::new($false))
}
function Get-Pin([string]$s) {
  $sha=[Security.Cryptography.SHA256]::Create()
  try{ return ([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($s)))).Replace("-","").ToLowerInvariant() }
  finally{$sha.Dispose()}
}
function Get-Digest([string]$file) { return (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLowerInvariant() }
function Confirm-Exit { if ($LASTEXITCODE){throw "Native tool exited $LASTEXITCODE"} }
function Copy-Runtime([string]$prefix,[string]$pattern){
  $files=@(Get-ChildItem -LiteralPath "$prefix\bin" -File -Filter $pattern)
  if($files.Count -ne 1){throw "Expected one $pattern in $prefix\bin"}
  if($files[0].Length -gt 64MB){throw "$pattern exceeds the 64 MiB FFI limit. Use a smaller shared build."}
  Copy-Item -LiteralPath $files[0].FullName -Destination "$out\bundle"
}
if(Test-Path -LiteralPath $Output){throw "Choose an unused directory"}
$out=(New-Item -ItemType Directory -Path $Output).FullName
$null=New-Item -ItemType Directory -Path "$out\bundle"
$config="#define NX_BASE 1`n"
$features=@("base")
$flags=@("-std=c++20","-O3","-static","-DNOMINMAX","-D_WIN32_WINNT=0x0A00","-I$root\runtime","-I$out","-I$src")
$targetFlags=@()
if($bundled){
  $sysroot=(Resolve-Path "$root\..\..\lib\nex\windows\sysroot").Path
  $targetFlags=@("--target=x86_64-w64-windows-gnu","--sysroot=$sysroot")
  $flags+=$targetFlags
}
$libs=@()
$notices=@("NEX-LICENSE","DLPACK-LICENSE")
Copy-Item "$root\LICENSE" "$out\bundle\NEX-LICENSE"
Copy-Item "$src\dlpack\LICENSE" "$out\bundle\DLPACK-LICENSE"
if($OrtDir -or $FfmpegDir){
  if($OrtDir -and !$Models.Count){throw "Provide at least one model"}
  $libs+="-lbcrypt"
  $config+="#define NX_ARTIFACTS 1`n"
  $artifacts=""
  $aliases=@{}
  foreach($model in $Models){
    $file=Get-Item -LiteralPath $model
    $key=$file.Name
    if($key -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.-]{0,127}$' -or $aliases.ContainsKey($key)){throw "Invalid or duplicate model name"}
    $aliases[$key]=$true
    $artifacts+='{"'+$key+'","'+(Get-Digest $file.FullName)+'"},'+"`n"
  }
  Write-Source "artifacts.inc" $artifacts
}
if($OrtDir){
  $features+="ort"
  $config+="#define NX_ORT 1`n"
  foreach($name in @("LICENSE","ThirdPartyNotices.txt")){
    Copy-Item -LiteralPath "$OrtDir\$name" "$out\bundle\ORT-$name"
    $notices+="ORT-$name"
  }
  Copy-Item "$OrtDir\capi\onnxruntime.dll" "$out\bundle"
  Write-Source "ort.def" "LIBRARY onnxruntime.dll`nEXPORTS`nOrtGetApiBase`n"
  & "$bin\llvm-dlltool.exe" -m i386:x86-64 -d "$out\ort.def" -l "$out\ort.a"
  Confirm-Exit
  $flags+=@("-I$root\experiments\cix-p1\include","-I$root\tools\owned-opencl\include")
  $libs+="$out\ort.a"
}
if($FfmpegDir){
  $ff=(Resolve-Path -LiteralPath $FfmpegDir).Path
  $features+="ffmpeg"
  $config+="#define NX_FFMPEG 1`n"
  $flags+="-I$ff\include"
  Copy-Item -LiteralPath "$ff\LICENSE.txt" "$out\bundle\FFmpeg-LICENSE"
  $notices+="FFmpeg-LICENSE"
  foreach($name in @("avformat","avcodec","avutil","swscale")){
    $libs+="$ff\lib\lib$name.dll.a"
    Copy-Runtime $ff "$name-*.dll"
  }
  if (Test-Path "$ff\bin\swresample-*.dll"){Copy-Runtime $ff "swresample-*.dll"}
}
if($CudaDir){
  if(!$FfmpegDir){throw "NVDEC needs -FfmpegDir and -CudaDir"}
  $gpu=(Resolve-Path -LiteralPath $CudaDir).Path
  $features+=@("cuda","nvdec")
  # Video needs the CUDA runtime and driver, without a dependency on
  # cuBLAS or cuDNN. Only advertise operations that this DLL implements.
  $config+="#define NX_NVDEC 1`n#define NX_CUDA 1`n#define NX_CUDA_VIDEO_ONLY 1`n"
  $flags+=@("-isystem","$gpu\include")
  $config+="#define NX_NV12_EMBEDDED_PTX 1`n"
  # NVRTC dynamically resolves its builtins. Compile on the build host once,
  # then pin the generated PTX inside tensor.dll. No application PATH changes.
  & $cxx @targetFlags -std=c++20 -static -O2 -isystem "$gpu\include" "$src\nv12_ptx.cpp" "$gpu\lib\x64\nvrtc.lib" -o "$out\nv12-ptx.exe"
  Confirm-Exit
  $savedPath=$env:Path
  try {
    $env:Path="$gpu\bin;$env:SystemRoot\System32;$env:SystemRoot"
    & "$out\nv12-ptx.exe" "$out\nv12_ptx.inc"
    Confirm-Exit
  } finally { $env:Path=$savedPath }
  foreach($name in @("cudart","cuda")){$libs+="$gpu\lib\x64\$name.lib"}
  Copy-Item -LiteralPath "$gpu\EULA.txt" "$out\bundle\CUDA-EULA"
  $notices+="CUDA-EULA"
  Copy-Runtime $gpu "cudart64_*.dll"
}
if($NvJpeg) {
  if(!$CudaDir){throw "-NvJpeg requires -CudaDir and -FfmpegDir"}
  $features+="nvjpeg"
  $config+="#define NX_NVJPEG 1`n"
  $libs+="$gpu\lib\x64\nvjpeg.lib"
  Copy-Runtime $gpu "nvjpeg64_*.dll"
}
Write-Source "config.hpp" $config
Write-Source "nex.json" '{"schema":"nex.project/1","language":"0.30","entry":"tensor.nex"}'
$binding="module tensor;`n`n"
foreach($obj in "Tensor Session Outputs Plan Torch Video VideoCache VideoBatch VideoJob Rockchip Pending Payload Download Hits".Split(" ")){
  $binding+="pub server resource $obj;`n"
}
$zero="0"*64
$ops=[ordered]@{}
foreach($line in Get-Content "$src\api.def"){
  $f,$name,$params,$result=$line.Split("|")
  if($features -notcontains $f -and !($f -eq "outputs" -and $features -contains "ort")){continue}
  if($CudaDir -and $name -in @("gemm","relu")){continue}
  $binding+=('pub server extern fn {0}({1}) -> result<{2}> !{{ffi}} = foreign("tensor", "{0}", "{3}");' -f $name,$params,$result,$zero)+"`n"
  $ops[$name]=if($params){$params.Split(",").Count}else{0}
}
Write-Source "tensor.nex" $binding
Push-Location $out
try{
  & $nex check --quiet
  Confirm-Exit
  $exports=[ordered]@{}
  $entries=""
  foreach($name in $ops.Keys){
    $signature=& $nex ffi --symbol $name --json
    Confirm-Exit
    $hash=Get-Pin (($signature -join "") -replace '\s','')
    $entries+=('ENTRY({0},{1},"{2}")' -f $name,$ops[$name],$hash)+"`n"
    $exports[$name]=$hash
  }
  Write-Source "exports.inc" $entries
  & $cxx @flags -shared "$src\module.cpp" @libs -o bundle/tensor.dll
  Confirm-Exit
  & $cxx @targetFlags -std=c++20 -static -O2 -municode "$src\supervise.cpp" -o nex-supervise.exe
  Confirm-Exit
  if($Bench -and $OrtDir){
    # The Windows system directory precedes PATH. Keep the direct C++ reference
    # next to the exact same ORT build as the pinned module.
    Copy-Item "bundle\onnxruntime.dll" ".\onnxruntime.dll"
    & $cxx @flags "$src\bench.cpp" @libs -o direct.exe
    Confirm-Exit
  }
  $files=@(foreach($file in Get-ChildItem bundle -File | Sort-Object Name){
    [ordered]@{path=$file.Name;sha256=(Get-Digest $file.FullName)}
  })
  $manifest=[ordered]@{schema="nex.foreign-bundle/1";platform="windows-x86_64";entry="tensor.dll";exports=$exports;notices=$notices;files=$files}
  Write-Source "bundle\manifest.json" ($manifest | ConvertTo-Json -Compress -Depth 8)
  $pin=Get-Digest "bundle\manifest.json"
  Write-Source "tensor.nex" $binding.Replace($zero,$pin)
  $provider=[ordered]@{directory="bundle";manifest_sha256=$pin;exports=@($ops.Keys)}
  $policy=[ordered]@{schema="nex.foreign-host/1";module_limit=1;resource_limit=512;resource_bytes=1073741824;libraries=@{tensor=$provider}}
  Write-Source "foreign.json" ($policy | ConvertTo-Json -Compress -Depth 8)
  $verified=& $nex foreign foreign.json --json
  Confirm-Exit
  Write-Source "verified.json" ($verified -join "`n")
  & $nex check --quiet
  Confirm-Exit
  Write-Output "Tensor provider windows-x86_64 $pin"
}finally{Pop-Location}
