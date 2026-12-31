#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <LittleFS.h>
#include <SD.h>
#include <fcntl.h>
#include <unistd.h>
#include <esp_heap_caps.h>
#include <atomic>
#include <vector>
#include "iptv_clock.h"

extern "C" {
#include "ih264_typedefs.h"
#include "iv.h"
#include "ivd.h"
#include "ih264d.h"
#include "ih264d_s3.h"
}

// 0 возвращает полную обработку межкадровых поправок и всех строк RGB.
#ifndef IPTV_FAST_VIDEO
#define IPTV_FAST_VIDEO 1
#endif

// Q13 keeps the fast display path, but reconstructs reference pictures
// with both predictors and all coded coefficients. Set to 1 for H13.
#ifndef IPTV_COARSE_PREDICTION
#define IPTV_COARSE_PREDICTION 0
#endif

#ifndef IPTV_ATS247_DEGRADE
#define IPTV_ATS247_DEGRADE 0
#endif

struct TvChannel {
  String name;
  String url;
};

class IptvSource {
public:
  std::vector<TvChannel> channels;
  int currentIndex = 0;

  volatile bool active = false;
  volatile bool stopRequested = false;
  volatile bool connecting = false;
  volatile bool audioSrvReady = false;    // локальный AAC-мост слушает порт 8089
  volatile uint32_t audioSrvRestarts = 0; // счётчик переподключений audioI2S к мосту
  volatile uint32_t frameSeq = 0;
  std::atomic<uint32_t> displayedSeq{0};
  volatile uint16_t videoW = 0;
  volatile uint16_t videoH = 0;
  volatile uint16_t videoOffY = 0;
  volatile uint16_t videoDstH = 240;
  volatile float currentFps = 0.0f;
  // Диагностика декодера (печатается раз в сегмент)
  volatile uint32_t dbgAu = 0, dbgSkipNonRef = 0, dbgSkipIdr = 0, dbgOut = 0, dbgErr = 0, dbgNoOut = 0;
  volatile uint32_t dbgLastErr = 0;
  volatile float lastDecodeMs = 0.0f;     // среднее время декодирования I/P-кадра (мс)
  volatile float lastRenderMs = 0.0f;     // среднее время YUV->RGB565 (мс)
  volatile float lastDownloadMs = 0.0f;   // время скачивания одного TS-сегмента (мс)
  volatile float lastSegWaitMs = 0.0f;    // время ожидания/обновления плейлиста (мс)
  String statusText = "";
  String activeMediaUrl = "";

  // Режим локального .ts видеофайла (microSD / USB)
  volatile bool localFileMode = false;
  bool localIsUsb = false;
  String localFilePath = "";
  String localFileName = "";
  volatile bool localEof = false;
  volatile bool localFinished = false;
  volatile uint32_t localFileSize = 0;
  volatile uint32_t localBytesRead = 0;

  // Готовый RGB565 для DMA. Дополнительные буферы принадлежат DecCtx.
  uint16_t* frontBuf = nullptr;
  SemaphoreHandle_t bufMutex = nullptr;
  SemaphoreHandle_t audMutex = nullptr;
  SemaphoreHandle_t segMutex = nullptr;
  volatile uint32_t bufSwapCount = 0;
  std::atomic<unsigned> workers{0};
  bool cleanupPending = false;
  TaskHandle_t dlWithCaps = nullptr;
  TaskHandle_t audioWithCaps = nullptr;
  TaskHandle_t videoWithCaps = nullptr;

  // Двойной PSRAM-буфер HLS-сегментов:
  // iptvDlTask (Core 0) качает следующий .ts и сразу кладёт 100% AAC в audRing,
  // пока iptvVideo (Core 1) декодирует текущий .ts.
  static constexpr size_t SEG_CAP = 532480; // 520 КБ на слот (сегменты Wink ~506 КБ)
  struct SegSlot {
    uint8_t* data = nullptr;
    size_t   len  = 0;
    uint32_t seq  = 0;
    unsigned long audioStartMs = 0; // запасной таймер для потоков без PTS
    uint32_t keys[24];
    unsigned keyCount = 0;
    uint32_t endPts = 0;
    bool timed = false;
    bool     ready = false;
    bool     decoding = false;
  };
  SegSlot segSlots[2];
  volatile uint32_t segSeqCounter = 0;
  uint32_t nextStartMs = 0;
  volatile uint32_t firstAudioPushMs = 0;
  TvTime::AudioIndex audioIndex;
  uint32_t audioWritten = 0, streamBase = 0;
  std::atomic<uint32_t> clockPts{0}, clockMs{0};
  std::atomic<int32_t> advanceMs{-90};
  uint32_t frontPts = 0;
  bool frontTimed = false;

  // Вызывается после расходования сжатых данных, до запроса очередного кадра AAC.
  void updateAudioClock(uint32_t consumed, uint32_t pending, uint32_t rate) {
    if (!active || !rate || xSemaphoreTake(audMutex, 0) != pdTRUE) return;
    uint32_t pts;
    if (audioIndex.lookup(streamBase + consumed, pts)) {
      clockPts.store(pts - (uint64_t(pending) * 90000 / rate));
      clockMs.store(millis());
    }
    xSemaphoreGive(audMutex);
  }

  bool audioPosition(uint32_t& pts) const {
    uint32_t tick = clockMs.load();
    uint32_t age = millis() - tick;
    if (!tick || age > 650) return false;
    pts = clockPts.load() + age * 90;
    return true;
  }

  // Кольцевой PSRAM-буфер для чистого AAC ADTS / MP3 (192 КБ ≈ 15 сек запаса)
  static constexpr size_t AUD_RING_SIZE = 196608;
  uint8_t* audRing = nullptr;
  volatile size_t audHead = 0;
  volatile size_t audTail = 0;
  volatile bool audIsMp3 = false;

  void begin() {
    if (!bufMutex) bufMutex = xSemaphoreCreateMutex();
    if (!audMutex) audMutex = xSemaphoreCreateMutex();
    if (!segMutex) segMutex = xSemaphoreCreateMutex();
    initYuvTables();
    loadChannels();
  }

