#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <MD5Builder.h>
#include <vector>
#include <time.h>

// =========================================================================
// Автономный клиент неофициального API Яндекс Музыки для ESP32-S3 (PSRAM)
// Не требует сторонних библиотек (использует встроенные HTTPClient + MD5Builder)
// =========================================================================

enum YmSourceType {
  YM_SRC_WAVE = 0,
  YM_SRC_FAVS = 1,
  YM_SRC_LIKES = 2,
  YM_SRC_PLAYLIST = 3
};

struct YmSource {
  YmSourceType type = YM_SRC_WAVE;
  int32_t      kind = 0;
  String       title;
  int          trackCount = 0;
};

struct YmTrack {
  String   id;
  String   albumId;
  String   title;
  String   artist;
  String   album;
  String   coverUri;
  uint32_t durationSec = 0;
};

struct YmShortTrackId {
  String id;
  String albumId;
};

class YandexMusicClient {
public:
  static constexpr size_t API_BUF_SIZE = 256 * 1024; // 256 КБ в PSRAM

  String   token;
  String   uid;
  String   login;
  bool     accountOk  = false;
  bool     hasPlus    = false;
  String   lastError;
  String   waveBatchId;

  std::vector<YmSource>       sources;
  std::vector<YmTrack>        queue;
  std::vector<YmShortTrackId> likedIds;
  size_t                      likedLoadedOffset = 0;

  void setMutex(SemaphoreHandle_t m) {
    dataMutex = m;
  }

  void lockData() const {
    if (dataMutex) xSemaphoreTake(dataMutex, portMAX_DELAY);
  }

  void unlockData() const {
    if (dataMutex) xSemaphoreGive(dataMutex);
  }

  void setError(const String& err) {
    lockData();
    lastError = err;
    unlockData();
  }

  bool init() {
    if (!apiBuf) {
      apiBuf = (char*)ps_malloc(API_BUF_SIZE);
    }
    resetDefaultSources();
    loadToken();
    return (apiBuf != nullptr);
  }
  void releaseApiBuf() {
    if (apiBuf) { free(apiBuf); apiBuf = nullptr; }
  }

  int localFavCount = 0;

  void resetDefaultSources() {
    sources.clear();
    sources.push_back({YM_SRC_WAVE,  0, "Моя волна",    0});
    sources.push_back({YM_SRC_FAVS,  0, "Избранное",    localFavCount});
    sources.push_back({YM_SRC_LIKES, 0, "Мне нравится", 0});
  }

  void updateFavSourceCount(int cnt) {
    lockData();
    localFavCount = cnt;
    for (auto& s : sources) {
      if (s.type == YM_SRC_FAVS) { s.trackCount = cnt; break; }
    }
    unlockData();
  }

  void setQueueFromTracks(const std::vector<YmTrack>& list) {
    std::vector<YmTrack> copy = list;
    lockData();
    queue.swap(copy);
    lastError = "";
    unlockData();
  }

  bool hasToken() const {
    lockData();
    bool result = token.length() >= 16;
    unlockData();
    return result;
  }

  void loadToken() {
    token = "";
    if (!LittleFS.exists("/ym_token.txt")) return;
    File f = LittleFS.open("/ym_token.txt", "r");
    if (!f) return;
    token = f.readStringUntil('\n');
    token.trim();
    f.close();
  }

  void saveToken(const String& newToken) {
    String normalized = newToken;
    normalized.trim();
    // Убираем обрамляющие кавычки/угловые скобки, если скопировали из чата/инструкции
    while (normalized.length() >= 2 &&
           ((normalized.startsWith("\"") && normalized.endsWith("\"")) ||
            (normalized.startsWith("'") && normalized.endsWith("'")))) {
      normalized = normalized.substring(1, normalized.length() - 1);
      normalized.trim();
    }
    // Если пользователь вставил всю адресную строку вида https://music.yandex.ru/#access_token=y0_...&token_type=bearer
    int tokPos = normalized.indexOf("access_token=");
    if (tokPos >= 0) normalized = normalized.substring(tokPos + 13);
    if (normalized.startsWith("OAuth ")) normalized = normalized.substring(6);
    int amp = normalized.indexOf('&');
    if (amp > 0) normalized = normalized.substring(0, amp);
    int hash = normalized.indexOf('#');
    if (hash > 0) normalized = normalized.substring(0, hash);
    normalized.trim();

    lockData();
    token = normalized;
    accountOk = false;
    uid = "";
    login = "";
    lastError = "";
    queue.clear();
    likedIds.clear();
    likedLoadedOffset = 0;
    waveBatchId = "";
    resetDefaultSources();
    unlockData();

    if (normalized.length() == 0) {
      LittleFS.remove("/ym_token.txt");
      return;
    }
    File f = LittleFS.open("/ym_token.txt", "w");
    if (f) {
      f.println(normalized);
      f.close();
    }
  }

