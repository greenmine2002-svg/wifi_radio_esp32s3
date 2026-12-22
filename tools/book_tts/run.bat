@echo off
chcp 65001 >nul
cd /d "%~dp0"

if exist "python\python.exe" goto :run_portable
if exist ".venv\Scripts\python.exe" goto :run_venv
echo Сначала выполните установку: запустите install.bat
pause
exit /b 1

:run_portable
"python\python.exe" book_tts.py
pause
exit /b 0

:run_venv
".venv\Scripts\python.exe" book_tts.py
pause
exit /b 0
