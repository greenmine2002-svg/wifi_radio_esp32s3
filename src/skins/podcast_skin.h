#pragma once
// ============================================================================
// СКИНЫ ДЛЯ ПОДКАСТОВ И АУДИОКНИГ (ID 30: On-Air Studio, ID 31: Broadcast Console,
// ID 32: Minimal Dark) — обложка 96x96, живой индикатор голоса, 2-строчное
// название выпуска/главы, частичная перерисовка нижней деки (60 строк),
// а также списки полок/выпусков/глав в той же палитре.
// ============================================================================
#include <LovyanGFX.hpp>
#include <Arduino.h>
#include <vector>
#include <math.h>
#include <stdio.h>
#include "player_skins.h"

struct PodcastSkinState {
  uint8_t style = 0;          // 0 = On-Air Studio (30), 1 = Broadcast Console (31), 2 = Minimal Dark (32)
  String sourceLabel;         // "ПОДКАСТЫ", "КНИГА В УХЕ", "АУДИОКНИГИ"
  String itemUnit;            // "Выпуск" или "Глава"
  String title;               // Название подкаста / книги
  String author;              // Автор / ведущий / носитель
  String episodeTitle;        // Название текущего выпуска / главы
  int currentItem = 0;        // 1-based
  int totalItems = 0;
  uint32_t elapsedSec = 0;
  uint32_t totalSec = 0;
  int volume = 50;            // 0..100
  String timeStr;             // "21:15"
  int wifiRssi = -60;
  bool wifiConnected = true;
  bool isPlaying = false;
  bool isBusy = false;
  int vuLeft = 0;             // 0..100
  int vuRight = 0;            // 0..100
  uint8_t spectrum[16] = {};  // 0..100
  const uint16_t* cover565 = nullptr;
  int coverW = 0;
  int coverH = 0;
};

namespace PodcastSkin {

struct Palette {
  uint16_t bgTop, bgBot, topBar, cardBg, borderCol, acc1, acc2, txtMain, txtSub, txtMuted, selBg;
};

inline Palette getPalette(uint8_t style) {
  if (style == 1) {
    // B: Broadcast Console (графит + тёплый янтарь)
    return Palette{
      0x10A2, 0x18E4, 0x2125, 0x2125, 0x41C4,
      0xFD20, 0xE8E3, 0xFF77, 0xFDE7, 0x9CF3, 0x39A4
    };
  }
  if (style == 2) {
    // C: Minimal Dark (глубокий тёмно-синий + голубой/сиреневый)
    return Palette{
      0x0862, 0x10C4, 0x08A4, 0x10E5, 0x21AA,
      0x653F, 0xC43F, 0xFFFF, 0x963F, 0x7C54, 0x19AE
    };
  }
  // A: On-Air Studio (тёмная студия + фиолетово-бирюзовый неон)
  return Palette{
    0x0863, 0x1085, 0x18A6, 0x18A6, 0x396D,
    0xA2BF, 0x26BF, 0xF7DF, 0xC5BF, 0x8C35, 0x294B
  };
}

inline String fmtMmSs(uint32_t sec) {
  char buf[16];
  uint32_t h = sec / 3600;
  uint32_t m = (sec % 3600) / 60;
  uint32_t s = sec % 60;
  if (h > 0) snprintf(buf, sizeof(buf), "%lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)s);
  else snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)m, (unsigned long)s);
  return String(buf);
}

inline String trimToWidth(LovyanGFX& gfx, String s, int maxW) {
  if (gfx.textWidth(s) <= maxW) return s;
  while (s.length() > 0 && gfx.textWidth(s + "...") > maxW) {
    size_t cut = s.length() - 1;
    while (cut > 0 && (((uint8_t)s[cut] & 0xC0) == 0x80)) cut--;
    s.remove(cut);
  }
  return s + "...";
}

