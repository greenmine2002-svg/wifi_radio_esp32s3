#pragma once
// ============================================================================
// СКИНЫ «РЕТРО-РАДИОПРИЁМНИК» (ID: 21 зелёный, ID: 22 янтарный) — только радио.
// Адаптировано из new skin/lovyangfx_320_240.cpp.
// Рисует напрямую в переданный LovyanGFX (спрайт canvas проекта).
// Тема выбирается перечислением RadioTheme.
// ============================================================================
#include <LovyanGFX.hpp>
#include <math.h>
#include <stdio.h>
#include "../player_skins.h"

namespace RadioSkin {

enum Theme {
  THEME_GREEN,   // Люминесцентная зелёная подсветка
  THEME_AMBER    // Тёплая ламповая жёлто-оранжевая подсветка
};

struct ThemePalette {
  uint16_t caseBg, bezelDark, scaleBg, scaleGlow, gridLine, borderBright,
           scaleMain, stationDim, trackBoxBg, trackBoxBdr, textPrimary,
           textSecondary, textMuted, needleCore, needleHalo,
           vuOnMain, vuOffMain, vuOnPeak, vuOffPeak;
};

inline ThemePalette getPalette(Theme theme) {
  if (theme == THEME_GREEN) {
    return ThemePalette{
      0x1082, 0x2104, 0x0962, 0x0A83, 0x0B84, 0x3FE8, 0x5FE9, 0x3EE7,
      0x18E2, 0x2B44, 0xFFE9, 0x9FE9, 0x4CE6, 0xE8E3, 0x6061,
      0x3FE5, 0x1242, 0xC104, 0x3881
    };
  }
  return ThemePalette{
    0x1082, 0x2104, 0x18C1, 0x31A1, 0x4222, 0xECA4, 0xFDE7, 0xDC85,
    0x2101, 0x6302, 0xFF51, 0xFE8A, 0xB465, 0xE8E3, 0x6061,
    0xECA4, 0x3141, 0xC104, 0x3881
  };
}

inline void drawTopStatusBar(LovyanGFX &gfx, const PlayerState &st, const ThemePalette &pal) {
  uint16_t wifiCol = (st.wifiRssi > -85) ? pal.textPrimary : 0x5AEB;
  gfx.fillCircle(14, 14, 1, wifiCol);
  gfx.drawArc(14, 14, 3, 4, 225, 315, wifiCol);
  gfx.drawArc(14, 14, 6, 7, 225, 315, (st.wifiRssi > -75) ? wifiCol : 0x39E7);
  gfx.drawArc(14, 14, 9, 10, 225, 315, (st.wifiRssi > -65) ? wifiCol : 0x39E7);

  char tempBuf[16];
  snprintf(tempBuf, sizeof(tempBuf), "%+dC", (int)roundf(st.tempC));
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(pal.textPrimary);
  gfx.setFont(&fonts::Font0);
  gfx.drawString(tempBuf, 28, 11);

  // Заголовок «INTERNET RADIO» — мелким шрифтом, чтобы не наезжал на время.
  gfx.setTextDatum(lgfx::middle_center);
  gfx.setFont(&fonts::Font0);
  gfx.drawString("INTERNET RADIO", 160, 11);

  char rightBuf[24];
  snprintf(rightBuf, sizeof(rightBuf), "%s VOL %d%%", st.timeStr.c_str(), st.volume);
  gfx.setTextDatum(lgfx::middle_right);
  gfx.setFont(&fonts::Font0);
  gfx.drawString(rightBuf, 312, 11);
}

inline void drawFullWidthVuMeter(LovyanGFX &gfx, int x, int y, int levelL, int levelR, const ThemePalette &pal) {
  const int totalSegs = 64;
  const int pitch = 4;
  int activeL = (int)(constrain((float)levelL / 100.0f, 0.0f, 1.0f) * totalSegs + 0.5f);
  int activeR = (int)(constrain((float)levelR / 100.0f, 0.0f, 1.0f) * totalSegs + 0.5f);

  for (int i = 0; i < totalSegs; i++) {
    int sx = x + i * pitch;
    bool isPeakZone = (i >= 52);
    uint16_t onCol  = isPeakZone ? pal.vuOnPeak  : pal.vuOnMain;
    uint16_t offCol = isPeakZone ? pal.vuOffPeak : pal.vuOffMain;
    gfx.fillRect(sx, y, 2, 5, (i < activeL) ? onCol : offCol);
    gfx.fillRect(sx, y + 9, 2, 5, (i < activeR) ? onCol : offCol);
  }
}

inline void renderRadio(LovyanGFX &gfx, const PlayerState &st, Theme theme) {
  const ThemePalette pal = getPalette(theme);

  // --- Окно из 7 станций вокруг текущей (пагинация) ---
  // Показываем до 7 станций на шкале. Окно сдвигается по 7, когда активная
  // станция выходит за правый край; красный указатель встаёт на активную.
  const int WINDOW = 7;
  int total = st.stationCount;
  int activeIdx = st.activeStationIndex;
  if (activeIdx < 0) activeIdx = 0;
  if (total > 0 && activeIdx >= total) activeIdx = total - 1;

  int winStart = 0;
  if (total > WINDOW) {
    winStart = (activeIdx / WINDOW) * WINDOW;
    if (winStart + WINDOW > total) winStart = total - WINDOW;
  }
  int winCount = (total > 0) ? min(WINDOW, total - winStart) : 0;

  // X-координаты станций на шкале (равномерно по всей ширине шкалы)
  const int scaleLeft = 38;
  const int scaleRight = 282;

  gfx.fillScreen(pal.caseBg);

  // Шкала: зазор от верха экрана до верха окна шкалы = 21px.
  gfx.fillRoundRect(4, 18, 312, 184, 7, pal.bezelDark);
  gfx.fillRoundRect(8, 21, 304, 178, 6, pal.scaleBg);
  gfx.drawRoundRect(9, 22, 302, 176, 5, pal.scaleGlow);
  gfx.drawRoundRect(10, 23, 300, 174, 4, pal.scaleGlow);

  for (int gx = 38; gx < 305; gx += 32) {
    gfx.drawFastVLine(gx, 23, 126, pal.gridLine);
  }
  for (int gy = 44; gy < 146; gy += 25) {
    gfx.drawFastHLine(10, gy, 300, pal.gridLine);
  }

  const int scaleY = 58;
  gfx.drawFastHLine(13, scaleY, 294, pal.scaleMain);

  for (int tx = 14; tx <= 306; tx += 3) {
    int idx = (tx - 14) / 3;
    int tickH = (idx % 10 == 0) ? 7 : ((idx % 5 == 0) ? 5 : 3);
    gfx.drawFastVLine(tx, scaleY - tickH, tickH, pal.scaleMain);
  }

  // Вычисляем X активной станции (по умолчанию центр)
  int activeX = 160;
  if (winCount > 0 && st.stationNames) {
    int rel = activeIdx - winStart;
    if (rel < 0) rel = 0;
    if (rel >= winCount) rel = winCount - 1;
    if (winCount == 1) {
      activeX = (scaleLeft + scaleRight) / 2;
    } else {
      activeX = scaleLeft + (int)roundf((float)rel / (float)(winCount - 1) * (scaleRight - scaleLeft));
    }
  }

  // Красная стрелка-визир на активной станции
  gfx.drawFastVLine(activeX - 1, 22, 126, pal.needleHalo);
  gfx.fillRect(activeX, 22, 2, 126, pal.needleCore);
  gfx.drawFastVLine(activeX + 2, 22, 126, pal.needleHalo);

  // Отрисовка станций из окна под углом ~60°
  if (winCount > 0 && st.stationNames) {
    const uint16_t TRANSPARENT_KEY = 0x0001;
    // Статический вспомогательный спрайт для поворота названий под углом.
    static LGFX_Sprite* labelSprite = nullptr;
    if (!labelSprite) {
      labelSprite = new LGFX_Sprite(&gfx);
      labelSprite->setColorDepth(16);
      labelSprite->createSprite(140, 22);
    }

    for (int i = 0; i < winCount; ++i) {
      int stationIdx = winStart + i;
      int sx;
      if (winCount == 1) {
        sx = (scaleLeft + scaleRight) / 2;
      } else {
        sx = scaleLeft + (int)roundf((float)i / (float)(winCount - 1) * (scaleRight - scaleLeft));
      }
      bool isActive = (stationIdx == activeIdx);
      // Названия станций на шкале — всегда белые в обоих скинах.
      uint16_t stCol = 0xFFFF;

      // Маркер-точка на шкале и отвод вниз
      gfx.fillCircle(sx, scaleY, 2, stCol);
      gfx.drawFastVLine(sx, scaleY + 2, 10, stCol);

      if (isActive) {
        gfx.drawCircle(sx, scaleY, 5, pal.textPrimary);
        gfx.drawFastHLine(sx - 8, scaleY, 17, pal.textPrimary);
      }

      // Первые два слова названия станции; длинные названия обрезаем до 11 знаков,
      // чтобы крайняя левая станция не выходила за левый край экрана.
      String name = st.stationNames[stationIdx];
      name.trim();
      int firstSpace = name.indexOf(' ');
      int secondSpace = (firstSpace >= 0) ? name.indexOf(' ', firstSpace + 1) : -1;
      if (secondSpace >= 0) name = name.substring(0, secondSpace);
      if (name.length() > 11) name = name.substring(0, 11);

      labelSprite->fillScreen(TRANSPARENT_KEY);
      labelSprite->setTextDatum(lgfx::middle_right);
      labelSprite->setTextColor(stCol, TRANSPARENT_KEY);
      setSkinFont(*labelSprite, 12);
      labelSprite->drawString(name, 138, 11);
      // Опущено на 16px ниже; последняя буква не доходит до оси шкалы на ~4px.
      labelSprite->pushRotateZoom(&gfx, sx - 12, scaleY + 66, -60.0f, 1.0f, 1.0f, TRANSPARENT_KEY);
    }
  }

  // Окно информации о треке (опущено на 4px ниже)
  gfx.fillRoundRect(13, 147, 294, 46, 4, pal.trackBoxBg);
  gfx.drawRoundRect(13, 147, 294, 46, 4, pal.trackBoxBdr);

  gfx.drawRect(16, 149, 42, 42, pal.borderBright);
  if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
    if (st.coverW == 40 && st.coverH == 40) {
      gfx.pushImage(17, 150, 40, 40, st.cover565);
    } else {
      uint16_t row[40];
      for (int dy = 0; dy < 40; ++dy) {
        int sy = dy * st.coverH / 40;
        for (int dx = 0; dx < 40; ++dx) {
          int sx = dx * st.coverW / 40;
          row[dx] = st.cover565[sy * st.coverW + sx];
        }
        gfx.pushImage(17, 150 + dy, 40, 1, row);
      }
    }
  } else {
    gfx.fillRect(17, 150, 40, 40, 0x2104);
    gfx.fillTriangle(17, 189, 32, 162, 46, 189, pal.scaleMain);
    gfx.fillTriangle(30, 189, 43, 168, 56, 189, pal.needleCore);
    gfx.fillCircle(26, 159, 4, pal.textPrimary);
  }

