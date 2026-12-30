#pragma once
// ============================================================================
// Источник аудиокниг «Книга в ухе» (knigavuhe.org) для Wi-Fi Радио.
// Фокус: добавление книг по ссылке через веб-интерфейс, «Книжная полка»
// (/bookshelf.txt), дисковый кэш глав (/bookcache.txt), ручной JSON-парсер.
// ============================================================================
#include <Arduino.h>
#include <vector>
#include "../config.h"

struct BookChapter {
    String title;
    String url;
    uint32_t duration = 0; // в секундах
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

struct BookSearchItem {
    String title;
    String author;
    String reader;
    String duration;
    String url;
    String coverUrl;
};

class KnigaVUhSource {
public:
    // Инициализация LittleFS и загрузка «Книжной полки»
    bool begin();

    // Загрузка страницы книги (или из RAM/дискового кэша) и извлечение глав
    bool loadBook(const String& bookUrl, bool resumeFromShelf = true, bool forceNetwork = false);

    // Быстрая проверка списка глав в RAM или дисковом кэше (без сети, 0 мс)
    bool getCachedChaptersList(const String& bookUrl,
                               std::vector<BookChapter>& outChapters,
                               String& outTitle) const;

    // Загрузить список глав книги по URL (RAM -> кэш -> сеть) БЕЗ смены текущей книги
    bool fetchChaptersList(const String& bookUrl,
                           std::vector<BookChapter>& outChapters,
                           String& outTitle);

    // Поиск аудиокниг на knigavuhe.org/search/?q=...
    bool searchBooks(const String& query,
                     std::vector<BookSearchItem>& outItems,
                     size_t maxResults = 16);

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
    const String& getLastError() const { return _lastError; }
    uint32_t getSavedBytePos() const { return _savedBytePos; }

    bool setChapter(size_t index);
    bool nextChapter();
    bool prevChapter();

    // Работа с «Книжной полкой» (/bookshelf.txt в LittleFS)
    const std::vector<BookshelfEntry>& getBookshelf() const { return _bookshelf; }
    void saveProgress(uint32_t bytePos);
    bool resumeLastBook();
    void addCurrentToShelf();
    bool removeFromShelf(const String& url);

private:
    String _bookTitle;
    String _bookAuthor;
    String _bookReader;
    String _bookUrl;
    String _bookCoverUrl;
    String _bookDescription;
    String _lastError;
    std::vector<BookChapter> _chapters;
    int _currentIndex = -1;
    uint32_t _savedBytePos = 0;

    std::vector<BookshelfEntry> _bookshelf;
    static constexpr size_t MAX_BOOKSHELF_ITEMS = 20;
    static constexpr const char* BOOKSHELF_PATH = "/bookshelf.txt";
    static constexpr const char* BOOKCACHE_PATH = "/bookcache.txt";

    static constexpr const char* BASE_URL = "https://knigavuhe.org";
    static constexpr const char* USER_AGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36";

    bool fetchHtml(const String& url, char*& outBuf, size_t& outLen);
    bool parsePlaylistFromHtml(const char* html, size_t len,
                               std::vector<BookChapter>& outChapters,
                               String* outAuthor = nullptr,
                               String* outReader = nullptr,
                               String* outCover = nullptr);
    String extractTitleFromHtml(const char* html);
    String extractMetaTag(const char* html, const char* propName);
    String decodeHtmlEntities(const String& src);

    void applyShelfResume(const String& bookUrl);
    void upsertCurrentBookToShelf(uint32_t bytePos);
    void loadBookshelfFromFS();
    void saveBookshelfToFS();
    bool loadChaptersCache(const String& bookUrl);
    void saveChaptersCache();
};
