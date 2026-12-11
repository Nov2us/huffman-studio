# Huffman Studio - one-step build script
# Usage:
#   .\build.ps1              build dist\huffman_studio.exe
#   .\build.ps1 -Test        build and run the core test suite
#   .\build.ps1 -Run         build, then launch the app
#
# MinGW-w64 (gcc + windres) is required. If gcc is not on PATH, set MINGW_BIN
# or pass -Gcc "D:\path\to\gcc.exe".

[CmdletBinding()]
param(
    [string]$Gcc = "",
    [switch]$Test,
    [switch]$Run,
    [ValidatePattern('^[A-Za-z0-9_.-]+[.]exe$')]
    [string]$OutputName = "huffman_studio.exe"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

function Find-Gcc {
    param([string]$Hint)
    if ($Hint -and (Test-Path $Hint)) { return (Resolve-Path $Hint).Path }
    if ($env:MINGW_BIN) {
        $candidate = Join-Path $env:MINGW_BIN "gcc.exe"
        if (Test-Path $candidate) { return $candidate }
    }
    $cmd = Get-Command gcc -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $fallbacks = @(
        "C:\w64devkit\bin\gcc.exe",
        "C:\mingw64\bin\gcc.exe",
        "C:\msys64\mingw64\bin\gcc.exe"
    )
    foreach ($f in $fallbacks) {
        if (Test-Path $f) { return $f }
    }
    throw "gcc not found. Install MinGW-w64, put it on PATH, or pass -Gcc <path>."
}

$gcc = Find-Gcc $Gcc
$bin = Split-Path -Parent $gcc
$windres = Join-Path $bin "windres.exe"
if (-not (Test-Path $windres)) {
    $cmd = Get-Command windres -ErrorAction SilentlyContinue
    if ($cmd) { $windres = $cmd.Source } else { throw "windres not found beside gcc." }
}

New-Item -ItemType Directory -Force build, dist | Out-Null
$cflags = @(
    "-std=c11", "-O2", "-Wall", "-Wextra",
    "-DUNICODE", "-D_UNICODE",
    "-finput-charset=UTF-8", "-fexec-charset=UTF-8"
)

Write-Host "==> compiling C sources" -ForegroundColor Cyan
foreach ($name in @("huffman", "file_io", "ui", "app", "app_tree", "app_ui", "main")) {
    Write-Host "    $name.c"
    & $gcc @cflags -c "src\$name.c" -o "build\$name.o"
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $name.c" }
}

Write-Host "==> compiling resources" -ForegroundColor Cyan
if (-not (Test-Path "src\app.ico")) {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if ($python) { & python tools\make_icon.py } else { throw "src\app.ico missing (run tools\make_icon.py)." }
}
& $windres -I src "src\app.rc" -O coff -o "build\app.res"
if ($LASTEXITCODE -ne 0) { throw "resource compile failed" }

$exe = Join-Path (Join-Path $root "dist") $OutputName
Write-Host "==> linking" -ForegroundColor Cyan
& $gcc -std=c11 -O2 -static -municode -mwindows `
    build\huffman.o build\file_io.o build\ui.o build\app.o build\app_tree.o build\app_ui.o build\main.o `
    build\app.res -o $exe `
    -lgdiplus -lcomdlg32 -lshell32 -lshlwapi -ldwmapi -lole32 -luuid -lcomctl32
if ($LASTEXITCODE -ne 0) { throw "link failed" }

Write-Host ("==> built {0} ({1:N0} bytes)" -f $exe, (Get-Item $exe).Length) -ForegroundColor Green

if ($Test -and -not (Test-Path (Join-Path $root 'tests\test_huffman.c'))) {
    Write-Host "==> tests\ not present in this copy, skipping test targets" -ForegroundColor Yellow
    $Test = $false
}

if ($Test) {
    Write-Host "==> running core tests" -ForegroundColor Cyan
    & $gcc -std=c11 -O2 -Wall -Wextra -I src tests\test_huffman.c src\huffman.c `
        -o build\test_huffman.exe
    if ($LASTEXITCODE -ne 0) { throw "test compile failed" }
    & build\test_huffman.exe
    if ($LASTEXITCODE -ne 0) { throw "tests failed" }

    Write-Host "==> running atomic file tests" -ForegroundColor Cyan
    & $gcc -std=c11 -O2 -Wall -Wextra -DFILE_IO_TEST -I src `
        tests\test_file_io.c src\file_io.c -o build\test_file_io.exe
    if ($LASTEXITCODE -ne 0) { throw "file_io test compile failed" }
    & build\test_file_io.exe
    if ($LASTEXITCODE -ne 0) { throw "file_io tests failed" }

    Write-Host "==> running lazy-load test" -ForegroundColor Cyan
    & $gcc @cflags -c tests\test_app_lazy.c -o build\test_app_lazy.o
    if ($LASTEXITCODE -ne 0) { throw "app lazy test compile failed" }
    & $gcc -std=c11 -O2 -static `
        build\huffman.o build\file_io.o build\ui.o build\app.o build\app_tree.o build\app_ui.o `
        build\test_app_lazy.o -o build\test_app_lazy.exe `
        -lgdiplus -lcomdlg32 -lshell32 -lshlwapi -ldwmapi -lole32 -luuid -lcomctl32
    if ($LASTEXITCODE -ne 0) { throw "app lazy test link failed" }
    & build\test_app_lazy.exe
    if ($LASTEXITCODE -ne 0) { throw "app lazy test failed" }

    Write-Host "==> running background-job test" -ForegroundColor Cyan
    & $gcc @cflags -c tests\test_app_job.c -o build\test_app_job.o
    if ($LASTEXITCODE -ne 0) { throw "app job test compile failed" }
    & $gcc -std=c11 -O2 -static `
        build\huffman.o build\file_io.o build\ui.o build\app.o build\app_tree.o build\app_ui.o `
        build\test_app_job.o -o build\test_app_job.exe `
        -lgdiplus -lcomdlg32 -lshell32 -lshlwapi -ldwmapi -lole32 -luuid -lcomctl32
    if ($LASTEXITCODE -ne 0) { throw "app job test link failed" }
    & build\test_app_job.exe
    if ($LASTEXITCODE -ne 0) { throw "app job test failed" }

    Write-Host "==> running batch-queue test" -ForegroundColor Cyan
    & $gcc @cflags -c tests\test_app_batch.c -o build\test_app_batch.o
    if ($LASTEXITCODE -ne 0) { throw "app batch test compile failed" }
    & $gcc -std=c11 -O2 -static `
        build\huffman.o build\file_io.o build\ui.o build\app.o build\app_tree.o build\app_ui.o `
        build\test_app_batch.o -o build\test_app_batch.exe `
        -lgdiplus -lcomdlg32 -lshell32 -lshlwapi -ldwmapi -lole32 -luuid -lcomctl32
    if ($LASTEXITCODE -ne 0) { throw "app batch test link failed" }
    & build\test_app_batch.exe
    if ($LASTEXITCODE -ne 0) { throw "app batch test failed" }
}

if ($Run) {
    Start-Process -FilePath $exe
}
