# Память проекта: Wi-Fi Радио на ESP32-S3-N16R8

Этот файл автоматически загружается агентом в контекст при работе с проектом `c:\Users\Андрей\Documents\Arduino\wifi_radio`.

## 1. Железо и пины (`config.h`, `wifi_radio.ino`)
- **МК**: ESP32-S3-N16R8 (16 MB QIO Flash, 8 MB OPI PSRAM).
  - **PSRAM обязателен**: спрайт экрана `canvas` (320×240×16 бит), `coverSprite` (96×96×16 бит), буфер обложки `160 КБ`, буферы JSON клиентов (`256 КБ` Яндекс, `220 КБ` Mail.ru) и пулы треков `MailruTrackList` (до `1536 КБ` каждый) размещаются в PSRAM.
- **Дисплей**: 2.4" TFT SPI 240×320 (`ST7789V` / `ILI9341`) через `LovyanGFX` (`LGFX`, `SPI2_HOST`, 40 МГц запись / 16 МГц чтение, 3-wire, DMA auto):
  - `SCLK=12`, `MOSI=11`, `DC=13`, `RST=14`, `CS=10`, `BLK=9` (PWM канал 7, 44.1 кГц).
  - Ориентация `tft.setRotation(1)` (320×240).
- **I2S ЦАП (WeAct Studio PCM5100A)**: `BCLK=4`, `LRC=5`, `DOUT=6`.
- **Усилитель (`ENABLE_AMP_CTRL=1`)**: `AMP_PWR_PIN=21`, `AMP_ACTIVE_HIGH=1`, `AMP_ON_DELAY_MS=250`, `AMP_OFF_SETTLE_MS=50` (включается с задержкой после I2S и отключается до `stopSong()`, убирая щелчки).
- **microSD (`HSPI` / `SPI3`, 16 МГц)**: `CS=39`, `SCK=40`, `MOSI=41`, `MISO=42`.
  - ⚠️ GPIO 39–42 совпадают с JTAG ESP32-S3 — аппаратная JTAG-отладка недоступна при подключённой SD.
- **USB Host MSC (USB-OTG)**: пины `D-=19`, `D+=20` (`USBHost`, `USBHostMSC`, `USBMSCFS`, монтируется в `/usb`).
- **Энкодер EC11/KY-040 (`ENABLE_ENCODER=1`)**: `CLK=1`, `DT=2` (аппаратные прерывания `encISR` в `IRAM_ATTR` + таблица квадратур кода Грея, `ENC_STEPS_PER_DETENT=4`, `ENC_REVERSE=0`), кнопка `ENC_SW=7`.
- **Кнопки (на GND, `INPUT_PULLUP`)**: `BTN_UP=15`, `BTN_DOWN=16`, `BTN_OK=17` (опрашивается вместе с `ENC_SW=7` как дубль ввода; для освобождения GPIO 17 поставить `-1`), `BTN_PWR=18` (Standby).
- **ИК-приёмник TSOP4838 (`ENABLE_IR_REMOTE=1`)**: `IR_RECEIVE_PIN=8`.

## 2. Структура файлов
- `wifi_radio.ino` (~7972 строки) — основной скетч: типы, прототипы, UI/рендеринг, FreeRTOS-задача `netBackgroundTask`, веб-API, кнопки/энкодер/ИК, `setup()`/`loop()`.
- `src/config.h` — пины, тайминги, флаги `ENABLE_*`, лимиты треков/папок, дефолты Wi-Fi/AP/NTP/погоды.
- `src/web_ui.h` — `AP_PORTAL_HTML` (портал Wi-Fi) и `INDEX_HTML` (веб-интерфейс в `PROGMEM`).
- `src/net/yandex_music.h` — автономный клиент неофициального API Яндекс Музыки (`YandexMusicClient`) с собственным потоковым JSON-парсером в PSRAM.
- `src/net/mailru_cloud.h` — автономный файловый менеджер публичных папок Облака Mail.ru (`MailruCloudClient`) и компактный PSRAM-контейнер `MailruTrackList`.
- `src/net/knigavuhe_source.h` + `.cpp` — клиент аудиокниг KnigaVUhe (`KnigaVUhSource`).
- `src/net/usb_audio_fs.h` — буферизованная файловая обёртка USB MSC (`UsbBufferedFile`).
- `src/ui/default_stations.h` — встроенный стартовый список радиостанций (`DEFAULT_STATIONS`).
- `src/ui/boot_xp.h` — стартовая анимация: ЭЛТ-развёртка → Award BIOS POST → Windows XP (3 с) + синтез `xp_boot_v1.wav` в LittleFS (или чтение `/xp_boot.mp3` / `/xp_boot.wav` с SD).
- `src/ui/screensavers.h`, `src/ui/screensaver_cover.h` — экранные заставки и полноэкранная обложка + VU.
- `src/ui/font_aa_vlw.h` — встроенные VLW-шрифты Noto Sans (кириллица + латиница).
- `src/skins/` — скины плеера: `player_skins.h/.cpp` (реестр и `renderPlayerSkin`), `book_skin.h`, `cassette_skin.h`, `radio_skin.h`.
- `docs/` — отчёты и заметки (`AUDIT.md`, `CHANGES_SESSION.txt`, `USB_AND_FPS_CHANGES.md`, `BOOK_SOURCE_PLAN.md`).
- `scripts/` — вспомогательные скрипты (`_read_serial.py`).

