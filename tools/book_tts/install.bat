@echo off
chcp 65001 >nul
cd /d "%~dp0"

echo ============================================================
echo  Установка офлайн-конвертера книг в MP3 (Silero TTS v4)
echo ============================================================
echo.

if not exist ".venv\Scripts\python.exe" (
    echo [1/4] Создаю виртуальное окружение .venv...
    py -3 -m venv .venv
    if errorlevel 1 (
        echo ОШИБКА: не найден Python 3 (py -3).
        pause
        exit /b 1
    )
)

echo [2/4] Обновляю pip...
".venv\Scripts\python.exe" -m pip install --upgrade pip

echo [3/4] Устанавливаю PyTorch (CUDA 12.1 для NVIDIA GPU), numpy и imageio-ffmpeg...
".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cu121
if errorlevel 1 (
    echo Не удалось поставить CUDA-сборку, ставлю CPU-версию PyTorch...
    ".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cpu
)
".venv\Scripts\python.exe" -m pip install numpy imageio-ffmpeg

echo [4/4] Скачиваю офлайн-модель Silero v4_ru.pt (~100 МБ)...
if not exist "models" mkdir models
if not exist "models\v4_ru.pt" (
    ".venv\Scripts\python.exe" -c "import urllib.request; urllib.request.urlretrieve('https://models.silero.ai/models/tts/ru/v4_ru.pt', 'models/v4_ru.pt'); print('Модель v4_ru.pt скачана!')"
)

echo.
echo ============================================================
echo  ГОТОВО! Теперь всё работает ОФЛАЙН. Запускайте run.bat
echo ============================================================
pause
