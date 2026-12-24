@echo off
chcp 65001 >nul
cd /d "%~dp0"

echo ============================================================
echo  Установка конвертера книг в MP3 (Silero + RUAccent / Edge)
echo  Python в системе НЕ требуется (всё ставится в эту папку)
echo ============================================================
echo.

set "PY_EXE="
if exist "python\python.exe" set "PY_EXE=python\python.exe"
if not defined PY_EXE if exist ".venv\Scripts\python.exe" set "PY_EXE=.venv\Scripts\python.exe"
if defined PY_EXE goto :py_ok

echo [1/5] Скачиваю портативный Python 3.12 (11 МБ) в папку python\...
if not exist "python" mkdir python
powershell -NoProfile -ExecutionPolicy Bypass -Command "Invoke-WebRequest -UseBasicParsing -Uri 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip' -OutFile 'python\py_embed.zip'; Expand-Archive -Force -Path 'python\py_embed.zip' -DestinationPath 'python'; Remove-Item -Force 'python\py_embed.zip'; $pth = Get-Content 'python\python312._pth'; $pth = $pth -replace '^#import site', 'import site'; if ($pth -notcontains '..') { $pth += '..' }; Set-Content -Path 'python\python312._pth' -Value $pth -Encoding ASCII"
if not exist "python\python.exe" goto :py_err
set "PY_EXE=python\python.exe"

:py_ok
echo [2/5] Проверяю pip...
"%PY_EXE%" -m pip --version >nul 2>&1
if not errorlevel 1 goto :pip_ok
echo Скачиваю и устанавливаю pip...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Invoke-WebRequest -UseBasicParsing -Uri 'https://bootstrap.pypa.io/get-pip.py' -OutFile 'python\get-pip.py'"
if not exist "python\get-pip.py" goto :pip_err
"%PY_EXE%" "python\get-pip.py" --no-warn-script-location
if errorlevel 1 goto :pip_err
del /q "python\get-pip.py" >nul 2>&1

:pip_ok
echo [3/5] Устанавливаю PyTorch и библиотеки...
nvidia-smi >nul 2>&1
if errorlevel 1 goto :install_cpu
echo Обнаружена видеокарта NVIDIA — ставлю PyTorch CUDA 12.1...
"%PY_EXE%" -m pip install --no-warn-script-location torch --index-url https://download.pytorch.org/whl/cu121
if not errorlevel 1 goto :torch_ok
echo Не удалось поставить CUDA-сборку, перехожу на CPU-версию...

:install_cpu
echo Ставлю лёгкую CPU-версию PyTorch (~200 МБ)...
"%PY_EXE%" -m pip install --no-warn-script-location torch --index-url https://download.pytorch.org/whl/cpu
if errorlevel 1 goto :pip_err

:torch_ok
echo Устанавливаю numpy, imageio-ffmpeg, ruaccent и edge-tts...
"%PY_EXE%" -m pip install --no-warn-script-location numpy scipy imageio-ffmpeg ruaccent edge-tts
if errorlevel 1 goto :pip_err

echo [4/5] Проверяю офлайн-модель Silero v5_6_ru.pt (~148 МБ)...
if not exist "models" mkdir models
if exist "models\v5_6_ru.pt" goto :silero_ok
"%PY_EXE%" -c "import urllib.request; urllib.request.urlretrieve('https://models.silero.ai/models/tts/ru/v5_6_ru.pt', 'models/v5_6_ru.pt'); print('Модель v5_6_ru.pt скачана!')"
if errorlevel 1 goto :model_err

:silero_ok
echo [5/5] Проверяю офлайн-модель ударений RUAccent (turbo3.1)...
"%PY_EXE%" -c "from ruaccent import RUAccent; a = RUAccent(); a.load(omograph_model_size='turbo3.1', use_dictionary=True, workdir='models/ruaccent'); print('RUAccent готов!')"
if errorlevel 1 goto :model_err

echo.
echo ============================================================
echo  ГОТОВО! Silero + RUAccent работают ОФЛАЙН. Запускайте run.bat
echo ============================================================
pause
exit /b 0

:py_err
echo ОШИБКА при скачивании портативного Python 3.12. Проверьте интернет.
pause
exit /b 1

:pip_err
echo ОШИБКА при установке пакетов Python. Проверьте интернет.
pause
exit /b 1

:model_err
echo ОШИБКА при скачивании моделей. Проверьте интернет.
pause
exit /b 1
