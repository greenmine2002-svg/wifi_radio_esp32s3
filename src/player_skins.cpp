#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <math.h>
#include "../player_skins.h"

// ============================================================================
// 1. СКИН 0: КЛАССИЧЕСКИЙ СТАНДАРТНЫЙ ВИД (ID: 0)
// ============================================================================
void renderSkin0_Classic(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x0883U, PANEL = 0x10C5U, BORDER = 0x2189U, PRIMARY = 0x3DFEU, GREEN = 0x262BU;
  gfx.fillScreen(BG);

  // Верхний статус-бар
  gfx.fillRect(0, 0, 320, 22, PANEL);
  gfx.drawFastHLine(0, 22, 320, BORDER);
  gfx.setTextSize(1);
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(0x94B2U, PANEL);
  gfx.drawString("WiFi:" + String(st.wifiRssi) + "  " + st.codecInfo, 8, 11);

  gfx.setTextDatum(lgfx::middle_right);
  gfx.setTextColor(PRIMARY, PANEL);
  String rightInfo = (st.weatherValid ? (fmtTemp(st.tempC) + "  ") : "") + st.timeStr;
  gfx.drawString(rightInfo, 312, 11);

  if (st.isPlaylistMode) {
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(PRIMARY, BG);
    gfx.drawString("PLAYLIST [" + String(st.selectedIndex + 1) + "/" + String(st.playlistCount) + "]", 10, 28);

    const int visibleRows = 7;
    int startIdx = (st.selectedIndex / visibleRows) * visibleRows;
    for (int i = 0; i < visibleRows; i++) {
      int idx = startIdx + i;
      if (idx >= st.playlistCount || st.playlistItems == nullptr) break;
      int ry = 44 + i * 26;
      bool sel = (idx == st.selectedIndex);
      bool playing = (idx == st.playingIndex);

      if (sel) {
        gfx.fillRect(8, ry, 298, 23, 0x1947U);
        gfx.drawRect(8, ry, 298, 23, PRIMARY);
      }

      gfx.setTextDatum(lgfx::middle_left);
      gfx.setTextColor(playing ? GREEN : (sel ? PRIMARY : 0x632CU));
      gfx.drawString(playing ? ">" : String(idx + 1) + ".", 14, ry + 11);

      gfx.setTextColor(sel ? TFT_WHITE : 0xC618U);
      gfx.drawString(st.playlistItems[idx].substring(0, 34), 34, ry + 11);

      if (st.playlistDurations != nullptr && st.playlistDurations[idx] > 0) {
        gfx.setTextDatum(lgfx::middle_right);
        gfx.setTextColor(sel ? PRIMARY : 0x632CU);
        gfx.drawString(fmtTime(st.playlistDurations[idx]), 300, ry + 11);
      }
    }
    drawScrollbar(gfx, 312, 44, 180, st.playlistCount, visibleRows, st.selectedIndex, PANEL, PRIMARY);
    return;
  }

  // Карточка трека
  gfx.fillRoundRect(10, 30, 300, 66, 6, PANEL);
  gfx.drawRoundRect(10, 30, 300, 66, 6, BORDER);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(PRIMARY, PANEL);
  gfx.drawString("TRACK " + String(st.trackIndex) + " / " + String(st.totalTracks), 20, 38);

  gfx.setTextSize(2);
  gfx.setTextColor(TFT_WHITE, PANEL);
  gfx.drawString(st.title.substring(0, 22), 20, 52);

  gfx.setTextSize(1);
  gfx.setTextColor(0x94B2U, PANEL);
  gfx.drawString((st.artist + " - " + st.album).substring(0, 44), 20, 76);

  // 16-полосный спектр по центру
  gfx.fillRoundRect(10, 104, 300, 66, 6, PANEL);
  gfx.drawRoundRect(10, 104, 300, 66, 6, BORDER);
  for (int i = 0; i < 16; i++) {
    int bx = 18 + i * 18;
    int h = map(constrain((int)st.spectrum[i], 0, 100), 0, 100, 3, 50);
    uint16_t col = (h > 40) ? 0xFD20U : PRIMARY;
    gfx.fillRect(bx, 162 - h, 12, h, col);
    int pk = map(constrain((int)st.spectrumPeaks[i], 0, 100), 0, 100, 3, 50);
    gfx.fillRect(bx, 160 - pk, 12, 2, TFT_WHITE);
  }

  // Прогресс-бар и нижняя строка статуса
  gfx.fillRect(10, 180, 300, 6, 0x1947U);
  if (st.durationSec > 0) {
    int pw = map(constrain(st.elapsedSec, 0, st.durationSec), 0, st.durationSec, 0, 300);
    gfx.fillRect(10, 180, pw, 6, GREEN);
  }

  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(TFT_WHITE, BG);
  gfx.drawString(fmtTime(st.elapsedSec) + " / " + fmtTime(st.durationSec), 10, 202);

  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(st.isPlaying ? GREEN : 0xFD20U, BG);
  gfx.drawString(st.isPlaying ? "PLAYING" : "PAUSED", 160, 202);

  gfx.setTextDatum(lgfx::middle_right);
  gfx.setTextColor(PRIMARY, BG);
  gfx.drawString("VOL " + String(st.volume) + "%", 310, 202);
}