  // Используем исходник высокого разрешения, чтобы обложка не размывалась в заставке.
  static String buildCoverUrl(const String& coverUri) {
    if (coverUri.length() < 5) return "";
    String u = coverUri;
    u.replace("%%", "600x600");
    if (u.startsWith("http://") || u.startsWith("https://")) return u;
    if (u.startsWith("//")) return "https:" + u;
    return "https://" + u;
  }

  // 1. Проверка токена и получение UID + логина
  bool checkAccount() {
    if (!hasToken()) {
      lockData(); lastError = "Токен не задан"; accountOk = false; unlockData();
      return false;
    }
    size_t len = 0;
    int code = apiRequest("GET", "https://api.music.yandex.net/account/status", nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      String err = (code == 401 || code == 403) ? "Неверный или просроченный токен" : ("Ошибка сети (" + String(code) + ")");
      lockData(); lastError = err; accountOk = false; unlockData();
      return false;
    }

    int accObj = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "account");
    if (accObj < 0 || apiBuf[accObj] != '{') {
      lockData(); lastError = "Некорректный ответ API"; accountOk = false; unlockData();
      return false;
    }
    int accEnd = findMatchingDelim(apiBuf, (int)len, accObj, '{', '}');
    if (accEnd < 0) accEnd = (int)len - 1;

    int64_t uidNum = 0;
    if (!parseIntField(apiBuf, (int)len, accObj, accEnd, "uid", uidNum) || uidNum <= 0) {
      lockData(); lastError = "UID не найден (проверьте токен)"; accountOk = false; unlockData();
      return false;
    }

    String newUid = String((long long)uidNum);
    String newLogin = parseStringField(apiBuf, (int)len, accObj, accEnd, "login");
    if (newLogin.length() == 0) newLogin = "UID " + newUid;

