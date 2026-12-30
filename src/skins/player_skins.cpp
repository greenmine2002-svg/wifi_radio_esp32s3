#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <math.h>
#include "player_skins.h"
#include "cassette_skin.h"
#include "radio_skin.h"
#include "staroe_radio_skin.h"
#include "mds_skin.h"
#include "matrix_skin.h"

// ============================================================================
// 1. СКИН 0: «СТУДИЙНЫЙ КОНТРОЛЛЕР» (ID: 0)
// ============================================================================
static void drawAnalogVUMeter0(LovyanGFX &gfx, int x, int y, int w, int h, int level) {
  const uint16_t BEZEL_OUT = 0x528AU;
  const uint16_t BEZEL_IN  = 0x2945U;
  const uint16_t DIAL_BG   = 0xEF36U;
  const uint16_t DIAL_SHD  = 0xCE31U;
  const uint16_t INK       = 0x18C3U;
  const uint16_t RED_ZONE  = 0xC186U;

  gfx.drawRect(x, y, w, h, BEZEL_OUT);
  gfx.drawRect(x + 1, y + 1, w - 2, h - 2, BEZEL_IN);
  gfx.fillRect(x + 2, y + 2, w - 4, h - 4, DIAL_BG);
  gfx.drawRect(x + 2, y + 2, w - 4, h - 4, DIAL_SHD);

  int cx = x + w / 2;
  int cy = y + h + 14;
  int r = h - 4;

  gfx.fillArc(cx, cy, r - 10, r - 8, 228, 282, INK);
  gfx.fillArc(cx, cy, r - 10, r - 8, 282, 312, RED_ZONE);

  const int ticks[] = {-40, -28, -16, -5, 5, 16, 28, 38};
  for (int i = 0; i < 8; i++) {
    float rad = ticks[i] * DEG_TO_RAD;
    uint16_t c = (ticks[i] > 10) ? RED_ZONE : INK;
    int x1 = cx + sinf(rad) * (r - 12);
    int y1 = cy - cosf(rad) * (r - 12);
    int x2 = cx + sinf(rad) * (r - 6);
    int y2 = cy - cosf(rad) * (r - 6);
    gfx.drawLine(x1, y1, x2, y2, c);
  }

  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(INK, DIAL_BG);
  setSkinFont(gfx, 12);
  gfx.drawString("VU", cx, y + h / 2 + 4);

  float needleAngle = map(constrain(level, 0, 100), 0, 100, -42, 42) * DEG_TO_RAD;
  float nx = cx + sinf(needleAngle) * (r - 4);
  float ny = cy - cosf(needleAngle) * (r - 4);
  gfx.drawWideLine(cx, cy - 12, nx, ny, 1.4f, RED_ZONE);

  gfx.fillRect(x + 2, y + h - 4, w - 4, 3, BEZEL_IN);
}

