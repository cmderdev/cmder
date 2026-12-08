@echo off
setlocal
set "cmderLauncherDelayed="
if "!"=="" set "cmderLauncherDelayed=1"
setlocal DisableDelayedExpansion
if "%~1"=="" exit /b 1
set "cmderLauncherRoot=%~f1"

for /f "usebackq delims=" %%P in (`""%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0lib_cmder.ps1""`) do (
    endlocal
    endlocal
    set "CMDER_ROOT=%cmderLauncherRoot%"
    set "PATH=%%P"
    exit /b 0
)
echo [Cmder] Could not initialize the installation PATH. 1>&2
exit /b 1
