# Память проекта: Wi-Fi Радио на ESP32-S3-N16R8

Рабочая папка: `e:\Arduino\wifi_radio`.

## 1. Железо и пины (`src/config.h`)
- **МК**: ESP32-S3-N16R8 (16 MB Flash, 8 MB OPI PSRAM — обязателен для `canvas`, `coverSprite`, JSON-буферов и пулов треков).
- **Дисплей**: 2.4" TFT SPI 240×320 (`ST7789V` / `ILI9341`, `LovyanGFX`, `SPI2_HOST`, 40 МГц, `rotation(1)` → 320×240):
  `SCLK=12`, `MOSI=11`, `DC=13`, `RST=14`, `CS=10`, `BLK=9` (PWM ch7, 44.1 кГц).
- **I2S ЦАП (PCM5100A)**: `BCLK=18`, `LRC=17`, `DOUT=16`.
- **Усилитель (`ENABLE_AMP_CTRL=1`)**: `AMP_PWR_PIN=21`, `AMP_ACTIVE_HIGH=1`, `AMP_ON_DELAY_MS=250`, `AMP_OFF_SETTLE_MS=50`.
- **microSD (`SPI3/HSPI`, 16 МГц)**: `CS=39`, `SCK=40`, `MOSI=41`, `MISO=42` (совпадают с JTAG).
- **USB Host MSC (USB-OTG)**: `D-=19`, `D+=20`, монтируется в `/usb`; аудио читается через неблокирующий POSIX ринг-буфер (`src/net/usb_audio_fs.h`).
- **Энкодер EC11/KY-040 (`ENABLE_ENCODER=1`)**: `CLK=5`, `DT=7`, `SW=6` (`encISR` в `IRAM_ATTR` + `DRAM_ATTR` таблица + `gpio_get_level`, `ENC_STEPS_PER_DETENT=4`).
- **Кнопки (на GND, `INPUT_PULLUP`)**: `BTN_UP=46`, `BTN_DOWN=3`, `BTN_OK=8` (дубль `ENC_SW`), `BTN_PWR=4` (Standby).
- **ИК-приёмник TSOP4838**: `IR_RECEIVE_PIN=2`. **LED Standby**: `GPIO 47`.

## 2. Архитектура и файлы
- **10 аудиорежимов (`AppMode`) + ТВ (`STATE_TV` / `STATE_TV_MENU`) + DLNA**: `MODE_RADIO`, `MODE_YANDEX`, `MODE_MAILRU`, `MODE_MP3` (единый SD/USB), `MODE_PODCAST` (Подкасты RSS), `MODE_BOOK` (Книга в ухе), `MODE_LBOOK` (Аудиокниги SD/USB), `MODE_STAROE` (Старое Радио), `MODE_TORRENT` (Торрент через TorrServer Silo/MatriX), `MODE_MDS` (МДС — прямой эфир + архив `x-c.su/mds/`) + **ТВ (IPTV H.264, `LibAvcS3`, `src/net/iptv_source.h`, `src/net/iptv_clock.h`)**.
- `wifi_radio.ino` — основной скетч (~770 КБ; явные типы и прототипы вверху файла — не переносить ниже; для правок использовать Python-скрипты).
- `src/config.h` — пины, тайминги, флаги, лимиты.
- `src/web_ui.h` — веб-интерфейс в `PROGMEM` (сжимается в gzip скриптом `platformio_extra.py` → экономия ~264 КБ Flash; 12 плиток 4×3 + Настройки + браузерная проверка OTA).
- `src/net/` — `yandex_music.h`, `mailru_cloud.h`, `knigavuhe_source.h/.cpp` (с поиском в вебе), `local_book_source.h`, `podcast_source.h/.cpp`, `staroe_radio_source.h`, `torrserver_source.h`, `mds_source.h`, `iptv_source.h`, `iptv_clock.h`, `mqtt_ha.h`, `dlna_client.h`, `radio_recorder.h`, `usb_audio_fs.h`.
- `src/skins/` — `player_skins.h/.cpp` (0, 1, 11, 12 + круговая `drawSkinMarquee`), `cassette_skin.h` (20), `radio_skin.h` (21/22), `retro_skins.h` (23/24/25), `mds_skin.h` (26), `matrix_skin.h` (27 — «Матрица»), `book_skin.h`, `podcast_skin.h` (30/31/32), `custom_skin.h` (100..104).
- `src/ui/` — `default_stations.h` (53 живых станции), `boot_xp.h` (шаблонный `CanvasT&` для `480×320`), `font_aa_vlw.h`, `touch_input.h`, `screensavers.h`, `screensaver_cover.h`.
- **ИК-пульт**: `crankyoldgit/IRremoteESP8266` (64-битные коды, обучение в вебе и на экране, бэкап `ircodes_backup_*.json`).
- **Облачные логотипы радио**: репозиторий `https://github.com/greenmine2002-svg/radio_logos` (1885 иконок через jsDelivr CDN).
- **Фоновая задача `netBackgroundTask` (Core 1, стек 16384)**: Яндекс, Mail.ru, KnigaVUhe, МДС, погода (HTTP Open-Meteo / Narodmon / OWM / MQTT), обложки (HTTP Deezer порог `>= 14000` DRAM, HTTPS iTunes `>= 55000`); во время `iptvSource.active` ставится на паузу.
- **Память в режиме ТВ**: при `enterTvMode()` освобождаются `ym.apiBuf`, `mr.apiBuf`, `coverJpgBuf`, `brandLogoBigSprite` (~743 КБ PSRAM) для `LibAvcS3` + `libfaad` SBR, и восстанавливаются в `exitTvMode()`.
- **Хранение**: LittleFS (`partitions_16MB.csv`, 7.875 МБ) и NVS (`Preferences`).

