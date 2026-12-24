@echo off
setlocal
set SCRIPT_DIR=%~dp0
for %%I in ("%SCRIPT_DIR%..") do set TOOLS_DIR=%%~fI
set PYTHONPATH=%TOOLS_DIR%;%PYTHONPATH%
python -m cod3_modtools %*
