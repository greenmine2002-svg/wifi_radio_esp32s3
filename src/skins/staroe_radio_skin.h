#pragma once
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <math.h>
#include "player_skins.h"

// ============================================================================
// УНИВЕРСАЛЬНЫЕ РЕТРО-СКИНЫ РАДИОПРИЁМНИКОВ (ID 23 / 24 / 25)
//   23 — «Балтика-52»   (Орех + Латунь + живой «магический глаз» 6Е5С)
//   24 — «ВЭФ / Спидола» (Хром + Бирюзовая шкала + аналоговый VU + ручки)
//   25 — «Звезда-54»    (Бордо + Золото, Арт-Деко + центральный 6Е5С)
// Работают на ВСЕХ источниках (Радио, Яндекс, Mail.ru, SD/USB, Подкасты,
// Книги и Старое Радио).
// ============================================================================
namespace VintageRadioSkin {

  inline float calcDialPos(const PlayerState &st) {
    if (st.stationCount > 1 && st.activeStationIndex >= 0) {
      return constrain((float)st.activeStationIndex / (float)(st.stationCount - 1), 0.05f, 0.95f);
    }
    if (st.totalTracks > 1 && st.trackIndex > 0) {
      return constrain((float)(st.trackIndex - 1) / (float)(st.totalTracks - 1), 0.05f, 0.95f);
    }
    if (st.durationSec > 0) {
      return constrain((float)st.elapsedSec / (float)st.durationSec, 0.05f, 0.95f);
    }
    return 0.35f;
  }

  inline String calcBadge(const PlayerState &st) {
    if (st.durationSec > 0) {
      return fmtTime(st.elapsedSec) + "/" + fmtTime(st.durationSec);
    }
    if (st.bitrateKbps > 0) {
      return "ЭФИР " + String(st.bitrateKbps) + "k";
    }
    return "ЭФИР";
  }

  inline String calcHeader(const PlayerState &st) {
    if (st.stationName.length() > 0) return st.stationName;
    if (st.artist.length() > 0) return st.artist;
    return "СТАРОЕ РАДИО";
  }

  // Живой зелёный «магический глаз» 6Е5С (сектор сжимается с ростом сигнала)
  inline void drawMagicEye6E5S(LovyanGFX &gfx, int cx, int cy, int r, float level01) {
    level01 = constrain(level01, 0.0f, 1.0f);
    // Латунный ободок
    gfx.fillCircle(cx, cy, r + 3, 0xA3C6U);
    gfx.drawCircle(cx, cy, r + 3, 0xF691U);
    gfx.fillCircle(cx, cy, r, 0x0101U);

    // Светящийся зелёный веер (в LovyanGFX 0° = 3 часа, 90° = 6 часов)
    int shadowDeg = (int)roundf((1.0f - level01 * 0.86f) * 46.0f);
    if (shadowDeg < 4) shadowDeg = 4;
    float aStart = 90.0f + (float)shadowDeg;
    float aEnd   = 450.0f - (float)shadowDeg;
    gfx.fillArc(cx, cy, r - 1, r / 3 + 1, aStart, aEnd, 0x1684U);
    gfx.fillArc(cx, cy, (r * 3) / 4, r / 3 + 1, aStart, aEnd, 0x4FE8U);
    if (level01 > 0.78f) {
      gfx.fillArc(cx, cy, r - 1, r / 3 + 1, 84.0f, 96.0f, 0x9FF2U);
    }

    // Центральный катодный колпачок + тёплая точка накала
    int rCap = max(4, r / 3);
    gfx.fillCircle(cx, cy, rCap, 0x18C3U);
    gfx.drawCircle(cx, cy, rCap, 0x4A69U);
    gfx.fillCircle(cx, cy, 2, 0xFC86U);
  }

  inline void drawWoodBackground(LovyanGFX &gfx) {
    for (int y = 0; y < 240; ++y) {
      uint8_t r = (uint8_t)(72 - (y * 36) / 240);
      uint8_t g = (uint8_t)(36 - (y * 20) / 240);
      uint8_t b = (uint8_t)(16 - (y * 10) / 240);
      if ((y % 5) == 0) { r = (uint8_t)(r * 0.82f); g = (uint8_t)(g * 0.82f); }
      gfx.drawFastHLine(0, y, 320, gfx.color565(r, g, b));
    }
  }

