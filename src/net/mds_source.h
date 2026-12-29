#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <vector>

// Источник «МДС — Модель для сборки»:
// - Прямой эфир: http://mds-station.com:8000/mds (Icecast, чистый HTTP, StreamTitle)
// - Открытый архив: https://x-c.su/mds/ (каталог папок, поиск search.php, play.php -> чистый HTTP 206 MP3)
// - Полка МДС в LittleFS (/mds_shelf.txt) с автосохранением позиции и автопереходом.

struct MdsShelfItem {
  String   key;       // 32-символьный md5-ключ play.php?name=...
  String   title;
  String   mp3Url;    // Кэшированный прямой HTTP URL (обновляется через play.php при необходимости)
  String   coverUrl;
  uint32_t bytePos = 0;
  uint32_t durSec  = 0;
};

struct MdsCatalogItem {
  bool   isDir = false;
  String pathOrKey;   // для папки: путь "1_-_MDS_96kbps/1996/", для файла: md5-ключ play.php?name=
  String title;
  String sub;         // год / размер
};

class MdsSource {
public:
  static constexpr size_t      kMaxShelf   = 40;
  static constexpr const char* kShelfPath  = "/mds_shelf.txt";
  static constexpr const char* kLiveUrl    = "http://mds-station.com:8000/mds";
  static constexpr const char* kLiveName   = "МДС-Станция (Эфир)";

  std::vector<MdsShelfItem> shelf;
  bool   playingArchive = false;
  String activeKey;

  void begin() {
    loadShelf();
  }