    int plusPos = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "hasPlus");
    bool newPlus = (plusPos >= 0 && plusPos + 4 <= (int)len && strncmp(apiBuf + plusPos, "true", 4) == 0);

    lockData();
    uid       = newUid;
    login     = newLogin;
    hasPlus   = newPlus;
    accountOk = true;
    lastError = "";
    unlockData();

    Serial.printf("[YM] Аккаунт OK: %s (UID %s, Plus=%d)\n", newLogin.c_str(), newUid.c_str(), newPlus ? 1 : 0);
    return true;
  }

  // 2. Загрузка списка пользовательских плейлистов (потокобезопасный swap)
  bool fetchPlaylists() {
    if (!accountOk && !checkAccount()) return false;

    String url = "https://api.music.yandex.net/users/" + uid + "/playlists/list";
    size_t len = 0;
    int code = apiRequest("GET", url, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      Serial.printf("[YM] Не удалось загрузить плейлисты (%d)\n", code);
      return false;
    }

    int resArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "result");
    if (resArr < 0 || apiBuf[resArr] != '[') return false;
    int resEnd = findMatchingDelim(apiBuf, (int)len, resArr, '[', ']');
    if (resEnd < 0) resEnd = (int)len - 1;
    int limLen = min(resEnd + 1, (int)len);

    std::vector<YmSource> newSources;
    newSources.reserve(16);
    newSources.push_back({YM_SRC_WAVE,  0, "Моя волна",    0});
    newSources.push_back({YM_SRC_FAVS,  0, "Избранное",    localFavCount});
    newSources.push_back({YM_SRC_LIKES, 0, "Мне нравится", 0});

    int pos = resArr + 1;
    while (pos < resEnd && newSources.size() < 32) {
      int objStart = findNextObjectInArray(apiBuf, pos, resEnd);
      if (objStart < 0) break;
      int objEnd = findMatchingDelim(apiBuf, limLen, objStart, '{', '}');
      if (objEnd < 0) break;

      int64_t kind = 0, tc = 0;
      String title = parseStringField(apiBuf, limLen, objStart, objEnd, "title", true);
      parseIntField(apiBuf, limLen, objStart, objEnd, "kind", kind, true);
      parseIntField(apiBuf, limLen, objStart, objEnd, "trackCount", tc, true);

      if (kind > 0 && title.length() > 0 && tc > 0) {
        newSources.push_back({YM_SRC_PLAYLIST, (int32_t)kind, title, (int)tc});
      }
      pos = objEnd + 1;
    }

    size_t cnt = newSources.size();
    lockData();
    sources.swap(newSources);
    unlockData();

    Serial.printf("[YM] Источников загружено: %u\n", (unsigned)cnt);
    return true;
  }

  // 3. Загрузка порции треков «Моей волны» (Rotor)
  bool fetchWaveBatch(const String& prevTrackId, bool clearExisting) {
    if (!accountOk && !checkAccount()) return false;

    String url = "https://api.music.yandex.net/rotor/station/user:onyourwave/tracks?settings2=true";
    if (prevTrackId.length() > 0) {
      url += "&queue=" + prevTrackId;
    }

    size_t len = 0;
    int code = apiRequest("GET", url, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      setError("Ошибка Моей волны (" + String(code) + ")");
      return false;
    }

    String bid = parseStringField(apiBuf, (int)len, 0, (int)len, "batchId");
    if (bid.length() > 0) {
      lockData();
      waveBatchId = bid;
      unlockData();
    }

    int seqArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "sequence");
    if (seqArr < 0 || apiBuf[seqArr] != '[') {
      setError("Пустой ответ Моей волны");
      return false;
    }
    int seqEnd = findMatchingDelim(apiBuf, (int)len, seqArr, '[', ']');
    if (seqEnd < 0) seqEnd = (int)len - 1;
    int limLen = min(seqEnd + 1, (int)len);

    std::vector<YmTrack> parsed;
    parsed.reserve(16);

    int pos = seqArr + 1;
    while (pos < seqEnd && parsed.size() < 40) {
      int itemStart = findNextObjectInArray(apiBuf, pos, seqEnd);
      if (itemStart < 0) break;
      int itemEnd = findMatchingDelim(apiBuf, limLen, itemStart, '{', '}');
      if (itemEnd < 0) break;

      int trStart = findValueAfterKey(apiBuf, min(itemEnd + 1, (int)len), itemStart, itemEnd, "track");
      if (trStart >= 0 && apiBuf[trStart] == '{') {
        int trEnd = findMatchingDelim(apiBuf, min(itemEnd + 1, (int)len), trStart, '{', '}');
        if (trEnd > trStart) {
          YmTrack tr;
          if (parseTrackObject(apiBuf, min(trEnd + 1, (int)len), trStart, trEnd, tr)) {
            parsed.push_back(std::move(tr));
          }
        }
      }
      pos = itemEnd + 1;
    }

    int added = (int)parsed.size();
    size_t totalQ = 0;
    lockData();
    if (clearExisting) {
      queue.swap(parsed);
    } else {
      for (auto& tr : parsed) {
        if (queue.size() < 60) queue.push_back(std::move(tr));
      }
    }
    totalQ = queue.size();
    if (added > 0 || totalQ > 0) lastError = "";
    else lastError = "Моя волна не вернула треки";
    unlockData();

    if (added == 0 && totalQ == 0) return false;
    Serial.printf("[YM] Моя волна: +%d треков (всего в очереди %u)\n", added, (unsigned)totalQ);
    return true;
  }

  // Отправка фидбека «Моей волне» (radioStarted / trackStarted / trackFinished / skip)
  void sendWaveFeedback(const char* type, const YmTrack* tr, uint32_t playedSec = 0) {
    String batchId;
    lockData();
    bool tokenAvailable = token.length() >= 16;
    batchId = waveBatchId;
    unlockData();
    if (!tokenAvailable || batchId.length() == 0) return;

    char tsBuf[32] = "2026-11-24T12:00:00Z";
    struct tm tmNow;
    if (getLocalTime(&tmNow, 5)) {
      strftime(tsBuf, sizeof(tsBuf), "%Y-%m-%dT%H:%M:%SZ", &tmNow);
    }

    String body = "{\"type\":\"" + String(type) + "\",\"timestamp\":\"" + String(tsBuf) + "\"";
    if (strcmp(type, "radioStarted") == 0) {
      body += ",\"from\":\"esp32-radio\"";
    } else if (tr && tr->id.length() > 0) {
      String tid = tr->id;
      if (tr->albumId.length() > 0) tid += ":" + tr->albumId;
      body += ",\"trackId\":\"" + tid + "\"";
      if (strcmp(type, "trackFinished") == 0 || strcmp(type, "skip") == 0) {
        body += ",\"totalPlayedSeconds\":" + String(playedSec);
      }
    }
    body += "}";

    String url = "https://api.music.yandex.net/rotor/station/user:onyourwave/feedback?batch-id=" + batchId;
    size_t len = 0;
    apiRequest("POST", url, body.c_str(), "application/json", len);
  }

  // 4. Загрузка списка ID из «Мне нравится» и первой пачки метаданных
  bool loadLikedTracks() {
    if (!accountOk && !checkAccount()) return false;

    String url = "https://api.music.yandex.net/users/" + uid + "/likes/tracks";
    size_t len = 0;
    int code = apiRequest("GET", url, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      setError("Ошибка загрузки лайков (" + String(code) + ")");
      return false;
    }

    int trArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "tracks");
    if (trArr < 0 || apiBuf[trArr] != '[') {
      setError("Нет треков в «Мне нравится»");
      return false;
    }
    int trEnd = findMatchingDelim(apiBuf, (int)len, trArr, '[', ']');
    if (trEnd < 0) trEnd = (int)len - 1;
    int limLen = min(trEnd + 1, (int)len);

    likedIds.clear();
    likedIds.reserve(256);
    likedLoadedOffset = 0;

    int pos = trArr + 1;
    while (pos < trEnd && likedIds.size() < 500) {
      int objStart = findNextObjectInArray(apiBuf, pos, trEnd);
      if (objStart < 0) break;
      int objEnd = findMatchingDelim(apiBuf, limLen, objStart, '{', '}');
      if (objEnd < 0) break;

      String id = parseIdField(apiBuf, min(objEnd + 1, (int)len), objStart, objEnd, "id", true);
      String aid = parseIdField(apiBuf, min(objEnd + 1, (int)len), objStart, objEnd, "albumId", true);
      if (id.length() > 0) {
        likedIds.push_back({id, aid});
      }
      pos = objEnd + 1;
    }

    if (likedIds.empty()) {
      setError("Список «Мне нравится» пуст");
      return false;
    }
    lockData();
    queue.clear();
    for (auto& s : sources) { if (s.type == YM_SRC_LIKES) { s.trackCount = (int)likedIds.size(); break; } }
    unlockData();
    Serial.printf("[YM] Найдено лайков: %u\n", (unsigned)likedIds.size());
    return loadMoreLikedTracks(YM_LIKES_PAGE_SIZE);
  }

  // Подгрузка следующей пачки треков из likedIds через POST /tracks
  bool loadMoreLikedTracks(size_t count) {
    if (likedLoadedOffset >= likedIds.size()) return false;
    size_t endIdx = min(likedLoadedOffset + count, likedIds.size());

    String form = "track-ids=";
    for (size_t i = likedLoadedOffset; i < endIdx; i++) {
      if (i > likedLoadedOffset) form += ",";
      form += likedIds[i].id;
    }
    likedLoadedOffset = endIdx;

    return fetchTracksByForm(form, false);
  }

  // 5. Загрузка треков пользовательского плейлиста
  bool loadPlaylistTracks(int32_t kind) {
    if (!accountOk && !checkAccount()) return false;

    String url = "https://api.music.yandex.net/users/" + uid + "/playlists/" + String(kind);
    size_t len = 0;
    int code = apiRequest("GET", url, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      setError("Ошибка плейлиста (" + String(code) + ")");
      return false;
    }

    int trArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "tracks");
    if (trArr < 0 || apiBuf[trArr] != '[') {
      setError("Плейлист пуст");
      return false;
    }
    int trEnd = findMatchingDelim(apiBuf, (int)len, trArr, '[', ']');
    if (trEnd < 0) trEnd = (int)len - 1;
    int limLen = min(trEnd + 1, (int)len);

    std::vector<YmTrack> parsed;
    parsed.reserve(32);
    std::vector<String> missingIds;

    int pos = trArr + 1;
    while (pos < trEnd && parsed.size() < 100) {
      int itemStart = findNextObjectInArray(apiBuf, pos, trEnd);
      if (itemStart < 0) break;
      int itemEnd = findMatchingDelim(apiBuf, limLen, itemStart, '{', '}');
      if (itemEnd < 0) break;

      int innerTr = findValueAfterKey(apiBuf, min(itemEnd + 1, (int)len), itemStart, itemEnd, "track");
      if (innerTr >= 0 && apiBuf[innerTr] == '{') {
        int innerEnd = findMatchingDelim(apiBuf, min(itemEnd + 1, (int)len), innerTr, '{', '}');
        if (innerEnd > innerTr) {
          YmTrack tr;
          if (parseTrackObject(apiBuf, min(innerEnd + 1, (int)len), innerTr, innerEnd, tr)) {
            parsed.push_back(std::move(tr));
          }
        }
      } else {
        String id = parseIdField(apiBuf, min(itemEnd + 1, (int)len), itemStart, itemEnd, "id");
        if (id.length() > 0 && missingIds.size() < 30) missingIds.push_back(id);
      }
      pos = itemEnd + 1;
    }

    if (parsed.empty() && !missingIds.empty()) {
      String form = "track-ids=";
      for (size_t i = 0; i < missingIds.size(); i++) {
        if (i > 0) form += ",";
        form += missingIds[i];
      }
      return fetchTracksByForm(form, true);
    }

    if (parsed.empty()) {
      setError("В плейлисте нет доступных треков");
      return false;
    }

    size_t cnt = parsed.size();
    lockData();
    queue.swap(parsed);
    lastError = "";
    unlockData();
    Serial.printf("[YM] Плейлист %d: загружено %u треков\n", (int)kind, (unsigned)cnt);
    return true;
  }

  // 6. Получение прямой подписанной ссылки MP3 для воспроизведения
  bool resolveTrackUrl(const String& trackId, String& outUrl, uint32_t& outBitrateKbps) {
    outUrl = "";
    outBitrateKbps = 0;
    if (!hasToken() || trackId.length() == 0) return false;

    String infoUrl = "https://api.music.yandex.net/tracks/" + trackId + "/download-info";
    size_t len = 0;
    int code = apiRequest("GET", infoUrl, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      setError("Ошибка download-info (" + String(code) + ")");
      return false;
    }

    int resArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "result");
    if (resArr < 0 || apiBuf[resArr] != '[') {
      setError("Нет ссылок на поток");
      return false;
    }
    int resEnd = findMatchingDelim(apiBuf, (int)len, resArr, '[', ']');
    if (resEnd < 0) resEnd = (int)len - 1;

    // Выбираем оптимальный MP3-поток (без preview, 192 или 320 kbps)
    String bestInfoUrl = "";
    int    bestScore   = -1;
    int    bestBitrate = 0;

    int pos = resArr + 1;
    while (pos < resEnd) {
      int objStart = findNextObjectInArray(apiBuf, pos, resEnd);
      if (objStart < 0) break;
      int objEnd = findMatchingDelim(apiBuf, resEnd + 1, objStart, '{', '}');
      if (objEnd < 0) break;

      String codec = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "codec", true);
      String dlUrl = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "downloadInfoUrl", true);
      int64_t br   = 0;
      parseIntField(apiBuf, objEnd + 1, objStart, objEnd, "bitrateInKbps", br, true);

      int prevPos = findValueAfterKey(apiBuf, objEnd + 1, objStart, objEnd, "preview", true);
      bool isPreview = (prevPos >= 0 && strncmp(apiBuf + prevPos, "true", 4) == 0);

      if (dlUrl.length() > 10 && codec.equalsIgnoreCase("mp3")) {
        int score = isPreview ? 10 : 100;
        #if YM_PREFER_320
        if (br == 320) score += 50;
        else if (br == 192) score += 40;
        else score += (int)(br / 10);
        #else
        if (br == 192) score += 50;
        else if (br == 320) score += 40;
        else if (br == 128) score += 30;
        else score += (int)(br / 10);
        #endif

        if (score > bestScore) {
          bestScore   = score;
          bestInfoUrl = dlUrl;
          bestBitrate = (int)br;
        }
      }
      pos = objEnd + 1;
    }

    if (bestInfoUrl.length() == 0) {
      setError("MP3 поток не найден (нужен Плюс)");
      return false;
    }

    // Запрашиваем host / path / ts / s (формат JSON, с запасным парсером XML)
    String dlReqUrl = bestInfoUrl;
    if (dlReqUrl.indexOf("format=") < 0) {
      dlReqUrl += (dlReqUrl.indexOf('?') >= 0) ? "&format=json" : "?format=json";
    }

    len = 0;
    code = apiRequest("GET", dlReqUrl, nullptr, nullptr, len);
    if (code != 200 || len == 0) {
      setError("Ошибка storage URL (" + String(code) + ")");
      return false;
    }

    String host, path, ts, s;
    if (apiBuf[0] == '{' || strchr(apiBuf, '{') != nullptr) {
      host = parseStringField(apiBuf, (int)len, 0, (int)len, "host");
      path = parseStringField(apiBuf, (int)len, 0, (int)len, "path");
      ts   = parseStringField(apiBuf, (int)len, 0, (int)len, "ts");
      s    = parseStringField(apiBuf, (int)len, 0, (int)len, "s");
    }
    if (host.length() == 0) {
      host = parseXmlTag(apiBuf, (int)len, "host");
      path = parseXmlTag(apiBuf, (int)len, "path");
      ts   = parseXmlTag(apiBuf, (int)len, "ts");
      s    = parseXmlTag(apiBuf, (int)len, "s");
    }

    if (host.length() == 0 || path.length() == 0 || ts.length() == 0 || s.length() == 0) {
      setError("Не разобран download-info");
      return false;
    }

    String sign = computeDownloadSign(path, s);
    outUrl = "https://" + host + "/get-mp3/" + sign + "/" + ts + path;
    outBitrateKbps = (uint32_t)bestBitrate;
    lastError = "";
    Serial.printf("[YM] Поток готов (%d kbps): %s\n", bestBitrate, host.c_str());
    return true;
  }

  static String computeDownloadSign(const String& path, const String& s) {
    String cleanPath = path.startsWith("/") ? path.substring(1) : path;
    String payload = String("XGRlBW9FXlekgbPrRHuSiA") + cleanPath + s;
    MD5Builder md5;
    md5.begin();
    md5.add(payload);
    md5.calculate();
    return md5.toString();
  }