## 2.1. Изменения 18.12.2026 (кратко, подробно — `docs/CHANGES_SESSION.txt`)
- **Меню источников** (`drawSourceMenuScreen`): плитки 3×3 (6 источников + «Настройки» + «Назад»), плашка с названием выбранной плитки, подсказка внизу как в настройках; навигация энкодером; «Назад» — возврат к текущему источнику.
- **Радио-скины 21/22** (`src/skins/radio_skin.h`): шкала поднята (scaleY=38), подписи станций вертикально (90°), шрифт 16, центрированы по белой засечке, зазор 4px от засечки, активная — красная (и подпись); AA-поворот только у активной; обрезка слова «Радио» в начале названия; лимит 11 СИМВОЛОВ (truncateUtf8); VU метр убран, окно шкалы до низа экрана; окно трека опущено вниз (зазор 6px от низа).
- **Кассета** (`cassette_skin.h`): шрифты FreeSans/Font2 → VLW `setSkinFont` (кириллица, сглаживание).
- **Шрифты**: `setSkinFont` — кэш (gfx,size) с правилом «на один gfx — один VLW»; `setRussianFont` = обёртка `setSkinFont(canvas,size)`.
- **Книга в ухе**: «сторож» позиции (`bookWatchPos/bookRestorePos`) ловит самопереподключение библиотеки и возвращает позицию через `setAudioFilePosition`; кнопки Prev/Next в `STATE_BOOK`: короткий тап/ИК — ±30 с (`audio.setTimeOffset`), долгое удержание — соседняя глава.
- **Производительность**: кэш имён станций (не копировать 64 String каждый кадр), AA-поворот подписи только для активной.

## 3. Основные фичи и архитектура
- **5 режимов (`AppMode`)**: `MODE_RADIO`, `MODE_YANDEX`, `MODE_MAILRU`, `MODE_MP3` (microSD), `MODE_USB` (USB-флешка).
- **Многозадачность и синхронизация**:
  - Core 1 (`netBackgroundTask`, стек 16384): последовательно обрабатывает команды Яндекс Музыки, Облака Mail.ru, погоду Open-Meteo (раз в 15 мин) и загрузку обложек (прямой URL или iTunes Search).
  - `netMutex` защищает общие данные и очереди; при передаче команд используются счётчики поколений (`ymCmdGen`, `mrCmdGen`, `coverReqGen`) для отмены устаревших сетевых операций.
  - **Экономия внутренней DRAM для TLS**: одновременно старается не держать 2 TLS-сессии (обложка Яндекса качается до запуска `audio.connecttohost()`, погода/обложки откладываются при `ESP.getFreeHeap() < 65000` / `55000`).
- **Аудио и VU-метр**: `ESP32-audioI2S` (`Audio::audio_info_callback = handleAudioInfo`), реальный стерео VU-метр (`audio.settings.VU_LEVEL = true`, `evt_vu`), ~15 FPS (`VU_REFRESH_MS=65`), громкость `0..21` (`DEFAULT_VOLUME=10`).
- **Обложки (96×96)**: ID3v2 `APIC` / `cover.jpg` / `folder.jpg` на SD/USB, `coverUri` (Яндекс), `folderCover` (Mail.ru), поиск в iTunes API (для радио и файлов без обложки).
- **Ремонт кодировок и шрифты**:
  - `ensureUtf8()` чинит двойной UTF-8 и CP1251-как-Latin1, `normalizeCyrillicNfd()` собирает NFD (macOS `й`/`ё`), `sanitizeForTft()` убирает неподдерживаемые глифы.
  - Кириллицу рисовать **только** шрифтами U8g2 `fontRu20` / `fontRu16` / `fontRu12`; `fonts::DejaVu*` только для латиницы и цифр.
- **Управление**:
  - Энкодер на прерываниях (громкость на экране плеера, курсор в меню; ускорение в длинных списках `> 25` пунктов при `< 40 мс`).
  - Кнопки с ускоряющимся скроллом (`pollStepFast`), двойным тапом Ввод (`<= 320 мс` — Избранное) и долгим нажатием (контекстное меню `650 мс`, меню источников `1000 мс`).
  - ИК-пульт: 22 действия (`IR_ACTION_COUNT`), обучение на экране (`STATE_IR_LEARN`, таймаут 15 с, долгий Ввод — сброс), автоповтор для `UP/DOWN/VOL±` с поддержкой NEC `REPEAT` и полных кадров, инъекция в общий тракт кнопок.
- **Веб-интерфейс и Wi-Fi**:
  - Captive portal (`AP_SSID="ESP32-Radio-Setup"`, `192.168.4.1`) при отсутствии сохранённых сетей; mDNS `http://radio.local`; пагинация/поиск по папкам Mail.ru и SD/USB.
