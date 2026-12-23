#pragma once
// ============================================================================
// СКИН «АУДИОКАССЕТА» (ID: 20) — ретро-кассета для всех источников.
// Адаптирован из new skin/esp32_lovyangfx_320_240.cpp.
// Рисует напрямую в переданный LovyanGFX (спрайт canvas проекта), без
// внутренних спрайтов — совместимо с текущим механизмом отрисовки плеера.
// ============================================================================
#include <LovyanGFX.hpp>
#include <math.h>
#include <stdio.h>
#include "player_skins.h"

namespace Cassette {

// Палитра винтажной кассеты в формате RGB565
static constexpr uint16_t COL_SHELL_DARK   = 0x1082; // #101010 Тёмный пластик корпуса
static constexpr uint16_t COL_SHELL_MID    = 0x2104; // #212021 Рельеф нижней трапеции
static constexpr uint16_t COL_SHELL_EDGE   = 0x39E7; // #3A3C3A Блик фаски корпуса
static constexpr uint16_t COL_LABEL_CREAM  = 0xF79C; // #F7F3E6 Кремовая бумага наклейки
static constexpr uint16_t COL_LABEL_LINE   = 0xCE59; // #CECBCE Линии разметки
static constexpr uint16_t COL_STRIPE_GOLD  = 0xD4A6; // #D69631 Охристо-золотая полоса
static constexpr uint16_t COL_STRIPE_RED   = 0xC245; // #C54929 Терракотово-красная полоса
static constexpr uint16_t COL_INK_DARK     = 0x18E3; // #181C18 Тёмные чернила текста
static constexpr uint16_t COL_REEL_HUB     = 0xE6D7; // #E6D9BD Кремовый пластик зубцов
static constexpr uint16_t COL_TAPE_BROWN   = 0x51A2; // #523410 Магнитная плёнка
static constexpr uint16_t COL_BLACK_DEEP   = 0x0841; // #080808 Глубокий чёрный фон

inline void drawTapeSpool(LovyanGFX &s, int cx, int cy, int outerR) {
  s.fillCircle(cx, cy, 34, COL_BLACK_DEEP);
  s.fillCircle(cx, cy, outerR, COL_TAPE_BROWN);
  s.drawCircle(cx, cy, outerR, 0x72A4);
  if (outerR > 26) {
    s.drawCircle(cx, cy, outerR - 4, 0x3901);
  }
}

inline void drawReelHub(LovyanGFX &s, int cx, int cy, float angle) {
  s.drawCircle(cx, cy, 22, COL_SHELL_EDGE);
  s.fillCircle(cx, cy, 20, COL_BLACK_DEEP);
  s.fillCircle(cx, cy, 18, COL_REEL_HUB);
  s.fillCircle(cx, cy, 13, COL_BLACK_DEEP);

  for (int i = 0; i < 6; i++) {
    float a = angle + i * (TWO_PI / 6.0f);
    int x1 = cx + (int)(cosf(a) * 10.5f);
    int y1 = cy + (int)(sinf(a) * 10.5f);
    int x2 = cx + (int)(cosf(a) * 14.5f);
    int y2 = cy + (int)(sinf(a) * 14.5f);
    s.drawLine(x1, y1, x2, y2, COL_REEL_HUB);
    s.drawLine(x1 + 1, y1, x2 + 1, y2, COL_REEL_HUB);
  }

  s.fillCircle(cx, cy, 7, COL_SHELL_MID);
  s.drawCircle(cx, cy, 7, 0x6B4D);
  s.fillCircle(cx, cy, 3, 0x0000);
}

inline void drawVuMeter(LovyanGFX &s, int x, int y, int levelL, int levelR) {
  s.setTextDatum(lgfx::middle_right);
  s.setTextColor(0x9CD3);
  s.setFont(&fonts::Font0);
  s.drawString("L", x - 4, y + 2);
  s.drawString("R", x - 4, y + 9);

  const int segments = 8;
  int activeL = (int)(constrain((float)levelL / 100.0f, 0.0f, 1.0f) * segments + 0.5f);
  int activeR = (int)(constrain((float)levelR / 100.0f, 0.0f, 1.0f) * segments + 0.5f);

  for (int i = 0; i < segments; i++) {
    int sx = x + i * 9;
    uint16_t onCol, offCol;
    if (i < 4) {
      onCol = 0x2FE4;  // Зелёный сегмент
      offCol = 0x0980;
    } else if (i < 6) {
      onCol = 0xFEA0;  // Жёлто-янтарный сегмент
      offCol = 0x3140;
    } else {
      onCol = 0xF986;  // Красный пиковый сегмент
      offCol = 0x3800;
    }
    s.fillRoundRect(sx, y, 7, 4, 1, (i < activeL) ? onCol : offCol);
    s.fillRoundRect(sx, y + 7, 7, 4, 1, (i < activeR) ? onCol : offCol);
  }

  s.setTextDatum(lgfx::middle_center);
  s.setTextColor(0x9CD3);
  s.drawString("LEVEL dB", x + 34, y + 17);
}

inline void renderCassette(LovyanGFX &gfx, const PlayerState &state) {
  static float reelAngle = 0.0f;
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (state.isPlaying && lastMs > 0) {
    float dt = (now - lastMs) / 1000.0f;
    reelAngle += dt * 1.6f;
    if (reelAngle > TWO_PI) reelAngle -= TWO_PI;
  }
  lastMs = now;

  float progress = 0.0f;
  if (state.durationSec > 0) {
    progress = (float)state.elapsedSec / (float)state.durationSec;
    if (progress > 1.0f) progress = 1.0f;
    if (progress < 0.0f) progress = 0.0f;
  }

  int leftTapeR  = 34 - (int)(progress * 11.0f);
  int rightTapeR = 23 + (int)(progress * 11.0f);

  gfx.fillScreen(COL_SHELL_DARK);

  gfx.drawFastHLine(0, 2, 320, COL_SHELL_EDGE);
  gfx.drawFastHLine(0, 4, 320, COL_BLACK_DEEP);

  gfx.fillRoundRect(6, 7, 308, 186, 8, COL_LABEL_CREAM);
  gfx.drawRoundRect(6, 7, 308, 186, 8, COL_SHELL_EDGE);

  gfx.fillRect(7, 114, 306, 78, COL_BLACK_DEEP);

  gfx.fillRect(7, 81, 306, 11, COL_STRIPE_GOLD);
  gfx.fillRect(7, 92, 306, 11, COL_STRIPE_RED);
  gfx.fillRect(7, 106, 306, 4, COL_STRIPE_RED);
  gfx.fillRect(7, 113, 306, 3, COL_STRIPE_RED);

  gfx.fillRoundRect(13, 13, 62, 62, 4, COL_LABEL_CREAM);
  gfx.drawRoundRect(13, 13, 62, 62, 4, COL_INK_DARK);
  if (state.cover565 && state.coverW > 0 && state.coverH > 0) {
    if (state.coverW == 56 && state.coverH == 56) {
      gfx.pushImage(16, 16, 56, 56, state.cover565);
    } else {
      uint16_t row[56];
      for (int dy = 0; dy < 56; ++dy) {
        int sy = dy * state.coverH / 56;
        for (int dx = 0; dx < 56; ++dx) {
          int sx = dx * state.coverW / 56;
          row[dx] = state.cover565[sy * state.coverW + sx];
        }
        gfx.pushImage(16, 16 + dy, 56, 1, row);
      }
    }
  } else {
    gfx.fillRect(16, 16, 56, 56, COL_SHELL_MID);
    gfx.fillTriangle(16, 71, 38, 36, 58, 71, COL_STRIPE_GOLD);
    gfx.fillTriangle(34, 71, 53, 44, 71, 71, COL_STRIPE_RED);
    gfx.fillCircle(29, 29, 6, COL_LABEL_CREAM);
  }

  gfx.drawRoundRect(82, 13, 20, 21, 3, COL_INK_DARK);
  gfx.setTextColor(COL_INK_DARK);
  gfx.setTextDatum(lgfx::middle_center);
  setSkinFont(gfx, 16);
  gfx.drawString("A", 92, 23);

  gfx.drawFastHLine(107, 34, 199, COL_LABEL_LINE);
  gfx.drawFastHLine(82, 54, 224, COL_LABEL_LINE);

  gfx.setTextColor(COL_INK_DARK);
  gfx.setTextDatum(lgfx::middle_left);
  setSkinFont(gfx, 16);

  String mainTitle;
  if (state.artist.length() && state.title.length()) {
    mainTitle = state.artist + " - " + state.title;
  } else if (state.title.length()) {
    mainTitle = state.title;
  } else if (state.artist.length()) {
    mainTitle = state.artist;
  } else {
    mainTitle = "TRACK";
  }

  // Вывод названия трека в 1 или 2 строки (вторая строка — в пустой полосе y=44).
  // При переполнении 2-й строки включается плавная круговая прокрутка.
  const int line1MaxW = 196;
  const int line2MaxW = 222;
  if (gfx.textWidth(mainTitle) <= line1MaxW) {
    gfx.setClipRect(108, 12, 198, 22);
    gfx.drawString(mainTitle, 108, 23);
    gfx.clearClipRect();
  } else {
    String line1, line2;
    int sep = mainTitle.indexOf(" - ");
    if (sep > 0) {
      String leftPart = mainTitle.substring(0, sep);
      leftPart.trim();
      if (leftPart.length() > 0 && gfx.textWidth(leftPart) <= line1MaxW) {
        line1 = leftPart;
        line2 = mainTitle.substring(sep + 3);
        line2.trim();
      }
    }
    if (line1.length() == 0) {
      // Разбиваем по словам (пробел, '_' или '-') безопасно для UTF-8
      int len = (int)mainTitle.length();
      int cutPos = -1;
      for (int i = 0; i < len; ++i) {
        char ch = mainTitle[i];
        if (ch == ' ' || ch == '_' || ch == '-') {
          if (i > 0 && gfx.textWidth(mainTitle.substring(0, i)) <= line1MaxW) {
            cutPos = i;
          } else if (i > 0) {
            break;
          }
        }
      }
      if (cutPos <= 0) {
        // Первое слово длиннее первой строки — режем по целым UTF-8 символам
        int i = 0;
        while (i < len) {
          uint8_t c = (uint8_t)mainTitle[i];
          int cl = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
          if (i + cl > len) cl = len - i;
          if (gfx.textWidth(mainTitle.substring(0, i + cl)) > line1MaxW && i > 0) break;
          i += cl;
        }
        cutPos = max(1, i);
      }
      line1 = mainTitle.substring(0, cutPos);
      line1.trim();
      int nextStart = cutPos;
      if (nextStart < len && (mainTitle[nextStart] == ' ' || mainTitle[nextStart] == '_' || mainTitle[nextStart] == '-')) {
        nextStart++;
      }
      line2 = mainTitle.substring(nextStart);
      line2.trim();
    }
    gfx.setClipRect(108, 12, 198, 22);
    gfx.drawString(line1, 108, 23);
    gfx.clearClipRect();
    if (line2.length() > 0) {
      gfx.setClipRect(82, 34, 224, 20);
      if (gfx.textWidth(line2) <= line2MaxW) {
        gfx.drawString(line2, 82, 44);
      } else {
        drawSkinMarquee(gfx, line2, 16, 82, 44, line2MaxW);
      }
      gfx.clearClipRect();
    }
  }

  char trackBuf[16];
  snprintf(trackBuf, sizeof(trackBuf), "%02d / %02d", state.trackIndex, state.totalTracks);
  setSkinFont(gfx, 12);
  gfx.setTextDatum(lgfx::middle_left);
  gfx.drawString(trackBuf, 82, 66);

  gfx.setTextDatum(lgfx::middle_right);
  gfx.drawString(state.codecInfo.length() ? state.codecInfo : "FLAC", 306, 66);

  gfx.fillRoundRect(58, 98, 204, 72, 36, COL_INK_DARK);
  gfx.drawRoundRect(58, 98, 204, 72, 36, COL_SHELL_EDGE);
  gfx.drawRoundRect(59, 99, 202, 70, 35, 0x0000);

  gfx.setTextDatum(lgfx::middle_right);
  gfx.setTextColor(0x9CD3);
  gfx.setFont(&fonts::Font0);
  gfx.drawString("COMPACT CASSETTE", 304, 182);

  gfx.fillRect(0, 217, 320, 23, COL_SHELL_DARK);
  gfx.fillTriangle(46, 239, 58, 218, 58, 239, COL_SHELL_MID);
  gfx.fillRect(58, 218, 204, 22, COL_SHELL_MID);
  gfx.fillTriangle(262, 218, 274, 239, 262, 239, COL_SHELL_MID);
  gfx.drawLine(46, 239, 58, 218, COL_SHELL_EDGE);
  gfx.drawFastHLine(58, 218, 204, COL_SHELL_EDGE);
  gfx.drawLine(262, 218, 274, 239, COL_SHELL_EDGE);

  gfx.fillCircle(160, 229, 6, COL_BLACK_DEEP);
  gfx.drawCircle(160, 229, 6, COL_SHELL_EDGE);
  gfx.drawFastHLine(157, 229, 7, 0x5AEB);
  gfx.drawFastVLine(160, 226, 7, 0x5AEB);

  drawTapeSpool(gfx, 86, 134, leftTapeR);
  drawTapeSpool(gfx, 234, 134, rightTapeR);

  const int wx = 123, wy = 112, ww = 74, wh = 44;
  gfx.fillRoundRect(wx, wy, ww, wh, 4, 0x10A2);

  int leftEdge = 86 + leftTapeR + 12;
  if (leftEdge > wx + 2) {
    int w = min(leftEdge - wx, 34);
    gfx.fillRect(wx + 1, wy + 1, w, wh - 2, COL_TAPE_BROWN);
    gfx.drawFastVLine(wx + w, wy + 1, wh - 2, 0x8366);
    gfx.fillRect(wx + 1, wy + 6, 4, wh - 12, COL_LABEL_LINE);
  }

  int rightEdge = 234 - rightTapeR - 12;
  if (rightEdge < wx + ww - 2) {
    int w = min((wx + ww) - rightEdge, 34);
    gfx.fillRect(wx + ww - w - 1, wy + 1, w, wh - 2, COL_TAPE_BROWN);
    gfx.drawFastVLine(wx + ww - w - 1, wy + 1, wh - 2, 0x8366);
    gfx.fillRect(wx + ww - 5, wy + 6, 4, wh - 12, COL_LABEL_LINE);
  }

  gfx.drawRoundRect(wx, wy, ww, wh, 4, COL_SHELL_EDGE);

  gfx.fillRoundRect(wx + 6, wy + 14, ww - 12, 16, 3, COL_BLACK_DEEP);
  gfx.drawRoundRect(wx + 6, wy + 14, ww - 12, 16, 3, 0x4208);

  char timeStr[20];
  snprintf(timeStr, sizeof(timeStr), "%02d:%02d / %02d:%02d",
           state.elapsedSec / 60, state.elapsedSec % 60,
           state.durationSec / 60, state.durationSec % 60);
  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(0xFFFF);
  gfx.setFont(&fonts::Font0);
  gfx.drawString(timeStr, wx + ww / 2, wy + 22);

  drawReelHub(gfx, 86, 134, reelAngle);
  drawReelHub(gfx, 234, 134, reelAngle * 1.08f);

  drawVuMeter(gfx, 128, 179, state.vuLeft, state.vuRight);

  uint16_t wifiCol = (state.wifiRssi > -85) ? 0xDEFB : 0x5AEB;
  gfx.fillCircle(18, 210, 1, wifiCol);
  gfx.drawArc(18, 210, 3, 4, 225, 315, wifiCol);
  gfx.drawArc(18, 210, 6, 7, 225, 315, (state.wifiRssi > -75) ? wifiCol : 0x4208);
  gfx.drawArc(18, 210, 9, 10, 225, 315, (state.wifiRssi > -65) ? wifiCol : 0x4208);

  // Слева внизу — Wi-Fi + часы, справа внизу — погода
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(0xDEFB);
  setSkinFont(gfx, 16);
  gfx.drawString(state.timeStr, 30, 207);

  if (state.weatherValid) {
    int tempInt = (int)roundf(state.tempC);
    char tempBuf[16];
    snprintf(tempBuf, sizeof(tempBuf), "%+dC", tempInt);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(0xDEFB);
    gfx.drawString(tempBuf, 308, 207);
  }
}

} // namespace Cassette
