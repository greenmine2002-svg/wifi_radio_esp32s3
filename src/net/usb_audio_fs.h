#pragma once

#include <Arduino.h>
#include <FS.h>
#include <FSImpl.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Буферизованная обёртка FS поверх VFS (/usb) для плавного воспроизведения аудио с USB
// без блокировки loop() и UI. Чтение с USB-флешки идёт в фоновой задаче блоками по 64 КБ
// в кольцевой буфер в PSRAM (512 КБ).

static constexpr size_t USB_AUDIO_RING_SIZE  = 512 * 1024;
static constexpr size_t USB_AUDIO_CHUNK_SIZE = 64 * 1024;
static constexpr size_t USB_AUDIO_BACK_KEEP  = 64 * 1024; // Сохраняем 64 КБ позади для быстрого seek при парсинге тегов

volatile bool g_usbScanActive = false;

namespace {

uint8_t*          g_usbRingBuf      = nullptr;
uint8_t*          g_usbChunkBuf     = nullptr;
SemaphoreHandle_t g_usbStateMutex   = nullptr;
SemaphoreHandle_t g_usbIoMutex      = nullptr;
TaskHandle_t      g_usbReaderTask   = nullptr;

FILE*    g_usbFp            = nullptr;
uint32_t g_usbFileGen       = 0;
size_t   g_usbFileSize      = 0;
size_t   g_usbReadPos       = 0;
size_t   g_usbWritePos      = 0;
size_t   g_usbBufHead       = 0;
size_t   g_usbBufTail       = 0;
size_t   g_usbBufUsed       = 0;
size_t   g_usbBufBackAvail  = 0;
bool     g_usbEofReached    = false;

void usbRingCopyIn(const uint8_t* src, size_t len) {
  size_t first = USB_AUDIO_RING_SIZE - g_usbBufHead;
  if (first > len) first = len;
  memcpy(g_usbRingBuf + g_usbBufHead, src, first);
  if (len > first) {
    memcpy(g_usbRingBuf, src + first, len - first);
  }
  g_usbBufHead = (g_usbBufHead + len) % USB_AUDIO_RING_SIZE;
  g_usbBufUsed += len;
  g_usbWritePos += len;
}

void usbRingCopyOut(uint8_t* dst, size_t len) {
  size_t first = USB_AUDIO_RING_SIZE - g_usbBufTail;
  if (first > len) first = len;
  memcpy(dst, g_usbRingBuf + g_usbBufTail, first);
  if (len > first) {
    memcpy(dst + first, g_usbRingBuf, len - first);
  }
  g_usbBufTail = (g_usbBufTail + len) % USB_AUDIO_RING_SIZE;
  g_usbBufUsed -= len;
  g_usbBufBackAvail += len;
  if (g_usbBufBackAvail > USB_AUDIO_BACK_KEEP) {
    g_usbBufBackAvail = USB_AUDIO_BACK_KEEP;
  }
  g_usbReadPos += len;
}

void usbReadAheadTask(void* /*arg*/) {
  for (;;) {
    bool shouldRead = false;
    uint32_t expectedGen = 0;
    size_t expectedWritePos = 0;
    size_t toRead = 0;

    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFp != nullptr && !g_usbEofReached && g_usbRingBuf != nullptr && g_usbChunkBuf != nullptr) {
      if (!g_usbScanActive || g_usbBufUsed < 65536) {
        size_t maxWritable = USB_AUDIO_RING_SIZE - g_usbBufUsed - g_usbBufBackAvail;
        if (maxWritable < USB_AUDIO_CHUNK_SIZE && g_usbBufBackAvail > 0) {
          // Освобождаем часть back-буфера, если нужно место вперёд
          size_t drop = USB_AUDIO_CHUNK_SIZE - maxWritable;
          if (drop > g_usbBufBackAvail) drop = g_usbBufBackAvail;
          g_usbBufBackAvail -= drop;
          maxWritable += drop;
        }
        if (maxWritable >= USB_AUDIO_CHUNK_SIZE || (g_usbWritePos + maxWritable >= g_usbFileSize && maxWritable > 0)) {
          toRead = (maxWritable >= USB_AUDIO_CHUNK_SIZE) ? USB_AUDIO_CHUNK_SIZE : maxWritable;
          if (g_usbWritePos + toRead > g_usbFileSize) {
            toRead = g_usbFileSize - g_usbWritePos;
          }
          if (toRead > 0) {
            shouldRead = true;
            expectedGen = g_usbFileGen;
            expectedWritePos = g_usbWritePos;
          } else {
            g_usbEofReached = true;
          }
        }
      }
    }
    xSemaphoreGive(g_usbStateMutex);

    if (!shouldRead) {
      vTaskDelay(pdMS_TO_TICKS(g_usbScanActive ? 15 : 2));
      continue;
    }

    size_t rd = 0;
    xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
    if (g_usbFp != nullptr && g_usbFileGen == expectedGen) {
      // Проверяем, не сдвинулась ли позиция файла из-за seek
      long cur = ftell(g_usbFp);
      if (cur < 0 || (size_t)cur != expectedWritePos) {
        fseek(g_usbFp, (long)expectedWritePos, SEEK_SET);
      }
      rd = fread(g_usbChunkBuf, 1, toRead, g_usbFp);
    }
    xSemaphoreGive(g_usbIoMutex);

    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFp != nullptr && g_usbFileGen == expectedGen && g_usbWritePos == expectedWritePos) {
      if (rd > 0) {
        size_t freeNow = USB_AUDIO_RING_SIZE - g_usbBufUsed - g_usbBufBackAvail;
        if (rd > freeNow) {
          size_t drop = rd - freeNow;
          if (drop <= g_usbBufBackAvail) {
            g_usbBufBackAvail -= drop;
          } else {
            g_usbBufBackAvail = 0;
            rd = freeNow;
          }
        }
        if (rd > 0) usbRingCopyIn(g_usbChunkBuf, rd);
      }
      if (rd < toRead || g_usbWritePos >= g_usbFileSize) {
        g_usbEofReached = true;
      }
    }
    xSemaphoreGive(g_usbStateMutex);