- **Хранение данных**:
  - **LittleFS**: `/stations.txt`, `/defaults_v3`, `/wifi.txt` (до 10 сетей), `/weather.txt`, `/ym_token.txt`, `/ym_favs.txt` (до 300), `/mr_folder.txt`, `/mr_favs.txt` (до 300), `/sd_favs.txt` (до 500), `/usb_favs.txt` (до 500), `/xp_boot_v1.wav`.
  - **NVS (`Preferences`)**: `sources`, `autooff`, `irkeys` (`IR_BINDINGS_VER=2`).

## 4. Важные нюансы и ограничения в коде
1. **Явные прототипы и типы в начале `wifi_radio.ino`**: не перемещать определения структур/enum ниже прототипов — это ломает сборку (также готово под PlatformIO).
2. **Общий браузер SD и USB**: `sdBrowsePath`, `sdBrowseFolders`, `sdBrowseTracks`, `mp3Tracks` общие для `MODE_MP3` и `MODE_USB`; при смене носителя (`browseIsUsb != activeLocalUsb`) происходит пересканирование корня. Объявленные `usbBrowse*` и макросы `USB_MAX_*` в `config.h` сейчас не используются (берутся `SD_MAX_*`).
3. **Веб-интерфейс (`web_ui.h`) vs USB**: сервер поддерживает `POST /api/mode?m=usb` и `rescan` для активного носителя, но в `INDEX_HTML` только 4 вкладки (`Радио`, `Яндекс`, `Облако`, `MP3 (SD)`), а `/api/state` для обоих режимов отдаёт `"mode":"mp3"`.
4. **`ENABLE_XP_BOOT`**: проверяется внутри `runXpBootSequence()` в `boot_xp.h` (работает корректно, вопреки старой заметке в `README.md`).
5. **Зависимости библиотек** (установлены и проверены): ядро `esp32:esp32` `3.3.12`, `ESP32-audioI2S-master` `4.0.1`, `LovyanGFX` `1.2.36`, `U8g2` `2.36.19`, `IRremote` `4.7.1`.

- `AUDIT.md` — отчёт аудита проекта (найденные и исправленные проблемы).
- `partitions_16MB.csv` — схема разделов для N16R8 (16 МБ flash, OTA + LittleFS).
- `wifi_radio.ino.bak-mojibake` — резервная копия до исправления кодировки.

## 5. Сборка и прошивка (`arduino-cli`)
- **CLI**: `C:\Users\Андрей\AppData\Local\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe` (v1.5.1)
- **Прошивальщик**: `esptool.exe` (v5.3.1), порт **`COM18`** (`USB-Enhanced-SERIAL CH343`).
- **FQBN (ESP32-S3-N16R8, USB-OTG TinyUSB, 16MB, OPI PSRAM, 8M with spiffs)**:
  `esp32:esp32:esp32s3:USBMode=default,CDCOnBoot=default,PSRAM=opi,FlashSize=16M,PartitionScheme=default_8MB`
  *(Альтернатива пользователя: `PartitionScheme=huge_app` — `Huge APP (3MB No OTA/1MB SPIFFS)`, без смены схемы без необходимости, чтобы не затереть LittleFS).*
- **Кэш сборки**: использовать постоянный `--build-path "$env:TEMP\wifi_radio_build"` (или встроенный кэш `arduino-cli`) напрямую из `c:\Users\Андрей\Documents\Arduino\wifi_radio` для быстрой инкрементальной пересборки.
- Прошивать на плату через `arduino-cli upload -p COM18 --fqbn <FQBN> --input-dir <buildDir>` только по запросу пользователя.

## 6. Локальный Git
- Локальный Git-репозиторий находится в этой папке, основная ветка — `main`; удалённый репозиторий не настраивать без запроса.
- После задачи с изменениями прошивки создавать локальный коммит только после успешной сборки и успешной загрузки на плату. Загрузку выполнять только по явному запросу пользователя.
- Если сборка или загрузка не удалась либо загрузка не запрашивалась, сообщить результат и не создавать коммит для изменений прошивки.
- Документационные изменения не требуют сборки или загрузки; коммитить их после проверки.
- В коммит включать только изменения текущей задачи; не добавлять секреты и посторонние файлы.
- **Версионирование прошивки (`FW_VERSION` в `wifi_radio.ino`)**: текущая версия — `v39.2`. При каждом следующем обновлении прошивки повышать минорную версию (`v39.3`, `v39.4`, …) и указывать её в `FW_VERSION`, в веб-UI и в сообщении коммита.
- **Релизные архивы**: при каждом обновлении прошивки формировать новый архив `wifi_radio_vXX.X.zip` с прошивками для **обоих экранов** (`ST7789V` из `esp32s3` и `ILI9341` из `esp32s3_ili9341` — в подпапках `ST7789V/` и `ILI9341/`, в каждой `*_app.bin` и `*_factory.bin`) и всегда вкладывать `README_vXX.X.txt` со списком изменений и краткой инструкцией по прошивке (DIO, 16MB, адреса `0x10000` / `0x0000` и OTA по Wi-Fi).
