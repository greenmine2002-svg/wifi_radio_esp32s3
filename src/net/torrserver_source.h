#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <SD.h>
#include <base64.h>
#include <vector>
#include <algorithm>

struct TorrItem {
  String hash;
  String title;
  String poster;
  int    fileCount = 0;
};

struct TorrTrack {
  int      id   = 0;
  String   path;
  String   name;
  uint64_t size = 0;
};

class TorrServerSource {
public:
  String serverUrl;     // например http://10.196.26.219:8090
  String authUser;
  String authPass;
  bool   isSilo = false; // автоопределяется: true = Silo (/api/...), false = MatriX (/torrents, /stream)
  bool   apiDetected = false;

  std::vector<TorrItem>  torrents;
  std::vector<TorrTrack> tracks;

  String activeHash;
  String activeTitle;
  String activeCoverUrl;
  int    activeTrackIdx = -1;
  String lastError;

  void begin() {
    loadConfig();
  }

  bool isConfigured() const {
    return serverUrl.length() >= 10;
  }

  static String normalizeServerUrl(const String& raw) {
    String s = raw;
    s.trim();
    if (s.length() == 0) return "";
    if (!s.startsWith("http://") && !s.startsWith("https://")) {
      s = "http://" + s;
    }
    while (s.endsWith("/")) s.remove(s.length() - 1);
    return s;
  }

  void loadConfig() {
    Preferences p;
    p.begin("torr", true);
    serverUrl      = normalizeServerUrl(p.getString("url", ""));
    authUser       = p.getString("user", "");
    authPass       = p.getString("pass", "");
    activeHash     = p.getString("hash", "");
    activeTitle    = p.getString("title", "");
    activeTrackIdx = p.getInt("idx", 0);
    p.end();
    apiDetected = false;
  }

  void saveConfig(const String& url, const String& user = "", const String& pass = "") {
    serverUrl = normalizeServerUrl(url);
    authUser  = user; authUser.trim();
    authPass  = pass; authPass.trim();
    apiDetected = false;
    Preferences p;
    p.begin("torr", false);
    p.putString("url", serverUrl);
    p.putString("user", authUser);
    p.putString("pass", authPass);
    p.end();
  }

  void saveActiveState() const {
    Preferences p;
    p.begin("torr", false);
    p.putString("hash", activeHash);
    p.putString("title", activeTitle);
    p.putInt("idx", activeTrackIdx);
    p.end();
  }

  String buildAuthHeader() const {
    if (authUser.length() == 0) return "";
    String creds = authUser + ":" + authPass;
    return "Basic " + base64::encode(creds);
  }

  // Прямой HTTP URL для стриминга файла (поддерживает Range, MatriX и Silo)
  // extHint (напр. ".mp3", ".flac") добавляется в query-хвост, чтобы ESP32-audioI2S
  // точно определил кодек даже при Content-Type: application/octet-stream (Android Silo).
  String streamUrl(const String& hash, int fileId, const String& filePath = "") const {
    if (!isConfigured() || hash.length() < 8 || fileId < 0) return "";
    String base = serverUrl;
    if (authUser.length() > 0 && base.startsWith("http://") && base.indexOf('@') < 0) {
      base = "http://" + authUser + ":" + authPass + "@" + base.substring(7);
    }
    String ext = ".mp3";
    int dot = filePath.lastIndexOf('.');
    if (dot > 0 && dot + 1 < (int)filePath.length()) {
      String e = filePath.substring(dot);
      e.toLowerCase();
      if (e.length() <= 5) ext = e;
    }
    if (isSilo) {
      return base + "/api/stream/" + hash + "/" + String(fileId) + "?f=a" + ext;
    }
    return base + "/stream/audio?link=" + hash + "&index=" + String(fileId) + "&play&f=a" + ext;
  }

