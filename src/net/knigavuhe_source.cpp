#include "knigavuhe_source.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>

namespace {

// Очистка строки от табуляций и переносов для безопасного хранения в TSV (/bookshelf.txt, /bookcache.txt)
String sanitizeTsvField(String s) {
    s.replace('\t', ' ');
    s.replace('\r', ' ');
    s.replace('\n', ' ');
    s.trim();
    return s;
}

// Декодирует JSON-экранирование: \/ -> /, \uXXXX -> UTF-8, \" -> ", \\ -> \.
String jsonUnescape(const char* data, size_t len) {
    String out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        char c = data[i];
        if (c == '\\' && i + 1 < len) {
            char n = data[i + 1];
            if (n == '/')  { out += '/';  i++; continue; }
            if (n == '"')  { out += '"';  i++; continue; }
            if (n == '\\') { out += '\\'; i++; continue; }
            if (n == 'n')  { out += ' ';  i++; continue; }
            if (n == 'r')  { i++; continue; }
            if (n == 't')  { out += ' ';  i++; continue; }
            if (n == 'u' && i + 5 < len) {
                char hex[5] = { data[i + 2], data[i + 3], data[i + 4], data[i + 5], '\0' };
                long cp = strtol(hex, nullptr, 16);
                if (cp >= 0 && cp <= 0x7F) {
                    out += (char)cp;
                } else if (cp >= 0x80 && cp <= 0x7FF) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else if (cp >= 0x800 && cp <= 0xFFFF) {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
                i += 5;
                continue;
            }
        }
        out += c;
    }
    return out;
}

// Находит закрывающую кавычку JSON-строки с учётом экранирования \" и \\.
const char* findJsonStringEnd(const char* start, const char* end) {
    bool escaped = false;
    for (const char* p = start; p < end; ++p) {
        if (escaped) {
            escaped = false;
        } else if (*p == '\\') {
            escaped = true;
        } else if (*p == '"') {
            return p;
        }
    }
    return nullptr;
}

// Извлекает строковое значение JSON-поля "key":"value" в пределах [rangeStart, rangeEnd).
bool extractJsonStringField(const char* rangeStart, const char* rangeEnd, const char* key, String& out) {
    String needle = String("\"") + key + "\":\"";
    const size_t nlen = needle.length();
    const char* p = rangeStart;
    while (p < rangeEnd) {
        const char* found = strstr(p, needle.c_str());
        if (!found || found >= rangeEnd) return false;
        const char* valStart = found + nlen;
        const char* valEnd = findJsonStringEnd(valStart, rangeEnd);
        if (!valEnd) return false;
        out = jsonUnescape(valStart, (size_t)(valEnd - valStart));
        return true;
    }
    return false;
}

// Извлекает числовое значение JSON-поля "key":123 в пределах [rangeStart, rangeEnd).
bool extractJsonUintField(const char* rangeStart, const char* rangeEnd, const char* key, uint32_t& out) {
    String needle = String("\"") + key + "\":";
    const char* found = strstr(rangeStart, needle.c_str());
    if (!found || found >= rangeEnd) return false;
    const char* valStart = found + needle.length();
    while (valStart < rangeEnd && (*valStart == ' ' || *valStart == '\t')) valStart++;
    if (valStart >= rangeEnd || *valStart < '0' || *valStart > '9') return false;
    out = (uint32_t)strtoul(valStart, nullptr, 10);
    return true;
}

} // namespace

bool KnigaVUhSource::begin() {
    if (!LittleFS.begin(true)) {
        Serial.println("[KnigaVUh] LittleFS mount failed");
        return false;
    }
    loadBookshelfFromFS();
    return true;
}

