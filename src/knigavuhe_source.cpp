#include "../knigavuhe_source.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>

static constexpr GenreItem GENRE_LIST[] = {
    { "Популярное",             "__popular__" },
    { "Новинки",                "__new__" },
    { "Фантастика и фэнтези",   "fantastika" },
    { "Детективы и триллеры",   "detektivy-trillery" },
    { "Приключения и боевики",  "prikljuchenija" },
    { "Классика",               "klassika" },
    { "Ужасы и мистика",        "uzhasy-mistika" },
    { "История",                "istorija" },
    { "Романы и проза",         "romany-proza" },
    { "Биографии и мемуары",    "biografii-memuary" },
    { "Аудиоспектакли",         "audiospektakli" },
    { "Детские книги и сказки", "skazki" },
    { "Психология и развитие",  "psihologija" },
    { "Юмор и сатира",          "jumor" }
};

bool KnigaVUhSource::begin() {
    if (!LittleFS.begin(true)) {
        Serial.println("[KnigaVUh] LittleFS mount failed");
        return false;
    }
    loadBookshelfFromFS();
    return true;
}

const GenreItem* KnigaVUhSource::getGenres(size_t& outCount) {
    outCount = sizeof(GENRE_LIST) / sizeof(GENRE_LIST[0]);
    return GENRE_LIST;
}

bool KnigaVUhSource::fetchHtml(const String& url, char*& outBuf, size_t& outLen) {
    outBuf = nullptr;
    outLen = 0;

    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(USER_AGENT);
    http.setTimeout(15000);

    if (!http.begin(client, url)) {
        Serial.println("[KnigaVUh] HTTP begin failed");
        return false;
    }

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[KnigaVUh] HTTP error: %d (%s)\n", code, url.c_str());
        http.end();
        return false;
    }

    int contentLen = http.getSize();
    const size_t maxBufSize = psramFound() ? (350 * 1024) : (110 * 1024);
    size_t allocSize = (contentLen > 0 && (size_t)contentLen < maxBufSize) ? (contentLen + 1) : maxBufSize;

    char* buf = psramFound() ? (char*)ps_malloc(allocSize) : (char*)malloc(allocSize);
    if (!buf) {
        Serial.println("[KnigaVUh] Out of memory for HTML buffer");
        http.end();
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    size_t totalRead = 0;
    unsigned long lastDataTime = millis();

    while (http.connected() && totalRead < allocSize - 1) {
        size_t avail = stream->available();
        if (avail > 0) {
            size_t toRead = min(avail, allocSize - 1 - totalRead);
            int bytesRead = stream->readBytes(buf + totalRead, toRead);
            totalRead += bytesRead;
            lastDataTime = millis();
        } else {
            if (contentLen > 0 && totalRead >= (size_t)contentLen) break;
            if (millis() - lastDataTime > 4000) break;
            delay(5);
        }
    }

    buf[totalRead] = '\0';
    http.end(); // Освобождаем TLS-буферы до запуска аудио

    if (totalRead == 0) {
        free(buf);
        return false;
    }

    outBuf = buf;
    outLen = totalRead;
    return true;
}

bool KnigaVUhSource::loadGenre(const char* genreSlug,
                               std::vector<BookSearchItem>& results,
                               uint16_t page,
                               bool onlyPopular,
                               size_t maxResults) {
    String url = String(BASE_URL);
    if (strcmp(genreSlug, "__popular__") == 0) {
        url += "/popular/";
    } else if (strcmp(genreSlug, "__new__") == 0) {
        url += "/new/";
    } else {
        url += "/genre/";
        url += genreSlug;
        url += "/";
        if (onlyPopular) url += "popular/";
    }
    if (page > 1) url += String(page) + "/";
    return loadBookListByUrl(url, results, maxResults);
}

