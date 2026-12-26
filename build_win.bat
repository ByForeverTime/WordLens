@echo off
setlocal
rem Self-contained MSVC + Windows SDK environment (no vcvars64.bat / reg.exe dependency).
rem Build outputs go to .\build inside this repository (ignored by .gitignore).
rem Set BUILD_DIR before running to override the output directory.
set "VS="
for %%P in (
  "C:\Program Files\Microsoft Visual Studio\2022\Community"
  "C:\Program Files\Microsoft Visual Studio\2022\Professional"
  "C:\Program Files\Microsoft Visual Studio\2022\Enterprise"
  "C:\Program Files\Microsoft Visual Studio\2022\BuildTools"
  "C:\Program Files\Microsoft Visual Studio\18\Insiders"
  "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
) do (
  if not defined VS if exist "%%~P\VC\Tools\MSVC" set "VS=%%~P"
)
set "SDK=C:\Program Files (x86)\Windows Kits\10"
if not defined VS (
  echo [wordlens] MSVC toolset not found. Install Visual Studio 2022/2026 with the C++ workload, or run from a Developer Command Prompt.
  exit /b 1
)
set "VCROOT="
for /d %%V in ("%VS%\VC\Tools\MSVC\*") do set "VCROOT=%%V"
set "SDKVER="
for /d %%S in ("%SDK%\Include\*") do set "SDKVER=%%~nxS"
if not defined VCROOT (echo [wordlens] MSVC version dir not found & exit /b 1)
if not defined SDKVER (echo [wordlens] Windows SDK version dir not found & exit /b 1)

set "INCLUDE=%VCROOT%\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\winrt"
set "LIB=%VCROOT%\lib\x64;%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VCROOT%\bin\Hostx64\x64;%SDK%\bin\%SDKVER%\x64;%PATH%"
set "CMAKE_MT=%SDK%\bin\%SDKVER%\x64\mt.exe"
if not defined BUILD_DIR set "BUILD_DIR=%~dp0build"

rem "%~dp0" ends with a backslash which escapes the closing quote; append "." to avoid it
cmake -S "%~dp0." -B "%BUILD_DIR%" -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release || goto :failed
cmake --build "%BUILD_DIR%" || goto :failed
ctest --test-dir "%BUILD_DIR%" --output-on-failure || goto :failed
echo [wordlens] outputs in %BUILD_DIR%
if not defined BUILD_NO_PAUSE pause
exit /b 0

:failed
echo [wordlens] Build failed.
if not defined BUILD_NO_PAUSE pause
exit /b 1
