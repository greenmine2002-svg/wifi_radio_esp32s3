#pragma once
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <math.h>
#include <vector>
#include "player_skins.h"

namespace MdsSkin {

// Палитра «Кибер-Орбита» (RGB565)
static constexpr uint16_t COL_BG_TOP    = 0x0804; // глубокий космос (#080020)
static constexpr uint16_t COL_BG_MID    = 0x1007; // тёмный индиго
static constexpr uint16_t COL_BG_BOT    = 0x0823; // космическая бездна
static constexpr uint16_t COL_PANEL     = 0x1046; // HUD-подложка
static constexpr uint16_t COL_CYAN      = 0x07FF; // неоновый циан
static constexpr uint16_t COL_CYAN_DIM  = 0x0390; // приглушённый циан
static constexpr uint16_t COL_VIOLET    = 0xB21F; // ультрафиолет
static constexpr uint16_t COL_MAGENTA   = 0xF81F; // неон-маджента
static constexpr uint16_t COL_PURPLE_DK = 0x386B; // тёмная сетка
static constexpr uint16_t COL_TEXT_HI   = 0xF7FF; // холодный белый
static constexpr uint16_t COL_TEXT_DIM  = 0x8C95; // стальной серый
static constexpr uint16_t COL_LIVE_RED  = 0xF949; // неоновый алый

static inline String fmtMmSs(int sec) {
  if (sec < 0) sec = 0;
  char b[12];
  int m = sec / 60;
  int s = sec % 60;
  if (m >= 60) {
    snprintf(b, sizeof(b), "%d:%02d:%02d", m / 60, m % 60, s);
  } else {
    snprintf(b, sizeof(b), "%02d:%02d", m, s);
  }
  return String(b);
}

// Рисует HUD-прямоугольник со скошенными углами (cyber chamfer)
static inline void drawHudBox(LovyanGFX &gfx, int x, int y, int w, int h, int cut, uint16_t fillCol, uint16_t borderCol) {
  if (fillCol != 0x0001) {
    gfx.fillRect(x + cut, y, w - cut * 2, h, fillCol);
    gfx.fillRect(x, y + cut, w, h - cut * 2, fillCol);
  }
  int x2 = x + w - 1;
  int y2 = y + h - 1;
  gfx.drawLine(x + cut, y, x2 - cut, y, borderCol);
  gfx.drawLine(x2 - cut, y, x2, y + cut, borderCol);
  gfx.drawLine(x2, y + cut, x2, y2 - cut, borderCol);
  gfx.drawLine(x2, y2 - cut, x2 - cut, y2, borderCol);
  gfx.drawLine(x2 - cut, y2, x + cut, y2, borderCol);
  gfx.drawLine(x + cut, y2, x, y2 - cut, borderCol);
  gfx.drawLine(x, y2 - cut, x, y + cut, borderCol);
  gfx.drawLine(x, y + cut, x + cut, y, borderCol);
}

// Космический фон + звёзды + тонкая перспектива внизу
static inline void drawSpaceBackdrop(LovyanGFX &gfx) {
  // 3 полосы градиента (очень быстро)
  gfx.fillRect(0, 0, 320, 80, COL_BG_TOP);
  gfx.fillRect(0, 80, 320, 90, COL_BG_MID);
  gfx.fillRect(0, 170, 320, 70, COL_BG_BOT);

  // Детерминированные звёзды (без рандома и мерцания)
  static const uint16_t kStars[][2] = {
    {18,32},{45,48},{88,29},{132,36},{176,28},{220,41},{268,31},{304,44},
    {26,95},{64,126},{144,82},{198,66},{252,78},{296,92},{309,130},
    {14,158},{54,186},{102,164},{214,152},{274,168},{308,184}
  };
  for (size_t i = 0; i < sizeof(kStars) / sizeof(kStars[0]); ++i) {
    uint16_t c = (i % 3 == 0) ? COL_CYAN_DIM : ((i % 3 == 1) ? COL_VIOLET : 0x6B55);
    gfx.drawPixel(kStars[i][0], kStars[i][1], c);
  }

  // Тонкая неоновая сетка горизонта внизу
  gfx.drawFastHLine(0, 199, 320, 0x2088);
  gfx.drawFastHLine(0, 214, 320, 0x1866);
  gfx.drawFastHLine(0, 232, 320, 0x1845);
  for (int i = -4; i <= 4; ++i) {
    int topX = 160 + i * 28;
    int botX = 160 + i * 52;
    gfx.drawLine(topX, 199, botX, 239, 0x1866);
  }
}

// Голографическая анимированная «Кибер-Орбита МДС» (или обложка в неоновой рамке)
static inline void drawCyberOrbitCore(LovyanGFX &gfx, const PlayerState &st, int x, int y, int size) {
  drawHudBox(gfx, x, y, size, size, 8, 0x0803, COL_CYAN_DIM);
  // Угловые неоновые акценты
  gfx.drawFastHLine(x + 8, y, 16, COL_CYAN);
  gfx.drawFastHLine(x + size - 24, y + size - 1, 16, COL_VIOLET);

  if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
    // Выводим обложку с отступом 4 px внутрь кибер-рамки
    const int inner = size - 8;
    const int ox = x + 4;
    const int oy = y + 4;
    const float sx = (float)inner / (float)st.coverW;
    const float sy = (float)inner / (float)st.coverH;
    gfx.pushImageRotateZoom(ox + inner * 0.5f, oy + inner * 0.5f,
                            st.coverW * 0.5f, st.coverH * 0.5f,
                            0.0f, sx, sy, st.coverW, st.coverH, st.cover565);
    // Тонкая неоновая обводка поверх
    gfx.drawRect(ox, oy, inner, inner, COL_CYAN_DIM);
    return;
  }

