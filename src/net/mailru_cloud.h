#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <vector>
#include <algorithm>
#include "../config.h"

// =========================================================================
// Автономный файловый менеджер публичных папок Облака Mail.ru для ESP32-S3
// Постраничная загрузка (offset/limit) + независимые списки в PSRAM:
//   - browse* : текущая открытая папка в файловом менеджере (подпапки + треки)
//   - play*   : папка, из которой сейчас идёт воспроизведение
// =========================================================================

struct MailruFolderItem {
  String name;     // Отображаемое имя подпапки
  String weblink;  // Полный weblink подпапки
};

struct MailruTrack {
  String   name;         // Отображаемое имя трека (без расширения)
  String   weblink;      // Полный weblink файла
  String   folderCover;  // Weblink на cover.jpg/folder.jpg в папке трека
  uint32_t sizeBytes = 0;
};

struct MailruTrackRef {
  uint32_t nameOff   = 0;
  uint32_t wlOff     = 0;
  uint32_t covOff    = 0;  // 0 = нет обложки
  uint32_t sizeBytes = 0;
};

// Компактный список треков, полностью хранящийся в PSRAM (0 байт DRAM на трек)
class MailruTrackList {
public:
  static constexpr size_t POOL_INIT_CAP = 128 * 1024;
  static constexpr size_t POOL_MAX_CAP  = 1536 * 1024;

  bool init(size_t maxTracks) {
    maxCnt = maxTracks;
    if (!pool) {
      pool = (char*)ps_malloc(POOL_INIT_CAP);
      if (pool) {
        poolCap = POOL_INIT_CAP;
        pool[0] = '\0';
        poolLen = 1;
      }
    }
    if (!refs) {
      refs = (MailruTrackRef*)ps_malloc(sizeof(MailruTrackRef) * maxCnt);
    }
    return (pool != nullptr && refs != nullptr);
  }

  void clear() {
    cnt = 0;
    if (pool && poolCap > 0) {
      pool[0] = '\0';
      poolLen = 1;
    }
  }

  size_t count() const { return cnt; }
  bool   empty() const { return cnt == 0; }
  size_t poolBytes() const { return poolLen; }

  const char* nameCStr(size_t idx) const {
    if (!refs || !pool || idx >= cnt) return "";
    return pool + refs[idx].nameOff;
  }

  const char* weblinkCStr(size_t idx) const {
    if (!refs || !pool || idx >= cnt) return "";
    return pool + refs[idx].wlOff;
  }

  const char* coverCStr(size_t idx) const {
    if (!refs || !pool || idx >= cnt) return "";
    return pool + refs[idx].covOff;
  }

  String nameAt(size_t idx) const { return String(nameCStr(idx)); }

  MailruTrack get(size_t idx) const {
    MailruTrack tr;
    if (!refs || !pool || idx >= cnt) return tr;
    tr.name        = String(pool + refs[idx].nameOff);
    tr.weblink     = String(pool + refs[idx].wlOff);
    tr.folderCover = String(pool + refs[idx].covOff);
    tr.sizeBytes   = refs[idx].sizeBytes;
    return tr;
  }

  bool append(const String& name, const String& weblink, uint32_t sizeBytes) {
    if (cnt >= maxCnt || !refs) return false;
    uint32_t nOff = allocStr(name);
    uint32_t wOff = allocStr(weblink);
    if (nOff == 0 || wOff == 0) return false;
    refs[cnt++] = {nOff, wOff, 0, sizeBytes};
    return true;
  }

  void applyCoverRange(size_t startIdx, size_t endIdx, const String& coverWeblink) {
    if (coverWeblink.length() == 0 || startIdx >= endIdx || startIdx >= cnt) return;
    uint32_t covOff = allocStr(coverWeblink);
    if (covOff == 0) return;
    size_t lim = min(endIdx, cnt);
    for (size_t i = startIdx; i < lim; i++) {
      refs[i].covOff = covOff;
    }
  }

  void applyCoverToAll(const String& coverWeblink) {
    applyCoverRange(0, cnt, coverWeblink);
  }

  // Перемешивание Фишера-Йетса прямо в PSRAM (без аллокаций и повторов)
  void shuffle() {
    if (cnt < 2 || !refs) return;
    for (size_t i = cnt - 1; i > 0; i--) {
      size_t j = (size_t)(esp_random() % (uint32_t)(i + 1));
      if (i != j) {
        MailruTrackRef tmp = refs[i];
        refs[i] = refs[j];
        refs[j] = tmp;
      }
    }
  }