inline void drawCover96(LovyanGFX& gfx, const PodcastSkinState& st, const Palette& pal, int x, int y) {
  const int S = 96;
  if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
    if (st.coverW == S && st.coverH == S) {
      gfx.pushImage(x, y, S, S, st.cover565);
    } else {
      uint16_t row[96];
      for (int dy = 0; dy < S; ++dy) {
        int sy = dy * st.coverH / S;
        for (int dx = 0; dx < S; ++dx) {
          int sx = dx * st.coverW / S;
          row[dx] = st.cover565[sy * st.coverW + sx];
        }
        gfx.pushImage(x, y + dy, S, 1, row);
      }
    }
  } else {
    gfx.fillRoundRect(x, y, S, S, 6, pal.cardBg);
    int cx = x + S / 2;
    int cy = y + S / 2 - 4;
    gfx.drawCircle(cx, cy, 32, pal.borderCol);
    gfx.drawCircle(cx, cy, 22, pal.borderCol);
    gfx.fillRoundRect(cx - 8, cy - 18, 17, 26, 8, pal.acc1);
    gfx.drawArc(cx, cy - 2, 13, 15, 10, 170, pal.acc2);
    gfx.drawFastVLine(cx, cy + 13, 10, pal.acc2);
    gfx.drawFastHLine(cx - 10, cy + 23, 21, pal.acc2);
  }
  gfx.drawRoundRect(x, y, S, S, 6, pal.borderCol);
  gfx.drawRoundRect(x - 1, y - 1, S + 2, S + 2, 7, pal.bgTop);
}

inline void drawBottomDeck(LovyanGFX& gfx, const PodcastSkinState& st) {
  const Palette pal = getPalette(st.style);
  gfx.fillRect(0, 182, 320, 58, pal.topBar);
  gfx.drawFastHLine(0, 182, 320, pal.borderCol);

  // Прогресс-бар
  const int pbX = 14, pbY = 194, pbW = 292, pbH = 6;
  gfx.fillRoundRect(pbX, pbY, pbW, pbH, 3, pal.borderCol);
  float frac = (st.totalSec > 0) ? constrain((float)st.elapsedSec / (float)st.totalSec, 0.0f, 1.0f) : 0.0f;
  int fillW = max(6, (int)roundf(pbW * frac));
  gfx.fillRoundRect(pbX, pbY, fillW, pbH, 3, pal.acc1);
  if (fillW > 20) {
    gfx.fillRoundRect(pbX + fillW / 2, pbY, fillW - fillW / 2, pbH, 3, pal.acc2);
  }
  gfx.fillCircle(pbX + fillW, pbY + pbH / 2, 4, 0xFFFF);

  // Время и статус
  gfx.setFont(&fonts::Font0);
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(pal.txtMain);
  gfx.drawString(fmtMmSs(st.elapsedSec), 14, 214);

  gfx.setTextDatum(lgfx::middle_right);
  gfx.setTextColor(pal.txtMuted);
  gfx.drawString(st.totalSec > 0 ? fmtMmSs(st.totalSec) : "--:--", 306, 214);

  gfx.setTextDatum(lgfx::middle_center);
  setSkinFont(gfx, 12);
  gfx.setTextColor(pal.txtSub);
  const char* midTxt = st.isBusy ? "Загрузка..." : (st.isPlaying ? "-30с   PLAY   +30с" : "-30с   PAUSE   +30с");
  gfx.drawString(midTxt, 160, 214);

  gfx.setFont(&fonts::Font0);
  gfx.setTextColor(pal.txtMuted);
  gfx.drawString("OK: SPISOK   HOLD UP/DN: NEXT/PREV", 160, 231);
  gfx.setTextDatum(lgfx::top_left);
}

