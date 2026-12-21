#pragma once
// ============================================================================
// КНИЖНЫЙ СКИН «КНИГА В УХЕ» (320x240)
// Кожаный переплёт, кремовая страница с золотым тиснением, шёлковая закладка,
// обложка, живой прогресс-бар главы, статус загрузки и красивая книжная полка.
// ============================================================================
#include <LovyanGFX.hpp>
#include <stdio.h>
#include <vector>
#include "player_skins.h"

struct BookSkinState {
    String sourceName   = "КНИГА В УХЕ";
    String bookTitle    = "Книга не выбрана";
    String bookAuthor   = "";
    String bookReader   = "";
    String chapterTitle = "";
    String description  = "";
    String statusText   = "";      // статус загрузки / ошибки (если не пуст)
    String timeStr      = "--:--"; // текущие часы (HH:MM)
    int currentChapter  = 0;
    int totalChapters   = 0;
    uint32_t elapsedSec = 0;
    uint32_t totalSec   = 0;
    uint8_t volume      = 50;
    int wifiRssi        = -60;
    bool isPlaying      = false;
    bool isBusy         = false;
    bool wifiConnected  = true;
    const uint16_t* cover565 = nullptr;
    int coverW = 0;
    int coverH = 0;
};

namespace BookSkin {

// Палитра (RGB565) — тёплый кожаный переплёт + кремовая бумага + золото
static constexpr uint16_t COL_LEATHER_DARK  = 0x20A3; // тёмная кожа
static constexpr uint16_t COL_LEATHER_MID   = 0x3945; // переплёт
static constexpr uint16_t COL_LEATHER_HI    = 0x4A07; // блик кожи
static constexpr uint16_t COL_GOLD          = 0xDE27; // тёплое золото
static constexpr uint16_t COL_GOLD_DIM      = 0x8B84; // приглушённое золото
static constexpr uint16_t COL_PAPER         = 0xF75B; // кремовая бумага
static constexpr uint16_t COL_PAPER_ACTIVE  = 0xEF16; // выделенная строка
static constexpr uint16_t COL_PAPER_LINE    = 0xE717; // тонкая линовка
static constexpr uint16_t COL_INK_DARK      = 0x28E2; // тёмные чернила
static constexpr uint16_t COL_INK_SEPIA     = 0x6A26; // сепия
static constexpr uint16_t COL_RIBBON_RED    = 0xB145; // шёлковая закладка
static constexpr uint16_t COL_RIBBON_HI     = 0xD248; // блик закладки

inline String fmtBookTime(uint32_t totalSeconds) {
    uint32_t h = totalSeconds / 3600;
    uint32_t m = (totalSeconds % 3600) / 60;
    uint32_t s = totalSeconds % 60;
    char buf[16];
    if (h > 0) snprintf(buf, sizeof(buf), "%u:%02u:%02u", h, m, s);
    else snprintf(buf, sizeof(buf), "%02u:%02u", m, s);
    return String(buf);
}

inline String ellipsizeBook(LovyanGFX& gfx, const String& text, int maxWidth) {
    if (gfx.textWidth(text) <= maxWidth) return text;
    String t = text;
    while (t.length() > 0 && gfx.textWidth(t + "...") > maxWidth) {
        size_t cut = t.length() - 1;
        while (cut > 0 && (((uint8_t)t[cut] & 0xC0) == 0x80)) cut--;
        t.remove(cut);
    }
    return t + "...";
}

// Возвращает длину одного UTF-8 символа в байтах
inline int utf8CharLen(const String& s, int idx) {
    if (idx < 0 || idx >= (int)s.length()) return 0;
    uint8_t c = (uint8_t)s[idx];
    int cl = 1;
    if (c < 0x80) cl = 1;
    else if ((c & 0xE0) == 0xC0) cl = 2;
    else if ((c & 0xF0) == 0xE0) cl = 3;
    else if ((c & 0xF8) == 0xF0) cl = 4;
    if (idx + cl > (int)s.length()) cl = (int)s.length() - idx;
    return cl;
}

inline void drawBookTopBar(LovyanGFX& gfx, const BookSkinState& st) {
    gfx.fillRect(0, 0, 320, 24, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 23, 320, COL_LEATHER_DARK);
    gfx.drawFastHLine(0, 24, 320, COL_GOLD);

    // Декоративная золотая закладка слева
    gfx.fillRect(8, 5, 3, 14, COL_RIBBON_RED);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_GOLD);
    gfx.drawString(st.sourceName, 16, 12);

