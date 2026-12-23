#pragma once

#include <Arduino.h>
#include <FS.h>
#include <FSImpl.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Буферизованная обёртка FS поверх VFS (/usb) для плавного и быстрого воспроизведения
// аудио с USB без блокировки loop() и UI. Чтение идёт напрямую через POSIX fd
// (::open/::read/::lseek/::close) в обход newlib stdio, чтобы каждый запрос на 16 КБ
// уходил в FatFs/USB MSC одним крупным многосекторным READ10. Кольцевой буфер 512 КБ
// в PSRAM; read() неблокирующий (возвращает 0, если буфер временно пуст).

static constexpr size_t USB_AUDIO_RING_SIZE    = 512 * 1024;
static constexpr size_t USB_AUDIO_CHUNK_SIZE   = 16 * 1024;
static constexpr size_t USB_AUDIO_PREFILL_SIZE = 16 * 1024;
static constexpr size_t USB_AUDIO_BACK_KEEP    = 64 * 1024; // Сохраняем 64 КБ позади для быстрого seek при парсинге тегов

volatile bool g_usbScanActive = false;

namespace {

uint8_t*          g_usbRingBuf      = nullptr;
size_t            g_usbRingCap      = 0;
uint8_t*          g_usbChunkBuf     = nullptr;
SemaphoreHandle_t g_usbStateMutex   = nullptr;
SemaphoreHandle_t g_usbIoMutex      = nullptr;
TaskHandle_t      g_usbReaderTask   = nullptr;

int      g_usbFd            = -1;
size_t   g_usbFdPos         = 0;
uint32_t g_usbFileGen       = 0;
size_t   g_usbFileSize      = 0;
size_t   g_usbReadPos       = 0;
size_t   g_usbWritePos      = 0;
size_t   g_usbBufHead       = 0;
size_t   g_usbBufTail       = 0;
size_t   g_usbBufUsed       = 0;
size_t   g_usbBufBackAvail  = 0;
bool     g_usbEofReached    = false;

// Кэш последнего stat() из exists(), чтобы не делать повторную USB-транзакцию в open()
String   g_usbStatPath;
size_t   g_usbStatSize      = 0;
uint32_t g_usbStatMs        = 0;

inline size_t usbBackKeepLimit() {
  return (g_usbRingCap >= USB_AUDIO_BACK_KEEP * 4) ? USB_AUDIO_BACK_KEEP : (g_usbRingCap / 4);
}

void usbRingCopyIn(const uint8_t* src, size_t len) {
  if (!g_usbRingBuf || g_usbRingCap == 0 || len == 0) return;
  size_t first = g_usbRingCap - g_usbBufHead;
  if (first > len) first = len;
  memcpy(g_usbRingBuf + g_usbBufHead, src, first);
  if (len > first) {
    memcpy(g_usbRingBuf, src + first, len - first);
  }
  g_usbBufHead = (g_usbBufHead + len) % g_usbRingCap;
  g_usbBufUsed += len;
  g_usbWritePos += len;
}

void usbRingCopyOut(uint8_t* dst, size_t len) {
  if (!g_usbRingBuf || g_usbRingCap == 0 || len == 0) return;
  size_t first = g_usbRingCap - g_usbBufTail;
  if (first > len) first = len;
  memcpy(dst, g_usbRingBuf + g_usbBufTail, first);
  if (len > first) {
    memcpy(dst + first, g_usbRingBuf, len - first);
  }
  g_usbBufTail = (g_usbBufTail + len) % g_usbRingCap;
  g_usbBufUsed -= len;
  g_usbBufBackAvail += len;
  const size_t backLim = usbBackKeepLimit();
  if (g_usbBufBackAvail > backLim) {
    g_usbBufBackAvail = backLim;
  }
  g_usbReadPos += len;
}

void usbReadAheadTask(void* /*arg*/) {
  uint8_t ioErrStreak = 0;
  uint32_t lastErrGen = 0;

  for (;;) {
    bool shouldRead = false;
    uint32_t expectedGen = 0;
    size_t expectedWritePos = 0;
    size_t toRead = 0;

    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFd >= 0 && !g_usbEofReached && g_usbRingBuf != nullptr && g_usbRingCap > 0 && g_usbChunkBuf != nullptr) {
      if (!g_usbScanActive || g_usbBufUsed < 65536) {
        size_t maxWritable = g_usbRingCap - g_usbBufUsed - g_usbBufBackAvail;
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

    if (expectedGen != lastErrGen) {
      ioErrStreak = 0;
      lastErrGen = expectedGen;
    }

    size_t rd = 0;
    bool hitFileEof = false;
    xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
    if (g_usbFd >= 0 && g_usbFileGen == expectedGen) {
      if (g_usbFdPos != expectedWritePos) {
        off_t sres = ::lseek(g_usbFd, (off_t)expectedWritePos, SEEK_SET);
        if (sres >= 0) g_usbFdPos = (size_t)sres;
      }
      ssize_t n = ::read(g_usbFd, g_usbChunkBuf, toRead);
      if (n > 0) {
        rd = (size_t)n;
        g_usbFdPos += rd;
      } else if (n == 0) {
        hitFileEof = true;
      }
    }
    xSemaphoreGive(g_usbIoMutex);

    size_t bufUsedNow = 0;
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFd >= 0 && g_usbFileGen == expectedGen && g_usbWritePos == expectedWritePos) {
      if (rd > 0) {
        ioErrStreak = 0;
        size_t freeNow = g_usbRingCap - g_usbBufUsed - g_usbBufBackAvail;
        size_t copyLen = rd;
        if (copyLen > freeNow) {
          size_t drop = copyLen - freeNow;
          if (drop <= g_usbBufBackAvail) {
            g_usbBufBackAvail -= drop;
          } else {
            g_usbBufBackAvail = 0;
            copyLen = freeNow;
          }
        }
        if (copyLen > 0) usbRingCopyIn(g_usbChunkBuf, copyLen);
        if (g_usbWritePos >= g_usbFileSize || hitFileEof) {
          g_usbEofReached = true;
        }
      } else {
        if (hitFileEof || g_usbWritePos >= g_usbFileSize || ++ioErrStreak >= 5) {
          g_usbEofReached = true;
        }
      }
      bufUsedNow = g_usbBufUsed;
    }
    xSemaphoreGive(g_usbStateMutex);

    if (rd == 0) {
      vTaskDelay(pdMS_TO_TICKS(10));
    } else if (bufUsedNow >= 64 * 1024) {
      // Когда впереди уже >= 64 КБ, уступаем CPU loop()/UI на 1 мс
      vTaskDelay(pdMS_TO_TICKS(1));
    }
  }
}

void ensureUsbAudioSubsystemInit() {
  if (!g_usbStateMutex) g_usbStateMutex = xSemaphoreCreateMutex();
  if (!g_usbIoMutex)    g_usbIoMutex    = xSemaphoreCreateMutex();
  if (!g_usbRingBuf) {
    g_usbRingBuf = (uint8_t*)heap_caps_malloc(USB_AUDIO_RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (g_usbRingBuf) {
      g_usbRingCap = USB_AUDIO_RING_SIZE;
    } else {
      g_usbRingBuf = (uint8_t*)malloc(65536);
      g_usbRingCap = g_usbRingBuf ? 65536 : 0;
    }
  }
  if (!g_usbChunkBuf) {
    // 16 КБ во внутренней памяти (fallback: обычная куча / PSRAM)
    g_usbChunkBuf = (uint8_t*)heap_caps_malloc(USB_AUDIO_CHUNK_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!g_usbChunkBuf) g_usbChunkBuf = (uint8_t*)malloc(USB_AUDIO_CHUNK_SIZE);
    if (!g_usbChunkBuf) g_usbChunkBuf = (uint8_t*)heap_caps_malloc(USB_AUDIO_CHUNK_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  if (!g_usbReaderTask && g_usbStateMutex && g_usbIoMutex) {
    // Приоритет 4: ниже usbhTuh (5), выше loop() (1).
    xTaskCreatePinnedToCore(usbReadAheadTask, "usbReadAhead", 4096, nullptr, 4, &g_usbReaderTask, 1);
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
    if (g_usbFd >= 0) {
      ::close(g_usbFd);
      g_usbFd = -1;
      g_usbFdPos = 0;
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

    int fd = ::open(fullVfs.c_str(), O_RDONLY);
    if (fd >= 0) {
      // Используем свежий результат stat() из exists(), иначе вызываем stat()
      long sz = 0;
      if (g_usbStatPath == fullVfs && g_usbStatSize > 0 && (uint32_t)(millis() - g_usbStatMs) < 3000UL) {
        sz = (long)g_usbStatSize;
      } else {
        struct stat st;
        if (::stat(fullVfs.c_str(), &st) == 0 && st.st_size > 0) {
          sz = (long)st.st_size;
          g_usbStatPath = fullVfs;
          g_usbStatSize = (size_t)sz;
          g_usbStatMs   = millis();
        } else {
          // Запасной путь для файлов без корректного stat (не должен срабатывать на FAT)
          off_t endPos = ::lseek(fd, 0, SEEK_END);
          sz = (endPos > 0) ? (long)endPos : 0;
          ::lseek(fd, 0, SEEK_SET);
        }
      }

      if (sz > 0) {
        g_usbFd       = fd;
        g_usbFdPos    = 0;
        g_usbFileSize = (size_t)sz;
        _myGen        = g_usbFileGen;
        _size         = (size_t)sz;
        _open         = true;
        // Быстрое синхронное предзаполнение первого блока (16 КБ одним READ10)
        if (g_usbChunkBuf && g_usbRingBuf && g_usbRingCap > 0) {
          size_t first = (g_usbFileSize < USB_AUDIO_PREFILL_SIZE) ? g_usbFileSize : USB_AUDIO_PREFILL_SIZE;
          if (first > USB_AUDIO_CHUNK_SIZE) first = USB_AUDIO_CHUNK_SIZE;
          if (first > g_usbRingCap) first = g_usbRingCap;
          ssize_t n = ::read(fd, g_usbChunkBuf, first);
          if (n > 0) {
            g_usbFdPos += (size_t)n;
            usbRingCopyIn(g_usbChunkBuf, (size_t)n);
          }
          g_usbEofReached = (g_usbWritePos >= g_usbFileSize);
        }
      } else {
        ::close(fd);
      }
    }
    xSemaphoreGive(g_usbStateMutex);
    xSemaphoreGive(g_usbIoMutex);
  }

  ~UsbBufferedFileImpl() override { close(); }

  size_t write(const uint8_t*, size_t) override { return 0; }

  // Неблокирующее чтение: сразу отдаёт доступные байты из кольцевого буфера (или 0).
  size_t read(uint8_t* buf, size_t size) override {
    if (!_open || !buf || size == 0) return 0;
    size_t copied = 0;
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (_open && g_usbFd >= 0 && g_usbFileGen == _myGen && g_usbBufUsed > 0) {
      copied = min(size, g_usbBufUsed);
      usbRingCopyOut(buf, copied);
    }
    xSemaphoreGive(g_usbStateMutex);
    return copied;
  }

  void flush() override {}

  bool seek(uint32_t pos, fs::SeekMode mode) override {
    if (!_open) return false;
    bool ok = false;
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFd >= 0 && g_usbFileGen == _myGen && g_usbRingCap > 0) {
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
            g_usbBufTail = (g_usbBufTail + fwd) % g_usbRingCap;
            g_usbBufUsed -= fwd;
            g_usbBufBackAvail += fwd;
            const size_t backLim = usbBackKeepLimit();
            if (g_usbBufBackAvail > backLim) g_usbBufBackAvail = backLim;
          } else {
            size_t back = g_usbReadPos - t;
            g_usbBufTail = (g_usbBufTail + g_usbRingCap - back) % g_usbRingCap;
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
    if (g_usbFd >= 0 && g_usbFileGen == _myGen) {
      ::close(g_usbFd);
      g_usbFd = -1;
      g_usbFdPos = 0;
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
    if (::stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
      if (g_usbStateMutex) {
        xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
        g_usbStatPath = full;
        g_usbStatSize = (size_t)st.st_size;
        g_usbStatMs   = millis();
        xSemaphoreGive(g_usbStateMutex);
      }
      return true;
    }
    return false;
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

// Блокировка шины USB MSC / FatFS на время opendir/readdir/stat, чтобы
// фоновая задача usbReadAheadTask (приоритет 4) не лезла в FatFS одновременно.
inline void usbAudioIoLock() {
  if (g_usbIoMutex) xSemaphoreTake(g_usbIoMutex, portMAX_DELAY);
}

inline void usbAudioIoUnlock() {
  if (g_usbIoMutex) xSemaphoreGive(g_usbIoMutex);
}

inline size_t usbAudioBufferedBytes() {
  if (!g_usbStateMutex) return 0;
  xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
  size_t used = g_usbBufUsed;
  xSemaphoreGive(g_usbStateMutex);
  return used;
}

// Чтение байт [offset, offset + len) из кольцевого буфера сразу после open(),
// пока декодер ещё не начал читать (g_usbReadPos == 0 && g_usbBufTail == 0).
inline size_t usbAudioPeekAt(size_t offset, uint8_t* dst, size_t len, uint32_t maxWaitMs) {
  if (len == 0 || !g_usbStateMutex || !g_usbRingBuf || g_usbRingCap == 0 || offset + len > g_usbRingCap) {
    return 0;
  }
  const uint32_t start = millis();
  for (;;) {
    xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
    if (g_usbFd < 0 || g_usbReadPos != 0 || g_usbBufTail != 0 || offset >= g_usbFileSize) {
      xSemaphoreGive(g_usbStateMutex);
      return 0;
    }
    size_t want = min(len, g_usbFileSize - offset);
    if (g_usbBufUsed >= offset + want) {
      if (dst != nullptr) memcpy(dst, g_usbRingBuf + offset, want);
      xSemaphoreGive(g_usbStateMutex);
      return want;
    }
    if (g_usbEofReached) {
      size_t avail = (g_usbBufUsed > offset) ? min(want, g_usbBufUsed - offset) : 0;
      if (avail > 0 && dst != nullptr) memcpy(dst, g_usbRingBuf + offset, avail);
      xSemaphoreGive(g_usbStateMutex);
      return avail;
    }
    xSemaphoreGive(g_usbStateMutex);

    if (maxWaitMs == 0 || (uint32_t)(millis() - start) >= maxWaitMs) break;
    vTaskDelay(pdMS_TO_TICKS(5));
  }

  xSemaphoreTake(g_usbStateMutex, portMAX_DELAY);
  size_t avail = 0;
  if (g_usbFd >= 0 && g_usbReadPos == 0 && g_usbBufTail == 0 && offset < g_usbFileSize && g_usbBufUsed > offset) {
    size_t want = min(len, g_usbFileSize - offset);
    avail = min(want, g_usbBufUsed - offset);
    if (avail > 0 && dst != nullptr) memcpy(dst, g_usbRingBuf + offset, avail);
  }
  xSemaphoreGive(g_usbStateMutex);
  return avail;
}