inline bool drawTitleMarquee(LovyanGFX& gfx, const PodcastSkinState& st) {
  const Palette pal = getPalette(st.style);
  const int rx = 116, rw = 194, ty = 50, th = 24;
  gfx.fillRect(rx, ty, rw, th, pal.bgTop);
  String mainT = st.title.length() ? st.title : "Не выбран";
  setSkinFont(gfx, 16);
  gfx.setTextColor(pal.txtMain);
  bool needsScroll = (gfx.textWidth(mainT) > rw);
  gfx.setClipRect(rx, ty, rw, th);
  drawSkinMarquee(gfx, mainT, 16, rx, 62, rw);
  gfx.clearClipRect();
  return needsScroll;
}

inline void drawVoiceMeter(LovyanGFX& gfx, const PodcastSkinState& st) {
  const Palette pal = getPalette(st.style);
  const int rx = 116, rw = 194, vuY = 102;
  // Фон разделён на y = 120: верхняя часть pal.bgTop, нижняя pal.bgBot
  gfx.fillRect(rx, vuY, rw, 120 - vuY, pal.bgTop);
  gfx.fillRect(rx, 120, rw, 24 - (120 - vuY), pal.bgBot);
  if (st.style == 0) {
    // A: On-Air Studio — 16 полос спектра
    const int bars = 16;
    const int bw = 10;
    for (int i = 0; i < bars; ++i) {
      int lvl = st.isPlaying ? max((int)st.spectrum[i], (st.vuLeft + st.vuRight) / 4) : 6;
      int bh = max(3, (lvl * 22) / 100);
      uint16_t col = (bh > 13) ? pal.acc2 : pal.acc1;
      gfx.fillRoundRect(rx + i * 12, vuY + 22 - bh, bw, bh, 1, col);
    }
  } else if (st.style == 1) {
    // B: Broadcast Console — 2-канальный LED L/R
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::middle_left);
    gfx.setTextColor(pal.txtMuted);
    gfx.drawString("L", rx, vuY + 5);
    gfx.drawString("R", rx, vuY + 16);
    const int segs = 14;
    int lvlL = st.isPlaying ? (st.vuLeft * segs + 50) / 100 : 0;
    int lvlR = st.isPlaying ? (st.vuRight * segs + 50) / 100 : 0;
    for (int s = 0; s < segs; ++s) {
      uint16_t onCol = (s < 9) ? 0x2FE4 : ((s < 12) ? 0xFD20 : 0xF800);
      uint16_t offCol = 0x2966;
      gfx.fillRect(rx + 12 + s * 13, vuY + 2, 10, 6, (s < lvlL) ? onCol : offCol);
      gfx.fillRect(rx + 12 + s * 13, vuY + 13, 10, 6, (s < lvlR) ? onCol : offCol);
    }
  } else {
    // C: Minimal Dark — симметричная волна
    const int bars = 24;
    float prog = (st.totalSec > 0) ? ((float)st.elapsedSec / (float)st.totalSec) : 0.0f;
    for (int i = 0; i < bars; ++i) {
      int sp = max((int)st.spectrum[(i * 16) / bars], (st.vuLeft + st.vuRight) / 3);
      float env = sinf(((float)i / (float)(bars - 1)) * 3.14159f);
      int lvl = st.isPlaying ? max(12, (int)(sp * env)) : (int)(16 * env);
      int h = max(2, (lvl * 20) / 100);
      uint16_t col = ((float)i / (float)bars <= prog) ? pal.acc1 : pal.borderCol;
      gfx.fillRoundRect(rx + i * 8, vuY + 11 - h / 2, 5, h, 1, col);
    }
  }
}