void renderSkin0_Studio(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x0841U;
  const uint16_t GRID = 0x2124U;
  const uint16_t MUTED = 0x8410U;
  const uint16_t ACCENT = 0xD9E4U;
  const uint16_t LED_GRN = 0x3E86U;
  const uint16_t LED_YEL = 0xFD60U;
  const uint16_t LED_RED = 0xE124U;

  gfx.fillScreen(BG);

  for (int b = 0; b < 4; b++) {
    int bh = 3 + b * 2;
    int rssiBars = constrain((st.wifiRssi + 100) / 12, 0, 4);
    gfx.fillRect(10 + b * 4, 15 - bh, 2, bh, (b < rssiBars) ? TFT_WHITE : GRID);
  }

  gfx.setTextDatum(lgfx::top_right);
  gfx.setTextColor(TFT_WHITE, BG);
  setSkinFont(gfx, 12);
  String weather = st.weatherValid ? (fmtTemp(st.tempC) + "  ") : "";
  gfx.drawString(weather + st.timeStr + "  VOL " + String(st.volume) + "%", 310, 7);
  gfx.drawFastHLine(8, 22, 304, GRID);

  drawAlbumCover(gfx, st, 10, 30, 96, GRID, 0x10A2U, ACCENT);
  gfx.drawRect(10, 30, 96, 96, GRID);

  gfx.setTextDatum(lgfx::top_left);
  setSkinFont(gfx, 12);
  gfx.setTextColor(0x6B4DU, BG);
  String codecLine = st.codecInfo.length() > 0 ? st.codecInfo : "FLAC 16-bit";
  gfx.drawString(codecLine.substring(0, 11) + "  " + String(st.trackIndex) + "/" + String(st.totalTracks), 10, 134);

  gfx.drawFastVLine(114, 30, 146, GRID);

  gfx.setTextColor(ACCENT, BG);
  gfx.setClipRect(122, 27, 188, 16);
  drawSkinMarquee(gfx, st.artist, 12, 122, 35, 188, 1);
  gfx.clearClipRect();

  gfx.setTextColor(TFT_WHITE, BG);
  gfx.setClipRect(122, 43, 188, 22);
  drawSkinMarquee(gfx, st.title, 20, 122, 53, 188, 0);
  gfx.clearClipRect();

  gfx.setTextColor(MUTED, BG);
  gfx.setClipRect(122, 63, 188, 14);
  drawSkinMarquee(gfx, st.album, 12, 122, 70, 188, 2);
  gfx.clearClipRect();

  gfx.setTextDatum(lgfx::top_left);
  setSkinFont(gfx, 12);

  gfx.fillRect(122, 78, 188, 3, GRID);
  if (st.durationSec > 0) {
    int pw = map(st.elapsedSec, 0, st.durationSec, 0, 188);
    gfx.fillRect(122, 78, pw, 3, ACCENT);
  }

  gfx.setTextColor(MUTED, BG);
  gfx.drawString(fmtTime(st.elapsedSec), 122, 86);
  gfx.setTextDatum(lgfx::top_right);
  gfx.drawString("/ " + fmtTime(st.durationSec), 310, 86);

  drawAnalogVUMeter0(gfx, 122, 102, 90, 72, st.vuLeft);
  drawAnalogVUMeter0(gfx, 220, 102, 90, 72, st.vuRight);

  gfx.drawFastHLine(8, 181, 304, GRID);

  const int totalSegs = 48;
  int activeL = map(constrain(st.vuLeft, 0, 100), 0, 100, 0, totalSegs);
  int activeR = map(constrain(st.vuRight, 0, 100), 0, 100, 0, totalSegs);

  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(MUTED, BG);
  gfx.drawString("L", 10, 195);
  gfx.drawString("R", 10, 224);

  for (int s = 0; s < totalSegs; s++) {
    int sx = 22 + s * 6;
    uint16_t onCol, offCol;
    if (s < 26) {
      onCol = LED_GRN; offCol = 0x0981U;
    } else if (s < 36) {
      onCol = LED_YEL; offCol = 0x2900U;
    } else {
      onCol = LED_RED; offCol = 0x2840U;
    }
    gfx.fillRoundRect(sx, 190, 4, 10, 1, (s < activeL) ? onCol : offCol);
    gfx.fillRoundRect(sx, 219, 4, 10, 1, (s < activeR) ? onCol : offCol);
  }

  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(0x6B4DU, BG);
  gfx.drawString("-40", 26, 209);
  gfx.drawString("-20", 124, 209);
  gfx.drawString("-10", 188, 209);
  gfx.drawString("-5", 236, 209);
  gfx.drawString("0", 276, 209);
  gfx.drawString("+3 dB", 300, 209);
}

void renderSkin0_Playlist(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x0841U;
  const uint16_t ROW_BG = 0x18C3U;
  const uint16_t GRID = 0x2124U;
  const uint16_t MUTED = 0x8410U;
  const uint16_t ACCENT = 0xD9E4U;

  gfx.fillScreen(BG);

  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(ACCENT, BG);
  setSkinFont(gfx, 12);
  char hdr[28];
  snprintf(hdr, sizeof(hdr), "TRACK INDEX  [%02d/%02d]", st.selectedIndex + 1, st.playlistCount);
  gfx.drawString(hdr, 10, 7);

  gfx.setTextDatum(lgfx::top_right);
  gfx.setTextColor(TFT_WHITE, BG);
  gfx.drawString(fmtTemp(st.tempC) + "  " + st.timeStr, 310, 7);
  gfx.drawFastHLine(8, 22, 304, GRID);

  const int visibleRows = 6;
  int startIdx = (st.selectedIndex / visibleRows) * visibleRows;
  for (int i = 0; i < visibleRows; i++) {
    int idx = startIdx + i;
    if (idx >= st.playlistCount) break;
    int y = 24 + i * 35;
    bool sel = (idx == st.selectedIndex);
    bool playing = (idx == st.playingIndex);

    if (sel) {
      gfx.fillRect(8, y, 300, 33, ROW_BG);
      gfx.fillRect(8, y, 3, 33, ACCENT);
    }

    char numBuf[8];
    snprintf(numBuf, sizeof(numBuf), "%02d", idx + 1);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(playing ? ACCENT : (sel ? TFT_WHITE : MUTED));
    gfx.drawString(numBuf, 16, y + 12);
    gfx.drawFastVLine(36, y + 6, 21, GRID);

    gfx.setTextColor(sel ? TFT_WHITE : (playing ? 0xEF36U : 0xCE79U));
    gfx.drawString(st.playlistItems[idx].substring(0, 34), 44, y + 12);

    if (st.playlistDurations != nullptr) {
      gfx.setTextDatum(lgfx::top_right);
      gfx.setTextColor(sel ? ACCENT : MUTED);
      gfx.drawString(fmtTime(st.playlistDurations[idx]), 302, y + 12);
    }
    gfx.drawFastHLine(8, y + 34, 300, GRID);
  }

  drawScrollbar(gfx, 313, 24, 210, st.playlistCount, visibleRows, st.selectedIndex, GRID, ACCENT);
}