    // Часы по центру
    if (st.timeStr.length() > 0 && st.timeStr != "--:--") {
        gfx.setTextDatum(lgfx::middle_center);
        gfx.setTextColor(COL_PAPER);
        gfx.drawString(st.timeStr, 178, 12);
    }

    // Громкость
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(COL_PAPER);
    gfx.drawString(String(st.volume) + "%", 282, 12);

    // Wi-Fi (3 дуги)
    uint16_t wifiCol = st.wifiConnected ? COL_GOLD : 0x528A;
    uint16_t dimCol  = 0x4A25;
    gfx.fillCircle(300, 15, 1, wifiCol);
    gfx.drawArc(300, 15, 4, 5, 225, 315, (st.wifiConnected && st.wifiRssi > -82) ? wifiCol : dimCol);
    gfx.drawArc(300, 15, 8, 9, 225, 315, (st.wifiConnected && st.wifiRssi > -68) ? wifiCol : dimCol);
}

inline void drawBookCover(LovyanGFX& gfx, const BookSkinState& st, int x, int y, int size) {
    // Мягкая тень под обложкой
    gfx.fillRoundRect(x + 2, y + 3, size, size, 6, 0x1041);

    if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
        if (st.coverW == size && st.coverH == size) {
            gfx.pushImage(x, y, size, size, st.cover565);
        } else {
            uint16_t row[160];
            if (size <= (int)(sizeof(row) / sizeof(row[0]))) {
                for (int dy = 0; dy < size; ++dy) {
                    const int sourceY = dy * st.coverH / size;
                    for (int dx = 0; dx < size; ++dx) {
                        const int sourceX = dx * st.coverW / size;
                        row[dx] = st.cover565[sourceY * st.coverW + sourceX];
                    }
                    gfx.pushImage(x, y + dy, size, 1, row);
                }
            }
        }
    } else {
        // Заглушка-обложка в стиле кожаного тома с корешком
        gfx.fillRoundRect(x, y, size, size, 6, COL_LEATHER_MID);
        gfx.fillRect(x + 4, y + 4, 12, size - 8, COL_LEATHER_DARK);
        gfx.drawFastVLine(x + 17, y + 4, size - 8, COL_GOLD_DIM);
        gfx.drawRoundRect(x + 22, y + 10, size - 28, size - 20, 4, COL_GOLD_DIM);
        const int cx = x + 17 + (size - 17) / 2;
        const int cy = y + size / 2;
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_center);
        gfx.setTextColor(COL_GOLD);
        gfx.drawString("КНИГА", cx, cy - 12);
        setSkinFont(gfx, 12);
        gfx.setTextColor(COL_PAPER);
        gfx.drawString("В УХЕ", cx, cy + 12);
    }
    gfx.drawRoundRect(x, y, size, size, 6, COL_GOLD);
    gfx.drawRoundRect(x + 1, y + 1, size - 2, size - 2, 5, COL_GOLD_DIM);
}

// Перенос текста по словам с корректной UTF-8 обрезкой и «...» на последней строке.
inline int drawBookWrappedText(LovyanGFX& gfx, const String& text, int x, int y,
                               int maxW, int lineH, int maxLines, uint16_t color,
                               int yEnd) {
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(color);
    if (text.length() == 0 || maxLines <= 0) return 0;

    int line = 0;
    int pos = 0;
    const int len = (int)text.length();
    while (pos < len && line < maxLines) {
        if (yEnd > 0 && (y + line * lineH + lineH) > yEnd) break;

        String rest = text.substring(pos);
        if (gfx.textWidth(rest) <= maxW) {
            gfx.drawString(rest, x, y + line * lineH);
            line++;
            break;
        }

        // Последняя допустимая строка?
        bool isLast = (line == maxLines - 1) || (yEnd > 0 && (y + (line + 1) * lineH + lineH) > yEnd);
        if (isLast) {
            gfx.drawString(ellipsizeBook(gfx, rest, maxW), x, y + line * lineH);
            line++;
            break;
        }

        int lastSpace = -1;
        int scan = pos;
        while (scan < len) {
            int nextSpace = text.indexOf(' ', scan);
            int wordEnd = (nextSpace < 0) ? len : nextSpace;
            String candidate = text.substring(pos, wordEnd);
            if (gfx.textWidth(candidate) <= maxW) {
                lastSpace = wordEnd;
                scan = (nextSpace < 0) ? len : nextSpace + 1;
            } else {
                break;
            }
        }
        if (lastSpace <= pos) {
            // Слово длиннее строки — режем по целым UTF-8 символам
            int i = pos;
            while (i < len) {
                int cl = utf8CharLen(text, i);
                if (cl <= 0) break;
                String test = text.substring(pos, i + cl);
                if (gfx.textWidth(test) > maxW && i > pos) break;
                i += cl;
            }
            if (i <= pos) i = pos + max(1, utf8CharLen(text, pos));
            lastSpace = i;
        }
        String lineText = text.substring(pos, lastSpace);
        lineText.trim();
        gfx.drawString(lineText, x, y + line * lineH);
        line++;
        pos = lastSpace;
        while (pos < len && text[pos] == ' ') pos++;
    }
    return line;
}

