#pragma once
// ============================================================================
// ЛОКАЛЬНЫЕ АУДИОКНИГИ (microSD / USB)
// Папка на носителе = книга, аудиофайлы внутри = главы (натуральная сортировка).
// Книжная полка и точная позиция (глава + байты) сохраняются в LittleFS.
// ============================================================================
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <SD.h>
#include <USBMSCFS.h>
extern USBMSCFSClass USBMSCFS;
#include <algorithm>
#include <vector>

struct LocalBookChapter {
    String title;
    String path;
    uint32_t sizeBytes = 0;
};

struct LocalBookShelfItem {
    bool isUsb = false;
    String path;          // Путь к папке книги, например "/Audiobooks/Dune"
    String title;         // Название книги (имя папки)
    int chapterIndex = 0; // Последняя прослушанная глава (0-based)
    uint32_t bytePos = 0; // Позиция внутри главы в байтах
    int totalChapters = 0;
};

struct LocalBookDirEntry {
    String name;
    String path;
    int audioCount = 0;   // Количество аудиофайлов внутри (быстрый предпросмотр)
};

class LocalBookSource {
public:
    static constexpr const char* SHELF_PATH = "/lbookshelf.txt";
    static constexpr size_t MAX_SHELF = 30;
    static constexpr size_t MAX_CHAPTERS = 400;

    void begin() {
        loadShelf();
    }

    static bool isAudioFile(const String& name) {
        if (name.length() == 0 || name.startsWith(".") || name.startsWith("._")) return false;
        String low = name;
        low.toLowerCase();
        return low.endsWith(".mp3") || low.endsWith(".wav") ||
               low.endsWith(".flac") || low.endsWith(".aac") ||
               low.endsWith(".ogg") || low.endsWith(".m4a") ||
               low.endsWith(".m4b");
    }

    static bool isCoverFile(const String& name) {
        String low = name;
        low.toLowerCase();
        return low == "cover.jpg" || low == "folder.jpg" || low == "front.jpg" || low == "cover.jpeg";
    }

    static String stripExt(const String& name) {
        int dot = name.lastIndexOf('.');
        return (dot > 0) ? name.substring(0, dot) : name;
    }

    static String baseName(const String& path) {
        String p = path;
        while (p.length() > 1 && p.endsWith("/")) p.remove(p.length() - 1);
        if (p == "/" || p.length() == 0) return "Корень";
        int sl = p.lastIndexOf('/');
        return (sl >= 0) ? p.substring(sl + 1) : p;
    }

    static String normalizePath(String p) {
        p.trim();
        if (p.length() == 0) return "/";
        if (!p.startsWith("/")) p = "/" + p;
        while (p.length() > 1 && p.endsWith("/")) p.remove(p.length() - 1);
        return p;
    }

    // Натуральное сравнение строк ("Глава 2" < "Глава 10")
    static bool naturalLess(const String& a, const String& b) {
        size_t ia = 0, ib = 0;
        const size_t la = a.length(), lb = b.length();
        while (ia < la && ib < lb) {
            unsigned char ca = (unsigned char)a[ia];
            unsigned char cb = (unsigned char)b[ib];
            if (isdigit(ca) && isdigit(cb)) {
                while (ia < la && a[ia] == '0') ia++;
                while (ib < lb && b[ib] == '0') ib++;
                size_t sa = ia, sb = ib;
                while (ia < la && isdigit((unsigned char)a[ia])) ia++;
                while (ib < lb && isdigit((unsigned char)b[ib])) ib++;
                size_t da = ia - sa, db = ib - sb;
                if (da != db) return da < db;
                for (size_t k = 0; k < da; ++k) {
                    if (a[sa + k] != b[sb + k]) return a[sa + k] < b[sb + k];
                }
            } else {
                unsigned char laC = (ca >= 'A' && ca <= 'Z') ? (ca + 32) : ca;
                unsigned char lbC = (cb >= 'A' && cb <= 'Z') ? (cb + 32) : cb;
                if (laC != lbC) return laC < lbC;
                ia++;
                ib++;
            }
        }
        return la < lb;
    }

