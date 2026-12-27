#pragma once
#include <Arduino.h>
#include <SD.h>
#include <time.h>

// =========================================================================
// Запись эфира интернет-радио на microSD (/Records/) без перекодирования
// - Пишет сырой поток (MP3 / AAC / OGG) напрямую после снятия ICY-метаданных
// - Кольцевой буфер 128 КБ в PSRAM выделяется только на время записи (0 байт в простое)
// - Имена файлов UTF-8 по тегу трека (с безопасной обрезкой по целым символам!)
// - Автопорезка: при смене StreamTitle (новый трек) ИЛИ каждые 30 минут (если тегов нет)
// - serviceFlush() вызывается в loop() (один поток с SD, без гонок SPI)
// =========================================================================

class RadioRecorder {
public:
  static constexpr uint32_t MAX_SEGMENT_SEC = 1800UL; // автопорезка каждые 30 минут, если нет смены трека

  volatile bool active           = false;
  volatile uint32_t bytesWritten = 0; // байт в текущем файле (или суммарно за сессию)
  unsigned long startedMs        = 0;
  unsigned long segStartedMs     = 0;
  uint32_t splitCount            = 0;
  String fileName;
  String fullPath;
  String lastError;

  bool start(const String& stationName, const String& trackTitle, const String& codecName, bool sdReady) {
    stop();
    lastError = "";
    if (!sdReady) { lastError = "microSD не подключена"; return false; }

    ring_ = (uint8_t*)ps_malloc(RING_SIZE);
    if (!ring_) { lastError = "Недостаточно PSRAM для буфера записи"; return false; }
    head_ = 0;
    tail_ = 0;

    if (!SD.exists("/Records")) {
      if (!SD.mkdir("/Records")) {
        free(ring_); ring_ = nullptr;
        lastError = "Не удалось создать папку /Records на microSD";
        return false;
      }
    }

    stationName_ = stationName;
    codecName_   = codecName;
    curTitle_    = isUsefulTitle_(trackTitle) ? trackTitle : "";
    ext_         = detectExt_(codecName);
    bytesWritten = 0;
    splitCount   = 0;
    startedMs    = millis();

    if (!openSegmentFile_(curTitle_)) {
      free(ring_); ring_ = nullptr;
      return false;
    }

    stopReq_ = false;
    active = true;
    return true;
  }

  // Вызывается при получении нового StreamTitle (автопорезка по трекам)
  void onTrackTitle(const String& newTitle) {
    if (!isRecording() || !isUsefulTitle_(newTitle)) return;
    if (newTitle == curTitle_) return;
    // Если запись только что началась (< 8 сек) и тега ещё не было — просто запоминаем его
    if (curTitle_.isEmpty() && segmentElapsedSec() < 8UL) {
      curTitle_ = newTitle;
      return;
    }
    // Если текущий трек уже пишется >= 8 сек — режем на новый файл!
    if (segmentElapsedSec() >= 8UL) {
      pendingSplitTitle_ = newTitle;
      splitReq_ = true;
    }
  }

  void requestStop() {
    if (active) stopReq_ = true;
  }

  void stop() {
    bool wasActive = active;
    active = false;
    stopReq_ = false;
    splitReq_ = false;
    flushAvailable_(true);
    if (file_) {
      file_.flush();
      file_.close();
    }
    if (wasActive && segBytes_ == 0 && fullPath.length() > 0) {
      SD.remove(fullPath.c_str());
    }
    if (ring_) {
      free(ring_);
      ring_ = nullptr;
    }
    head_ = tail_ = 0;
    segBytes_ = 0;
  }

  // Неблокирующая запись из audio_raw_stream_chunk() (audio.loop)
  void pushChunk(const uint8_t* data, size_t len) {
    if (!active || stopReq_ || !ring_ || !data || len == 0) return;
    uint32_t h = head_;
    uint32_t t = tail_;
    uint32_t used = (h >= t) ? (h - t) : (RING_SIZE - t + h);
    uint32_t freeSp = (RING_SIZE - 1) - used;
    if (len > freeSp) len = freeSp;
    if (len == 0) return;

    uint32_t first = min((uint32_t)len, RING_SIZE - h);
    memcpy(ring_ + h, data, first);
    if (len > first) memcpy(ring_, data + first, len - first);
    head_ = (h + len) % RING_SIZE;
  }