  void sortByName() {
    if (cnt < 2 || !refs || !pool) return;
    char* p = pool;
    std::sort(refs, refs + cnt, [p](const MailruTrackRef& a, const MailruTrackRef& b) {
      return strcmp(p + a.nameOff, p + b.nameOff) < 0;
    });
  }

  bool copyFrom(const MailruTrackList& src) {
    if (!refs || !pool) return false;
    if (src.poolLen > poolCap) {
      if (src.poolLen > POOL_MAX_CAP) return false;
      size_t newCap = min(POOL_MAX_CAP, max(poolCap * 2, src.poolLen + 4096));
      char* grown = (char*)ps_realloc(pool, newCap);
      if (!grown) return false;
      pool    = grown;
      poolCap = newCap;
    }
    cnt = min(src.cnt, maxCnt);
    if (cnt > 0) {
      memcpy(refs, src.refs, sizeof(MailruTrackRef) * cnt);
    }
    poolLen = src.poolLen;
    if (poolLen > 0) {
      memcpy(pool, src.pool, poolLen);
    } else {
      pool[0] = '\0';
      poolLen = 1;
    }
    return true;
  }

private:
  char*           pool    = nullptr;
  size_t          poolCap = 0;
  size_t          poolLen = 0;
  MailruTrackRef* refs    = nullptr;
  size_t          cnt     = 0;
  size_t          maxCnt  = 0;

  uint32_t allocStr(const String& s) {
    if (!pool || s.length() == 0) return 0;
    size_t need = s.length() + 1;
    if (poolLen + need > poolCap) {
      if (poolCap >= POOL_MAX_CAP || poolLen + need > POOL_MAX_CAP) return 0;
      size_t newCap = min(POOL_MAX_CAP, max(poolCap * 2, poolLen + need + 4096));
      char* grown = (char*)ps_realloc(pool, newCap);
      if (!grown) return 0;
      pool    = grown;
      poolCap = newCap;
    }
    uint32_t off = (uint32_t)poolLen;
    memcpy(pool + off, s.c_str(), need);
    poolLen += need;
    return off;
  }
};

class MailruCloudClient {
public:
  static constexpr size_t API_BUF_SIZE = 220 * 1024; // 220 КБ буфер JSON в PSRAM
  static constexpr size_t PAGE_LIMIT   = 150;        // Элементов на страницу API

  // Корень публичной ссылки
  String   rootWeblink;       // Хвост вида "XXXX/YYYYYYYYY"
  String   rootTitle;         // Название корневой папки
  String   weblinkGetBase;    // Сервер выдачи из /api/v2/dispatcher
  String   lastError;

  // Текущая открытая папка в файловом менеджере
  String                        browseWeblink;
  String                        browseTitle;
  bool                          browseLoaded = false;
  uint32_t                      browseVer    = 0;
  std::vector<MailruFolderItem> browseFolders;
  MailruTrackList               browseTracks;

  // Текущая воспроизводимая папка или рекурсивный микс (не зависит от просмотра)
  String          playWeblink;
  String          playTitle;
  bool            playIsMix = false;
  MailruTrackList playTracks;

  bool init() {
    if (!apiBuf) {
      apiBuf = (char*)ps_malloc(API_BUF_SIZE);
    }
    bool ok1 = browseTracks.init(MAILRU_MAX_TRACKS);
    bool ok2 = playTracks.init(MAILRU_MAX_TRACKS);
    loadLink();
    return (apiBuf != nullptr && ok1 && ok2);
  }
  void releaseApiBuf() {
    if (apiBuf) { free(apiBuf); apiBuf = nullptr; }
  }

  // --- Удобные геттеры ---
  size_t playCount()    const { return playTracks.count(); }
  bool   hasPlayTracks() const { return !playTracks.empty(); }
  size_t browseTrackCount()  const { return browseTracks.count(); }
  size_t browseFolderCount() const { return browseFolders.size(); }

  bool isAtRoot() const {
    return (browseWeblink.length() == 0 || browseWeblink == rootWeblink);
  }

  bool isViewingPlayDir() const {
    return (!playIsMix && playWeblink.length() > 0 && browseWeblink == playWeblink);
  }

