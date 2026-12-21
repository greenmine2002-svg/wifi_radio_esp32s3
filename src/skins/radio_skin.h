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
#include "player_skins.h"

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

// Регистронезависимое сравнение слова с «Радио» (кириллица в UTF-8:
// String::toLowerCase() в Arduino не понижает регистр кириллицы).
// Поддерживает «Радио», «радио», «РАДИО» и смешанный регистр.
inline bool isRadioWord(const String& word) {
  // «Радио» в Unicode: Р U+0420, а U+0430, д U+0434, и U+0438, о U+043E.
  // Допустимые варианты для каждой буквы (верхний/нижний регистр).
  static const uint32_t variants[5][2] = {
    { 0x0420, 0x0440 }, // Р р
    { 0x0410, 0x0430 }, // А а
    { 0x0414, 0x0434 }, // Д д
    { 0x0418, 0x0438 }, // И и
    { 0x041E, 0x043E }  // О о
  };
  // Разбираем слово по кодовым точкам UTF-8.
  size_t i = 0, n = word.length();
  int letter = 0;
  while (i < n && letter < 5) {
    uint8_t c = (uint8_t)word[i];
    uint32_t cp;
    if (c < 0x80) { cp = c; i += 1; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < n) {
      cp = ((uint32_t)(c & 0x1F) << 6) | ((uint8_t)word[i + 1] & 0x3F); i += 2;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < n) {
      cp = ((uint32_t)(c & 0x0F) << 12) | (((uint8_t)word[i + 1] & 0x3F) << 6) | ((uint8_t)word[i + 2] & 0x3F); i += 3;
    } else { return false; }
    if (cp != variants[letter][0] && cp != variants[letter][1]) return false;
    letter++;
  }
  return letter == 5 && i == n;
}

