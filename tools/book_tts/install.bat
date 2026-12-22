@echo off
chcp 65001 >nul
cd /d "%~dp0"

echo ============================================================
echo  Установка конвертера книг в MP3 (Silero + RUAccent / Edge)
echo ============================================================
echo.

if exist ".venv\Scripts\python.exe" goto :venv_ok
echo [1/5] Создаю виртуальное окружение .venv...
py -3 -m venv .venv
if errorlevel 1 goto :no_python
goto :venv_ok

:no_python
echo ОШИБКА: не найден Python 3.
pause
exit /b 1

:venv_ok
echo [2/5] Обновляю pip...
".venv\Scripts\python.exe" -m pip install --upgrade pip
if errorlevel 1 goto :pip_err

echo [3/5] Устанавливаю PyTorch CUDA 12.1 для NVIDIA GPU...
".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cu121
if not errorlevel 1 goto :torch_ok
echo Не удалось поставить CUDA-сборку, ставлю CPU-версию PyTorch...
".venv\Scripts\python.exe" -m pip install torch --index-url https://download.pytorch.org/whl/cpu
if errorlevel 1 goto :pip_err

:torch_ok
echo Устанавливаю numpy, imageio-ffmpeg, ruaccent и edge-tts...
".venv\Scripts\python.exe" -m pip install numpy imageio-ffmpeg ruaccent edge-tts
if errorlevel 1 goto :pip_err

echo [4/5] Скачиваю офлайн-модель Silero v4_ru.pt (~100 МБ)...
if not exist "models" mkdir models
if exist "models\v4_ru.pt" goto :silero_ok
".venv\Scripts\python.exe" -c "import urllib.request; urllib.request.urlretrieve('https://models.silero.ai/models/tts/ru/v4_ru.pt', 'models/v4_ru.pt'); print('Модель v4_ru.pt скачана!')"
if errorlevel 1 goto :model_err

:silero_ok
echo [5/5] Скачиваю офлайн-модель ударений RUAccent (turbo3.1)...
".venv\Scripts\python.exe" -c "from ruaccent import RUAccent; a = RUAccent(); a.load(omograph_model_size='turbo3.1', use_dictionary=True, workdir='models/ruaccent'); print('RUAccent готов!')"
if errorlevel 1 goto :model_err

echo.
echo ============================================================
echo  ГОТОВО! Silero + RUAccent работают ОФЛАЙН. Запускайте run.bat
echo ============================================================
pause
exit /b 0

:pip_err
echo ОШИБКА при установке пакетов Python. Проверьте интернет.
pause
exit /b 1

:model_err
echo ОШИБКА при скачивании моделей. Проверьте интернет.
pause
exit /b 1