  // Имя непосредственной родительской папки трека (для отображения в миксе из корня)
  static String extractParentFolderName(const String& fileWeblink, const String& rootWl, const String& fallback) {
    int lastSl = fileWeblink.lastIndexOf('/');
    if (lastSl <= (int)rootWl.length()) return fallback;
    int prevSl = fileWeblink.lastIndexOf('/', lastSl - 1);
    if (prevSl < 0 || prevSl >= lastSl) return fallback;
    String folder = fileWeblink.substring(prevSl + 1, lastSl);
    return (folder.length() > 0) ? folder : fallback;
  }

  // Относительный путь от корня ("" в корне, или "Rock/Кино")
  String browseRelPath() const {
    if (isAtRoot()) return "";
    String prefix = rootWeblink + "/";
    if (browseWeblink.startsWith(prefix)) {
      return browseWeblink.substring(prefix.length());
    }
    return browseTitle;
  }

  // Weblink родительской папки (пустая строка, если уже в корне)
  String parentWeblinkOf(const String& wl) const {
    if (wl.length() <= rootWeblink.length() || wl == rootWeblink) return "";
    int slash = wl.lastIndexOf('/');
    if (slash < (int)rootWeblink.length()) return rootWeblink;
    return wl.substring(0, slash);
  }

  // Weblink по глубине хлебных крошек (0 = корень, 1 = первый уровень, ...)
  String weblinkAtDepth(int targetDepth) const {
    if (targetDepth <= 0 || isAtRoot()) return rootWeblink;
    String rel = browseRelPath();
    if (rel.length() == 0) return rootWeblink;
    int slashCount = 0;
    for (int i = 0; i < (int)rel.length(); i++) {
      if (rel[i] == '/') {
        slashCount++;
        if (slashCount == targetDepth) {
          return rootWeblink + "/" + rel.substring(0, i);
        }
      }
    }
    return browseWeblink;
  }

  // Извлечение чистого weblink ("XXXX/YYYYYYYYY") из полной ссылки или хвоста
  static String normalizeWeblink(const String& raw) {
    String s = raw;
    s.trim();
    if (s.length() == 0) return "";

    int pubIdx = s.indexOf("/public/");
    if (pubIdx >= 0) {
      s = s.substring(pubIdx + 8);
    } else {
      int proto = s.indexOf("://");
      if (proto >= 0) {
        int slash = s.indexOf('/', proto + 3);
        if (slash >= 0) s = s.substring(slash + 1);
      }
    }

    int q = s.indexOf('?');
    if (q >= 0) s = s.substring(0, q);
    int hash = s.indexOf('#');
    if (hash >= 0) s = s.substring(0, hash);

    while (s.startsWith("/")) s = s.substring(1);
    while (s.endsWith("/")) s.remove(s.length() - 1);
    s.trim();
    return s;
  }

  String fullPublicUrl() const {
    if (rootWeblink.length() == 0) return "";
    return "https://cloud.mail.ru/public/" + rootWeblink;
  }

  bool hasLink() const {
    return rootWeblink.indexOf('/') > 0;
  }

  void loadLink() {
    rootWeblink = "";
    if (LittleFS.exists("/mailru_folder.txt")) {
      File f = LittleFS.open("/mailru_folder.txt", "r");
      if (f) {
        String s = f.readStringUntil('\n');
        f.close();
        rootWeblink = normalizeWeblink(s);
      }
    }
    if (!hasLink()) {
      rootWeblink = normalizeWeblink(DEFAULT_MAILRU_LINK);
    }
    browseWeblink = rootWeblink;
  }

  void saveLink(const String& rawLink) {
    String norm = normalizeWeblink(rawLink);
    rootWeblink    = norm;
    rootTitle      = "";
    weblinkGetBase = "";
    lastError      = "";

    browseWeblink  = rootWeblink;
    browseTitle    = "";
    browseLoaded   = false;
    browseFolders.clear();
    browseTracks.clear();
    browseVer++;

    playWeblink    = "";
    playTitle      = "";
    playIsMix      = false;
    playTracks.clear();

    if (rootWeblink.length() == 0) {
      LittleFS.remove("/mailru_folder.txt");
      return;
    }
    File f = LittleFS.open("/mailru_folder.txt", "w");
    if (f) {
      f.println(rootWeblink);
      f.close();
    }
  }

