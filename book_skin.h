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
    String chapterTitle = "Выберите книгу в веб-интерфейсе";
    int currentChapter = 0;
    int totalChapters = 0;
    uint32_t elapsedSec = 0;
    uint32_t totalSec = 0;
    uint8_t volume = 14;
    bool isPlaying = false;
    bool wifiConnected = true;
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

inline void drawBookCoverCard(LovyanGFX& gfx, const BookSkinState& st) {
    const int x = 9, y = 32, w = 102, h = 142;
    gfx.fillRoundRect(x, y, w, h, 4, COL_LEATHER_MID);
    gfx.drawRoundRect(x, y, w, h, 4, COL_GOLD);
    gfx.drawRoundRect(x + 3, y + 3, w - 6, h - 6, 2, COL_GOLD_DIM);

    // Корешок
    gfx.fillRect(x + 1, y + 2, 10, h - 4, COL_LEATHER_DARK);
    gfx.drawFastVLine(x + 11, y + 2, h - 4, COL_GOLD_DIM);
    for (int by = y + 22; by < y + h - 15; by += 26) {
        gfx.fillRect(x + 2, by, 8, 3, COL_GOLD_DIM);
    }

    // Шёлковая закладка
    int ribX = x + w - 22;
    gfx.fillRect(ribX, y + 1, 11, 34, COL_RIBBON_RED);
    gfx.fillTriangle(ribX, y + 35, ribX + 5, y + 29, ribX + 10, y + 35, COL_LEATHER_MID);

    // «ГЛАВА»
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(COL_GOLD_DIM);
    gfx.drawString("ГЛАВА", x + 12 + (w - 12) / 2, y + 46);

    // Номер главы
    setSkinFont(gfx, 16);
    gfx.setTextColor(COL_GOLD);
    String chNum = st.totalChapters > 0 ? String(st.currentChapter) : "-";
    gfx.drawString(chNum, x + 12 + (w - 12) / 2, y + 66);

    gfx.drawFastHLine(x + 28, y + 90, w - 42, COL_GOLD_DIM);

    // «из N»
    setSkinFont(gfx, 12);
    gfx.setTextColor(COL_PAPER);
    String totStr = st.totalChapters > 0 ? ("из " + String(st.totalChapters)) : "пусто";
    gfx.drawString(totStr, x + 12 + (w - 12) / 2, y + 100);
}

inline void drawBookPaperPage(LovyanGFX& gfx, const BookSkinState& st) {
    const int x = 116, y = 32, w = 195, h = 142;
    // Тень + корешок
    gfx.fillRect(x + 3, y + 3, w, h, COL_PAPER_SHADOW);
    gfx.drawFastVLine(x + w + 1, y + 2, h, COL_LEATHER_DARK);
    // Страница
    gfx.fillRect(x, y, w, h, COL_PAPER);
    gfx.fillRect(x, y, 4, h, COL_PAPER_SHADOW);
    // Линовка
    for (int ly = y + 28; ly < y + h - 8; ly += 22) {
        gfx.drawFastHLine(x + 10, ly, w - 18, COL_PAPER_LINE);
    }

    // Название книги (жирно, до 2 строк)
    setSkinFont(gfx, 16);
    gfx.setTextColor(COL_INK_DARK);
    gfx.setTextDatum(lgfx::top_left);
    gfx.drawString(ellipsizeBook(gfx, st.bookTitle, w - 20), x + 12, y + 10);

    int divY = y + 58;
    gfx.drawFastHLine(x + 12, divY, w - 24, COL_GOLD_DIM);
    gfx.fillCircle(x + w / 2, divY, 2, COL_RIBBON_RED);

    // Название главы (сепия, до 3 строк)
    setSkinFont(gfx, 12);
    gfx.setTextColor(COL_INK_SEPIA);
    gfx.drawString(ellipsizeBook(gfx, st.chapterTitle, w - 20), x + 12, y + 68);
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
    gfx.drawString("Главы: веб-интерфейс", 160, yTop + 44);
}

inline void renderBookSkin(LovyanGFX& gfx, const BookSkinState& st) {
    gfx.fillScreen(COL_LEATHER_DARK);
    gfx.drawRect(3, 27, 314, 152, COL_GOLD_DIM);
    drawBookTopBar(gfx, st);
    drawBookCoverCard(gfx, st);
    drawBookPaperPage(gfx, st);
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

    const int visibleRows = 6;
    const int rowH = 29;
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
            setSkinFont(gfx, sel ? 16 : 12);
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


