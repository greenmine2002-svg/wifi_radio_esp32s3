#pragma once
// ============================================================================
// Источник аудиокниг «Книга в ухе» (knigavuhe.org) для Wi-Fi Радио.
// Адаптирован из esp32_knigavuhe_player/src/KnigaVUhSource.{h,cpp}.
// НЕ использует ArduinoJson — ручные парсеры (как yandex_music.h/mailru_cloud.h).
// ============================================================================
#include <Arduino.h>
#include <vector>

struct GenreItem {
    const char* name; // Название для экрана
    const char* slug; // Часть URL после /genre/
};

struct BookSearchItem {
    String title;
    String author;
    String url;
};

struct BookChapter {
    String title;
    String url;
    uint32_t duration; // в секундах
};

struct BookshelfEntry {
    String title;
    String url;
    int chapterIndex = 0;
    int totalChapters = 0;
    uint32_t bytePos = 0;
};

class KnigaVUhSource {
public:
    // Инициализация LittleFS и загрузка «Книжной полки»
    bool begin();

    // Список основных жанров для меню
    static const GenreItem* getGenres(size_t& outCount);

    // Загрузка книг выбранного жанра (page >= 1)
    bool loadGenre(const char* genreSlug,
                   std::vector<BookSearchItem>& results,
                   uint16_t page = 1,
                   bool onlyPopular = true,
                   size_t maxResults = 20);

    // Загрузка любого раздела списков (/popular/, /new/ и т.д.)
    bool loadBookListByUrl(const String& listUrl,
                           std::vector<BookSearchItem>& results,
                           size_t maxResults = 20);

    // Поиск книг по названию или автору
    bool searchBooks(const String& query,
                     std::vector<BookSearchItem>& results,
                     size_t maxResults = 15);

    // Загрузка страницы книги и извлечение глав (MP3 URL)
    bool loadBook(const String& bookUrl, bool resumeFromShelf = true);

    // Навигация по главам
    bool hasChapters() const { return !_chapters.empty(); }
    size_t getChapterCount() const { return _chapters.size(); }
    int getCurrentIndex() const { return _currentIndex; }
    const BookChapter* getCurrentChapter() const;
    const BookChapter* getChapter(size_t index) const;
    const String& getBookTitle() const { return _bookTitle; }
    const String& getBookUrl() const { return _bookUrl; }
    uint32_t getSavedBytePos() const { return _savedBytePos; }

    bool setChapter(size_t index);
    bool nextChapter();
    bool prevChapter();

    // Работа с «Книжной полкой» (/bookshelf.json в LittleFS)
    const std::vector<BookshelfEntry>& getBookshelf() const { return _bookshelf; }
    void saveProgress(uint32_t bytePos);
    bool resumeLastBook();

private:
    String _bookTitle;
    String _bookUrl;
    std::vector<BookChapter> _chapters;
    int _currentIndex = -1;
    uint32_t _savedBytePos = 0;

    std::vector<BookshelfEntry> _bookshelf;
    static constexpr size_t MAX_BOOKSHELF_ITEMS = 12;
    static constexpr const char* BOOKSHELF_PATH = "/bookshelf.json";

    static constexpr const char* BASE_URL = "https://knigavuhe.org";
    static constexpr const char* USER_AGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36";

    bool fetchHtml(const String& url, char*& outBuf, size_t& outLen);
    bool parseBookListFromHtml(const char* html, std::vector<BookSearchItem>& results, size_t maxResults);
    bool parsePlaylistFromHtml(const char* html, size_t len);
    String extractTitleFromHtml(const char* html);
    String urlEncode(const String& str);
    String decodeHtmlEntities(String str);

    void loadBookshelfFromFS();
    void saveBookshelfToFS();
    void upsertCurrentBookToShelf(uint32_t bytePos);
    bool loadChaptersCache(const String& bookUrl);
    void saveChaptersCache();
};
