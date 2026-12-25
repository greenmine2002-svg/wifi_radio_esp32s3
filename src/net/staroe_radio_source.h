#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <vector>

struct StaroeShelfItem {
  uint32_t id      = 0;
  String   title;
  uint32_t bytePos = 0;
  uint32_t durSec  = 0;
};

struct StaroeSearchItem {
  uint32_t id = 0;
  String   title;
};

class StaroeRadioSource {
public:
  static constexpr int    kLiveCount   = 3;
  static constexpr size_t kMaxShelf    = 40;
  static constexpr const char* kShelfPath = "/staroe_shelf.txt";

  std::vector<StaroeShelfItem> shelf;
  bool     playingArchive = false;
  int      liveIndex      = 0;     // 0=Основной, 1=Детское, 2=Редкие
  uint32_t activeArchId   = 0;
  bool     useSuMirror    = true;  // true=audiopedia.su (быстрый, 180+ КБ/с, Accept-Ranges), false=audiopedia.world (запасной)

  void begin() {
    loadShelf();
  }

  static const char* liveName(int idx) {
    static const char* const kNames[kLiveCount] = {
      "Старое Радио (Эфир)",
      "Детское Старое Радио",
      "Старое Радио (Музыка)"
    };
    return kNames[constrain(idx, 0, kLiveCount - 1)];
  }

  static const char* liveMount(int idx) {
    static const char* const kMounts[kLiveCount] = {
      "/music128",
      "/detskoe128",
      "/r_music128"
    };
    return kMounts[constrain(idx, 0, kLiveCount - 1)];
  }

  String liveUrl(int idx, bool suMirror) const {
    const char* host = suMirror ? "server.audiopedia.su" : "server.audiopedia.world";
    return String("http://") + host + ":8000" + liveMount(idx);
  }

  String archiveUrl(uint32_t id, bool suMirror) const {
    const char* host = suMirror ? "server.audiopedia.su" : "server.audiopedia.world";
    return String("http://") + host + ":8888/get_mp3_radio_128.php?id=" + String(id);
  }

  // Извлекает числовой ID из https://staroeradio.ru/audio/35914,
  // http://staroeradio.com/audio/35914 или просто "35914"
  static uint32_t extractAudioId(const String& raw) {
    String s = raw;
    s.trim();
    if (s.length() == 0) return 0;
    int pos = s.indexOf("/audio/");
    if (pos >= 0) {
      s = s.substring(pos + 7);
    } else {
      int q = s.indexOf("id=");
      if (q >= 0) s = s.substring(q + 3);
    }
    uint32_t val = 0;
    bool got = false;
    for (size_t i = 0; i < s.length(); ++i) {
      char c = s[i];
      if (c >= '0' && c <= '9') {
        val = val * 10UL + (uint32_t)(c - '0');
        got = true;
      } else if (got) {
        break;
      }
    }
    return (val >= 1 && val <= 9999999UL) ? val : 0;
  }

  int findIndexById(uint32_t id) const {
    for (size_t i = 0; i < shelf.size(); ++i) {
      if (shelf[i].id == id) return (int)i;
    }
    return -1;
  }

  StaroeShelfItem* findById(uint32_t id) {
    int idx = findIndexById(id);
    return (idx >= 0) ? &shelf[idx] : nullptr;
  }

  void addOrUpdate(uint32_t id, const String& title) {
    if (id == 0) return;
    String clean = title;
    clean.replace("|", " ");
    clean.replace("\r", " ");
    clean.replace("\n", " ");
    clean.trim();
    if (clean.length() == 0) clean = "Запись #" + String(id);

    int idx = findIndexById(id);
    if (idx >= 0) {
      if (title.length() > 0 && title != ("Запись #" + String(id))) {
        shelf[idx].title = clean;
      }
      // Переносим наверх полки
      StaroeShelfItem it = shelf[idx];
      shelf.erase(shelf.begin() + idx);
      shelf.insert(shelf.begin(), it);
    } else {
      StaroeShelfItem it;
      it.id = id;
      it.title = clean;
      shelf.insert(shelf.begin(), it);
      if (shelf.size() > kMaxShelf) shelf.resize(kMaxShelf);
    }
    saveShelf();
  }

