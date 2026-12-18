#pragma once
// ============================================================================
// КНИЖНЫЙ СКИН «КНИГА В УХЕ» (320x240) — адаптирован из BookSkin наброска.
// Рисует напрямую в переданный LovyanGFX (спрайт canvas проекта), использует
// setSkinFont (VLW Noto Sans 12/16/20) вместо fonts::efontRU_*.
// ============================================================================
#include <LovyanGFX.hpp>
#include <stdio.h>
#include "../player_skins.h"

struct BookSkinState {
    String sourceName = "КНИГА В УХЕ";
    String bookTitle = "Книга не выбрана";
    String bookAuthor = "";
    String bookReader = "";
    String chapterTitle = "Выберите книгу в веб-интерфейсе";
    String description = "";
    int currentChapter = 0;
    int totalChapters = 0;
    uint32_t elapsedSec = 0;
    uint32_t totalSec = 0;
    uint8_t volume = 14;
    bool isPlaying = false;
    bool wifiConnected = true;
    // Обложка книги (RGB565) — ссылка на coverSprite проекта
    const uint16_t* cover565 = nullptr;
    int coverW = 0;
    int coverH = 0;
};

namespace BookSkin {

// Палитра (RGB565) — кожаный переплёт + кремовая бумага
static constexpr uint16_t COL_LEATHER_DARK  = 0x20A3; // тёмная кожа
static constexpr uint16_t COL_LEATHER_MID   = 0x3945; // переплёт
static constexpr uint16_t COL_GOLD          = 0xD566; // золотое тиснение
static constexpr uint16_t COL_GOLD_DIM      = 0x8B84; // приглушённое золото
static constexpr uint16_t COL_PAPER         = 0xF75B; // кремовая бумага
static constexpr uint16_t COL_PAPER_ACTIVE  = 0xEF16; // выделенная строка
static constexpr uint16_t COL_PAPER_SHADOW  = 0xDF16; // тень у корешка
static constexpr uint16_t COL_PAPER_LINE    = 0xE738; // тонкая линовка
static constexpr uint16_t COL_INK_DARK      = 0x28E2; // чёрные чернила
static constexpr uint16_t COL_INK_SEPIA     = 0x6A26; // сепия
static constexpr uint16_t COL_RIBBON_RED    = 0xA145; // шёлковая закладка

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
    while (t.length() > 3 && gfx.textWidth(t + "...") > maxWidth) {
        size_t cut = t.length() - 1;
        while (cut > 0 && (((uint8_t)t[cut] & 0xC0) == 0x80)) cut--;
        t.remove(cut);
    }
    return t + "...";
}

inline void drawBookTopBar(LovyanGFX& gfx, const BookSkinState& st) {
    gfx.fillRect(0, 0, 320, 24, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 24, 320, COL_GOLD);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_GOLD);
    gfx.drawString(st.sourceName, 10, 12);

    // Wi-Fi (3 дуги)
    uint16_t wifiCol = st.wifiConnected ? COL_GOLD : 0x528A;
    gfx.fillCircle(296, 12, 1, wifiCol);
    gfx.drawArc(296, 12, 4, 5, 225, 315, wifiCol);
    gfx.drawArc(296, 12, 8, 9, 225, 315, wifiCol);

    // Громкость
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(COL_PAPER);
    gfx.drawString("ГР:" + String(st.volume), 280, 12);
}

// Рисует обложку книги на левой половине (масштабирование при необходимости).
inline void drawBookCover(LovyanGFX& gfx, const BookSkinState& st, int x, int y, int size) {
    if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
        if (st.coverW == size && st.coverH == size) {
            gfx.pushImage(x, y, size, size, st.cover565);
        } else {
            uint16_t row[160];
            if (size > (int)(sizeof(row) / sizeof(row[0]))) return;
            for (int dy = 0; dy < size; ++dy) {
                const int sourceY = dy * st.coverH / size;
                for (int dx = 0; dx < size; ++dx) {
                    const int sourceX = dx * st.coverW / size;
                    row[dx] = st.cover565[sourceY * st.coverW + sourceX];
                }
                gfx.pushImage(x, y + dy, size, 1, row);
            }
        }
    } else {
        // Заглушка-обложка
        gfx.fillRoundRect(x, y, size, size, 6, COL_LEATHER_MID);
        gfx.drawRoundRect(x, y, size, size, 6, COL_GOLD_DIM);
        const int cx = x + size / 2;
        const int cy = y + size / 2;
        gfx.fillRect(x + 3, y + 4, 10, size - 8, COL_LEATHER_DARK);
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_center);
        gfx.setTextColor(COL_GOLD);
        gfx.drawString("КНИГА", cx + 8, cy - 12);
        setSkinFont(gfx, 12);
        gfx.setTextColor(COL_GOLD_DIM);
        gfx.drawString("В УХЕ", cx + 8, cy + 12);
    }
    gfx.drawRoundRect(x, y, size, size, 6, COL_GOLD);
}

