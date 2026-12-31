@echo off
chcp 65001 >nul
cd /d "%~dp0"

set "PY="
if exist "..\book_tts\.venv\Scripts\python.exe" set "PY=..\book_tts\.venv\Scripts\python.exe"
if not defined PY if exist "..\book_tts\python\python.exe" set "PY=..\book_tts\python\python.exe"
if not defined PY (
    where python >nul 2>&1
    if %errorlevel%==0 set "PY=python"
)

if not defined PY (
    echo [ERROR] Python not found! Install Python 3.10+ or run tools\book_tts\install.bat first.
    pause
    exit /b 1
)

"%PY%" video_conv.py
if %errorlevel% neq 0 pause
