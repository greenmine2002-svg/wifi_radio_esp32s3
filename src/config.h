#pragma once

// --- Настройки Wi-Fi (можно оставить пустыми и добавить сеть через точку доступа / веб-интерфейс) ---
#define WIFI_SSID             ""                // Имя домашней сети (необязательно, настраивается в AP)
#define WIFI_PASS             ""                // Пароль домашней сети
#define AP_SSID               "ESP32-Radio-Setup" // Имя точки доступа ESP32 для настройки Wi-Fi
#define AP_PASS               "12345678"        // Пароль точки доступа ESP32 (минимум 8 символов)
#define AP_IDLE_TIMEOUT_MS    300000UL          // Выключить AP после 5 минут без подключённых клиентов
#define MDNS_NAME             "radio"           // Доступ в локальной сети: http://radio.local
#define TZ_INFO               "MSK-3"           // Часовой пояс (UTC+3)
#define NTP_SERVER_1          "pool.ntp.org"
#define NTP_SERVER_2          "time.nist.gov"
#define FIRMWARE_VERSION      "v37.1"
#define ENABLE_VLW_RU_FONTS   1                 // 0 = откат на прежние монохромные шрифты U8g2

// --- Анимация и звук загрузки в стиле BIOS + Windows XP ---
#define ENABLE_XP_BOOT        1                 // 1 = Эффект старого CRT-монитора + BIOS POST + Windows XP (~3 с) + звук на посл. сек

// --- Погода по умолчанию (город можно менять через веб-интерфейс) ---
#define DEFAULT_WEATHER_CITY  "Москва"
#define DEFAULT_WEATHER_LAT   55.7558f
#define DEFAULT_WEATHER_LON   37.6173f
#define WEATHER_REFRESH_MS    900000UL          // Обновление погоды каждые 15 минут

// --- Облако Mail.ru (публичная папка задаётся через веб-интерфейс) ---
#define DEFAULT_MAILRU_LINK   ""                // Например: "https://cloud.mail.ru/public/XXXX/YYYY"
#define MAILRU_MAX_TRACKS     4000              // Максимум треков в очереди/папке Облака (в PSRAM)
#define MAILRU_MAX_FOLDERS    300               // Максимум подпапок в одной директории Облака
#define MAILRU_MAX_SCAN_DEPTH 4                 // Глубина обхода подпапок для «Играть случайно»

// --- Локальный MP3-плеер на microSD (файловый менеджер Winamp) ---
#define SD_MAX_TRACKS         2000              // Максимум треков в очереди/миксе с microSD
#define SD_MAX_FOLDERS        200               // Максимум подпапок в одной директории на SD
#define SD_MAX_SCAN_DEPTH     4                 // Глубина обхода подпапок для «Играть случайно» на SD

// --- Настройки Яндекс Музыки (OAuth-токен задаётся в веб-интерфейсе) ---
#define YM_PREFER_320         0                 // 0 = 192 kbps (стабильнее по Wi-Fi), 1 = 320 kbps
#define YM_LIKES_PAGE_SIZE    20                // Сколько треков загружать за раз из «Мне нравится»

// --- Пины I2S (WeAct Studio PCM5100A) ---
#define I2S_BCLK              18
#define I2S_LRC               17
#define I2S_DOUT              16

// --- Управление питанием внешнего усилителя (защита от щелчков + сон) ---
#define ENABLE_AMP_CTRL       1     // 1 = управлять питанием/MUTE внешнего усилителя, 0 = выкл
#define AMP_PWR_PIN           21    // Свободный GPIO -> вход SD/EN усилителя, реле или MOSFET-ключа
#define AMP_ACTIVE_HIGH       1     // 1 = HIGH включает усилитель (PAM8403/TPA3116 SD, High-реле, MOSFET); 0 = LOW включает (Low-реле)
#define AMP_ON_DELAY_MS       250   // Задержка включения усилителя после старта I2S (мс, анти-щелчок)
#define AMP_OFF_SETTLE_MS     50    // Пауза после выключения усилителя перед остановкой I2S (мс)

// --- Ротационный энкодер (EC11 / KY-040) — работает параллельно с 4 кнопками ---
#define ENABLE_ENCODER        1     // 1 = включить энкодер на аппаратных прерываниях, 0 = выкл
#define ENC_CLK               5     // Пин A (CLK) энкодера (питание KY-040 строго от 3.3V!)
#define ENC_DT                7     // Пин B (DT) энкодера
#define ENC_SW                6     // Кнопка энкодера (SW) на GND (дублирует Ввод/Меню; -1 = не подключена)
#define ENC_STEPS_PER_DETENT  4     // 4 = стандартный EC11/KY-040 (4 импульса на щелчок), 2 = полушаговый
#define ENC_REVERSE           0     // 1 = инвертировать направление вращения программно (без перепайки)