inline void drawBookInfo(LovyanGFX& gfx, const BookSkinState& st, int x, int y, int w, int h) {
    gfx.fillRoundRect(x + 2, y + 3, w, h, 6, 0x1041);
    gfx.fillRoundRect(x, y, w, h, 6, COL_PAPER);
    gfx.drawRoundRect(x, y, w, h, 6, COL_GOLD_DIM);

    // Шёлковая закладка в правом верхнем углу страницы
    gfx.fillRect(x + w - 14, y + 1, 7, 15, COL_RIBBON_RED);
    gfx.fillTriangle(x + w - 14, y + 16, x + w - 8, y + 16, x + w - 11, y + 12, COL_PAPER);

    const int maxW = w - 18;
    const int tx = x + 9;
    int ty = y + 8;

    // 1) Автор (12px, сепия)
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(COL_INK_SEPIA);
    if (st.bookAuthor.length() > 0) {
        gfx.drawString(ellipsizeBook(gfx, st.bookAuthor, maxW - 14), tx, ty);
    } else {
        gfx.drawString(st.totalChapters > 0 ? "Аудиокнига" : "Веб: добавьте ссылку", tx, ty);
    }
    ty += 17;

    // 2) Название книги (до 4 строк)
    const int titleLineH = 15;
    int yEnd = y + h - 42;
    String displayTitle = st.bookTitle.length() ? st.bookTitle : "Книга не выбрана";
    int linesDrawn = drawBookWrappedText(gfx, displayTitle, tx, ty, maxW,
                                         titleLineH, 4, COL_INK_DARK, yEnd);
    ty += max(1, linesDrawn) * titleLineH + 4;

    // Разделитель
    int sepY = min(ty, y + h - 36);
    gfx.drawFastHLine(tx, sepY, maxW, COL_GOLD_DIM);

    // 3) Номер главы + название главы (если помещается)
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_left);
    if (st.isBusy) {
        gfx.setTextColor(COL_RIBBON_RED);
        String msg = st.statusText.length() ? st.statusText : "Загрузка книги...";
        gfx.drawString(ellipsizeBook(gfx, msg, maxW), tx, sepY + 6);
    } else if (st.totalChapters > 0) {
        gfx.setTextColor(COL_RIBBON_RED);
        String chLine = "Глава " + String(st.currentChapter) + " из " + String(st.totalChapters);
        gfx.drawString(ellipsizeBook(gfx, chLine, maxW), tx, sepY + 5);
        if (st.chapterTitle.length() > 0) {
            gfx.setTextColor(COL_INK_SEPIA);
            gfx.drawString(ellipsizeBook(gfx, st.chapterTitle, maxW), tx, sepY + 20);
        }
    } else {
        gfx.setTextColor(COL_INK_SEPIA);
        gfx.drawString("Откройте полку (OK)", tx, sepY + 8);
    }
}