bool KnigaVUhSource::fetchHtml(const String& url, char*& outBuf, size_t& outLen) {
    outBuf = nullptr;
    outLen = 0;
    _lastError = "";

    if (WiFi.status() != WL_CONNECTED) {
        _lastError = "Нет Wi-Fi";
        return false;
    }

    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;
    http.setReuse(false);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(USER_AGENT);
    http.setConnectTimeout(6000);
    http.setTimeout(10000);

    if (!http.begin(client, url)) {
        _lastError = "Ошибка URL";
        Serial.println("[KnigaVUh] HTTP begin failed");
        return false;
    }
    // Connection: close убирает 4-секундное ожидание на keep-alive после chunked ответа;
    // Accept-Encoding: identity гарантирует несжатый HTML.
    http.addHeader("Connection", "close");
    http.addHeader("Accept-Encoding", "identity");

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        _lastError = "HTTP " + String(code);
        Serial.printf("[KnigaVUh] HTTP error: %d (%s)\n", code, url.c_str());
        http.end();
        return false;
    }

    int contentLen = http.getSize();
    const size_t maxBufSize = psramFound() ? (size_t)BOOK_HTML_BUF_PSRAM : (110 * 1024);
    size_t allocSize = (contentLen > 0 && (size_t)contentLen < maxBufSize) ? ((size_t)contentLen + 1) : maxBufSize;

    char* buf = psramFound() ? (char*)ps_malloc(allocSize) : (char*)malloc(allocSize);
    if (!buf) {
        _lastError = "Недостаточно памяти";
        Serial.println("[KnigaVUh] Out of memory for HTML buffer");
        http.end();
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    size_t totalRead = 0;
    unsigned long lastDataTime = millis();

    while (totalRead < allocSize - 1) {
        size_t avail = stream->available();
        if (avail > 0) {
            size_t toRead = min(avail, allocSize - 1 - totalRead);
            int bytesRead = stream->readBytes(buf + totalRead, toRead);
            if (bytesRead > 0) {
                totalRead += (size_t)bytesRead;
                lastDataTime = millis();
            }
        } else {
            if (contentLen > 0 && totalRead >= (size_t)contentLen) break;
            if (!http.connected()) break;
            if (millis() - lastDataTime > 3000UL) break;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

    buf[totalRead] = '\0';
    http.end(); // Освобождаем TLS-буферы до запуска аудио

    if (totalRead == 0) {
        free(buf);
        _lastError = "Пустой ответ сервера";
        return false;
    }

    outBuf = buf;
    outLen = totalRead;
    return true;
}

void KnigaVUhSource::applyShelfResume(const String& bookUrl) {
    _currentIndex = _chapters.empty() ? -1 : 0;
    _savedBytePos = 0;
    for (const auto& entry : _bookshelf) {
        if (entry.url == bookUrl) {
            if (entry.chapterIndex >= 0 && entry.chapterIndex < (int)_chapters.size()) {
                _currentIndex = entry.chapterIndex;
                _savedBytePos = entry.bytePos;
            }
            if (_bookAuthor.isEmpty() && !entry.author.isEmpty()) _bookAuthor = entry.author;
            if (_bookCoverUrl.isEmpty() && !entry.coverUrl.isEmpty()) _bookCoverUrl = entry.coverUrl;
            break;
        }
    }
}

bool KnigaVUhSource::loadBook(const String& bookUrl, bool resumeFromShelf, bool forceNetwork) {
    _lastError = "";

    // 1) Кэш в RAM: если эта же книга уже загружена и не форсируем сеть
    if (!forceNetwork && _bookUrl == bookUrl && !_chapters.empty()) {
        if (resumeFromShelf) applyShelfResume(bookUrl);
        Serial.printf("[KnigaVUh] Using RAM chapters (%u)\n", (unsigned)_chapters.size());
        return true;
    }

    // 2) Дисковый кэш: если не форсируем сеть и URL совпадает
    if (!forceNetwork && loadChaptersCache(bookUrl)) {
        if (resumeFromShelf) {
            applyShelfResume(bookUrl);
        } else {
            _currentIndex = _chapters.empty() ? -1 : 0;
            _savedBytePos = 0;
        }
        Serial.printf("[KnigaVUh] Loaded chapters from disk cache (%u)\n", (unsigned)_chapters.size());
        return true;
    }

    // 3) Сетевая загрузка страницы книги
    char* html = nullptr;
    size_t len = 0;
    if (!fetchHtml(bookUrl, html, len)) return false;

    String newTitle  = extractTitleFromHtml(html);
    String newCover  = extractMetaTag(html, "og:image");
    String newDesc   = extractMetaTag(html, "og:description");
    String newAuthor = "";
    String newReader = "";
    std::vector<BookChapter> newChapters;

    bool ok = parsePlaylistFromHtml(html, len, newChapters, &newAuthor, &newReader, &newCover);
    bool isBlocked = (!ok || newChapters.empty()) && (strstr(html, "book_blocked") != nullptr);
    free(html);

    if (ok && !newChapters.empty()) {
        // Сбрасываем и атомарно заменяем все метаданные новой книгой
        _bookUrl         = bookUrl;
        _bookTitle       = newTitle;
        _bookAuthor      = newAuthor;
        _bookReader      = newReader;
        _bookCoverUrl    = newCover;
        _bookDescription = newDesc;
        _chapters        = std::move(newChapters);
        _currentIndex    = 0;
        _savedBytePos    = 0;

        if (resumeFromShelf) applyShelfResume(bookUrl);
        upsertCurrentBookToShelf(_savedBytePos);
        saveChaptersCache();
        return true;
    }

    _lastError = isBlocked ? "Ограничено правообладателем" : "Не найдены главы на странице";
    return false;
}

bool KnigaVUhSource::parsePlaylistFromHtml(const char* html, size_t len,
                                           std::vector<BookChapter>& outChapters,
                                           String* outAuthor,
                                           String* outReader,
                                           String* outCover) {
    outChapters.clear();
    const char* htmlEnd = html + len;

    // Ищем начало инициализации плеера: BookPlayer(ID, [ ... ])
    const char* bp = strstr(html, "BookPlayer(");
    const char* arrStart = nullptr;
    const char* arrEnd = htmlEnd;
    if (bp && bp < htmlEnd) {
        arrStart = strchr(bp, '[');
        if (arrStart && arrStart < htmlEnd) {
            // Находим соответствующую закрывающую ']' с учётом вложенных строк и скобок
            int depth = 0;
            bool inStr = false;
            bool esc = false;
            for (const char* p = arrStart; p < htmlEnd; ++p) {
                char c = *p;
                if (inStr) {
                    if (esc) esc = false;
                    else if (c == '\\') esc = true;
                    else if (c == '"') inStr = false;
                } else {
                    if (c == '"') inStr = true;
                    else if (c == '[') depth++;
                    else if (c == ']') {
                        depth--;
                        if (depth == 0) { arrEnd = p + 1; break; }
                    }
                }
            }
        }
    }

    const char* scanStart = (arrStart && arrStart < htmlEnd) ? arrStart : html;
    const char* scanEnd   = (arrStart && arrEnd <= htmlEnd)  ? arrEnd   : htmlEnd;

    // Извлекаем метаданные (обложка, автор, чтец) из блока player_data внутри плейлиста
    const char* pd = strstr(scanStart, "\"player_data\"");
    if (pd && pd < scanEnd) {
        const char* pdEnd = min(pd + 2048, scanEnd);
        if (outCover && outCover->isEmpty()) {
            String cv;
            if (extractJsonStringField(pd, pdEnd, "cover", cv) && cv.startsWith("http")) {
                *outCover = cv;
            }
        }
        if (outAuthor && outAuthor->isEmpty()) {
            String av;
            if (extractJsonStringField(pd, pdEnd, "authors", av)) {
                av = decodeHtmlEntities(av);
                av.trim();
                *outAuthor = av;
            }
        }
        if (outReader && outReader->isEmpty()) {
            String rv;
            if (extractJsonStringField(pd, pdEnd, "readers", rv)) {
                rv = decodeHtmlEntities(rv);
                rv.trim();
                *outReader = rv;
            }
        }
    }

    // Обходим объекты глав верхнего уровня { ... } внутри массива BookPlayer
    const char* cur = scanStart;
    int index = 0;
    while (cur < scanEnd && outChapters.size() < BOOK_MAX_CHAPTERS) {
        // Ищем начало очередного объекта главы '{'
        const char* objStart = strchr(cur, '{');
        if (!objStart || objStart >= scanEnd) break;

        // Находим парную '}' объекта главы (учитывая вложенные {} и строки)
        int depth = 0;
        bool inStr = false;
        bool esc = false;
        const char* objEnd = nullptr;
        for (const char* p = objStart; p < scanEnd; ++p) {
            char c = *p;
            if (inStr) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') depth++;
                else if (c == '}') {
                    depth--;
                    if (depth == 0) { objEnd = p + 1; break; }
                }
            }
        }
        if (!objEnd) break;

        String chUrl;
        if (extractJsonStringField(objStart, objEnd, "url", chUrl) && chUrl.startsWith("http")) {
            // Название главы может идти ДО "url" (формат knigavuhe: {"id":...,"title":"...","url":"...","player_data":{...}})
            // Ограничиваем поиск "title" до "player_data", чтобы не зацепить название книги вместо названия главы.
            const char* pdInObj = strstr(objStart, "\"player_data\"");
            const char* titleSearchEnd = (pdInObj && pdInObj < objEnd) ? pdInObj : objEnd;

            String chTitle;
            if (extractJsonStringField(objStart, titleSearchEnd, "title", chTitle)) {
                chTitle = decodeHtmlEntities(chTitle);
                chTitle.trim();
            }
            if (chTitle.isEmpty()) chTitle = "Глава " + String(index + 1);

            uint32_t chDuration = 0;
            extractJsonUintField(objStart, objEnd, "duration", chDuration);

            BookChapter ch;
            ch.url      = chUrl;
            ch.title    = chTitle;
            ch.duration = chDuration;
            outChapters.push_back(std::move(ch));
            index++;
        }

        cur = objEnd;
    }

    Serial.printf("[KnigaVUh] Parsed %u chapters\n", (unsigned)outChapters.size());
    if (!outChapters.empty()) {
        Serial.printf("[KnigaVUh] first chapter: %s\n  url=%s\n",
                      outChapters[0].title.c_str(), outChapters[0].url.c_str());
    }
    return !outChapters.empty();
}

bool KnigaVUhSource::getCachedChaptersList(const String& bookUrl,
                                           std::vector<BookChapter>& outChapters,
                                           String& outTitle) const {
    outChapters.clear();
    outTitle = "";

    // 1) RAM кэш
    if (_bookUrl == bookUrl && !_chapters.empty()) {
        outChapters = _chapters;
        outTitle = _bookTitle;
        return true;
    }

    // 2) Дисковый кэш (/bookcache.txt)
    if (!LittleFS.exists(BOOKCACHE_PATH)) return false;
    File f = LittleFS.open(BOOKCACHE_PATH, "r");
    if (!f) return false;

    String header = f.readStringUntil('\n');
    header.trim();
    int p1 = header.indexOf('\t');
    if (p1 < 0) { f.close(); return false; }
    String cTitle = header.substring(0, p1);
    int p2 = header.indexOf('\t', p1 + 1);
    String cUrl = (p2 < 0) ? header.substring(p1 + 1) : header.substring(p1 + 1, p2);
    if (cUrl != bookUrl) { f.close(); return false; }

    outTitle = cTitle;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        int t1 = line.indexOf('\t'); if (t1 < 0) continue;
        String t = line.substring(0, t1);
        int t2 = line.indexOf('\t', t1 + 1); if (t2 < 0) continue;
        String u = line.substring(t1 + 1, t2);
        uint32_t d = (uint32_t)line.substring(t2 + 1).toInt();
        BookChapter ch;
        ch.title = t; ch.url = u; ch.duration = d;
        outChapters.push_back(std::move(ch));
    }
    f.close();
    return !outChapters.empty();
}

