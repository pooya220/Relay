@echo off
cd /d "%~dp0"
py -m pip install -r requirements.txt pyinstaller
if errorlevel 1 exit /b 1
py -m PyInstaller --noconfirm --clean --onefile --windowed --name Maxa_Service_Studio app.py
echo EXE is in dist\Maxa_Service_Studio.exe
pause