  const int textCenterX = 182;
  gfx.setTextDatum(lgfx::middle_center);

  // Название станции — шрифт 12px (на порядок ниже прежних 16px).
  const String activeName = st.stationName.length() ? st.stationName : "INTERNET RADIO";
  gfx.setTextColor(pal.textPrimary);
  setSkinFont(gfx, 12);
  gfx.drawString(activeName, textCenterX, 158);

  // Название трека — шрифт 12px (на порядок меньше прежних 16px).
  gfx.setTextColor(pal.textSecondary);
  setSkinFont(gfx, 12);
  String trackText = st.title.length() ? st.title : (st.artist.length() ? st.artist : "");
  if (trackText.length() == 0) trackText = "В эфире...";
  while (trackText.length() > 4 && gfx.textWidth(trackText) > 236) {
    trackText = trackText.substring(0, trackText.length() - 4) + "...";
  }
  gfx.drawString(trackText, textCenterX, 176);

  char techBuf[64];
  snprintf(techBuf, sizeof(techBuf), "%s   RSSI: %ddBm",
           st.codecInfo.length() ? st.codecInfo.c_str() : "MP3",
           st.wifiRssi);
  gfx.setTextColor(pal.textMuted);
  gfx.setFont(&fonts::Font0);
  gfx.drawString(techBuf, textCenterX, 190);

  gfx.drawRoundRect(8, 21, 304, 178, 6, pal.borderBright);

  gfx.fillRoundRect(8, 209, 304, 27, 4, pal.bezelDark);
  gfx.drawRoundRect(8, 209, 304, 27, 4, 0x2945);

  gfx.setTextDatum(lgfx::middle_center);
  gfx.setTextColor(0x9CD3);
  gfx.setFont(&fonts::Font0);
  gfx.drawString("LEVEL", 24, 218);
  gfx.drawString("dB", 24, 227);
  gfx.drawString("L", 40, 218);
  gfx.drawString("R", 40, 227);

  drawTopStatusBar(gfx, st, pal);
  drawFullWidthVuMeter(gfx, 46, 215, st.vuLeft, st.vuRight, pal);
}

} // namespace RadioSkin