    // Быстрый подсчёт аудиофайлов внутри подпапки (ограниченно, чтобы не тормозить UI)
    static int countAudioInDir(fs::FS& fs, const String& dirPath, int cap = 99) {
        File dir = fs.open(dirPath);
        if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return 0; }
        int cnt = 0;
        int checked = 0;
        File f = dir.openNextFile();
        while (f && cnt < cap && checked < 160) {
            checked++;
            if (!f.isDirectory()) {
                String nm = baseName(String(f.name()));
                if (isAudioFile(nm)) cnt++;
            }
            f.close();
            f = dir.openNextFile();
        }
        if (f) f.close();
        dir.close();
        return cnt;
    }

    // Сканирование папки для браузера (подпапки + число аудиофайлов в текущей папке)
    static bool browseDirectory(fs::FS& fs, const String& rawPath,
                                std::vector<LocalBookDirEntry>& outDirs,
                                int& outAudioHere) {
        outDirs.clear();
        outAudioHere = 0;
        String path = normalizePath(rawPath);
        File dir = fs.open(path);
        if (!dir || !dir.isDirectory()) {
            if (dir) dir.close();
            return false;
        }
        std::vector<String> subPaths;
        File f = dir.openNextFile();
        while (f) {
            String rawName = String(f.name());
            String nm = baseName(rawName);
            if (!nm.startsWith(".") && nm != "System Volume Information") {
                if (f.isDirectory()) {
                    String full = (path == "/") ? ("/" + nm) : (path + "/" + nm);
                    if (outDirs.size() < 120) {
                        outDirs.push_back({nm, full, 0});
                    }
                } else if (isAudioFile(nm)) {
                    outAudioHere++;
                }
            }
            f.close();
            f = dir.openNextFile();
        }
        dir.close();

        std::sort(outDirs.begin(), outDirs.end(),
                  [](const LocalBookDirEntry& a, const LocalBookDirEntry& b) {
                      return naturalLess(a.name, b.name);
                  });

        // Быстро подсчитаем аудиофайлы в первых 40 подпапках
        size_t probeLimit = min(outDirs.size(), (size_t)40);
        for (size_t i = 0; i < probeLimit; ++i) {
            outDirs[i].audioCount = countAudioInDir(fs, outDirs[i].path, 99);
        }
        return true;
    }

    // Получить список глав произвольной папки (без смены текущей книги)
    static bool scanChapters(fs::FS& fs, const String& rawPath,
                             std::vector<LocalBookChapter>& outChapters,
                             String* outCoverPath = nullptr) {
        outChapters.clear();
        if (outCoverPath) *outCoverPath = "";
        String path = normalizePath(rawPath);
        File dir = fs.open(path);
        if (!dir || !dir.isDirectory()) {
            if (dir) dir.close();
            return false;
        }
        File f = dir.openNextFile();
        while (f) {
            if (!f.isDirectory()) {
                String nm = baseName(String(f.name()));
                String full = (path == "/") ? ("/" + nm) : (path + "/" + nm);
                if (isAudioFile(nm) && outChapters.size() < MAX_CHAPTERS) {
                    LocalBookChapter ch;
                    ch.title = stripExt(nm);
                    ch.path = full;
                    ch.sizeBytes = (uint32_t)f.size();
                    outChapters.push_back(std::move(ch));
                } else if (outCoverPath && outCoverPath->length() == 0 && isCoverFile(nm)) {
                    *outCoverPath = full;
                }
            }
            f.close();
            f = dir.openNextFile();
        }
        dir.close();

        std::sort(outChapters.begin(), outChapters.end(),
                  [](const LocalBookChapter& a, const LocalBookChapter& b) {
                      return naturalLess(a.title, b.title);
                  });
        return !outChapters.empty();
    }

    // Открыть папку как аудиокнигу и добавить/обновить её на книжной полке
    bool openBook(bool isUsb, const String& rawPath, bool resumeSaved = true) {
        fs::FS& fs = isUsb ? (fs::FS&)USBMSCFS : (fs::FS&)SD;
        String path = normalizePath(rawPath);

        std::vector<LocalBookChapter> chs;
        String cov;
        if (!scanChapters(fs, path, chs, &cov)) {
            _lastError = "В папке нет аудиофайлов";
            return false;
        }

        _isUsb = isUsb;
        _bookPath = path;
        _bookTitle = baseName(path);
        _coverPath = cov;
        _chapters = std::move(chs);
        _currentIndex = 0;
        _savedBytePos = 0;
        _lastError = "";

        // Восстановим сохранённую главу и позицию, если книга уже на полке
        if (resumeSaved) {
            for (const auto& it : _shelf) {
                if (it.isUsb == isUsb && it.path == path) {
                    if (it.chapterIndex >= 0 && it.chapterIndex < (int)_chapters.size()) {
                        _currentIndex = it.chapterIndex;
                        _savedBytePos = it.bytePos;
                    }
                    break;
                }
            }
        }

        upsertShelf(_isUsb, _bookPath, _bookTitle, _currentIndex, _savedBytePos, (int)_chapters.size());
        return true;
    }

    bool setChapter(size_t idx) {
        if (idx >= _chapters.size()) return false;
        _currentIndex = (int)idx;
        _savedBytePos = 0;
        saveProgress(0);
        return true;
    }

    bool nextChapter() {
        if (_currentIndex + 1 >= (int)_chapters.size()) return false;
        _currentIndex++;
        _savedBytePos = 0;
        saveProgress(0);
        return true;
    }

    bool prevChapter() {
        if (_currentIndex <= 0) return false;
        _currentIndex--;
        _savedBytePos = 0;
        saveProgress(0);
        return true;
    }

    void saveProgress(uint32_t bytePos) {
        if (_bookPath.length() == 0 || _chapters.empty()) return;
        _savedBytePos = bytePos;
        upsertShelf(_isUsb, _bookPath, _bookTitle, _currentIndex, bytePos, (int)_chapters.size());
    }

    bool removeFromShelf(bool isUsb, const String& rawPath) {
        String path = normalizePath(rawPath);
        for (size_t i = 0; i < _shelf.size(); ++i) {
            if (_shelf[i].isUsb == isUsb && _shelf[i].path == path) {
                _shelf.erase(_shelf.begin() + i);
                saveShelf();
                return true;
            }
        }
        return false;
    }

    bool hasBook() const { return !_chapters.empty(); }
    bool isBookUsb() const { return _isUsb; }
    const String& getBookPath() const { return _bookPath; }
    const String& getBookTitle() const { return _bookTitle; }
    const String& getCoverPath() const { return _coverPath; }
    const String& getLastError() const { return _lastError; }
    int getCurrentIndex() const { return _currentIndex; }
    size_t getChapterCount() const { return _chapters.size(); }
    uint32_t getSavedBytePos() const { return _savedBytePos; }
    const std::vector<LocalBookChapter>& getChapters() const { return _chapters; }
    const std::vector<LocalBookShelfItem>& getBookshelf() const { return _shelf; }

    const LocalBookChapter* getCurrentChapter() const {
        if (_currentIndex < 0 || _currentIndex >= (int)_chapters.size()) return nullptr;
        return &_chapters[_currentIndex];
    }

