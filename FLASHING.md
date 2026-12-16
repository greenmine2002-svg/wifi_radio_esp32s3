# Метод прошивки (ESP32-S3, 16MB Flash QIO + 8MB PSRAM OPI)

## ВАЖНО: кодировка консоли Windows

Перед **любой** заливкой через esptool/PlatformIO нужно переключить консоль на
UTF-8. Без этого esptool падает на progress bar (`UnicodeEncodeError` — символы
`█▓░`), запись обрывается, и плата уходит в boot loop («экран слабо светится,
тишина»).

```powershell
chcp 65001
$env:PYTHONIOENCODING='utf-8'
$env:PYTHONUTF8='1'
```

## Сборка

```powershell
cd e:\Arduino\wifi_radio
$env:PYTHONIOENCODING='utf-8'; $env:PYTHONUTF8='1'
& 'C:\Users\Андрей\.platformio\penv\Scripts\pio.exe' run -e esp32s3            # ST7789V
& 'C:\Users\Андрей\.platformio\penv\Scripts\pio.exe' run -e esp32s3_ili9341    # ILI9341
```

Готовые образы лежат в `C:\pio_build\wifi_radio\esp32s3\` (и `esp32s3_ili9341\`):
- `firmware.factory.bin` — полный образ (bootloader + partitions + app), адрес `0x0`
- `firmware.bin` — только приложение, адрес `0x10000`

## Прошивка

### Обновление приложения (рекомендуется — быстрее и надёжнее)

Пишется только `firmware.bin` по адресу `0x10000`, bootloader и таблица разделов
не трогаются:

```powershell
& 'C:\Users\Андрей\.platformio\penv\Scripts\esptool.exe' `
  --chip esp32s3 --port COM18 --baud 460800 `
  --before default_reset --after hard_reset `
  write_flash --flash_mode dio --flash_size 16MB `
  0x10000 'C:\pio_build\wifi_radio\esp32s3\firmware.bin'
```

### Полная перепрошивка / восстановление (factory)

```powershell
& 'C:\Users\Андрей\.platformio\penv\Scripts\esptool.exe' `
  --chip esp32s3 --port COM18 --baud 460800 `
  --before default_reset --after hard_reset `
  write_flash --flash_mode dio --flash_size 16MB `
  0x0 'C:\pio_build\wifi_radio\esp32s3\firmware.factory.bin'
```

### Полная очистка + раздельная запись (если плата в boot loop)

```powershell
# 1. Стереть flash
& '...\esptool.exe' --chip esp32s3 --port COM18 --baud 460800 erase_flash

# 2. Записать раздельно (bootloader + partitions + app)
& '...\esptool.exe' --chip esp32s3 --port COM18 --baud 460800 `
  --before default_reset --after hard_reset `
  write_flash --flash_mode dio --flash_size 16MB `
  0x0     'C:\pio_build\wifi_radio\esp32s3\bootloader.bin' `
  0x8000  'C:\pio_build\wifi_radio\esp32s3\partitions.bin' `
  0x10000 'C:\pio_build\wifi_radio\esp32s3\firmware.bin'
```

## Примечания

- **Порт**: плата определяется как `COM18` (USB CH343). Проверить порт:
  `[System.IO.Ports.SerialPort]::GetPortNames()`.
- **Flash mode**: плата работает в **DIO** (не QIO) — об этом говорит `flash_id`:
  `Flash type set in eFuse: quad (4 data lines)`. Сборка платформой генерирует
  `bootloader_dio_80m.elf` (DIO). **Не** пытайтесь принудительно ставить QIO —
  плата уходит в boot loop (проверено: ROM читает первый сегмент bootloader'а,
  но не может прочитать IRAM-сегменты → `ets_loader.c 78` + watchdog reset).
- **Не** используйте `pio run -t upload` без `chcp 65001` — зависнет на progress bar.
- После записи плата сама перезагружается (`--after hard_reset`).
- Проверка, что плата жива: serial должен показать `[SYS] ResetReason=...` или
  `[Weather] ...`; веб — `http://radio.local/api/state`.

## Как сбрасывалась плата из boot loop (на будущее)

1. Прочитать boot-лог через serial (`[System.IO.Ports.SerialPort]::GetPortNames()`).
2. Убедиться, что `boot:0x2b (SPI_FAST_FLASH_BOOT)` + `ets_loader.c 78` и нет
   строк `load:0x403...` — значит bootloader не может загрузить приложение
   (чаще всего из-за повреждённой записи, а не из-за кода).
3. Залить заведомо рабочий `firmware.factory.bin` (из `.vers\wifi_radio_firmware\`).
4. Затем поверх — свежий `firmware.bin` по `0x10000`.
