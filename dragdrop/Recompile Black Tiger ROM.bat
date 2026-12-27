@echo off
rem Drop blktiger.zip on this file (several at once work too). The game is made in .local\ports.
rem From a terminal, set RECOMP_NOPAUSE=1 first and it does not wait for a key at the end.
rem License: GPL-3.0-or-later (written for these projects, 2026-12-26).
setlocal DisableDelayedExpansion
title Black Tiger recompiler
set "PYTHON=python"
python -c "import sys; sys.exit(sys.version_info < (3, 12))" >nul 2>nul && goto start
set "PYTHON=py -3"
py -3 -c "import sys; sys.exit(sys.version_info < (3, 12))" >nul 2>nul && goto start
echo Python 3.12 or newer is needed: https://www.python.org/downloads/
echo Tick "Add python.exe to PATH" when installing it, then try again.
set "RESULT=1"
goto finish
:start
%PYTHON% "%~dp0blktiger_dragdrop.py" %*
set "RESULT=%ERRORLEVEL%"
:finish
if not defined RECOMP_NOPAUSE pause
exit /b %RESULT%