// --- USB Host MSC (ESP32-S3 native USB OTG) ---
#define ENABLE_USB_HOST       1
#define USB_MOUNT_PATH        "/usb"
#define USB_MAX_TRACKS        2000
#define USB_MAX_FOLDERS       200
#define USB_MAX_SCAN_DEPTH    4

// --- ИК-приёмник TSOP4838 ---
#define ENABLE_IR_REMOTE      1
#define IR_RECEIVE_PIN        2     // TSOP4838 OUT; VCC=3.3V, GND=GND

// --- Состояние источников (1 = показывать в меню источников) ---
#define SOURCE_RADIO_DEFAULT  1
#define SOURCE_YANDEX_DEFAULT 1
#define SOURCE_MAILRU_DEFAULT 1
#define SOURCE_SD_DEFAULT     1
#define SOURCE_USB_DEFAULT    1
#define SOURCE_BOOK_DEFAULT   1
#define SOURCE_LBOOK_DEFAULT  1

// --- Аудиокниги «Книга в ухе» (knigavuhe.org) ---
#define BOOK_MAX_RESULTS      20    // Максимум книг в списке жанра/поиска
#define BOOK_MAX_CHAPTERS     300   // Максимум глав одной книги
#define BOOK_HTML_BUF_PSRAM   350*1024  // Буфер HTML в PSRAM (байт)

// --- Пины дисплея 2.4" TFT SPI 240x320 (ST7789V / ILI9341) ---
#ifndef TFT_CONTROLLER_ILI9341
#define TFT_CONTROLLER_ILI9341 0               // 0 = ST7789V, 1 = ILI9341
#endif
#define TFT_SCLK              12
#define TFT_MOSI              11
#define TFT_DC                13
#define TFT_RST               14
#define TFT_CS                10
#define TFT_BLK               9
#define TFT_INVERT            false             // false = нормальная тёмная тема
#define TFT_RGB_ORDER         false             // true = если перепутаны красный и синий оттенки

// --- Пины отдельного модуля microSD (отдельная шина SPI3 / HSPI) ---
#define SD_CS                 39
#define SD_SCK                40
#define SD_MOSI               41
#define SD_MISO               42
#define SD_SPI_FREQ           16000000          // 16 МГц

// --- Пины и параметры 4 кнопок (подключаются между GPIO и GND) ---
#define BTN_UP                46    // PREV/NEXT: UP = следующий трек/радиостанция
#define BTN_DOWN              3     // DOWN = предыдущий трек/радиостанция
#define BTN_OK                8     // Не используется как отдельная кнопка; основной ввод — SW энкодера GPIO6
#define BTN_PWR               4     // Отдельная кнопка: Ждущий режим (часы + погода) <-> Вкл
#define BTN_DEBOUNCE_MS       35    // Антидребезг кнопок (мс)
#define BTN_REPEAT_DELAY_MS   380   // Пауза до автоповтора (мс)
#define BTN_REPEAT_RATE_MS    140   // Интервал автоповтора в меню (мс)
#define TRACK_LONG_PRESS_MS   550   // Долгое нажатие Prev/Next для смены трека или станции (мс)
#define DOUBLE_TAP_MS         320   // Интервал двойного тапа Ввод (Меню) для добавления/удаления избранного (мс)
#define CONTEXT_LONG_PRESS_MS 650   // Долгое нажатие Ввод в плейлисте для контекстного меню (мс)
#define RADIO_ACTION_LONG_MS  CONTEXT_LONG_PRESS_MS

// --- Светодиод режима ожидания ---
#define STANDBY_LED_PIN       47
#define STANDBY_LED_ACTIVE_HIGH 1
#define STANDBY_LED_BREATH_PERIOD_MS 2400UL

// --- Параметры радио и обложек ---
#define DEFAULT_VOLUME        10    // Начальная громкость (0..21)
#define STANDBY_BRIGHT        25    // Яркость экрана в ждущем режиме (0..255)
#define DIM_BRIGHT            45    // Яркость экрана в режиме затемнения (0..255)
#define ACTIVE_BRIGHT         255   // Яркость экрана в рабочем режиме
#define LONG_PRESS_MS         1000  // Долгое нажатие Ввод для смены режима (мс)
#define MENU_TIMEOUT_MS       6000  // Автозакрытие меню/плейлиста (мс)
#define VU_REFRESH_MS         65    // Частота обновления VU-метра (мс, ~15 FPS)
#define ENABLE_COVER_ART      1     // 1 = обложки треков (Яндекс / Облако / ID3 / SD / iTunes), 0 = заглушка