// ============================================================================
// 2. СКИН 1: MODERN COVER + SPECTRUM + PLAYLIST (ID: 1)
// ============================================================================
void renderSkin1_Player(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x1082U, CARD = 0x18E3U, ACCENT = 0xFD20U, CYAN = 0x07FFU;
  gfx.fillScreen(BG);

  gfx.fillRect(0, 0, 320, 24, CARD);
  setSkinFont(gfx, 12);
  String rightInfo = fmtTemp(st.tempC) + " " + st.timeStr + " VOL " + String(st.volume) + "%";
  int rightW = gfx.textWidth(rightInfo);
  int leftMaxX = max(80, 306 - rightW);

  gfx.setClipRect(0, 0, leftMaxX, 24);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(TFT_LIGHTGREY, CARD);
  gfx.drawString("WiFi:" + String(st.wifiRssi) + " " + st.codecInfo, 8, 8);
  gfx.clearClipRect();

  gfx.setTextDatum(lgfx::top_right);
  gfx.setTextColor(ACCENT, CARD);
  gfx.drawString(rightInfo, 312, 8);

  const int coverSize = 109;
  const int coverX = 12;
  const int coverY = 46; // низ обложки (155) на уровне середины спектра (134..175)
  drawAlbumCover(gfx, st, coverX, coverY, coverSize, 0x0000U, CARD, ACCENT);

  const int tx = coverX + coverSize + 12; // 133
  const int tw = 312 - tx;                // 179

  auto trimUtf8 = [&](String s, int maxW) -> String {
    if (gfx.textWidth(s) <= maxW) return s;
    while (s.length() > 0 && gfx.textWidth(s + "...") > maxW) {
      size_t cut = s.length() - 1;
      while (cut > 0 && (((uint8_t)s[cut] & 0xC0) == 0x80)) cut--;
      s.remove(cut);
    }
    return s + "...";
  };

  auto wrapTwoLines = [&](const String &src, int maxW, String &l1, String &l2) {
    l1 = "";
    l2 = "";
    if (src.length() == 0) return;
    if (gfx.textWidth(src) <= maxW) {
      l1 = src;
      return;
    }
    int pos = 0;
    int len = (int)src.length();
    int lastBreak = -1;
    while (pos < len) {
      int nextSpace = src.indexOf(' ', pos);
      int wordEnd = (nextSpace < 0) ? len : nextSpace;
      String cand = src.substring(0, wordEnd);
      if (gfx.textWidth(cand) <= maxW) {
        lastBreak = wordEnd;
        if (nextSpace < 0) break;
        pos = nextSpace + 1;
      } else {
        break;
      }
    }
    if (lastBreak > 0) {
      l1 = src.substring(0, lastBreak);
      int restStart = lastBreak;
      while (restStart < len && src[restStart] == ' ') restStart++;
      if (restStart < len) l2 = trimUtf8(src.substring(restStart), maxW);
    } else {
      // Одно длинное слово без пробелов — переносим по UTF-8 границе
      size_t cut = src.length();
      while (cut > 0) {
        size_t prev = cut - 1;
        while (prev > 0 && (((uint8_t)src[prev] & 0xC0) == 0x80)) prev--;
        if (gfx.textWidth(src.substring(0, prev)) <= maxW) {
          cut = prev;
          break;
        }
        cut = prev;
      }
      if (cut == 0) cut = 1;
      l1 = src.substring(0, cut);
      if ((int)cut < len) l2 = trimUtf8(src.substring(cut), maxW);
    }
  };

  // Название трека (16 px, до 2 строк)
  gfx.setTextDatum(lgfx::top_left);
  setSkinFont(gfx, 16);
  gfx.setTextColor(TFT_WHITE, BG);
  String t1, t2;
  wrapTwoLines(st.title, tw, t1, t2);
  const int titleY = (t2.length() > 0) ? 35 : 41;
  gfx.drawString(t1, tx, titleY);
  if (t2.length() > 0) {
    gfx.drawString(t2, tx, titleY + 18);
  }

  // Исполнитель (12 px, до 2 строк)
  setSkinFont(gfx, 12);
  gfx.setTextColor(TFT_LIGHTGREY, BG);
  const int artistY = (t2.length() > 0) ? 73 : 69;
  String a1, a2;
  wrapTwoLines(st.artist, tw, a1, a2);
  gfx.drawString(a1, tx, artistY);
  if (a2.length() > 0) {
    gfx.drawString(a2, tx, artistY + 14);
  }

  // Альбом (1 строка)
  if (st.album.length() > 0) {
    const int albumY = (a2.length() > 0) ? (artistY + 29) : max(98, artistY + 16);
    gfx.setTextColor(0x94B2U, BG);
    gfx.drawString(trimUtf8("Альбом: " + st.album, tw), tx, albumY);
  }

  // Спектр справа от обложки (низ Y=175, высота до 41 px)
  for (int i = 0; i < 16; i++) {
    int h = map(st.spectrum[i], 0, 100, 2, 41);
    gfx.fillRect(tx + i * 11, 175 - h, 8, h, (i % 2 == 0) ? CYAN : ACCENT);
  }

  // Полоса прогресса (Y=201)
  gfx.drawFastHLine(12, 201, 296, 0x39E7U);
  if (st.durationSec > 0) {
    int pw = map(st.elapsedSec, 0, st.durationSec, 0, 296);
    gfx.fillRect(12, 200, pw, 3, ACCENT);
  }

  // Время и иконки транспорта (Y=223)
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(TFT_LIGHTGREY, BG);
  gfx.drawString(fmtTime(st.elapsedSec) + " / " + fmtTime(st.durationSec), 12, 223);
  drawTransportIcons(gfx, 190, 223, st.isPlaying, TFT_WHITE);
}

