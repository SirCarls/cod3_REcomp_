:; echo "setup.bat is for Windows. On Linux, run:  sh setup.sh" ; exit 1 #
@echo off
rem COD_3_WAW Setup tool - Windows bootstrap (also runs under Wine).
rem Makes sure a 64-bit Python 3 (3.9+, with Tkinter) is there, then starts the tool.
rem Arguments are passed through, e.g.  setup.bat doctor
rem With --yes among them nothing is asked and nothing waits for a key.
rem The first line stops a Linux shell that is handed this file by mistake:
rem cmd reads it as a label and skips it.
rem Python is only downloaded with your approval, and unpacked into this project folder
rem (work\tools\python), like everything else the tool needs. Nothing is installed.
rem No parenthesized blocks below: a ")" in a folder name would end them early.
setlocal
cd /d "%~dp0"
for %%I in ("%~dp0..") do set "PROJECT=%%~fI"
set "TOOLS=%PROJECT%\work\tools"
set "PYDIR=%TOOLS%\python"
set "SYSTEM=%SystemRoot%\System32"

rem Started from inside a zip in File Explorer: Windows copied only this file
rem to a temporary folder, without the rest of the tool.
if not exist "%~dp0cod3_waw_setup.py" goto not_extracted

set "ASK=1"
:next_argument
if "%~1"=="" goto arguments_read
if /i "%~1"=="--yes" set "ASK="
rem /1: the arguments move up, this file's own name (%%~dp0) stays.
shift /1
goto next_argument
:arguments_read

rem Wine creates this key in every prefix; Windows never has it.
set C3W_WINE=
reg query "HKCU\Software\Wine" >nul 2>&1 && set C3W_WINE=1
if defined C3W_WINE echo Running under Wine.

rem Windows 11's Smart App Control stops every program without a known signature: the compiler, and the
rem games it makes on this PC. The value is 1 when it is on (0: off, 2: it only watches).
reg query "HKLM\SYSTEM\CurrentControlSet\Control\CI\Policy" /v VerifiedAndReputablePolicyState 2>nul | "%SYSTEM%\find.exe" "0x1" >nul
if "%ERRORLEVEL%"=="0" goto smart_app_control
:find_python

rem A usable Python: 3.9 or newer, 64-bit (a 32-bit one can't start every
rem build tool), with Tkinter (the window).
set "CHECK=import sys, tkinter; sys.exit(sys.version_info < (3, 9) or sys.maxsize < 2**32)"
rem Each try is judged by ERRORLEVEL on its own line, never by "&&": Wine's cmd runs "&&" even after
rem a command it can't find (9009), so a bare prefix "found" py -3 and failed. [setup-layout] 2026-12-01
rem And by its value, not by "if errorlevel 1": a program that can't start leaves a negative number.
set PY=
if not exist "%PYDIR%\python.exe" goto try_py
"%PYDIR%\python.exe" -c "%CHECK%" >nul 2>&1
if "%ERRORLEVEL%"=="0" set PY="%PYDIR%\python.exe"
:try_py
if defined PY goto run
py -3 -c "%CHECK%" >nul 2>&1
if "%ERRORLEVEL%"=="0" set PY=py -3
if defined PY goto run
python -c "%CHECK%" >nul 2>&1
if "%ERRORLEVEL%"=="0" set PY=python
if defined PY goto run