bool KnigaVUhSource::loadBookListByUrl(const String& listUrl,
                                       std::vector<BookSearchItem>& results,
                                       size_t maxResults) {
    results.clear();
    char* html = nullptr;
    size_t len = 0;
    if (!fetchHtml(listUrl, html, len)) return false;
    bool ok = parseBookListFromHtml(html, results, maxResults);
    free(html);
    return ok;
}

bool KnigaVUhSource::searchBooks(const String& query,
                                 std::vector<BookSearchItem>& results,
                                 size_t maxResults) {
    String url = String(BASE_URL) + "/search/?q=" + urlEncode(query);
    return loadBookListByUrl(url, results, maxResults);
}

bool KnigaVUhSource::parseBookListFromHtml(const char* html,
                                           std::vector<BookSearchItem>& results,
                                           size_t maxResults) {
    const char* cursor = html;
    const char* htmlEnd = html + strlen(html);

    while (results.size() < maxResults) {
        // Ищем карточку книги
        const char* itemStart = strstr(cursor, "class=\"bookitem\"");
        if (!itemStart || itemStart >= htmlEnd) break;

        // Ищем ссылку с названием книги (class="bookitem_name")
        const char* nameAnchor = strstr(itemStart, "class=\"bookitem_name\"");
        if (!nameAnchor || nameAnchor >= htmlEnd) { cursor = itemStart + 1; continue; }

        // Ищем href="/book/..." в этой ссылке (назад от nameAnchor)
        const char* hrefPos = nullptr;
        const char* scan = nameAnchor;
        while (scan > itemStart) {
            scan--;
            if (strncmp(scan, "href=\"/book/", 12) == 0) { hrefPos = scan; break; }
        }
        if (!hrefPos) { cursor = itemStart + 1; continue; }

        hrefPos += 6; // после href="
        const char* hrefEnd = strchr(hrefPos, '"');
        if (!hrefEnd) { cursor = itemStart + 1; continue; }

        String path(hrefPos, hrefEnd - hrefPos);
        String fullUrl = String(BASE_URL) + path;

        // Название книги: текст между > и </a> у nameAnchor
        const char* nameTagClose = strchr(nameAnchor, '>');
        const char* nameAClose = nameTagClose ? strstr(nameTagClose, "</a>") : nullptr;
        String title = "Книга";
        if (nameTagClose && nameAClose && nameAClose < nameTagClose + 400) {
            title = String(nameTagClose + 1, nameAClose - (nameTagClose + 1));
            int lt;
            while ((lt = title.indexOf('<')) != -1) {
                int gt = title.indexOf('>', lt);
                if (gt == -1) break;
                title.remove(lt, gt - lt + 1);
            }
            title = decodeHtmlEntities(title);
            title.trim();
        }

        // Автор: <span class="bookitem_author"> ... <a href="/author/...">Имя</a>
        String author = "";
        const char* authorSpan = strstr(itemStart, "bookitem_author");
        if (authorSpan && authorSpan < htmlEnd) {
            const char* authorAnchor = strstr(authorSpan, "href=\"/author/");
            if (authorAnchor && authorAnchor < htmlEnd) {
                authorAnchor += 15; // после href="/author/
                const char* authorHrefEnd = strchr(authorAnchor, '"');
                const char* authorTagClose = authorHrefEnd ? strchr(authorHrefEnd, '>') : nullptr;
                const char* authorAClose = authorTagClose ? strstr(authorTagClose, "</a>") : nullptr;
                if (authorTagClose && authorAClose) {
                    author = String(authorTagClose + 1, authorAClose - (authorTagClose + 1));
                    author = decodeHtmlEntities(author);
                    author.trim();
                }
            }
        }

        // Обложка: <img class="bookitem_cover_img" src="...">
        String coverUrl = "";
        const char* coverImg = strstr(itemStart, "bookitem_cover_img");
        if (coverImg && coverImg < htmlEnd) {
            const char* srcPos = strstr(coverImg, "src=\"");
            if (srcPos && srcPos < htmlEnd) {
                srcPos += 5; // после src="
                const char* srcEnd = strchr(srcPos, '"');
                if (srcEnd && srcEnd < htmlEnd) {
                    coverUrl = String(srcPos, srcEnd - srcPos);
                    coverUrl = decodeHtmlEntities(coverUrl);
                }
            }
        }

        // Аннотация: <div class="bookitem_about">...</div>
        String about = "";
        const char* aboutDiv = strstr(itemStart, "bookitem_about");
        if (aboutDiv && aboutDiv < htmlEnd) {
            const char* aboutOpen = strchr(aboutDiv, '>');
            const char* aboutClose = aboutOpen ? strstr(aboutOpen, "</div>") : nullptr;
            if (aboutOpen && aboutClose && aboutClose < aboutOpen + 1200) {
                about = String(aboutOpen + 1, aboutClose - (aboutOpen + 1));
                int lt;
                while ((lt = about.indexOf('<')) != -1) {
                    int gt = about.indexOf('>', lt);
                    if (gt == -1) break;
                    about.remove(lt, gt - lt + 1);
                }
                about = decodeHtmlEntities(about);
                about.trim();
            }
        }

        if (title.length() > 1) {
            bool duplicate = false;
            for (const auto& item : results) {
                if (item.url == fullUrl) { duplicate = true; break; }
            }
            if (!duplicate) {
                BookSearchItem bi;
                bi.title = title;
                bi.author = author;
                bi.url = fullUrl;
                bi.coverUrl = coverUrl;
                bi.about = about;
                results.push_back(bi);
            }
        }

        cursor = itemStart + 1;
    }

    return !results.empty();
}