void renderSkin1_Playlist(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x1082U, CARD = 0x18E3U, ACCENT = 0xFD20U, CYAN = 0x07FFU;
  gfx.fillScreen(BG);

  gfx.fillRect(0, 0, 320, 24, CARD);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(CYAN, CARD);
  setSkinFont(gfx, 12);
  gfx.drawString("PLAYLIST [" + String(st.selectedIndex + 1) + "/" +
                 String(st.playlistCount) + "]", 8, 8);

  gfx.setTextDatum(lgfx::top_right);
  gfx.setTextColor(ACCENT, CARD);
  gfx.drawString(fmtTemp(st.tempC) + "  " + st.timeStr, 312, 8);

  const int visibleRows = 6;
  int startIdx = (st.selectedIndex / visibleRows) * visibleRows;
  for (int i = 0; i < visibleRows; i++) {
    int idx = startIdx + i;
    if (idx >= st.playlistCount) break;
    int y = 28 + i * 34;
    bool sel = (idx == st.selectedIndex);
    bool playing = (idx == st.playingIndex);

    gfx.fillRoundRect(8, y, 298, 30, 4, sel ? CARD : BG);
    if (sel) gfx.drawRoundRect(8, y, 298, 30, 4, ACCENT);

    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(playing ? CYAN : (sel ? ACCENT : TFT_LIGHTGREY));
    gfx.drawString(playing ? ">>" : String(idx + 1) + ".", 15, y + 11);

    gfx.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY);
    gfx.drawString(st.playlistItems[idx].substring(0, 34), 36, y + 11);

    if (st.playlistDurations != nullptr) {
      gfx.setTextDatum(lgfx::top_right);
      gfx.setTextColor(sel ? ACCENT : 0x7BEFU);
      gfx.drawString(fmtTime(st.playlistDurations[idx]), 298, y + 11);
    }
  }

  drawScrollbar(gfx, 312, 28, 200, st.playlistCount, visibleRows,
                st.selectedIndex, CARD, ACCENT);
}

// ============================================================================
// 3. СКИНЫ WINAMP 2 (ID: 11) И WINAMP 3 (ID: 12) С АНАЛОГОВЫМИ VU-МЕТРАМИ
// ============================================================================
namespace WA23 {
  // Палитра один-в-один с классическим Winamp 2.x для microSD/USB
  constexpr uint16_t BG_DARK   = 0x18E4U;
  constexpr uint16_t BG_MID    = 0x2967U;
  constexpr uint16_t BTN_FACE  = 0x8C71U;
  constexpr uint16_t BEVEL_HI  = 0x6B6FU;
  constexpr uint16_t BEVEL_LO  = 0x0841U;
  constexpr uint16_t LCD_BG    = 0x0000U;
  constexpr uint16_t LCD_GRN   = 0x27E5U;
  constexpr uint16_t LCD_DIM   = 0x0260U;
  constexpr uint16_t GOLD_HI   = 0xDE49U;
  constexpr uint16_t GOLD_LO   = 0x8322U;
  constexpr uint16_t COL_ICE   = 0x8F5FU;
  constexpr uint16_t TEXT_DIM  = 0xCE79U;

  inline uint16_t lerp565(uint16_t c1, uint16_t c2, float t) {
    t = constrain(t, 0.0f, 1.0f);
    int r1 = (c1 >> 11) & 0x1F, g1 = (c1 >> 5) & 0x3F, b1 = c1 & 0x1F;
    int r2 = (c2 >> 11) & 0x1F, g2 = (c2 >> 5) & 0x3F, b2 = c2 & 0x1F;
    int r = r1 + (int)((r2 - r1) * t);
    int g = g1 + (int)((g2 - g1) * t);
    int b = b1 + (int)((b2 - b1) * t);
    return (uint16_t)((r << 11) | (g << 5) | b);
  }

  inline void drawBevelBox(LovyanGFX &gfx, int x, int y, int w, int h, uint16_t fillCol, bool sunken = false) {
    gfx.fillRect(x, y, w, h, fillCol);
    uint16_t topCol = sunken ? BEVEL_LO : BEVEL_HI;
    uint16_t botCol = sunken ? BEVEL_HI : BEVEL_LO;
    gfx.drawFastHLine(x, y, w, topCol);
    gfx.drawFastVLine(x, y, h, topCol);
    gfx.drawFastHLine(x, y + h - 1, w, botCol);
    gfx.drawFastVLine(x + w - 1, y, h, botCol);
  }