// Обрезка строки UTF-8 до maxChars символов (не байт: кириллица — 2 байта,
// а String::substring() в Arduino режет по байтам и «ломает» слова).
inline String truncateUtf8(const String& s, size_t maxChars) {
  size_t i = 0, n = s.length(), chars = 0;
  while (i < n && chars < maxChars) {
    uint8_t c = (uint8_t)s[i];
    if (c < 0x80) i += 1;
    else if ((c & 0xE0) == 0xC0) i += 2;
    else if ((c & 0xF0) == 0xE0) i += 3;
    else if ((c & 0xF8) == 0xF0) i += 4;
    else i += 1;
    if (i > n) i = n;
    chars++;
  }
  return (i < n) ? s.substring(0, i) : s;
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

  // X-координаты станций на шкале (угол -63°, сдвиг от красной линии -5px)
  const int scaleLeft = 62;
  const int scaleRight = 305;

  gfx.fillScreen(pal.caseBg);

  // Шкала: зазор от верха экрана до верха окна шкалы = 21px.
  // Окно шкалы расширено до нижнего края экрана (VU-метр убран).
  gfx.fillRoundRect(4, 18, 312, 218, 7, pal.bezelDark);      // 18..236
  gfx.fillRoundRect(8, 21, 304, 212, 6, pal.scaleBg);        // 21..233
  gfx.drawRoundRect(8, 21, 304, 212, 6, pal.borderBright);   // внешняя рамка шкалы
  gfx.drawRoundRect(9, 22, 302, 210, 5, pal.scaleGlow);      // 22..232
  gfx.drawRoundRect(10, 23, 300, 208, 4, pal.scaleGlow);     // 23..231

  for (int gx = 38; gx < 305; gx += 32) {
    gfx.drawFastVLine(gx, 23, 208, pal.gridLine);            // 23..231
  }
  for (int gy = 44; gy < 230; gy += 25) {
    gfx.drawFastHLine(10, gy, 300, pal.gridLine);
  }

  const int scaleY = 38;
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

  // Красная стрелка-визир на активной станции (до верхнего края окна трека y=184)
  gfx.drawFastVLine(activeX - 1, 22, 162, pal.needleHalo);
  gfx.fillRect(activeX, 22, 2, 162, pal.needleCore);
  gfx.drawFastVLine(activeX + 2, 22, 162, pal.needleHalo);

  // Отрисовка станций из окна под углом ~60°
  if (winCount > 0 && st.stationNames) {
    const uint16_t TRANSPARENT_KEY = 0x0001;
    // Статический вспомогательный спрайт для поворота названий под углом.
    static LGFX_Sprite* labelSprite = nullptr;
    if (!labelSprite) {
      labelSprite = new LGFX_Sprite(&gfx);
      labelSprite->setPsram(true);
      labelSprite->setColorDepth(16);
      labelSprite->createSprite(160, 26);
    }

    if (labelSprite && labelSprite->getBuffer())
    for (int i = 0; i < winCount; ++i) {
      int stationIdx = winStart + i;
      int sx;
      if (winCount == 1) {
        sx = (scaleLeft + scaleRight) / 2;
      } else {
        sx = scaleLeft + (int)roundf((float)i / (float)(winCount - 1) * (scaleRight - scaleLeft));
      }
      bool isActive = (stationIdx == activeIdx);
      // Подписи станций на шкале: белые; у активной — красная (как стрелка-визир).
      uint16_t stCol = isActive ? pal.needleCore : 0xFFFF;

      // Маркер-точка на шкале и отвод вниз (белые засечки)
      gfx.fillCircle(sx, scaleY, 2, stCol);
      gfx.drawFastVLine(sx, scaleY + 2, 10, stCol);
      const int tickBottom = scaleY + 12;   // низ засечки (scaleY+2..scaleY+12)

      if (isActive) {
        gfx.drawCircle(sx, scaleY, 5, pal.textPrimary);
        int hLeft = max(12, sx - 8);
        int hRight = min(314, sx + 8);
        gfx.drawFastHLine(hLeft, scaleY, hRight - hLeft + 1, pal.textPrimary);
      }

      // Первые два слова названия станции; длинные названия обрезаем до 11 знаков,
      // чтобы крайняя левая станция не выходила за левый край экрана.
      String name = st.stationNames[stationIdx];
      name.trim();
      // Если первое слово — «Радио» (в любом регистре), отбрасываем его
      // и начинаем со второго слова.
      {
        int sp = name.indexOf(' ');
        if (sp > 0 && isRadioWord(name.substring(0, sp))) {
          name = name.substring(sp + 1);
          name.trim();
        }
      }
      int firstSpace = name.indexOf(' ');
      int secondSpace = (firstSpace >= 0) ? name.indexOf(' ', firstSpace + 1) : -1;
      if (secondSpace >= 0) name = name.substring(0, secondSpace);
      // Ограничение по СИМВОЛАМ (не байтам): «Европа Плюс» = 11 символов.
      name = truncateUtf8(name, 11);

      labelSprite->fillScreen(TRANSPARENT_KEY);
      labelSprite->setTextDatum(lgfx::middle_center);
      labelSprite->setTextColor(stCol, TRANSPARENT_KEY);
      setSkinFont(*labelSprite, 16);   // шрифт увеличен на 1 порядок (12 -> 16)
      labelSprite->drawString(name, 80, 13);   // центр спрайта (160x26)
      // Подпись перевёрнута (читается снизу вверх) и наклонена под -63°
      // (верх смещён вправо к засечке, низ уходит влево-вниз), со сдвигом
      // верхнего конца на 5px левее засечки — красная линия не перекрывает текст.
      int textW = labelSprite->textWidth(name);
      const float angleDeg = -63.0f;
      const float rad = angleDeg * 3.14159265f / 180.0f;
      const float halfW = textW * 0.5f;
      float topX = (float)sx - 5.0f;
      float topY = (float)tickBottom + 6.0f;
      float pivotX = topX - halfW * cosf(rad);
      float pivotY = topY - halfW * sinf(rad);
      if (isActive) {
        labelSprite->pushRotateZoomWithAA(&gfx, pivotX, pivotY, angleDeg, 1.0f, 1.0f, TRANSPARENT_KEY);
      } else {
        labelSprite->pushRotateZoom(&gfx, pivotX, pivotY, angleDeg, 1.0f, 1.0f, TRANSPARENT_KEY);
      }
    }
  }

  // Окно информации о треке: опущено ниже, зазор от низа экрана = 6px (240-6-50=184).
  gfx.fillRoundRect(13, 184, 294, 50, 4, pal.trackBoxBg);
  gfx.drawRoundRect(13, 184, 294, 50, 4, pal.trackBoxBdr);

  gfx.drawRect(16, 188, 42, 42, pal.borderBright);
  if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
    if (st.coverW == 40 && st.coverH == 40) {
      gfx.pushImage(17, 189, 40, 40, st.cover565);
    } else {
      uint16_t row[40];
      for (int dy = 0; dy < 40; ++dy) {
        int sy = dy * st.coverH / 40;
        for (int dx = 0; dx < 40; ++dx) {
          int sx = dx * st.coverW / 40;
          row[dx] = st.cover565[sy * st.coverW + sx];
        }
        gfx.pushImage(17, 189 + dy, 40, 1, row);
      }
    }
  } else {
    gfx.fillRect(17, 189, 40, 40, 0x2104);
    gfx.fillTriangle(17, 228, 32, 201, 46, 228, pal.scaleMain);
    gfx.fillTriangle(30, 228, 43, 207, 56, 228, pal.needleCore);
    gfx.fillCircle(26, 198, 4, pal.textPrimary);
  }

  const int textCenterX = 182;
  gfx.setTextDatum(lgfx::middle_center);

  // Название станции — шрифт 12px.
  const String activeName = st.stationName.length() ? st.stationName : "INTERNET RADIO";
  gfx.setTextColor(pal.textPrimary);
  setSkinFont(gfx, 12);
  gfx.drawString(activeName, textCenterX, 197);

  // Название трека — шрифт 12px.
  gfx.setTextColor(pal.textSecondary);
  setSkinFont(gfx, 12);
  String trackText = st.title.length() ? st.title : (st.artist.length() ? st.artist : "");
  if (trackText.length() == 0) trackText = "В эфире...";
  if (gfx.textWidth(trackText) > 236) {
    while (trackText.length() > 0 && gfx.textWidth(trackText + "...") > 236) {
      size_t cut = trackText.length() - 1;
      while (cut > 0 && (((uint8_t)trackText[cut] & 0xC0) == 0x80)) cut--;
      trackText.remove(cut);
    }
    trackText += "...";
  }
  gfx.drawString(trackText, textCenterX, 215);

  char techBuf[64];
  snprintf(techBuf, sizeof(techBuf), "%s   RSSI: %ddBm",
           st.codecInfo.length() ? st.codecInfo.c_str() : "MP3",
           st.wifiRssi);
  gfx.setTextColor(pal.textMuted);
  gfx.setFont(&fonts::Font0);
  gfx.drawString(techBuf, textCenterX, 229);

  drawTopStatusBar(gfx, st, pal);
}

} // namespace RadioSkin