  // URL-кодирование каждого сегмента пути с сохранением слэшей '/'
  static String encodePathSegments(const String& path) {
    static const char hex[] = "0123456789ABCDEF";
    String out;
    out.reserve(path.length() * 2);
    for (size_t i = 0; i < path.length(); i++) {
      uint8_t c = (uint8_t)path[i];
      if (c == '/' ||
          (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
        out += (char)c;
      } else {
        out += '%';
        out += hex[(c >> 4) & 0x0F];
        out += hex[c & 0x0F];
      }
    }
    return out;
  }

  static bool isHexChar(uint8_t c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
  }

  static String encodeQueryParam(const String& s) {
    static const char hex[] = "0123456789ABCDEF";
    String out;
    out.reserve(s.length() * 3);
    for (size_t i = 0; i < s.length(); i++) {
      uint8_t c = (uint8_t)s[i];
      if (c == '%' && i + 2 < s.length() && isHexChar((uint8_t)s[i + 1]) && isHexChar((uint8_t)s[i + 2])) {
        out += '%';
        out += s[i + 1];
        out += s[i + 2];
        i += 2;
      } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
        out += (char)c;
      } else {
        out += '%';
        out += hex[(c >> 4) & 0x0F];
        out += hex[c & 0x0F];
      }
    }
    return out;
  }

  // 1. Получение актуального базового URL раздачи weblink_get из dispatcher
  bool fetchDispatcher() {
    size_t len = 0;
    int code = httpGet("https://cloud.mail.ru/api/v2/dispatcher", len);
    if (code != 200 || len < 20) {
      lastError = "Ошибка dispatcher (" + String(code) + ")";
      return false;
    }

    int wgPos = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "weblink_get");
    if (wgPos < 0 || apiBuf[wgPos] != '[') {
      lastError = "Не найден weblink_get";
      return false;
    }
    int wgEnd = findMatchingDelim(apiBuf, (int)len, wgPos, '[', ']');
    if (wgEnd < 0) wgEnd = (int)len - 1;

    int objStart = findNextObjectInArray(apiBuf, wgPos + 1, wgEnd);
    if (objStart < 0) {
      lastError = "Пустой weblink_get";
      return false;
    }
    int objEnd = findMatchingDelim(apiBuf, wgEnd + 1, objStart, '{', '}');
    if (objEnd < 0) objEnd = wgEnd;