bool KnigaVUhSource::fetchChaptersList(const String& bookUrl,
                                       std::vector<BookChapter>& outChapters,
                                       String& outTitle) {
    if (getCachedChaptersList(bookUrl, outChapters, outTitle)) return true;

    char* html = nullptr;
    size_t len = 0;
    if (!fetchHtml(bookUrl, html, len)) return false;

    outTitle = extractTitleFromHtml(html);
    bool ok = parsePlaylistFromHtml(html, len, outChapters);
    free(html);
    return ok && !outChapters.empty();
}

String KnigaVUhSource::extractTitleFromHtml(const char* html) {
    const char* h1Start = strstr(html, "<h1");
    if (!h1Start) return "Аудиокнига";
    const char* tagClose = strchr(h1Start, '>');
    const char* h1End = tagClose ? strstr(tagClose, "</h1>") : nullptr;
    if (!tagClose || !h1End) return "Аудиокнига";

    String title(tagClose + 1, h1End - (tagClose + 1));
    int lt;
    while ((lt = title.indexOf('<')) != -1) {
        int gt = title.indexOf('>', lt);
        if (gt == -1) break;
        title.remove(lt, gt - lt + 1);
    }
    title = decodeHtmlEntities(title);
    title.trim();
    return title.length() > 0 ? title : "Аудиокнига";
}

