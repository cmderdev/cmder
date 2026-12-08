@echo off

call "%~dp0..\lib\lib_cmder.cmd" "%~dp0..\.."
if errorlevel 1 exit /b 1

if "%cmder_init%" == "1" (
    "%CMDER_ROOT%\vendor\clink\clink.bat" inject -q --profile "%CMDER_ROOT%\config" --scripts "%CMDER_ROOT%\vendor"
) else (
    set cmder_init=1
)

pushd "%CMDER_ROOT%"
call "%CMDER_ROOT%\vendor\init.cmd" /f %*
popd
