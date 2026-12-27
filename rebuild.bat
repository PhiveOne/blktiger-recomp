@echo off
rem Incremental rebuild of every port in .local\ports after an edit to runtime\ (board model, CPU run loops or host).
rem CMake compiles runtime\ and runtime\host\ straight from this folder, so only what changed is recompiled.
rem The generated sources are not regenerated: after a change to recompiler\ (code generation, bt_game.h, DIPs,
rem inputs, board.pack), recompile the romset instead (dragdrop\Recompile Black Tiger ROM.bat).
rem Save states: an edit to runtime\host\ keeps them loadable. An edit to runtime\ changes their key only at the next
rem recompile; until then a state whose board layout changed size is refused when loaded.
setlocal EnableDelayedExpansion
cd /d "%~dp0"
set "REBUILD_ARG=%~1"
where cmake >nul 2>nul
if errorlevel 1 (
    echo CMake was not found on PATH.
    goto end_fail
)
set FAILED=0
set COUNT=0
for /d %%P in (".local\ports\*") do (
    if exist "%%P\b\build.ninja" (
        set /a COUNT+=1
        echo [%%~nxP]
        cmake --build "%%P\b" --config Release --target BlktigerPort
        if errorlevel 1 (
            echo   FAILED: %%~nxP
            set FAILED=1
        ) else (
            if exist "%%P\src\board.pack" copy /y "%%P\src\board.pack" "%%P\b\Release\board.pack" >nul
        )
    )
)
echo.
if "%COUNT%"=="0" echo No built ports in .local\ports yet: recompile blktiger.zip first.
if "%FAILED%"=="1" (
    echo FAILED: see the compiler output above.
    echo "cannot open output file ... Permission denied" means the game is still running: close it and run this again.
    goto end_fail
)
echo OK: rebuild complete.
call :maybe_pause
exit /b 0

:end_fail
call :maybe_pause
exit /b 1

rem Keep the window open when the script was started on its own (double-clicked); "rebuild.bat nopause" never waits.
:maybe_pause
if /i "%REBUILD_ARG%"=="nopause" exit /b 0
echo %CMDCMDLINE% | find /i "%~nx0" >nul && pause
exit /b 0