String KnigaVUhSource::extractMetaTag(const char* html, const char* propName) {
    String needle = String("property=\"") + propName + "\"";
    const char* propPos = strstr(html, needle.c_str());
    if (!propPos) return "";
    const char* contentPos = strstr(propPos, "content=\"");
    if (!contentPos) return "";
    contentPos += 9;
    const char* contentEnd = strchr(contentPos, '"');
    if (!contentEnd) return "";
    String val(contentPos, contentEnd - contentPos);
    val = decodeHtmlEntities(val);
    val.trim();
    return val;
}

const BookChapter* KnigaVUhSource::getCurrentChapter() const {
    return getChapter((size_t)_currentIndex);
}

const BookChapter* KnigaVUhSource::getChapter(size_t index) const {
    if (_currentIndex < 0 && index == (size_t)-1) return nullptr;
    if (index >= _chapters.size()) return nullptr;
    return &_chapters[index];
}

bool KnigaVUhSource::setChapter(size_t index) {
    if (index >= _chapters.size()) return false;
    _currentIndex = (int)index;
    _savedBytePos = 0;
    return true;
}

bool KnigaVUhSource::nextChapter() {
    if (_currentIndex + 1 >= (int)_chapters.size()) return false;
    _currentIndex++;
    _savedBytePos = 0;
    return true;
}

