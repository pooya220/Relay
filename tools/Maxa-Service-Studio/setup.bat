@echo off
cd /d "%~dp0"
py -m pip install -r requirements.txt
if errorlevel 1 (echo Setup failed; install Python 3 and try again.&pause&exit /b 1)
echo Dependencies installed.
pause