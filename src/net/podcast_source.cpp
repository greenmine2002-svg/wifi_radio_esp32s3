#include "podcast_source.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <string.h>

static constexpr size_t POD_RSS_BUF_MAX    = 220 * 1024;
static constexpr size_t POD_SEARCH_BUF_MAX = 64 * 1024;

bool PodcastSource::begin() {
    loadSubs();
    return true;
}

const PodcastEpisode* PodcastSource::getCurrentEpisode() const {
    if (_currentIndex < 0 || _currentIndex >= (int)_episodes.size()) return nullptr;
    return &_episodes[_currentIndex];
}

String PodcastSource::sanitizeTsv(String s) {
    s.replace('\t', ' ');
    s.replace('\r', ' ');
    s.replace('\n', ' ');
    s.trim();
    return s;
}

String PodcastSource::decodeXmlEntities(String s) {
    s.replace("&amp;", "&");
    s.replace("&quot;", "\"");
    s.replace("&apos;", "'");
    s.replace("&#39;", "'");
    s.replace("&#x27;", "'");
    s.replace("&lt;", "<");
    s.replace("&gt;", ">");
    s.replace("&nbsp;", " ");
    s.replace("&#8211;", "-");
    s.replace("&#8212;", "-");
    s.replace("&mdash;", "-");
    s.replace("&ndash;", "-");
    s.replace("&laquo;", "\"");
    s.replace("&raquo;", "\"");
    return s;
}

String PodcastSource::stripCdataAndTags(String s) {
    s.trim();
    if (s.startsWith("<![CDATA[")) {
        s = s.substring(9);
        int endC = s.lastIndexOf("]]>");
        if (endC >= 0) s = s.substring(0, endC);
    }
    s = decodeXmlEntities(s);
    s.replace('\r', ' ');
    s.replace('\n', ' ');
    s.trim();
    return s;
}

uint32_t PodcastSource::parseDurationStr(const String& raw) {
    String s = raw;
    s.trim();
    if (s.length() == 0) return 0;
    int c1 = s.indexOf(':');
    if (c1 < 0) return (uint32_t)max(0L, s.toInt());
    int c2 = s.indexOf(':', c1 + 1);
    if (c2 < 0) {
        int mm = s.substring(0, c1).toInt();
        int ss = s.substring(c1 + 1).toInt();
        return (uint32_t)max(0, mm * 60 + ss);
    }
    int hh = s.substring(0, c1).toInt();
    int mm = s.substring(c1 + 1, c2).toInt();
    int ss = s.substring(c2 + 1).toInt();
    return (uint32_t)max(0, hh * 3600 + mm * 60 + ss);
}

String PodcastSource::urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    static const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = (uint8_t)s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