// ============================================================================
// 2. СКИН 1: MODERN COVER + SPECTRUM + PLAYLIST (ID: 1)
// ============================================================================
void renderSkin1_Player(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x1082U, CARD = 0x18E3U, ACCENT = 0xFD20U, CYAN = 0x07FFU;
  gfx.fillScreen(BG);

  gfx.fillRect(0, 0, 320, 24, CARD);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(TFT_LIGHTGREY, CARD);
  gfx.setTextSize(1);
  gfx.drawString("WiFi:" + String(st.wifiRssi) + "  " + st.codecInfo, 8, 8);

  gfx.setTextDatum(lgfx::top_right);
  gfx.setTextColor(ACCENT, CARD);
  gfx.drawString(fmtTemp(st.tempC) + "  " + st.timeStr + "  VOL " + String(st.volume) + "%", 312, 8);

  drawAlbumCover(gfx, st, 12, 34, 116, 0x0000U, CARD, ACCENT);

  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(TFT_WHITE, BG);
  gfx.setTextSize(2);
  gfx.drawString(st.title.substring(0, 14), 140, 36);

  gfx.setTextSize(1);
  gfx.setTextColor(TFT_LIGHTGREY, BG);
  gfx.drawString(st.artist.substring(0, 28), 140, 60);
  gfx.drawString("Альбом: " + st.album.substring(0, 20), 140, 74);

  for (int i = 0; i < 16; i++) {
    int h = map(st.spectrum[i], 0, 100, 2, 48);
    gfx.fillRect(140 + i * 10, 148 - h, 7, h, (i % 2 == 0) ? CYAN : ACCENT);
  }

  gfx.drawFastHLine(12, 166, 296, 0x39E7U);
  if (st.durationSec > 0) {
    int pw = map(st.elapsedSec, 0, st.durationSec, 0, 296);
    gfx.fillRect(12, 165, pw, 3, ACCENT);
  }
  gfx.setTextColor(TFT_LIGHTGREY, BG);
  gfx.drawString(fmtTime(st.elapsedSec) + " / " + fmtTime(st.durationSec), 12, 182);
  drawTransportIcons(gfx, 190, 186, st.isPlaying, TFT_WHITE);
}