  // Вызывается в loop() (тот же поток, что и все операции с SD)
  void serviceFlush() {
    if (!active) return;
    if (stopReq_) {
      stop();
      return;
    }
    flushAvailable_(false);

    // Автопорезка по смене трека или по таймеру 30 минут
    bool timeSplit = (segmentElapsedSec() >= MAX_SEGMENT_SEC);
    if (splitReq_ || timeSplit) {
      String nextTitle = splitReq_ ? pendingSplitTitle_ : curTitle_;
      splitReq_ = false;
      pendingSplitTitle_ = "";
      rotateSegment_(nextTitle);
    }
  }

  bool isRecording() const {
    return active && !stopReq_;
  }

  uint32_t elapsedSec() const {
    return isRecording() ? (uint32_t)((millis() - startedMs) / 1000UL) : 0;
  }

  uint32_t segmentElapsedSec() const {
    return isRecording() ? (uint32_t)((millis() - segStartedMs) / 1000UL) : 0;
  }

private:
  static constexpr uint32_t RING_SIZE = 131072; // 128 КБ в PSRAM
  uint8_t* ring_ = nullptr;
  volatile uint32_t head_ = 0;
  volatile uint32_t tail_ = 0;
  volatile bool stopReq_  = false;
  volatile bool splitReq_ = false;
  File file_;
  unsigned long lastFlushMs_ = 0;
  uint32_t segBytes_ = 0;
  String stationName_;
  String codecName_;
  String curTitle_;
  String pendingSplitTitle_;
  String ext_ = "mp3";

  static bool isUsefulTitle_(const String& t) {
    if (t.length() < 3) return false;
    if (t.startsWith("Подключение") || t.startsWith("Неверный URL") || t == "—") return false;
    return true;
  }

  static String detectExt_(const String& codecName) {
    String cLo = codecName; cLo.toLowerCase();
    if (cLo.indexOf("aac") >= 0) return "aac";
    if (cLo.indexOf("ogg") >= 0 || cLo.indexOf("vorbis") >= 0 || cLo.indexOf("opus") >= 0) return "ogg";
    if (cLo.indexOf("flac") >= 0) return "flac";
    return "mp3";
  }

