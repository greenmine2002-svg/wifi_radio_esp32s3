@echo off
chcp 65001 >nul
cd /d "%~dp0"

if exist ".venv\Scripts\python.exe" goto :start
echo Сначала выполните установку: запустите install.bat
pause
exit /b 1

:start
".venv\Scripts\python.exe" book_tts.py
pause