## 3. Сборка и прошивка (PlatformIO + esptool)
- **Сборка универсальной прошивки (`esp32s3`)**:
  - `$env:PLATFORMIO_BUILD_DIR = 'C:\pio_build\wifi_radio_main'; & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -e esp32s3`
  - Использовать отдельную `C:\pio_build\wifi_radio_main` (если параллельно в `e:\Arduino\wifi_radio_tv` идёт работа на `C:\pio_build\wifi_radio`).
  - Бинарники: `C:\pio_build\wifi_radio_main\esp32s3\firmware.bin` (`0x10000`) и `firmware.factory.bin` (`0x0000`).
  - Текущее потребление `v39.22`: `RAM 37.0%`, `Flash 96.6%` (~142 КБ свободно).
- **Прошивка по USB (`COM18`)** — только по явному запросу пользователя («шей»):
  - Обязательно в UTF-8 (`chcp 65001`, `$env:PYTHONIOENCODING='utf-8'`, `$env:PYTHONUTF8='1'`), иначе esptool падает на progress bar.
  - Строго **`--flash-mode dio --flash-size 16MB`** (никогда не `qio` — иначе boot loop!).
  - Команда: `& "C:\Users\Андрей\.platformio\penv\Scripts\esptool.exe" --chip esp32s3 --port COM18 --baud 460800 --before default-reset --after hard-reset write-flash --flash-mode dio --flash-size 16MB 0x10000 "C:\pio_build\wifi_radio\esp32s3\firmware.bin"`.
- **Чтение Serial без сброса платы**: открывать `COM18` с `dtr=False, rts=False` до `open()`.

## 4. Локальный Git, версионирование и релизы
- Локальный Git в `e:\Arduino\wifi_radio`, ветка `main`; удалённый репозиторий не настраивать без запроса.
- Коммит изменений прошивки создавать **только после успешной сборки и успешной загрузки на плату** (USB или OTA). Документационные изменения коммитить сразу после проверки.
- В коммит включать только файлы текущей задачи; не трогать незакоммиченные пользовательские файлы (`src/ui/screensavers.h`, `src/ui/screensaver_cover.h`) и релизные `.zip` без запроса.
- **Версионирование (`FW_VERSION` в `wifi_radio.ino`)**: текущая версия — `v39.22`. При каждом следующем обновлении прошивки повышать минорную версию (`v39.23`, `v39.24`, …) и указывать её в `FW_VERSION`, в `src/web_ui.h`, в `GEMINI.md` и в сообщении коммита.
- **Релизные архивы**: при каждом обновлении прошивки формировать универсальный архив `wifi_radio_vXX.X.zip` (в корне `wifi_radio_vXX.X_factory.bin` (`0x0000`), `wifi_radio_vXX.X_ota.bin` (`0x10000`) и `README_vXX.X.txt`) и архив исходников `wifi_radio_vXX.X_src.zip` (отдельные сборки ST7789V / ILI9341 больше не собирать — прошивка универсальная).

## 5. ПК-утилита: конвертер книг в MP3 (`tools/book_tts/`)
- Локальный GUI-конвертер `.fb2` / `.fb2.zip` / `.txt` / `.epub` → MP3 (+ `cover.jpg`) в `tools/book_tts/output/<Книга>/` для источника «Аудиокниги (SD/USB)»: `book_tts.py`, `install.bat`, `run.bat`, `README.txt` (все `.bat` строго в `CRLF`).
- **Движки**: `Silero TTS v5.6` (`models/v5_6_ru.pt`, `put_stress_homo=True`, `put_yo_homo=True`) + `RUAccent (turbo3.1)` (`models/ruaccent/`) — 100% офлайн с контекстными ударениями и «ё»; также добавлен переключатель на `Microsoft Edge TTS` (онлайн, с полем прокси и докачкой глав, но Microsoft периодически режет соединение `1006`).
- **Окружение**: `.venv` (Python 3.12.10, `torch 2.5.1+cu121`, `numpy`, `scipy`, `imageio-ffmpeg`, `ruaccent`, `edge-tts`; игнорируется в `.gitignore` вместе с `python/`, `models/` и `output/`). `install.bat` поддерживает портативную установку без системного Python (embeddable Python 3.12 + автоопределение NVIDIA GPU/CPU). На ПК активна **GTX 1050 Ti (CUDA)**.

## 6. Планы / хотелки на `v39.23`
- **Видео с флешки (microSD / USB) + ПК-конвертер**: воспроизведение локальных `.ts` (MPEG-TS: H.264 Baseline `320×180`/`320×240`, 12–15 FPS, звук AAC/MP3) на базе встроенного `LibAvcS3` (без Wi-Fi — выше FPS и стабильность) + простая ПК-утилита на `ffmpeg` для конвертации любых `.mp4`/`.mkv`/`.avi` в готовый `.ts` под ESP32-S3.
- **Оптимизация Flash (`IRremoteESP8266`)**: отключить неиспользуемые протоколы кондиционеров флагами в `platformio.ini` (освободит ~150–250 КБ Flash).
- **Поиск/добавление более лёгких источников ТВ (240p/180p H.264)** по отзывам с 4PDA.
