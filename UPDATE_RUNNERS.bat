@echo off
rem UPDATE_RUNNERS.bat: builds every port in .local\ports again with the current runner (runtime\host), keeping each
rem port's settings, save states, saves and cheats; the romset is not recompiled. Drop port folders on it to
rem build only those. "nopause" as an argument: no pause at the end.
setlocal
set "WAIT=1"
set "PORTS="
:args
if "%~1"=="" goto run
if /i "%~1"=="nopause" set "WAIT=0"
if /i not "%~1"=="nopause" set PORTS=%PORTS% "%~f1"
shift /1
goto args
:run
where python >nul 2>nul
if errorlevel 1 goto nopython
python "%~dp0tools\update_runners.py" %PORTS%
set "RC=%ERRORLEVEL%"
if "%WAIT%"=="1" pause
exit /b %RC%
:nopython
echo Python 3 was not found on PATH.
if "%WAIT%"=="1" pause
exit /b 1