  void loadDefaultChannels() {
    channels.clear();
    static const char* kDef[][2] = {
      {"Первый канал",   "https://zabava-htlive.cdn.ngenix.net/hls/CH_1TVSD/variant.m3u8"},
      {"Россия 1",       "https://zabava-htlive.cdn.ngenix.net/hls/CH_RUSSIA1/variant.m3u8"},
      {"Матч ТВ",        "https://zabava-htlive.cdn.ngenix.net/hls/CH_MATCHTV/variant.m3u8"},
      {"НТВ",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_NTV/variant.m3u8"},
      {"Пятый канал",    "https://zabava-htlive.cdn.ngenix.net/hls/CH_5TV/variant.m3u8"},
      {"Россия К",       "https://zabava-htlive.cdn.ngenix.net/hls/CH_RUSSIAK/variant.m3u8"},
      {"Россия 24",      "https://zabava-htlive.cdn.ngenix.net/hls/CH_RUSSIA24/variant.m3u8"},
      {"Карусель",       "https://zabava-htlive.cdn.ngenix.net/hls/CH_KARUSEL/variant.m3u8"},
      {"ОТР",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_OTR/variant.m3u8"},
      {"ТВЦ",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_TVC/variant.m3u8"},
      {"РЕН ТВ",         "https://zabava-htlive.cdn.ngenix.net/hls/CH_RENTV/variant.m3u8"},
      {"Спас",           "https://zabava-htlive.cdn.ngenix.net/hls/CH_SPAS/variant.m3u8"},
      {"СТС",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_STS/variant.m3u8"},
      {"Домашний",       "https://zabava-htlive.cdn.ngenix.net/hls/CH_DOMASHNIY/variant.m3u8"},
      {"ТВ-3",           "https://zabava-htlive.cdn.ngenix.net/hls/CH_TV3/variant.m3u8"},
      {"Пятница!",       "https://zabava-htlive.cdn.ngenix.net/hls/CH_PYATNIZZA/variant.m3u8"},
      {"Звезда",         "https://zabava-htlive.cdn.ngenix.net/hls/CH_ZVEZDA/variant.m3u8"},
      {"Мир",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_MIR/variant.m3u8"},
      {"ТНТ",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_TNT/variant.m3u8"},
      {"Муз-ТВ",         "https://zabava-htlive.cdn.ngenix.net/hls/CH_MUZTV/variant.m3u8"},
      {"2x2",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_2X2/variant.m3u8"},
      {"Че!",            "https://zabava-htlive.cdn.ngenix.net/hls/CH_PERETZ/variant.m3u8"}
    };
    for (size_t i = 0; i < sizeof(kDef) / sizeof(kDef[0]); ++i) {
      channels.push_back({String(kDef[i][0]), String(kDef[i][1])});
    }
  }

  void loadChannels() {
    channels.clear();
    if (LittleFS.exists("/iptv.txt")) {
      File f = LittleFS.open("/iptv.txt", "r");
      if (f) {
        while (f.available()) {
          String line = f.readStringUntil('\n');
          line.trim();
          int sep = line.indexOf('|');
          if (sep > 0) {
            String nm = line.substring(0, sep);
            String ur = line.substring(sep + 1);
            nm.trim(); ur.trim();
            if (nm.length() && ur.startsWith("http")) channels.push_back({nm, ur});
          }
        }
        f.close();
      }
    }
    if (channels.empty()) loadDefaultChannels();
    if (currentIndex < 0 || currentIndex >= (int)channels.size()) currentIndex = 0;
  }

  void saveChannels() {
    File f = LittleFS.open("/iptv.txt", "w");
    if (!f) return;
    for (const auto& c : channels) {
      f.print(c.name); f.print('|'); f.println(c.url);
    }
    f.close();
  }

  String currentName() const {
    if (localFileMode) return localFileName.length() ? localFileName : "Видео";
    if (currentIndex >= 0 && currentIndex < (int)channels.size()) return channels[currentIndex].name;
    return "Нет каналов";
  }

  inline size_t audioBuffered() const {
    size_t h = audHead, t = audTail;
    return (h >= t) ? (h - t) : (AUD_RING_SIZE - t + h);
  }

  inline void pushAudioBytes(const uint8_t* data, size_t len, bool timed = false, uint32_t pts = 0) {
    if (!audRing || !data || len == 0) return;
    if (audMutex && xSemaphoreTake(audMutex, pdMS_TO_TICKS(50)) != pdTRUE) return;
    if (timed) audioIndex.add(audioWritten, pts);
    if (!firstAudioPushMs) firstAudioPushMs = millis();
    audioWritten += len;
    size_t h = audHead;
    size_t t = audTail;
    size_t freeSpace = (t > h) ? (t - h - 1) : (AUD_RING_SIZE - (h - t) - 1);
    if (len > freeSpace) {
      size_t drop = len - freeSpace;
      t = (t + drop) % AUD_RING_SIZE;
      audTail = t;
    }
    size_t first = min(len, AUD_RING_SIZE - h);
    memcpy(audRing + h, data, first);
    if (len > first) memcpy(audRing, data + first, len - first);
    audHead = (h + len) % AUD_RING_SIZE;
    if (audMutex) xSemaphoreGive(audMutex);
  }

  inline size_t popAudioBytes(uint8_t* dst, size_t maxLen) {
    if (!audRing || !dst || maxLen == 0) return 0;
    if (audMutex && xSemaphoreTake(audMutex, pdMS_TO_TICKS(20)) != pdTRUE) return 0;
    size_t h = audHead;
    size_t t = audTail;
    if (h == t) {
      if (audMutex) xSemaphoreGive(audMutex);
      return 0;
    }
    size_t avail = (h >= t) ? (h - t) : (AUD_RING_SIZE - t + h);
    size_t n = min(avail, maxLen);
    size_t first = min(n, AUD_RING_SIZE - t);
    memcpy(dst, audRing + t, first);
    if (n > first) memcpy(dst + first, audRing, n - first);
    audTail = (t + n) % AUD_RING_SIZE;
    if (audMutex) xSemaphoreGive(audMutex);
    return n;
  }

  static String resolveUrl(const String& baseUrl, const String& rel) {
    if (rel.startsWith("http://") || rel.startsWith("https://")) return rel;
    if (rel.startsWith("/")) {
      int p = baseUrl.indexOf("://");
      if (p > 0) {
        int sl = baseUrl.indexOf('/', p + 3);
        if (sl > 0) return baseUrl.substring(0, sl) + rel;
        return baseUrl + rel;
      }
    }
    int q = baseUrl.indexOf('?');
    String clean = (q > 0) ? baseUrl.substring(0, q) : baseUrl;
    int lastSl = clean.lastIndexOf('/');
    if (lastSl > 0) return clean.substring(0, lastSl + 1) + rel;
    return rel;
  }

  static String toPlainHttp(const String& url) {
    if (url.startsWith("https://")) return String("http://") + url.substring(8);
    return url;
  }

  static bool fetchText(const String& url, String& out, int timeoutMs = 6000) {
    out = "";
    String reqUrl = toPlainHttp(url);
    HTTPClient http;
    http.setConnectTimeout(4500);
    http.setTimeout(timeoutMs);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0");
    int code = -1;
    if (reqUrl.startsWith("https://")) {
      WiFiClientSecure sec;
      sec.setInsecure();
      if (http.begin(sec, reqUrl)) {
        code = http.GET();
        if (code == 200) out = http.getString();
        http.end();
      }
    } else {
      WiFiClient plain;
      if (http.begin(plain, reqUrl)) {
        code = http.GET();
        if (code == 200) out = http.getString();
        http.end();
      }
    }
    if (code != 200) {
      Serial.printf("[TV] fetchText code=%d dram=%uK url=%s\n", code,
                    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                    reqUrl.c_str());
    }
    return (code == 200 && out.length() > 8);
  }

  static String pickLowestVariant(const String& masterUrl, const String& body) {
    if (body.indexOf("#EXT-X-STREAM-INF") < 0) return masterUrl;
    uint32_t bestBw = 0xFFFFFFFFUL;
    String bestUri = "";
    int pos = 0;
    while (pos < (int)body.length()) {
      int nl = body.indexOf('\n', pos);
      if (nl < 0) nl = body.length();
      String line = body.substring(pos, nl);
      pos = nl + 1;
      line.trim();
      if (line.startsWith("#EXT-X-STREAM-INF:")) {
        uint32_t bw = 9999999UL;
        int bp = line.indexOf("BANDWIDTH=");
        if (bp >= 0) bw = (uint32_t)line.substring(bp + 10).toInt();
        while (pos < (int)body.length()) {
          int nl2 = body.indexOf('\n', pos);
          if (nl2 < 0) nl2 = body.length();
          String uri = body.substring(pos, nl2);
          pos = nl2 + 1;
          uri.trim();
          if (uri.length() && !uri.startsWith("#")) {
            if (bw < bestBw) {
              bestBw = bw;
              bestUri = resolveUrl(masterUrl, uri);
            }
            break;
          }
        }
      }
    }
    return bestUri.length() ? bestUri : masterUrl;
  }

  bool startChannel(int idx, String& outLocalAudioUrl) {
    if (!stop()) return false;
    if (channels.empty()) return false;
    currentIndex = constrain(idx, 0, (int)channels.size() - 1);
    localFileMode = false;
    localFilePath = "";
    localFileName = "";
    localEof = false;
    localFinished = false;
    localFileSize = 0;
    localBytesRead = 0;
    activeMediaUrl = channels[currentIndex].url;
    statusText = "Подключение к каналу...";
    return startPlaybackInternal(outLocalAudioUrl);
  }

  bool startLocalFile(bool isUsb, const String& path, const String& name, String& outLocalAudioUrl) {
    if (!stop()) return false;
    if (path.isEmpty()) return false;
    localFileMode = true;
    localIsUsb = isUsb;
    localFilePath = path;
    localFileName = name.length() ? name : path;
    localEof = false;
    localFinished = false;
    localFileSize = 0;
    localBytesRead = 0;
    activeMediaUrl = path;
    statusText = "Открытие видео...";
    return startPlaybackInternal(outLocalAudioUrl);
  }

  bool startPlaybackInternal(String& outLocalAudioUrl) {
    if (!bufMutex) bufMutex = xSemaphoreCreateMutex();
    if (!audMutex) audMutex = xSemaphoreCreateMutex();
    if (!segMutex) segMutex = xSemaphoreCreateMutex();

    connecting = true;
    videoW = 0; videoH = 0; videoOffY = 0; videoDstH = 240; currentFps = 0.0f;
    lastDecodeMs = lastRenderMs = lastDownloadMs = lastSegWaitMs = 0.0f;
    audioSrvReady = false;
    audioSrvRestarts = 0;

    if (!frontBuf) frontBuf = (uint16_t*)heap_caps_aligned_calloc(64, 320 * 240, sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!audRing)  audRing  = (uint8_t*)heap_caps_malloc(AUD_RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    for (int i = 0; i < 2; ++i) {
      if (!segSlots[i].data) segSlots[i].data = (uint8_t*)heap_caps_malloc(SEG_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      segSlots[i].len = 0;
      segSlots[i].seq = 0;
      segSlots[i].ready = false;
      segSlots[i].decoding = false;
    }
    if (!bufMutex || !audMutex || !segMutex || !frontBuf || !audRing || !segSlots[0].data || !segSlots[1].data) {
      connecting = false;
      statusText = "Нет PSRAM";
      stop();
      return false;
    }
    memset(frontBuf, 0, 320 * 240 * 2);
    audHead = audTail = 0;
    audIsMp3 = false;
    tsPmtPid = -1; tsVideoPid = -1; tsAudioPid = -1;
    segSeqCounter = 0;
    firstAudioPushMs = 0;
    nextStartMs = 0;
    frontTimed = false;
    displayedSeq.store(0);
    audioIndex.reset();
    audioWritten = streamBase = 0;
    clockMs.store(0);
    advanceMs.store(localFileMode ? 0 : -90);

    stopRequested = false;
    active = true;
    statusText = localFileMode ? "Чтение видео..." : "Загрузка эфира...";
    bufSwapCount = 0;

    // Основные задачи:
    //  - iptvAudSrv (Core 0, 6 КБ DRAM, prio 2): локальный HTTP-мост AAC/MP3 для audioI2S
    //  - iptvDl     (Core 0, 8 КБ PSRAM, prio 1): фоновая закачка .ts + мгновенный AAC в audRing
    //  - iptvVideo  (Core 1): H.264, по возможности с параллельным рендером на Core 0
    auto spawn = [&](TaskFunction_t fn, const char* name, uint32_t stack, int priority, int core) {
      ++workers;
      if (xTaskCreatePinnedToCore(fn, name, stack, this, priority, nullptr, core) == pdPASS) return true;
      --workers;
      return false;
    };
    ++workers;
    if (xTaskCreatePinnedToCoreWithCaps(dlTaskTrampoline, "iptvDl", 8192, this, 1, &dlWithCaps, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
      --workers;
      dlWithCaps = nullptr;
    }
    ++workers;
    if (xTaskCreatePinnedToCoreWithCaps(audioSrvTrampoline, "iptvAudSrv", 6144, this, 2, &audioWithCaps, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
      --workers;
      audioWithCaps = nullptr;
    }
    ++workers;
    if (xTaskCreatePinnedToCoreWithCaps(videoTaskTrampoline, "iptvVideo", 10240, this, 1, &videoWithCaps, 1,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
      --workers;
      videoWithCaps = nullptr;
    }
    if ((!dlWithCaps && !spawn(dlTaskTrampoline, "iptvDl", 8192, 1, 0)) ||
        (!audioWithCaps && !spawn(audioSrvTrampoline, "iptvAudSrv", 6144, 2, 0)) ||
        (!videoWithCaps && !spawn(videoTaskTrampoline, "iptvVideo", 10240, 1, 1))) {
      statusText = "Нет памяти для задач ТВ";
      stop();
      return false;
    }
    outLocalAudioUrl = "http://127.0.0.1:8089/tv.aac";
    return true;
  }

  bool stop() {
    stopRequested = true;
    active = false;
    audioSrvReady = false;
    unsigned long t0 = millis();
    while (workers.load() || (audioWithCaps && eTaskGetState(audioWithCaps) != eSuspended) ||
           (videoWithCaps && eTaskGetState(videoWithCaps) != eSuspended) ||
           (dlWithCaps && eTaskGetState(dlWithCaps) != eSuspended)) {
      // HTTP GET может ждать дольше 5 с. Нельзя освобождать буферы под работающей задачей.
      if (millis() - t0 >= 5000UL) {
        cleanupPending = true;
        statusText = "Остановка ТВ...";
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (videoWithCaps) {
      vTaskDeleteWithCaps(videoWithCaps);
      videoWithCaps = nullptr;
    }
    if (audioWithCaps) {
      vTaskDeleteWithCaps(audioWithCaps);
      audioWithCaps = nullptr;
    }
    if (dlWithCaps) {
      vTaskDeleteWithCaps(dlWithCaps);
      dlWithCaps = nullptr;
    }
    cleanupPending = false;
    if (frontBuf) { heap_caps_free(frontBuf); frontBuf = nullptr; }
    if (audRing)  { heap_caps_free(audRing);  audRing  = nullptr; }
    for (int i = 0; i < 2; ++i) {
      if (segSlots[i].data) { heap_caps_free(segSlots[i].data); segSlots[i].data = nullptr; }
      segSlots[i].len = 0;
      segSlots[i].ready = false;
      segSlots[i].decoding = false;
    }
    audHead = audTail = 0;
    connecting = false;
    localEof = false;
    localFinished = false;
    frameSeq = 0;
    videoW = 0; videoH = 0; currentFps = 0.0f;
    lastDecodeMs = lastRenderMs = lastDownloadMs = lastSegWaitMs = 0.0f;
    audioSrvRestarts = 0;
    return true;
  }

private:
  static inline uint32_t sAllocCount = 0;
  static inline int32_t  sAllocFailSz = 0;
  static inline uint32_t sAllocIntBytes = 0;
  static inline uint32_t sAllocPsramBytes = 0;

  static inline bool sYuvInit = false;
  static inline int16_t sC[256];
  static inline int16_t sRV[256];
  static inline int16_t sGU[256];
  static inline int16_t sGV[256];
  static inline int16_t sBU[256];
  // Готовые каналы RGB565 с порядком байтов для DMA. Y+UV от -258 до 534.
  static constexpr int COLOR_BIAS = 260;
  static inline uint8_t sRed[800], sBlue[800];
  static inline uint16_t sGreen[800];

  static void initYuvTables() {
    if (sYuvInit) return;
    for (int i = 0; i < 256; ++i) {
      int y = i - 16;
      sC[i]  = (int16_t)((y > 0) ? ((298 * y + 128) >> 8) : 0);
      int d = i - 128;
      sRV[i] = (int16_t)((409 * d) >> 8);
      sGU[i] = (int16_t)((-100 * d) >> 8);
      sGV[i] = (int16_t)((-208 * d) >> 8);
      sBU[i] = (int16_t)((516 * d) >> 8);
    }
    for (int i = 0; i < 800; ++i) {
      int v = constrain(i - COLOR_BIAS, 0, 255);
      sRed[i] = v & 0xF8;
      sGreen[i] = __builtin_bswap16((v & 0xFC) << 3);
      sBlue[i] = v >> 3;
    }
    sYuvInit = true;
  }

  // LibAvc allocates its handle followed by the main decoder state.
  // Reserve internal space for that state and the small working tables.
  static void* avcAlignedAlloc(void* /*ctxt*/, WORD32 alignment, WORD32 size) {
    if (size <= 0) size = 16;
    const size_t al = alignment < 16 ? 16 : size_t(alignment);
    constexpr uint32_t local = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    constexpr uint32_t external = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    const bool state = (sAllocCount == 1);
    const size_t total = size_t(size);
    void* raw = nullptr;
    if ((state || size <= 2500) &&
        heap_caps_get_free_size(local) > 23 * 1024 + total + al) {
      raw = heap_caps_aligned_alloc(al, total, local);
    }
    bool usedInt = (raw != nullptr);
    if (!raw) raw = heap_caps_aligned_alloc(al, total, external);
    if (!raw && total + al < heap_caps_get_largest_free_block(local)) {
      raw = heap_caps_aligned_alloc(al, total, local);
      usedInt = (raw != nullptr);
    }
    if (!raw) {
      sAllocFailSz = size;
      Serial.printf("[TVMEM] FAIL size=%d freePs=%uK maxPs=%uK freeInt=%uK\n", (int)size,
                    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
                    (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024),
                    (unsigned)(heap_caps_get_free_size(local) / 1024));
      return nullptr;
    }
    if (size >= 32768) {
      static int bigLog = 0;
      if (bigLog < 40) { bigLog++; Serial.printf("[TVMEM] big alloc %d B (ps=%d) freePs=%uK\n", (int)size, (int)!usedInt, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024)); }
    }
    sAllocCount++;
    if (usedInt) sAllocIntBytes += (uint32_t)total;
    else         sAllocPsramBytes += (uint32_t)total;
    return raw;
  }

  static void avcAlignedFree(void* /*ctxt*/, void* ptr) {
    heap_caps_free(ptr);
  }

  // --- Локальный HTTP-сервер AAC (127.0.0.1:8089) на Core 0 ---
  static void audioSrvTrampoline(void* arg) {
    IptvSource* self = static_cast<IptvSource*>(arg);
    self->runAudioServer();
    const bool withCaps = (self->audioWithCaps != nullptr);
    --self->workers;
    if (withCaps) vTaskSuspend(nullptr);
    else vTaskDelete(nullptr);
  }

  void runAudioServer() {
    WiFiServer srv(8089);
    srv.begin();
    srv.setNoDelay(true);
    srv.setTimeout(2);
    audioSrvReady = true;
    uint8_t chunk[2048];

    while (!stopRequested) {
      WiFiClient cli = srv.accept();
      if (!cli) {
        vTaskDelay(pdMS_TO_TICKS(15));
        continue;
      }
      cli.setNoDelay(true);
      cli.setTimeout(2);
      unsigned long wt = millis();
      while (cli.connected() && !cli.available() && (millis() - wt) < 1000UL && !stopRequested) {
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      while (cli.available()) cli.read();

      xSemaphoreTake(audMutex, portMAX_DELAY);
      streamBase = audioWritten - audioBuffered();
      clockMs.store(0);
      xSemaphoreGive(audMutex);
      audioSrvRestarts++;
      const char* ctype = audIsMp3 ? "audio/mpeg" : "audio/aac";
      char hdr[160];
      snprintf(hdr, sizeof(hdr),
               "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nConnection: close\r\n\r\n", ctype);
      cli.write((const uint8_t*)hdr, strlen(hdr));

      unsigned long lastSentMs = millis();
      while (!stopRequested && cli.connected()) {
        // Дать декодеру время заполнить очередь переупорядочивания первых кадров.
        const unsigned long preDelay = localFileMode ? 220UL : 900UL;
        if (audioBuffered() && millis() - firstAudioPushMs < preDelay) {
          vTaskDelay(pdMS_TO_TICKS(10));
          continue;
        }
        size_t got = popAudioBytes(chunk, sizeof(chunk));
        if (got > 0) {
          size_t sent = 0;
          while (sent < got && !stopRequested) {
            size_t wr = cli.write(chunk + sent, got - sent);
            if (!wr) break;
            sent += wr;
          }
          if (sent != got) break;
          lastSentMs = millis();
        } else {
          if (localFileMode && localEof) break;
          if (millis() - lastSentMs > 12000UL) break;
          vTaskDelay(pdMS_TO_TICKS(6));
        }
      }
      cli.stop();
    }
    audioSrvReady = false;
    srv.end();
  }

  // Все срезы одного кадра имеют одинаковый признак IDR.
  static bool isIdrAccessUnit(const uint8_t* data, size_t len) {
    size_t i = 0;
    while (i + 4 < len) {
      if (data[i] == 0x00 && data[i + 1] == 0x00) {
        size_t hdrOff = 0;
        if (data[i + 2] == 0x01) hdrOff = i + 3;
        else if (data[i + 2] == 0x00 && i + 4 < len && data[i + 3] == 0x01) hdrOff = i + 4;
        if (hdrOff > 0 && hdrOff < len) {
          uint8_t ntype = data[hdrOff] & 0x1F;
          if (ntype == 5) return true;
          if (ntype >= 1 && ntype <= 4) return false;
          i = hdrOff + 1;
          continue;
        }
      }
      i++;
    }
    return false;
  }

  // --- Быстрый C++ префильтр не-опорных B-кадров (nal_ref_idc == 0) ---
  // В потоках Wink ~48% кадров (72 из 150 в 6-сек сегменте) — не-опорные B-кадры.
  // Отсеивая их ДО ih264d_api_function(), экономим парсинг заголовков и EPB-копирование.
  static bool isNonRefOnlyAccessUnit(const uint8_t* data, size_t len) {
    bool hasVcl = false;
    size_t i = 0;
    while (i + 4 < len) {
      if (data[i] == 0x00 && data[i + 1] == 0x00) {
        size_t hdrOff = 0;
        if (data[i + 2] == 0x01) {
          hdrOff = i + 3;
        } else if (data[i + 2] == 0x00 && i + 4 < len && data[i + 3] == 0x01) {
          hdrOff = i + 4;
        }
        if (hdrOff > 0 && hdrOff < len) {
          uint8_t nal = data[hdrOff];
          uint8_t ntype = nal & 0x1F;
          uint8_t nri = (nal >> 5) & 0x03;
          if (ntype == 5 || ntype == 7 || ntype == 8) return false; // IDR / SPS / PPS — всегда декодируем
          if (ntype >= 1 && ntype <= 4) {
            hasVcl = true;
            if (nri != 0) return false; // опорный кадр (P/I) — нужен для DPB
          }
          i = hdrOff + 1;
          continue;
        }
      }
      i++;
    }
    return hasVcl;
  }

  struct DecCtx {
    iv_obj_t* handle = nullptr;
    bool headerDone = false;
    int width = 0;
    int height = 0;
    int stride = 0;
    uint8_t* yuvBuf = nullptr;
    uint8_t* renderBuf = nullptr;
    uint16_t* rgbBack = nullptr;
    TaskHandle_t renderTask = nullptr;
    bool renderWithCaps = false;
    SemaphoreHandle_t renderIdle = nullptr;
    IptvSource* owner = nullptr;
    bool finishRender = false;
    uint32_t renderPts = 0;
    bool renderTimed = false;
    unsigned hidden = 0;
    uint8_t* sramLineBuf = nullptr;
    uint32_t fpsFrames = 0;
    unsigned long fpsWindowMs = 0;
    int mapW = 0, mapH = 0, mapDstW = 0, mapDstH = 0, mapOffX = 0, mapOffY = 0;
    uint16_t mapX[320];
    uint16_t mapU[320];

    bool init(String& errOut, bool isLocal = false) {
      if (!sramLineBuf) {
        sramLineBuf = (uint8_t*)heap_caps_malloc(480 + 240 + 240 + 640, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      }
      IptvSource::sAllocCount = 0;
      IptvSource::sAllocFailSz = 0;
      IptvSource::sAllocIntBytes = 0;
      IptvSource::sAllocPsramBytes = 0;

      ih264d_create_ip_t cip;
      ih264d_create_op_t cop;
      memset(&cip, 0, sizeof(cip));
      memset(&cop, 0, sizeof(cop));
      cip.s_ivd_create_ip_t.e_cmd = IVD_CMD_CREATE;
      cip.s_ivd_create_ip_t.u4_share_disp_buf = 0;
      cip.s_ivd_create_ip_t.e_output_format = IV_YUV_420SP_UV;
      cip.s_ivd_create_ip_t.pf_aligned_alloc = avcAlignedAlloc;
      cip.s_ivd_create_ip_t.pf_aligned_free  = avcAlignedFree;
      cip.s_ivd_create_ip_t.pv_mem_ctxt = nullptr;
      cip.s_ivd_create_ip_t.u4_size = sizeof(ih264d_create_ip_t);
      cop.s_ivd_create_op_t.u4_size = sizeof(ih264d_create_op_t);

      IV_API_CALL_STATUS_T st = ih264d_api_function(nullptr, &cip, &cop);
      if (st != IV_SUCCESS || !cop.s_ivd_create_op_t.pv_handle) {
        char eb[96];
        snprintf(eb, sizeof(eb), "H264 e=0x%lx st=%d a=%lu f=%ld ps=%uK",
                 (unsigned long)cop.s_ivd_create_op_t.u4_error_code, (int)st,
                 (unsigned long)IptvSource::sAllocCount, (long)IptvSource::sAllocFailSz,
                 (unsigned)(ESP.getFreePsram() / 1024));
        errOut = String(eb);
        return false;
      }
      handle = (iv_obj_t*)cop.s_ivd_create_op_t.pv_handle;
      handle->pv_fxns = (void*)&ih264d_api_function;
      handle->u4_size = sizeof(iv_obj_t);

      ih264d_ctl_set_num_cores_ip_t ncip;
      ih264d_ctl_set_num_cores_op_t ncop;
      memset(&ncip, 0, sizeof(ncip)); memset(&ncop, 0, sizeof(ncop));
      ncip.e_cmd = IVD_CMD_VIDEO_CTL;
      ncip.e_sub_cmd = (IVD_CONTROL_API_COMMAND_TYPE_T)IH264D_CMD_CTL_SET_NUM_CORES;
      ncip.u4_num_cores = 1;
      ncip.u4_size = sizeof(ncip); ncop.u4_size = sizeof(ncop);
      ih264d_api_function(handle, &ncip, &ncop);

      // Отключаем deblocking-фильтр (0x2) + быстрый целочисленный MC (0x8) + Q13 SPARSE_216
      ih264d_ctl_degrade_ip_t dip;
      ih264d_ctl_degrade_op_t dop;
      memset(&dip, 0, sizeof(dip)); memset(&dop, 0, sizeof(dop));
      dip.e_cmd = IVD_CMD_VIDEO_CTL;
      dip.e_sub_cmd = (IVD_CONTROL_API_COMMAND_TYPE_T)IH264D_CMD_CTL_DEGRADE;
      dip.i4_degrade_type = 0x2 | 0x8;
      if (!IPTV_ATS247_DEGRADE && IPTV_FAST_VIDEO) {
        dip.i4_degrade_type |= IH264D_S3_SPARSE_216;
        if (IPTV_COARSE_PREDICTION) dip.i4_degrade_type |= IH264D_S3_INTER_DC;
      }
      dip.i4_nondegrade_interval = IPTV_ATS247_DEGRADE ? 1 : 0;
      dip.i4_degrade_pics = 4;
      dip.u4_size = sizeof(dip); dop.u4_size = sizeof(dop);
      ih264d_api_function(handle, &dip, &dop);

      setParams(IVD_DECODE_HEADER, 0);
      fpsWindowMs = millis();
      return true;
    }

    void setParams(IVD_VIDEO_DECODE_MODE_T mode, int dispWd) {
      ih264d_ctl_set_config_ip_t ip;
      ih264d_ctl_set_config_op_t op;
      memset(&ip, 0, sizeof(ip)); memset(&op, 0, sizeof(op));
      ip.s_ivd_ctl_set_config_ip_t.e_cmd = IVD_CMD_VIDEO_CTL;
      ip.s_ivd_ctl_set_config_ip_t.e_sub_cmd = IVD_CMD_CTL_SETPARAMS;
      ip.s_ivd_ctl_set_config_ip_t.u4_disp_wd = dispWd;
      // LibAvcS3 принимает только SKIP_NONE. Неопорные кадры отсекаем до вызова API.
      ip.s_ivd_ctl_set_config_ip_t.e_frm_skip_mode = IVD_SKIP_NONE;
      // IVD_DISPLAY_FRAME_OUT обязателен для H.264 High Profile с B-пирамидой (опорные B-кадры):
      // выводит кадры строго в хронологическом порядке показа (PTS), без рывков «вперёд-назад»!
      ip.s_ivd_ctl_set_config_ip_t.e_frm_out_mode = IVD_DISPLAY_FRAME_OUT;
      ip.s_ivd_ctl_set_config_ip_t.e_vid_dec_mode = mode;
      ip.s_ivd_ctl_set_config_ip_t.u4_size = sizeof(ip);
      op.s_ivd_ctl_set_config_op_t.u4_size = sizeof(op);
      ih264d_api_function(handle, &ip, &op);
    }

    static void renderWorker(void* arg) {
      auto* ctx = static_cast<DecCtx*>(arg);
      for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (ctx->finishRender) break;
        ctx->renderFrame(ctx->renderBuf);
        xSemaphoreGive(ctx->renderIdle);
        vTaskDelay(1);
      }
      const bool withCaps = ctx->renderWithCaps;
      xSemaphoreGive(ctx->renderIdle);
      if (withCaps) vTaskSuspend(nullptr);
      else vTaskDelete(nullptr);
    }

    void startRenderer(IptvSource* self, size_t bytes) {
      owner = self;
      // Сначала LibAvcS3 должен получить весь пул кадров. Оставляем запас
      // под сеть и аудиоплеер. Без него продолжаем синхронный вывод.
      constexpr size_t rgbBytes = 320 * 240 * sizeof(uint16_t);
      if (bytes > rgbBytes || ESP.getFreePsram() < bytes + rgbBytes + 80 * 1024) return;
      rgbBack = (uint16_t*)heap_caps_aligned_calloc(64, 1, rgbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!rgbBack) return;
      renderBuf = (uint8_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (renderBuf) renderIdle = xSemaphoreCreateBinary();
      renderWithCaps = false;
      bool spawned = false;
      if (renderIdle) {
        // Приоритет 1 (ниже audioI2S и iptvAudSrv), чтобы звук никогда не голодал и IDLE0 сбрасывал WDT
        if (xTaskCreatePinnedToCoreWithCaps(renderWorker, "iptvRGB", 4096, this, 1, &renderTask, 0,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
          renderWithCaps = true;
          spawned = true;
        } else if (xTaskCreatePinnedToCore(renderWorker, "iptvRGB", 4096, this, 1, &renderTask, 0) == pdPASS) {
          spawned = true;
        }
      }
      if (spawned) {
        xSemaphoreGive(renderIdle);
        Serial.printf("[TV] NV12 renderer on core 0 (psramStack=%d)\n", (int)renderWithCaps);
      } else {
        renderTask = nullptr;
        heap_caps_free(rgbBack);
        rgbBack = nullptr;
        if (renderBuf) heap_caps_free(renderBuf);
        renderBuf = nullptr;
      }
    }

    void renderFrame(const uint8_t* frame) {
      // Не показываем кадр заранее, если декодер догнал звук на лёгкой сцене.
      uint32_t audioPts;
      uint32_t start = millis();
      if (owner->localFileMode && !owner->audioPosition(audioPts)) {
        vTaskDelay(pdMS_TO_TICKS(15));
      }
      while (renderTimed && !owner->stopRequested && owner->audioPosition(audioPts)) {
        int32_t lead = TvTime::deltaMs(renderPts, audioPts);
        // После обрыва сети в очереди H.264 могут остаться кадры прошлого сегмента.
        if (lead < -500) return;
        // Пока TFT показывает предыдущий кадр, держим в запасе готовый RGB и NV12.
        const int32_t leadLimit = owner->localFileMode ? 45 : TvTime::renderLeadLimit(owner->advanceMs.load());
        if (lead <= leadLimit ||
            lead > 2500 || millis() - start > 1000) break;
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      renderYuvToRgb565(owner, frame, frame + (size_t)stride * height, width, height, stride);
    }

    void destroy(IptvSource* /*self*/) {
      if (renderTask) {
        xSemaphoreTake(renderIdle, pdMS_TO_TICKS(1500));
        finishRender = true;
        xTaskNotifyGive(renderTask);
        xSemaphoreTake(renderIdle, pdMS_TO_TICKS(1500));
        if (renderWithCaps) {
          unsigned long wt = millis();
          while (eTaskGetState(renderTask) != eSuspended && millis() - wt < 500UL) vTaskDelay(pdMS_TO_TICKS(5));
          vTaskDeleteWithCaps(renderTask);
          renderWithCaps = false;
        }
        renderTask = nullptr;
      }
      if (renderIdle) { vSemaphoreDelete(renderIdle); renderIdle = nullptr; }
      if (renderBuf) { heap_caps_free(renderBuf); renderBuf = nullptr; }
      if (rgbBack) { heap_caps_free(rgbBack); rgbBack = nullptr; }
      if (handle) {
        ih264d_delete_ip_t dip;
        ih264d_delete_op_t dop;
        memset(&dip, 0, sizeof(dip)); memset(&dop, 0, sizeof(dop));
        dip.s_ivd_delete_ip_t.e_cmd = IVD_CMD_DELETE;
        dip.s_ivd_delete_ip_t.u4_size = sizeof(dip);
        dop.s_ivd_delete_op_t.u4_size = sizeof(dop);
        ih264d_api_function(handle, &dip, &dop);
        handle = nullptr;
      }
      if (yuvBuf) { heap_caps_free(yuvBuf); yuvBuf = nullptr; }
      if (sramLineBuf) { heap_caps_free(sramLineBuf); sramLineBuf = nullptr; }
      headerDone = false;
      mapW = mapH = 0;
    }

    bool waitForDisplay(IptvSource* self) {
      // Не держим bufMutex во время ожидания. При скрытом экране продолжаем
      // обслуживать эфир, чтобы очередь сегментов не остановила звук.
      const uint32_t start = millis();
      while (self->displayedSeq.load() != self->frameSeq && !self->stopRequested) {
        if (millis() - start >= 250) break;
        vTaskDelay(pdMS_TO_TICKS(2));
      }
      return !self->stopRequested;
    }

    __attribute__((optimize("O3")))
    void renderYuvToRgb565(IptvSource* self, const uint8_t* yPlane, const uint8_t* uvPlane,
                           int w, int h, int pitch) {
      if (!self->frontBuf || w <= 0 || h <= 0) return;
      if (!rgbBack && !waitForDisplay(self)) return;
      unsigned long tRender0 = millis();

      if (w != mapW || h != mapH) {
        mapW = w; mapH = h;
        mapDstW = 320;
        mapDstH = (h * 320) / w;
        if (mapDstH > 240) { mapDstH = 240; mapDstW = (w * 240) / h; }
        mapOffX = (320 - mapDstW) / 2;
        mapOffY = (240 - mapDstH) / 2;
        const uint32_t stepX = ((uint32_t)w << 16) / (uint32_t)mapDstW;
        uint32_t sxFP = 0;
        for (int dx = 0; dx < mapDstW; ++dx) {
          const int sx = (int)(sxFP >> 16);
          mapX[dx] = (uint16_t)sx;
          mapU[dx] = (uint16_t)(sx & ~1);
          sxFP += stepX;
        }
      }

      const int dstW = mapDstW;
      const int dstH = mapDstH;
      const int offX = mapOffX;
      const int offY = mapOffY;
      const uint32_t stepY = ((uint32_t)h << 16) / (uint32_t)dstH;
      if (!rgbBack && xSemaphoreTake(self->bufMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;
      uint16_t* dst = rgbBack ? rgbBack : self->frontBuf;

      const bool useSramLines = (sramLineBuf != nullptr && w <= 480);
      uint8_t*  yLine   = sramLineBuf;
      uint8_t*  uvLine  = sramLineBuf ? (sramLineBuf + 480) : nullptr;
      uint16_t* rgbLine = sramLineBuf ? (uint16_t*)(sramLineBuf + 960) : nullptr;

      int prevUvSy = -1;
      uint32_t syFP = 0;
      // Сохраняем ширину, в быстром режиме конвертируем одну строку из пары (~18мс вместо 42мс).
      constexpr int rowStep = IPTV_FAST_VIDEO ? 2 : 1;
      for (int dy = 0; dy < dstH; dy += rowStep) {
        const int sy = (int)(syFP >> 16);
        syFP += stepY * rowStep;
        const int uvSy = sy >> 1;

        const uint8_t* yRow;
        const uint8_t* uvRow;
        if (useSramLines) {
          memcpy(yLine, yPlane + sy * pitch, (size_t)w);
          if (uvSy != prevUvSy) {
            prevUvSy = uvSy;
            memcpy(uvLine, uvPlane + uvSy * pitch, (size_t)w);
          }
          yRow = yLine; uvRow = uvLine;
        } else {
          yRow = yPlane + sy * pitch;
          uvRow = uvPlane + uvSy * pitch;
        }

        uint16_t* outLine = rgbLine ? rgbLine : (dst + (offY + dy) * 320 + offX);
        for (int dx = 0; dx < dstW; dx += 2) {
          const int uvIdx = mapU[dx];
          const uint8_t u = uvRow[uvIdx], v = uvRow[uvIdx + 1];
          const int rv = COLOR_BIAS + sRV[v], guv = COLOR_BIAS + sGU[u] + sGV[v], bu = COLOR_BIAS + sBU[u];
          const int y0 = sC[yRow[mapX[dx]]];
          outLine[dx] = sRed[y0 + rv] | sGreen[y0 + guv] | (sBlue[y0 + bu] << 8);
          if (dx + 1 < dstW) {
            const int y1 = sC[yRow[mapX[dx + 1]]];
            outLine[dx + 1] = sRed[y1 + rv] | sGreen[y1 + guv] | (sBlue[y1 + bu] << 8);
          }
        }
        if (rgbLine) {
          memcpy(dst + (offY + dy) * 320 + offX, rgbLine, (size_t)dstW * 2);
        }
        if (rowStep == 2 && dy + 1 < dstH) {
          memcpy(dst + (offY + dy + 1) * 320 + offX, outLine, (size_t)dstW * 2);
        }
      }

      const uint32_t dtR = millis() - tRender0;
      if (rgbBack) {
        if (!waitForDisplay(self)) return;
        if (xSemaphoreTake(self->bufMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;
        std::swap(rgbBack, self->frontBuf);
      }
      self->frameSeq++;
      self->frontPts = renderPts;
      self->frontTimed = renderTimed;
      self->bufSwapCount = self->frameSeq;
      self->videoW = (uint16_t)w;
      self->videoH = (uint16_t)h;
      self->videoOffY = (uint16_t)offY;
      self->videoDstH = (uint16_t)dstH;
      self->connecting = false;
      xSemaphoreGive(self->bufMutex);

      self->lastRenderMs = (self->lastRenderMs == 0.0f) ? (float)dtR : (self->lastRenderMs * 0.8f + (float)dtR * 0.2f);

      fpsFrames++;
      unsigned long now = millis();
      if (now - fpsWindowMs >= 2000UL) {
        self->currentFps = (float)fpsFrames * 1000.0f / (float)(now - fpsWindowMs);
        Serial.printf("[TV] fps=%.1f seq=%lu render=%.0fms dec=%.0fms dl=%.0fms aud=%uK psram=%uK dram=%uK rssi=%d\n",
                      self->currentFps, (unsigned long)self->frameSeq,
                      (double)self->lastRenderMs, (double)self->lastDecodeMs,
                      (double)self->lastDownloadMs, (unsigned)(self->audioBuffered() / 1024),
                      (unsigned)(ESP.getFreePsram() / 1024),
                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                      (int)WiFi.RSSI());
        fpsFrames = 0;
        fpsWindowMs = now;
      }
    }

    void decodeAccessUnit(IptvSource* self, uint8_t* data, size_t len, uint32_t pts) {
      if (!handle || !data || len < 6) return;
      self->dbgAu++;
      if (headerDone && IptvSource::isNonRefOnlyAccessUnit(data, len)) { self->dbgSkipNonRef++; return; }

      unsigned long tDec0 = millis();
      bool rendered = false;
      size_t offset = 0;
      int guard = 0;
      while (offset < len && !self->stopRequested && ++guard < 8) {
        ivd_video_decode_ip_t dip;
        ivd_video_decode_op_t dop;
        memset(&dip, 0, sizeof(dip));
        memset(&dop, 0, sizeof(dop));
        dip.e_cmd = IVD_CMD_VIDEO_DECODE;
        dip.u4_ts = pts;
        dip.u4_size = sizeof(dip);
        dop.u4_size = sizeof(dop);
        dip.pv_stream_buffer = data + offset;
        dip.u4_num_Bytes = (UWORD32)(len - offset);

        if (headerDone && yuvBuf) {
          size_t ySz = (size_t)stride * (size_t)height;
          dip.s_out_buffer.u4_num_bufs = 2;
          dip.s_out_buffer.pu1_bufs[0] = yuvBuf;
          dip.s_out_buffer.pu1_bufs[1] = yuvBuf + ySz;
          dip.s_out_buffer.u4_min_out_buf_size[0] = ySz;
          dip.s_out_buffer.u4_min_out_buf_size[1] = ySz / 2;
        }

        IV_API_CALL_STATUS_T st = ih264d_api_function(handle, &dip, &dop);
        if (st != IV_SUCCESS) { self->dbgErr++; self->dbgLastErr = (uint32_t)dop.u4_error_code; }
        else if (headerDone && !dop.u4_output_present) self->dbgNoOut++;
        if (!headerDone && dop.u4_pic_wd > 0 && dop.u4_pic_ht > 0) {
          width  = (int)dop.u4_pic_wd;
          height = (int)dop.u4_pic_ht;
          stride = (width + 15) & ~15;
          size_t need = (size_t)stride * (size_t)height * 3 / 2 + 4096;
          if (yuvBuf) heap_caps_free(yuvBuf);
          yuvBuf = (uint8_t*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
          headerDone = (yuvBuf != nullptr);
          if (headerDone) {
            setParams(IVD_DECODE_FRAME, stride);
            Serial.printf("[TV] H264 %dx%d (stride %d) alloc int=%uK psram=%uK freePsram=%uK freeDram=%uK\n",
                          width, height, stride,
                          (unsigned)(IptvSource::sAllocIntBytes / 1024),
                          (unsigned)(IptvSource::sAllocPsramBytes / 1024),
                          (unsigned)(ESP.getFreePsram() / 1024),
                          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
            self->statusText = "";
          }
        } else if (headerDone && st == IV_SUCCESS && dop.u4_output_present &&
                   dop.u4_ts == IH264D_S3_HIDDEN_TS) {
          ++hidden;
          rendered = true; // Hidden output does not contribute to visible decode timings.
        } else if (headerDone && st == IV_SUCCESS && dop.u4_output_present && yuvBuf) {
          unsigned long dtD = millis() - tDec0;
          self->lastDecodeMs = (self->lastDecodeMs == 0.0f) ? (float)dtD : (self->lastDecodeMs * 0.8f + (float)dtD * 0.2f);
          rendered = true;
          self->dbgOut++;
          if (!owner) startRenderer(self, (size_t)stride * height * 3 / 2 + 4096);
          if (renderTask) xSemaphoreTake(renderIdle, portMAX_DELAY);
          // LibAvcS3 возвращает метку показанного кадра после перестановки B-кадров.
          renderPts = dop.u4_ts;
          renderTimed = renderPts != UINT32_MAX;
          if (renderTask) {
            // Декодер сразу переходит к следующему кадру, пока ядро 0 занято цветом.
            std::swap(yuvBuf, renderBuf);
            xTaskNotifyGive(renderTask);
          } else {
            renderFrame(yuvBuf);
          }
        }

        if (dop.u4_num_bytes_consumed == 0) break;
        offset += dop.u4_num_bytes_consumed;
      }
      if (!rendered && headerDone) {
        unsigned long dtD = millis() - tDec0;
        self->lastDecodeMs = (self->lastDecodeMs == 0.0f) ? (float)dtD : (self->lastDecodeMs * 0.8f + (float)dtD * 0.2f);
      }
    }
  };

  volatile int tsPmtPid   = -1;
  volatile int tsVideoPid = -1;
  volatile int tsAudioPid = -1;

  size_t downloadSegment(const String& url, uint8_t* dst, size_t maxBytes) {
    String reqUrl = toPlainHttp(url);
    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(4500);
    http.setTimeout(6000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0");
    size_t total = 0;
    auto doDownload = [&](HTTPClient& h) {
      int code = h.GET();
      if (code != 200) {
        Serial.printf("[TV] seg GET code=%d dram=%uK url=%s\n", code,
                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                      reqUrl.c_str());
        return;
      }
      WiFiClient* st = h.getStreamPtr();
      const int contentLength = h.getSize();
      if (contentLength > 0) maxBytes = min(maxBytes, (size_t)contentLength);
      unsigned long lastDataMs = millis();
      while (!stopRequested && total < maxBytes) {
        int rd = st->read(dst + total, min((size_t)16384, maxBytes - total));
        if (rd > 0) {
          total += (size_t)rd;
          lastDataMs = millis();
        } else {
          if (!h.connected() || millis() - lastDataMs > 4000UL) break;
          vTaskDelay(pdMS_TO_TICKS(1));
        }
      }
    };
    if (reqUrl.startsWith("https://")) {
      WiFiClientSecure sec;
      sec.setInsecure();
      if (http.begin(sec, reqUrl)) { doDownload(http); http.end(); }
    } else {
      WiFiClient plain;
      if (http.begin(plain, reqUrl)) { doDownload(http); http.end(); }
    }
    return total;
  }

  // Проход 1: PAT/PMT, позиции аудио и границы групп кадров.
  void extractAudioAndPids(SegSlot& slot, size_t segLen) {
    const uint8_t* buf = slot.data;
    slot.timed = false;
    slot.keyCount = 0;
    TvTime::SliceScanner scanner;
    uint32_t videoPts = 0;
    int pmtPid = tsPmtPid;
    int videoPid = tsVideoPid;
    int audioPid = tsAudioPid;

    auto nextTsOff = [&](size_t cur) -> size_t {
      while (cur + 188 <= segLen) {
        if (buf[cur] == 0x47 && (cur + 188 == segLen || buf[cur + 188] == 0x47)) return cur;
        cur++;
      }
      return segLen;
    };

    for (size_t off = nextTsOff(0); off + 188 <= segLen && !stopRequested; off = nextTsOff(off + 188)) {
      const uint8_t* pkt = buf + off;
      if (pkt[0] != 0x47) continue;
      bool pusi = (pkt[1] & 0x40) != 0;
      int pid = ((pkt[1] & 0x1F) << 8) | pkt[2];
      int afc = (pkt[3] >> 4) & 0x03;
      if (afc == 0 || afc == 2) continue;
      int pOff = 4 + ((afc == 3) ? (1 + pkt[4]) : 0);
      if (pOff >= 188) continue;
      const uint8_t* pay = pkt + pOff;
      int payLen = 188 - pOff;

      if (pid == 0 && pusi && payLen > 12) {
        int ptr = pay[0];
        const uint8_t* sec = pay + 1 + ptr;
        int secLen = payLen - 1 - ptr;
        if (secLen >= 13 && sec[0] == 0x00) {
          int sl = ((sec[1] & 0x0F) << 8) | sec[2];
          int end = min(secLen, 3 + sl - 4);
          for (int i = 8; i + 4 <= end; i += 4) {
            int prog = (sec[i] << 8) | sec[i + 1];
            int ppid = ((sec[i + 2] & 0x1F) << 8) | sec[i + 3];
            if (prog != 0) { pmtPid = ppid; tsPmtPid = ppid; break; }
          }
        }
      } else if (pid == pmtPid && pmtPid > 0 && pusi && payLen > 16) {
        int ptr = pay[0];
        const uint8_t* sec = pay + 1 + ptr;
        int secLen = payLen - 1 - ptr;
        if (secLen >= 12 && sec[0] == 0x02) {
          int sl = ((sec[1] & 0x0F) << 8) | sec[2];
          int pil = ((sec[10] & 0x0F) << 8) | sec[11];
          int p = 12 + pil;
          int end = min(secLen, 3 + sl - 4);
          while (p + 5 <= end) {
            uint8_t stype = sec[p];
            int epid = ((sec[p + 1] & 0x1F) << 8) | sec[p + 2];
            int esil = ((sec[p + 3] & 0x0F) << 8) | sec[p + 4];
            if (stype == 0x1B && videoPid < 0) { videoPid = epid; tsVideoPid = epid; }
            else if ((stype == 0x0F || stype == 0x03 || stype == 0x04) && audioPid < 0) {
              audioPid = epid;
              tsAudioPid = epid;
              audIsMp3 = (stype == 0x03 || stype == 0x04);
            }
            p += 5 + esil;
          }
        }
      } else if (pid == videoPid && videoPid > 0) {
        if (pusi) {
          scanner = {};
          if (!TvTime::readPts(pay, payLen, videoPts)) continue;
          if (!slot.timed || TvTime::deltaMs(videoPts, slot.endPts) > 0) slot.endPts = videoPts;
          slot.timed = true;
          int hdr = 9 + pay[8];
          if (hdr > payLen) continue;
          scanner.begin();
          pay += hdr;
          payLen -= hdr;
        }
        if (slot.keyCount < 24 && scanner.foundIdr(pay, payLen)) slot.keys[slot.keyCount++] = videoPts;
      } else if (pid == audioPid && audioPid > 0) {
        if (pusi) {
          if (payLen >= 9 && pay[0] == 0x00 && pay[1] == 0x00 && pay[2] == 0x01) {
            int hdrLen = 9 + pay[8];
            uint32_t pts = 0;
            bool timed = TvTime::readPts(pay, payLen, pts);
            if (hdrLen < payLen) pushAudioBytes(pay + hdrLen, (size_t)(payLen - hdrLen), timed, pts);
          }
        } else {
          pushAudioBytes(pay, (size_t)payLen);
        }
      }
    }
  }

  // --- Фоновая задача скачивания HLS-сегментов / чтения локального .ts (Core 0) ---
  static void dlTaskTrampoline(void* arg) {
    IptvSource* self = static_cast<IptvSource*>(arg);
    Serial.println("[TV] dl task start");
    if (self->localFileMode) self->runLocalFileLoop();
    else self->runDownloadLoop();
    Serial.println("[TV] dl task end");
    // Стек в PSRAM освобождает stop() после приостановки задачи на другом ядре.
    const bool withCaps = self->dlWithCaps != nullptr;
    --self->workers;
    if (withCaps) vTaskSuspend(nullptr);
    else vTaskDelete(nullptr);
  }

  void runLocalFileLoop() {
    // ~481 КБ кратно 188 байтам (2560 TS-пакетов ≈ 9..11 сек видео и ~80 КБ AAC в каждом слоте —
    // исключает провалы звука между слотами)
    static constexpr size_t LOCAL_CHUNK = 2560 * 188;
    int usbFd = -1;
    File sdFile;
    if (localIsUsb) {
      String fullPath = localFilePath.startsWith("/usb") ? localFilePath : (String("/usb") + (localFilePath.startsWith("/") ? "" : "/") + localFilePath);
      usbFd = ::open(fullPath.c_str(), O_RDONLY);
      if (usbFd < 0) {
        statusText = "USB файл не найден";
        connecting = false;
        localEof = true;
        localFinished = true;
        return;
      }
      off_t sz = ::lseek(usbFd, 0, SEEK_END);
      localFileSize = (sz > 0) ? (uint32_t)sz : 0;
      ::lseek(usbFd, 0, SEEK_SET);
      Serial.printf("[VIDEO] USB open '%s' (%u B)\n", fullPath.c_str(), (unsigned)localFileSize);
    } else {
      sdFile = SD.open(localFilePath, FILE_READ);
      if (!sdFile || sdFile.isDirectory()) {
        if (sdFile) sdFile.close();
        statusText = "SD файл не найден";
        connecting = false;
        localEof = true;
        localFinished = true;
        return;
      }
      localFileSize = (uint32_t)sdFile.size();
      Serial.printf("[VIDEO] SD open '%s' (%u B)\n", localFilePath.c_str(), (unsigned)localFileSize);
    }

    localBytesRead = 0;
    while (!stopRequested) {
      // Не переполняем audRing (192 КБ): один слот ~80 КБ AAC, ждём пока свободно > 90 КБ
      while (!stopRequested && audioBuffered() > 98304UL) {
        vTaskDelay(pdMS_TO_TICKS(50));
      }
      if (stopRequested) break;

      int slotIdx = -1;
      while (!stopRequested && (slotIdx = pickFreeWriteSlot()) < 0) {
        vTaskDelay(pdMS_TO_TICKS(15));
      }
      if (stopRequested || slotIdx < 0) break;

      unsigned long tRd0 = millis();
      size_t got = 0;
      uint8_t* dst = segSlots[slotIdx].data;
      const size_t target = min(LOCAL_CHUNK, SEG_CAP);
      while (got < target && !stopRequested) {
        size_t req = min((size_t)16384, target - got);
        ssize_t n = 0;
        if (localIsUsb) {
          n = ::read(usbFd, dst + got, req);
        } else {
          n = (ssize_t)sdFile.read(dst + got, req);
        }
        if (n <= 0) break;
        got += (size_t)n;
        vTaskDelay(1);
      }
      unsigned long dtRd = millis() - tRd0;
      lastDownloadMs = (lastDownloadMs == 0.0f) ? (float)dtRd : (lastDownloadMs * 0.8f + (float)dtRd * 0.2f);

      if (got < 188) {
        localEof = true;
        break;
      }
      localBytesRead += (uint32_t)got;

      extractAudioAndPids(segSlots[slotIdx], got);
      if (!nextStartMs) nextStartMs = millis();

      if (segMutex && xSemaphoreTake(segMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        uint32_t newSeq = ++segSeqCounter;
        segSlots[slotIdx].len = got;
        segSlots[slotIdx].seq = newSeq;
        segSlots[slotIdx].audioStartMs = nextStartMs;
        nextStartMs += 4000UL;
        segSlots[slotIdx].ready = true;
        xSemaphoreGive(segMutex);
      }

      if (got < target) {
        localEof = true;
        break;
      }
    }

    if (usbFd >= 0) ::close(usbFd);
    if (sdFile) sdFile.close();
    localEof = true;
    Serial.printf("[VIDEO] read done (%u/%u B)\n", (unsigned)localBytesRead, (unsigned)localFileSize);
  }

  int pickFreeWriteSlot() {
    int chosen = -1;
    if (segMutex && xSemaphoreTake(segMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      // Сначала ищем полностью свободный слот (не декодируется и не ждёт декодера)
      for (int i = 0; i < 2; ++i) {
        if (!segSlots[i].decoding && !segSlots[i].ready) { chosen = i; break; }
      }
      // Звук готового сегмента уже в очереди. Ждём свободный слот, чтобы не потерять видео.
      xSemaphoreGive(segMutex);
    }
    return chosen;
  }

  void runDownloadLoop() {
    String lastSegUrl = "";
    bool mediaResolved = false;

    while (!stopRequested) {
      if (!mediaResolved) {
        String m3u;
        const String& masterUrl = channels.empty() ? activeMediaUrl : channels[constrain(currentIndex, 0, (int)channels.size() - 1)].url;
        if (!fetchText(masterUrl, m3u, 6000)) {
          if (stopRequested) break;
          statusText = "Поток недоступен";
          connecting = false;
          vTaskDelay(pdMS_TO_TICKS(700));
          continue;
        }
        activeMediaUrl = pickLowestVariant(masterUrl, m3u);
        mediaResolved = true;
        Serial.printf("[TV] Channel '%s' -> %s\n",
                      channels.empty() ? "?" : channels[constrain(currentIndex, 0, (int)channels.size() - 1)].name.c_str(),
                      activeMediaUrl.c_str());
      }

      String pl;
      unsigned long tWait0 = millis();
      if (!fetchText(activeMediaUrl, pl, 5000)) {
        vTaskDelay(pdMS_TO_TICKS(400));
        continue;
      }
      lastSegWaitMs = (lastSegWaitMs == 0.0f) ? (float)(millis() - tWait0) : (lastSegWaitMs * 0.8f + (float)(millis() - tWait0) * 0.2f);

      std::vector<String> segs;
      std::vector<uint32_t> durations;
      uint32_t duration = 6000;
      int pos = 0;
      while (pos < (int)pl.length()) {
        int nl = pl.indexOf('\n', pos);
        if (nl < 0) nl = pl.length();
        String line = pl.substring(pos, nl);
        pos = nl + 1;
        line.trim();
        if (line.startsWith("#EXTINF:")) {
          float seconds = line.substring(8).toFloat();
          if (seconds > 0 && seconds < 120) duration = (uint32_t)(1000 * seconds + 0.5f);
        }
        if (line.length() && !line.startsWith("#")) {
          segs.push_back(resolveUrl(activeMediaUrl, line));
          durations.push_back(duration);
        }
      }
      if (segs.empty()) {
        vTaskDelay(pdMS_TO_TICKS(400));
        continue;
      }

      int startIdx = 0;
      if (lastSegUrl.isEmpty()) {
        startIdx = max(0, (int)segs.size() - 2);
      } else {
        int found = -1;
        for (int i = 0; i < (int)segs.size(); ++i) {
          if (segs[i] == lastSegUrl) { found = i; break; }
        }
        startIdx = (found >= 0) ? (found + 1) : max(0, (int)segs.size() - 1);
      }

      if (startIdx >= (int)segs.size()) {
        vTaskDelay(pdMS_TO_TICKS(350));
        continue;
      }

      for (int s = startIdx; s < (int)segs.size() && !stopRequested; ++s) {
        // Не переполняем audRing (если в нём уже > 130 КБ ≈ 10+ сек запаса, чуть ждём)
        while (!stopRequested && audioBuffered() > 131072UL) {
          vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (stopRequested) break;

        int slotIdx = -1;
        while (!stopRequested && (slotIdx = pickFreeWriteSlot()) < 0) {
          vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (stopRequested || slotIdx < 0) break;

        unsigned long tDl0 = millis();
        size_t segLen = downloadSegment(segs[s], segSlots[slotIdx].data, SEG_CAP);
        unsigned long dtDl = millis() - tDl0;
        lastDownloadMs = (lastDownloadMs == 0.0f) ? (float)dtDl : (lastDownloadMs * 0.8f + (float)dtDl * 0.2f);
        if (segLen < 188 || stopRequested) {
          vTaskDelay(pdMS_TO_TICKS(300));
          continue;
        }
        lastSegUrl = segs[s];

        // Публикуем слот только после разбора временных меток и звука.
        extractAudioAndPids(segSlots[slotIdx], segLen);
        if (!nextStartMs) nextStartMs = millis();

        if (segMutex && xSemaphoreTake(segMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          uint32_t newSeq = ++segSeqCounter;
          segSlots[slotIdx].len = segLen;
          segSlots[slotIdx].seq = newSeq;
          segSlots[slotIdx].audioStartMs = nextStartMs;
          nextStartMs += durations[s];
          segSlots[slotIdx].ready = true;
          xSemaphoreGive(segMutex);
        }
      }
    }
  }

  // --- Задача декодирования видео H.264 + рендера (Core 1) ---
  static void videoTaskTrampoline(void* arg) {
    IptvSource* self = static_cast<IptvSource*>(arg);
    Serial.println("[TV] video task start");
    self->runVideoLoop();
    Serial.println("[TV] video task end");
    const bool withCaps = (self->videoWithCaps != nullptr);
    --self->workers;
    if (withCaps) vTaskSuspend(nullptr);
    else vTaskDelete(nullptr);
  }

  int acquireReadySlot(uint32_t& outSeq, size_t& outLen, unsigned long& outAudioStartMs) {
    int chosen = -1;
    if (segMutex && xSemaphoreTake(segMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      uint32_t bestSeq = UINT32_MAX;
      for (int i = 0; i < 2; ++i) {
        if (segSlots[i].ready && !segSlots[i].decoding && segSlots[i].seq <= bestSeq) {
          bestSeq = segSlots[i].seq;
          chosen = i;
        }
      }
      if (chosen >= 0) {
        segSlots[chosen].ready = false;
        segSlots[chosen].decoding = true;
        outSeq = segSlots[chosen].seq;
        outLen = segSlots[chosen].len;
        outAudioStartMs = segSlots[chosen].audioStartMs;
      }
      xSemaphoreGive(segMutex);
    }
    return chosen;
  }

  void runVideoLoop() {
    DecCtx dec;
    String decErr;
    if (!dec.init(decErr, localFileMode)) {
      statusText = decErr.length() ? decErr : "Ошибка H.264 декодера";
      Serial.printf("[TV] dec.init FAILED: %s\n", statusText.c_str());
      dec.destroy(this);
      return;
    }

    constexpr size_t PES_CAP = 65536;
    uint8_t* pesBuf = (uint8_t*)heap_caps_malloc(PES_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pesBuf) {
      statusText = "Нет PSRAM для PES";
      dec.destroy(this);
      return;
    }

    bool allowSpacing = IPTV_FAST_VIDEO && !localFileMode;
    size_t localPesLen = 0;
    bool localOverflow = false;
    bool localSkipToIdr = false;
    constexpr size_t tailCapacity = 128 * 1024;
    uint8_t* tail = nullptr;
    while (!stopRequested) {
      uint32_t curSeq = 0;
      size_t segLen = 0;
      unsigned long segStartMs = 0;
      int slotIdx = acquireReadySlot(curSeq, segLen, segStartMs);
      if (slotIdx < 0) {
        if (localFileMode && localEof) {
          // Сбрасываем последний накопленный PES при конце файла
          if (!localOverflow && localPesLen >= 10 && pesBuf[0] == 0 && pesBuf[1] == 0 && pesBuf[2] == 1) {
            size_t hdr = 9 + size_t(pesBuf[8]);
            if (hdr < localPesLen) {
              uint32_t pts = UINT32_MAX;
              TvTime::readPts(pesBuf, localPesLen, pts);
              dec.decodeAccessUnit(this, pesBuf + hdr, localPesLen - hdr, pts);
            }
          }
          localPesLen = 0;
          // Доигрываем остаток звука (макс 4 сек)
          unsigned long tEnd = millis();
          while (!stopRequested && audioBuffered() > 0 && millis() - tEnd < 4000UL) {
            vTaskDelay(pdMS_TO_TICKS(50));
          }
          localFinished = true;
          break;
        }
        vTaskDelay(pdMS_TO_TICKS(15));
        continue;
      }

      const SegSlot slot = segSlots[slotIdx];
      bool released = false;
      bool triedTail = false;
      const uint8_t* segData = slot.data;
      const int videoPid = tsVideoPid;
      const uint32_t acquiredMs = millis();
      if (segStartMs == 0) segStartMs = acquiredMs;
      const uint32_t fallbackBase = TvTime::fallbackStart(segStartMs, acquiredMs);

      if (videoPid > 0 && segLen >= 188) {
        auto nextTsOff = [&](size_t cur) -> size_t {
          while (cur + 188 <= segLen) {
            if (segData[cur] == 0x47 && (cur + 188 == segLen || segData[cur + 188] == 0x47)) return cur;
            cur++;
          }
          return segLen;
        };

        size_t pesLen = localFileMode ? localPesLen : 0;
        int frameTick = 0;
        bool skipToNextIdr = localFileMode ? localSkipToIdr : false;
        bool haveDeadline = false, overflow = localFileMode ? localOverflow : false;
        bool oneSecond = false;
        // Резерв на декодирование следующего IDR. Не скрываем последние
        // опорные кадры перед ним, иначе очередь показа успеет опустеть.
        constexpr unsigned maxHidden = IPTV_COARSE_PREDICTION && !IPTV_ATS247_DEGRADE
                                       ? TvTime::hiddenBudget : 0;
        unsigned hiddenInGop = 0;
        uint32_t keyPts = 0, anchorPts = 0, nextKey = 0;
        uint32_t deadline = 0, fallbackDeadline = 0;
        unsigned gop = 0;
        auto consumePes = [&]() {
          if (overflow || pesLen < 10 || pesBuf[0] || pesBuf[1] || pesBuf[2] != 1) return;
          size_t hdr = 9 + size_t(pesBuf[8]);
          if (hdr >= pesLen) return;
          uint8_t* au = pesBuf + hdr;
          size_t len = pesLen - hdr;
          uint32_t pts = UINT32_MAX;
          const bool timed = TvTime::readPts(pesBuf, pesLen, pts);
          if (pts == IH264D_S3_HIDDEN_TS) --pts;
          const bool idr = isIdrAccessUnit(au, len);
          if (localFileMode) {
            if (idr) skipToNextIdr = false;
            if (skipToNextIdr) { ++dbgSkipIdr; return; }
            if (!idr && timed && dec.headerDone) {
              uint32_t audioPts;
              if (audioPosition(audioPts)) {
                int32_t late = TvTime::deltaMs(audioPts, pts);
                if (late > 280 && late < 12000) {
                  skipToNextIdr = true;
                  ++dbgSkipIdr;
                  return;
                }
              }
            }
            dec.decodeAccessUnit(this, au, len, pts);
            return;
          }
          if (idr) {
            skipToNextIdr = false;
            hiddenInGop = 0;
            keyPts = anchorPts = pts;
            oneSecond = false;
            fallbackDeadline = fallbackBase + (++gop * 1000UL);
            haveDeadline = timed && slot.timed;
            if (haveDeadline) {
              // Отводим время на декодирование и перестановку кадров до показа IDR.
              nextKey = slot.endPts + 3600;
              for (unsigned i = 0; i < slot.keyCount; ++i) {
                if (TvTime::deltaMs(slot.keys[i], pts) > 0) { nextKey = slot.keys[i]; break; }
              }
              int32_t span = TvTime::deltaMs(nextKey, pts);
              oneSecond = allowSpacing && span == 1000;
              // Начинаем подготовку на один экранный интервал раньше.
              int32_t lead = constrain(int(lastDecodeMs * 3.0f + 610), 840, 1250) +
                             int32_t(1000 / TvTime::FramePacer::fps) + advanceMs.load();
              if (!maxHidden && oneSecond && dec.width == 384 && dec.height == 216)
                lead = TvTime::referenceLeadMs(advanceMs.load());
              if (!dec.headerDone) lead = 1050;
              deadline = nextKey - lead * 90;
              if (slot.keyCount) fallbackDeadline = fallbackBase + TvTime::deltaMs(nextKey, slot.keys[0]);
              if (span < 250 || span > 12000) haveDeadline = false;
            }
          }
          if (skipToNextIdr) { ++dbgSkipIdr; return; }
          bool midpoint = false;
          if (oneSecond && timed && hiddenInGop < maxHidden && dec.width == 384 && dec.height == 216) {
            if (TvTime::deltaMs(pts, anchorPts) > 0) anchorPts = pts;
            midpoint = TvTime::midpointB(au, len, keyPts, anchorPts, pts);
            if (midpoint) {
              // Промежуточный B проходит управление опорными буферами.
              // Каждый такой кадр расширяет охват эфира примерно на 80 мс.
              ++hiddenInGop;
              deadline = nextKey - (1120 - 80 * int32_t(hiddenInGop) + advanceMs.load()) * 90;
            }
          }
          if (gop && dec.headerDone) {
            uint32_t audioPts;
            if (haveDeadline && audioPosition(audioPts)) {
              // При небольшом опоздании не теряем ключевой кадр целиком.
              int32_t late = TvTime::deltaMs(audioPts, deadline);
              if (late >= (idr ? 450 : 0) && late < 12000) skipToNextIdr = true;
            } else if (int32_t(millis() - fallbackDeadline) >= 0) skipToNextIdr = true;
          }
          if (skipToNextIdr) { ++dbgSkipIdr; return; }
          const uint32_t oldErrors = dbgErr;
          dec.decodeAccessUnit(this, au, len, midpoint ? IH264D_S3_HIDDEN_TS : pts);
          if (hiddenInGop && oldErrors != dbgErr) {
            oneSecond = allowSpacing = false;
          }
        };

        for (size_t off = nextTsOff(0); off + 188 <= segLen && !stopRequested; off = nextTsOff(off + 188)) {
          if (!localFileMode && !triedTail && segLen - off <= tailCapacity && off >= tailCapacity &&
              dec.width == 384 && dec.height == 216 && segMutex) {
            triedTail = true;
            if (!tail && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > tailCapacity + 128 * 1024) {
              tail = (uint8_t*)heap_caps_malloc(tailCapacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
            if (tail) {
              const size_t left = segLen - off;
              memcpy(tail, segData + off, left);
              if (xSemaphoreTake(segMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                segData = tail;
                segLen = left;
                off = 0;
                segSlots[slotIdx].decoding = false;
                released = true;
                xSemaphoreGive(segMutex);
              }
            }
          }
          const uint8_t* pkt = segData + off;
          if (pkt[0] != 0x47) continue;
          int pid = ((pkt[1] & 0x1F) << 8) | pkt[2];
          if (pid != videoPid) continue;
          bool pusi = (pkt[1] & 0x40) != 0;
          int afc = (pkt[3] >> 4) & 0x03;
          if (afc == 0 || afc == 2) continue;
          int pOff = 4 + ((afc == 3) ? (1 + pkt[4]) : 0);
          if (pOff >= 188) continue;
          const uint8_t* pay = pkt + pOff;
          int payLen = 188 - pOff;

          if (pusi && pesLen > 0) {
            consumePes();
            pesLen = 0;
            overflow = false;
            if ((++frameTick & 7) == 0) vTaskDelay(1);
          }
          if (pesLen + (size_t)payLen <= PES_CAP) {
            memcpy(pesBuf + pesLen, pay, payLen);
            pesLen += payLen;
          } else overflow = true;
        }
        if (localFileMode) {
          localPesLen = pesLen;
          localOverflow = overflow;
          localSkipToIdr = skipToNextIdr;
        } else if (!stopRequested) {
          consumePes();
        }
      }

      segLen = slot.len;
      uint32_t played;
      Serial.printf("[TV] keyframes=%u hidden=%u remaining=%ldms\n", slot.keyCount, dec.hidden,
                    slot.timed && audioPosition(played) ? (long)TvTime::deltaMs(slot.endPts, played) : -1L);
      Serial.printf("[TVDBG] seg=%lu len=%u pid=%d hdr=%d au=%lu skipNR=%lu skipIDR=%lu out=%lu noOut=%lu err=%lu(0x%lx) late=%ldms failSz=%ld allocN=%lu intB=%lu psB=%lu maxPs=%uK maxInt=%uK\n",
                    (unsigned long)curSeq, (unsigned)segLen, videoPid, (int)dec.headerDone,
                    (unsigned long)dbgAu, (unsigned long)dbgSkipNonRef, (unsigned long)dbgSkipIdr,
                    (unsigned long)dbgOut, (unsigned long)dbgNoOut, (unsigned long)dbgErr,
                    (unsigned long)dbgLastErr, (long)(millis() - segStartMs),
                    (long)sAllocFailSz, (unsigned long)sAllocCount, (unsigned long)sAllocIntBytes,
                    (unsigned long)sAllocPsramBytes,
                    (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024),
                    (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
      dec.hidden = 0;
      dbgAu = dbgSkipNonRef = dbgSkipIdr = dbgOut = dbgNoOut = dbgErr = 0;
      if (!released && segMutex && xSemaphoreTake(segMutex, portMAX_DELAY) == pdTRUE) {
        segSlots[slotIdx].decoding = false;
        xSemaphoreGive(segMutex);
      }
    }

    heap_caps_free(tail);
    heap_caps_free(pesBuf);
    dec.destroy(this);
  }
};
