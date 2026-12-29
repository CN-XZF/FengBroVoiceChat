# Run in the Visual Studio x64 Native Tools command prompt or Developer PowerShell.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SourceRoot,
    [Parameter(Mandatory = $true)][string]$QtRoot,
    [Parameter(Mandatory = $true)][string]$VcpkgRoot,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'dist')
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Invoke-BuildCommand {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE"
    }
}

function Resolve-BuildFile {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Required file missing: $Path"
    }
    (Resolve-Path -LiteralPath $Path).Path
}

if ($env:OS -ne 'Windows_NT' -or $env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    throw 'Run this script in an x64 Visual Studio Native Tools shell on Windows.'
}
foreach ($name in @('cl.exe', 'cmake.exe', 'ninja.exe', 'python.exe')) {
    Get-Command $name -CommandType Application -ErrorAction Stop | Out-Null
}

$source = (Resolve-Path -LiteralPath $SourceRoot).Path
$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$vcpkg = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$build = Join-Path $source 'build'
$client = Join-Path $build 'mumble.exe'
$icon = Resolve-BuildFile (Join-Path $source 'src/mumble/fengbro.ico')
$toolchain = Resolve-BuildFile (Join-Path $vcpkg 'scripts/buildsystems/vcpkg.cmake')
$deployer = Resolve-BuildFile (Join-Path $qt 'bin/windeployqt.exe')
$qtConfig = Resolve-BuildFile (Join-Path $qt 'lib/cmake/Qt6/Qt6Config.cmake')
$compiler = Resolve-BuildFile (Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe')
$options = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'build-options.txt') |
    Where-Object { $_ -match '^[\w-]+:BOOL=(ON|OFF)$' } |
    ForEach-Object { "-D$_" }
if (-not $options -or $options -notcontains '-Dclient:BOOL=ON') {
    throw 'The Feng Bro build options file is missing valid client options.'
}

$configure = @('-S', $source, '-B', $build, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$build",
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain", '-DVCPKG_TARGET_TRIPLET=x64-windows',
    '-DVCPKG_APPLOCAL_DEPS=ON', "-DQt6_DIR=$(Split-Path -Parent $qtConfig)")
Invoke-BuildCommand 'cmake.exe' ($configure + @($options))
Invoke-BuildCommand 'cmake.exe' @('--build', $build, '--clean-first', '--target', 'mumble')
# Never distribute a build whose Windows audio objects have no header dependency information.
$deps = & ninja.exe -C $build -t deps 'src/mumble/CMakeFiles/mumble_client_lib.dir/WASAPI.cpp.obj'
if ($LASTEXITCODE -ne 0 -or -not ($deps -match 'AudioInput\.h$')) {
    throw 'Ninja missed the WASAPI AudioInput.h dependency. Check MSVC /showIncludes encoding.'
}
$client = Resolve-BuildFile $client
$dependencies = Join-Path $vcpkg 'installed/x64-windows/bin'
if (Test-Path -LiteralPath $dependencies -PathType Container) {
    $env:PATH = "$qt/bin;$dependencies;$env:PATH"
} else {
    $env:PATH = "$qt/bin;$env:PATH"
}

$output = (New-Item -Path $OutputDirectory -ItemType Directory -Force).FullName
$stage = (New-Item -Path (Join-Path $output ("package-" + [Guid]::NewGuid().ToString('N'))) -ItemType Directory).FullName
$runtime = (New-Item -Path (Join-Path $stage 'runtime') -ItemType Directory).FullName
$portableClient = Join-Path $runtime 'FengBroVoiceChat.exe'
Copy-Item -LiteralPath $client -Destination $portableClient
Get-ChildItem -LiteralPath $build -Filter '*.dll' -File | Copy-Item -Destination $runtime
Invoke-BuildCommand $deployer @('--release', '--no-compiler-runtime', '--force-openssl', '--dir', $runtime, $portableClient)
# Ship the redistributable DLLs app-local. No installer or admin prompt is needed.
$crt = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT'
Get-ChildItem -LiteralPath $crt -Filter '*.dll' -File | Copy-Item -Destination $runtime
foreach ($required in @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'tls/qopensslbackend.dll', 'platforms/qwindows.dll', 'iconengines/qsvgicon.dll', 'imageformats/qsvg.dll', 'sqldrivers/qsqlite.dll')) {
    Resolve-BuildFile (Join-Path $runtime $required) | Out-Null
}
Copy-Item -LiteralPath (Join-Path $source 'LICENSE') -Destination (Join-Path $runtime 'LICENSE.txt')

$ai = Join-Path $PSScriptRoot 'isolation'
foreach ($item in @('onnxruntime.dll','DirectML.dll','nearfield-v2.3.1.onnx','nearfield-v2.3-best.onnx','enroll.onnx','chunk_int8.onnx','voxpure_v4_blind_step.onnx','voxpure_v4_enrolled_step.onnx','voxpure_v4_speaker_encoder.onnx')) {
    Resolve-BuildFile (Join-Path $ai $item) | Out-Null
}
Copy-Item -LiteralPath $ai -Destination (Join-Path $runtime 'isolation') -Recurse
Invoke-BuildCommand 'python.exe' @((Join-Path $PSScriptRoot 'bundle.py'), $runtime, $source, $stage)
$launcher = Join-Path $stage 'FengBroVoiceChat.exe'
$payload = Join-Path $stage 'runtime.zip'
Invoke-BuildCommand $compiler @('/nologo', '/target:winexe', '/platform:x64', '/optimize+',
    '/r:System.IO.Compression.dll', '/r:System.Windows.Forms.dll', "/win32icon:$icon",
    "/resource:$payload,runtime.zip", "/out:$launcher", (Join-Path $PSScriptRoot 'SingleFileLauncher.cs'))

$portable = Join-Path $stage 'FengBroVoiceChat-Portable.zip'
Copy-Item -LiteralPath $payload -Destination $portable
Copy-Item -LiteralPath $launcher, $portable -Destination $output