  // Автоопределение типа сервера (Silo vs MatriX) и проверка связи
  bool ping(String& outVer) {
    outVer = "";
    lastError = "";
    if (!isConfigured()) { lastError = "Укажите адрес TorrServer"; return false; }

    // 1) Пробуем новый Silo API: GET /api/system/ping
    {
      WiFiClient cli;
      HTTPClient http;
      http.setConnectTimeout(3500);
      http.setTimeout(4000);
      if (http.begin(cli, serverUrl + "/api/system/ping")) {
        String auth = buildAuthHeader();
        if (auth.length() > 0) http.addHeader("Authorization", auth);
        int code = http.GET();
        if (code == 200) {
          String body = http.getString();
          http.end();
          isSilo = true;
          apiDetected = true;
          String ver = extractFieldStr(body.c_str(), body.c_str() + body.length(), "version");
          outVer = ver.length() > 0 ? ver : "Silo";
          return true;
        }
        http.end();
        if (code <= 0) {
          lastError = "Нет связи с TorrServer";
          return false;
        }
      }
    }

    // 2) Пробуем классический MatriX API: GET /echo
    {
      WiFiClient cli;
      HTTPClient http;
      http.setConnectTimeout(3500);
      http.setTimeout(4000);
      if (http.begin(cli, serverUrl + "/echo")) {
        String auth = buildAuthHeader();
        if (auth.length() > 0) http.addHeader("Authorization", auth);
        int code = http.GET();
        if (code == 200) {
          outVer = http.getString();
          outVer.trim();
          http.end();
          isSilo = false;
          apiDetected = true;
          return true;
        }
        lastError = (code > 0) ? ("HTTP " + String(code)) : "Нет связи с TorrServer";
        http.end();
      }
    }
    return false;
  }

  bool ensureDetected() {
    if (apiDetected) return true;
    String dummy;
    return ping(dummy);
  }