// Перенос текста по словам в несколько строк. Возвращает количество отрисованных
// строк. Если текст не помещается в maxLines/до yEnd — последняя строка
// обрезается с «...». Шрифт должен быть уже установлен.
inline int drawBookWrappedText(LovyanGFX& gfx, const String& text, int x, int y,
                               int maxW, int lineH, int maxLines, uint16_t color,
                               int yEnd) {
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(color);
    if (text.length() == 0 || maxLines <= 0) return 0;

    int line = 0;
    int pos = 0;
    const int len = text.length();
    while (pos < len && line < maxLines) {
        // Проверяем, помещается ли остаток в одну строку
        String rest = text.substring(pos);
        if (gfx.textWidth(rest) <= maxW) {
            gfx.drawString(rest, x, y + line * lineH);
            line++;
            break;
        }
        // Ищем последний пробел, который помещается
        int fit = pos;
        int lastSpace = -1;
        int w = 0;
        // Посимвольный UTF-8 не нужен: считаем словами
        int scan = pos;
        while (scan < len) {
            // Найти конец слова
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
            // Слово слишком длинное — режем по символам
            String cut = "";
            for (int i = pos; i < len; i++) {
                // Учитывать границы UTF-8: не отрезать середину символа
                int cl = 0;
                uint8_t c = (uint8_t)text[i];
                if (c < 0x80) cl = 1;
                else if ((c >> 5) == 0x6) cl = 2;
                else if ((c >> 4) == 0xE) cl = 3;
                else if ((c >> 3) == 0x1E) cl = 4;
                else cl = 1;
                String test = text.substring(pos, i + cl);
                if (gfx.textWidth(test) > maxW) break;
                cut = test;
                i += cl - 1;
            }
            if (cut.length() == 0) { // хотя бы один символ
                cut = text.substring(pos, pos + 1);
                while (pos < len - 1 && (((uint8_t)text[pos + 1] & 0xC0) == 0x80)) break;
            }
            lastSpace = pos + cut.length();
        }
        bool isLast = (line == maxLines - 1);
        String lineText = text.substring(pos, lastSpace);
        lineText.trim();
        if (isLast) lineText = ellipsizeBook(gfx, lineText, maxW);
        if (yEnd > 0 && (y + line * lineH + lineH) > yEnd) break;
        gfx.drawString(lineText, x, y + line * lineH);
        line++;
        pos = lastSpace;
        while (pos < len && text[pos] == ' ') pos++;
    }
    // Если остались слова, а строки кончились — на последней добавлено «...»
    return line;
}

// Правая половина: автор → название → номер главы.
inline void drawBookInfo(LovyanGFX& gfx, const BookSkinState& st, int x, int y, int w, int h) {
    gfx.fillRoundRect(x, y, w, h, 6, COL_PAPER);
    gfx.drawRoundRect(x, y, w, h, 6, COL_GOLD_DIM);

    const int maxW = w - 20;
    const int tx = x + 10;
    int ty = y + 8;

    // 1) Автор (12px)
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(COL_INK_SEPIA);
    if (st.bookAuthor.length() > 0) {
        gfx.drawString(ellipsizeBook(gfx, st.bookAuthor, maxW), tx, ty);
    }
    ty += 18;

    // 2) Название произведения (12px — как автор), многострочное, обрезка по странице
    //    Строки: до 4. Линия разделителя и номер главы расположены ниже.
    setSkinFont(gfx, 12);
    const int titleLineH = 15;
    const int maxTitleLines = 4;
    // Ограничим область так, чтобы не налезать на номер главы внизу панели
    int yEnd = y + h - 28; // оставляем место под разделитель + главу
    int linesDrawn = drawBookWrappedText(gfx, st.bookTitle, tx, ty, maxW,
                                         titleLineH, maxTitleLines, COL_INK_DARK, yEnd);
    ty += linesDrawn * titleLineH + 4;

    // Разделитель
    gfx.drawFastHLine(tx, ty, maxW, COL_GOLD_DIM);
    ty += 5;

    // 3) Номер главы: «Глава 2 из 5» (12px)
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(COL_RIBBON_RED);
    String chLine = "Глава " + String(st.currentChapter);
    if (st.totalChapters > 0) chLine += " из " + String(st.totalChapters);
    gfx.drawString(ellipsizeBook(gfx, chLine, maxW), tx, ty);
}

