#pragma once

#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <math.h>
#include <time.h>
#include "player_skins.h"

namespace MatrixSkin {

// Параметры компоновки (утверждены в эмуляторе tools/matrix_skin_preview.html)
static constexpr int TOP_H        = 72;
static constexpr int Y_STATION    = 103;
static constexpr int Y_TITLE      = 130;
static constexpr int Y_ARTIST     = 151;
static constexpr int Y_VU         = 174;
static constexpr int Y_FOOTER     = 207;
static constexpr uint32_t TYPE_DELAY_MS = 110;

// Обложка справа в зоне текста (98×98: между TOP_H=72 и Y_VU=174 с зазором по 2px)
static constexpr int COV_SIZE     = 98;
static constexpr int COV_X        = 216;
static constexpr int COV_Y        = 74;
static constexpr int TEXT_X       = 8;
static constexpr int TEXT_MAX_W   = 202; // 8..210, зазор 6px до обложки

// Палитра «Матрица» (RGB565)
static constexpr uint16_t COL_BG          = 0x0000;
static constexpr uint16_t COL_SEG_OFF     = 0x00C2; // #05190c
static constexpr uint16_t COL_SEG_LOW     = 0x03C5; // #007a2e
static constexpr uint16_t COL_SEG_MID     = 0x0669; // #00cc4c
static constexpr uint16_t COL_SEG_HI      = 0x37EE; // #33ff77
static constexpr uint16_t COL_SEG_EDGE    = 0xBFFA; // #b8ffd2
static constexpr uint16_t COL_SEG_PEAK    = 0xEFFE; // #e8fff0
static constexpr uint16_t COL_TXT_STATION = 0x8FF5; // #88ffaa (светло-зелёный фосфор)
static constexpr uint16_t COL_TXT_TITLE   = 0x27EC; // #22ff66
static constexpr uint16_t COL_TXT_ARTIST  = 0x15CA; // #16bb50
static constexpr uint16_t COL_CURSOR      = 0x27EC; // #22ff66
static constexpr uint16_t COL_SEP         = 0x0AE5; // #0f5c2a
static constexpr uint16_t COL_VU_OFF      = 0x0122; // #082412
static constexpr uint16_t COL_VU_MID      = 0x0649; // #00c84b
static constexpr uint16_t COL_VU_TOP      = 0xCFFB; // #ccffdd
static constexpr uint16_t COL_DATE        = 0x26ED; // #28dd68
static constexpr uint16_t COL_CLOCK       = 0x37EE; // #33ff77
static constexpr uint16_t COL_BAR_BG      = 0x0122; // #092613
static constexpr uint16_t COL_DIM_GREEN   = 0x566E; // #55cc77
static constexpr uint16_t COL_WIFI_OFF    = 0x09C3; // #0e3b1e

static constexpr int EQ_BANDS     = 26;
static constexpr int MAX_FALLING  = 28;

struct FallingPeak {
  bool active;
  uint8_t band;
  float y;
  float speed;
  char headCh;
  uint8_t trailLen;
  char trail[7];
};

struct State {
  // 26-полосный спектр + пики
  float spec[EQ_BANDS];
  float specPeak[EQ_BANDS];
  uint32_t peakHoldMs[EQ_BANDS];
  uint32_t lastSpawnMs[EQ_BANDS];
  FallingPeak drops[MAX_FALLING];

  // Плавные пики VU L/R
  float peakL;
  float peakR;

  // Состояние печатной машинки
  String fullLines[3];
  size_t bytePos[3];
  uint8_t stage;       // 0..2 печатаем строку, 3 = всё напечатано
  uint32_t lastTypeMs;
  uint32_t doneMs;

  // Печатная машинка для часов и даты (последовательно после трека: Дата -> Время, а также при смене минуты/дня)
  String lastClockStr;
  uint8_t clockCharsShown;
  uint32_t clockTypeMs;
  String lastDateStr;
  size_t dateBytePos;
  uint32_t dateTypeMs;
  bool retypeDateTime;
  uint8_t dtStage;     // 0 = idle, 1 = печатаем дату, 2 = печатаем время

  // Состояние прокрутки длинных строк после окончания печати
  int scrollOff[3];
  uint32_t lastFrameMs;
  uint32_t rng;
  bool initialized;