  inline void drawCenteredTitlebar(LovyanGFX &gfx, int y, const char* title, const String &rightText) {
    gfx.fillRect(0, y, 320, 14, BG_DARK);
    gfx.drawFastHLine(0, y, 320, BEVEL_HI);
    gfx.drawFastHLine(0, y + 13, 320, BEVEL_LO);
    int textW = (int)strlen(title) * 7 + 12;
    int leftEnd = 160 - textW / 2;
    int rightStart = 160 + textW / 2;
    int rightEnd = rightText.length() > 0 ? 268 : 286;

    for (int sy = y + 3; sy <= y + 9; sy += 3) {
      if (leftEnd > 10) {
        gfx.drawFastHLine(6, sy, leftEnd - 10, GOLD_HI);
        gfx.drawFastHLine(6, sy + 1, leftEnd - 10, GOLD_LO);
      }
      if (rightEnd > rightStart + 4) {
        gfx.drawFastHLine(rightStart + 4, sy, rightEnd - rightStart - 4, GOLD_HI);
        gfx.drawFastHLine(rightStart + 4, sy + 1, rightEnd - rightStart - 4, GOLD_LO);
      }
    }

    gfx.setFont(&fonts::DejaVu12);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(GOLD_HI);
    gfx.drawString(title, 160, y + 7);

    if (rightText.length() > 0) {
      gfx.setTextDatum(lgfx::middle_right);
      gfx.setTextColor(LCD_GRN);
      gfx.drawString(rightText, 314, y + 7);
    } else {
      drawBevelBox(gfx, 290, y + 3, 8, 8, BTN_FACE, false);
      drawBevelBox(gfx, 300, y + 3, 8, 8, BTN_FACE, false);
      drawBevelBox(gfx, 310, y + 3, 8, 8, BTN_FACE, false);
    }
  }

  inline void drawLcdAndFullSpectrum(LovyanGFX &gfx, const PlayerState &st) {
    drawBevelBox(gfx, 7, 20, 96, 54, LCD_BG, true);

    if (st.isPlaying) {
      gfx.fillTriangle(12, 25, 12, 35, 20, 30, LCD_GRN);
    } else {
      gfx.fillRect(12, 26, 3, 9, GOLD_HI);
      gfx.fillRect(17, 26, 3, 9, GOLD_HI);
    }

    char tbuf[10];
    int sec = max(0, st.elapsedSec);
    snprintf(tbuf, sizeof(tbuf), "%02d:%02d", sec / 60, sec % 60);
    gfx.setFont(&fonts::DejaVu24);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(LCD_GRN);
    gfx.drawString(tbuf, 99, 34);

    const int sx0 = 11, syBot = 70, maxH = 18;
    for (int i = 0; i < 16; i++) {
      int bx = sx0 + i * 5 + 1;
      float base = (i < 8) ? ((float)st.vuLeft / 100.0f) : ((float)st.vuRight / 100.0f);
      float shape = 0.55f + 0.45f * sinf(i * 0.7f + millis() * 0.008f);
      int h = st.isPlaying
        ? (int)roundf(constrain(base * shape, 0.0f, 1.0f) * maxH)
        : 1;
      for (int py = 0; py < h; py += 2) {
        uint16_t col = (py < 8) ? LCD_GRN : (py < 14 ? TFT_YELLOW : TFT_RED);
        gfx.fillRect(bx, syBot - py - 2, 4, 2, col);
      }
    }
  }

  inline void drawTransportBtn(LovyanGFX &gfx, int x, int y, int w, int h, int type, bool active) {
    drawBevelBox(gfx, x, y, w, h, active ? 0x9EF3U : BTN_FACE, active);
    uint16_t col = active ? 0x0260U : 0x1082U;
    int cx = x + w / 2, cy = y + h / 2;

    if (type == 0) {
      gfx.fillRect(cx - 5, cy - 3, 2, 7, col);
      gfx.fillTriangle(cx - 2, cy, cx + 4, cy - 3, cx + 4, cy + 3, col);
    } else if (type == 1) {
      gfx.fillTriangle(cx - 3, cy - 4, cx - 3, cy + 4, cx + 4, cy, col);
    } else if (type == 2) {
      gfx.fillRect(cx - 4, cy - 3, 3, 7, col);
      gfx.fillRect(cx + 1, cy - 3, 3, 7, col);
    } else if (type == 3) {
      gfx.fillRect(cx - 3, cy - 3, 7, 7, col);
    } else if (type == 4) {
      gfx.fillTriangle(cx - 4, cy - 3, cx - 4, cy + 3, cx + 2, cy, col);
      gfx.fillRect(cx + 3, cy - 3, 2, 7, col);
    }
  }