bool KnigaVUhSource::prevChapter() {
    if (_currentIndex <= 0) return false;
    _currentIndex--;
    _savedBytePos = 0;
    return true;
}

void KnigaVUhSource::saveProgress(uint32_t bytePos) {
    if (_bookUrl.isEmpty() || _currentIndex < 0) return;
    _savedBytePos = bytePos;
    upsertCurrentBookToShelf(bytePos);
}

bool KnigaVUhSource::resumeLastBook() {
    if (_bookshelf.empty()) return false;
    return loadBook(_bookshelf[0].url, true);
}

void KnigaVUhSource::upsertCurrentBookToShelf(uint32_t bytePos) {
    if (_bookUrl.isEmpty()) return;
    for (auto it = _bookshelf.begin(); it != _bookshelf.end(); ++it) {
        if (it->url == _bookUrl) { _bookshelf.erase(it); break; }
    }
    BookshelfEntry entry;
    entry.title         = _bookTitle;
    entry.author        = _bookAuthor;
    entry.url           = _bookUrl;
    entry.coverUrl      = _bookCoverUrl;
    entry.chapterIndex  = max(0, _currentIndex);
    entry.totalChapters = (int)_chapters.size();
    entry.bytePos       = bytePos;
    _bookshelf.insert(_bookshelf.begin(), entry);
    if (_bookshelf.size() > MAX_BOOKSHELF_ITEMS) _bookshelf.resize(MAX_BOOKSHELF_ITEMS);
    saveBookshelfToFS();
}

void KnigaVUhSource::addCurrentToShelf() {
    if (_bookUrl.isEmpty()) return;
    for (const auto& e : _bookshelf) {
        if (e.url == _bookUrl) return;
    }
    upsertCurrentBookToShelf(_savedBytePos);
}

bool KnigaVUhSource::removeFromShelf(const String& url) {
    for (auto it = _bookshelf.begin(); it != _bookshelf.end(); ++it) {
        if (it->url == url) {
            _bookshelf.erase(it);
            saveBookshelfToFS();
            return true;
        }
    }
    return false;
}

void KnigaVUhSource::loadBookshelfFromFS() {
    _bookshelf.clear();
    if (!LittleFS.exists(BOOKSHELF_PATH)) return;

    File f = LittleFS.open(BOOKSHELF_PATH, "r");
    if (!f) return;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        BookshelfEntry e;
        int p1 = line.indexOf('\t'); if (p1 < 0) continue;
        e.title = line.substring(0, p1);
        int p2 = line.indexOf('\t', p1 + 1); if (p2 < 0) continue;
        e.url = line.substring(p1 + 1, p2);
        int p3 = line.indexOf('\t', p2 + 1); if (p3 < 0) continue;
        e.chapterIndex = line.substring(p2 + 1, p3).toInt();
        int p4 = line.indexOf('\t', p3 + 1); if (p4 < 0) continue;
        e.totalChapters = line.substring(p3 + 1, p4).toInt();
        int p5 = line.indexOf('\t', p4 + 1);
        if (p5 < 0) {
            e.bytePos = (uint32_t)strtoul(line.substring(p4 + 1).c_str(), nullptr, 10);
        } else {
            e.bytePos = (uint32_t)strtoul(line.substring(p4 + 1, p5).c_str(), nullptr, 10);
            int p6 = line.indexOf('\t', p5 + 1);
            if (p6 < 0) {
                e.author = line.substring(p5 + 1);
            } else {
                e.author   = line.substring(p5 + 1, p6);
                e.coverUrl = line.substring(p6 + 1);
            }
        }
        if (!e.url.isEmpty()) _bookshelf.push_back(std::move(e));
    }
    f.close();
}