    if (rd == 0) {
      vTaskDelay(pdMS_TO_TICKS(10));
    } else {
      taskYIELD();
    }
  }
}

void ensureUsbAudioSubsystemInit() {
  if (!g_usbStateMutex) g_usbStateMutex = xSemaphoreCreateMutex();
  if (!g_usbIoMutex)    g_usbIoMutex    = xSemaphoreCreateMutex();
  if (!g_usbRingBuf) {
    g_usbRingBuf = (uint8_t*)heap_caps_malloc(USB_AUDIO_RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_usbRingBuf) g_usbRingBuf = (uint8_t*)malloc(65536);
  }
  if (!g_usbChunkBuf) {
    // 64 КБ во внутренней DMA-памяти (или обычной куче) для максимально быстрого fread без лишних PSRAM-промахов
    g_usbChunkBuf = (uint8_t*)heap_caps_malloc(USB_AUDIO_CHUNK_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!g_usbChunkBuf) g_usbChunkBuf = (uint8_t*)malloc(USB_AUDIO_CHUNK_SIZE);
  }
  if (!g_usbReaderTask && g_usbStateMutex && g_usbIoMutex) {
    // Приоритет 5 (как фоновая MSC-задача в нативном IDF) — читаем агрессивно,
    // чтобы кольцевой буфер заполнялся как можно быстрее и декодер не ждал данные.
    xTaskCreatePinnedToCore(usbReadAheadTask, "usbReadAhead", 4096, nullptr, 5, &g_usbReaderTask, 1);
  }
}

class UsbBufferedFileImpl : public fs::FileImpl {
public:
  UsbBufferedFileImpl(const char* relPath, const char* mountPrefix) {
    ensureUsbAudioSubsystemInit();
    _path = relPath ? relPath : "";
    int sl = _path.lastIndexOf('/');
    _name = (sl >= 0) ? _path.substring(sl + 1) : _path;

    String fullVfs = String(mountPrefix ? mountPrefix : "/usb");
    if (!_path.startsWith("/")) fullVfs += "/";
    fullVfs += _path;

    xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFp) {
      fclose(g_usbFp);
      g_usbFp = nullptr;
    }
    g_usbFileGen++;
    g_usbFileSize     = 0;
    g_usbReadPos      = 0;
    g_usbWritePos     = 0;
    g_usbBufHead      = 0;
    g_usbBufTail      = 0;
    g_usbBufUsed      = 0;
    g_usbBufBackAvail = 0;
    g_usbEofReached   = false;

