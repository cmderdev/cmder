@echo off

call "%~dp0..\lib\lib_cmder.cmd" "%~dp0..\.."
if errorlevel 1 exit /b 1

if defined cmder_user_bin (
    set CMDER_VSCODE_INIT_ARGS=%cmder_user_bin%\vscode_init_args.cmd
) else (
    set CMDER_VSCODE_INIT_ARGS=%CMDER_ROOT%\bin\vscode_init_args.cmd
)

if not exist "%CMDER_VSCODE_INIT_ARGS%" (
    echo Creating initial "%CMDER_VSCODE_INIT_ARGS%"...
    copy "%CMDER_ROOT%\vendor\bin\vscode_init_args.cmd.default" "%CMDER_VSCODE_INIT_ARGS%"
) else (
    call "%CMDER_VSCODE_INIT_ARGS%"
)

IF [%1] == [] (
    REM -- manually opened console (Ctrl + Shift + `) --
    CALL "%~dp0..\init.cmd"
) ELSE (
    REM -- task --
    CALL cmd %*
    exit
)