  // ==========================================================================
  // ID 23: «БАЛТИКА-52» (Орех + Латунь + 6Е5С)
  // ==========================================================================
  inline void renderBaltika52(LovyanGFX &gfx, const PlayerState &st) {
    const float vu = constrain((st.vuLeft + st.vuRight) * 0.005f, 0.0f, 1.0f);
    const float dialPos = calcDialPos(st);
    const String hdr = calcHeader(st);
    const String badge = calcBadge(st);

    drawWoodBackground(gfx);
    gfx.drawRect(4, 4, 312, 232, 0xC4EAU);
    gfx.drawRect(5, 5, 310, 230, 0x8B25U);

    // Верхняя строка статуса на дереве
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(0xF691U);
    String leftTop = st.timeStr + (st.weatherValid ? (" " + fmtTemp(st.tempC)) : "");
    gfx.drawString(leftTop, 12, 8);
    gfx.setTextDatum(lgfx::top_center);
    gfx.setTextColor(0xFF15U);
    gfx.drawString("БАЛТИКА-52", 160, 8);
    gfx.setTextDatum(lgfx::top_right);
    gfx.setTextColor(0xF691U);
    gfx.drawString("ГР " + String(st.volume) + "%", 308, 8);

    // Стеклянная подсвеченная шкала (y = 24..105)
    constexpr int gx = 12, gy = 24, gw = 296, gh = 81;
    for (int row = 0; row < gh; ++row) {
      int dist = abs(row - gh / 2);
      uint8_t r = (uint8_t)constrain(62 - dist, 24, 68);
      uint8_t g = (uint8_t)constrain(44 - (dist * 3) / 4, 16, 48);
      uint8_t b = (uint8_t)constrain(18 - dist / 3, 6, 20);
      gfx.drawFastHLine(gx, gy + row, gw, gfx.color565(r, g, b));
    }
    gfx.drawRect(gx, gy, gw, gh, 0xD52AU);

    // Деления шкалы и подписи городов
    gfx.drawFastHLine(gx + 8, gy + 35, gw - 16, 0xE60FU);
    gfx.drawFastHLine(gx + 8, gy + 62, gw - 16, 0xE60FU);
    for (int i = 0; i <= 28; ++i) {
      int tx = gx + 10 + (i * (gw - 20)) / 28;
      int h = (i % 4 == 0) ? 7 : 3;
      gfx.drawFastVLine(tx, gy + 35 - h, h, 0xE60FU);
      gfx.drawFastVLine(tx, gy + 62 - h, h, 0xE60FU);
    }
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::top_center);
    gfx.setTextColor(0xFF15U);
    static const char* const cities[5] = {"MOSKVA", "LENINGR", "KIEV", "MINSK", "RIGA"};
    for (int i = 0; i < 5; ++i) gfx.drawString(cities[i], gx + 34 + i * 56, gy + 10);
    gfx.setTextColor(0xFCA0U);
    gfx.drawString("EFIR          DETSKOE          ARHIV", gx + gw / 2, gy + 44);
    gfx.setTextColor(0xBDF7U);
    gfx.drawString("DV  150   300   500   700   1000   1400 kHz", gx + gw / 2, gy + 68);

    // Красная стрелка-визир
    int nx = gx + 14 + (int)roundf(dialPos * (gw - 28));
    gfx.fillRect(nx - 1, gy + 3, 3, gh - 6, 0xE104U);
    gfx.drawFastVLine(nx, gy + 4, 14, 0xFD34U);

    // Нижняя панель радиоткани (y = 112..228)
    constexpr int rx = 12, ry = 112, rw = 296, rh = 116;
    gfx.fillRect(rx, ry, rw, rh, 0x2922U);
    for (int x = rx + 4; x < rx + rw; x += 7) gfx.drawFastVLine(x, ry + 2, rh - 4, 0x39A4U);
    for (int y = ry + 4; y < ry + rh; y += 7) gfx.drawFastHLine(rx + 2, y, rw - 4, 0x39A4U);
    gfx.fillRect(rx, ry, rw, 2, 0xB448U);
    gfx.fillRect(rx, ry + rh - 2, rw, 2, 0xB448U);

