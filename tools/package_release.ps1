param(
    [string]$BuildDir = "",
    [string]$Config = "Release",
    [string]$OutputDir = "",
    [switch]$SkipBuild,
    [switch]$SkipFetch
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (-not $BuildDir) { $BuildDir = Join-Path $env:TEMP "wordlens_release_build" }
if (-not $OutputDir) { $OutputDir = Join-Path $root "dist" }

if (-not $SkipFetch) {
    & (Join-Path $PSScriptRoot "fetch_dict.ps1")
    if ($LASTEXITCODE -and $LASTEXITCODE -ne 0) { throw "fetch_dict failed" }
}

if (-not $SkipBuild) {
    $cache = Join-Path $BuildDir "CMakeCache.txt"
    if (-not (Test-Path $cache)) {
        cmake -S $root -B $BuildDir -G "Visual Studio 17 2022" -A x64
        if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    }
    cmake --build $BuildDir --config $Config --parallel
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }
    ctest --test-dir $BuildDir -C $Config --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Unit tests failed" }
}

# Visual Studio multi-config uses <BuildDir>/<Config>/, NMake single-config uses <BuildDir>/
$exe = @((Join-Path $BuildDir "$Config\WordLens.exe"), (Join-Path $BuildDir "WordLens.exe")) |
    Where-Object { Test-Path $_ } | Select-Object -First 1
$probe = @((Join-Path $BuildDir "$Config\ime_probe.exe"), (Join-Path $BuildDir "ime_probe.exe")) |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $exe) { throw "WordLens.exe not found in $BuildDir; build $Config first" }

$stage = Join-Path $OutputDir "WordLens-Windows-x64"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item $exe (Join-Path $stage "WordLens.exe")
if ($probe) { Copy-Item $probe (Join-Path $stage "ime_probe.exe") }

New-Item -ItemType Directory -Force -Path (Join-Path $stage "dict") | Out-Null
foreach ($f in @("cedict.txt", "ecdict.csv", "NOTICE.md", "ECDICT-NOTICE.md")) {
    $src = Join-Path $root "dict\$f"
    if (-not (Test-Path $src)) { throw "Missing dictionary file: $src" }
    Copy-Item $src (Join-Path $stage "dict\$f")
}
foreach ($f in @("LICENSE", "README.md")) {
    $src = Join-Path $root $f
    if (Test-Path $src) { Copy-Item $src (Join-Path $stage $f) }
}
# Keep this script ASCII-only for Windows PowerShell 5.1; build the Chinese file name from code points.
$guide = Join-Path $root "packaging\README-START.txt"
if (Test-Path $guide) {
    $cnName = ([char]0x4F7F + [char]0x7528 + [char]0x8BF4 + [char]0x660E + ".txt")
    Copy-Item $guide (Join-Path $stage $cnName)
}

$zip = Join-Path $OutputDir "WordLens-Windows-x64.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
$mb = [math]::Round((Get-Item $zip).Length / 1MB, 2)
Write-Output "[package] $zip ($mb MB)"