  // Анимированная 3D-орбита (когда обложки нет)
  const int cx = x + size / 2;
  const int cy = y + size / 2;
  const float t = (float)millis() * 0.0022f;
  const float vu = (float)(st.vuLeft + st.vuRight) * 0.005f; // 0..1.0

  // Внешнее статичное радарное кольцо + риски
  gfx.drawCircle(cx, cy, 42, 0x2088);
  gfx.drawCircle(cx, cy, 29, 0x28AA);
  for (int a = 0; a < 12; ++a) {
    float rad = a * 0.523598f;
    int x1 = cx + (int)roundf(cosf(rad) * 39.0f);
    int y1 = cy + (int)roundf(sinf(rad) * 39.0f);
    int x2 = cx + (int)roundf(cosf(rad) * 43.0f);
    int y2 = cy + (int)roundf(sinf(rad) * 43.0f);
    gfx.drawLine(x1, y1, x2, y2, (a % 3 == 0) ? COL_CYAN : 0x388C);
  }

  // Две наклонные эллиптические орбиты (точечный пунктир)
  for (int i = 0; i < 36; ++i) {
    float ang = (float)i * (6.28318f / 36.0f);
    // Орбита 1 (+30 deg)
    float ex1 = cosf(ang) * 40.0f;
    float ey1 = sinf(ang) * 16.0f;
    int px1 = cx + (int)roundf(ex1 * 0.866f - ey1 * 0.5f);
    int py1 = cy + (int)roundf(ex1 * 0.5f   + ey1 * 0.866f);
    gfx.drawPixel(px1, py1, COL_CYAN_DIM);
    // Орбита 2 (-35 deg)
    float ex2 = cosf(ang) * 38.0f;
    float ey2 = sinf(ang) * 15.0f;
    int px2 = cx + (int)roundf(ex2 * 0.819f + ey2 * 0.573f);
    int py2 = cy + (int)roundf(-ex2 * 0.573f + ey2 * 0.819f);
    gfx.drawPixel(px2, py2, COL_VIOLET);
  }

  // Пульсирующее энергетическое ядро
  int coreR = 10 + (int)roundf(vu * 9.0f);
  gfx.fillCircle(cx, cy, coreR + 3, 0x284A);
  gfx.fillCircle(cx, cy, coreR, COL_VIOLET);
  gfx.fillCircle(cx, cy, max(4, coreR - 4), COL_CYAN);
  gfx.fillCircle(cx, cy, 3, TFT_WHITE);

  // 2 бегущих спутника на орбитах
  if (st.isPlaying) {
    float a1 = t;
    float sx1 = cosf(a1) * 40.0f, sy1 = sinf(a1) * 16.0f;
    int ox1 = cx + (int)roundf(sx1 * 0.866f - sy1 * 0.5f);
    int oy1 = cy + (int)roundf(sx1 * 0.5f   + sy1 * 0.866f);
    gfx.fillCircle(ox1, oy1, 3, COL_CYAN);
    gfx.drawPixel(ox1, oy1, TFT_WHITE);

    float a2 = -t * 1.35f + 1.4f;
    float sx2 = cosf(a2) * 38.0f, sy2 = sinf(a2) * 15.0f;
    int ox2 = cx + (int)roundf(sx2 * 0.819f + sy2 * 0.573f);
    int oy2 = cy + (int)roundf(-sx2 * 0.573f + sy2 * 0.819f);
    gfx.fillCircle(ox2, oy2, 3, COL_MAGENTA);
    gfx.drawPixel(ox2, oy2, TFT_WHITE);
  }