  // Универсальный HTTP-запрос (GET / POST / DELETE) с чтением ответа в PSRAM-буфер
  bool httpRequestApi(const char* method, const String& path, const String& jsonBody,
                      char*& outBuf, size_t& outLen, size_t maxBytes = 131072) {
    outBuf = nullptr;
    outLen = 0;
    lastError = "";
    if (!isConfigured()) { lastError = "Адрес TorrServer не настроен"; return false; }

    WiFiClient cli;
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(12000);
    if (!http.begin(cli, serverUrl + path)) {
      lastError = "Не удалось подключиться к TorrServer";
      return false;
    }
    if (jsonBody.length() > 0) http.addHeader("Content-Type", "application/json");
    String auth = buildAuthHeader();
    if (auth.length() > 0) http.addHeader("Authorization", auth);

    int code = -1;
    if (strcmp(method, "GET") == 0) code = http.GET();
    else if (strcmp(method, "POST") == 0) code = http.POST(jsonBody);
    else code = http.sendRequest(method, (uint8_t*)jsonBody.c_str(), jsonBody.length());

    if (code < 200 || code >= 300) {
      lastError = (code > 0) ? ("Ошибка TorrServer: HTTP " + String(code)) : "TorrServer не отвечает";
      http.end();
      return false;
    }

    int contentLen = http.getSize();
    size_t allocSz = (contentLen > 0 && (size_t)contentLen < maxBytes) ? ((size_t)contentLen + 1) : maxBytes;
    char* buf = (char*)ps_malloc(allocSz);
    if (!buf) {
      http.end();
      lastError = "Недостаточно PSRAM";
      return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    size_t got = 0;
    unsigned long t0 = millis();
    while (got + 1 < allocSz && (millis() - t0) < 12000UL) {
      if (!stream) break;
      size_t avail = stream->available();
      if (avail > 0) {
        size_t toRead = min(avail, allocSz - 1 - got);
        int n = stream->readBytes((uint8_t*)(buf + got), toRead);
        if (n > 0) { got += (size_t)n; t0 = millis(); }
      } else if (!http.connected()) {
        break;
      } else {
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      if (contentLen > 0 && (int)got >= contentLen) break;
    }
    buf[got] = '\0';
    http.end();
    outBuf = buf;
    outLen = got;
    return true;
  }

  // Вспомогательный разбор JSON-строки (с поддержкой \", \\, \/, \uXXXX)
  static String unescapeJsonStr(const char* p, size_t len) {
    String out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
      char c = p[i];
      if (c == '\\' && i + 1 < len) {
        char n = p[++i];
        if (n == '"' || n == '\\' || n == '/') out += n;
        else if (n == 'n') out += ' ';
        else if (n == 'r') {}
        else if (n == 't') out += ' ';
        else if (n == 'u' && i + 4 < len) {
          uint32_t cp = 0;
          bool ok = true;
          for (int k = 1; k <= 4; ++k) {
            char h = p[i + k];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= (uint32_t)(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= (uint32_t)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') cp |= (uint32_t)(h - 'A' + 10);
            else { ok = false; break; }
          }
          if (ok) {
            i += 4;
            if (cp < 0x80) out += (char)cp;
            else if (cp < 0x800) {
              out += (char)(0xC0 | (cp >> 6));
              out += (char)(0x80 | (cp & 0x3F));
            } else {
              out += (char)(0xE0 | (cp >> 12));
              out += (char)(0x80 | ((cp >> 6) & 0x3F));
              out += (char)(0x80 | (cp & 0x3F));
            }
          }
        } else {
          out += n;
        }
      } else {
        out += c;
      }
    }
    return out;
  }

  // Извлекает значение строкового поля "key":"..." внутри [start, end)
  static String extractFieldStr(const char* start, const char* end, const char* key) {
    String pat = String("\"") + key + "\"";
    const char* p = start;
    while (p < end) {
      const char* f = strstr(p, pat.c_str());
      if (!f || f >= end) return "";
      const char* q = f + pat.length();
      while (q < end && (*q == ' ' || *q == '\t' || *q == ':')) ++q;
      if (q < end && *q == '"') {
        ++q;
        const char* s = q;
        while (q < end) {
          if (*q == '\\' && q + 1 < end) { q += 2; continue; }
          if (*q == '"') break;
          ++q;
        }
        return unescapeJsonStr(s, (size_t)(q - s));
      }
      p = f + pat.length();
    }
    return "";
  }

  // Извлекает числовое поле "key":123 внутри [start, end)
  static uint64_t extractFieldNum(const char* start, const char* end, const char* key) {
    String pat = String("\"") + key + "\"";
    const char* f = strstr(start, pat.c_str());
    if (!f || f >= end) return 0;
    const char* q = f + pat.length();
    while (q < end && (*q == ' ' || *q == '\t' || *q == ':')) ++q;
    uint64_t v = 0;
    while (q < end && *q >= '0' && *q <= '9') {
      v = v * 10ULL + (uint64_t)(*q - '0');
      ++q;
    }
    return v;
  }

  static bool isAudioFilename(const String& path) {
    String low = path;
    low.toLowerCase();
    return low.endsWith(".mp3") || low.endsWith(".flac") || low.endsWith(".ogg") ||
           low.endsWith(".m4a") || low.endsWith(".aac")  || low.endsWith(".wav") ||
           low.endsWith(".opus");
  }

  static bool isImageFilename(const String& path) {
    String low = path;
    low.toLowerCase();
    return low.endsWith(".jpg") || low.endsWith(".jpeg");
  }

  static String cleanTrackName(const String& path) {
    int slash = max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
    String name = (slash >= 0) ? path.substring(slash + 1) : path;
    int dot = name.lastIndexOf('.');
    if (dot > 0) name = name.substring(0, dot);
    name.replace('_', ' ');
    name.trim();
    return name.length() > 0 ? name : path;
  }

  static bool naturalLess(const String& a, const String& b) {
    size_t ia = 0, ib = 0;
    while (ia < a.length() && ib < b.length()) {
      bool da = isdigit((unsigned char)a[ia]);
      bool db = isdigit((unsigned char)b[ib]);
      if (da && db) {
        uint64_t na = 0, nb = 0;
        while (ia < a.length() && isdigit((unsigned char)a[ia])) na = na * 10 + (a[ia++] - '0');
        while (ib < b.length() && isdigit((unsigned char)b[ib])) nb = nb * 10 + (b[ib++] - '0');
        if (na != nb) return na < nb;
      } else {
        char ca = tolower((unsigned char)a[ia++]);
        char cb = tolower((unsigned char)b[ib++]);
        if (ca != cb) return ca < cb;
      }
    }
    return a.length() < b.length();
  }

  // Загрузить список раздач с TorrServer (Silo: GET /api/torrents, MatriX: POST /torrents)
  bool fetchList() {
    if (!ensureDetected()) return false;
    char* buf = nullptr;
    size_t len = 0;
    bool ok = isSilo
      ? httpRequestApi("GET", "/api/torrents", "", buf, len, 131072)
      : httpRequestApi("POST", "/torrents", "{\"action\":\"list\"}", buf, len, 131072);
    if (!ok) return false;

    torrents.clear();
    // В Silo ответ обёрнут в {"torrents":[...]}, в MatriX — сразу [...]
    const char* scanStart = buf;
    const char* tKey = strstr(buf, "\"torrents\"");
    if (tKey) {
      const char* br = strchr(tKey, '[');
      if (br) scanStart = br + 1;
    } else {
      const char* br = strchr(buf, '[');
      if (br) scanStart = br + 1;
    }

    int depth = 0;
    bool inStr = false;
    const char* objStart = nullptr;
    for (const char* p = scanStart; p < buf + len; ++p) {
      char c = *p;
      if (inStr) {
        if (c == '\\' && p + 1 < buf + len) { ++p; continue; }
        if (c == '"') inStr = false;
        continue;
      }
      if (c == '"') { inStr = true; continue; }
      if (c == ']' && depth == 0) break;
      if (c == '{') {
        if (depth == 0) objStart = p;
        ++depth;
      } else if (c == '}') {
        --depth;
        if (depth == 0 && objStart) {
          const char* objEnd = p + 1;
          String h = extractFieldStr(objStart, objEnd, "hash");
          if (h.length() >= 8) {
            TorrItem it;
            it.hash   = h;
            it.title  = extractFieldStr(objStart, objEnd, "title");
            if (it.title.length() == 0) it.title = extractFieldStr(objStart, objEnd, "name");
            if (it.title.length() == 0) it.title = h.substring(0, 12);
            it.poster = extractFieldStr(objStart, objEnd, "poster");
            torrents.push_back(it);
          }
          objStart = nullptr;
        }
      }
    }
    free(buf);
    return true;
  }

  // Загрузить список аудиофайлов выбранной раздачи
  bool fetchTracks(const String& hash) {
    if (hash.length() < 8) { lastError = "Неверный хэш"; return false; }
    if (!ensureDetected()) return false;
    char* buf = nullptr;
    size_t len = 0;
    bool ok = isSilo
      ? httpRequestApi("GET", "/api/torrents/" + hash, "", buf, len, 196608)
      : httpRequestApi("POST", "/torrents", String("{\"action\":\"get\",\"hash\":\"") + hash + "\"}", buf, len, 196608);
    if (!ok) return false;

    tracks.clear();
    activeHash = hash;
    String t = extractFieldStr(buf, buf + len, "title");
    if (t.length() == 0) t = extractFieldStr(buf, buf + len, "name");
    if (t.length() > 0) activeTitle = t;
    String poster = extractFieldStr(buf, buf + len, "poster");
    activeCoverUrl = (poster.startsWith("http://") || poster.startsWith("https://")) ? poster : "";

    int bestCoverId = 0;
    int bestCoverPrio = 0;

    // Ищем массив "file_stats":[...] (и в MatriX, и в Silo) или "files":[...]
    const char* fs = strstr(buf, "\"file_stats\"");
    if (!fs) fs = strstr(buf, "\"files\"");
    if (fs) {
      const char* arrStart = strchr(fs, '[');
      if (arrStart) {
        int depth = 0;
        bool inStr = false;
        const char* objStart = nullptr;
        for (const char* p = arrStart + 1; p < buf + len; ++p) {
          char c = *p;
          if (inStr) {
            if (c == '\\' && p + 1 < buf + len) { ++p; continue; }
            if (c == '"') inStr = false;
            continue;
          }
          if (c == '"') { inStr = true; continue; }
          if (c == ']' && depth == 0) break;
          if (c == '{') {
            if (depth == 0) objStart = p;
            ++depth;
          } else if (c == '}') {
            --depth;
            if (depth == 0 && objStart) {
              const char* objEnd = p + 1;
              int fid = (int)extractFieldNum(objStart, objEnd, "id");
              String path = extractFieldStr(objStart, objEnd, "path");
              uint64_t fsz = extractFieldNum(objStart, objEnd, "length");
              if (fid >= 0 && path.length() > 0) {
                if (isAudioFilename(path)) {
                  TorrTrack tr;
                  tr.id   = fid;
                  tr.path = path;
                  tr.name = cleanTrackName(path);
                  tr.size = fsz;
                  tracks.push_back(tr);
                } else if (isImageFilename(path) && fsz > 1024 && fsz <= 500000) {
                  String low = path; low.toLowerCase();
                  int prio = 1;
                  if (low.indexOf("cover") >= 0 || low.indexOf("folder") >= 0 || low.indexOf("front") >= 0) prio = 3;
                  if (prio > bestCoverPrio) {
                    bestCoverPrio = prio;
                    bestCoverId = fid;
                  }
                }
              }
              objStart = nullptr;
            }
          }
        }
      }
    }
    free(buf);

    if (bestCoverId > 0 && activeCoverUrl.length() == 0) {
      activeCoverUrl = streamUrl(hash, bestCoverId);
    }

    std::sort(tracks.begin(), tracks.end(), [](const TorrTrack& a, const TorrTrack& b) {
      return naturalLess(a.path, b.path);
    });

    if (tracks.empty()) {
      lastError = "В раздаче не найдено аудиофайлов (или метаданные ещё грузятся — повторите через 3 сек)";
      return false;
    }
    return true;
  }

  // Добавить magnet-ссылку на TorrServer и вернуть её хэш
  bool addMagnet(const String& rawLink, String& outHash) {
    outHash = "";
    String link = rawLink;
    link.trim();
    if (link.length() < 10) { lastError = "Вставьте magnet-ссылку"; return false; }
    if (!ensureDetected()) return false;

    String esc;
    esc.reserve(link.length() + 16);
    for (size_t i = 0; i < link.length(); ++i) {
      char c = link[i];
      if (c == '"' || c == '\\') esc += '\\';
      if (c >= 0x20) esc += c;
    }
    String req = isSilo
      ? (String("{\"link\":\"") + esc + "\",\"save_to_db\":true}")
      : (String("{\"action\":\"add\",\"link\":\"") + esc + "\",\"save_to_db\":true}");
    char* buf = nullptr;
    size_t len = 0;
    bool ok = isSilo
      ? httpRequestApi("POST", "/api/torrents", req, buf, len, 32768)
      : httpRequestApi("POST", "/torrents", req, buf, len, 32768);
    if (!ok) return false;

    outHash = extractFieldStr(buf, buf + len, "hash");
    free(buf);
    if (outHash.length() < 8) {
      lastError = "TorrServer не вернул хэш раздачи";
      return false;
    }
    return true;
  }

  bool uploadTorrentFile(const uint8_t* data, size_t dataLen, const String& fileName, String& outHash) {
    outHash = "";
    if (!data || dataLen < 16) { lastError = "Пустой .torrent-файл"; return false; }
    if (!ensureDetected()) return false;

    String safeName = fileName.length() ? fileName : "upload.torrent";
    safeName.replace("\"", "_");
    safeName.replace("\r", "");
    safeName.replace("\n", "");

    const String boundary = "----WinegretTorrBoundary7MA4YWxk";
    String head;
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"save\"\r\n\r\ntrue\r\n";
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"file\"; filename=\"" + safeName + "\"\r\n";
    head += "Content-Type: application/x-bittorrent\r\n\r\n";
    String tail = "\r\n--" + boundary + "--\r\n";

    size_t totalLen = head.length() + dataLen + tail.length();
    uint8_t* body = (uint8_t*)ps_malloc(totalLen);
    if (!body) { lastError = "Недостаточно PSRAM для загрузки .torrent"; return false; }
    memcpy(body, head.c_str(), head.length());
    memcpy(body + head.length(), data, dataLen);
    memcpy(body + head.length() + dataLen, tail.c_str(), tail.length());

    const char* ep = isSilo ? "/api/torrents/upload" : "/torrent/upload";
    String url = serverUrl + ep;
    WiFiClient cli;
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(15000);
    if (!http.begin(cli, url)) {
      free(body);
      lastError = "Неверный URL TorrServer";
      return false;
    }
    String auth = buildAuthHeader();
    if (auth.length() > 0) http.addHeader("Authorization", auth);
    http.addHeader("Content-Type", "multipart/form-data; boundary=" + boundary);
    int code = http.POST(body, totalLen);
    String resp = (code >= 200 && code < 300) ? http.getString() : "";
    http.end();

    // Фоллбек на /torrent/upload, если Silo не поддерживает /api/torrents/upload
    if ((code < 200 || code >= 300) && isSilo) {
      WiFiClient cli2;
      HTTPClient http2;
      http2.setConnectTimeout(5000);
      http2.setTimeout(15000);
      if (http2.begin(cli2, serverUrl + "/torrent/upload")) {
        if (auth.length() > 0) http2.addHeader("Authorization", auth);
        http2.addHeader("Content-Type", "multipart/form-data; boundary=" + boundary);
        code = http2.POST(body, totalLen);
        if (code >= 200 && code < 300) resp = http2.getString();
        http2.end();
      }
    }
    free(body);

    if (code < 200 || code >= 300) {
      lastError = (code > 0) ? ("Ошибка загрузки .torrent: HTTP " + String(code)) : "TorrServer не отвечает";
      return false;
    }
    outHash = extractFieldStr(resp.c_str(), resp.c_str() + resp.length(), "hash");
    if (outHash.length() < 8) {
      lastError = "TorrServer не вернул хэш после загрузки .torrent";
      return false;
    }
    return true;
  }

  bool removeTorrent(const String& hash) {
    if (hash.length() < 8) return false;
    if (!ensureDetected()) return false;
    char* buf = nullptr;
    size_t len = 0;
    bool ok = isSilo
      ? httpRequestApi("DELETE", "/api/torrents/" + hash, "", buf, len, 4096)
      : httpRequestApi("POST", "/torrents", String("{\"action\":\"rem\",\"hash\":\"") + hash + "\"}", buf, len, 4096);
    if (buf) free(buf);
    return ok;
  }

  static String sanitizeFatName(const String& raw, size_t maxLen = 48) {
    String out;
    out.reserve(min(raw.length(), maxLen));
    for (size_t i = 0; i < raw.length() && out.length() < maxLen; ++i) {
      char c = raw[i];
      if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
        out += '_';
      } else if ((uint8_t)c >= 0x20) {
        out += c;
      }
    }
    out.trim();
    while (out.endsWith(".")) out.remove(out.length() - 1);
    out.trim();
    return out.length() > 0 ? out : String("Torrent");
  }
};