private:
    bool _isUsb = false;
    String _bookPath;
    String _bookTitle;
    String _coverPath;
    String _lastError;
    int _currentIndex = 0;
    uint32_t _savedBytePos = 0;
    std::vector<LocalBookChapter> _chapters;
    std::vector<LocalBookShelfItem> _shelf;

    static String sanitizeTsv(String s) {
        s.replace('\t', ' ');
        s.replace('\r', ' ');
        s.replace('\n', ' ');
        s.trim();
        return s;
    }

    void upsertShelf(bool isUsb, const String& path, const String& title,
                     int chIdx, uint32_t bytePos, int totalCh) {
        LocalBookShelfItem item;
        item.isUsb = isUsb;
        item.path = path;
        item.title = title;
        item.chapterIndex = chIdx;
        item.bytePos = bytePos;
        item.totalChapters = totalCh;

        for (size_t i = 0; i < _shelf.size(); ++i) {
            if (_shelf[i].isUsb == isUsb && _shelf[i].path == path) {
                _shelf.erase(_shelf.begin() + i);
                break;
            }
        }
        _shelf.insert(_shelf.begin(), item);
        if (_shelf.size() > MAX_SHELF) _shelf.resize(MAX_SHELF);
        saveShelf();
    }

    void loadShelf() {
        _shelf.clear();
        if (!LittleFS.exists(SHELF_PATH)) return;
        File f = LittleFS.open(SHELF_PATH, "r");
        if (!f) return;
        while (f.available() && _shelf.size() < MAX_SHELF) {
            String line = f.readStringUntil('\n');
            line.trim();
            if (line.length() == 0) continue;
            int t1 = line.indexOf('\t');
            int t2 = (t1 >= 0) ? line.indexOf('\t', t1 + 1) : -1;
            int t3 = (t2 >= 0) ? line.indexOf('\t', t2 + 1) : -1;
            int t4 = (t3 >= 0) ? line.indexOf('\t', t3 + 1) : -1;
            int t5 = (t4 >= 0) ? line.indexOf('\t', t4 + 1) : -1;
            if (t1 < 0 || t2 < 0 || t3 < 0) continue;
            LocalBookShelfItem it;
            it.isUsb = (line.substring(0, t1) == "usb");
            it.path = normalizePath(line.substring(t1 + 1, t2));
            it.title = line.substring(t2 + 1, t3);
            it.chapterIndex = (t4 >= 0) ? line.substring(t3 + 1, t4).toInt() : line.substring(t3 + 1).toInt();
            it.bytePos = (t4 >= 0 && t5 >= 0) ? (uint32_t)strtoul(line.substring(t4 + 1, t5).c_str(), nullptr, 10) : 0;
            it.totalChapters = (t5 >= 0) ? line.substring(t5 + 1).toInt() : 0;
            if (it.path.length() > 0 && it.title.length() > 0) {
                _shelf.push_back(it);
            }
        }
        f.close();
    }

    void saveShelf() {
        File f = LittleFS.open(SHELF_PATH, "w");
        if (!f) return;
        for (const auto& it : _shelf) {
            f.printf("%s\t%s\t%s\t%d\t%lu\t%d\n",
                     it.isUsb ? "usb" : "sd",
                     sanitizeTsv(it.path).c_str(),
                     sanitizeTsv(it.title).c_str(),
                     it.chapterIndex,
                     (unsigned long)it.bytePos,
                     it.totalChapters);
        }
        f.close();
    }
};