  // Мини-подпись «MDS» внизу ядра
  gfx.setFont(&fonts::Font0);
  gfx.setTextDatum(BC_DATUM);
  gfx.setTextColor(COL_CYAN);
  gfx.drawString("M.D.S.", cx, y + size - 4);
  gfx.setTextDatum(TL_DATUM);
}

static inline void renderCyberOrbit(LovyanGFX &gfx, const PlayerState &st) {
  drawSpaceBackdrop(gfx);

  // === 1. ВЕРХНЯЯ HUD-ПОЛОСА (0..22 px) ===
  gfx.fillRect(0, 0, 320, 22, 0x0825);
  gfx.drawFastHLine(0, 22, 320, COL_CYAN_DIM);
  // Левый неоновый бейдж МДС
  gfx.fillRoundRect(5, 3, 46, 16, 4, 0x386E);
  gfx.drawRoundRect(5, 3, 46, 16, 4, COL_CYAN);
  setSkinFont(gfx, 12);
  gfx.setTextDatum(MC_DATUM);
  gfx.setTextColor(COL_CYAN);
  gfx.drawString("МДС", 28, 11);

  // Пульсирующий индикатор статуса LIVE / АРХИВ
  bool isLive = (st.durationSec <= 0);
  bool pulse = ((millis() / 550UL) & 1U) == 0;
  gfx.fillCircle(60, 11, 3, st.isPlaying ? (isLive ? (pulse ? COL_LIVE_RED : 0x7800) : COL_CYAN) : 0x4208);
  gfx.setFont(&fonts::Font0);
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(isLive ? COL_LIVE_RED : COL_VIOLET);
  gfx.drawString(st.isPlaying ? (isLive ? "LIVE" : "ARCH") : "PAUSE", 67, 11);

  // Центр: часы + погода
  gfx.setTextDatum(MC_DATUM);
  gfx.setFont(&fonts::DejaVu12);
  gfx.setTextColor(COL_TEXT_HI);
  String topMid = st.timeStr;
  if (st.weatherValid) {
    char tb[12];
    snprintf(tb, sizeof(tb), " %+dC", (int)roundf(st.tempC));
    topMid += tb;
  }
  gfx.drawString(topMid, 175, 11);

  // Справа: громкость + сигнал Wi-Fi
  gfx.setTextDatum(MR_DATUM);
  gfx.setFont(&fonts::Font0);
  gfx.setTextColor(COL_CYAN);
  gfx.drawString("V" + String(st.volume), 292, 11);
  // 4 палки Wi-Fi
  int bars = (st.wifiRssi == 0) ? 0 : (st.wifiRssi > -55 ? 4 : (st.wifiRssi > -67 ? 3 : (st.wifiRssi > -78 ? 2 : 1)));
  for (int b = 0; b < 4; ++b) {
    int bh = 3 + b * 2;
    gfx.fillRect(298 + b * 4, 16 - bh, 3, bh, (b < bars) ? COL_CYAN : 0x2106);
  }
  gfx.setTextDatum(TL_DATUM);

  // === 2. ЛЕВЫЙ БЛОК: КИБЕР-ОРБИТА / ОБЛОЖКА (106×106) ===
  drawCyberOrbitCore(gfx, st, 8, 28, 106);

  // === 3. ПРАВЫЙ БЛОК: ТЕЛЕМЕТРИЯ РАССКАЗА (122..312, 28..134) ===
  drawHudBox(gfx, 120, 28, 192, 106, 7, COL_PANEL, 0x388E);
  gfx.drawFastHLine(128, 28, 54, COL_CYAN);
  gfx.drawFastHLine(250, 133, 54, COL_VIOLET);

  setSkinFont(gfx, 12);
  gfx.setTextColor(COL_CYAN);
  gfx.drawString("МОДЕЛЬ ДЛЯ СБОРКИ", 128, 34);
  gfx.drawFastHLine(128, 49, 176, 0x286A);

  // Название рассказа (2 строки или круговая бегущая строка)
  String mainTitle = st.title.length() ? st.title : "Модель для сборки";
  String line1 = mainTitle;
  String line2 = st.artist;
  // Если в названии есть " – " или " - ", красиво разносим Автора и Рассказ на 2 строки!
  int sep = mainTitle.indexOf(" – ");
  int sepLen = 5; // " – " UTF-8 (en-dash 3 bytes + 2 spaces)
  if (sep < 0) { sep = mainTitle.indexOf(" - "); sepLen = 3; }
  if (sep > 1 && sep < (int)mainTitle.length() - sepLen) {
    line1 = mainTitle.substring(0, sep);
    line2 = mainTitle.substring(sep + sepLen);
    line1.trim();
    line2.trim();
  }

  gfx.setClipRect(126, 52, 180, 26);
  gfx.setTextColor(COL_TEXT_HI, COL_PANEL);
  drawSkinMarquee(gfx, line1, 20, 126, 65, 180, 0);
  gfx.clearClipRect();

  gfx.setClipRect(126, 78, 180, 24);
  gfx.setTextColor(COL_VIOLET, COL_PANEL);
  drawSkinMarquee(gfx, line2.length() ? line2 : "Влад Копп · MDS", 16, 126, 90, 180, 1);
  gfx.clearClipRect();
  gfx.setTextDatum(TL_DATUM);

  // Техническая строка (битрейт / режим)
  gfx.drawFastHLine(128, 104, 176, 0x2068);
  gfx.setFont(&fonts::Font0);
  gfx.setTextColor(COL_TEXT_DIM);
  String tech = st.codecInfo.length() ? st.codecInfo : (isLive ? "HTTP ICECAST · STREAM" : "HTTP 206 · ARCHIVE");
  if (tech.length() > 28) tech = tech.substring(0, 28);
  gfx.drawString(tech, 128, 110);
  gfx.setTextColor(COL_CYAN_DIM);
  gfx.drawString("OK: КАТАЛОГ / ЭФИР / ПОЛКА", 128, 122);

  // === 4. ЦЕНТРАЛЬНЫЙ 24-ПОЛОСНЫЙ УВЕЛИЧЕННЫЙ НЕОНОВЫЙ КИБЕР-СПЕКТР (y=140..213) ===
  drawHudBox(gfx, 8, 140, 304, 73, 6, 0x0804, 0x286A);
  const int barsN = 24;
  const int spX = 16;
  const int spW = 288;
  const int slotW = spW / barsN; // 12 px
  const int barW = 8;
  const int baseY = 208;
  const int maxH = 60;

  for (int i = 0; i < barsN; ++i) {
    // Интерполяция 16 полос FFT -> 24 полосы
    float fIdx = (float)i * 15.0f / (float)(barsN - 1);
    int i0 = (int)fIdx;
    int i1 = min(15, i0 + 1);
    float frac = fIdx - (float)i0;
    float lvl = (st.spectrum[i0] * (1.0f - frac) + st.spectrum[i1] * frac) * 0.01f;
    float pk  = (st.spectrumPeaks[i0] * (1.0f - frac) + st.spectrumPeaks[i1] * frac) * 0.01f;
    if (!st.isPlaying) { lvl = 0.0f; pk = 0.0f; }

    int h = (int)roundf(constrain(lvl, 0.0f, 1.0f) * maxH);
    int ph = (int)roundf(constrain(pk, 0.0f, 1.0f) * maxH);
    int bx = spX + i * slotW + 2;

    // Сегментированные неоновые кирпичики (15 уровней по 3 px с зазором 1 px)
    for (int seg = 0; seg < maxH; seg += 4) {
      int sy = baseY - seg - 3;
      if (seg < h) {
        uint16_t sc = (seg >= 40) ? COL_CYAN : ((seg >= 20) ? COL_MAGENTA : COL_VIOLET);
        gfx.fillRect(bx, sy, barW, 3, sc);
      } else {
        gfx.fillRect(bx, sy, barW, 3, 0x1025);
      }
    }
    if (ph > 2) {
      gfx.fillRect(bx, baseY - ph - 2, barW, 2, TFT_WHITE);
    }
  }

  // === 5. НИЖНЯЯ СТРОКА: ПРОГРЕСС-БАР АРХИВА ИЛИ СТАТУС ПРЯМОГО ЭФИРА (y=218..236) ===
  gfx.setFont(&fonts::Font0);
  if (!isLive && st.durationSec > 0) {
    float pct = constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f);
    int barX = 56, barY = 223, barLen = 208;
    int fillLen = (int)roundf(pct * barLen);
    gfx.fillRoundRect(barX, barY, barLen, 6, 3, 0x1846);
    if (fillLen > 0) gfx.fillRoundRect(barX, barY, fillLen, 6, 3, COL_CYAN);
    gfx.fillCircle(barX + fillLen, barY + 3, 4, TFT_WHITE);
    gfx.drawCircle(barX + fillLen, barY + 3, 5, COL_VIOLET);

    gfx.setTextDatum(ML_DATUM);
    gfx.setTextColor(COL_TEXT_HI);
    gfx.drawString(fmtMmSs(st.elapsedSec), 8, 226);
    gfx.setTextDatum(MR_DATUM);
    gfx.setTextColor(COL_TEXT_DIM);
    gfx.drawString(fmtMmSs(st.durationSec), 312, 226);
    gfx.setTextDatum(TL_DATUM);
  } else {
    // Спокойная HUD-строка прямого эфира без мелькающей полоски
    gfx.fillCircle(14, 226, 3, st.isPlaying ? (pulse ? COL_LIVE_RED : 0x7800) : 0x4208);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(ML_DATUM);
    gfx.setTextColor(COL_CYAN_DIM);
    gfx.drawString("ПРЯМОЙ ЭФИР · MDS STATION", 24, 226);
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(MR_DATUM);
    gfx.setTextColor(COL_TEXT_HI);
    gfx.drawString(fmtMmSs(st.elapsedSec), 312, 226);
    gfx.setTextDatum(TL_DATUM);
  }
}

