param(
    [string]$BuildDir = "",
    [string]$Config = "Release",
    [string]$OutputDir = "",
    [switch]$Incremental,
    [switch]$SkipBuild,
    [switch]$SkipFetch
)

$ErrorActionPreference = "Stop"

function Find-Cmake {
    $cmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @(
        "C:\Program Files\Microsoft Visual Studio\18\Insiders\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    )
    foreach ($p in $candidates) {
        if (Test-Path $p) { return $p }
    }
    throw "cmake.exe not found; run from a Visual Studio Developer Command Prompt."
}

# Prevent two concurrent runs from deleting/building the same directory
# (caused intermittent MSB8066 / LNK2001 failures).
$mutex = New-Object System.Threading.Mutex($false, "Local\WordLensPackageRelease")
if (-not $mutex.WaitOne(0)) {
    $mutex.Dispose()
    throw "Another package_release.ps1 is running; wait for it to finish."
}

try {
    $root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
    # Keep build outputs inside the project when the project path is pure ASCII
    # (build-release\ is ignored by .gitignore). If the project itself is moved to a
    # non-ASCII path, fall back to %LOCALAPPDATA% because MSVC link.exe fails with
    # LNK1201 when writing PDBs under non-ASCII paths.
    # Unique timestamp+PID directory avoids stale obj/lib and never deletes anything.
    if (-not $BuildDir) {
        $stamp = (Get-Date -Format "yyyyMMdd_HHmmss") + "_" + $PID
        $name = "release_" + $stamp
        if ($root -cmatch '^[\x00-\x7F]*$') {
            $BuildDir = Join-Path $root ("build-release\" + $name)
        } else {
            $BuildDir = Join-Path $env:LOCALAPPDATA ("WordLensBuild\" + $name)
        }
    }
    if (-not $OutputDir) { $OutputDir = Join-Path $root "dist" }

    if (-not $SkipFetch) {
        & (Join-Path $PSScriptRoot "fetch_dict.ps1")
        if ($LASTEXITCODE -and $LASTEXITCODE -ne 0) { throw "fetch_dict failed" }
    }

    if (-not $SkipBuild) {
        # Prefer the x64 cl.exe directory so x86 nmake.exe never leaks into PATH.
        $cl = Get-Command cl.exe -ErrorAction SilentlyContinue
        if ($cl) { $env:PATH = (Split-Path $cl.Source) + ";" + $env:PATH }
        $CMAKE = Find-Cmake
        $CTEST = Join-Path (Split-Path $CMAKE) "ctest.exe"

        # cl.exe exit code 5 (ERROR_ACCESS_DENIED) can happen transiently when
        # antivirus / Windows Search Indexer locks freshly created files.
        # Build serially (/m:1) and retry with a fresh directory (never delete anything).
        $defaultBuildDir = -not $PSBoundParameters.ContainsKey('BuildDir')
        $maxAttempts = 3
        for ($attempt = 1; $attempt -le $maxAttempts; $attempt++) {
            if ($attempt -gt 1) {
                Start-Sleep -Seconds 2
                if ($defaultBuildDir) {
                    $stamp = (Get-Date -Format "yyyyMMdd_HHmmss") + "_" + $PID + "_r" + $attempt
                    $name = "release_" + $stamp
                    if ($root -cmatch '^[\x00-\x7F]*$') {
                        $BuildDir = Join-Path $root ("build-release\" + $name)
                    } else {
                        $BuildDir = Join-Path $env:LOCALAPPDATA ("WordLensBuild\" + $name)
                    }
                }
                Write-Output "[package] retry $attempt/$maxAttempts with fresh build dir: $BuildDir"
            }
            $cache = Join-Path $BuildDir "CMakeCache.txt"
            if (-not (Test-Path $cache)) {
                # Auto-select the newest installed Visual Studio generator.
                # CMAKE_SUPPRESS_REGENERATION disables ZERO_CHECK re-generation during build.
                & $CMAKE -S $root -B $BuildDir -A x64 "-DCMAKE_SUPPRESS_REGENERATION=ON"
                if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
            }
            & $CMAKE --build $BuildDir --config $Config -- /m:1
            if ($LASTEXITCODE -ne 0) {
                if ($attempt -lt $maxAttempts) { continue }
                throw "CMake build failed after $maxAttempts attempts. If cl.exe exit code 5 persists, add this project folder to Windows Security exclusions and retry."
            }
            & $CTEST --test-dir $BuildDir -C $Config --output-on-failure
            if ($LASTEXITCODE -ne 0) { throw "Unit tests failed" }
            break
        }
    }

    # Visual Studio multi-config uses <BuildDir>/<Config>/, NMake single-config uses <BuildDir>/
    $exe = @((Join-Path $BuildDir "$Config\WordLens.exe"), (Join-Path $BuildDir "WordLens.exe")) |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    $probe = @((Join-Path $BuildDir "$Config\ime_probe.exe"), (Join-Path $BuildDir "ime_probe.exe")) |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $exe) { throw "WordLens.exe not found in $BuildDir; build $Config first" }

    $stage = Join-Path $OutputDir "WordLens-Windows-x64"
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    Copy-Item $exe (Join-Path $stage "WordLens.exe") -Force
    if ($probe) { Copy-Item $probe (Join-Path $stage "ime_probe.exe") -Force }

    New-Item -ItemType Directory -Force -Path (Join-Path $stage "dict") | Out-Null
    foreach ($f in @("cedict.txt", "ecdict.csv", "NOTICE.md", "ECDICT-NOTICE.md")) {
        $src = Join-Path $root "dict\$f"
        if (-not (Test-Path $src)) { throw "Missing dictionary file: $src" }
        Copy-Item $src (Join-Path $stage "dict\$f") -Force
    }
    foreach ($f in @("LICENSE", "README.md")) {
        $src = Join-Path $root $f
        if (Test-Path $src) { Copy-Item $src (Join-Path $stage $f) -Force }
    }
    # Keep this script ASCII-only for Windows PowerShell 5.1; build the Chinese file name from code points.
    $guide = Join-Path $root "packaging\README-START.txt"
    if (Test-Path $guide) {
        $cnName = ([char]0x4F7F + [char]0x7528 + [char]0x8BF4 + [char]0x660E + ".txt")
        Copy-Item $guide (Join-Path $stage $cnName) -Force
    }

    $zip = Join-Path $OutputDir "WordLens-Windows-x64.zip"
    Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
    $mb = [math]::Round((Get-Item $zip).Length / 1MB, 2)
    Write-Output "[package] $zip ($mb MB)"
} finally {
    $mutex.ReleaseMutex()
    $mutex.Dispose()
}