  static String urlEncodePath(const String& raw) {
    String out;
    out.reserve(raw.length() + 24);
    for (size_t i = 0; i < raw.length(); ++i) {
      uint8_t c = (uint8_t)raw[i];
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
          c == '-' || c == '_' || c == '.' || c == '~' || c == '/' || c == ':' || c == '%' || c == '(' || c == ')') {
        out += (char)c;
      } else {
        char buf[4];
        snprintf(buf, sizeof(buf), "%%%02X", (unsigned)c);
        out += buf;
      }
    }
    return out;
  }

  static String urlEncodeQuery(const String& raw) {
    String out;
    out.reserve(raw.length() * 2);
    for (size_t i = 0; i < raw.length(); ++i) {
      uint8_t c = (uint8_t)raw[i];
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
          c == '-' || c == '_' || c == '.' || c == '~') {
        out += (char)c;
      } else if (c == ' ') {
        out += "%20";
      } else {
        char buf[4];
        snprintf(buf, sizeof(buf), "%%%02X", (unsigned)c);
        out += buf;
      }
    }
    return out;
  }

  static String decodeHtmlEntities(String s) {
    s.replace("&quot;", "\"");
    s.replace("&#34;", "\"");
    s.replace("&#039;", "'");
    s.replace("&apos;", "'");
    s.replace("&amp;", "&");
    s.replace("&laquo;", "«");
    s.replace("&raquo;", "»");
    s.replace("&ndash;", "–");
    s.replace("&mdash;", "—");
    s.replace("&nbsp;", " ");
    s.replace("\r", " ");
    s.replace("\n", " ");
    s.replace("\t", " ");
    while (s.indexOf("  ") >= 0) s.replace("  ", " ");
    s.trim();
    return s;
  }

  static String parentPath(const String& path) {
    String p = path;
    while (p.endsWith("/")) p.remove(p.length() - 1);
    int sl = p.lastIndexOf('/');
    if (sl < 0) return "";
    return p.substring(0, sl + 1);
  }

  int findIndexByKey(const String& key) const {
    for (size_t i = 0; i < shelf.size(); ++i) {
      if (shelf[i].key == key) return (int)i;
    }
    return -1;
  }

  MdsShelfItem* findByKey(const String& key) {
    int idx = findIndexByKey(key);
    return (idx >= 0) ? &shelf[idx] : nullptr;
  }

  void addOrUpdate(const String& key, const String& title, const String& mp3Url = "") {
    if (key.length() < 8) return;
    String clean = decodeHtmlEntities(title);
    clean.replace("|", " ");
    if (clean.length() == 0) clean = "МДС #" + key.substring(0, 6);

    int idx = findIndexByKey(key);
    if (idx >= 0) {
      if (clean.length() > 0) shelf[idx].title = clean;
      if (mp3Url.length() > 0) shelf[idx].mp3Url = mp3Url;
      MdsShelfItem it = shelf[idx];
      shelf.erase(shelf.begin() + idx);
      shelf.insert(shelf.begin(), it);
    } else {
      MdsShelfItem it;
      it.key = key;
      it.title = clean;
      it.mp3Url = mp3Url;
      shelf.insert(shelf.begin(), it);
      if (shelf.size() > kMaxShelf) shelf.resize(kMaxShelf);
    }
    saveShelf();
  }

  bool removeByKey(const String& key) {
    int idx = findIndexByKey(key);
    if (idx < 0) return false;
    shelf.erase(shelf.begin() + idx);
    saveShelf();
    return true;
  }

  void updatePosition(const String& key, uint32_t bytePos, uint32_t durSec) {
    MdsShelfItem* it = findByKey(key);
    if (!it) return;
    bool changed = false;
    if (bytePos > 0 && it->bytePos != bytePos) { it->bytePos = bytePos; changed = true; }
    if (durSec > 0 && it->durSec != durSec)    { it->durSec  = durSec;  changed = true; }
    if (changed) saveShelf();
  }

  void updateCover(const String& key, const String& coverUrl) {
    MdsShelfItem* it = findByKey(key);
    if (!it || coverUrl.length() == 0 || it->coverUrl == coverUrl) return;
    it->coverUrl = coverUrl;
    saveShelf();
  }

  void loadShelf() {
    shelf.clear();
    if (!LittleFS.exists(kShelfPath)) return;
    File f = LittleFS.open(kShelfPath, "r");
    if (!f) return;
    while (f.available() && shelf.size() < kMaxShelf) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (line.length() < 10) continue;
      // key|bytePos|durSec|title|mp3Url|coverUrl
      int p1 = line.indexOf('|');
      int p2 = (p1 >= 0) ? line.indexOf('|', p1 + 1) : -1;
      int p3 = (p2 >= 0) ? line.indexOf('|', p2 + 1) : -1;
      if (p1 <= 0 || p2 < 0 || p3 < 0) continue;
      int p4 = line.indexOf('|', p3 + 1);
      int p5 = (p4 >= 0) ? line.indexOf('|', p4 + 1) : -1;
      MdsShelfItem it;
      it.key     = line.substring(0, p1);
      it.bytePos = (uint32_t)strtoul(line.substring(p1 + 1, p2).c_str(), nullptr, 10);
      it.durSec  = (uint32_t)strtoul(line.substring(p2 + 1, p3).c_str(), nullptr, 10);
      if (p4 < 0) {
        it.title = line.substring(p3 + 1);
      } else {
        it.title = line.substring(p3 + 1, p4);
        if (p5 < 0) {
          it.mp3Url = line.substring(p4 + 1);
        } else {
          it.mp3Url   = line.substring(p4 + 1, p5);
          it.coverUrl = line.substring(p5 + 1);
        }
      }
      it.title.trim();
      if (it.key.length() >= 8) shelf.push_back(it);
    }
    f.close();
  }

  void saveShelf() {
    File f = LittleFS.open(kShelfPath, "w");
    if (!f) return;
    for (const auto& it : shelf) {
      String t = it.title;    t.replace("|", " "); t.replace("\n", " ");
      String u = it.mp3Url;   u.replace("|", "");  u.replace("\n", "");
      String c = it.coverUrl; c.replace("|", "");  c.replace("\n", "");
      f.printf("%s|%u|%u|%s|%s|%s\n",
               it.key.c_str(), (unsigned)it.bytePos, (unsigned)it.durSec,
               t.c_str(), u.c_str(), c.c_str());
    }
    f.close();
  }

  // Потоковый парсинг страницы каталога или поиска x-c.su/mds/ (экономит DRAM — не держит весь HTML в RAM)
  static bool fetchCatalogOrSearch(const String& url, std::vector<MdsCatalogItem>& out,
                                   bool isSearch, size_t maxItems = 80, const String& curPath = "") {
    out.clear();
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(9000);
    if (!http.begin(client, url)) return false;
    http.addHeader("User-Agent", "Mozilla/5.0 (ESP32-S3 Winegret)");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");
    int code = http.GET();
    if (code != 200) {
      http.end();
      return false;
    }

    WiFiClient* st = http.getStreamPtr();
    String rowBuf;
    rowBuf.reserve(768);
    bool inTr = false;
    unsigned long lastDataMs = millis();

    auto processRow = [&](const String& tr) {
      if (out.size() >= maxItems) return;
      if (tr.indexOf("style_table_02") < 0) return;
      if (tr.indexOf("Return back") >= 0 || tr.indexOf("К каталогу") >= 0 || tr.indexOf("back.gif") >= 0) return;

      // 1) Папка: index.php?path=...
      int ip = tr.indexOf("index.php?path=");
      if (ip >= 0 && !isSearch) {
        int qEnd = -1;
        for (int k = ip + 15; k < (int)tr.length(); ++k) {
          char c = tr[k];
          if (c == '\'' || c == '"' || c == ' ') { qEnd = k; break; }
        }
        if (qEnd > ip + 15) {
          String p = tr.substring(ip + 15, qEnd);
          if (p.length() > 0 && p != curPath) {
            // Пропускаем дубликаты
            bool dup = false;
            for (const auto& ex : out) {
              if (ex.isDir && ex.pathOrKey == p) { dup = true; break; }
            }
            if (!dup) {
              // Читаемое имя из <div>...</div> или последнего сегмента пути
              String name;
              int d1 = tr.lastIndexOf("<div>");
              int d2 = (d1 >= 0) ? tr.indexOf("</div>", d1 + 5) : -1;
              if (d1 >= 0 && d2 > d1 + 5) {
                name = tr.substring(d1 + 5, d2);
                // убрать вложенные теги если есть
                if (name.indexOf('<') >= 0) name = "";
              }
              if (name.length() == 0) {
                // Ищем title="..."
                int ti = tr.indexOf("title=\"", ip > 40 ? ip - 40 : 0);
                if (ti >= 0 && ti < ip) {
                  int te = tr.indexOf('"', ti + 7);
                  if (te > ti + 7) name = tr.substring(ti + 7, te);
                }
              }
              if (name.length() == 0) {
                name = p;
                while (name.endsWith("/")) name.remove(name.length() - 1);
                int sl = name.lastIndexOf('/');
                if (sl >= 0) name = name.substring(sl + 1);
                name.replace("_", " ");
              }
              name = decodeHtmlEntities(name);
              // Пропускаем папку Video (в радио только аудио)
              if (p.indexOf("Video") < 0 && name.length() > 0) {
                MdsCatalogItem it;
                it.isDir = true;
                it.pathOrKey = p;
                it.title = name;
                out.push_back(it);
              }
            }
          }
        }
        return;
      }

      // 2) Аудиофайл: play.php?name=<hex>
      int pp = tr.indexOf("play.php?name=");
      if (pp >= 0) {
        int ks = pp + 14;
        int ke = ks;
        while (ke < (int)tr.length()) {
          char c = tr[ke];
          if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) ++ke;
          else break;
        }
        if (ke - ks >= 8) {
          String key = tr.substring(ks, ke);
          bool dup = false;
          for (const auto& ex : out) {
            if (!ex.isDir && ex.pathOrKey == key) { dup = true; break; }
          }
          if (!dup) {
            // Название внутри <div>...</div> сразу после onclick="...play.php?name=..."
            String title;
            int d1 = tr.indexOf("<div>", ke);
            int d2 = (d1 >= 0) ? tr.indexOf("</div>", d1 + 5) : -1;
            if (d1 >= 0 && d2 > d1 + 5) {
              title = decodeHtmlEntities(tr.substring(d1 + 5, d2));
            }
            if (title.length() == 0) {
              int ti = tr.indexOf("title=\"File: ");
              if (ti >= 0) {
                int te = tr.indexOf('"', ti + 13);
                if (te > ti + 13) title = decodeHtmlEntities(tr.substring(ti + 13, te));
              }
            }
            // Подпись (год / размер)
            String sub;
            int sz1 = (d2 > 0) ? tr.indexOf("<div>", d2 + 6) : -1;
            int sz2 = (sz1 >= 0) ? tr.indexOf("</div>", sz1 + 5) : -1;
            if (sz1 >= 0 && sz2 > sz1 + 5) {
              sub = decodeHtmlEntities(tr.substring(sz1 + 5, sz2));
            }
            if (title.length() > 0) {
              MdsCatalogItem it;
              it.isDir = false;
              it.pathOrKey = key;
              it.title = title;
              it.sub = sub;
              out.push_back(it);
            }
          }
        }
      }
    };

    char chunk[512];
    while ((http.connected() || st->available() > 0) && out.size() < maxItems) {
      int av = st->available();
      if (av <= 0) {
        if (millis() - lastDataMs > 4500UL) break;
        vTaskDelay(2);
        continue;
      }
      lastDataMs = millis();
      int n = st->readBytes(chunk, min(av, (int)sizeof(chunk)));
      if (n <= 0) break;
      for (int i = 0; i < n; ++i) {
        rowBuf += chunk[i];
        if (!inTr) {
          if (rowBuf.endsWith("<tr") || rowBuf.endsWith("<TR")) {
            inTr = true;
            rowBuf = "<tr";
          } else if (rowBuf.length() > 64) {
            rowBuf.remove(0, rowBuf.length() - 16);
          }
        } else {
          if (rowBuf.endsWith("</tr>") || rowBuf.endsWith("</TR>")) {
            processRow(rowBuf);
            rowBuf = "";
            inTr = false;
            if (out.size() >= maxItems) break;
          } else if (rowBuf.length() > 1400) {
            // Слишком длинная строка (форма/шапка) — сбрасываем
            rowBuf = "";
            inTr = false;
          }
        }
      }
    }

    http.end();
    return true;
  }

  static bool browse(const String& path, std::vector<MdsCatalogItem>& out, size_t maxItems = 80) {
    String url = "https://x-c.su/mds/";
    if (path.length() > 0) {
      url += "index.php?path=" + urlEncodePath(path);
    }
    return fetchCatalogOrSearch(url, out, false, maxItems, path);
  }

  static bool search(const String& query, std::vector<MdsCatalogItem>& out, size_t maxItems = 40) {
    String q = query;
    q.trim();
    if (q.length() < 2) { out.clear(); return false; }
    String url = "https://x-c.su/mds/search.php?name=" + urlEncodeQuery(q);
    return fetchCatalogOrSearch(url, out, true, maxItems, "");
  }

  // Резолвит play.php?name=<key> -> прямой HTTP MP3 URL (без TLS, с поддержкой HTTP 206 Range!)
  static bool resolvePlayUrl(const String& key, String& outHttpMp3Url, String& outTitle) {
    outHttpMp3Url = "";
    if (key.length() < 8) return false;
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(9000);
    String url = "https://x-c.su/mds/play.php?name=" + key;
    if (!http.begin(client, url)) return false;
    http.addHeader("User-Agent", "Mozilla/5.0 (ESP32-S3 Winegret)");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");
    int code = http.GET();
    if (code != 200) {
      http.end();
      return false;
    }

    // play.php весит ~19 КБ; http.getString() корректно декодирует Transfer-Encoding: chunked
    String body = http.getString();
    http.end();
    if (body.length() == 0) return false;

    if (outTitle.length() == 0) {
      int dt = body.indexOf("data-title=\"");
      if (dt >= 0) {
        int de = body.indexOf('"', dt + 12);
        if (de > dt + 12) outTitle = decodeHtmlEntities(body.substring(dt + 12, de));
      }
    }
    int sp = body.indexOf("<source src=\"");
    if (sp < 0) return false;
    int se = body.indexOf('"', sp + 13);
    if (se <= sp + 13) return false;
    String rawUrl = body.substring(sp + 13, se);
    if (rawUrl.startsWith("https://")) {
      rawUrl = "http://" + rawUrl.substring(8);
    } else if (rawUrl.startsWith("/")) {
      rawUrl = "http://x-c.su" + rawUrl;
    }
    outHttpMp3Url = urlEncodePath(rawUrl);
    return (outHttpMp3Url.length() > 16);
  }

  static String sanitizeFileName(String s) {
    s = decodeHtmlEntities(s);
    const char* bad = "\\/:*?\"<>|";
    for (size_t i = 0; bad[i]; ++i) s.replace(String(bad[i]), "_");
    s.trim();
    if (s.length() == 0) s = "mds_track";
    if (s.length() > 110) s = s.substring(0, 110);
    if (!s.endsWith(".mp3") && !s.endsWith(".MP3")) s += ".mp3";
    return s;
  }

  static String savedFilePath(const String& title, bool isUsb) {
    String fname = sanitizeFileName(title);
    return isUsb ? ("/usb/MDS/" + fname) : ("/MDS/" + fname);
  }

  // Выбор случайного рассказа из основных разделов архива МДС
  static bool pickRandom(MdsCatalogItem& outItem) {
    static const char* const kRoots[] = {
      "1_-_MDS_96kbps/1996/",
      "1_-_MDS_96kbps/1997/",
      "1_-_MDS_96kbps/1998/",
      "1_-_MDS_96kbps/1999/",
      "1_-_MDS_96kbps/2000/",
      "1_-_MDS_96kbps/2001/",
      "1_-_MDS_96kbps/2002/",
      "1_-_MDS_96kbps/2003/",
      "1_-_MDS_96kbps/2004/",
      "1_-_MDS_96kbps/2005/",
      "1_-_MDS_96kbps/2006/",
      "1_-_MDS_96kbps/2007/",
      "0_-_MDS_на_Пионер_ФМ/"
    };
    const int nRoots = (int)(sizeof(kRoots) / sizeof(kRoots[0]));
    String folder = kRoots[esp_random() % nRoots];
    std::vector<MdsCatalogItem> items;
    if (!browse(folder, items, 120)) return false;
    std::vector<int> audioIdx;
    for (int i = 0; i < (int)items.size(); ++i) {
      if (!items[i].isDir) audioIdx.push_back(i);
    }
    if (audioIdx.empty()) return false;
    outItem = items[audioIdx[esp_random() % audioIdx.size()]];
    return true;
  }
};