  // Эффект «Матричный дождь» при смене обложки (14 колонок × 7px = 98px)
  static constexpr int COV_RAIN_COLS = 14;
  static constexpr uint32_t COV_RAIN_DUR_MS = 1250;
  bool covRainActive;
  uint32_t covRainStartMs;
  uint32_t lastCovHash;
  uint8_t covColDelay[COV_RAIN_COLS]; // 0..34 (в сотых долях прогресса)
  uint8_t covColSpeed[COV_RAIN_COLS]; // 85..140 (в сотых долях скорости)
};

static State g_st = {};

static inline uint32_t nextRand() {
  uint32_t x = g_st.rng;
  if (x == 0) x = 0xA511E9B3UL;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g_st.rng = x;
  return x;
}

static inline char randGlyph() {
  static const char kGlyphs[] = "0123456789ABCDEFGHKMNPRSTWXYZ@#%$*+=/?:;";
  return kGlyphs[nextRand() % (sizeof(kGlyphs) - 1)];
}

static inline char hashGlyph(int x, int y, uint32_t tick) {
  static const char kGlyphs[] = "0123456789ABCDEFGHKMNPRSTWXYZ@#%$*+=/?:;";
  uint32_t n = (uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663) ^ (tick * 83492791UL);
  return kGlyphs[n % (sizeof(kGlyphs) - 1)];
}

static inline uint32_t calcCoverHash(const PlayerState &st) {
  if (!st.cover565 || st.coverW <= 0 || st.coverH <= 0) return 0;
  uint32_t h = 2166136261UL ^ (uint32_t)st.coverW ^ ((uint32_t)st.coverH << 16);
  const int total = st.coverW * st.coverH;
  const int step = (total > 24) ? (total / 24) : 1;
  for (int i = 0; i < total; i += step) {
    h ^= (uint32_t)st.cover565[i];
    h *= 16777619UL;
  }
  return h ? h : 1UL;
}

static inline void startCoverRain(uint32_t now) {
  g_st.covRainActive = true;
  g_st.covRainStartMs = now;
  for (int c = 0; c < State::COV_RAIN_COLS; ++c) {
    g_st.covColDelay[c] = (uint8_t)(nextRand() % 31);         // 0.00..0.30
    g_st.covColSpeed[c] = (uint8_t)(100 + (nextRand() % 51)); // 1.00..1.50 (гарантированно дойдёт до 1.0 при t=1.0)
  }
}

// Безопасный шаг на 1 UTF-8 символ (не рвёт кириллицу)
static inline size_t utf8NextChar(const String &s, size_t pos) {
  const size_t n = s.length();
  if (pos >= n) return n;
  uint8_t c = (uint8_t)s[pos];
  size_t step = 1;
  if ((c & 0xE0) == 0xC0) step = 2;
  else if ((c & 0xF0) == 0xE0) step = 3;
  else if ((c & 0xF8) == 0xF0) step = 4;
  return (pos + step <= n) ? (pos + step) : n;
}

static inline void resetTyper(bool fullReset, const String &l0, const String &l1, const String &l2, uint32_t now) {
  g_st.fullLines[0] = l0;
  g_st.fullLines[1] = l1;
  g_st.fullLines[2] = l2;
  if (fullReset) {
    g_st.bytePos[0] = 0;
    g_st.bytePos[1] = 0;
    g_st.bytePos[2] = 0;
    g_st.stage = 0;
    g_st.scrollOff[0] = g_st.scrollOff[1] = g_st.scrollOff[2] = 0;
  } else {
    g_st.bytePos[0] = l0.length();
    g_st.bytePos[1] = 0;
    g_st.bytePos[2] = 0;
    g_st.stage = 1;
    g_st.scrollOff[1] = g_st.scrollOff[2] = 0;
  }
  g_st.lastTypeMs = now;
  g_st.doneMs = 0;
  // После окончания печати трека/исполнителя последовательно перепечатаем Дату -> Время
  g_st.retypeDateTime = true;
  g_st.dtStage = 0;
  // Пропускаем пустые строки сразу
  while (g_st.stage < 3 && g_st.fullLines[g_st.stage].length() == 0) {
    g_st.stage++;
  }
  if (g_st.stage >= 3) {
    g_st.doneMs = now;
    g_st.retypeDateTime = false;
    g_st.dtStage = 1;
    g_st.dateBytePos = 0;
    g_st.dateTypeMs = now;
  }
}

static inline void updateTyper(uint32_t now) {
  if (g_st.stage >= 3) return;
  if (now - g_st.lastTypeMs < TYPE_DELAY_MS) return;

  // Догоняем, если кадры редкие (но не больше 3 символов за кадр)
  int steps = (int)((now - g_st.lastTypeMs) / TYPE_DELAY_MS);
  if (steps > 3) steps = 3;
  g_st.lastTypeMs = now;

  for (int k = 0; k < steps && g_st.stage < 3; ++k) {
    const uint8_t s = g_st.stage;
    if (g_st.bytePos[s] < g_st.fullLines[s].length()) {
      g_st.bytePos[s] = utf8NextChar(g_st.fullLines[s], g_st.bytePos[s]);
    }
    if (g_st.bytePos[s] >= g_st.fullLines[s].length()) {
      g_st.stage++;
      while (g_st.stage < 3 && g_st.fullLines[g_st.stage].length() == 0) {
        g_st.stage++;
      }
      if (g_st.stage >= 3) {
        g_st.doneMs = now;
        if (g_st.retypeDateTime) {
          g_st.retypeDateTime = false;
          g_st.dtStage = 1;
          g_st.dateBytePos = 0;
          g_st.dateTypeMs = now;
        }
        break;
      }
    }
  }
}

static inline void spawnFallingPeak(int band, float startY) {
  int slot = -1;
  for (int i = 0; i < MAX_FALLING; ++i) {
    if (!g_st.drops[i].active) { slot = i; break; }
  }
  if (slot < 0) {
    // Заменяем самую нижнюю каплю
    float maxY = -1.0f;
    for (int i = 0; i < MAX_FALLING; ++i) {
      if (g_st.drops[i].y > maxY) { maxY = g_st.drops[i].y; slot = i; }
    }
  }
  if (slot < 0) return;

  FallingPeak &p = g_st.drops[slot];
  p.active = true;
  p.band = (uint8_t)band;
  p.y = startY;
  p.speed = 68.0f + (float)(nextRand() % 58); // px/sec
  p.headCh = randGlyph();
  p.trailLen = (uint8_t)(4 + (nextRand() % 4)); // 4..7 символов
  for (int k = 0; k < 7; ++k) p.trail[k] = randGlyph();
}

static inline void updateSpectrumAndDrops(const PlayerState &st, uint32_t now, float dtSec) {
  const int segStep = 6;
  const int maxSegs = (TOP_H - 4) / segStep; // 11 сегментов

  // Интерполируем 15 реальных FFT-полос (st.spectrum[0..15]) на 26 колонок
  bool anyFft = false;
  for (int i = 0; i < 16; ++i) {
    if (st.spectrum[i] > 0) { anyFft = true; break; }
  }
  const float vuFallback = (float)(st.vuLeft + st.vuRight) * 0.0045f; // 0..0.9

  for (int b = 0; b < EQ_BANDS; ++b) {
    float target = 0.0f;
    if (st.isPlaying) {
      if (anyFft) {
        float pos = (float)b * 14.0f / (float)(EQ_BANDS - 1);
        int idxA = (int)pos;
        int idxB = (idxA < 14) ? (idxA + 1) : 14;
        float frac = pos - (float)idxA;
        float vA = (float)st.spectrum[idxA] * 0.01f;
        float vB = (float)st.spectrum[idxB] * 0.01f;
        target = vA * (1.0f - frac) + vB * frac;
      } else if (vuFallback > 0.02f) {
        // Мягкий резервный спектр от VU, если FFT ещё не пришёл
        float wave = 0.65f + 0.35f * sinf((float)now * 0.007f + (float)b * 0.55f);
        target = vuFallback * wave;
      }
      if (target > 1.0f) target = 1.0f;
    }

    if (target > g_st.spec[b]) {
      g_st.spec[b] += (target - g_st.spec[b]) * 0.62f;
    } else {
      g_st.spec[b] = max(target, g_st.spec[b] - dtSec * 1.45f);
    }

    if (g_st.spec[b] >= g_st.specPeak[b]) {
      g_st.specPeak[b] = g_st.spec[b];
      g_st.peakHoldMs[b] = now;
    } else if (now - g_st.peakHoldMs[b] > 150UL) {
      // Пик отрывается и падает вниз символом Матрицы!
      if (g_st.specPeak[b] > 0.20f && (now - g_st.lastSpawnMs[b]) > 260UL) {
        int pkSeg = (int)roundf(g_st.specPeak[b] * (float)maxSegs);
        if (pkSeg >= maxSegs) pkSeg = maxSegs - 1;
        float startY = 2.0f + (float)pkSeg * (float)segStep;
        spawnFallingPeak(b, startY);
        g_st.lastSpawnMs[b] = now;
      }
      g_st.specPeak[b] = max(g_st.spec[b], g_st.specPeak[b] - dtSec * 0.85f);
    }
  }

  // Двигаем падающие символы-пики вниз до футера (BG_FALL = 100%)
  for (int i = 0; i < MAX_FALLING; ++i) {
    FallingPeak &p = g_st.drops[i];
    if (!p.active) continue;
    p.y += p.speed * dtSec;
    if ((nextRand() & 7) == 0) p.headCh = randGlyph();
    if ((nextRand() & 15) == 0) p.trail[nextRand() % 7] = randGlyph();
    // Выключаем, когда даже хвост ушёл за футер
    if (p.y - (float)p.trailLen * 9.0f > (float)(Y_FOOTER - 4)) {
      p.active = false;
    }
  }

  // Пики L/R VU
  const float curL = constrain((float)st.vuLeft * 0.01f, 0.0f, 1.0f);
  const float curR = constrain((float)st.vuRight * 0.01f, 0.0f, 1.0f);
  g_st.peakL = (curL >= g_st.peakL) ? curL : max(0.0f, g_st.peakL - dtSec * 0.45f);
  g_st.peakR = (curR >= g_st.peakR) ? curR : max(0.0f, g_st.peakR - dtSec * 0.45f);
}

static inline uint16_t trailColor(int step, int len, bool inBgZone) {
  // Чем дальше в хвосте и чем ниже в текстовой зоне, тем темнее зелёный фосфор
  float fade = 1.0f - (float)step / (float)(len + 1);
  if (inBgZone) fade *= 0.52f;
  uint8_t g = (uint8_t)constrain((int)roundf(225.0f * fade), 16, 235);
  uint8_t b = (uint8_t)constrain((int)roundf(72.0f * fade), 4, 80);
  return (uint16_t)(((g & 0xFC) << 3) | (b >> 3));
}

static inline void drawTopEqAndDrops(LovyanGFX &gfx) {
  const int x0 = 5;
  const int colW = 10;
  const int colStep = 12;
  const int segH = 4;
  const int segStep = 6;
  const int maxSegs = (TOP_H - 4) / segStep; // 11

  // 1. Падающие оторвавшиеся пики (летят сверху вниз по всему фону до Y_FOOTER)
  gfx.setFont(&fonts::Font0);
  gfx.setTextSize(1);
  gfx.setTextDatum(lgfx::top_left);
  char chBuf[2] = {0, 0};

  for (int i = 0; i < MAX_FALLING; ++i) {
    const FallingPeak &p = g_st.drops[i];
    if (!p.active) continue;
    const int bx = x0 + (int)p.band * colStep + 2;

    // Хвост
    for (int k = 1; k <= (int)p.trailLen; ++k) {
      int ty = (int)roundf(p.y) - k * 9;
      if (ty < 1 || ty > Y_FOOTER - 9) continue;
      // Не рисуем поверх обложки справа
      if (bx >= COV_X - 7 && ty >= COV_Y - 8 && ty <= COV_Y + COV_SIZE + 2) continue;
      chBuf[0] = p.trail[k % 7];
      gfx.setTextColor(trailColor(k, p.trailLen, ty >= TOP_H));
      gfx.drawString(chBuf, bx, ty);
    }

    // Яркая голова падающего пика
    int hy = (int)roundf(p.y);
    if (hy >= 1 && hy <= Y_FOOTER - 9) {
      if (!(bx >= COV_X - 7 && hy >= COV_Y - 8 && hy <= COV_Y + COV_SIZE + 2)) {
        chBuf[0] = p.headCh;
        gfx.setTextColor(hy < TOP_H ? COL_SEG_PEAK : 0x57EA);
        gfx.drawString(chBuf, bx, hy);
      }
    }
  }

  // 2. Свисающий 26-полосный сегментный эквалайзер на всю ширину 320px
  for (int b = 0; b < EQ_BANDS; ++b) {
    const int bx = x0 + b * colStep;
    int lit = (int)roundf(g_st.spec[b] * (float)maxSegs);
    if (lit > maxSegs) lit = maxSegs;
    int pk = (int)roundf(g_st.specPeak[b] * (float)maxSegs);
    if (pk >= maxSegs) pk = maxSegs - 1;

    for (int s = 0; s < maxSegs; ++s) {
      const int sy = 2 + s * segStep;
      uint16_t col;
      if (s < lit) {
        if (s == lit - 1 && lit > 2) {
          col = COL_SEG_EDGE;
        } else {
          float frac = (float)s / (float)maxSegs;
          if (frac > 0.65f) col = COL_SEG_HI;
          else if (frac > 0.30f) col = COL_SEG_MID;
          else col = COL_SEG_LOW;
        }
      } else if (s == pk && g_st.specPeak[b] > 0.14f) {
        col = COL_SEG_PEAK;
      } else {
        continue; // неактивные сегменты полностью скрыты
      }
      gfx.fillRect(bx, sy, colW, segH, col);
    }
  }
}

static inline void drawTypedLine(LovyanGFX &gfx, int slot, int y, uint8_t fontSize,
                                 uint16_t col, bool showCursor, bool blinkOn,
                                 uint32_t now, float dtSec) {
  const String &full = g_st.fullLines[slot];
  if (full.length() == 0 && !showCursor) return;

  String shown = (g_st.bytePos[slot] >= full.length())
                 ? full
                 : full.substring(0, g_st.bytePos[slot]);

  setSkinFont(gfx, fontSize);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(col);

  const int textW = gfx.textWidth(shown);
  const int lineH = (fontSize >= 20) ? 21 : ((fontSize >= 16) ? 17 : 13);
  const int curW  = (fontSize >= 20) ? 9 : ((fontSize >= 16) ? 7 : 6);

  gfx.setClipRect(TEXT_X, y - 2, TEXT_MAX_W, lineH + 4);

  const bool finishedAll = (g_st.stage >= 3);
  const bool shouldScroll = finishedAll && (textW > TEXT_MAX_W) && (now - g_st.doneMs > 1200UL);

  if (shouldScroll) {
    const int gapPx = 38;
    const int cycle = textW + gapPx;
    g_st.scrollOff[slot] += (int)roundf(dtSec * 36.0f);
    if (g_st.scrollOff[slot] >= cycle) g_st.scrollOff[slot] %= cycle;
    const int drawX = TEXT_X - g_st.scrollOff[slot];
    gfx.drawString(shown, drawX, y);
    if (drawX + cycle < TEXT_X + TEXT_MAX_W) {
      gfx.drawString(shown, drawX + cycle, y);
    }
  } else {
    int drawX = TEXT_X;
    // Во время активной печати этой строки сдвигаем влево, чтобы курсор был виден;
    // после завершения печати строки — показываем с TEXT_X, чтобы не обрезать первую букву!
    if (!finishedAll && g_st.stage == slot && (textW + curW + 2 > TEXT_MAX_W)) {
      drawX = TEXT_X - (textW + curW + 2 - TEXT_MAX_W);
    }
    if (shown.length() > 0) {
      gfx.drawString(shown, drawX, y);
    }
    if (showCursor && blinkOn) {
      int cx = drawX + textW + 2;
      if (cx + curW > TEXT_X + TEXT_MAX_W) cx = TEXT_X + TEXT_MAX_W - curW;
      gfx.fillRect(cx, y + 2, curW, lineH - 4, COL_CURSOR);
    }
  }

  gfx.clearClipRect();
}

static inline void drawCoverArt(LovyanGFX &gfx, const PlayerState &st, uint32_t now) {
  // Тёмная подложка + обложка (или фирменный логотип Wинегрет) в зелёной матричной рамке
  drawAlbumCover(gfx, st, COV_X, COV_Y, COV_SIZE, 0x0546, 0x0040, COL_SEG_HI);

  // Эффект «Матричный дождь»: 14 колонок по 7px сверху вниз открывают обложку
  if (g_st.covRainActive) {
    const uint32_t elapsed = now - g_st.covRainStartMs;
    if (elapsed >= State::COV_RAIN_DUR_MS) {
      g_st.covRainActive = false;
    } else {
    const float t = (float)elapsed / (float)State::COV_RAIN_DUR_MS;
    const uint32_t tick = now / 65UL;
    const int colW = COV_SIZE / State::COV_RAIN_COLS; // 7px
    bool allDone = true;

    gfx.setClipRect(COV_X + 1, COV_Y + 1, COV_SIZE - 2, COV_SIZE - 2);
    gfx.setFont(&fonts::Font0);
    gfx.setTextSize(1);
    gfx.setTextDatum(lgfx::top_left);
    char chBuf[2] = {0, 0};

    for (int c = 0; c < State::COV_RAIN_COLS; ++c) {
      const float delay = (float)g_st.covColDelay[c] * 0.01f;
      const float speed = (float)g_st.covColSpeed[c] * 0.01f;
      float localT = (t - delay) * speed / 0.70f;
      if (localT < 0.0f) localT = 0.0f;
      if (localT > 1.0f) localT = 1.0f;
      if (localT < 1.0f) allDone = false;

      const int revealH = (int)roundf((float)COV_SIZE * localT);
      const int cx = COV_X + c * colW;
      if (revealH < COV_SIZE) {
        // Закрываем ещё не проявленную часть колонки тёмным фоном
        gfx.fillRect(cx, COV_Y + revealH, colW, COV_SIZE - revealH, 0x0020);
        if (localT > 0.0f) {
          // Яркая голова матричного дождя на границе проявления
          if (revealH <= COV_SIZE - 8) {
            chBuf[0] = hashGlyph(c, revealH, tick);
            gfx.setTextColor(COL_SEG_PEAK);
            gfx.drawString(chBuf, cx + 1, COV_Y + revealH);
          }
          if (revealH + 9 <= COV_SIZE - 8) {
            chBuf[0] = hashGlyph(c + 3, revealH + 9, tick);
            gfx.setTextColor(COL_TXT_TITLE);
            gfx.drawString(chBuf, cx + 1, COV_Y + revealH + 9);
          }
        }
      }
    }
    gfx.clearClipRect();
    if (allDone) {
      g_st.covRainActive = false;
    }
    }
  }

  // Рамка и светящиеся угловые скобки терминала Матрицы
  gfx.drawRect(COV_X, COV_Y, COV_SIZE, COV_SIZE, 0x0546);
  const int x2 = COV_X + COV_SIZE - 1;
  const int y2 = COV_Y + COV_SIZE - 1;
  gfx.drawFastHLine(COV_X, COV_Y, 6, COL_SEG_HI);
  gfx.drawFastVLine(COV_X, COV_Y, 6, COL_SEG_HI);
  gfx.drawFastHLine(x2 - 5, COV_Y, 6, COL_SEG_HI);
  gfx.drawFastVLine(x2, COV_Y, 6, COL_SEG_HI);
  gfx.drawFastHLine(COV_X, y2, 6, COL_SEG_HI);
  gfx.drawFastVLine(COV_X, y2 - 5, 6, COL_SEG_HI);
  gfx.drawFastHLine(x2 - 5, y2, 6, COL_SEG_HI);
  gfx.drawFastVLine(x2, y2 - 5, 6, COL_SEG_HI);

  // Мини-бейдж избранного в правом верхнем углу обложки
  if (st.isFavorite) {
    gfx.fillRect(x2 - 11, COV_Y + 1, 10, 10, 0x0080);
    gfx.setFont(&fonts::Font0);
    gfx.setTextSize(1);
    gfx.setTextDatum(lgfx::middle_center);
    gfx.setTextColor(COL_SEG_HI);
    gfx.drawString("*", x2 - 6, COV_Y + 6);
  }
}

static inline void drawVuPhosphorBlocks(LovyanGFX &gfx, const PlayerState &st) {
  const int x0 = 10;
  const int labelW = 14;
  const int segs = 28;
  const int segW = 8;
  const int gap = 2;
  const int rowH = 8;

  auto drawRow = [&](const char *lbl, float val, float peak, int ry) {
    gfx.setFont(&fonts::Font0);
    gfx.setTextSize(1);
    gfx.setTextDatum(lgfx::top_left);
    gfx.setTextColor(0x366C);
    gfx.drawString(lbl, x0, ry);

    int active = (int)roundf(val * (float)segs);
    if (active > segs) active = segs;
    int pkIdx = (int)roundf(peak * (float)segs);
    if (pkIdx >= segs) pkIdx = segs - 1;

    for (int i = 0; i < segs; ++i) {
      int sx = x0 + labelW + i * (segW + gap);
      uint16_t col;
      if (i < active) {
        if (i >= segs - 4) col = COL_VU_TOP;
        else if (i >= segs - 9) col = COL_SEG_HI;
        else col = COL_VU_MID;
      } else if (i == pkIdx && peak > 0.05f) {
        col = COL_TXT_STATION;
      } else {
        col = COL_VU_OFF;
      }
      gfx.fillRect(sx, ry, segW, rowH, col);
    }
  };

  drawRow("L", constrain((float)st.vuLeft * 0.01f, 0.0f, 1.0f), g_st.peakL, Y_VU + 3);
  drawRow("R", constrain((float)st.vuRight * 0.01f, 0.0f, 1.0f), g_st.peakR, Y_VU + 14);
}

static inline String formatDateRu() {
  static const char *kDays[7] = {"вс", "пн", "вт", "ср", "чт", "пт", "сб"};
  time_t t = time(nullptr);
  struct tm ti;
  if (t > 100000 && localtime_r(&t, &ti) != nullptr && ti.tm_year >= 120) {
    char buf[24];
    int wd = (ti.tm_wday >= 0 && ti.tm_wday < 7) ? ti.tm_wday : 0;
    snprintf(buf, sizeof(buf), "%02d.%02d.%04d %s",
             ti.tm_mday, ti.tm_mon + 1, ti.tm_year + 1900, kDays[wd]);
    return String(buf);
  }
  return "--.--.----";
}

static inline void drawFooter(LovyanGFX &gfx, const PlayerState &st, uint32_t now) {
  // Тонкая фосфорная разделительная линия (Y_FOOTER = 207)
  gfx.drawFastHLine(8, Y_FOOTER, 304, COL_SEP);

  // --- СЛЕВА: Wi-Fi столбики + Дата в формате "30.12.2026 ср" ---
  int bars = 0;
  if (st.wifiRssi != 0 && st.wifiRssi > -120) {
    if (st.wifiRssi > -58) bars = 4;
    else if (st.wifiRssi > -68) bars = 3;
    else if (st.wifiRssi > -78) bars = 2;
    else bars = 1;
  }
  const int wx = 10, wy = 211;
  for (int i = 0; i < 4; ++i) {
    int bh = 3 + i * 2;
    gfx.fillRect(wx + i * 4, wy + (9 - bh), 2, bh, (i < bars) ? COL_TXT_TITLE : COL_WIFI_OFF);
  }

  String dateStr = formatDateRu();
  if (dateStr != g_st.lastDateStr) {
    g_st.lastDateStr = dateStr;
    if (g_st.dtStage == 0) {
      g_st.dateBytePos = 0;
      g_st.dateTypeMs = now;
    }
  }
  if (g_st.dateBytePos < dateStr.length() && (now - g_st.dateTypeMs) >= TYPE_DELAY_MS) {
    g_st.dateBytePos = utf8NextChar(dateStr, g_st.dateBytePos);
    g_st.dateTypeMs = now;
    if (g_st.dtStage == 1 && g_st.dateBytePos >= dateStr.length()) {
      g_st.dtStage = 2;
      g_st.clockCharsShown = 0;
      g_st.clockTypeMs = now;
    }
  }
  setSkinFont(gfx, 12);
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(COL_DATE);
  if (g_st.dateBytePos < dateStr.length()) {
    String dPart = dateStr.substring(0, g_st.dateBytePos);
    if (dPart.length() > 0) gfx.drawString(dPart, 8, 223);
    int dCurX = 8 + gfx.textWidth(dPart) + 2;
    if (dCurX + 6 > 122) dCurX = 116;
    gfx.fillRect(dCurX, 224, 6, 11, COL_CURSOR);
  } else {
    gfx.drawString(dateStr, 8, 223);
  }

  // --- ЦЕНТР: кодек + битрейт и полоска громкости ---
  String info;
  if (st.codecInfo.length() > 0 && st.bitrateKbps > 0) {
    info = st.codecInfo + " " + String(st.bitrateKbps) + "k";
  } else if (st.codecInfo.length() > 0) {
    info = st.codecInfo;
  } else if (st.bitrateKbps > 0) {
    info = String(st.bitrateKbps) + " kbps";
  } else {
    info = st.isPlaying ? "PLAY" : "PAUSE";
  }
  gfx.setFont(&fonts::Font0);
  gfx.setTextSize(1);
  gfx.setTextDatum(lgfx::top_center);
  gfx.setTextColor(0x26EC);
  gfx.drawString(info, 174, 212);

  const int barX = 128, barY = 226, barW = 84, barH = 6;
  gfx.fillRect(barX, barY, barW, barH, COL_BAR_BG);
  int volPct = constrain(st.volume, 0, 100);
  int fillW = (barW * volPct) / 100;
  if (fillW > 0) {
    gfx.fillRect(barX, barY, fillW, barH, COL_SEG_MID);
    if (fillW > 2) gfx.fillRect(barX + fillW - 2, barY, 2, barH, COL_VU_TOP);
  }
  gfx.setTextDatum(lgfx::top_left);
  gfx.setTextColor(COL_DIM_GREEN);
  gfx.drawString(String(volPct), barX + barW + 4, 225);

  // --- СПРАВА: Часы с эффектом печатной машинки (после даты при смене трека или при смене минуты) ---
  String rawClk = st.timeStr.length() >= 4 ? st.timeStr : String("--:--");
  if (rawClk != g_st.lastClockStr) {
    g_st.lastClockStr = rawClk;
    if (g_st.dtStage == 0) {
      g_st.clockCharsShown = 0;
      g_st.clockTypeMs = now;
    }
  }
  if (g_st.dtStage != 1 && g_st.clockCharsShown < rawClk.length() && (now - g_st.clockTypeMs) >= TYPE_DELAY_MS) {
    g_st.clockCharsShown++;
    g_st.clockTypeMs = now;
    if (g_st.dtStage == 2 && g_st.clockCharsShown >= rawClk.length()) {
      g_st.dtStage = 0;
    }
  }
  setSkinFont(gfx, 20);
  const int fullClkW = gfx.textWidth(rawClk);
  const int clkX = 312 - fullClkW;
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(COL_CLOCK);
  if (g_st.clockCharsShown < rawClk.length()) {
    String part = rawClk.substring(0, g_st.clockCharsShown);
    if (part.length() > 0) gfx.drawString(part, clkX, 224);
    int curX = clkX + gfx.textWidth(part) + 2;
    if (curX + 8 > 316) curX = 308;
    gfx.fillRect(curX, 215, 8, 17, COL_CURSOR);
  } else {
    String clk = rawClk;
    if (((now / 500UL) & 1) != 0) {
      int colonIdx = clk.indexOf(':');
      if (colonIdx >= 0) clk.setCharAt(colonIdx, ' ');
    }
    gfx.drawString(clk, clkX, 224);
  }
}

static inline void renderMatrix(LovyanGFX &gfx, const PlayerState &st) {
  const uint32_t now = millis();
  if (!g_st.initialized) {
    g_st.initialized = true;
    g_st.lastFrameMs = now;
    g_st.rng = now ^ 0x5A3C19F7UL;
  }
  uint32_t dtMs = now - g_st.lastFrameMs;
  if (dtMs > 200UL) dtMs = 200UL;
  g_st.lastFrameMs = now;
  const float dtSec = (float)dtMs * 0.001f;

  // Готовим 3 строки терминала (Станция/Источник, Трек, Исполнитель)
  String l0 = st.stationName.length() > 0 ? st.stationName
              : (st.album.length() > 0 ? st.album : String("Радио Wинегрет"));
  String l1 = st.title;
  String l2 = st.artist;
  if (l1.length() == 0 && l2.length() > 0) {
    l1 = l2;
    l2 = "";
  }
  if (l2 == l0) l2 = "";

  // Проверяем смену станции или трека → запускаем печатную машинку и матричный дождь на обложке
  if (l0 != g_st.fullLines[0]) {
    resetTyper(true, l0, l1, l2, now);
    startCoverRain(now);
  } else if (l1 != g_st.fullLines[1] || l2 != g_st.fullLines[2]) {
    resetTyper(false, l0, l1, l2, now);
    startCoverRain(now);
  }

  // Также запускаем матричный дождь, когда асинхронно догрузилась новая обложка трека
  const uint32_t covHash = calcCoverHash(st);
  if (covHash != g_st.lastCovHash) {
    g_st.lastCovHash = covHash;
    if (covHash != 0) startCoverRain(now);
  }

  updateTyper(now);
  updateSpectrumAndDrops(st, now, dtSec);

  // Очистка фона
  gfx.fillScreen(COL_BG);

  // 1. Свисающий 26-полосный EQ + падающие символы-пики на весь экран
  drawTopEqAndDrops(gfx);

  // 2. Обложка справа (с эффектом «Матричный дождь» при смене трека/обложки)
  drawCoverArt(gfx, st, now);

  // 3. Терминальный блок текста с печатной машинкой и мигающим курсором на последней строке
  int lastNonEmpty = 2;
  if (g_st.fullLines[2].length() == 0) {
    lastNonEmpty = (g_st.fullLines[1].length() > 0) ? 1 : 0;
  }
  const bool blinkOn = (g_st.stage < 3) ? true : (((now / 480UL) & 1) == 0);

  drawTypedLine(gfx, 0, Y_STATION, 20, COL_TXT_STATION,
                (g_st.stage == 0) || (g_st.stage >= 3 && g_st.dtStage == 0 && lastNonEmpty == 0), blinkOn, now, dtSec);
  drawTypedLine(gfx, 1, Y_TITLE,   16, COL_TXT_TITLE,
                (g_st.stage == 1) || (g_st.stage >= 3 && g_st.dtStage == 0 && lastNonEmpty == 1), blinkOn, now, dtSec);
  drawTypedLine(gfx, 2, Y_ARTIST,  12, COL_TXT_ARTIST,
                (g_st.stage == 2) || (g_st.stage >= 3 && g_st.dtStage == 0 && lastNonEmpty == 2), blinkOn, now, dtSec);

  // 4. Нижний L/R VU-метр «Фосфор-блоки» (Y_VU = 174)
  drawVuPhosphorBlocks(gfx, st);

  // 5. Футер (Y_FOOTER = 207..240): слева дата 30.12.2026 ср, центр кодек+громкость, справа часы
  drawFooter(gfx, st, now);
}

} // namespace MatrixSkin