bool KnigaVUhSource::loadBook(const String& bookUrl, bool resumeFromShelf) {
    // Кэш в RAM: если книга уже загружена — не грузим HTML заново.
    if (_bookUrl == bookUrl && !_chapters.empty()) {
        if (resumeFromShelf) {
            _currentIndex = 0;
            _savedBytePos = 0;
            for (const auto& entry : _bookshelf) {
                if (entry.url == bookUrl) {
                    if (entry.chapterIndex >= 0 && entry.chapterIndex < (int)_chapters.size()) {
                        _currentIndex = entry.chapterIndex;
                        _savedBytePos = entry.bytePos;
                    }
                    break;
                }
            }
        }
        Serial.printf("[KnigaVUh] Using cached chapters (%u)\n", (unsigned)_chapters.size());
        return true;
    }

    // Дисковый кэш: пробуем загрузить список глав с LittleFS без сети.
    if (loadChaptersCache(bookUrl)) {
        if (resumeFromShelf) {
            for (const auto& entry : _bookshelf) {
                if (entry.url == bookUrl) {
                    if (entry.chapterIndex >= 0 && entry.chapterIndex < (int)_chapters.size()) {
                        _currentIndex = entry.chapterIndex;
                        _savedBytePos = entry.bytePos;
                    }
                    break;
                }
            }
        }
        Serial.printf("[KnigaVUh] Loaded chapters from disk cache (%u)\n", (unsigned)_chapters.size());
        return true;
    }

    char* html = nullptr;
    size_t len = 0;
    if (!fetchHtml(bookUrl, html, len)) return false;

    _bookUrl = bookUrl;
    _bookTitle = extractTitleFromHtml(html);
    _bookCoverUrl = extractMetaTag(html, "og:image");
    _bookDescription = extractMetaTag(html, "og:description");
    bool ok = parsePlaylistFromHtml(html, len);
    free(html);

    if (ok && !_chapters.empty()) {
        _currentIndex = 0;
        _savedBytePos = 0;
        if (resumeFromShelf) {
            for (const auto& entry : _bookshelf) {
                if (entry.url == bookUrl) {
                    if (entry.chapterIndex >= 0 && entry.chapterIndex < (int)_chapters.size()) {
                        _currentIndex = entry.chapterIndex;
                        _savedBytePos = entry.bytePos;
                    }
                    break;
                }
            }
        }
        upsertCurrentBookToShelf(_savedBytePos);
        saveChaptersCache(); // сохранить список глав на диск
        return true;
    }

    _currentIndex = -1;
    _savedBytePos = 0;
    return false;
}