String PodcastSource::extractJsonField(const char* objStart, const char* objEnd, const char* key) {
    if (!objStart || !objEnd || objStart >= objEnd || !key) return "";
    String pat = String("\"") + key + "\"";
    const char* p = strstr(objStart, pat.c_str());
    if (!p || p >= objEnd) return "";
    p += pat.length();
    while (p < objEnd && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (p >= objEnd || *p != '"') return "";
    p++;
    String out;
    out.reserve(64);
    while (p < objEnd && *p != '"') {
        if (*p == '\\' && p + 1 < objEnd) {
            p++;
            if (*p == 'u' && p + 4 < objEnd) {
                char hexBuf[5] = {p[1], p[2], p[3], p[4], 0};
                uint32_t cp = (uint32_t)strtoul(hexBuf, nullptr, 16);
                if (cp < 0x80) {
                    out += (char)cp;
                } else if (cp < 0x800) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
                p += 5;
                continue;
            } else if (*p == 'n') out += ' ';
            else if (*p == 't') out += ' ';
            else out += *p;
            p++;
        } else {
            out += *p++;
        }
    }
    return out;
}

bool PodcastSource::searchItunes(const String& query, std::vector<PodcastSearchItem>& outResults) {
    outResults.clear();
    String q = query;
    q.trim();
    if (q.length() < 2) return false;

    bool hasCyr = false;
    for (size_t i = 0; i < q.length(); ++i) {
        if ((uint8_t)q[i] >= 0xD0) { hasCyr = true; break; }
    }
    String url = "https://itunes.apple.com/search?term=" + urlEncode(q) + "&media=podcast&limit=12";
    if (hasCyr) url += "&country=RU";

    char* buf = (char*)ps_malloc(POD_SEARCH_BUF_MAX + 1);
    if (!buf) {
        _lastError = "Нет памяти PSRAM";
        return false;
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(6000);
    http.setTimeout(7000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setReuse(false);

    size_t received = 0;
    if (http.begin(client, url)) {
        http.addHeader("User-Agent", "Mozilla/5.0");
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
            WiFiClient* stream = http.getStreamPtr();
            unsigned long t0 = millis();
            while (stream && (http.connected() || stream->available() > 0) && received < POD_SEARCH_BUF_MAX) {
                size_t avail = stream->available();
                if (avail > 0) {
                    size_t toRead = min(avail, POD_SEARCH_BUF_MAX - received);
                    int n = stream->readBytes(buf + received, toRead);
                    if (n > 0) received += (size_t)n;
                    t0 = millis();
                } else {
                    if (millis() - t0 > 3500) break;
                    vTaskDelay(pdMS_TO_TICKS(5));
                }
            }
        }
        http.end();
    }
    buf[received] = '\0';

    if (received < 20) {
        free(buf);
        _lastError = "Ничего не найдено";
        return false;
    }

    // Разбираем массив "results":[{...},{...}]
    const char* p = strstr(buf, "\"results\"");
    if (p) p = strchr(p, '[');
    while (p && outResults.size() < 12) {
        const char* objStart = strchr(p, '{');
        if (!objStart) break;
        int depth = 0;
        bool inStr = false;
        const char* objEnd = nullptr;
        for (const char* cur = objStart; *cur; ++cur) {
            if (*cur == '"' && (cur == objStart || cur[-1] != '\\')) inStr = !inStr;
            else if (!inStr) {
                if (*cur == '{') depth++;
                else if (*cur == '}') {
                    depth--;
                    if (depth == 0) { objEnd = cur; break; }
                }
            }
        }
        if (!objEnd) break;
        String feed = extractJsonField(objStart, objEnd, "feedUrl");
        String title = extractJsonField(objStart, objEnd, "collectionName");
        String author = extractJsonField(objStart, objEnd, "artistName");
        String cov = extractJsonField(objStart, objEnd, "artworkUrl100");
        if (cov.length() > 10) {
            cov.replace("100x100bb", "300x300bb");
        } else {
            cov = extractJsonField(objStart, objEnd, "artworkUrl600");
            cov.replace("600x600bb", "300x300bb");
        }
        if (feed.startsWith("http") && title.length() > 0) {
            PodcastSearchItem it;
            it.title = title;
            it.author = author;
            it.feedUrl = feed;
            it.coverUrl = cov;
            outResults.push_back(std::move(it));
        }
        p = objEnd + 1;
    }

    free(buf);
    _lastError = outResults.empty() ? "Ничего не найдено" : "";
    return !outResults.empty();
}

static String extractXmlTagText(const char* start, const char* end, const char* openTag, const char* closeTag) {
    const char* p = strstr(start, openTag);
    if (!p || p >= end) return "";
    const char* gt = strchr(p, '>');
    if (!gt || gt >= end) return "";
    gt++;
    const char* cl = strstr(gt, closeTag);
    if (!cl || cl > end) return "";
    String out;
    size_t len = (size_t)(cl - gt);
    if (len > 300) len = 300;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) out += gt[i];
    return out;
}

static String extractXmlAttr(const char* tagStart, const char* tagEnd, const char* attrName) {
    String pat1 = String(attrName) + "=\"";
    const char* p = strstr(tagStart, pat1.c_str());
    char quote = '"';
    if (!p || p >= tagEnd) {
        String pat2 = String(attrName) + "='";
        p = strstr(tagStart, pat2.c_str());
        quote = '\'';
        if (!p || p >= tagEnd) return "";
        p += pat2.length();
    } else {
        p += pat1.length();
    }
    const char* qEnd = strchr(p, quote);
    if (!qEnd || qEnd > tagEnd) return "";
    String out;
    size_t len = (size_t)(qEnd - p);
    if (len > 512) len = 512;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) out += p[i];
    return out;
}