inline void renderPodcastSkin(LovyanGFX& gfx, const PodcastSkinState& st) {
  const Palette pal = getPalette(st.style);

  // Фон
  gfx.fillRect(0, 0, 320, 120, pal.bgTop);
  gfx.fillRect(0, 120, 320, 120, pal.bgBot);

  // Верхний статус-бар (0..22)
  gfx.fillRect(0, 0, 320, 22, pal.topBar);
  gfx.drawFastHLine(0, 22, 320, pal.borderCol);

  // Бейдж ON AIR / PAUSE
  gfx.fillRoundRect(8, 4, 54, 14, 7, st.isPlaying ? 0x4882 : 0x2125);
  gfx.fillCircle(16, 11, 3, st.isPlaying ? 0xF800 : 0x8410);
  gfx.setFont(&fonts::Font0);
  gfx.setTextDatum(lgfx::middle_left);
  gfx.setTextColor(st.isPlaying ? 0xFC92 : 0xCE79);
  gfx.drawString(st.isPlaying ? "ON AIR" : "PAUSE", 23, 11);

  gfx.setTextDatum(lgfx::middle_center);
  setSkinFont(gfx, 12);
  gfx.setTextColor(pal.txtSub);
  gfx.drawString(st.sourceLabel.length() ? st.sourceLabel : "ПОДКАСТЫ", 160, 11);

  char rbuf[24];
  snprintf(rbuf, sizeof(rbuf), "%s V%d%%", st.timeStr.c_str(), st.volume);
  gfx.setFont(&fonts::Font0);
  gfx.setTextDatum(lgfx::middle_right);
  gfx.setTextColor(pal.txtMain);
  gfx.drawString(rbuf, 312, 11);

  // Обложка 96x96 слева
  const int covX = 10, covY = 30;
  drawCover96(gfx, st, pal, covX, covY);

  // Правая колонка (x = 116..310)
  const int rx = 116, rw = 194;

  // Бейдж «Выпуск N / M» или «Глава N / M»
  char badgeBuf[32];
  if (st.totalItems > 0) {
    snprintf(badgeBuf, sizeof(badgeBuf), "%s %d / %d",
             st.itemUnit.length() ? st.itemUnit.c_str() : "Выпуск",
             st.currentItem, st.totalItems);
  } else {
    snprintf(badgeBuf, sizeof(badgeBuf), "%s", st.isBusy ? "Загрузка..." : "Нет данных");
  }
  gfx.fillRoundRect(rx, covY, 108, 16, 4, pal.cardBg);
  gfx.drawRoundRect(rx, covY, 108, 16, 4, pal.acc1);
  gfx.setTextDatum(lgfx::middle_center);
  setSkinFont(gfx, 12);
  gfx.setTextColor(pal.acc1);
  gfx.drawString(badgeBuf, rx + 54, covY + 8);

  // Название подкаста / книги (с бегущей строкой, если не помещается)
  drawTitleMarquee(gfx, st);

  // Автор
  gfx.setTextDatum(lgfx::middle_left);
  setSkinFont(gfx, 12);
  gfx.setTextColor(pal.txtSub);
  if (st.author.length() > 0) {
    gfx.drawString(trimToWidth(gfx, st.author, rw), rx, covY + 52);
  }

  // Живой индикатор голоса (зависит от стиля 0/1/2)
  drawVoiceMeter(gfx, st);

  // Карточка названия выпуска / главы (y = 134..176, 2 строки)
  gfx.fillRoundRect(10, 134, 300, 42, 6, pal.cardBg);
  gfx.drawRoundRect(10, 134, 300, 42, 6, pal.borderCol);
  String ep = st.episodeTitle.length() ? st.episodeTitle : (st.isBusy ? "Загрузка..." : "—");
  setSkinFont(gfx, 12);
  gfx.setTextDatum(lgfx::middle_left);
  const int epMaxW = 284;
  if (gfx.textWidth(ep) <= epMaxW) {
    gfx.setTextColor(pal.txtMain);
    gfx.drawString(ep, 18, 155);
  } else {
    int len = (int)ep.length();
    int cutPos = -1;
    for (int i = 0; i < len; ++i) {
      if (ep[i] == ' ' && i > 0) {
        if (gfx.textWidth(ep.substring(0, i)) <= epMaxW) cutPos = i;
        else break;
      }
    }
    if (cutPos <= 0) {
      int i = 0;
      while (i < len) {
        uint8_t c = (uint8_t)ep[i];
        int cl = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
        if (i + cl > len) cl = len - i;
        if (gfx.textWidth(ep.substring(0, i + cl)) > epMaxW && i > 0) break;
        i += cl;
      }
      cutPos = max(1, i);
    }
    String l1 = ep.substring(0, cutPos); l1.trim();
    String l2 = ep.substring(cutPos);    l2.trim();
    gfx.setTextColor(pal.txtMain);
    gfx.drawString(l1, 18, 146);
    gfx.setTextColor(pal.txtSub);
    gfx.drawString(trimToWidth(gfx, l2, epMaxW), 18, 165);
  }

  // Нижняя дека (182..240)
  drawBottomDeck(gfx, st);
}