void KnigaVUhSource::saveBookshelfToFS() {
    File f = LittleFS.open(BOOKSHELF_PATH, "w");
    if (!f) return;
    for (const auto& e : _bookshelf) {
        String line = sanitizeTsvField(e.title) + "\t" + sanitizeTsvField(e.url) + "\t" +
                      String(e.chapterIndex) + "\t" +
                      String(e.totalChapters) + "\t" +
                      String((unsigned long)e.bytePos) + "\t" +
                      sanitizeTsvField(e.author) + "\t" + sanitizeTsvField(e.coverUrl) + "\n";
        f.print(line);
    }
    f.close();
}

// Формат /bookcache.txt:
//   строка 1: title<TAB>url[<TAB>author<TAB>coverUrl]
//   далее:    chapterTitle<TAB>chapterUrl<TAB>duration
bool KnigaVUhSource::loadChaptersCache(const String& bookUrl) {
    if (!LittleFS.exists(BOOKCACHE_PATH)) return false;
    File f = LittleFS.open(BOOKCACHE_PATH, "r");
    if (!f) return false;

    String header = f.readStringUntil('\n');
    header.trim();
    int p1 = header.indexOf('\t');
    if (p1 < 0) { f.close(); return false; }
    String cachedTitle = header.substring(0, p1);
    int p2 = header.indexOf('\t', p1 + 1);
    String cachedUrl = (p2 < 0) ? header.substring(p1 + 1) : header.substring(p1 + 1, p2);
    if (cachedUrl != bookUrl) { f.close(); return false; }

    String cachedAuthor, cachedCover;
    if (p2 >= 0) {
        int p3 = header.indexOf('\t', p2 + 1);
        if (p3 < 0) {
            cachedAuthor = header.substring(p2 + 1);
        } else {
            cachedAuthor = header.substring(p2 + 1, p3);
            cachedCover  = header.substring(p3 + 1);
        }
    }

    std::vector<BookChapter> loaded;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        int t1 = line.indexOf('\t'); if (t1 < 0) continue;
        String t = line.substring(0, t1);
        int t2 = line.indexOf('\t', t1 + 1); if (t2 < 0) continue;
        String u = line.substring(t1 + 1, t2);
        uint32_t d = (uint32_t)line.substring(t2 + 1).toInt();
        BookChapter ch;
        ch.title = t; ch.url = u; ch.duration = d;
        loaded.push_back(std::move(ch));
    }
    f.close();
    if (loaded.empty()) return false;

    _bookUrl         = cachedUrl;
    _bookTitle       = cachedTitle;
    _bookAuthor      = cachedAuthor;
    _bookReader      = "";
    _bookCoverUrl    = cachedCover;
    _bookDescription = "";
    _chapters        = std::move(loaded);
    return true;
}

void KnigaVUhSource::saveChaptersCache() {
    if (_bookUrl.isEmpty() || _chapters.empty()) return;
    File f = LittleFS.open(BOOKCACHE_PATH, "w");
    if (!f) return;
    f.print(sanitizeTsvField(_bookTitle) + "\t" + sanitizeTsvField(_bookUrl) + "\t" +
            sanitizeTsvField(_bookAuthor) + "\t" + sanitizeTsvField(_bookCoverUrl) + "\n");
    for (const auto& ch : _chapters) {
        f.print(sanitizeTsvField(ch.title) + "\t" + sanitizeTsvField(ch.url) + "\t" + String(ch.duration) + "\n");
    }
    f.close();
}

String KnigaVUhSource::decodeHtmlEntities(const String& src) {
    String s = src;
    s.replace("&amp;", "&");
    s.replace("&quot;", "\"");
    s.replace("&#039;", "'");
    s.replace("&apos;", "'");
    s.replace("&lt;", "<");
    s.replace("&gt;", ">");
    s.replace("&nbsp;", " ");
    s.replace("&laquo;", "«");
    s.replace("&raquo;", "»");
    s.replace("&mdash;", "—");
    s.replace("&ndash;", "–");
    s.replace("&hellip;", "…");
    return s;
}

