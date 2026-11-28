@echo off
setlocal
python "%~dp0demo.py" %*
if errorlevel 1 pause