  bool removeById(uint32_t id) {
    int idx = findIndexById(id);
    if (idx < 0) return false;
    shelf.erase(shelf.begin() + idx);
    saveShelf();
    return true;
  }

  void saveProgress(uint32_t id, uint32_t bytePos, uint32_t durSec) {
    StaroeShelfItem* it = findById(id);
    if (!it) return;
    it->bytePos = bytePos;
    if (durSec > 0) it->durSec = durSec;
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
      if (line.length() == 0) continue;
      int p1 = line.indexOf('|');
      int p2 = (p1 >= 0) ? line.indexOf('|', p1 + 1) : -1;
      int p3 = (p2 >= 0) ? line.indexOf('|', p2 + 1) : -1;
      if (p1 < 0 || p2 < 0 || p3 < 0) continue;
      StaroeShelfItem it;
      it.id      = (uint32_t)line.substring(0, p1).toInt();
      it.bytePos = (uint32_t)line.substring(p1 + 1, p2).toInt();
      it.durSec  = (uint32_t)line.substring(p2 + 1, p3).toInt();
      it.title   = line.substring(p3 + 1);
      it.title.trim();
      if (it.id > 0) {
        if (it.title.length() == 0) it.title = "Запись #" + String(it.id);
        shelf.push_back(it);
      }
    }
    f.close();
  }

  void saveShelf() const {
    File f = LittleFS.open(kShelfPath, "w");
    if (!f) return;
    for (const auto& it : shelf) {
      f.printf("%u|%u|%u|%s\n", (unsigned)it.id, (unsigned)it.bytePos, (unsigned)it.durSec, it.title.c_str());
    }
    f.close();
  }

  // Лёгкая загрузка <title> страницы спектакля (сначала .com по HTTP, при ошибке .ru по HTTPS)
  static String fetchTitleForId(uint32_t id) {
    auto parseTitle = [](const String& html) -> String {
      int a = html.indexOf("<title>");
      if (a < 0) a = html.indexOf("<TITLE>");
      if (a < 0) return "";
      int b = html.indexOf("</title>", a + 7);
      if (b < 0) b = html.indexOf("</TITLE>", a + 7);
      if (b < 0 || b <= a + 7) return "";
      String t = html.substring(a + 7, b);
      t.trim();
      t.replace("&quot;", "\"");
      t.replace("&amp;", "&");
      t.replace("&laquo;", "«");
      t.replace("&raquo;", "»");
      t.replace("&#039;", "'");
      int dash = t.indexOf(" - Старое Радио");
      if (dash > 0) t = t.substring(0, dash);
      dash = t.indexOf(" | Старое Радио");
      if (dash > 0) t = t.substring(0, dash);
      t.trim();
      if (t.equalsIgnoreCase("Старое Радио")) return "";
      return t;
    };

    // 1) Пробуем http://staroeradio.com/audio/<id> (без TLS!)
    {
      WiFiClient cli;
      HTTPClient http;
      http.setTimeout(5000);
      if (http.begin(cli, String("http://staroeradio.com/audio/") + String(id))) {
        int code = http.GET();
        if (code == 200) {
          WiFiClient* stream = http.getStreamPtr();
          String head;
          head.reserve(2048);
          unsigned long t0 = millis();
          while (head.length() < 2000 && (millis() - t0) < 3000UL) {
            if (stream->available()) {
              char c = (char)stream->read();
              head += c;
              if (head.endsWith("</title>") || head.endsWith("</TITLE>")) break;
            } else if (!stream->connected()) break;
            else delay(5);
          }
          http.end();
          String res = parseTitle(head);
          if (res.length() > 0) return res;
        } else {
          http.end();
        }
      }
    }
    // 2) Запасной вариант: https://staroeradio.ru/audio/<id>
    if (ESP.getFreeHeap() >= 55000) {
      WiFiClientSecure cli;
      cli.setInsecure();
      HTTPClient http;
      http.setTimeout(5000);
      if (http.begin(cli, String("https://staroeradio.ru/audio/") + String(id))) {
        int code = http.GET();
        if (code == 200) {
          WiFiClient* stream = http.getStreamPtr();
          String head;
          head.reserve(2048);
          unsigned long t0 = millis();
          while (head.length() < 2000 && (millis() - t0) < 3000UL) {
            if (stream->available()) {
              char c = (char)stream->read();
              head += c;
              if (head.endsWith("</title>") || head.endsWith("</TITLE>")) break;
            } else if (!stream->connected()) break;
            else delay(5);
          }
          http.end();
          String res = parseTitle(head);
          if (res.length() > 0) return res;
        } else {
          http.end();
        }
      }
    }
    return "";
  }

  // Потоковый поиск по архиву https://staroeradio.ru/search?q=...
  static bool searchArchive(const String& query, std::vector<StaroeSearchItem>& out, int maxItems = 35) {
    out.clear();
    String q = query;
    q.trim();
    if (q.length() < 2) return true;
    if (ESP.getFreeHeap() < 50000) return false;

    // URL-кодирование UTF-8
    String enc;
    enc.reserve(q.length() * 3);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < q.length(); ++i) {
      unsigned char c = (unsigned char)q[i];
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
        enc += (char)c;
      } else if (c == ' ') {
        enc += "%20";
      } else {
        enc += '%';
        enc += hex[(c >> 4) & 0x0F];
        enc += hex[c & 0x0F];
      }
    }

    WiFiClientSecure cli;
    cli.setInsecure();
    HTTPClient http;
    http.setTimeout(7000);
    String url = String("https://staroeradio.ru/search?q=") + enc;
    if (!http.begin(cli, url)) return false;
    int code = http.GET();
    if (code != 200) {
      http.end();
      return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    unsigned long t0 = millis();
    String line;
    line.reserve(512);
    while ((int)out.size() < maxItems && (millis() - t0) < 7000UL) {
      if (!stream->available()) {
        if (!stream->connected()) break;
        delay(5);
        continue;
      }
      line = stream->readStringUntil('\n');
      int hrefPos = line.indexOf("href=\"/audio/");
      if (hrefPos < 0) continue;
      // Парсим ID
      uint32_t id = 0;
      size_t p = (size_t)(hrefPos + 13);
      while (p < line.length() && line[p] >= '0' && line[p] <= '9') {
        id = id * 10UL + (uint32_t)(line[p] - '0');
        ++p;
      }
      if (id == 0) continue;

      int nameStart = line.indexOf("class=\"mp3name\">", p);
      if (nameStart < 0) continue;
      nameStart += 16;
      int nameEnd = line.indexOf("</div>", nameStart);
      if (nameEnd < 0) nameEnd = line.length();
      String raw = line.substring(nameStart, nameEnd);
      // Отрезаем <br> и теги сторонних площадок, если вдруг попались
      int brPos = raw.indexOf("<br");
      if (brPos >= 0) raw = raw.substring(0, brPos);
      // Удаляем все HTML-теги (<b>, </b> и т.п.)
      String clean;
      clean.reserve(raw.length());
      bool inTag = false;
      for (size_t i = 0; i < raw.length(); ++i) {
        char c = raw[i];
        if (c == '<') { inTag = true; continue; }
        if (c == '>') { inTag = false; continue; }
        if (!inTag) clean += c;
      }
      clean.replace("&quot;", "\"");
      clean.replace("&amp;", "&");
      clean.replace("&laquo;", "«");
      clean.replace("&raquo;", "»");
      clean.replace("&#039;", "'");
      clean.replace("&nbsp;", " ");
      clean.replace("\r", " ");
      clean.trim();
      if (clean.length() == 0) clean = "Запись #" + String(id);

      StaroeSearchItem item;
      item.id = id;
      item.title = clean;
      out.push_back(item);
    }
    http.end();
    return true;
  }
};
