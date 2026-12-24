:; echo "setup.bat is for Windows. On Linux, run:  sh setup.sh" ; exit 1 #
@echo off
rem Starts the COD_3_WAW setup tool (Windows; also runs under Wine). What is missing is
rem downloaded into this folder (Python here; compilers and libraries when you press Build).
if not exist "%~dp0COD_3_WAW_Setup-tool\setup.bat" goto not_extracted
rem One line: an update may replace this file while the tool runs (cmd reads it as it goes).
rem The number at the end is the tool's: 0 when it worked, 1 when it didn't. (An exit without a number
rem would hand it on in Windows too, but is always 0 in Wine.)
call "%~dp0COD_3_WAW_Setup-tool\setup.bat" %* & (if errorlevel 1 exit /b 1) & (if not errorlevel 0 exit /b 1) & exit /b 0

:not_extracted
rem Started from inside a zip in File Explorer: Windows copied only this file.
echo The setup tool's files aren't next to this setup.bat ("%~dp0").
echo If you opened the downloaded zip in File Explorer, extract it first: right-click the
echo zip, Extract All, then run setup.bat in the extracted folder.
pause
exit /b 1
