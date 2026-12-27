#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <LovyanGFX.hpp>
#include <time.h>
#include "player_skins.h"

namespace CustomSkin {

static constexpr int MAX_SLOTS   = 5;   // IDs 100..104
static constexpr int MAX_WIDGETS = 36;

enum WidgetType : uint8_t {
  WT_NONE = 0,
  WT_RECT, WT_LINE, WT_COVER,
  WT_STATION, WT_TITLE, WT_ARTIST, WT_CODEC,
  WT_CLOCK, WT_DATE, WT_WEATHER, WT_WIFI,
  WT_TIME, WT_PROGRESS, WT_VOL_BAR, WT_VOL_TXT,
  WT_VU_BARS, WT_VU_NEEDLE, WT_SPECTRUM, WT_LABEL
};

struct Widget {
  WidgetType type = WT_NONE;
  int16_t x = 0, y = 0, w = 0, h = 0;
  uint16_t color = 0xFFFF;
  uint16_t color2 = 0xFFE0;
  uint16_t color3 = 0xF800;
  uint16_t bg = 0x0000;
  bool hasBg = false;
  bool hasColor = true;
  uint8_t size = 12;
  uint8_t r = 0;
  char align = 'L';
  char text[32] = {0};
};

static int loadedSlot = -1;
static bool loadedOk = false;
static bool loadedHasBg = false;
static bool loadedNeedsFft = false;
static uint16_t bgColor565 = 0x0000;
static char loadedName[40] = {0};
static Widget widgets[MAX_WIDGETS];
static int widgetCount = 0;
static LGFX_Sprite bgSprite;
static bool bgSpriteReady = false;

inline uint16_t parseHex565(const char* hex, uint16_t defVal = 0xFFFF) {
  if (!hex || hex[0] != '#' || strlen(hex) < 7) return defVal;
  uint32_t rgb = strtoul(hex + 1, nullptr, 16);
  uint8_t r = (rgb >> 16) & 0xFF;
  uint8_t g = (rgb >> 8) & 0xFF;
  uint8_t b = rgb & 0xFF;
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline WidgetType parseType(const char* t) {
  if (!t) return WT_NONE;
  if (!strcmp(t, "rect"))       return WT_RECT;
  if (!strcmp(t, "line"))       return WT_LINE;
  if (!strcmp(t, "cover"))      return WT_COVER;
  if (!strcmp(t, "station"))    return WT_STATION;
  if (!strcmp(t, "title"))      return WT_TITLE;
  if (!strcmp(t, "artist"))     return WT_ARTIST;
  if (!strcmp(t, "codec"))      return WT_CODEC;
  if (!strcmp(t, "clock"))      return WT_CLOCK;
  if (!strcmp(t, "date"))       return WT_DATE;
  if (!strcmp(t, "weather"))    return WT_WEATHER;
  if (!strcmp(t, "wifi"))       return WT_WIFI;
  if (!strcmp(t, "time"))       return WT_TIME;
  if (!strcmp(t, "progress"))   return WT_PROGRESS;
  if (!strcmp(t, "volume_bar")) return WT_VOL_BAR;
  if (!strcmp(t, "volume_txt")) return WT_VOL_TXT;
  if (!strcmp(t, "vu_bars"))    return WT_VU_BARS;
  if (!strcmp(t, "vu_needle"))  return WT_VU_NEEDLE;
  if (!strcmp(t, "spectrum"))   return WT_SPECTRUM;
  if (!strcmp(t, "label"))      return WT_LABEL;
  return WT_NONE;
}

inline String jsonPath(int slot) { return "/skins/s" + String(slot) + ".json"; }
inline String bgPath(int slot)   { return "/skins/s" + String(slot) + ".jpg"; }

inline void invalidate(int slot = -1) {
  if (slot < 0 || slot == loadedSlot) {
    loadedSlot = -1;
    loadedOk = false;
    loadedHasBg = false;
    loadedNeedsFft = false;
    widgetCount = 0;
  }
}

inline String jsonGetStr(const String& obj, const char* key) {
  String pat = "\"" + String(key) + "\"";
  int p = obj.indexOf(pat);
  if (p < 0) return "";
  p = obj.indexOf(':', p + pat.length());
  if (p < 0) return "";
  while (p + 1 < (int)obj.length() && (obj[p + 1] == ' ' || obj[p + 1] == '\t' || obj[p + 1] == '\r' || obj[p + 1] == '\n')) p++;
  if (p + 1 >= (int)obj.length() || obj[p + 1] != '"') return "";
  int s = p + 2;
  String out;
  for (int i = s; i < (int)obj.length(); ++i) {
    char c = obj[i];
    if (c == '\\' && i + 1 < (int)obj.length()) { out += obj[++i]; }
    else if (c == '"') break;
    else out += c;
  }
  return out;
}

inline int jsonGetInt(const String& obj, const char* key, int defVal = 0) {
  String pat = "\"" + String(key) + "\"";
  int p = obj.indexOf(pat);
  if (p < 0) return defVal;
  p = obj.indexOf(':', p + pat.length());
  if (p < 0) return defVal;
  while (p + 1 < (int)obj.length() && (obj[p + 1] == ' ' || obj[p + 1] == '\t' || obj[p + 1] == '\r' || obj[p + 1] == '\n')) p++;
  int s = p + 1;
  if (s >= (int)obj.length()) return defVal;
  char c = obj[s];
  if (c != '-' && (c < '0' || c > '9')) return defVal;
  return obj.substring(s, min((int)obj.length(), s + 12)).toInt();
}

inline String getSlotName(int slot) {
  if (slot < 0 || slot >= MAX_SLOTS) return "";
  if (slot == loadedSlot && loadedOk) return String(loadedName);
  String p = jsonPath(slot);
  if (!LittleFS.exists(p)) return "";
  File f = LittleFS.open(p, "r");
  if (!f) return "";
  String head;
  head.reserve(256);
  while (f.available() && head.length() < 256) head += (char)f.read();
  f.close();
  String nm = jsonGetStr(head, "name");
  return nm.length() ? nm : ("Скин #" + String(slot + 1));
}

inline bool slotExists(int slot) {
  if (slot < 0 || slot >= MAX_SLOTS) return false;
  return LittleFS.exists(jsonPath(slot));
}

inline bool needsSpectrum() {
  return loadedOk && loadedNeedsFft;
}

inline bool loadSlot(int slot) {
  if (slot < 0 || slot >= MAX_SLOTS) return false;
  if (loadedSlot == slot) return loadedOk;

  loadedSlot = slot;
  loadedOk = false;
  loadedHasBg = false;
  loadedNeedsFft = false;
  widgetCount = 0;
  bgColor565 = 0x0000;
  snprintf(loadedName, sizeof(loadedName), "Скин #%d", slot + 1);

  String jp = jsonPath(slot);
  if (!LittleFS.exists(jp)) return false;
  File f = LittleFS.open(jp, "r");
  if (!f) return false;
  size_t sz = f.size();
  if (sz < 10 || sz > 32768) { f.close(); return false; }
  String raw = f.readString();
  f.close();

  int wArrPos = raw.indexOf("\"widgets\"");
  String hdr = (wArrPos > 0) ? raw.substring(0, wArrPos) : raw;
  String nm = jsonGetStr(hdr, "name");
  if (nm.length()) strlcpy(loadedName, nm.c_str(), sizeof(loadedName));
  String bgHex = jsonGetStr(hdr, "bgColor");
  bgColor565 = parseHex565(bgHex.c_str(), 0x0000);

  if (wArrPos >= 0) {
    int pos = raw.indexOf('[', wArrPos);
    int endArr = (pos >= 0) ? raw.lastIndexOf(']') : -1;
    while (pos >= 0 && pos < endArr && widgetCount < MAX_WIDGETS) {
      int os = raw.indexOf('{', pos);
      if (os < 0 || os >= endArr) break;
      int oe = raw.indexOf('}', os);
      if (oe < 0 || oe > endArr) break;
      String o = raw.substring(os, oe + 1);
      pos = oe + 1;

      String tStr = jsonGetStr(o, "type");
      WidgetType wt = parseType(tStr.c_str());
      if (wt == WT_NONE) continue;
      Widget& w = widgets[widgetCount++];
      w = Widget();
      w.type = wt;
      w.x = (int16_t)jsonGetInt(o, "x", 0);
      w.y = (int16_t)jsonGetInt(o, "y", 0);
      w.w = (int16_t)jsonGetInt(o, "w", 16);
      w.h = (int16_t)jsonGetInt(o, "h", 16);
      String c1 = jsonGetStr(o, "color");
      w.hasColor = (c1.length() >= 7 && c1[0] == '#');
      w.color = parseHex565(c1.c_str(), 0xFFFF);
      String c2 = jsonGetStr(o, "color2");
      w.color2 = parseHex565(c2.length() ? c2.c_str() : "#facc15", 0xFFE0);
      String c3 = jsonGetStr(o, "color3");
      w.color3 = parseHex565(c3.length() ? c3.c_str() : "#ef4444", 0xF800);
      String bg = jsonGetStr(o, "bg");
      w.hasBg = (bg.length() >= 7 && bg[0] == '#');
      w.bg = parseHex565(bg.c_str(), 0x0841);
      w.size = (uint8_t)jsonGetInt(o, "size", 12);
      w.r = (uint8_t)jsonGetInt(o, "r", 0);
      String al = jsonGetStr(o, "align");
      w.align = (al.length() && (al[0] == 'C' || al[0] == 'R')) ? al[0] : 'L';
      String tx = jsonGetStr(o, "text");
      strlcpy(w.text, tx.c_str(), sizeof(w.text));
      if (wt == WT_SPECTRUM) loadedNeedsFft = true;
    }
  }

  // Optional 320x240 JPEG background cached in PSRAM sprite
  String bp = bgPath(slot);
  if (LittleFS.exists(bp)) {
    if (!bgSpriteReady) {
      bgSprite.setPsram(true);
      bgSprite.setColorDepth(16);
      bgSpriteReady = (bgSprite.createSprite(320, 240) != nullptr);
    }
    if (bgSpriteReady) {
      bgSprite.fillScreen(bgColor565);
      if (bgSprite.drawJpgFile(LittleFS, bp.c_str(), 0, 0)) {
        loadedHasBg = true;
      }
    }
  }

  loadedOk = true;
  Serial.printf("[SKIN] Loaded slot %d (%s): %d widgets, bg=%d\n",
                slot, loadedName, widgetCount, (int)loadedHasBg);
  return true;
}

inline void drawScaledCover(LovyanGFX& gfx, const PlayerState& st, const Widget& w) {
  if (w.w <= 0 || w.h <= 0) return;
  if (st.cover565 && st.coverW > 0 && st.coverH > 0) {
    if (st.coverW == w.w && st.coverH == w.h) {
      gfx.pushImage(w.x, w.y, w.w, w.h, st.cover565);
    } else {
      static uint16_t rowBuf[320];
      const int cw = min((int)w.w, 320);
      for (int dy = 0; dy < w.h; ++dy) {
        const int sy = dy * st.coverH / w.h;
        const uint16_t* src = st.cover565 + sy * st.coverW;
        for (int dx = 0; dx < cw; ++dx) {
          rowBuf[dx] = src[dx * st.coverW / cw];
        }
        gfx.pushImage(w.x, w.y + dy, cw, 1, rowBuf);
      }
    }
  } else {
    gfx.fillRoundRect(w.x, w.y, w.w, w.h, w.r, 0x10A4);
    const int cx = w.x + w.w / 2, cy = w.y + w.h / 2;
    const int rad = min(w.w, w.h) * 35 / 100;
    gfx.fillCircle(cx, cy, rad, 0x0841);
    gfx.fillCircle(cx, cy, rad / 3, w.color);
    gfx.fillCircle(cx, cy, max(2, rad / 9), 0xFFFF);
  }
  if (w.hasColor) {
    if (w.r > 0) gfx.drawRoundRect(w.x, w.y, w.w, w.h, w.r, w.color);
    else gfx.drawRect(w.x, w.y, w.w, w.h, w.color);
  }
}

inline void drawAlignedText(LovyanGFX& gfx, const Widget& w, const String& text, bool marquee, int slot) {
  if (text.length() == 0 || w.w <= 0 || w.h <= 0) return;
  gfx.setClipRect(w.x, w.y, w.w, w.h);
  gfx.setTextColor(w.color);
  setSkinFont(gfx, w.size);
  const int cy = w.y + w.h / 2;
  const int tw = gfx.textWidth(text);
  if (marquee && tw > w.w) {
    drawSkinMarquee(gfx, text, w.size, w.x, cy, w.w, slot);
  } else {
    if (w.align == 'C') {
      gfx.setTextDatum(lgfx::middle_center);
      gfx.drawString(text, w.x + w.w / 2, cy);
    } else if (w.align == 'R') {
      gfx.setTextDatum(lgfx::middle_right);
      gfx.drawString(text, w.x + w.w, cy);
    } else {
      gfx.setTextDatum(lgfx::middle_left);
      gfx.drawString(text, w.x, cy);
    }
  }
  gfx.clearClipRect();
}

inline void render(LovyanGFX& gfx, const PlayerState& st) {
  const int slot = st.skinId - 100;
  if (!loadSlot(slot)) {
    // Fallback to Studio skin 0 if slot is empty
    PlayerState fb = st;
    fb.skinId = 0;
    renderPlayerSkin(gfx, fb);
    return;
  }

  if (loadedHasBg && bgSpriteReady) {
    bgSprite.pushSprite(&gfx, 0, 0);
  } else {
    gfx.fillScreen(bgColor565);
  }

  for (int i = 0; i < widgetCount; ++i) {
    const Widget& w = widgets[i];
    switch (w.type) {
      case WT_RECT:
        if (w.hasBg) {
          if (w.r > 0) gfx.fillRoundRect(w.x, w.y, w.w, w.h, w.r, w.bg);
          else gfx.fillRect(w.x, w.y, w.w, w.h, w.bg);
        }
        if (w.hasColor) {
          if (w.r > 0) gfx.drawRoundRect(w.x, w.y, w.w, w.h, w.r, w.color);
          else gfx.drawRect(w.x, w.y, w.w, w.h, w.color);
        }
        break;

      case WT_LINE:
        gfx.fillRect(w.x, w.y, w.w, max((int16_t)1, w.h), w.color);
        break;

      case WT_COVER:
        drawScaledCover(gfx, st, w);
        break;

      case WT_STATION: {
        String s = st.stationName.length() ? st.stationName : st.album;
        drawAlignedText(gfx, w, s, true, 0);
        break;
      }

      case WT_TITLE:
        drawAlignedText(gfx, w, st.title, true, 1);
        break;

      case WT_ARTIST:
        drawAlignedText(gfx, w, st.artist, true, 2);
        break;

      case WT_CODEC: {
        String c = st.codecInfo;
        if (st.bitrateKbps > 0) {
          if (c.length()) c += " | ";
          c += String(st.bitrateKbps) + " kbps";
        }
        if (st.sampleRateHz > 0) {
          if (c.length()) c += " | ";
          c += String(st.sampleRateHz);
        }
        drawAlignedText(gfx, w, c, true, 3);
        break;
      }

      case WT_CLOCK:
        drawAlignedText(gfx, w, st.timeStr, false, 0);
        break;

      case WT_DATE: {
        time_t now = time(nullptr);
        struct tm ti;
        if (now > 100000 && localtime_r(&now, &ti)) {
          static const char* wd[7] = {"Вс","Пн","Вт","Ср","Чт","Пт","Сб"};
          char db[16];
          snprintf(db, sizeof(db), "%02d.%02d %s", ti.tm_mday, ti.tm_mon + 1, wd[ti.tm_wday % 7]);
          drawAlignedText(gfx, w, String(db), false, 0);
        }
        break;
      }

      case WT_WEATHER:
        if (st.weatherValid) {
          char wb[16];
          int t = (int)roundf(st.tempC);
          snprintf(wb, sizeof(wb), "%s%d°", t > 0 ? "+" : "", t);
          drawAlignedText(gfx, w, String(wb), false, 0);
        }
        break;

      case WT_WIFI: {
        char rb[16];
        snprintf(rb, sizeof(rb), "%d dBm", st.wifiRssi);
        drawAlignedText(gfx, w, String(rb), false, 0);
        break;
      }

      case WT_TIME: {
        String ts = fmtTime(st.elapsedSec);
        if (st.durationSec > 0) ts += " / " + fmtTime(st.durationSec);
        drawAlignedText(gfx, w, ts, false, 0);
        break;
      }

      case WT_VOL_TXT: {
        int pct = constrain((st.volume * 100 + 10) / 21, 0, 100);
        drawAlignedText(gfx, w, String(pct) + "%", false, 0);
        break;
      }

      case WT_LABEL:
        drawAlignedText(gfx, w, String(w.text), false, 0);
        break;

      case WT_PROGRESS:
      case WT_VOL_BAR: {
        float frac = 0.0f;
        if (w.type == WT_VOL_BAR) {
          frac = constrain((float)st.volume / 21.0f, 0.0f, 1.0f);
        } else if (st.durationSec > 0) {
          frac = constrain((float)st.elapsedSec / (float)st.durationSec, 0.0f, 1.0f);
        }
        if (w.r > 0) gfx.fillRoundRect(w.x, w.y, w.w, w.h, w.r, w.bg);
        else gfx.fillRect(w.x, w.y, w.w, w.h, w.bg);
        int fw = (int)roundf(w.w * frac);
        if (fw > 0) {
          if (w.r > 0) gfx.fillRoundRect(w.x, w.y, fw, w.h, w.r, w.color);
          else gfx.fillRect(w.x, w.y, fw, w.h, w.color);
        }
        break;
      }

      case WT_VU_BARS: {
        const int segs = constrain(w.w / 14, 8, 24);
        const int gap = 3;
        const int sw = max(3, (w.w - (segs - 1) * gap) / segs);
        const int rh = max(3, (w.h - 4) / 2);
        const int vals[2] = { constrain(st.vuLeft, 0, 100), constrain(st.vuRight, 0, 100) };
        for (int row = 0; row < 2; ++row) {
          const int ry = w.y + row * (rh + 4);
          const int lit = (vals[row] * segs + 50) / 100;
          for (int s = 0; s < segs; ++s) {
            const int sx = w.x + s * (sw + gap);
            uint16_t col = w.bg;
            if (s < lit) {
              const int pct = (s * 100) / segs;
              col = (pct >= 80) ? w.color3 : ((pct >= 60) ? w.color2 : w.color);
            }
            gfx.fillRect(sx, ry, sw, rh, col);
          }
        }
        break;
      }

      case WT_VU_NEEDLE: {
        if (w.r > 0) gfx.fillRoundRect(w.x, w.y, w.w, w.h, w.r, w.bg);
        else gfx.fillRect(w.x, w.y, w.w, w.h, w.bg);
        gfx.drawRoundRect(w.x, w.y, w.w, w.h, w.r, 0x4A69);
        const int cx = w.x + w.w / 2;
        const int cy = w.y + w.h - 6;
        const int rad = min((int)(w.w * 44 / 100), (int)(w.h - 14));
        if (rad > 6) {
          gfx.drawArc(cx, cy, rad, rad - 1, 212, 328, w.color2);
          int v = constrain((st.vuLeft + st.vuRight) / 2, 0, 100);
          float deg = 215.0f + 1.1f * v;
          float radA = deg * 0.01745329f;
          int nx = cx + (int)roundf(cosf(radA) * (rad - 2));
          int ny = cy + (int)roundf(sinf(radA) * (rad - 2));
          gfx.drawLine(cx, cy, nx, ny, w.color);
          gfx.fillCircle(cx, cy, 3, w.color2);
        }
        break;
      }

      case WT_SPECTRUM: {
        gfx.fillRect(w.x, w.y, w.w, w.h, w.bg);
        const int bars = 16, gap = 2;
        const int bw = max(2, (w.w - (bars - 1) * gap) / bars);
        for (int b = 0; b < bars; ++b) {
          const int bx = w.x + b * (bw + gap);
          const int bh = (constrain((int)st.spectrum[b], 0, 100) * (w.h - 4)) / 100;
          if (bh > 0) gfx.fillRect(bx, w.y + w.h - bh, bw, bh, w.color);
          const int pk = (constrain((int)st.spectrumPeaks[b], 0, 100) * (w.h - 4)) / 100;
          if (pk > 1) gfx.fillRect(bx, max((int)w.y, w.y + w.h - pk - 2), bw, 2, w.color2);
        }
        break;
      }

      default:
        break;
    }
  }
}

} // namespace CustomSkin