bool PodcastSource::loadFeed(const String& rawFeedUrl, bool resumeFromSub) {
    String url = rawFeedUrl;
    url.trim();
    if (!url.startsWith("http://") && !url.startsWith("https://")) {
        _lastError = "Нужна ссылка http:// или https://";
        return false;
    }

    char* buf = (char*)ps_malloc(POD_RSS_BUF_MAX + 1);
    if (!buf) {
        _lastError = "Нет памяти PSRAM";
        return false;
    }

    size_t received = 0;
    int httpCode = -1;
    bool isHttps = url.startsWith("https://");

    auto doFetch = [&](HTTPClient& http) {
        http.setConnectTimeout(7000);
        http.setTimeout(8000);
        http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
        http.setReuse(false);
        http.addHeader("User-Agent", "Mozilla/5.0 (compatible; ESP32-Radio/1.0)");
        http.addHeader("Accept-Encoding", "identity");
        httpCode = http.GET();
        if (httpCode == HTTP_CODE_OK) {
            WiFiClient* stream = http.getStreamPtr();
            unsigned long t0 = millis();
            size_t itemCloseCount = 0;
            size_t scanFrom = 0;
            while (stream && (http.connected() || stream->available() > 0) && received < POD_RSS_BUF_MAX) {
                size_t avail = stream->available();
                if (avail > 0) {
                    size_t toRead = min(avail, min((size_t)4096, POD_RSS_BUF_MAX - received));
                    int n = stream->readBytes(buf + received, toRead);
                    if (n > 0) {
                        received += (size_t)n;
                        buf[received] = '\0';
                        // Останавливаемся, как только получили MAX_EPISODES выпусков (экономим время и память!)
                        const char* s = buf + scanFrom;
                        while ((s = strstr(s, "</item>")) != nullptr) {
                            itemCloseCount++;
                            s += 7;
                            scanFrom = (size_t)(s - buf);
                            if (itemCloseCount >= MAX_EPISODES) break;
                        }
                        if (itemCloseCount >= MAX_EPISODES) break;
                    }
                    t0 = millis();
                } else {
                    if (millis() - t0 > 4500) break;
                    vTaskDelay(pdMS_TO_TICKS(5));
                }
            }
        }
        http.end();
    };

    if (isHttps) {
        WiFiClientSecure client;
        client.setInsecure();
        HTTPClient http;
        if (http.begin(client, url)) doFetch(http);
    } else {
        WiFiClient client;
        HTTPClient http;
        if (http.begin(client, url)) doFetch(http);
    }
    buf[received] = '\0';

    if (received < 64) {
        free(buf);
        _lastError = (httpCode > 0) ? ("HTTP " + String(httpCode)) : "Ошибка сети";
        return false;
    }

    const char* firstItem = strstr(buf, "<item");
    const char* headerEnd = firstItem ? firstItem : (buf + received);

    String chTitle  = stripCdataAndTags(extractXmlTagText(buf, headerEnd, "<title", "</title>"));
    String chAuthor = stripCdataAndTags(extractXmlTagText(buf, headerEnd, "<itunes:author", "</itunes:author>"));
    String chCover;
    const char* itImg = strstr(buf, "<itunes:image");
    if (itImg && itImg < headerEnd) {
        const char* itEnd = strchr(itImg, '>');
        if (itEnd && itEnd < headerEnd) chCover = decodeXmlEntities(extractXmlAttr(itImg, itEnd, "href"));
    }
    if (chCover.length() < 10) {
        const char* imgTag = strstr(buf, "<image");
        if (imgTag && imgTag < headerEnd) {
            const char* imgEnd = strstr(imgTag, "</image>");
            if (imgEnd && imgEnd <= headerEnd) {
                chCover = stripCdataAndTags(extractXmlTagText(imgTag, imgEnd, "<url", "</url>"));
            }
        }
    }

    std::vector<PodcastEpisode> eps;
    eps.reserve(MAX_EPISODES);
    const char* cur = firstItem;
    while (cur && eps.size() < MAX_EPISODES) {
        const char* itemEnd = strstr(cur, "</item>");
        if (!itemEnd) break;
        const char* enc = strstr(cur, "<enclosure");
        if (enc && enc < itemEnd) {
            const char* encEnd = strchr(enc, '>');
            if (encEnd && encEnd < itemEnd) {
                String audioUrl = decodeXmlEntities(extractXmlAttr(enc, encEnd, "url"));
                audioUrl.trim();
                if (audioUrl.startsWith("http://") || audioUrl.startsWith("https://")) {
                    PodcastEpisode ep;
                    ep.url = audioUrl;
                    ep.title = stripCdataAndTags(extractXmlTagText(cur, itemEnd, "<title", "</title>"));
                    if (ep.title.length() == 0) ep.title = "Выпуск " + String((int)eps.size() + 1);
                    String dur = stripCdataAndTags(extractXmlTagText(cur, itemEnd, "<itunes:duration", "</itunes:duration>"));
                    ep.durationSec = parseDurationStr(dur);
                    eps.push_back(std::move(ep));
                }
            }
        }
        cur = strstr(itemEnd + 7, "<item");
    }

    free(buf);

    if (eps.empty()) {
        _lastError = "В RSS нет аудиовыпусков";
        return false;
    }

    _feedUrl = url;
    _title   = chTitle.length() ? chTitle : "Подкаст";
    _author  = chAuthor;
    _coverUrl = chCover;
    _episodes = std::move(eps);
    _currentIndex = 0;
    _savedBytePos = 0;
    _lastError = "";

    // Восстанавливаем сохранённый выпуск (сначала по названию, чтобы новые выпуски не сдвигали позицию)
    if (resumeFromSub) {
        for (const auto& s : _subs) {
            if (s.feedUrl == _feedUrl) {
                bool matched = false;
                if (s.episodeTitle.length() > 0) {
                    for (size_t i = 0; i < _episodes.size(); ++i) {
                        if (_episodes[i].title == s.episodeTitle) {
                            _currentIndex = (int)i;
                            _savedBytePos = s.bytePos;
                            matched = true;
                            break;
                        }
                    }
                }
                if (!matched && s.episodeIndex >= 0 && s.episodeIndex < (int)_episodes.size()) {
                    _currentIndex = s.episodeIndex;
                    _savedBytePos = s.bytePos;
                }
                if (_coverUrl.length() < 10 && s.coverUrl.length() > 10) _coverUrl = s.coverUrl;
                break;
            }
        }
    }

    PodcastSub sub;
    sub.feedUrl      = _feedUrl;
    sub.title        = _title;
    sub.author       = _author;
    sub.coverUrl     = _coverUrl;
    sub.episodeIndex = _currentIndex;
    sub.bytePos      = _savedBytePos;
    sub.episodeTitle = _episodes[_currentIndex].title;
    upsertSub(sub);
    return true;
}