void renderSkin1_Playlist(LovyanGFX &gfx, const PlayerState &st) {
  const uint16_t BG = 0x1082U, CARD = 0x18E3U, ACCENT = 0xFD20U, CYAN = 0x07FFU;
  gfx.fillScreen(BG);

  gfx.fillRect(0, 0, 320, 24, CARD);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(CYAN, CARD);
  gfx.setTextSize(1);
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
  constexpr uint16_t BG_DARK   = 0x18E5U;
  constexpr uint16_t BG_MID    = 0x2988U;
  constexpr uint16_t BTN_FACE  = 0x426DU;
  constexpr uint16_t BEVEL_HI  = 0x7414U;
  constexpr uint16_t BEVEL_LO  = 0x10A3U;
  constexpr uint16_t LCD_BG    = 0x0862U;
  constexpr uint16_t LCD_GRN   = 0x1FC9U;
  constexpr uint16_t LCD_DIM   = 0x1A44U;
  constexpr uint16_t GOLD_HI   = 0xFECDU;
  constexpr uint16_t GOLD_LO   = 0xBC44U;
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
    gfx.setTextSize(1);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(GOLD_HI, BG_DARK);
    gfx.drawString(title, 160, y + 7);

    int tw = gfx.textWidth(title);
    int leftEnd = 160 - tw / 2 - 6;
    int rightStart = 160 + tw / 2 + 6;
    int rightEnd = rightText.length() > 0 ? 276 : 314;

    for (int ly = y + 4; ly <= y + 9; ly += 2) {
      if (leftEnd > 6) gfx.drawFastHLine(6, ly, leftEnd - 6, GOLD_LO);
      if (rightEnd > rightStart) gfx.drawFastHLine(rightStart, ly, rightEnd - rightStart, GOLD_LO);
    }

    if (rightText.length() > 0) {
      gfx.setTextDatum(lgfx::middle_right);
      gfx.setTextColor(COL_ICE, BG_DARK);
      gfx.drawString(rightText, 314, y + 7);
    }
  }

  inline void drawLcdAndFullSpectrum(LovyanGFX &gfx, const PlayerState &st) {
    drawBevelBox(gfx, 6, 18, 96, 61, LCD_BG, true);

    if (st.isPlaying) {
      gfx.fillRect(11, 23, 2, 9, LCD_GRN);
      gfx.fillRect(13, 25, 2, 5, LCD_GRN);
      gfx.fillRect(15, 27, 2, 1, LCD_GRN);
    } else {
      gfx.fillRect(11, 23, 2, 9, GOLD_HI);
      gfx.fillRect(15, 23, 2, 9, GOLD_HI);
    }

    gfx.setTextSize(1);
    gfx.setFont(&fonts::DejaVu12);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(LCD_GRN, LCD_BG);
    gfx.drawString(fmtTime(st.elapsedSec), 97, 29);
    gfx.setFont(nullptr);

    constexpr int spectrumSegments = 8;
    constexpr int spectrumSegH = 4;
    const int baseY = 75;
    for (int i = 0; i < 8; i++) {
      int bx = 8 + i * 12;
      int level = ((int)st.spectrum[i * 2] + (int)st.spectrum[i * 2 + 1]) / 2;
      int peak = ((int)st.spectrumPeaks[i * 2] + (int)st.spectrumPeaks[i * 2 + 1]) / 2;
      int activeSegs = map(constrain(level, 0, 100), 0, 100, 0, spectrumSegments);

      for (int seg = 0; seg < activeSegs; ++seg) {
        float ratio = (float)seg / (float)(spectrumSegments - 1);
        uint16_t col = (ratio < 0.6f) ? LCD_GRN : (ratio < 0.85f ? TFT_YELLOW : TFT_RED);
        gfx.fillRect(bx, baseY - (seg + 1) * spectrumSegH, 10, spectrumSegH, col);
      }

      int peakSeg = map(constrain(peak, 0, 100), 0, 100, 0, spectrumSegments - 1);
      if (peak > 1) {
        gfx.fillRect(bx, baseY - (peakSeg + 1) * spectrumSegH, 10, 2, TFT_WHITE);
      }
    }
  }

  inline void drawTransportBtn(LovyanGFX &gfx, int x, int y, int w, int h, int type, bool active) {
    drawBevelBox(gfx, x, y, w, h, active ? 0x5330U : BTN_FACE, active);
    int cx = x + w / 2 + (active ? 1 : 0);
    int cy = y + h / 2 + (active ? 1 : 0);
    uint16_t col = active ? GOLD_HI : 0xDF3EU;

    if (type == 0) {
      gfx.fillRect(cx - 5, cy - 3, 2, 7, col);
      gfx.fillTriangle(cx - 2, cy, cx + 2, cy - 3, cx + 2, cy + 3, col);
    } else if (type == 1) {
      gfx.fillTriangle(cx - 2, cy - 4, cx - 2, cy + 4, cx + 3, cy, col);
    } else if (type == 2) {
      gfx.fillRect(cx - 3, cy - 3, 2, 7, col);
      gfx.fillRect(cx + 1, cy - 3, 2, 7, col);
    } else if (type == 3) {
      gfx.fillRect(cx - 3, cy - 3, 7, 7, col);
    } else if (type == 4) {
      gfx.fillTriangle(cx - 3, cy - 3, cx - 3, cy + 3, cx + 1, cy, col);
      gfx.fillRect(cx + 2, cy - 3, 2, 7, col);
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

    gfx.setTextSize(1);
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

    // Подпись VU METER внизу под полукругом
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(0x2902U);
    gfx.drawString("VU METER", cx, y + 97);
  }

  inline void renderTopSection(LovyanGFX &gfx, const PlayerState &st) {
    gfx.fillScreen(BG_DARK);
    drawCenteredTitlebar(gfx, 0, "WINAMP", st.timeStr);

    drawBevelBox(gfx, 0, 14, 320, 111, BG_MID, false);
    drawLcdAndFullSpectrum(gfx, st);

    drawBevelBox(gfx, 108, 18, 206, 22, LCD_BG, true);
    gfx.setClipRect(111, 20, 200, 18);
    gfx.setTextSize(1);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(LCD_GRN, LCD_BG);
    String marquee = (st.trackIndex > 0 ? (String(st.trackIndex) + ". ") : "") +
                     (st.artist.length() > 0 ? (st.artist + " - ") : "") + st.title;
    gfx.drawString(marquee, 113, 29);
    gfx.clearClipRect();

    drawBevelBox(gfx, 108, 46, 30, 14, LCD_BG, true);
    drawBevelBox(gfx, 168, 46, 26, 14, LCD_BG, true);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(LCD_GRN, LCD_BG);
    gfx.drawString(st.bitrateKbps > 0 ? String(st.bitrateKbps) : "---", 123, 53);
    gfx.drawString(st.sampleRateHz > 0 ? String(st.sampleRateHz / 1000) : "--", 181, 53);

    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(TEXT_DIM, BG_MID);
    gfx.drawString("kbps", 141, 53);
    gfx.drawString("kHz", 197, 53);

    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(LCD_DIM, BG_MID);
    gfx.drawString("MONO", 264, 53);
    gfx.setTextColor(LCD_GRN, BG_MID);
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

    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(GOLD_HI, BG_MID);
    String cntStr = (st.totalTracks > 0)
      ? (String(st.trackIndex) + "/" + String(st.totalTracks))
      : "0/0";
    gfx.drawString(cntStr, 312, 72);
    if (st.isFavorite) {
      gfx.setTextColor(0xFE60U, BG_MID);
      gfx.drawString("*", 252, 73);
    }

    drawBevelBox(gfx, 6, 85, 308, 12, BG_DARK, true);
    int pFill = 0;
    if (st.durationSec > 0) {
      pFill = map(constrain(st.elapsedSec, 0, st.durationSec), 0, st.durationSec, 0, 284);
    }
    if (pFill > 0) gfx.fillRect(8, 87, pFill, 8, GOLD_LO);
    int pKnobX = 8 + constrain(pFill, 0, 284);
    drawBevelBox(gfx, pKnobX, 86, 20, 10, BTN_FACE, false);
    gfx.fillRect(pKnobX + 9, 88, 2, 6, GOLD_HI);

    drawTransportBtn(gfx, 7,   103, 26, 17, 0, false);
    drawTransportBtn(gfx, 35,  103, 26, 17, 1, st.isPlaying);
    drawTransportBtn(gfx, 63,  103, 26, 17, 2, !st.isPlaying);
    drawTransportBtn(gfx, 91,  103, 26, 17, 3, false);
    drawTransportBtn(gfx, 119, 103, 26, 17, 4, false);

    String durStr = (st.durationSec > 0)
      ? (fmtTime(st.elapsedSec) + "/" + fmtTime(st.durationSec))
      : ("VOL " + String(st.volume) + "%");
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(COL_ICE, BG_MID);
    gfx.drawString(durStr, 154, 112);

    if (st.weatherValid) {
      uint16_t tCol = (st.tempC < 0.0f) ? 0x653FU : (st.tempC > 26.0f ? 0xFD88U : 0x3693U);
      gfx.setTextDatum(lgfx::middle_right);
      gfx.setTextColor(tCol, BG_MID);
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
    gfx.setTextSize(1);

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
// ГЛАВНЫЙ ДИСПЕТЧЕР ДОСТУПНЫХ СКИНОВ (ID 0, 1, 11, 12)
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
    case 0:
    default:
      renderSkin0_Classic(gfx, st);
      break;
  }
}