rem Python 3.12 as a plain folder (python-build-standalone: Python's own source, built to run from any folder).
set "PYARCHIVE=cpython-3.12.16+20261215-x86_64-pc-windows-msvc-install_only_stripped.tar.gz"
set "PYURL=https://github.com/astral-sh/python-build-standalone/releases/download/20261215/%PYARCHIVE%"
set "PYSHA256=51ce1061f62891598a63d3adefd55d4e6381ac82f2d2dbc7fe352511789831da"
if defined C3W_WINE goto wine_python
if not exist "%SYSTEM%\curl.exe" goto old_windows
if not exist "%SYSTEM%\tar.exe" goto old_windows

echo.
echo Python 3.12 is needed to run the setup tool. With your approval it is
echo downloaded (22 MB) from
echo   https://github.com/astral-sh/python-build-standalone
echo checked, and unpacked into
echo   "%PYDIR%"
echo in this project folder. Nothing is installed; deleting the folder removes it.
if not defined ASK goto get_python
set "ANSWER="
set /p "ANSWER=Download Python 3.12 and unpack it there? [y/N] "
if /i "%ANSWER%"=="y" goto get_python
if /i "%ANSWER%"=="yes" goto get_python
echo Nothing was downloaded.
goto stop

:get_python
if not exist "%TOOLS%\downloads" mkdir "%TOOLS%\downloads"
set "ARCHIVE=%TOOLS%\downloads\%PYARCHIVE%"
"%SYSTEM%\curl.exe" --fail --location --retry 3 --output "%ARCHIVE%" "%PYURL%"
if not "%ERRORLEVEL%"=="0" goto download_failed
"%SYSTEM%\certutil.exe" -hashfile "%ARCHIVE%" SHA256 | "%SYSTEM%\find.exe" /i "%PYSHA256%" >nul
if not "%ERRORLEVEL%"=="0" goto wrong_file
echo Unpacking it...
"%SYSTEM%\tar.exe" -xf "%ARCHIVE%" -C "%TOOLS%"
if not "%ERRORLEVEL%"=="0" goto unpack_failed
del "%ARCHIVE%"
"%PYDIR%\python.exe" -c "%CHECK%" >nul 2>&1
if not "%ERRORLEVEL%"=="0" goto python_broken
set PY="%PYDIR%\python.exe"
goto run

:download_failed
echo.
echo The download didn't work. Check the internet connection and run setup.bat again.
goto by_hand

:wrong_file
del "%ARCHIVE%"
echo.
echo The downloaded file isn't the expected one (its SHA-256 differs), so it was deleted.
echo Something between this PC and GitHub changed it, or the download was cut off. Run setup.bat again.
goto by_hand

:unpack_failed
echo.
echo Unpacking into "%PYDIR%" didn't work. Is the disk full, or the folder's path very long?
echo A short plain path such as C:\Games\COD3 always works.
goto stop

:python_broken
echo.
echo The Python in "%PYDIR%" doesn't start. An antivirus may have taken a file out of it:
echo look in its quarantine, then run setup.bat again.
goto by_hand

:old_windows
echo This Windows has no curl.exe and tar.exe (they came with Windows 10, version 1803).

:by_hand
echo A Python you install yourself works too: the 64-bit one from https://www.python.org/downloads/windows/
echo ^(leave "tcl/tk and IDLE" ticked^), then run setup.bat again.
goto stop

:smart_app_control
echo.
echo Smart App Control is on. It stops every program that has no known signature. The game made here
echo is compiled on this PC, so it has none, and Windows would refuse to start it.
echo It can be turned off in Windows Security, App and browser control, Smart App Control settings.
echo There is no exception for single programs, and a Windows 11 without the updates of spring 2026
echo can't turn it on again without a reset of the PC, so this is your choice to make.
echo Nothing was changed or downloaded.
if not defined ASK goto stop
set "ANSWER="
set /p "ANSWER=Start the setup tool anyway? [y/N] "
if /i "%ANSWER%"=="y" goto find_python
if /i "%ANSWER%"=="yes" goto find_python
goto stop

:not_extracted
echo The setup tool's files aren't next to this setup.bat ("%~dp0").
echo If you opened the downloaded zip in File Explorer, extract it first: right-click the
echo zip, Extract All, then run setup.bat in the extracted folder.
pause
exit /b 1

:wine_python
echo Python for Windows is not in this Wine prefix. Download
echo   %PYURL%
echo and unpack it on Linux:  tar -xf %PYARCHIVE% -C work/tools
echo then run setup.bat again.
echo Tip: on Linux, "sh setup.sh" makes the same Windows version, faster than Wine.
goto stop

:stop
if defined ASK pause
exit /b 1

:run
if not defined ASK goto run_unattended
rem Keep the start and the end on this one line (and on the one below): an update may replace this
rem file while the tool runs, and cmd reads a batch file line by line as it goes.
%PY% "%~dp0cod3_waw_setup.py" %* || pause & exit /b
:run_unattended
rem Whoever started this waits for a number: 0 when it worked, 1 when it didn't (a crash is negative).
%PY% "%~dp0cod3_waw_setup.py" %* & (if errorlevel 1 exit /b 1) & (if not errorlevel 0 exit /b 1) & exit /b 0