bool PodcastSource::setEpisode(size_t idx) {
    if (idx >= _episodes.size()) return false;
    _currentIndex = (int)idx;
    _savedBytePos = 0;
    saveProgress(0);
    return true;
}

bool PodcastSource::nextEpisode() {
    if (_currentIndex + 1 >= (int)_episodes.size()) return false;
    _currentIndex++;
    _savedBytePos = 0;
    saveProgress(0);
    return true;
}

bool PodcastSource::prevEpisode() {
    if (_currentIndex <= 0) return false;
    _currentIndex--;
    _savedBytePos = 0;
    saveProgress(0);
    return true;
}

void PodcastSource::saveProgress(uint32_t bytePos) {
    if (_feedUrl.length() == 0 || _episodes.empty()) return;
    _savedBytePos = bytePos;
    PodcastSub sub;
    sub.feedUrl      = _feedUrl;
    sub.title        = _title;
    sub.author       = _author;
    sub.coverUrl     = _coverUrl;
    sub.episodeIndex = _currentIndex;
    sub.bytePos      = bytePos;
    sub.episodeTitle = (_currentIndex >= 0 && _currentIndex < (int)_episodes.size())
                       ? _episodes[_currentIndex].title : "";
    upsertSub(sub);
}

bool PodcastSource::removeSub(const String& feedUrl) {
    for (size_t i = 0; i < _subs.size(); ++i) {
        if (_subs[i].feedUrl == feedUrl) {
            _subs.erase(_subs.begin() + i);
            saveSubs();
            return true;
        }
    }
    return false;
}