inline void drawBookBottomDeck(LovyanGFX& gfx, const BookSkinState& st) {
    const int yTop = 180;
    gfx.fillRect(0, yTop, 320, 240 - yTop, COL_LEATHER_MID);
    gfx.drawFastHLine(0, yTop, 320, COL_GOLD);

    // Прогресс-бар главы
    const int barX = 12, barY = yTop + 10, barW = 296, barH = 9;
    gfx.fillRoundRect(barX, barY, barW, barH, 4, COL_LEATHER_DARK);
    gfx.drawRoundRect(barX, barY, barW, barH, 4, COL_GOLD_DIM);

    float progress = 0.0f;
    if (st.totalSec > 0) {
        progress = (float)st.elapsedSec / (float)st.totalSec;
        if (progress > 1.0f) progress = 1.0f;
    }
    int fillW = (int)((barW - 2) * progress);
    if (fillW > 0) {
        gfx.fillRoundRect(barX + 1, barY + 1, fillW, barH - 2, 3, COL_RIBBON_RED);
        if (fillW > 3) gfx.drawFastHLine(barX + 2, barY + 2, fillW - 2, COL_RIBBON_HI);
    }
    int knobX = barX + fillW;
    if (knobX < barX + 4) knobX = barX + 4;
    if (knobX > barX + barW - 4) knobX = barX + barW - 4;
    gfx.fillRoundRect(knobX - 3, barY - 2, 6, barH + 4, 2, COL_GOLD);

    // Время слева / справа
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_PAPER);
    gfx.drawString(fmtBookTime(st.elapsedSec), 12, yTop + 29);
    gfx.setTextDatum(lgfx::middle_right);
    String tot = st.totalSec > 0 ? fmtBookTime(st.totalSec) : "--:--";
    gfx.drawString(tot, 308, yTop + 29);

    // Статус по центру
    setSkinFont(gfx, 16);
    gfx.setTextDatum(lgfx::middle_center);
    if (st.isBusy) {
        gfx.setTextColor(COL_GOLD);
        gfx.drawString("ЗАГРУЗКА...", 160, yTop + 29);
    } else if (st.isPlaying) {
        gfx.setTextColor(COL_GOLD);
        gfx.drawString("ЧТЕНИЕ", 160, yTop + 29);
    } else {
        gfx.setTextColor(COL_PAPER);
        gfx.drawString("ПАУЗА", 160, yTop + 29);
    }

    // Нижняя подсказка
    setSkinFont(gfx, 12);
    gfx.setTextColor(COL_GOLD_DIM);
    gfx.drawString("OK: полка   ◄/►: ±30с (удерж.: глава)", 160, yTop + 48);
}

inline void renderBookSkin(LovyanGFX& gfx, const BookSkinState& st) {
    gfx.fillScreen(COL_LEATHER_DARK);
    drawBookTopBar(gfx, st);
    drawBookCover(gfx, st, 9, 32, 140);
    drawBookInfo(gfx, st, 158, 32, 154, 140);
    drawBookBottomDeck(gfx, st);
}