  // Аналоговый стрелочный VU-метр с цветным полукругом в основании и подписью "VU METER" внизу
  inline void drawAnalogVuMeter(LovyanGFX &gfx, int x, int y, int w, int h, int level0to100) {
    drawBevelBox(gfx, x, y, w, h, LCD_BG, true);

    int fx = x + 3, fy = y + 3, fw = w - 6, fh = h - 6;
    for (int row = 0; row < fh; row++) {
      float t = (float)row / (float)(fh - 1);
      uint16_t rowCol = (t < 0.65f)
        ? lerp565(0xF68CU, 0xED87U, t / 0.65f)
        : lerp565(0xED87U, 0xCC43U, (t - 0.65f) / 0.35f);
      gfx.drawFastHLine(fx, fy + row, fw, rowCol);
    }

    int cx = x + w / 2;
    int pivotY = y + 88;
    float radius = 61.0f;
    float startAng = -M_PI * 0.76f;
    float endAng   = -M_PI * 0.24f;
    float splitAng = startAng + (endAng - startAng) * 0.72f;

    int steps = 36;
    for (int i = 0; i < steps; i++) {
      float a1 = startAng + (endAng - startAng) * ((float)i / steps);
      float a2 = startAng + (endAng - startAng) * ((float)(i + 1) / steps);
      uint16_t arcCol = (a1 >= splitAng) ? 0xC8E3U : 0x18C2U;
      gfx.drawLine(
        cx + (int)roundf(cosf(a1) * radius), pivotY + (int)roundf(sinf(a1) * radius),
        cx + (int)roundf(cosf(a2) * radius), pivotY + (int)roundf(sinf(a2) * radius),
        arcCol
      );
      gfx.drawLine(
        cx + (int)roundf(cosf(a1) * (radius - 1)), pivotY + (int)roundf(sinf(a1) * (radius - 1)),
        cx + (int)roundf(cosf(a2) * (radius - 1)), pivotY + (int)roundf(sinf(a2) * (radius - 1)),
        arcCol
      );
    }

    struct TickMark { float pos; const char* lbl; bool red; bool major; };
    static const TickMark ticks[] = {
      { 0.00f, "-20", false, true  },
      { 0.20f, "-10", false, true  },
      { 0.38f, "-7",  false, false },
      { 0.54f, "-3",  false, true  },
      { 0.72f, "0",   true,  true  },
      { 0.86f, "+1",  true,  false },
      { 1.00f, "+3",  true,  true  }
    };

    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_center);
    for (const auto &tk : ticks) {
      float a = startAng + (endAng - startAng) * tk.pos;
      float rIn = tk.major ? (radius - 6.0f) : (radius - 4.0f);
      float rOut = radius + 2.0f;
      uint16_t tCol = tk.red ? 0xC8E3U : 0x18C2U;
      gfx.drawLine(
        cx + (int)roundf(cosf(a) * rIn),  pivotY + (int)roundf(sinf(a) * rIn),
        cx + (int)roundf(cosf(a) * rOut), pivotY + (int)roundf(sinf(a) * rOut),
        tCol
      );
      if (tk.major) {
        int lx = cx + (int)roundf(cosf(a) * (radius - 14.0f));
        int ly = pivotY + (int)roundf(sinf(a) * (radius - 14.0f));
        gfx.setTextColor(tCol);
        gfx.drawString(tk.lbl, lx, ly);
      }
    }

    // Стрелка
    float lvl = constrain((float)level0to100 / 100.0f, 0.0f, 1.0f);
    float needleAng = startAng + (endAng - startAng) * lvl;
    int tipX = cx + (int)roundf(cosf(needleAng) * (radius + 1.0f));
    int tipY = pivotY + (int)roundf(sinf(needleAng) * (radius + 1.0f));

    gfx.drawLine(cx + 1, pivotY + 1, tipX + 1, tipY + 1, 0x8A62U);
    uint16_t needleCol = (lvl > 0.72f) ? 0xB8E3U : 0x1081U;
    gfx.drawLine(cx, pivotY, tipX, tipY, needleCol);
    gfx.drawLine(cx + 1, pivotY, tipX + 1, tipY, needleCol);

    // Цветной полукруг в основании стрелки
    uint16_t capCol = (lvl < 0.55f)
      ? lerp565(0x1D08U, 0xED81U, lvl / 0.55f)
      : lerp565(0xED81U, 0xD924U, (lvl - 0.55f) / 0.45f);

    int capR = 7;
    for (int dy = -capR; dy <= 0; dy++) {
      int halfSpan = (int)sqrtf((float)(capR * capR - dy * dy));
      gfx.drawFastHLine(cx - halfSpan, pivotY + dy, halfSpan * 2 + 1, 0x18C3U);
    }
    int innerR = 4;
    for (int dy = -innerR; dy <= 0; dy++) {
      int halfSpan = (int)sqrtf((float)(innerR * innerR - dy * dy));
      gfx.drawFastHLine(cx - halfSpan, pivotY + dy, halfSpan * 2 + 1, capCol);
    }