    FILE* fp = fopen(fullVfs.c_str(), "rb");
    if (fp) {
      // Определяем размер через stat() (читается из записи каталога, 1 USB-транзакция)
      // вместо fseek(SEEK_END), который на FatFs/USB проходит всю FAT-цепочку файла.
      struct stat st;
      long sz = 0;
      if (stat(fullVfs.c_str(), &st) == 0 && st.st_size > 0) {
        sz = (long)st.st_size;
      } else {
        // Запасной путь для файлов без корректного stat (не должен срабатывать на FAT)
        fseek(fp, 0, SEEK_END);
        sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
      }
      if (sz > 0) {
        g_usbFp       = fp;
        g_usbFileSize = (size_t)sz;
        _myGen        = g_usbFileGen;
        _size         = (size_t)sz;
        _open         = true;
        // Предзаполнение: читаем первый блок синхронно, чтобы к первому read()
        // от декодера данные уже лежали в кольцевом буфере (убирает задержку
        // первого обращения ~400 мс на Full Speed).
        if (g_usbChunkBuf) {
          size_t first = (g_usbFileSize < USB_AUDIO_CHUNK_SIZE) ? g_usbFileSize : USB_AUDIO_CHUNK_SIZE;
          size_t rd = fread(g_usbChunkBuf, 1, first, fp);
          if (rd > 0) {
            usbRingCopyIn(g_usbChunkBuf, rd);
            if (rd < first || g_usbWritePos >= g_usbFileSize) g_usbEofReached = true;
          }
        }
      } else {
        fclose(fp);
      }
    }
    xSemaphoreGive(g_usbStateMutex);
    xSemaphoreGive(g_usbIoMutex);
  }

  ~UsbBufferedFileImpl() override { close(); }

  size_t write(const uint8_t*, size_t) override { return 0; }

  size_t read(uint8_t* buf, size_t size) override {
    if (!_open || !buf || size == 0) return 0;
    size_t totalCopied = 0;
    uint32_t waitStart = millis();

    while (totalCopied < size) {
      bool done = false;
      xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
      if (!_open || g_usbFp == nullptr || g_usbFileGen != _myGen) {
        done = true;
      } else {
        if (g_usbBufUsed > 0) {
          size_t n = min(size - totalCopied, g_usbBufUsed);
          usbRingCopyOut(buf + totalCopied, n);
          totalCopied += n;
        }
        if (totalCopied >= size || (g_usbBufUsed == 0 && (g_usbEofReached || g_usbReadPos >= g_usbFileSize))) {
          done = true;
        }
      }
      xSemaphoreGive(g_usbStateMutex);

      if (done) break;
      if (millis() - waitStart > 2500) break;
      vTaskDelay(pdMS_TO_TICKS(1));
    }

    // Fallback: если кольцевой буфер не отдал данные (рассинхронизация после seek),
    // читаем оставшиеся байты напрямую с флешки, чтобы декодер получил конец файла.
    if (totalCopied < size) {
      size_t fallbackRead = 0;
      xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
      size_t remaining = (g_usbReadPos < g_usbFileSize) ? (g_usbFileSize - g_usbReadPos) : 0;
      if (remaining > 0 && g_usbFp != nullptr && g_usbFileGen == _myGen) {
        size_t want = min(size - totalCopied, remaining);
        xSemaphoreGive(g_usbStateMutex);
        xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
        if (g_usbFp != nullptr && g_usbFileGen == _myGen) {
          long cur = ftell(g_usbFp);
          if (cur < 0 || (size_t)cur != g_usbReadPos) {
            fseek(g_usbFp, (long)g_usbReadPos, SEEK_SET);
          }
          size_t rd = fread(buf + totalCopied, 1, want, g_usbFp);
          if (rd > 0) { totalCopied += rd; fallbackRead = rd; }
        }
        xSemaphoreGive(g_usbIoMutex);
        xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
        if (fallbackRead > 0) {
          g_usbReadPos += fallbackRead;
          if (g_usbReadPos >= g_usbFileSize) g_usbEofReached = true;
        }
        xSemaphoreGive(g_usbStateMutex);
      } else {
        xSemaphoreGive(g_usbStateMutex);
      }
    }

    return totalCopied;
  }

  void flush() override {}

  bool seek(uint32_t pos, fs::SeekMode mode) override {
    if (!_open) return false;
    bool ok = false;
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFp != nullptr && g_usbFileGen == _myGen) {
      int64_t target = 0;
      if (mode == fs::SeekSet)      target = (int64_t)pos;
      else if (mode == fs::SeekCur) target = (int64_t)g_usbReadPos + (int32_t)pos;
      else if (mode == fs::SeekEnd) target = (int64_t)g_usbFileSize + (int32_t)pos;

      if (target >= 0 && (size_t)target <= g_usbFileSize) {
        size_t t = (size_t)target;
        size_t minCached = (g_usbReadPos >= g_usbBufBackAvail) ? (g_usbReadPos - g_usbBufBackAvail) : 0;
        size_t maxCached = g_usbReadPos + g_usbBufUsed;

        if (t >= minCached && t <= maxCached) {
          // Попадание в уже прочитанный PSRAM-буфер — 0 обращений к USB!
          if (t >= g_usbReadPos) {
            size_t fwd = t - g_usbReadPos;
            g_usbBufTail = (g_usbBufTail + fwd) % USB_AUDIO_RING_SIZE;
            g_usbBufUsed -= fwd;
            g_usbBufBackAvail += fwd;
            if (g_usbBufBackAvail > USB_AUDIO_BACK_KEEP) g_usbBufBackAvail = USB_AUDIO_BACK_KEEP;
          } else {
            size_t back = g_usbReadPos - t;
            g_usbBufTail = (g_usbBufTail + USB_AUDIO_RING_SIZE - back) % USB_AUDIO_RING_SIZE;
            g_usbBufUsed += back;
            g_usbBufBackAvail -= back;
          }
          g_usbReadPos = t;
          ok = true;
        } else {
          // Сброс буфера и переход к новой позиции
          g_usbReadPos      = t;
          g_usbWritePos     = t;
          g_usbBufHead      = 0;
          g_usbBufTail      = 0;
          g_usbBufUsed      = 0;
          g_usbBufBackAvail = 0;
          g_usbEofReached   = (t >= g_usbFileSize);
          ok = true;
        }
      }
    }
    xSemaphoreGive(g_usbStateMutex);
    return ok;
  }

  size_t position() const override {
    if (!_open) return 0;
    size_t p = 0;
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFileGen == _myGen) p = g_usbReadPos;
    xSemaphoreGive(g_usbStateMutex);
    return p;
  }

  size_t size() const override { return _open ? _size : 0; }
  bool setBufferSize(size_t) override { return true; }

  void close() override {
    if (!_open) return;
    _open = false;
    xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFp != nullptr && g_usbFileGen == _myGen) {
      fclose(g_usbFp);
      g_usbFp = nullptr;
      g_usbFileGen++;
      g_usbBufUsed = 0;
      g_usbBufBackAvail = 0;
    }
    xSemaphoreGive(g_usbStateMutex);
    xSemaphoreGive(g_usbIoMutex);
  }

  time_t getLastWrite() override { return 0; }
  const char* path() const override { return _path.c_str(); }
  const char* name() const override { return _name.c_str(); }
  boolean isDirectory(void) override { return false; }
  fs::FileImplPtr openNextFile(const char*) override { return fs::FileImplPtr(); }
  boolean seekDir(long) override { return false; }
  String getNextFileName(void) override { return ""; }
  String getNextFileName(bool* isDir) override { if (isDir) *isDir = false; return ""; }
  void rewindDirectory(void) override {}
  operator bool() override { return _open; }

private:
  String   _path;
  String   _name;
  size_t   _size = 0;
  uint32_t _myGen = 0;
  bool     _open = false;
};

class UsbBufferedFSImpl : public fs::FSImpl {
public:
  explicit UsbBufferedFSImpl(const char* mountPath) : _mount(mountPath) {}

  fs::FileImplPtr open(const char* path, const char*, const bool) override {
    auto f = std::make_shared<UsbBufferedFileImpl>(path, _mount);
    if (!(*f)) return fs::FileImplPtr();
    return f;
  }
  bool exists(const char* path) override {
    String full = String(_mount);
    if (path && path[0] != '/') full += "/";
    if (path) full += path;
    struct stat st;
    return (stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode));
  }
  bool rename(const char*, const char*) override { return false; }
  bool remove(const char*) override { return false; }
  bool mkdir(const char*) override { return false; }
  bool rmdir(const char*) override { return false; }

private:
  const char* _mount;
};

} // namespace

inline fs::FS& usbAudioFS() {
  static fs::FS instance(std::make_shared<UsbBufferedFSImpl>(USB_MOUNT_PATH));
  return instance;
}