private:
  char*             apiBuf    = nullptr;
  SemaphoreHandle_t dataMutex = nullptr;

  bool fetchTracksByForm(const String& formBody, bool clearExisting) {
    size_t len = 0;
    int code = apiRequest("POST", "https://api.music.yandex.net/tracks",
                          formBody.c_str(), "application/x-www-form-urlencoded", len);
    if (code != 200 || len == 0) {
      setError("Ошибка метаданных треков (" + String(code) + ")");
      return false;
    }

    int resArr = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "result");
    if (resArr < 0 || apiBuf[resArr] != '[') return false;
    int resEnd = findMatchingDelim(apiBuf, (int)len, resArr, '[', ']');
    if (resEnd < 0) resEnd = (int)len - 1;

    std::vector<YmTrack> parsed;
    parsed.reserve(24);
    int limLen = min(resEnd + 1, (int)len);

    int pos = resArr + 1;
    while (pos < resEnd) {
      int objStart = findNextObjectInArray(apiBuf, pos, resEnd);
      if (objStart < 0) break;
      int objEnd = findMatchingDelim(apiBuf, limLen, objStart, '{', '}');
      if (objEnd < 0) break;

      YmTrack tr;
      if (parseTrackObject(apiBuf, min(objEnd + 1, (int)len), objStart, objEnd, tr)) {
        parsed.push_back(std::move(tr));
      }
      pos = objEnd + 1;
    }

    int added = (int)parsed.size();
    lockData();
    if (clearExisting) {
      queue.swap(parsed);
    } else {
      for (auto& tr : parsed) {
        if (queue.size() < 120) queue.push_back(std::move(tr));
      }
    }
    if (added > 0) lastError = "";
    unlockData();
    return (added > 0);
  }

  int apiRequest(const char* method, const String& url, const char* body, const char* contentType, size_t& outLen) {
    outLen = 0;
    if (!apiBuf) apiBuf = (char*)ps_malloc(API_BUF_SIZE);
    if (!apiBuf) return -1;

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(6000);
    http.setTimeout(8000);
    http.setReuse(false);

    if (!http.begin(client, url)) return -2;
    String tokenCopy;
    lockData();
    tokenCopy = token;
    unlockData();
    http.addHeader("Authorization", "OAuth " + tokenCopy);
    http.addHeader("X-Yandex-Music-Client", "YandexMusicAndroid/24023621");
    http.addHeader("Accept-Language", "ru");
    http.addHeader("Accept-Encoding", "identity");
    if (contentType && contentType[0] != '\0') {
      http.addHeader("Content-Type", contentType);
    }

    int code = -1;
    if (strcmp(method, "POST") == 0) {
      code = http.POST(body ? (uint8_t*)body : (uint8_t*)"", body ? strlen(body) : 0);
    } else {
      code = http.GET();
    }

    if (code > 0) {
      int totalLen = http.getSize();
      WiFiClient* stream = http.getStreamPtr();
      if (!stream) { http.end(); return -3; }
      size_t received = 0;
      size_t maxCap = API_BUF_SIZE - 1;
      unsigned long t0 = millis();

      while ((http.connected() || stream->available() > 0) &&
             received < maxCap &&
             (totalLen > 0 ? (int)received < totalLen : true)) {
        int avail = stream->available();
        if (avail > 0) {
          size_t toRead = min((size_t)avail, maxCap - received);
          int n = stream->readBytes((uint8_t*)(apiBuf + received), toRead);
          if (n > 0) received += (size_t)n;
          t0 = millis();
        } else {
          if (millis() - t0 > 3500) break;
          vTaskDelay(pdMS_TO_TICKS(5));
        }
      }
      apiBuf[received] = '\0';
      outLen = received;
    }

    http.end();
    return code;
  }

  // --- Лёгкий JSON/XML парсер с поддержкой \uXXXX и вложенности ---
  static void appendUtf8Codepoint(String& out, uint32_t cp) {
    if (cp < 0x80) {
      out += (char)cp;
    } else if (cp < 0x800) {
      out += (char)(0xC0 | (cp >> 6));
      out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += (char)(0xE0 | (cp >> 12));
      out += (char)(0x80 | ((cp >> 6) & 0x3F));
      out += (char)(0x80 | (cp & 0x3F));
    }
  }

  static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }

  static String decodeJsonStringAt(const char* buf, int len, int quoteStart, int* outEndPos = nullptr) {
    String val;
    if (quoteStart < 0 || quoteStart >= len || buf[quoteStart] != '"') return val;
    int i = quoteStart + 1;
    while (i < len) {
      char c = buf[i++];
      if (c == '"') {
        if (outEndPos) *outEndPos = i;
        return val;
      }
      if (c == '\\' && i < len) {
        char esc = buf[i++];
        if (esc == '"' || esc == '\\' || esc == '/') val += esc;
        else if (esc == 'n' || esc == 'r' || esc == 't') val += ' ';
        else if (esc == 'u' && i + 4 <= len) {
          int h0 = hexVal(buf[i]), h1 = hexVal(buf[i + 1]), h2 = hexVal(buf[i + 2]), h3 = hexVal(buf[i + 3]);
          if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
            uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
            appendUtf8Codepoint(val, cp);
            i += 4;
          }
        }
      } else {
        val += c;
      }
    }
    if (outEndPos) *outEndPos = i;
    return val;
  }

  static int skipJsonString(const char* buf, int len, int quoteStart) {
    int i = quoteStart + 1;
    while (i < len) {
      if (buf[i] == '\\') { i += 2; continue; }
      if (buf[i] == '"') return i + 1;
      i++;
    }
    return len;
  }

  static int findMatchingDelim(const char* buf, int len, int startPos, char openCh, char closeCh) {
    if (startPos < 0 || startPos >= len || buf[startPos] != openCh) return -1;
    int depth = 0;
    int i = startPos;
    while (i < len) {
      char c = buf[i];
      if (c == '"') {
        i = skipJsonString(buf, len, i);
        continue;
      }
      if (c == openCh) depth++;
      else if (c == closeCh) {
        depth--;
        if (depth == 0) return i;
      }
      i++;
    }
    return -1;
  }

  static int findNextObjectInArray(const char* buf, int startPos, int endPos) {
    int i = startPos;
    while (i < endPos) {
      char c = buf[i];
      if (c == '"') { i = skipJsonString(buf, endPos, i); continue; }
      if (c == '{') return i;
      i++;
    }
    return -1;
  }

  // Поиск значения по ключу в текущем диапазоне (на уровне depth == 1 объекта, или любом если startPos не '{')
  static int findValueAfterKey(const char* buf, int len, int startPos, int endPos, const char* key, bool topLevelOnly = false) {
    size_t klen = strlen(key);
    int limit = min(len, endPos);
    int depth = 0;
    int i = startPos;

    while (i < limit) {
      char c = buf[i];
      if (c == '{' || c == '[') { depth++; i++; continue; }
      if (c == '}' || c == ']') { depth--; i++; continue; }
      if (c == '"') {
        int strEnd = skipJsonString(buf, limit, i);
        bool matchDepth = !topLevelOnly || (depth == 1);
        if (matchDepth && (strEnd - i - 2) == (int)klen && memcmp(buf + i + 1, key, klen) == 0) {
          int p = strEnd;
          while (p < limit && (buf[p] == ' ' || buf[p] == '\t' || buf[p] == '\r' || buf[p] == '\n')) p++;
          if (p < limit && buf[p] == ':') {
            p++;
            while (p < limit && (buf[p] == ' ' || buf[p] == '\t' || buf[p] == '\r' || buf[p] == '\n')) p++;
            if (p < limit) return p;
          }
        }
        i = strEnd;
        continue;
      }
      i++;
    }
    return -1;
  }

  static String parseStringField(const char* buf, int len, int startPos, int endPos, const char* key, bool topLevelOnly = false) {
    int vpos = findValueAfterKey(buf, len, startPos, endPos, key, topLevelOnly);
    if (vpos < 0 || vpos >= len || buf[vpos] != '"') return "";
    return decodeJsonStringAt(buf, len, vpos);
  }

  static bool parseIntField(const char* buf, int len, int startPos, int endPos, const char* key, int64_t& outVal, bool topLevelOnly = false) {
    int vpos = findValueAfterKey(buf, len, startPos, endPos, key, topLevelOnly);
    if (vpos < 0 || vpos >= len) return false;
    char c = buf[vpos];
    if (c == '"') {
      String s = decodeJsonStringAt(buf, len, vpos);
      if (s.length() == 0) return false;
      outVal = atoll(s.c_str());
      return true;
    }
    if (!((c >= '0' && c <= '9') || c == '-')) return false;
    outVal = atoll(buf + vpos);
    return true;
  }

  static String parseIdField(const char* buf, int len, int startPos, int endPos, const char* key, bool topLevelOnly = false) {
    int vpos = findValueAfterKey(buf, len, startPos, endPos, key, topLevelOnly);
    if (vpos < 0 || vpos >= len) return "";
    if (buf[vpos] == '"') return decodeJsonStringAt(buf, len, vpos);
    int p = vpos;
    String s;
    while (p < len && buf[p] >= '0' && buf[p] <= '9') s += buf[p++];
    return s;
  }

  static String parseXmlTag(const char* buf, int len, const char* tag) {
    String openTag = "<" + String(tag) + ">";
    String closeTag = "</" + String(tag) + ">";
    const char* p1 = strstr(buf, openTag.c_str());
    if (!p1) return "";
    p1 += openTag.length();
    const char* p2 = strstr(p1, closeTag.c_str());
    if (!p2 || p2 <= p1) return "";
    String out;
    out.concat(p1, (unsigned int)(p2 - p1));
    out.trim();
    return out;
  }

  static bool parseTrackObject(const char* buf, int len, int objStart, int objEnd, YmTrack& tr) {
    tr.id = parseIdField(buf, len, objStart, objEnd, "id", true);
    if (tr.id.length() == 0) return false;

    // Проверяем доступность трека (если явно available:false — пропускаем)
    int avPos = findValueAfterKey(buf, len, objStart, objEnd, "available", true);
    if (avPos >= 0 && strncmp(buf + avPos, "false", 5) == 0) return false;

    tr.title = parseStringField(buf, len, objStart, objEnd, "title", true);
    if (tr.title.length() == 0) return false;

    tr.coverUri = parseStringField(buf, len, objStart, objEnd, "coverUri", true);

    int64_t durMs = 0;
    if (parseIntField(buf, len, objStart, objEnd, "durationMs", durMs, true) && durMs > 0) {
      tr.durationSec = (uint32_t)(durMs / 1000);
    }

    // Извлекаем исполнителей из массива "artists"
    tr.artist = "";
    int artArr = findValueAfterKey(buf, len, objStart, objEnd, "artists", true);
    if (artArr >= 0 && buf[artArr] == '[') {
      int artEnd = findMatchingDelim(buf, len, artArr, '[', ']');
      if (artEnd > artArr) {
        int p = artArr + 1;
        int cnt = 0;
        while (p < artEnd && cnt < 3) {
          int aStart = findNextObjectInArray(buf, p, artEnd);
          if (aStart < 0) break;
          int aEnd = findMatchingDelim(buf, artEnd + 1, aStart, '{', '}');
          if (aEnd < 0) break;
          String name = parseStringField(buf, aEnd + 1, aStart, aEnd, "name", true);
          if (name.length() > 0) {
            if (tr.artist.length() > 0) tr.artist += ", ";
            tr.artist += name;
            cnt++;
          }
          p = aEnd + 1;
        }
      }
    }

    // Извлекаем альбом и albumId (плюс запасной coverUri) из "albums"
    tr.album = "";
    tr.albumId = "";
    int albArr = findValueAfterKey(buf, len, objStart, objEnd, "albums", true);
    if (albArr >= 0 && buf[albArr] == '[') {
      int albEnd = findMatchingDelim(buf, len, albArr, '[', ']');
      if (albEnd > albArr) {
        int aStart = findNextObjectInArray(buf, albArr + 1, albEnd);
        if (aStart >= 0) {
          int aEnd = findMatchingDelim(buf, albEnd + 1, aStart, '{', '}');
          if (aEnd > aStart) {
            tr.albumId = parseIdField(buf, aEnd + 1, aStart, aEnd, "id", true);
            tr.album   = parseStringField(buf, aEnd + 1, aStart, aEnd, "title", true);
            if (tr.coverUri.length() == 0) {
              tr.coverUri = parseStringField(buf, aEnd + 1, aStart, aEnd, "coverUri", true);
            }
          }
        }
      }
    }

    return true;
  }
};