inline void drawBookBottomDeck(LovyanGFX& gfx, const BookSkinState& st) {
    const int yTop = 182;
    gfx.fillRect(0, yTop, 320, 240 - yTop, COL_LEATHER_MID);
    gfx.drawFastHLine(0, yTop, 320, COL_GOLD_DIM);

    const int barX = 12, barY = yTop + 10, barW = 296, barH = 8;
    gfx.fillRoundRect(barX, barY, barW, barH, 3, COL_LEATHER_DARK);
    gfx.drawRoundRect(barX, barY, barW, barH, 3, COL_GOLD_DIM);

    float progress = 0.0f;
    if (st.totalSec > 0) {
        progress = (float)st.elapsedSec / (float)st.totalSec;
        if (progress > 1.0f) progress = 1.0f;
    }
    int fillW = (int)((barW - 2) * progress);
    if (fillW > 0) {
        gfx.fillRoundRect(barX + 1, barY + 1, fillW, barH - 2, 2, COL_RIBBON_RED);
    }
    int knobX = barX + fillW;
    if (knobX < barX + 3) knobX = barX + 3;
    if (knobX > barX + barW - 4) knobX = barX + barW - 4;
    gfx.fillRect(knobX - 3, barY - 2, 6, barH + 4, COL_GOLD);

    // Время слева / справа
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_PAPER);
    gfx.drawString(fmtBookTime(st.elapsedSec), 12, yTop + 26);
    gfx.setTextDatum(lgfx::middle_right);
    String tot = st.totalSec > 0 ? fmtBookTime(st.totalSec) : "--:--";
    gfx.drawString(tot, 308, yTop + 26);

    // Статус по центру
    setSkinFont(gfx, 16);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(st.isPlaying ? COL_GOLD : COL_PAPER);
    gfx.drawString(st.isPlaying ? "ЧТЕНИЕ" : "ПАУЗА", 160, yTop + 25);

    // Подсказка
    setSkinFont(gfx, 12);
    gfx.setTextColor(COL_GOLD_DIM);
    gfx.drawString("OK: полка и главы", 160, yTop + 44);
}

inline void renderBookSkin(LovyanGFX& gfx, const BookSkinState& st) {
    gfx.fillScreen(COL_LEATHER_DARK);
    drawBookTopBar(gfx, st);
    // Левая половина — обложка, правая — информация
    drawBookCover(gfx, st, 9, 34, 144);
    drawBookInfo(gfx, st, 162, 34, 150, 142);
    drawBookBottomDeck(gfx, st);
}

// Универсальный список для книжных меню (оглавление/жанры/книги/полка).
// items — строки, selected — индекс выбранной.
inline void renderBookList(LovyanGFX& gfx, const String& header,
                           const std::vector<String>& items, int selected,
                           const String& footer) {
    gfx.fillScreen(COL_LEATHER_DARK);
    // Шапка
    gfx.fillRect(0, 0, 320, 26, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 26, 320, COL_GOLD);
    setSkinFont(gfx, 16);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_GOLD);
    gfx.drawString(ellipsizeBook(gfx, header, 300), 10, 13);

    // Страница
    const int pageX = 8, pageY = 30, pageW = 304, pageH = 184;
    gfx.fillRect(pageX, pageY, pageW, pageH, COL_PAPER);
    gfx.drawRect(pageX, pageY, pageW, pageH, COL_GOLD_DIM);

    const int visibleRows = 5;
    const int rowH = 34;
    int total = (int)items.size();

    if (total == 0) {
        setSkinFont(gfx, 16);
        gfx.setTextColor(COL_INK_SEPIA);
        gfx.setTextDatum(lgfx::middle_center);
        gfx.drawString("Список пуст", pageX + pageW / 2, pageY + 80);
    } else {
        if (selected < 0) selected = 0;
        if (selected >= total) selected = total - 1;
        int startIdx = selected - (visibleRows / 2);
        if (startIdx < 0) startIdx = 0;
        if (startIdx + visibleRows > total) startIdx = max(0, total - visibleRows);

        for (int row = 0; row < visibleRows && (startIdx + row) < total; row++) {
            int idx = startIdx + row;
            int ry = pageY + 4 + row * rowH;
            bool sel = (idx == selected);
            if (sel) {
                gfx.fillRect(pageX + 3, ry, pageW - 12, rowH - 2, COL_PAPER_ACTIVE);
                gfx.drawRect(pageX + 3, ry, pageW - 12, rowH - 2, COL_GOLD_DIM);
            }
            setSkinFont(gfx, sel ? 20 : 16);
            gfx.setTextDatum(lgfx::middle_left);
            gfx.setTextColor(sel ? COL_INK_DARK : COL_INK_SEPIA);
            gfx.drawString(ellipsizeBook(gfx, items[idx], pageW - 26), pageX + 13, ry + rowH / 2);
            if (row < visibleRows - 1) {
                gfx.drawFastHLine(pageX + 8, ry + rowH - 1, pageW - 20, COL_PAPER_LINE);
            }
        }
    }

    // Нижняя подсказка
    gfx.fillRect(0, 218, 320, 22, COL_LEATHER_MID);
    gfx.drawFastHLine(0, 218, 320, COL_GOLD_DIM);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(COL_GOLD);
    gfx.drawString(footer, 160, 229);
}

} // namespace BookSkin