static inline String ellipsizeMds(LovyanGFX &gfx, const String &text, int maxWidth) {
  if (gfx.textWidth(text) <= maxWidth) return text;
  String t = text;
  while (t.length() > 0 && gfx.textWidth(t + "...") > maxWidth) {
    size_t cut = t.length() - 1;
    while (cut > 0 && (((uint8_t)t[cut] & 0xC0) == 0x80)) cut--;
    t.remove(cut);
  }
  return t + "...";
}

// Футуристическая полка / каталог / контекстное меню МДС в стиле «Кибер-Орбита»
static inline void renderMdsList(LovyanGFX &gfx, const String &header,
                                 const std::vector<String> &items, int selected,
                                 const String &footer) {
  drawSpaceBackdrop(gfx);

  // Верхняя HUD-шапка (0..28 px)
  gfx.fillRect(0, 0, 320, 28, 0x0825);
  gfx.drawFastHLine(0, 27, 320, COL_CYAN_DIM);
  gfx.fillRect(6, 5, 4, 18, COL_CYAN);
  gfx.drawPixel(11, 5, COL_VIOLET);
  gfx.drawPixel(11, 22, COL_VIOLET);

  setSkinFont(gfx, 16);
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(COL_CYAN);
  gfx.drawString(ellipsizeMds(gfx, header, 244), 16, 14);

  int total = (int)items.size();
  if (total > 0) {
    if (selected < 0) selected = 0;
    if (selected >= total) selected = total - 1;
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(COL_TEXT_HI);
    gfx.drawString(String(selected + 1) + "/" + String(total), 312, 14);
  }

  // Геометрия строк совпадает с BookSkin::renderBookList для точности тачскрина
  const int listX = 8, listY = 33, listW = 296, listH = 180;
  const int visibleRows = 5;
  const int rowH = 34;
  const int rowGap = 2;

  if (total == 0) {
    drawHudBox(gfx, listX, listY + 40, listW, 80, 7, COL_PANEL, COL_CYAN_DIM);
    setSkinFont(gfx, 16);
    gfx.setTextColor(COL_CYAN);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.drawString("Полка МДС пуста", listX + listW / 2, listY + 70);
    setSkinFont(gfx, 12);
    gfx.setTextColor(COL_TEXT_DIM);
    gfx.drawString("Откройте каталог архива или веб-интерфейс", listX + listW / 2, listY + 96);
  } else {
    int startIdx = selected - (visibleRows / 2);
    if (startIdx < 0) startIdx = 0;
    if (startIdx + visibleRows > total) startIdx = max(0, total - visibleRows);

    for (int row = 0; row < visibleRows && (startIdx + row) < total; ++row) {
      int idx = startIdx + row;
      int ry = listY + row * (rowH + rowGap);
      bool sel = (idx == selected);

      String label = items[idx];
      bool isBack = label.startsWith("◀") || label.startsWith("Назад");
      bool isDir  = label.startsWith("[+] ");
      bool isFile = label.startsWith("♪ ");
      if (label.startsWith("◀ ")) label = label.substring(4);
      else if (label.startsWith("◀")) label = label.substring(3);
      else if (isDir) label = label.substring(4);
      else if (isFile) label = label.substring(4);
      label.trim();

      uint16_t bgCol = isBack ? (sel ? 0x384B : 0x1826)
                              : (sel ? 0x188C : COL_PANEL);
      uint16_t bdCol = sel ? (isBack ? COL_MAGENTA : COL_CYAN)
                           : (isBack ? COL_VIOLET : 0x286A);

      drawHudBox(gfx, listX, ry, listW, rowH, 5, bgCol, bdCol);
      if (sel) {
        gfx.fillRect(listX + 2, ry + 5, 3, rowH - 10, isBack ? COL_MAGENTA : COL_CYAN);
        gfx.drawFastHLine(listX + 6, ry, 28, isBack ? COL_MAGENTA : COL_CYAN);
        gfx.drawFastHLine(listX + listW - 34, ry + rowH - 1, 28, COL_VIOLET);
      }

      int cy = ry + rowH / 2;
      if (isBack) {
        int ax = listX + 12;
        uint16_t arrowCol = sel ? TFT_WHITE : COL_CYAN;
        gfx.fillTriangle(ax, cy, ax + 7, cy - 5, ax + 7, cy + 5, arrowCol);
        gfx.fillRect(ax + 7, cy - 2, 7, 4, arrowCol);
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_left);
        gfx.setTextColor(sel ? TFT_WHITE : COL_CYAN);
        gfx.drawString(ellipsizeMds(gfx, label.length() ? ("Назад: " + label) : "Назад", listW - 38),
                       listX + 32, cy);
      } else if (isDir) {
        // Неоновая иконка папки
        int fx = listX + 11, fy = cy - 6;
        uint16_t fc = sel ? COL_CYAN : COL_VIOLET;
        gfx.fillRect(fx, fy, 6, 3, fc);
        gfx.drawRect(fx, fy + 2, 13, 10, fc);
        gfx.fillRect(fx + 2, fy + 4, 9, 6, sel ? 0x0390 : 0x284A);
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_left);
        gfx.setTextColor(sel ? TFT_WHITE : COL_TEXT_HI);
        gfx.drawString(ellipsizeMds(gfx, label, listW - 34), listX + 30, cy);
      } else if (isFile) {
        // Неоновый треугольник Play
        int px = listX + 13;
        gfx.fillTriangle(px, cy - 5, px, cy + 5, px + 9, cy, sel ? TFT_WHITE : COL_CYAN);
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_left);
        gfx.setTextColor(sel ? TFT_WHITE : COL_TEXT_HI);
        gfx.drawString(ellipsizeMds(gfx, label, listW - 34), listX + 30, cy);
      } else {
        // Кибер-ромб / узел орбиты
        int nx = listX + 16;
        uint16_t nc = sel ? COL_CYAN : COL_VIOLET;
        gfx.fillTriangle(nx, cy - 5, nx + 5, cy, nx, cy + 5, nc);
        gfx.fillTriangle(nx, cy - 5, nx - 5, cy, nx, cy + 5, nc);
        if (sel) gfx.drawPixel(nx, cy, TFT_WHITE);
        setSkinFont(gfx, 16);
        gfx.setTextDatum(lgfx::middle_left);
        gfx.setTextColor(sel ? TFT_WHITE : COL_TEXT_HI);
        gfx.drawString(ellipsizeMds(gfx, label, listW - 34), listX + 28, cy);
      }
    }
    drawScrollbar(gfx, 310, listY + 2, listH - 4, total, visibleRows, selected, COL_PANEL, COL_CYAN);
  }

  // Нижняя HUD-строка подсказки (218..240 px)
  gfx.fillRect(0, 218, 320, 22, 0x0825);
  gfx.drawFastHLine(0, 218, 320, COL_VIOLET);
  setSkinFont(gfx, 12);
  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(COL_TEXT_HI);
  gfx.drawString(ellipsizeMds(gfx, footer, 310), 160, 229);
  gfx.setTextDatum(TL_DATUM);
}

} // namespace MdsSkin