void PodcastSource::upsertSub(const PodcastSub& sub) {
    for (size_t i = 0; i < _subs.size(); ++i) {
        if (_subs[i].feedUrl == sub.feedUrl) {
            _subs.erase(_subs.begin() + i);
            break;
        }
    }
    _subs.insert(_subs.begin(), sub);
    if (_subs.size() > MAX_SUBS) _subs.resize(MAX_SUBS);
    saveSubs();
}

void PodcastSource::loadSubs() {
    _subs.clear();
    if (!LittleFS.exists(SUBS_PATH)) return;
    File f = LittleFS.open(SUBS_PATH, "r");
    if (!f) return;
    while (f.available() && _subs.size() < MAX_SUBS) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        int t1 = line.indexOf('\t');
        int t2 = (t1 >= 0) ? line.indexOf('\t', t1 + 1) : -1;
        int t3 = (t2 >= 0) ? line.indexOf('\t', t2 + 1) : -1;
        int t4 = (t3 >= 0) ? line.indexOf('\t', t3 + 1) : -1;
        int t5 = (t4 >= 0) ? line.indexOf('\t', t4 + 1) : -1;
        int t6 = (t5 >= 0) ? line.indexOf('\t', t5 + 1) : -1;
        if (t1 < 0 || t2 < 0) continue;
        PodcastSub it;
        it.feedUrl      = line.substring(0, t1);
        it.title        = line.substring(t1 + 1, t2);
        it.author       = (t3 >= 0) ? line.substring(t2 + 1, t3) : "";
        it.coverUrl     = (t4 >= 0) ? line.substring(t3 + 1, t4) : "";
        it.episodeIndex = (t5 >= 0) ? line.substring(t4 + 1, t5).toInt() : 0;
        it.bytePos      = (t6 >= 0) ? (uint32_t)strtoul(line.substring(t5 + 1, t6).c_str(), nullptr, 10) : 0;
        it.episodeTitle = (t6 >= 0) ? line.substring(t6 + 1) : "";
        if (it.feedUrl.startsWith("http") && it.title.length() > 0) {
            _subs.push_back(std::move(it));
        }
    }
    f.close();
}

void PodcastSource::saveSubs() {
    File f = LittleFS.open(SUBS_PATH, "w");
    if (!f) return;
    for (const auto& it : _subs) {
        f.printf("%s\t%s\t%s\t%s\t%d\t%lu\t%s\n",
                 sanitizeTsv(it.feedUrl).c_str(),
                 sanitizeTsv(it.title).c_str(),
                 sanitizeTsv(it.author).c_str(),
                 sanitizeTsv(it.coverUrl).c_str(),
                 it.episodeIndex,
                 (unsigned long)it.bytePos,
                 sanitizeTsv(it.episodeTitle).c_str());
    }
    f.close();
}
