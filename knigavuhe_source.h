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
    String coverUrl; // обложка карточки (bookitem_cover_img src)
    String about;    // краткая аннотация (bookitem_about)
};

struct BookChapter {
    String title;
    String url;
    uint32_t duration; // в секундах
};

struct BookshelfEntry {
    String title;
    String author;
    String url;
    String coverUrl;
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

    // Загрузить список глав книги по URL БЕЗ изменения текущего состояния плеера
    // и без остановки воспроизведения (для веб-UI). Возвращает true при успехе.
    bool fetchChaptersList(const String& bookUrl,
                           std::vector<BookChapter>& outChapters,
                           String& outTitle);

    // Навигация по главам
    bool hasChapters() const { return !_chapters.empty(); }
    size_t getChapterCount() const { return _chapters.size(); }
    int getCurrentIndex() const { return _currentIndex; }
    const BookChapter* getCurrentChapter() const;
    const BookChapter* getChapter(size_t index) const;
    const String& getBookTitle() const { return _bookTitle; }
    const String& getBookUrl() const { return _bookUrl; }
    const String& getBookAuthor() const { return _bookAuthor; }
    const String& getBookReader() const { return _bookReader; }
    const String& getBookCoverUrl() const { return _bookCoverUrl; }
    const String& getBookDescription() const { return _bookDescription; }
    uint32_t getSavedBytePos() const { return _savedBytePos; }

    bool setChapter(size_t index);
    bool nextChapter();
    bool prevChapter();

    // Работа с «Книжной полкой» (/bookshelf.json в LittleFS)
    const std::vector<BookshelfEntry>& getBookshelf() const { return _bookshelf; }
    void saveProgress(uint32_t bytePos);
    bool resumeLastBook();
    // Добавить текущую книгу на полку (если её ещё нет)
    void addCurrentToShelf();
    // Удалить книгу с полки по URL; возвращает true, если была найдена
    bool removeFromShelf(const String& url);

private:
    String _bookTitle;
    String _bookAuthor;
    String _bookReader;
    String _bookUrl;
    String _bookCoverUrl;
    String _bookDescription;
    std::vector<BookChapter> _chapters;
    int _currentIndex = -1;
    uint32_t _savedBytePos = 0;

    std::vector<BookshelfEntry> _bookshelf;
    static constexpr size_t MAX_BOOKSHELF_ITEMS = 20;
    static constexpr const char* BOOKSHELF_PATH = "/bookshelf.json";

    static constexpr const char* BASE_URL = "https://knigavuhe.org";
    static constexpr const char* USER_AGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36";

    bool fetchHtml(const String& url, char*& outBuf, size_t& outLen);
    bool parseBookListFromHtml(const char* html, std::vector<BookSearchItem>& results, size_t maxResults);
    bool parsePlaylistFromHtml(const char* html, size_t len);
    String extractTitleFromHtml(const char* html);
    String extractMetaTag(const char* html, const char* propName);
    String urlEncode(const String& str);
    String decodeHtmlEntities(String str);

    void loadBookshelfFromFS();
    void saveBookshelfToFS();
    void upsertCurrentBookToShelf(uint32_t bytePos);
    bool loadChaptersCache(const String& bookUrl);
    void saveChaptersCache();
};