    // Слева — живой Магический глаз 6Е5С
    drawMagicEye6E5S(gfx, 54, 168, 28, vu);
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::top_center);
    gfx.setTextColor(0xD52AU);
    gfx.drawString("6E5S", 54, 206);

    // Справа — табличка передачи/трека
    constexpr int px = 96, py = 124, pw = 204, ph = 92;
    gfx.fillRect(px, py, pw, ph, 0x1061U);
    gfx.drawRect(px, py, pw, ph, 0xC4EAU);

    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_right);
    gfx.setTextColor(0x94B2U);
    int bw = gfx.textWidth(badge);
    gfx.drawString(badge, px + pw - 6, py + 6);

    gfx.setTextColor(0xFCA0U);
    gfx.setClipRect(px + 6, py + 4, max(40, pw - bw - 16), 16);
    drawSkinMarquee(gfx, hdr, 12, px + 6, py + 12, max(40, pw - bw - 16), 1);
    gfx.clearClipRect();

    gfx.setTextColor(0xFFFBU);
    gfx.setClipRect(px + 6, py + 26, pw - 12, 22);
    drawSkinMarquee(gfx, st.title.length() > 0 ? st.title : hdr, 16, px + 6, py + 37, pw - 12, 0);
    gfx.clearClipRect();

    String sub = st.artist.length() > 0 ? st.artist : (st.album.length() > 0 ? st.album : st.codecInfo);
    gfx.setTextColor(0xD614U);
    gfx.setClipRect(px + 6, py + 52, pw - 12, 16);
    drawSkinMarquee(gfx, sub, 12, px + 6, py + 60, pw - 12, 2);
    gfx.clearClipRect();

    // Полоса прогресса (архив/трек) или живой уровень (эфир)
    gfx.fillRect(px + 6, py + 78, pw - 12, 5, 0x3943U);
    float barVal = (st.durationSec > 0) ? constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f) : vu;
    int fillW = (int)roundf((pw - 12) * barVal);
    if (fillW > 0) gfx.fillRect(px + 6, py + 78, fillW, 5, (st.durationSec > 0) ? 0xFCA0U : 0x2629U);
  }

  // ==========================================================================
  // ID 24: «ВЭФ / СПИДОЛА» (Хром + Бирюза + Стрелочный VU + Ручки)
  // ==========================================================================
  inline void renderVefSpidola(LovyanGFX &gfx, const PlayerState &st) {
    const float vu = constrain((st.vuLeft + st.vuRight) * 0.005f, 0.0f, 1.0f);
    const float dialPos = calcDialPos(st);
    const String hdr = calcHeader(st);
    const String badge = calcBadge(st);

    gfx.fillScreen(0x10A3U);
    gfx.drawRect(3, 3, 314, 234, 0x94B2U);
    gfx.drawRect(4, 4, 312, 232, 0x4A69U);

    // Верхняя полоса статуса
    gfx.fillRect(6, 6, 308, 21, 0x1926U);
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(0x3DFFU);
    gfx.drawString("ВЭФ · СПИДОЛА", 12, 16);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(0xF7BEU);
    String rightTop = (st.weatherValid ? (fmtTemp(st.tempC) + " ") : "") + st.timeStr + " VOL " + String(st.volume) + "%";
    gfx.drawString(rightTop, 308, 16);

    // Панорамная бирюзовая шкала (y = 31..97)
    constexpr int sx = 10, sy = 31, sw = 300, sh = 66;
    gfx.fillRect(sx, sy, sw, sh, 0x0905U);
    gfx.drawRect(sx, sy, sw, sh, 0x3DFFU);
    gfx.drawFastHLine(sx + 8, sy + 35, sw - 16, 0x269DU);
    for (int i = 0; i <= 32; ++i) {
      int tx = sx + 10 + (i * (sw - 20)) / 32;
      int h = (i % 4 == 0) ? 9 : 4;
      gfx.drawFastVLine(tx, sy + 35 - h, h, 0x269DU);
    }
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::top_center);
    gfx.setTextColor(0x677FU);
    gfx.drawString("150    300    600    900    1200    1500 kHz", 160, sy + 9);
    gfx.setTextColor(0xFDE4U);
    gfx.drawString("EFIR      DETSKOE      MUZIKA      ARHIV", 160, sy + 46);

    int nx = sx + 14 + (int)roundf(dialPos * (sw - 28));
    gfx.fillRect(nx - 1, sy + 2, 3, sh - 4, 0xFC86U);

    // Средняя зона: табло слева (10..222) + стрелочный VU справа (228..310)
    constexpr int px = 10, py = 104, pw = 212, ph = 76;
    gfx.fillRect(px, py, pw, ph, 0x08A3U);
    gfx.drawRect(px, py, pw, ph, 0x320AU);

    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::top_right);
    gfx.setTextColor(0xFDE4U);
    int bw = gfx.textWidth(badge);
    gfx.drawString(badge, px + pw - 6, py + 6);

    gfx.setTextColor(0x3DFFU);
    gfx.setClipRect(px + 6, py + 4, max(40, pw - bw - 16), 16);
    drawSkinMarquee(gfx, hdr, 12, px + 6, py + 12, max(40, pw - bw - 16), 1);
    gfx.clearClipRect();

    gfx.setTextColor(TFT_WHITE);
    gfx.setClipRect(px + 6, py + 24, pw - 12, 24);
    drawSkinMarquee(gfx, st.title.length() > 0 ? st.title : hdr, 16, px + 6, py + 36, pw - 12, 0);
    gfx.clearClipRect();

    String sub = st.artist.length() > 0 ? st.artist : (st.album.length() > 0 ? st.album : st.codecInfo);
    gfx.setTextColor(0x94B2U);
    gfx.setClipRect(px + 6, py + 52, pw - 12, 16);
    drawSkinMarquee(gfx, sub, 12, px + 6, py + 60, pw - 12, 2);
    gfx.clearClipRect();

    // Стрелочный VU-метр справа
    constexpr int vx = 228, vy = 104, vw = 82, vh = 76;
    gfx.fillRect(vx, vy, vw, vh, 0xFF98U);
    gfx.drawRect(vx, vy, vw, vh, 0x94B2U);
    gfx.drawRect(vx + 1, vy + 1, vw - 2, vh - 2, 0x4A69U);
    int vcx = vx + vw / 2, vcy = vy + vh + 10;
    gfx.fillArc(vcx, vcy, 54, 52, 225, 290, 0x1947U);
    gfx.fillArc(vcx, vcy, 54, 52, 290, 315, 0xD124U);
    float ang = (-40.0f + vu * 80.0f) * DEG_TO_RAD;
    int ex = vcx + (int)(sinf(ang) * 56.0f);
    int ey = vcy - (int)(cosf(ang) * 56.0f);
    gfx.drawWideLine(vcx, vcy - 14, ex, ey, 1.5f, 0xD124U);
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::top_center);
    gfx.setTextColor(0x320AU);
    gfx.drawString("VU", vcx, vy + 58);

    // Нижняя хромированная решётка + 2 ручки
    for (int y = 188; y <= 224; y += 6) gfx.fillRect(62, y, 196, 2, 0x320AU);
    if (st.durationSec > 0) {
      int fw = (int)roundf(196.0f * constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f));
      gfx.fillRect(62, 204, fw, 4, 0x3DFFU);
    }
    auto drawKnob = [&](int kx, int ky, float frac, const char* lbl) {
      gfx.fillCircle(kx, ky, 15, 0x1947U);
      gfx.drawCircle(kx, ky, 15, 0xCE79U);
      gfx.fillCircle(kx, ky, 9, 0x08A3U);
      float ka = (-135.0f + frac * 270.0f) * DEG_TO_RAD;
      gfx.drawWideLine(kx, ky, kx + sinf(ka) * 12.0f, ky - cosf(ka) * 12.0f, 1.6f, 0xFDE4U);
      gfx.setFont(&fonts::Font0);
      gfx.setTextDatum(lgfx::top_center);
      gfx.setTextColor(0x94B2U);
      gfx.drawString(lbl, kx, ky + 17);
    };
    drawKnob(34, 204, st.volume / 100.0f, "VOL");
    drawKnob(286, 204, dialPos, "TUNE");
  }

  // ==========================================================================
  // ID 25: «ЗВЕЗДА-54» (Бордо + Золото, Арт-Деко + Центральный 6Е5С)
  // ==========================================================================
  inline void renderZvezda54(LovyanGFX &gfx, const PlayerState &st) {
    const float vu = constrain((st.vuLeft + st.vuRight) * 0.005f, 0.0f, 1.0f);
    const float dialPos = calcDialPos(st);
    const String hdr = calcHeader(st);
    const String badge = calcBadge(st);

    // Рубиново-бордовый градиент
    for (int y = 0; y < 240; ++y) {
      uint8_t r = (uint8_t)(92 - (y * 54) / 240);
      uint8_t g = (uint8_t)(16 - (y * 10) / 240);
      uint8_t b = (uint8_t)(26 - (y * 16) / 240);
      gfx.drawFastHLine(0, y, 320, gfx.color565(r, g, b));
    }
    gfx.drawRect(5, 5, 310, 230, 0xF691U);
    gfx.drawRect(9, 9, 302, 222, 0xA300U);

    // Верхняя зона: часы/погода слева, 6Е5С по центру, громкость/битрейт справа
    setSkinFont(gfx, 16);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(0xFF98U);
    gfx.drawString(st.timeStr, 18, 26);
    if (st.weatherValid) {
      setSkinFont(gfx, 12);
      gfx.setTextColor(0xFE89U);
      gfx.drawString(fmtTemp(st.tempC), 18, 44);
    }

    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(0xFF98U);
    gfx.drawString("VOL " + String(st.volume) + "%", 302, 26);
    gfx.setTextColor(0xFE89U);
    gfx.drawString(badge, 302, 44);

    drawMagicEye6E5S(gfx, 160, 36, 19, vu);

    // Золотая решётка в стиле «Звезда-54» (y = 64..116)
    constexpr int rx = 18, ry = 64, rw = 284, rh = 52;
    gfx.fillRect(rx, ry, rw, rh, 0x1821U);
    for (int y = ry + 4; y < ry + rh; y += 7) gfx.fillRect(rx, y, rw, 2, 0xD52AU);
    // Центральный медальон
    gfx.fillRect(92, ry + 13, 136, 26, 0x78E3U);
    gfx.drawRect(92, ry + 13, 136, 26, 0xF691U);
    gfx.setTextColor(0xFF98U);
    gfx.setClipRect(96, ry + 15, 128, 22);
    drawSkinMarquee(gfx, hdr, 12, 98, ry + 26, 124, 1);
    gfx.clearClipRect();

    // Крупное читаемое окно передачи (y = 124..218)
    constexpr int ox = 18, oy = 124, ow = 284, oh = 94;
    gfx.fillRect(ox, oy, ow, oh, 0x1841U);
    gfx.drawRect(ox, oy, ow, oh, 0xF691U);

    // Мини-шкала сверху окна
    gfx.drawFastHLine(ox + 12, oy + 15, ow - 24, 0x9201U);
    for (int i = 0; i <= 16; ++i) {
      int tx = ox + 12 + (i * (ow - 24)) / 16;
      gfx.drawFastVLine(tx, oy + 12, 6, 0xA300U);
    }
    int nx = ox + 16 + (int)roundf(dialPos * (ow - 32));
    gfx.fillRect(nx - 2, oy + 9, 4, 12, 0xE104U);

    gfx.setTextColor(0xFFFBU);
    gfx.setClipRect(ox + 10, oy + 28, ow - 20, 26);
    drawSkinMarquee(gfx, st.title.length() > 0 ? st.title : hdr, 20, ox + 10, oy + 41, ow - 20, 0);
    gfx.clearClipRect();

    String sub = st.artist.length() > 0 ? st.artist : (st.album.length() > 0 ? st.album : st.codecInfo);
    gfx.setTextColor(0xE60FU);
    gfx.setClipRect(ox + 10, oy + 58, ow - 20, 16);
    drawSkinMarquee(gfx, sub, 12, ox + 10, oy + 66, ow - 20, 2);
    gfx.clearClipRect();

    // Нижняя полоса прогресса / уровня
    gfx.fillRect(ox + 10, oy + 82, ow - 20, 5, 0x38A3U);
    float barVal = (st.durationSec > 0) ? constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f) : vu;
    int fillW = (int)roundf((ow - 20) * barVal);
    if (fillW > 0) gfx.fillRect(ox + 10, oy + 82, fillW, 5, (st.durationSec > 0) ? 0xFCA0U : 0x4EE8U);
  }

} // namespace VintageRadioSkin
