@echo off
chcp 65001 >nul
cd /d "%~dp0"

echo ============================================================
echo  Установка офлайн-конвертера книг в MP3 (Silero TTS v4)
echo ============================================================
echo.

if exist ".venv\Scripts\python.exe" goto :venv_ok
echo [1/4] Создаю виртуальное окружение .venv...
py -3 -m venv .venv
if errorlevel 1 goto :no_python
goto :venv_ok

:no_python
echo ОШИБКА: не найден Python 3.
pause
exit /b 1

:venv_ok
echo [2/4] Обновляю pip...
".venv\Scripts\python.exe" -m pip install --upgrade pip
if errorlevel 1 goto :pip_err

echo [3/4] Устанавливаю PyTorch CUDA 12.1 для NVIDIA GPU...
".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cu121
if not errorlevel 1 goto :torch_ok
echo Не удалось поставить CUDA-сборку, ставлю CPU-версию PyTorch...
".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cpu
if errorlevel 1 goto :pip_err

:torch_ok
echo Устанавливаю numpy и imageio-ffmpeg...
".venv\Scripts\python.exe" -m pip install numpy imageio-ffmpeg
if errorlevel 1 goto :pip_err

echo [4/4] Скачиваю офлайн-модель Silero v4_ru.pt (~100 МБ)...
if not exist "models" mkdir models
if exist "models\v4_ru.pt" goto :model_ok
".venv\Scripts\python.exe" -c "import urllib.request; urllib.request.urlretrieve('https://models.silero.ai/models/tts/ru/v4_ru.pt', 'models/v4_ru.pt'); print('Модель v4_ru.pt скачана!')"
if errorlevel 1 goto :model_err

:model_ok
echo.
echo ============================================================
echo  ГОТОВО! Теперь всё работает ОФЛАЙН. Запускайте run.bat
echo ============================================================
pause
exit /b 0

:pip_err
echo ОШИБКА при установке пакетов Python. Проверьте интернет.
pause
exit /b 1

:model_err
echo ОШИБКА при скачивании модели v4_ru.pt. Проверьте интернет.
pause
exit /b 1