    String base = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "url", true);
    while (base.endsWith("/")) base.remove(base.length() - 1);
    if (!base.startsWith("http")) {
      lastError = "Некорректный URL weblink_get";
      return false;
    }

    weblinkGetBase = base;
    Serial.printf("[MailRu] Сервер выдачи: %s\n", weblinkGetBase.c_str());
    return true;
  }

  // 2. Открытие конкретной папки (только её подпапки и аудиофайлы, постранично)
  bool openDirectory(const String& targetWeblink) {
    if (!apiBuf) {
      lastError = "Нет PSRAM";
      return false;
    }
    if (!hasLink()) {
      lastError = "Укажите публичную ссылку /public/XXXX/YYYY";
      return false;
    }
    if (weblinkGetBase.length() == 0 && !fetchDispatcher()) {
      return false;
    }

    String wl = (targetWeblink.length() > 0) ? targetWeblink : rootWeblink;
    while (wl.startsWith("/")) wl.remove(0, 1);
    while (wl.endsWith("/")) wl.remove(wl.length() - 1);
    lastError = "";

    std::vector<MailruFolderItem> newFolders;
    String newTitle = "";
    String localCover = "";

    size_t offset = 0;
    bool   anyPageOk = false;
    bool   firstPage = true;

    while (firstPage || browseTracks.count() < MAILRU_MAX_TRACKS) {
      String url = "https://cloud.mail.ru/api/v2/folder?weblink=" + encodeQueryParam(wl) +
                   "&offset=" + String(offset) + "&limit=" + String(PAGE_LIMIT);
      size_t len = 0;
      int code = httpGet(url, len);
      if (code != 200 || len < 10) {
        if (offset == 0) {
          lastError = (code == 400 || code == 404) ? "Папка не найдена или закрыта" : ("Ошибка Облака (" + String(code) + ")");
        }
        break;
      }

      int64_t apiStatus = 200;
      if (parseIntField(apiBuf, (int)len, 0, (int)len, "status", apiStatus) && apiStatus != 200) {
        if (offset == 0) lastError = "Ответ Облака: статус " + String((long)apiStatus);
        break;
      }

      int bodyObj = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "body");
      if (bodyObj < 0 || apiBuf[bodyObj] != '{') {
        if (offset == 0) lastError = "Некорректный JSON папки";
        break;
      }
      int bodyEnd = findMatchingDelim(apiBuf, (int)len, bodyObj, '{', '}');
      if (bodyEnd < 0) bodyEnd = (int)len - 1;

      int64_t totalExpected = -1;
      int cntObj = findValueAfterKey(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "count", true);
      if (cntObj >= 0 && apiBuf[cntObj] == '{') {
        int cntEnd = findMatchingDelim(apiBuf, bodyEnd + 1, cntObj, '{', '}');
        if (cntEnd > cntObj) {
          int64_t cf = 0, cd = 0;
          bool hasF = parseIntField(apiBuf, cntEnd + 1, cntObj, cntEnd, "files", cf, true);
          bool hasD = parseIntField(apiBuf, cntEnd + 1, cntObj, cntEnd, "folders", cd, true);
          if (hasF || hasD) totalExpected = cf + cd;
        }
      }

      if (offset == 0) {
        newTitle = parseStringField(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "name", true);
        if (wl == rootWeblink && newTitle.length() > 0) rootTitle = newTitle;

        // Если расшарен одиночный аудиофайл
        String rootType = parseStringField(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "type", true);
        if (rootType == "file" && isAudioFilename(newTitle)) {
          String fileWl = parseStringField(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "weblink", true);
          if (fileWl.length() == 0) fileWl = wl;
          browseTracks.clear();
          firstPage = false;
          anyPageOk = true;
          browseTracks.append(stripExtension(newTitle), fileWl, 0);
          break;
        }
      }

      int listArr = findValueAfterKey(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "list", true);
      if (listArr < 0 || apiBuf[listArr] != '[') break;
      int listEnd = findMatchingDelim(apiBuf, bodyEnd + 1, listArr, '[', ']');
      if (listEnd < 0) listEnd = bodyEnd;

      if (firstPage) {
        browseTracks.clear();
        firstPage = false;
      }
      anyPageOk = true;

      size_t itemsInPage = 0;
      int pos = listArr + 1;
      while (pos < listEnd) {
        int objStart = findNextObjectInArray(apiBuf, pos, listEnd);
        if (objStart < 0) break;
        int objEnd = findMatchingDelim(apiBuf, listEnd + 1, objStart, '{', '}');
        if (objEnd < 0) break;

        itemsInPage++;
        String type   = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "type", true);
        String name   = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "name", true);
        String itemWl = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "weblink", true);
        while (itemWl.startsWith("/")) itemWl.remove(0, 1);

        if (itemWl.length() == 0 && name.length() > 0) {
          itemWl = wl + "/" + name;
        }

        if (type == "folder") {
          if (name.length() > 0 && itemWl.length() > 0 && newFolders.size() < MAILRU_MAX_FOLDERS) {
            newFolders.push_back({name, itemWl});
          }
        } else if (type == "file") {
          if (isAudioFilename(name) && itemWl.length() > 0 && browseTracks.count() < MAILRU_MAX_TRACKS) {
            int64_t sz = 0;
            parseIntField(apiBuf, objEnd + 1, objStart, objEnd, "size", sz, true);
            browseTracks.append(stripExtension(name), itemWl, (uint32_t)max((int64_t)0, sz));
          } else if (localCover.length() == 0 && isCoverFilename(name) && itemWl.length() > 0) {
            localCover = itemWl;
          }
        }

        pos = objEnd + 1;
      }

      if (itemsInPage == 0) break;
      offset += itemsInPage;
      if (totalExpected >= 0 && (int64_t)offset >= totalExpected) break;
      if (itemsInPage < PAGE_LIMIT) break;
      vTaskDelay(pdMS_TO_TICKS(15));
    }

    if (!anyPageOk) {
      if (lastError.length() == 0) lastError = "Не удалось открыть папку";
      return false;
    }

    if (localCover.length() > 0) {
      browseTracks.applyCoverToAll(localCover);
    }

    std::sort(newFolders.begin(), newFolders.end(), [](const MailruFolderItem& a, const MailruFolderItem& b) {
      return a.name < b.name;
    });
    browseTracks.sortByName();

    browseFolders = std::move(newFolders);
    browseWeblink = wl;
    if (newTitle.length() == 0) {
      int sl = wl.lastIndexOf('/');
      newTitle = (wl == rootWeblink || sl < 0) ? "Облако Mail.ru" : wl.substring(sl + 1);
    }
    browseTitle  = newTitle;
    browseLoaded = true;
    browseVer++;
    lastError    = "";

    Serial.printf("[MailRu] Открыта \"%s\": папок=%u, треков=%u (PSRAM %u КБ)\n",
                  browseTitle.c_str(), (unsigned)browseFolders.size(),
                  (unsigned)browseTracks.count(), (unsigned)(browseTracks.poolBytes() / 1024));
    return true;
  }

  // Перенести треки текущей открытой папки в очередь воспроизведения
  bool activateBrowseAsPlayQueue() {
    if (browseTracks.empty()) return false;
    if (!playTracks.copyFrom(browseTracks)) return false;
    playWeblink = browseWeblink;
    playTitle   = browseTitle.length() > 0 ? browseTitle : "Облако Mail.ru";
    playIsMix   = false;
    return true;
  }

  // Загрузить произвольный список треков (например, папку «Избранное») в очередь playTracks в PSRAM
  bool loadTracksIntoPlayQueue(const std::vector<MailruTrack>& list, const String& title, const String& wlTag, bool shuffleNow) {
    if (list.empty()) return false;
    playTracks.clear();
    for (const auto& tr : list) {
      size_t before = playTracks.count();
      if (playTracks.append(tr.name, tr.weblink, tr.sizeBytes)) {
        if (tr.folderCover.length() > 0) {
          playTracks.applyCoverRange(before, playTracks.count(), tr.folderCover);
        }
      }
    }
    if (playTracks.empty()) return false;
    if (shuffleNow) playTracks.shuffle();
    playWeblink = wlTag;
    playTitle   = title;
    playIsMix   = shuffleNow;
    return true;
  }

  // Рекурсивный итеративный сбор всех треков из указанной папки и её подпапок
  // в перемешанную очередь playTracks (не затирает browseFolders / browseTracks!)
  template <typename ProgressFn, typename CancelFn>
  bool loadRecursiveShuffleIntoPlayQueue(const String& startWeblink, const String& startTitle,
                                         ProgressFn onProgress, CancelFn isCancelled) {
    if (!apiBuf) {
      lastError = "Нет PSRAM";
      return false;
    }
    if (!hasLink()) {
      lastError = "Укажите публичную ссылку /public/XXXX/YYYY";
      return false;
    }
    if (weblinkGetBase.length() == 0 && !fetchDispatcher()) {
      return false;
    }

    String rootStart = (startWeblink.length() > 0) ? startWeblink : rootWeblink;
    lastError = "";
    playTracks.clear();
    playIsMix = false;

    struct PendingDir {
      String wl;
      int    depth;
    };
    std::vector<PendingDir> pending;
    pending.reserve(64);

    auto shuffleRange = [](std::vector<PendingDir>& vec, size_t fromIdx) {
      if (vec.size() <= fromIdx + 1) return;
      for (size_t i = vec.size() - 1; i > fromIdx; i--) {
        size_t span = i - fromIdx + 1;
        size_t j = fromIdx + (size_t)(esp_random() % (uint32_t)span);
        if (i != j) std::swap(vec[i], vec[j]);
      }
    };

    bool hadSubfolders = false;

    // Если стартовая папка уже загружена в файловом менеджере — не запрашиваем её повторно!
    if (browseLoaded && rootStart == browseWeblink) {
      if (!browseTracks.empty()) {
        playTracks.copyFrom(browseTracks);
      }
      if (!browseFolders.empty()) {
        hadSubfolders = true;
        for (const auto& f : browseFolders) {
          if (pending.size() < 400) pending.push_back({f.weblink, 1});
        }
        shuffleRange(pending, 0);
      }
      onProgress(playTracks.count(), 0);
    } else {
      pending.push_back({rootStart, 0});
    }

    size_t foldersScanned = 0;
    for (size_t qIdx = 0; qIdx < pending.size() && playTracks.count() < MAILRU_MAX_TRACKS; qIdx++) {
      if (isCancelled()) return false;

      String curWl = pending[qIdx].wl;
      int curDepth = pending[qIdx].depth;
      size_t folderStartIdx = playTracks.count();
      String localCover = "";
      size_t subInsertFrom = pending.size();

      size_t offset = 0;
      while (playTracks.count() < MAILRU_MAX_TRACKS) {
        if (isCancelled()) return false;

        String url = "https://cloud.mail.ru/api/v2/folder?weblink=" + encodeQueryParam(curWl) +
                     "&offset=" + String(offset) + "&limit=" + String(PAGE_LIMIT);
        size_t len = 0;
        int code = httpGet(url, len);
        if (code != 200 || len < 10) break;

        int64_t apiStatus = 200;
        if (parseIntField(apiBuf, (int)len, 0, (int)len, "status", apiStatus) && apiStatus != 200) break;

        int bodyObj = findValueAfterKey(apiBuf, (int)len, 0, (int)len, "body");
        if (bodyObj < 0 || apiBuf[bodyObj] != '{') break;
        int bodyEnd = findMatchingDelim(apiBuf, (int)len, bodyObj, '{', '}');
        if (bodyEnd < 0) bodyEnd = (int)len - 1;

        int64_t totalExpected = -1;
        int cntObj = findValueAfterKey(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "count", true);
        if (cntObj >= 0 && apiBuf[cntObj] == '{') {
          int cntEnd = findMatchingDelim(apiBuf, bodyEnd + 1, cntObj, '{', '}');
          if (cntEnd > cntObj) {
            int64_t cf = 0, cd = 0;
            bool hasF = parseIntField(apiBuf, cntEnd + 1, cntObj, cntEnd, "files", cf, true);
            bool hasD = parseIntField(apiBuf, cntEnd + 1, cntObj, cntEnd, "folders", cd, true);
            if (hasF || hasD) totalExpected = cf + cd;
          }
        }

        int listArr = findValueAfterKey(apiBuf, bodyEnd + 1, bodyObj, bodyEnd, "list", true);
        if (listArr < 0 || apiBuf[listArr] != '[') break;
        int listEnd = findMatchingDelim(apiBuf, bodyEnd + 1, listArr, '[', ']');
        if (listEnd < 0) listEnd = bodyEnd;

        size_t itemsInPage = 0;
        int pos = listArr + 1;
        while (pos < listEnd) {
          int objStart = findNextObjectInArray(apiBuf, pos, listEnd);
          if (objStart < 0) break;
          int objEnd = findMatchingDelim(apiBuf, listEnd + 1, objStart, '{', '}');
          if (objEnd < 0) break;

          itemsInPage++;
          String type   = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "type", true);
          String name   = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "name", true);
          String itemWl = parseStringField(apiBuf, objEnd + 1, objStart, objEnd, "weblink", true);
          if (itemWl.length() == 0 && name.length() > 0) itemWl = curWl + "/" + name;

          if (type == "folder") {
            hadSubfolders = true;
            if (curDepth < MAILRU_MAX_SCAN_DEPTH && itemWl.length() > 0 && pending.size() < 400) {
              pending.push_back({itemWl, curDepth + 1});
            }
          } else if (type == "file") {
            if (isAudioFilename(name) && itemWl.length() > 0 && playTracks.count() < MAILRU_MAX_TRACKS) {
              int64_t sz = 0;
              parseIntField(apiBuf, objEnd + 1, objStart, objEnd, "size", sz, true);
              playTracks.append(stripExtension(name), itemWl, (uint32_t)max((int64_t)0, sz));
            } else if (localCover.length() == 0 && isCoverFilename(name) && itemWl.length() > 0) {
              localCover = itemWl;
            }
          }
          pos = objEnd + 1;
        }

        if (itemsInPage == 0) break;
        offset += itemsInPage;
        if (totalExpected >= 0 && (int64_t)offset >= totalExpected) break;
        if (itemsInPage < PAGE_LIMIT) break;
        vTaskDelay(pdMS_TO_TICKS(10));
      }

      if (localCover.length() > 0 && playTracks.count() > folderStartIdx) {
        playTracks.applyCoverRange(folderStartIdx, playTracks.count(), localCover);
      }
      shuffleRange(pending, subInsertFrom);

      foldersScanned++;
      onProgress(playTracks.count(), foldersScanned);
      vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (isCancelled()) return false;

    if (playTracks.empty()) {
      lastError = "Аудиофайлы в папках не найдены";
      return false;
    }

    playWeblink = rootStart;
    String baseTitle = startTitle.length() > 0 ? startTitle : "Облако";
    if (hadSubfolders) {
      playIsMix = true;
      playTitle = "Микс: " + baseTitle;
      playTracks.shuffle();
    } else {
      playIsMix = false;
      playTitle = baseTitle;
      playTracks.sortByName();
    }

    lastError = "";
    Serial.printf("[MailRu] Случайно \"%s\": собрано %u треков (папок=%u, микс=%d, PSRAM=%u КБ)\n",
                  baseTitle.c_str(), (unsigned)playTracks.count(), (unsigned)foldersScanned,
                  playIsMix ? 1 : 0, (unsigned)(playTracks.poolBytes() / 1024));
    return true;
  }

  // 3. Построение прямой ссылки на файл и проверка редиректа
  String buildDirectFileUrl(const String& fileWeblink) const {
    if (weblinkGetBase.length() == 0 || fileWeblink.length() == 0) return "";
    String clean = fileWeblink;
    while (clean.startsWith("/")) clean = clean.substring(1);
    return weblinkGetBase + "/" + encodePathSegments(clean);
  }

  bool resolveTrackUrl(const MailruTrack& tr, String& outUrl) {
    outUrl = "";
    if (weblinkGetBase.length() == 0 && !fetchDispatcher()) return false;

    String direct = buildDirectFileUrl(tr.weblink);
    if (direct.length() < 15) {
      lastError = "Пустая ссылка трека";
      return false;
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(6000);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setReuse(false);

    const char* hdrKeys[] = {"Location", "location"};
    http.collectHeaders(hdrKeys, 2);

    if (http.begin(client, direct)) {
      http.addHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
      http.addHeader("Referer", "https://cloud.mail.ru/");
      int code = http.sendRequest("HEAD");
      String loc = http.header("Location");
      if (loc.length() == 0) loc = http.header("location");
      http.end();

      if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) && loc.startsWith("http")) {
        outUrl = loc;
        lastError = "";
        return true;
      }
      if (code == 200 || code == 206 || code == 405) {
        outUrl = direct;
        lastError = "";
        return true;
      }
      if (code == 403 || code == 404 || code >= 500) {
        if (fetchDispatcher()) {
          outUrl = buildDirectFileUrl(tr.weblink);
          lastError = "";
          return true;
        }
        lastError = "Доступ к файлу (" + String(code) + ")";
        return false;
      }
    }

    outUrl = direct;
    lastError = "";
    return true;
  }

  static bool isAudioFilename(const String& name) {
    if (name.startsWith(".") || name.startsWith("._")) return false;
    String low = name;
    low.toLowerCase();
    return low.endsWith(".mp3") || low.endsWith(".wav") ||
           low.endsWith(".flac") || low.endsWith(".aac") ||
           low.endsWith(".ogg") || low.endsWith(".m4a");
  }

  static bool isCoverFilename(const String& name) {
    String low = name;
    low.toLowerCase();
    return low == "cover.jpg" || low == "folder.jpg" || low == "front.jpg" || low == "cover.jpeg";
  }

  static String stripExtension(const String& filename) {
    int dot = filename.lastIndexOf('.');
    return (dot > 0) ? filename.substring(0, dot) : filename;
  }