  // Безопасная очистка и обрезка по целым UTF-8 символам (никогда не режет кириллицу пополам!)
  static String sanitizeUtf8Name_(const String& raw, size_t maxChars) {
    String out;
    out.reserve(min(raw.length(), maxChars * 2));
    size_t chars = 0;
    size_t i = 0;
    const size_t n = raw.length();
    while (i < n && chars < maxChars) {
      uint8_t b = (uint8_t)raw[i];
      if (b < 0x80) {
        char c = (char)b;
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
          if (out.length() > 0 && out[out.length() - 1] != ' ') out += ' ';
        } else if (b >= 0x20) {
          out += c;
        }
        i++;
        chars++;
      } else {
        // Определяем длину UTF-8 последовательности
        size_t seqLen = 1;
        if ((b & 0xE0) == 0xC0) seqLen = 2;
        else if ((b & 0xF0) == 0xE0) seqLen = 3;
        else if ((b & 0xF8) == 0xF0) seqLen = 4;
        if (i + seqLen > n) break;
        bool valid = true;
        for (size_t k = 1; k < seqLen; ++k) {
          if (((uint8_t)raw[i + k] & 0xC0) != 0x80) { valid = false; break; }
        }
        if (valid) {
          for (size_t k = 0; k < seqLen; ++k) out += raw[i + k];
          chars++;
        }
        i += seqLen;
      }
    }
    out.trim();
    while (out.endsWith(".") || out.endsWith(" ")) out.remove(out.length() - 1);
    return out.length() >= 2 ? out : String("Radio");
  }

  void writeId3v2Title_(const String& title, const String& station) {
    if (ext_ != "mp3" || !file_ || title.isEmpty()) return;
    // Компактный ID3v2.3 тег с UTF-8 (encoding=3) для TIT2 и TALB
    auto buildFrame = [](const char* id4, const String& text) -> String {
      uint32_t fsz = 1 + text.length();
      String fr;
      fr.reserve(10 + fsz);
      fr += id4[0]; fr += id4[1]; fr += id4[2]; fr += id4[3];
      fr += (char)((fsz >> 24) & 0xFF);
      fr += (char)((fsz >> 16) & 0xFF);
      fr += (char)((fsz >> 8) & 0xFF);
      fr += (char)(fsz & 0xFF);
      fr += (char)0; fr += (char)0; // flags
      fr += (char)3; // UTF-8
      fr += text;
      return fr;
    };
    String frames = buildFrame("TIT2", title);
    if (station.length() > 0) frames += buildFrame("TALB", station);
    uint32_t sz = frames.length();
    uint8_t hdr[10] = {
      'I', 'D', '3', 4, 0, 0, // ID3v2.4 (нативная поддержка UTF-8)
      (uint8_t)((sz >> 21) & 0x7F),
      (uint8_t)((sz >> 14) & 0x7F),
      (uint8_t)((sz >> 7) & 0x7F),
      (uint8_t)(sz & 0x7F)
    };
    file_.write(hdr, 10);
    file_.write((const uint8_t*)frames.c_str(), frames.length());
  }

  bool openSegmentFile_(const String& trackTitle) {
    char tsBuf[24];
    struct tm tmNow;
    bool hasTime = getLocalTime(&tmNow, 5);
    if (hasTime) {
      if (isUsefulTitle_(trackTitle)) {
        snprintf(tsBuf, sizeof(tsBuf), "%02d%02d%02d", tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec);
      } else {
        snprintf(tsBuf, sizeof(tsBuf), "%04d%02d%02d_%02d%02d%02d",
                 tmNow.tm_year + 1900, tmNow.tm_mon + 1, tmNow.tm_mday,
                 tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec);
      }
    } else {
      snprintf(tsBuf, sizeof(tsBuf), "%lu", (unsigned long)(millis() / 1000UL));
    }

    String baseName = isUsefulTitle_(trackTitle)
      ? sanitizeUtf8Name_(trackTitle, 42)
      : sanitizeUtf8Name_(stationName_, 28);

    fileName = baseName + "_" + String(tsBuf) + "." + ext_;
    fullPath = "/Records/" + fileName;
    file_ = SD.open(fullPath.c_str(), FILE_WRITE);
    if (!file_) {
      // Фоллбек на короткое ASCII-имя
      snprintf(tsBuf, sizeof(tsBuf), "R%07lu", (unsigned long)(millis() % 10000000UL));
      fileName = String(tsBuf) + "." + ext_;
      fullPath = "/Records/" + fileName;
      file_ = SD.open(fullPath.c_str(), FILE_WRITE);
    }
    if (!file_) {
      lastError = "Не удалось создать файл на microSD";
      return false;
    }

    segBytes_ = 0;
    segStartedMs = millis();
    lastFlushMs_ = segStartedMs;
    if (isUsefulTitle_(trackTitle)) {
      writeId3v2Title_(trackTitle, stationName_);
    }
    return true;
  }

  void rotateSegment_(const String& nextTitle) {
    flushAvailable_(true);
    if (file_) {
      file_.flush();
      file_.close();
    }
    if (segBytes_ == 0 && fullPath.length() > 0) {
      SD.remove(fullPath.c_str());
    }
    curTitle_ = nextTitle;
    if (openSegmentFile_(curTitle_)) {
      splitCount++;
    } else {
      active = false;
    }
  }

  void flushAvailable_(bool drainAll) {
    if (!ring_ || !file_) return;
    uint32_t h = head_;
    uint32_t t = tail_;
    uint32_t avail = (h >= t) ? (h - t) : (RING_SIZE - t + h);
    if (!drainAll && avail < 4096 && (millis() - lastFlushMs_ < 1200UL)) return;

    uint32_t writtenNow = 0;
    while (avail > 0 && (drainAll || writtenNow < 8192)) {
      uint32_t chunk = min(avail, RING_SIZE - t);
      if (!drainAll && chunk > 4096) chunk = 4096;
      size_t w = file_.write(ring_ + t, chunk);
      if (w == 0) {
        lastError = "Ошибка записи на microSD";
        stopReq_ = true;
        break;
      }
      t = (t + (uint32_t)w) % RING_SIZE;
      tail_ = t;
      bytesWritten += (uint32_t)w;
      segBytes_    += (uint32_t)w;
      writtenNow   += (uint32_t)w;
      avail = (h >= t) ? (h - t) : (RING_SIZE - t + h);
    }
    if (writtenNow > 0 && (millis() - lastFlushMs_ >= 3000UL)) {
      file_.flush();
      lastFlushMs_ = millis();
    }
  }
};
