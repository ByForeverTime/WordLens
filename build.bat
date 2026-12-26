@echo off
setlocal
rem Build into an ASCII temp dir: MSVC link.exe fails to write PDBs under non-ASCII paths (LNK1201).
set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
  echo [cijing] vcvars64.bat not found at default VS Insiders path.
  echo [cijing] Please run from a Visual Studio Developer Command Prompt instead.
  exit /b 1
)
set "BUILD_DIR=%TEMP%\cijing_build"
call "%VCVARS%" >nul
rem "%~dp0" ends with a backslash which escapes the closing quote; append "." to avoid it
cmake -S "%~dp0." -B "%BUILD_DIR%" -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build "%BUILD_DIR%" || exit /b 1
ctest --test-dir "%BUILD_DIR%" --output-on-failure || exit /b 1
echo [cijing] Build output: %BUILD_DIR%\cijing_tests.exe
endlocal