    // Мелкая аккуратная подпись VU METER внизу под полукругом (Font0 5x7)
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(0x2902U);
    gfx.drawString("VU METER", cx, y + 98);
  }

  inline void renderTopSection(LovyanGFX &gfx, const PlayerState &st) {
    gfx.fillScreen(BG_DARK);
    drawCenteredTitlebar(gfx, 0, "WINAMP", st.timeStr);

    drawBevelBox(gfx, 0, 14, 320, 111, BG_MID, false);
    drawLcdAndFullSpectrum(gfx, st);

    // Окно названия трека (классический Winamp: 108,20,205,22, шрифт 16, круговая бегущая строка)
    drawBevelBox(gfx, 108, 20, 205, 22, LCD_BG, true);
    gfx.setClipRect(111, 22, 199, 18);
    gfx.setTextColor(LCD_GRN);
    String marquee = (st.trackIndex > 0 ? (String(st.trackIndex) + ". ") : "") +
                     (st.artist.length() > 0 ? (st.artist + " - ") : "") + st.title;
    drawSkinMarquee(gfx, marquee, 16, 111, 31, 199);
    gfx.clearClipRect();

    drawBevelBox(gfx, 108, 46, 30, 14, LCD_BG, true);
    drawBevelBox(gfx, 168, 46, 26, 14, LCD_BG, true);
    gfx.setFont(&fonts::DejaVu12);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(LCD_GRN);
    gfx.drawString(st.bitrateKbps > 0 ? String(st.bitrateKbps) : "---", 123, 53);
    gfx.drawString(st.sampleRateHz > 0 ? String(st.sampleRateHz / 1000) : "--", 181, 53);

    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(TEXT_DIM);
    gfx.drawString("kbps", 141, 53);
    gfx.drawString("kHz", 197, 53);

    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(LCD_DIM);
    gfx.drawString("MONO", 264, 53);
    gfx.setTextColor(LCD_GRN);
    gfx.drawString("STEREO", 312, 53);

    drawBevelBox(gfx, 108, 65, 134, 14, BG_DARK, true);
    int volFill = map(constrain(st.volume, 0, 100), 0, 100, 0, 130);
    for (int x = 0; x < volFill; x += 2) {
      float t = (float)x / 130.0f;
      uint16_t c = (t < 0.55f)
        ? lerp565(LCD_GRN, TFT_YELLOW, t / 0.55f)
        : lerp565(TFT_YELLOW, TFT_RED, (t - 0.55f) / 0.45f);
      gfx.fillRect(110 + x, 67, 2, 10, c);
    }
    int vKnobX = 110 + constrain(volFill - 6, 0, 118);
    drawBevelBox(gfx, vKnobX, 66, 12, 12, BTN_FACE, false);

    gfx.setFont(&fonts::DejaVu12);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(GOLD_HI);
    String cntStr = (st.totalTracks > 0)
      ? (String(st.trackIndex) + "/" + String(st.totalTracks))
      : "0/0";
    gfx.drawString(cntStr, 312, 72);
    if (st.isFavorite) {
      gfx.setTextColor(0xFE60U);
      gfx.drawString("*", 252, 73);
    }

    // Классическая полоса прогресса Winamp (зелёная дорожка + золотой бегунок с насечками)
    drawBevelBox(gfx, 7, 88, 306, 11, BG_DARK, true);
    int knobX = 9;
    if (st.durationSec > 0) {
      float p = constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f);
      knobX = 9 + (int)(p * (302 - 22));
      if (knobX > 10) gfx.fillRect(9, 91, knobX - 9, 5, 0x04A2U);
    }
    drawBevelBox(gfx, knobX, 89, 22, 9, GOLD_HI, false);
    gfx.drawFastVLine(knobX + 10, 91, 5, GOLD_LO);
    gfx.drawFastVLine(knobX + 12, 91, 5, GOLD_LO);

    drawTransportBtn(gfx, 7,   103, 26, 17, 0, false);
    drawTransportBtn(gfx, 35,  103, 26, 17, 1, st.isPlaying);
    drawTransportBtn(gfx, 63,  103, 26, 17, 2, !st.isPlaying);
    drawTransportBtn(gfx, 91,  103, 26, 17, 3, false);
    drawTransportBtn(gfx, 119, 103, 26, 17, 4, false);

    String durStr = (st.durationSec > 0)
      ? (fmtTime(st.elapsedSec) + "/" + fmtTime(st.durationSec))
      : ("VOL " + String(st.volume) + "%");
    gfx.setFont(&fonts::DejaVu12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_ICE);
    gfx.drawString(durStr, 154, 112);

    if (st.weatherValid) {
      uint16_t tCol = (st.tempC < 0.0f) ? 0x653FU : (st.tempC > 26.0f ? 0xFD88U : 0x3693U);
      gfx.setTextDatum(lgfx::middle_right);
      gfx.setTextColor(tCol);
      gfx.drawString(fmtTemp(st.tempC), 312, 112);
    }
  }

  inline void renderPlaylistScreen(LovyanGFX &gfx, const PlayerState &st, const char* skinLabel) {
    gfx.fillScreen(BG_DARK);
    drawCenteredTitlebar(gfx, 0, skinLabel, st.timeStr);
    drawBevelBox(gfx, 0, 14, 320, 226, BG_MID, false);
    drawBevelBox(gfx, 6, 18, 308, 216, LCD_BG, true);

    const int visibleRows = 10;
    int startIdx = (st.selectedIndex / visibleRows) * visibleRows;
    setSkinFont(gfx, 12);

    for (int i = 0; i < visibleRows; i++) {
      int idx = startIdx + i;
      if (idx >= st.playlistCount || st.playlistItems == nullptr) break;
      int ry = 22 + i * 21;
      bool sel = (idx == st.selectedIndex);
      bool playing = (idx == st.playingIndex);

      if (sel) gfx.fillRect(9, ry, 296, 19, 0x1A68U);

      gfx.setTextDatum(lgfx::middle_left);
      gfx.setTextColor(playing ? GOLD_HI : (sel ? TFT_WHITE : LCD_GRN));
      String rowText = String(idx + 1) + ". " + st.playlistItems[idx];
      gfx.drawString(rowText.substring(0, 38), 13, ry + 9);

      if (st.playlistDurations != nullptr && st.playlistDurations[idx] > 0) {
        gfx.setTextDatum(lgfx::middle_right);
        gfx.setTextColor(playing ? GOLD_HI : TEXT_DIM);
        gfx.drawString(fmtTime(st.playlistDurations[idx]), 301, ry + 9);
      }
    }

    drawScrollbar(gfx, 308, 21, 210, st.playlistCount, visibleRows, st.selectedIndex, BG_DARK, GOLD_HI);
  }
} // namespace WA23