private:
  char* apiBuf = nullptr;

  int httpGet(const String& url, size_t& outLen) {
    outLen = 0;
    if (!apiBuf) apiBuf = (char*)ps_malloc(API_BUF_SIZE);
    if (!apiBuf) return -1;

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(6000);
    http.setTimeout(8500);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setReuse(false);

    if (!http.begin(client, url)) return -2;
    http.addHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
    http.addHeader("Accept", "application/json");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");

    int code = http.GET();
    if (code != 200) {
      Serial.printf("[MailRu] HTTP %d (heap=%u) URL=%s\n", code, (unsigned)ESP.getFreeHeap(), url.c_str());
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

  // --- Лёгкий JSON-парсер с поддержкой \uXXXX и вложенности ---
  static void appendUtf8Codepoint(String& out, uint32_t cp) {
    if (cp >= 0xD800 && cp <= 0xDFFF) return; // Пропускаем UTF-16 суррогаты (эмодзи)
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) {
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

  static String decodeJsonStringAt(const char* buf, int len, int quoteStart) {
    String val;
    if (quoteStart < 0 || quoteStart >= len || buf[quoteStart] != '"') return val;
    int i = quoteStart + 1;
    while (i < len) {
      char c = buf[i++];
      if (c == '"') return val;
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
    int depth = 0, i = startPos;
    while (i < len) {
      char c = buf[i];
      if (c == '"') { i = skipJsonString(buf, len, i); continue; }
      if (c == openCh) depth++;
      else if (c == closeCh) { depth--; if (depth == 0) return i; }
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

  static int findValueAfterKey(const char* buf, int len, int startPos, int endPos, const char* key, bool topLevelOnly = false) {
    size_t klen = strlen(key);
    int limit = min(len, endPos);
    int depth = 0, i = startPos;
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
};