// Список подписок / полки / выпусков / глав в палитре выбранного скина
inline void renderPodcastList(LovyanGFX& gfx, const String& header,
                              const std::vector<String>& items, int selectedIdx,
                              const String& footer, uint8_t style) {
  const Palette pal = getPalette(style);
  gfx.fillScreen(pal.bgTop);
  gfx.fillRect(0, 0, 320, 28, pal.topBar);
  gfx.drawFastHLine(0, 28, 320, pal.acc1);
  gfx.fillRect(8, 7, 4, 14, pal.acc1);

  gfx.setTextDatum(lgfx::middle_left);
  setSkinFont(gfx, 16);
  gfx.setTextColor(pal.txtMain);
  gfx.drawString(trimToWidth(gfx, header, 240), 18, 14);

  if (!items.empty()) {
    gfx.setFont(&fonts::Font0);
    gfx.setTextDatum(lgfx::middle_right);
    gfx.setTextColor(pal.txtSub);
    char cntBuf[20];
    snprintf(cntBuf, sizeof(cntBuf), "%d/%d", selectedIdx + 1, (int)items.size());
    gfx.drawString(cntBuf, 312, 14);
  }

  const int visibleRows = 7;
  const int rowH = 26;
  const int listY = 33;
  int total = (int)items.size();
  if (total == 0) {
    gfx.setTextDatum(lgfx::middle_center);
    setSkinFont(gfx, 16);
    gfx.setTextColor(pal.txtMuted);
    gfx.drawString("Список пуст", 160, 120);
  } else {
    selectedIdx = constrain(selectedIdx, 0, total - 1);
    int startIdx = max(0, min(selectedIdx - visibleRows / 2, total - visibleRows));
    setSkinFont(gfx, 12);
    gfx.setTextDatum(lgfx::middle_left);
    for (int i = 0; i < visibleRows && (startIdx + i) < total; ++i) {
      int idx = startIdx + i;
      int y = listY + i * rowH;
      bool sel = (idx == selectedIdx);
      if (sel) {
        gfx.fillRoundRect(6, y, 308, rowH - 2, 5, pal.selBg);
        gfx.drawRoundRect(6, y, 308, rowH - 2, 5, pal.acc1);
        gfx.fillRect(8, y + 4, 3, rowH - 10, pal.acc2);
      }
      gfx.setTextColor(sel ? pal.txtMain : pal.txtSub);
      gfx.drawString(trimToWidth(gfx, items[idx], 292), 16, y + (rowH - 2) / 2);
    }
  }

  gfx.fillRect(0, 218, 320, 22, pal.topBar);
  gfx.drawFastHLine(0, 218, 320, pal.borderCol);
  gfx.setTextDatum(lgfx::middle_center);
  setSkinFont(gfx, 12);
  gfx.setTextColor(pal.txtMuted);
  gfx.drawString(trimToWidth(gfx, footer, 308), 160, 229);
  gfx.setTextDatum(lgfx::top_left);
}

} // namespace PodcastSkin