static String urlEncodeUtf8(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = (uint8_t)s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

static String extractBetweenPtr(const char* start, const char* end, const char* openTag, const char* closeTag) {
    const char* p = strstr(start, openTag);
    if (!p || p >= end) return "";
    p += strlen(openTag);
    const char* q = strstr(p, closeTag);
    if (!q || q > end) return "";
    String out;
    out.reserve((size_t)(q - p));
    while (p < q) out += *p++;
    out.trim();
    return out;
}

bool KnigaVUhSource::searchBooks(const String& query,
                                 std::vector<BookSearchItem>& outItems,
                                 size_t maxResults) {
    outItems.clear();
    String q = query;
    q.trim();
    if (q.length() < 2) {
        _lastError = "Слишком короткий запрос";
        return false;
    }
    if (ESP.getFreeHeap() < 46000) {
        _lastError = "Мало DRAM — поставьте паузу на время поиска";
        return false;
    }
    String url = String(BASE_URL) + "/search/?q=" + urlEncodeUtf8(q);
    char* html = nullptr;
    size_t htmlLen = 0;
    if (!fetchHtml(url, html, htmlLen) || !html || htmlLen == 0) {
        if (html) free(html);
        if (_lastError.length() == 0) _lastError = "Не удалось загрузить поиск knigavuhe.org";
        return false;
    }

    const char* cur = html;
    const char* htmlEnd = html + htmlLen;
    while (cur < htmlEnd && outItems.size() < maxResults) {
        const char* itemStart = strstr(cur, "<div class=\"bookitem\"");
        if (!itemStart || itemStart >= htmlEnd) break;
        const char* nextItem = strstr(itemStart + 21, "<div class=\"bookitem\"");
        const char* itemEnd = (nextItem && nextItem < htmlEnd) ? nextItem : htmlEnd;

        BookSearchItem it;
        String relHref = extractBetweenPtr(itemStart, itemEnd, "class=\"bookitem_cover\" href=\"", "\"");
        if (relHref.length() == 0) {
            relHref = extractBetweenPtr(itemStart, itemEnd, "href=\"/book/", "\"");
            if (relHref.length() > 0) relHref = "/book/" + relHref;
        }
        if (relHref.startsWith("/book/")) {
            it.url = String(BASE_URL) + relHref;
        } else if (relHref.startsWith("http")) {
            it.url = relHref;
        }

        const char* imgTag = strstr(itemStart, "bookitem_cover_img");
        if (imgTag && imgTag < itemEnd) {
            const char* imgEnd = strchr(imgTag, '>');
            if (!imgEnd || imgEnd > itemEnd) imgEnd = itemEnd;
            it.coverUrl = extractBetweenPtr(imgTag, imgEnd, "src=\"", "\"");
            it.title = decodeHtmlEntities(extractBetweenPtr(imgTag, imgEnd, "alt=\"", "\""));
        }

        const char* authPos = strstr(itemStart, "href=\"/author/");
        if (authPos && authPos < itemEnd) {
            const char* gt = strchr(authPos, '>');
            if (gt && gt < itemEnd) {
                const char* closeA = strstr(gt + 1, "</a>");
                if (closeA && closeA < itemEnd) {
                    String a;
                    for (const char* p = gt + 1; p < closeA; ++p) a += *p;
                    a.trim();
                    it.author = decodeHtmlEntities(a);
                }
            }
        }

        const char* rdrPos = strstr(itemStart, "href=\"/reader/");
        if (rdrPos && rdrPos < itemEnd) {
            const char* gt = strchr(rdrPos, '>');
            if (gt && gt < itemEnd) {
                const char* closeA = strstr(gt + 1, "</a>");
                if (closeA && closeA < itemEnd) {
                    String r;
                    for (const char* p = gt + 1; p < closeA; ++p) r += *p;
                    r.trim();
                    it.reader = decodeHtmlEntities(r);
                }
            }
        }

        it.duration = decodeHtmlEntities(extractBetweenPtr(itemStart, itemEnd, "bookitem_meta_time\">", "</span>"));

        if (it.url.length() > 0 && it.title.length() > 0) {
            outItems.push_back(std::move(it));
        }
        cur = itemEnd;
    }

    free(html);
    _lastError = "";
    return true;
}
