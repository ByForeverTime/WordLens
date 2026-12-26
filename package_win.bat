@echo off
setlocal
cd /d "%~dp0"
rem One-click release packaging: delegates to tools\package_release.ps1
rem Extra arguments are forwarded, e.g. package_win.bat -SkipFetch
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\package_release.ps1" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
  echo [wordlens] Package failed, exit code %RC%.
  if not defined BUILD_NO_PAUSE pause
  exit /b %RC%
)
echo [wordlens] Package ready: dist\WordLens-Windows-x64.zip
if not defined BUILD_NO_PAUSE pause
exit /b 0