// Ручной парсер JSON-массива глав: [{"url":"...","title":"...","duration":N}, ...]
// Работает без ArduinoJson — ищет объекты по маркеру "url":"http...".

// Декодирует JSON-экранирование: \/ -> /, \uXXXX -> UTF-8, \" -> ", \\ -> \.
static String jsonUnescape(const String& s) {
    String out;
    out.reserve(s.length());
    for (size_t i = 0; i < s.length(); ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.length()) {
            char n = s[i + 1];
            if (n == '/') { out += '/'; i++; continue; }
            if (n == '"') { out += '"'; i++; continue; }
            if (n == '\\') { out += '\\'; i++; continue; }
            if (n == 'n') { out += '\n'; i++; continue; }
            if (n == 't') { out += '\t'; i++; continue; }
            if (n == 'u' && i + 5 < s.length()) {
                // \uXXXX -> UTF-8
                String hex = s.substring(i + 2, i + 6);
                long cp = strtol(hex.c_str(), nullptr, 16);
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

bool KnigaVUhSource::parsePlaylistFromHtml(const char* html, size_t len) {
    _chapters.clear();

    // Обложка книги и автор берутся из player_data первой главы:
    // "player_data":{"title":"...","cover":"https://.../covers/...jpg","authors":"...",...}
    if (_bookCoverUrl.isEmpty()) {
        const char* pdCover = strstr(html, "\"cover\":\"http");
        if (pdCover) {
            const char* cv = pdCover + 9; // после "cover":"
            const char* cvEnd = strchr(cv, '"');
            if (cvEnd) {
                _bookCoverUrl = jsonUnescape(String(cv, cvEnd - cv));
            }
        }
    }
    if (_bookAuthor.isEmpty()) {
        const char* pdAuthor = strstr(html, "\"authors\":\"");
        if (pdAuthor) {
            const char* av = pdAuthor + 11; // после "authors":"
            const char* avEnd = strchr(av, '"');
            if (avEnd) {
                _bookAuthor = jsonUnescape(String(av, avEnd - av));
                _bookAuthor = decodeHtmlEntities(_bookAuthor);
                _bookAuthor.trim();
            }
        }
    }
    if (_bookReader.isEmpty()) {
        const char* pdReader = strstr(html, "\"readers\":\"");
        if (pdReader) {
            const char* rv = pdReader + 11; // после "readers":"
            const char* rvEnd = strchr(rv, '"');
            if (rvEnd) {
                _bookReader = jsonUnescape(String(rv, rvEnd - rv));
                _bookReader = decodeHtmlEntities(_bookReader);
                _bookReader.trim();
            }
        }
    }

    const char* cursor = html;
    const char* htmlEnd = html + len;
    int index = 0;

    while (cursor < htmlEnd) {
        const char* urlPos = strstr(cursor, "\"url\":\"http");
        if (!urlPos || urlPos >= htmlEnd) break;
        const char* urlVal = urlPos + 7; // после "url":"
        const char* urlEnd = strchr(urlVal, '"');
        if (!urlEnd || urlEnd >= htmlEnd) break;

        String chUrl(urlVal, urlEnd - urlVal);
        chUrl = jsonUnescape(chUrl);

        // Ищем title (опционально) и duration в пределах ~512 байт после url
        String chTitle = "Глава " + String(index + 1);
        uint32_t chDuration = 0;
        const char* probeEnd = min(urlEnd + 512, htmlEnd);
        const char* titlePos = strstr(urlEnd, "\"title\":\"");
        if (titlePos && titlePos < probeEnd) {
            const char* titleVal = titlePos + 9;
            const char* titleEnd = strchr(titleVal, '"');
            if (titleEnd && titleEnd < probeEnd) {
                String raw(titleVal, titleEnd - titleVal);
                raw = jsonUnescape(raw);
                raw = decodeHtmlEntities(raw);
                raw.trim();
                if (raw.length() > 0) chTitle = raw;
            }
        }
        const char* durPos = strstr(urlEnd, "\"duration\":");
        if (durPos && durPos < probeEnd) {
            chDuration = (uint32_t)atol(durPos + 11);
        }

        BookChapter ch;
        ch.url = chUrl;
        ch.title = chTitle;
        ch.duration = chDuration;
        _chapters.push_back(ch);
        index++;

        cursor = urlEnd + 1;
        if (_chapters.size() >= 300) break;
    }

    Serial.printf("[KnigaVUh] Loaded %u chapters\n", (unsigned)_chapters.size());
    if (!_chapters.empty()) {
        Serial.printf("[KnigaVUh] first chapter url: %s\n", _chapters[0].url.c_str());
    }
    return !_chapters.empty();
}

// Загрузить список глав книги по URL без изменения текущего состояния плеера.
bool KnigaVUhSource::fetchChaptersList(const String& bookUrl,
                                       std::vector<BookChapter>& outChapters,
                                       String& outTitle) {
    outChapters.clear();
    outTitle = "";

    // 1) Если эта книга уже загружена в RAM — используем её главы.
    if (_bookUrl == bookUrl && !_chapters.empty()) {
        outChapters = _chapters;
        outTitle = _bookTitle;
        return true;
    }

    // 2) Дисковый кэш глав — если совпадает URL.
    if (LittleFS.exists("/bookcache.txt")) {
        File f = LittleFS.open("/bookcache.txt", "r");
        if (f) {
            String header = f.readStringUntil('\n');
            header.trim();
            int htab = header.indexOf('\t');
            if (htab >= 0) {
                String cTitle = header.substring(0, htab);
                String cUrl = header.substring(htab + 1);
                if (cUrl == bookUrl) {
                    outTitle = cTitle;
                    while (f.available()) {
                        String line = f.readStringUntil('\n');
                        line.trim();
                        if (line.length() == 0) continue;
                        int p1 = line.indexOf('\t'); if (p1 < 0) continue;
                        String t = line.substring(0, p1);
                        int p2 = line.indexOf('\t', p1 + 1); if (p2 < 0) continue;
                        String u = line.substring(p1 + 1, p2);
                        uint32_t d = (uint32_t)line.substring(p2 + 1).toInt();
                        BookChapter ch;
                        ch.title = t; ch.url = u; ch.duration = d;
                        outChapters.push_back(ch);
                    }
                    f.close();
                    if (!outChapters.empty()) return true;
                } else {
                    f.close();
                }
            } else {
                f.close();
            }
        }
    }

    // 3) Скачиваем страницу книги и парсим плейлист во временный вектор.
    char* html = nullptr;
    size_t len = 0;
    if (!fetchHtml(bookUrl, html, len)) return false;

    outTitle = extractTitleFromHtml(html);

    const char* cursor = html;
    const char* htmlEnd = html + len;
    int index = 0;
    while (cursor < htmlEnd) {
        const char* urlPos = strstr(cursor, "\"url\":\"http");
        if (!urlPos || urlPos >= htmlEnd) break;
        const char* urlVal = urlPos + 7;
        const char* urlEnd = strchr(urlVal, '"');
        if (!urlEnd || urlEnd >= htmlEnd) break;
        String chUrl(urlVal, urlEnd - urlVal);
        chUrl = jsonUnescape(chUrl);
        String chTitle = "Глава " + String(index + 1);
        uint32_t chDuration = 0;
        const char* probeEnd = min(urlEnd + 512, htmlEnd);
        const char* titlePos = strstr(urlEnd, "\"title\":\"");
        if (titlePos && titlePos < probeEnd) {
            const char* titleVal = titlePos + 9;
            const char* titleEnd = strchr(titleVal, '"');
            if (titleEnd && titleEnd < probeEnd) {
                String raw(titleVal, titleEnd - titleVal);
                raw = jsonUnescape(raw);
                raw = decodeHtmlEntities(raw);
                raw.trim();
                if (raw.length() > 0) chTitle = raw;
            }
        }
        const char* durPos = strstr(urlEnd, "\"duration\":");
        if (durPos && durPos < probeEnd) {
            chDuration = (uint32_t)atol(durPos + 11);
        }
        BookChapter ch;
        ch.url = chUrl; ch.title = chTitle; ch.duration = chDuration;
        outChapters.push_back(ch);
        index++;
        cursor = urlEnd + 1;
        if (outChapters.size() >= 300) break;
    }
    free(html);
    return !outChapters.empty();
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

// Извлекает значение meta-тега вида:
//   <meta property="og:description" content="...">
//   <meta property="og:image" content="https://...jpg">
String KnigaVUhSource::extractMetaTag(const char* html, const char* propName) {
    // Собираем искомую подстроку property="<propName>"
    String needle = String("property=\"") + propName + "\"";
    const char* propPos = strstr(html, needle.c_str());
    if (!propPos) return "";
    const char* contentPos = strstr(propPos, "content=\"");
    if (!contentPos) return "";
    contentPos += 9; // после content="
    const char* contentEnd = strchr(contentPos, '"');
    if (!contentEnd) return "";
    String val(contentPos, contentEnd - contentPos);
    val = decodeHtmlEntities(val);
    val.trim();
    return val;
}

const BookChapter* KnigaVUhSource::getCurrentChapter() const {
    return getChapter(_currentIndex);
}

const BookChapter* KnigaVUhSource::getChapter(size_t index) const {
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
    entry.title = _bookTitle;
    entry.author = _bookAuthor;
    entry.url = _bookUrl;
    entry.coverUrl = _bookCoverUrl;
    entry.chapterIndex = _currentIndex;
    entry.totalChapters = (int)_chapters.size();
    entry.bytePos = bytePos;
    _bookshelf.insert(_bookshelf.begin(), entry);
    if (_bookshelf.size() > MAX_BOOKSHELF_ITEMS) _bookshelf.resize(MAX_BOOKSHELF_ITEMS);
    saveBookshelfToFS();
}

// Добавить текущую книгу на полку (используется кнопкой «на полку» из веб-UI,
// когда книга уже загружена, но прогресс ещё не сохранялся).
void KnigaVUhSource::addCurrentToShelf() {
    if (_bookUrl.isEmpty()) return;
    for (const auto& e : _bookshelf) {
        if (e.url == _bookUrl) return; // уже на полке
    }
    upsertCurrentBookToShelf(_savedBytePos);
}

// Удалить книгу с полки по URL.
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

// «Книжная полка» хранится в TAB-формате:
//   title<TAB>url<TAB>chapterIndex<TAB>totalChapters<TAB>bytePos<TAB>author<TAB>coverUrl
// (последние два поля опциональны для совместимости со старым форматом из 5 полей).
void KnigaVUhSource::loadBookshelfFromFS() {
    _bookshelf.clear();
    if (!LittleFS.exists("/bookshelf.txt")) return;

    File f = LittleFS.open("/bookshelf.txt", "r");
    if (!f) return;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        BookshelfEntry e;
        int p0 = 0;
        int p1 = line.indexOf('\t', p0); if (p1 < 0) continue;
        e.title = line.substring(p0, p1);
        int p2 = line.indexOf('\t', p1 + 1); if (p2 < 0) continue;
        e.url = line.substring(p1 + 1, p2);
        int p3 = line.indexOf('\t', p2 + 1); if (p3 < 0) continue;
        e.chapterIndex = line.substring(p2 + 1, p3).toInt();
        int p4 = line.indexOf('\t', p3 + 1); if (p4 < 0) continue;
        e.totalChapters = line.substring(p3 + 1, p4).toInt();
        int p5 = line.indexOf('\t', p4 + 1);
        if (p5 < 0) {
            e.bytePos = (uint32_t)line.substring(p4 + 1).toInt();
        } else {
            e.bytePos = (uint32_t)line.substring(p4 + 1, p5).toInt();
            int p6 = line.indexOf('\t', p5 + 1);
            if (p6 < 0) {
                e.author = line.substring(p5 + 1);
            } else {
                e.author = line.substring(p5 + 1, p6);
                e.coverUrl = line.substring(p6 + 1);
            }
        }
        if (!e.url.isEmpty()) _bookshelf.push_back(e);
    }
    f.close();
}

void KnigaVUhSource::saveBookshelfToFS() {
    File f = LittleFS.open("/bookshelf.txt", "w");
    if (!f) return;
    for (const auto& e : _bookshelf) {
        String line = e.title + "\t" + e.url + "\t" +
                      String(e.chapterIndex) + "\t" +
                      String(e.totalChapters) + "\t" +
                      String((int)e.bytePos) + "\t" +
                      e.author + "\t" + e.coverUrl + "\n";
        f.print(line);
    }
    f.close();
}

// Дисковый кэш списка глав текущей книги (/bookcache.txt).
// Формат: строка 1 = title<TAB>url; далее по строке на главу: title<TAB>url<TAB>duration
bool KnigaVUhSource::loadChaptersCache(const String& bookUrl) {
    if (!LittleFS.exists("/bookcache.txt")) return false;
    File f = LittleFS.open("/bookcache.txt", "r");
    if (!f) return false;

    String header = f.readStringUntil('\n');
    header.trim();
    int htab = header.indexOf('\t');
    if (htab < 0) { f.close(); return false; }
    String cachedTitle = header.substring(0, htab);
    String cachedUrl = header.substring(htab + 1);
    if (cachedUrl != bookUrl) { f.close(); return false; }

    _bookUrl = cachedUrl;
    _bookTitle = cachedTitle;
    _chapters.clear();
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        int p1 = line.indexOf('\t'); if (p1 < 0) continue;
        String t = line.substring(0, p1);
        int p2 = line.indexOf('\t', p1 + 1); if (p2 < 0) continue;
        String u = line.substring(p1 + 1, p2);
        uint32_t d = (uint32_t)line.substring(p2 + 1).toInt();
        BookChapter ch;
        ch.title = t;
        ch.url = u;
        ch.duration = d;
        _chapters.push_back(ch);
    }
    f.close();
    return !_chapters.empty();
}

void KnigaVUhSource::saveChaptersCache() {
    if (_bookUrl.isEmpty() || _chapters.empty()) return;
    File f = LittleFS.open("/bookcache.txt", "w");
    if (!f) return;
    f.print(_bookTitle + "\t" + _bookUrl + "\n");
    for (const auto& ch : _chapters) {
        f.print(ch.title + "\t" + ch.url + "\t" + String(ch.duration) + "\n");
    }
    f.close();
}

String KnigaVUhSource::urlEncode(const String& str) {
    String encoded;
    char hexBuf[4];
    for (size_t i = 0; i < str.length(); i++) {
        uint8_t c = (uint8_t)str[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += (char)c;
        } else if (c == ' ') {
            encoded += '+';
        } else {
            snprintf(hexBuf, sizeof(hexBuf), "%%%02X", c);
            encoded += hexBuf;
        }
    }
    return encoded;
}

String KnigaVUhSource::decodeHtmlEntities(String str) {
    str.replace("&quot;", "\"");
    str.replace("&amp;", "&");
    str.replace("&lt;", "<");
    str.replace("&gt;", ">");
    str.replace("&#039;", "'");
    str.replace("&laquo;", "«");
    str.replace("&raquo;", "»");
    str.replace("&mdash;", "—");
    str.replace("&ndash;", "–");
    str.replace("&nbsp;", " ");
    return str;
}



