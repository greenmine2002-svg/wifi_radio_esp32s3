#pragma once

#include <Arduino.h>
#include <LovyanGFX.hpp>

// Устанавливает сглаженный шрифт на переданный LovyanGFX (спрайт или TFT).
// size: 12/16/20 — при ENABLE_VLW_RU_FONTS=1 загружает VLW grayscale (Noto Sans,
// латиница + кириллица), при неудаче/выключенном флаге откатывается на U8g2.
// Реализация находится в wifi_radio.ino (там объявлены данные шрифтов).
void setSkinFont(LovyanGFX& gfx, uint8_t size);

// Глобальное состояние бегущей строки скинов плеера (обновляется в wifi_radio.ino).
extern int playerMarqueeOffset;
extern int playerMarqueeDir;
extern unsigned long playerMarqueePauseUntil;
extern int playerMarqueeRange;

// Рисует текст с круговой бегущей строкой (как в заставке с большой обложкой),
// если он шире maxWidth: плавно плывёт справа налево по кругу с зазором.
// startX — левый край области текста; короткий текст рисуется статично от startX.
// slot (0..3) — независимый слот прокрутки, чтобы на одном экране могли бежать
// одновременно название, исполнитель и альбом.
inline void drawSkinMarquee(LovyanGFX& gfx, const String& text, int fontSize,
                            int startX, int centerY, int maxWidth, int slot = 0) {
  if (text.length() == 0) return;
  if (slot < 0 || slot >= 4) slot = 0;
  setSkinFont(gfx, fontSize);
  const int textW = gfx.textWidth(text);
  gfx.setTextDatum(lgfx::middle_left);
  if (textW <= maxWidth) {
    gfx.drawString(text, startX, centerY);
    return;
  }

  static int loopOffset[4] = {0, 0, 0, 0};
  static unsigned long loopLastMs[4] = {0, 0, 0, 0};
  static String loopLastText[4];

  const unsigned long nowMs = millis();
  if (loopLastText[slot] != text) {
    loopLastText[slot] = text;
    loopOffset[slot] = 0;
    loopLastMs[slot] = nowMs;
  }
  if (loopLastMs[slot] == 0) loopLastMs[slot] = nowMs;
  unsigned long dtMs = nowMs - loopLastMs[slot];
  if (dtMs > 200UL) dtMs = 200UL;
  loopLastMs[slot] = nowMs;

  // Плавная скорость ~42 px/с, бесшовный круг с зазором 36 px
  constexpr float kSpeedPxPerMs = 0.042f;
  const int gapPx = 36;
  const int cycle = textW + gapPx;
  loopOffset[slot] += (int)roundf(dtMs * kSpeedPxPerMs);
  if (loopOffset[slot] >= cycle) loopOffset[slot] %= cycle;

  const int x1 = startX - loopOffset[slot];
  gfx.drawString(text, x1, centerY);
  if (x1 + cycle < startX + maxWidth) {
    gfx.drawString(text, x1 + cycle, centerY);
  }
}

struct PlayerState {
  int skinId;
  bool isPlaylistMode;
  bool isPlaying;
  bool isFavorite;
  String title;
  String artist;
  String album;
  String stationName;   // Название радиостанции (для радио-скинов)
  String* stationNames; // Массив имён станций плейлиста (радио-скины)
  int stationCount;     // Количество станций в плейлисте
  int activeStationIndex; // Индекс текущей станции
  String codecInfo;
  int trackIndex;
  int totalTracks;
  uint32_t bitrateKbps;
  uint32_t sampleRateHz;
  int elapsedSec;
  int durationSec;
  int volume;
  int wifiRssi;
  String timeStr;
  float tempC;
  bool weatherValid;
  int weatherCode;
  uint8_t spectrum[16];
  uint8_t spectrumPeaks[16];
  int vuLeft;
  int vuRight;
  const uint16_t* cover565;
  int coverW;
  int coverH;
  String* playlistItems;
  int* playlistDurations;
  int playlistCount;
  int playingIndex;
  int selectedIndex;
};

inline String fmtTime(int sec) {
  if (sec <= 0) return "--:--";
  char buf[12];
  snprintf(buf, sizeof(buf), "%02d:%02d", sec / 60, sec % 60);
  return String(buf);
}

inline String fmtTemp(float temp) {
  char buf[12];
  int value = (int)roundf(temp);
  snprintf(buf, sizeof(buf), "%s%dC", value > 0 ? "+" : "", value);
  return String(buf);
}

inline void drawAlbumCover(
    LovyanGFX& gfx, const PlayerState& state, int x, int y, int size,
    uint16_t borderColor, uint16_t backgroundColor, uint16_t accentColor) {
  if (state.cover565 && state.coverW > 0 && state.coverH > 0) {
    if (state.coverW == size && state.coverH == size) {
      gfx.pushImage(x, y, size, size, state.cover565);
    } else {
      uint16_t row[126];
      if (size > (int)(sizeof(row) / sizeof(row[0]))) return;
      for (int dy = 0; dy < size; ++dy) {
        const int sourceY = dy * state.coverH / size;
        for (int dx = 0; dx < size; ++dx) {
          const int sourceX = dx * state.coverW / size;
          row[dx] = state.cover565[sourceY * state.coverW + sourceX];
        }
        gfx.pushImage(x, y + dy, size, 1, row);
      }
    }
  } else {
    gfx.fillRoundRect(x, y, size, size, 6, backgroundColor);
    const int centerX = x + size / 2;
    const int centerY = y + size / 2;
    gfx.fillCircle(centerX, centerY, size * 0.38f, 0x18E3U);
    gfx.drawCircle(centerX, centerY, size * 0.28f, 0x39E7U);
    gfx.fillCircle(centerX, centerY, size * 0.14f, accentColor);
    gfx.fillCircle(centerX, centerY, size * 0.04f, backgroundColor);
  }
  if (borderColor != 0x0120U) gfx.drawRoundRect(x, y, size, size, 6, borderColor);
}

inline void drawTransportIcons(
    LovyanGFX& gfx, int centerX, int centerY, bool isPlaying, uint16_t color) {
  gfx.fillRect(centerX - 42, centerY - 6, 2, 12, color);
  gfx.fillTriangle(centerX - 32, centerY - 6, centerX - 32, centerY + 6,
                   centerX - 40, centerY, color);
  if (isPlaying) {
    gfx.fillRect(centerX - 5, centerY - 7, 3, 14, color);
    gfx.fillRect(centerX + 2, centerY - 7, 3, 14, color);
  } else {
    gfx.fillTriangle(centerX - 4, centerY - 7, centerX - 4, centerY + 7,
                     centerX + 6, centerY, color);
  }
  gfx.fillTriangle(centerX + 32, centerY - 6, centerX + 32, centerY + 6,
                   centerX + 40, centerY, color);
  gfx.fillRect(centerX + 40, centerY - 6, 2, 12, color);
}

inline void drawScrollbar(
    LovyanGFX& gfx, int x, int y, int height, int total, int visible,
    int selected, uint16_t trackColor, uint16_t thumbColor) {
  if (total <= visible || total <= 1) return;
  gfx.fillRect(x, y, 3, height, trackColor);
  const int thumbHeight = max(12, (height * visible) / total);
  const int thumbY = y + ((height - thumbHeight) * selected) / (total - 1);
  gfx.fillRect(x, thumbY, 3, thumbHeight, thumbColor);
}

void renderPlayerSkin(LovyanGFX& gfx, const PlayerState& state);