// Универсальный список для книжных меню на тёмном фоне (книжная полка и список глав).
inline void renderBookList(LovyanGFX& gfx, const String& header,
                           const std::vector<String>& items, int selected,
                           const String& footer) {
    static constexpr uint16_t COL_BG_DEEP    = 0x1082; // глубокий тёмный фон
    static constexpr uint16_t COL_CARD_BG    = 0x2104; // тёмная карточка строки
    static constexpr uint16_t COL_CARD_BD    = 0x39A6; // тонкая рамка карточки
    static constexpr uint16_t COL_SEL_BG     = 0x4225; // выделенная тёплая карточка
    static constexpr uint16_t COL_BACK_BG    = 0x2925; // карточка кнопки «Назад»
    static constexpr uint16_t COL_BACK_SEL   = 0x6144; // выделенная кнопка «Назад»
    static constexpr uint16_t COL_TEXT_MAIN  = 0xF75B; // светло-кремовый текст
    static constexpr uint16_t COL_TEXT_MUTED = 0xB553; // приглушённый тёплый серый

    gfx.fillScreen(COL_BG_DEEP);

    // Шапка
    gfx.fillRect(0, 0, 320, 28, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 27, 320, COL_GOLD);
    gfx.fillRect(8, 6, 4, 16, COL_RIBBON_RED);
    setSkinFont(gfx, 16);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_GOLD);
    gfx.drawString(ellipsizeBook(gfx, header, 245), 18, 14);

    int total = (int)items.size();
    if (total > 0) {
        if (selected < 0) selected = 0;
        if (selected >= total) selected = total - 1;
        setSkinFont(gfx, 12);
        gfx.setTextDatum(lgfx::middle_right);
        gfx.setTextColor(COL_TEXT_MAIN);
        gfx.drawString(String(selected + 1) + "/" + String(total), 312, 14);
    }

    const int listX = 8, listY = 33, listW = 296, listH = 180;
    const int visibleRows = 5;
    const int rowH = 34;
    const int rowGap = 2;

    if (total == 0) {
        gfx.fillRoundRect(listX, listY + 40, listW, 80, 8, COL_CARD_BG);
        gfx.drawRoundRect(listX, listY + 40, listW, 80, 8, COL_CARD_BD);
        setSkinFont(gfx, 16);
        gfx.setTextColor(COL_TEXT_MUTED);
        gfx.setTextDatum(lgfx::middle_center);
        gfx.drawString("Полка пуста", listX + listW / 2, listY + 72);
        setSkinFont(gfx, 12);
        gfx.drawString("Добавьте книгу в веб-интерфейсе", listX + listW / 2, listY + 98);
    } else {
        int startIdx = selected - (visibleRows / 2);
        if (startIdx < 0) startIdx = 0;
        if (startIdx + visibleRows > total) startIdx = max(0, total - visibleRows);

        for (int row = 0; row < visibleRows && (startIdx + row) < total; row++) {
            int idx = startIdx + row;
            int ry = listY + row * (rowH + rowGap);
            bool sel = (idx == selected);

            // Определяем кнопку возврата («◀ ...» или «Назад...»)
            String label = items[idx];
            bool isBack = label.startsWith("◀") || label.startsWith("Назад");
            if (label.startsWith("◀ ")) label = label.substring(4);
            else if (label.startsWith("◀")) label = label.substring(3);
            label.trim();

            uint16_t bgCol = isBack ? (sel ? COL_BACK_SEL : COL_BACK_BG)
                                    : (sel ? COL_SEL_BG   : COL_CARD_BG);
            uint16_t bdCol = sel ? COL_GOLD : (isBack ? COL_RIBBON_RED : COL_CARD_BD);

            gfx.fillRoundRect(listX, ry, listW, rowH, 6, bgCol);
            gfx.drawRoundRect(listX, ry, listW, rowH, 6, bdCol);
            if (sel) {
                gfx.fillRect(listX + 1, ry + 4, 4, rowH - 8, isBack ? COL_GOLD : COL_RIBBON_RED);
            }

            if (isBack) {
                // Понятная графическая стрелка «←» + подпись «Назад ...»
                int ax = listX + 14;
                int ay = ry + rowH / 2;
                uint16_t arrowCol = sel ? TFT_WHITE : COL_GOLD;
                gfx.fillTriangle(ax, ay, ax + 7, ay - 5, ax + 7, ay + 5, arrowCol);
                gfx.fillRect(ax + 7, ay - 2, 7, 4, arrowCol);
                setSkinFont(gfx, 16);
                gfx.setTextDatum(lgfx::middle_left);
                gfx.setTextColor(sel ? TFT_WHITE : COL_GOLD);
                gfx.drawString(ellipsizeBook(gfx, label.length() ? ("Назад: " + label) : "Назад", listW - 38),
                               listX + 34, ay);
            } else {
                // Мини-иконка книжного корешка слева
                int bx = listX + 10;
                int by = ry + 7;
                gfx.fillRoundRect(bx, by, 10, rowH - 14, 2, sel ? COL_GOLD : COL_LEATHER_HI);
                gfx.drawFastVLine(bx + 3, by + 2, rowH - 18, COL_LEATHER_DARK);

                setSkinFont(gfx, 16);
                gfx.setTextDatum(lgfx::middle_left);
                gfx.setTextColor(sel ? TFT_WHITE : COL_TEXT_MAIN);
                gfx.drawString(ellipsizeBook(gfx, label, listW - 32), listX + 26, ry + rowH / 2);
            }
        }
        drawScrollbar(gfx, 310, listY + 2, listH - 4, total, visibleRows, selected, COL_CARD_BG, COL_GOLD);
    }

    // Нижняя подсказка
    gfx.fillRect(0, 218, 320, 22, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 218, 320, COL_GOLD_DIM);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(COL_TEXT_MAIN);
    gfx.drawString(footer, 160, 229);
}

} // namespace BookSkin