// ============================================================================
// СКИН 11 (winamp2): LEFT VU | ОБЛОЖКА ПО ЦЕНТРУ | RIGHT VU
// ============================================================================
void renderSkin11_Winamp2(LovyanGFX &gfx, const PlayerState &st) {
  if (st.isPlaylistMode) {
    WA23::renderPlaylistScreen(gfx, st, "WINAMP2 LIST");
    return;
  }

  WA23::renderTopSection(gfx, st);
  WA23::drawBevelBox(gfx, 0, 125, 320, 115, WA23::BG_MID, false);

  WA23::drawAnalogVuMeter(gfx, 5, 127, 102, 108, st.vuLeft);

  WA23::drawBevelBox(gfx, 109, 127, 102, 108, WA23::LCD_BG, true);
  drawAlbumCover(gfx, st, 110, 131, 100, 0x0120U, WA23::LCD_BG, WA23::GOLD_HI);

  WA23::drawAnalogVuMeter(gfx, 213, 127, 102, 108, st.vuRight);
}

// ============================================================================
// СКИН 12 (winamp3): ОБЛОЖКА СЛЕВА | LEFT VU | RIGHT VU
// ============================================================================
void renderSkin12_Winamp3(LovyanGFX &gfx, const PlayerState &st) {
  if (st.isPlaylistMode) {
    WA23::renderPlaylistScreen(gfx, st, "WINAMP3 LIST");
    return;
  }

  WA23::renderTopSection(gfx, st);
  WA23::drawBevelBox(gfx, 0, 125, 320, 115, WA23::BG_MID, false);

  WA23::drawBevelBox(gfx, 6, 127, 102, 108, WA23::LCD_BG, true);
  drawAlbumCover(gfx, st, 7, 131, 100, 0x0120U, WA23::LCD_BG, WA23::GOLD_HI);

  WA23::drawAnalogVuMeter(gfx, 111, 127, 100, 108, st.vuLeft);
  WA23::drawAnalogVuMeter(gfx, 214, 127, 100, 108, st.vuRight);
}

// ============================================================================
// СКИН 20 (кассета) И СКИНЫ 21/22 (ретро-радио) — новые ретро-скины
// ============================================================================
void renderSkin20_Cassette(LovyanGFX &gfx, const PlayerState &st) {
  Cassette::renderCassette(gfx, st);
}

void renderSkin21_RadioGreen(LovyanGFX &gfx, const PlayerState &st) {
  RadioSkin::renderRadio(gfx, st, RadioSkin::THEME_GREEN);
}

void renderSkin22_RadioAmber(LovyanGFX &gfx, const PlayerState &st) {
  RadioSkin::renderRadio(gfx, st, RadioSkin::THEME_AMBER);
}

// ============================================================================
// ГЛАВНЫЙ ДИСПЕТЧЕР ДОСТУПНЫХ СКИНОВ (ID 0, 1, 11, 12, 20, 21, 22)
// ============================================================================
void renderPlayerSkin(LovyanGFX &gfx, const PlayerState &st) {
  switch (st.skinId) {
    case 1:
      if (st.isPlaylistMode) renderSkin1_Playlist(gfx, st);
      else renderSkin1_Player(gfx, st);
      break;
    case 11:
      renderSkin11_Winamp2(gfx, st);
      break;
    case 12:
      renderSkin12_Winamp3(gfx, st);
      break;
    case 20:
      renderSkin20_Cassette(gfx, st);
      break;
    case 21:
      renderSkin21_RadioGreen(gfx, st);
      break;
    case 22:
      renderSkin22_RadioAmber(gfx, st);
      break;
    case 23:
      VintageRadioSkin::renderBaltika52(gfx, st);
      break;
    case 24:
      VintageRadioSkin::renderVefSpidola(gfx, st);
      break;
    case 25:
      VintageRadioSkin::renderZvezda54(gfx, st);
      break;
    case 26:
      MdsSkin::renderCyberOrbit(gfx, st);
      break;
    case 27:
      MatrixSkin::renderMatrix(gfx, st);
      break;
    case 0:
    default:
      if (st.isPlaylistMode) renderSkin0_Playlist(gfx, st);
      else renderSkin0_Studio(gfx, st);
      break;
  }
}