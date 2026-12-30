#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <SD.h>
#include <USBHostMSC.h>
#include <USBMSCFS.h>
#include <math.h>
#include <LovyanGFX.hpp>
#include "Audio.h"
#include "../config.h"

extern USBMSCFSClass USBMSCFS;

// =========================================================================
// Загрузка в стиле ПК времён Windows XP (v18):
// 0) Эффект включения старого ЭЛТ-монитора (точка -> луч -> развёртка + сканлайны)
// 1) Экран Award BIOS POST с тестом памяти и проверкой периферии (~1.8 с)
// 2) Экран загрузки Windows XP (~3.0 с) с бегущими синими квадратиками
// 3) Стартовый звук Windows XP включается на ПОСЛЕДНЕЙ секунде заставки
//    и плавно доигрывает во время перехода к подключению Wi-Fi
// =========================================================================

static constexpr const char* XP_BOOT_WAV_PATH = "/xp_boot_v1.wav";

struct XpSynthNote {
  float startSec;
  float durSec;
  float freqHz;
  float amp;
  bool  isBell;
};

// Генерация стартового аккорда Windows XP (Eb5 -> Eb4 -> Bb4 -> Ab4 -> Eb5 -> Bb4)
// в 16-битный моно WAV (22050 Гц, ~3.1 с, ~136 КБ в LittleFS)
inline bool ensureXpStartupWav() {
  if (LittleFS.exists(XP_BOOT_WAV_PATH)) {
    File f = LittleFS.open(XP_BOOT_WAV_PATH, "r");
    if (f) {
      size_t sz = f.size();
      f.close();
      if (sz > 80000) return true;
    }
  }

  const uint32_t sampleRate  = 22050;
  const float    totalSec    = 3.10f;
  const uint32_t numSamples  = (uint32_t)(sampleRate * totalSec);
  const uint32_t dataBytes   = numSamples * 2;
  const uint32_t riffSize    = 36 + dataBytes;

  static const XpSynthNote notes[] = {
    {0.00f, 0.95f, 622.25f, 0.30f, true},   // Eb5
    {0.00f, 1.30f, 155.56f, 0.20f, false},  // Eb3
    {0.00f, 1.25f, 233.08f, 0.16f, false},  // Bb3
    {0.00f, 1.10f, 392.00f, 0.14f, false},  // G4
    {0.24f, 0.65f, 311.13f, 0.26f, true},   // Eb4
    {0.52f, 0.85f, 466.16f, 0.28f, true},   // Bb4
    {0.52f, 0.95f, 293.66f, 0.12f, false},  // D4
    {0.96f, 1.05f, 415.30f, 0.28f, true},   // Ab4
    {0.96f, 1.35f, 103.83f, 0.22f, false},  // Ab2
    {0.96f, 1.25f, 207.65f, 0.16f, false},  // Ab3
    {0.96f, 1.20f, 261.63f, 0.15f, false},  // C4
    {0.96f, 1.15f, 311.13f, 0.13f, false},  // Eb4
    {1.42f, 0.95f, 622.25f, 0.29f, true},   // Eb5
    {1.70f, 1.40f, 466.16f, 0.28f, true},   // Bb4
    {1.70f, 1.40f, 155.56f, 0.22f, false},  // Eb3
    {1.70f, 1.40f, 233.08f, 0.18f, false},  // Bb3
    {1.70f, 1.40f, 349.23f, 0.16f, false},  // F4
    {1.70f, 1.40f, 392.00f, 0.17f, false},  // G4
    {1.70f, 1.35f, 932.33f, 0.08f, true}    // Bb5
  };
  constexpr size_t noteCount = sizeof(notes) / sizeof(notes[0]);

  File f = LittleFS.open(XP_BOOT_WAV_PATH, "w");
  if (!f) return false;

  uint8_t hdr[44] = {
    'R','I','F','F',
    (uint8_t)(riffSize & 0xFF), (uint8_t)((riffSize >> 8) & 0xFF),
    (uint8_t)((riffSize >> 16) & 0xFF), (uint8_t)((riffSize >> 24) & 0xFF),
    'W','A','V','E',
    'f','m','t',' ',
    16, 0, 0, 0,
    1, 0,
    1, 0,
    (uint8_t)(sampleRate & 0xFF), (uint8_t)((sampleRate >> 8) & 0xFF),
    (uint8_t)((sampleRate >> 16) & 0xFF), (uint8_t)((sampleRate >> 24) & 0xFF),
    (uint8_t)((sampleRate * 2) & 0xFF), (uint8_t)(((sampleRate * 2) >> 8) & 0xFF),
    (uint8_t)(((sampleRate * 2) >> 16) & 0xFF), (uint8_t)(((sampleRate * 2) >> 24) & 0xFF),
    2, 0,
    16, 0,
    'd','a','t','a',
    (uint8_t)(dataBytes & 0xFF), (uint8_t)((dataBytes >> 8) & 0xFF),
    (uint8_t)((dataBytes >> 16) & 0xFF), (uint8_t)((dataBytes >> 24) & 0xFF)
  };
  f.write(hdr, 44);

  const uint32_t chunkSamples = 512;
  int16_t buf[chunkSamples];
  const float twoPi = 6.2831853f;
  const float invSr = 1.0f / (float)sampleRate;

  for (uint32_t base = 0; base < numSamples; base += chunkSamples) {
    uint32_t cnt = min(chunkSamples, numSamples - base);
    for (uint32_t k = 0; k < cnt; k++) {
      float t = (float)(base + k) * invSr;
      float mix = 0.0f;

      for (size_t n = 0; n < noteCount; n++) {
        float dt = t - notes[n].startSec;
        if (dt < 0.0f || dt > notes[n].durSec) continue;

        float env;
        float w = twoPi * notes[n].freqHz * dt;
        float sig;

        if (notes[n].isBell) {
          float atk = (dt < 0.015f) ? (dt / 0.015f) : 1.0f;
          float dec = expf(-dt * 2.8f);
          float rel = (dt > notes[n].durSec - 0.15f) ? ((notes[n].durSec - dt) / 0.15f) : 1.0f;
          env = atk * dec * rel;
          float h2 = 0.32f * expf(-dt * 5.0f) * sinf(w * 2.0f);
          float h3 = 0.12f * expf(-dt * 9.0f) * sinf(w * 3.0f);
          sig = sinf(w) + h2 + h3;
        } else {
          float atk = (dt < 0.14f) ? (dt / 0.14f) : 1.0f;
          float dec = expf(-dt * 1.15f);
          float rel = (dt > notes[n].durSec - 0.30f) ? ((notes[n].durSec - dt) / 0.30f) : 1.0f;
          env = atk * dec * rel;
          sig = 0.55f * sinf(w) + 0.30f * sinf(w * 1.003f) + 0.15f * sinf(w * 2.0f);
        }
        mix += notes[n].amp * env * sig;
      }

      if (t > totalSec - 0.25f) {
        mix *= max(0.0f, (totalSec - t) / 0.25f);
      }
      mix = tanhf(mix * 1.15f);
      buf[k] = (int16_t)(mix * 28000.0f);
    }
    f.write((const uint8_t*)buf, cnt * 2);
  }

  f.close();
  Serial.printf("[XP Boot] Сгенерирован %s (%u байт)\n", XP_BOOT_WAV_PATH, (unsigned)(44 + dataBytes));
  return true;
}

// Эффект включения старого ЭЛТ-монитора (~1.25 с) перед экраном BIOS
template <typename CanvasT>
inline void runCrtPowerOnEffect(CanvasT& canvas) {
  auto rgb565 = [](uint8_t r, uint8_t g, uint8_t b) -> uint16_t {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  };

  const int cx = 160, cy = 120;
  const unsigned long totalMs = 1250;
  unsigned long startMs = millis();

  while (true) {
    unsigned long el = millis() - startMs;
    if (el >= totalMs) break;

    canvas.fillScreen(TFT_BLACK);

    if (el < 220) {
      // Фаза 1: прогрев катода — крошечная светящаяся точка в центре кинескопа
      float p = (float)el / 220.0f;
      int rOuter = 2 + (int)(p * 8.0f);
      int rCore  = 1 + (int)(p * 3.0f);
      canvas.fillCircle(cx, cy, rOuter, rgb565((uint8_t)(20 * p), (uint8_t)(70 * p), (uint8_t)(95 * p)));
      canvas.fillCircle(cx, cy, rCore,  rgb565((uint8_t)(160 + 95 * p), (uint8_t)(210 + 45 * p), 255));
    } else if (el < 520) {
      // Фаза 2: горизонтальная развёртка — яркий луч простреливает экран по ширине
      float p = (float)(el - 220) / 300.0f;
      float ease = 1.0f - (1.0f - p) * (1.0f - p);
      int halfW = max(4, (int)(ease * 160.0f));
      int x0 = cx - halfW;
      int w  = halfW * 2;

      // Ореол свечения люминофора вокруг луча
      canvas.fillRect(x0, cy - 6, w, 13, rgb565(12, 32, 48));
      canvas.fillRect(x0, cy - 3, w, 7,  rgb565(70, 155, 195));
      canvas.fillRect(x0, cy - 1, w, 3,  TFT_WHITE);

      // Яркая вспышка в центре луча
      int spotR = max(2, (int)((1.0f - p * 0.55f) * 9.0f));
      canvas.fillCircle(cx, cy, spotR + 3, rgb565(90, 185, 220));
      canvas.fillCircle(cx, cy, spotR,     TFT_WHITE);
    } else if (el < 920) {
      // Фаза 3: вертикальная развёртка — растр раскрывается на весь экран с ЭЛТ-вспышкой и сканлайнами
      float p = (float)(el - 520) / 400.0f;
      float ease = 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p);
      int halfH = max(3, (int)(ease * 120.0f));
      int y0 = cy - halfH;
      int h  = halfH * 2;

      // Вспышка яркости в начале раскрытия, затем плавное затухание люминофора
      float glow = max(0.0f, 1.0f - p * 0.65f);
      uint8_t br = (uint8_t)(180 * glow + 18);
      uint8_t bg = (uint8_t)(215 * glow + 26);
      uint8_t bb = (uint8_t)(235 * glow + 34);
      uint16_t lineBright = rgb565(br, bg, bb);
      uint16_t lineDark   = rgb565(br / 3, bg / 3, bb / 3);

      // Лёгкий эффект размагничивания (degauss) — едва заметный цветовой сдвиг на границах
      if (p < 0.45f) {
        canvas.drawFastHLine(0, max(0, y0 - 1), 320, rgb565(190, 40, 60));
        canvas.drawFastHLine(0, min(239, y0 + h), 320, rgb565(40, 190, 220));
      }

      for (int y = y0; y < y0 + h; y++) {
        canvas.drawFastHLine(0, y, 320, (y & 1) ? lineDark : lineBright);
      }

      // Яркие кромки раскрывающегося кадра
      canvas.drawFastHLine(0, y0, 320, TFT_WHITE);
      canvas.drawFastHLine(0, y0 + h - 1, 320, TFT_WHITE);

      // Затухающая центральная горизонтальная полоса
      if (p < 0.35f) {
        canvas.fillRect(0, cy - 1, 320, 2, TFT_WHITE);
      }
    } else {
      // Фаза 4: затухание засветки кинескопа до тёмного растра перед BIOS
      float p = (float)(el - 920) / (float)(totalMs - 920);
      float fade = max(0.0f, 1.0f - p);
      uint8_t r = (uint8_t)(52 * fade);
      uint8_t g = (uint8_t)(68 * fade);
      uint8_t b = (uint8_t)(82 * fade);
      uint16_t colA = rgb565(r, g, b);
      uint16_t colB = rgb565(r / 3, g / 3, b / 3);
      for (int y = 0; y < 240; y++) {
        canvas.drawFastHLine(0, y, 320, (y & 1) ? colB : colA);
      }
    }

    canvas.pushSprite(0, 0);
    delay(16);
  }

  canvas.fillScreen(TFT_BLACK);
  canvas.pushSprite(0, 0);
  delay(80);
}

// Векторная 4-зубцовая вилка «Радио Wiнегрет» (cx — центр по X, topY — верх зубцов, scale ~ 0.35..1.0)
inline void drawWinegretFork(LGFX_Sprite& canvas, int cx, int topY, float scale, uint16_t col) {
  auto sx = [&](float v) -> int { return cx + (int)lroundf(v * scale); };
  auto sy = [&](float v) -> int { return topY + (int)lroundf(v * scale); };
  const int tw = max(1, (int)lroundf(2.2f * scale));
  const int th = max(3, (int)lroundf(11.5f * scale));
  const float tineX[4] = { -6.5f, -2.5f, 1.5f, 5.5f };
  for (int i = 0; i < 4; ++i) {
    canvas.fillRoundRect(sx(tineX[i] - 1.1f), topY, tw, th, max(1, tw / 2), col);
  }
  // Основание зубцов (чаша) и ручка
  const int bowlX = sx(-7.6f);
  const int bowlW = max(4, sx(7.6f) - bowlX);
  const int bowlH = max(3, sy(16.5f) - sy(9.5f));
  canvas.fillRoundRect(bowlX, sy(9.5f), bowlW, bowlH, max(1, bowlH / 2), col);
  const int neckX = sx(-3.8f);
  const int neckW = max(2, sx(3.8f) - neckX);
  canvas.fillRect(neckX, sy(14.5f), neckW, max(2, sy(19.0f) - sy(14.5f)), col);
  const int hdlX = sx(-2.8f);
  const int hdlW = max(2, sx(2.8f) - hdlX);
  const int hdlH = max(4, sy(34.0f) - sy(17.5f));
  canvas.fillRoundRect(hdlX, sy(17.5f), hdlW, hdlH, max(1, hdlW / 2), col);
}

// 3 дуги Wi-Fi над вилкой (activeLevel: 0..3; в LovyanGFX 270° = верх)
inline void drawWinegretWaves(LGFX_Sprite& canvas, int cx, int cy, float scale,
                              int activeLevel, uint16_t activeCol, uint16_t dimCol) {
  const float radii[3] = { 8.0f, 13.5f, 19.0f };
  const int thick = max(2, (int)lroundf(2.6f * scale));
  for (int i = 0; i < 3; ++i) {
    int rOut = max(3, (int)lroundf(radii[i] * scale));
    int rIn  = max(1, rOut - thick);
    uint16_t c = ((i + 1) <= activeLevel) ? activeCol : dimCol;
    canvas.fillArc(cx, cy, rIn, rOut, 222.0f, 318.0f, c);
  }
}

// Значок «Радио Wiнегрет» в правом верхнем углу BIOS (замена Energy Star, 70x56)
inline void drawBiosWinegretBadge(LGFX_Sprite& canvas, int x, int y, int animStep) {
  const uint16_t amber = 0xFCA4; // Тёплый оранжево-янтарный
  const uint16_t cream = 0xF7BE; // Кремово-белый
  const uint16_t dark  = 0x0841;
  const uint16_t dim   = 0x41C2;
  const int w = 70, h = 56;
  canvas.fillRoundRect(x, y, w, h, 9, dark);
  canvas.drawRoundRect(x, y, w, h, 9, amber);
  canvas.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 8, amber);

  drawWinegretWaves(canvas, x + 48, y + 19, 0.66f, 3, amber, dim);
  drawWinegretFork(canvas, x + 48, y + 17, 0.62f, cream);

  canvas.setFont(&fonts::DejaVu24);
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(cream);
  canvas.drawString("W", x + 22, y + 28);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(amber);
  canvas.drawString("RADIO", x + w / 2, y + 48);
  (void)animStep;
}

// Векторный 4-цветный развевающийся флаг Windows XP
inline void drawXpFlag(LGFX_Sprite& canvas, int cx, int cy) {
  canvas.fillTriangle(cx - 26, cy - 22, cx - 3,  cy - 25, cx - 29, cy - 3,  0xF284);
  canvas.fillTriangle(cx - 3,  cy - 25, cx - 6,  cy - 6,  cx - 29, cy - 3,  0xF284);
  canvas.fillTriangle(cx + 2,  cy - 24, cx + 26, cy - 18, cx - 1,  cy - 5,  0x7DC0);
  canvas.fillTriangle(cx + 26, cy - 18, cx + 23, cy + 1,  cx - 1,  cy - 5,  0x7DC0);
  canvas.fillTriangle(cx - 30, cy + 1,  cx - 7,  cy - 2,  cx - 33, cy + 20, 0x051D);
  canvas.fillTriangle(cx - 7,  cy - 2,  cx - 10, cy + 17, cx - 33, cy + 20, 0x051D);
  canvas.fillTriangle(cx - 2,  cy - 1,  cx + 22, cy + 5,  cx - 5,  cy + 18, 0xFDC0);
  canvas.fillTriangle(cx + 22, cy + 5,  cx + 19, cy + 24, cx - 5,  cy + 18, 0xFDC0);
}

// Полная загрузка: ЭЛТ-монитор (~1.25 с) -> BIOS (~1.8 с) -> Windows XP (~3.0 с, звук с последней секунды!)
// Возвращает true, если стартовая мелодия ещё играет и её нужно докручивать audio.loop() во время connectWiFi()
template <typename CanvasT>
inline bool runXpBootSequence(CanvasT& canvas, Audio& audio, bool sdOk, bool usbOk, int bootVol, void (*onBeforeSound)() = nullptr) {
#if !ENABLE_XP_BOOT
  return false;
#endif
  // =======================================================================
  // ЭТАП 0: Включение старого ЭЛТ-монитора
  // =======================================================================
  runCrtPowerOnEffect(canvas);

  // =======================================================================
  // ЭТАП 1: BIOS POST с живым тестом памяти и проверкой оборудования (~1.8 с)
  // =======================================================================
  const int memSteps[] = { 0, 1024, 2048, 4096, 6144, 8192 };
  for (int step = 0; step < 6; step++) {
    canvas.fillScreen(TFT_BLACK);
    drawBiosWinegretBadge(canvas, 242, 8, step);

    canvas.setFont(&fonts::DejaVu12);
    canvas.setTextDatum(TL_DATUM);
    canvas.setTextColor(0xCE79);
    canvas.drawString("W", 8, 10);
    drawWinegretFork(canvas, 22, 9, 0.34f, 0xFCA4);
    canvas.drawString("negret Modular BIOS v6.00PG", 27, 10);
    canvas.drawString("ESP32-S3-N16R8 Audio System", 8, 26);

    canvas.setTextColor(TFT_WHITE);
    canvas.drawString("Processor : Xtensa LX7 240MHz", 8, 50);

    String memLine = "Memory Test : " + String(memSteps[step]) + "K";
    if (step == 5) memLine += " OPI PSRAM OK";
    canvas.drawString(memLine, 8, 70);

    if (step >= 2) {
      canvas.setTextColor(0xAD55);
      canvas.drawString("Flash Memory  : 16384K DIO 80MHz OK", 8, 88);
    }
    if (step >= 3) {
      canvas.drawString("Primary Master   : LittleFS [OK]", 8, 110);
      canvas.drawString(String("Secondary Master : microSD  ") + (sdOk ? "[OK]" : "[None]"), 8, 126);
    }
    if (step >= 4) {
      canvas.drawString("Audio Controller : PCM5100A I2S [OK]", 8, 142);
      canvas.drawString("Display Adapter  : TFT 320x240  [OK]", 8, 158);
    }
    if (step >= 5) {
      canvas.setTextColor(0x67F0);
      canvas.drawString("POST Complete. Booting OS...", 8, 184);
    }

    canvas.setTextColor(0x7BEF);
    canvas.drawString("Press DEL to enter SETUP", 8, 220);

    canvas.pushSprite(0, 0);
    delay(step == 5 ? 420 : 210);
  }

  // Заранее убеждаемся, что WAV в LittleFS готов (чтобы не тормозить анимацию XP на первом старте)
  bool hasSdMp3  = (sdOk && SD.exists("/xp_boot.mp3"));
  bool hasSdWav  = (!hasSdMp3 && sdOk && SD.exists("/xp_boot.wav"));
  bool hasUsbMp3 = (!hasSdMp3 && !hasSdWav && usbOk && USBMSCFS.exists("/xp_boot.mp3"));
  bool hasUsbWav = (!hasSdMp3 && !hasSdWav && !hasUsbMp3 && usbOk && USBMSCFS.exists("/xp_boot.wav"));
  bool hasFsWav  = (!hasSdMp3 && !hasSdWav && !hasUsbMp3 && !hasUsbWav) ? ensureXpStartupWav() : false;

  // =======================================================================
  // ЭТАП 2: Экран загрузки Windows XP (~3.0 с), звук включается на последней секунде!
  // =======================================================================
  const int barX = 85, barY = 172, barW = 150, barH = 14;
  const int innerX = barX + 3, innerY = barY + 3, innerW = barW - 6, innerH = barH - 6;
  const unsigned long xpDurationMs     = 3000;
  const unsigned long soundStartAtMs   = 2000; // Включаем мелодию ровно на последней секунде заставки
  unsigned long startMs     = millis();
  unsigned long lastFrameMs = 0;
  bool soundTriggered       = false;
  bool soundStarted         = false;

  while (millis() - startMs < xpDurationMs) {
    unsigned long now = millis();
    unsigned long elapsed = now - startMs;

    if (!soundTriggered && elapsed >= soundStartAtMs) {
      soundTriggered = true;
      if (onBeforeSound) onBeforeSound();
      int playVol = max(bootVol, 8);
      audio.setVolume(playVol);
      if (hasSdMp3)      soundStarted = audio.connecttoFS(SD, "/xp_boot.mp3");
      else if (hasSdWav) soundStarted = audio.connecttoFS(SD, "/xp_boot.wav");
      else if (hasUsbMp3) soundStarted = audio.connecttoFS(USBMSCFS, "/xp_boot.mp3");
      else if (hasUsbWav) soundStarted = audio.connecttoFS(USBMSCFS, "/xp_boot.wav");
      else if (hasFsWav) soundStarted = audio.connecttoFS(LittleFS, XP_BOOT_WAV_PATH);
    }

    if (soundStarted) {
      audio.loop();
    }

    if (now - lastFrameMs >= 33) {
      lastFrameMs = now;

      canvas.fillScreen(TFT_BLACK);

      drawXpFlag(canvas, 160, 62);

      canvas.setFont(&fonts::DejaVu12);
      canvas.setTextDatum(TL_DATUM);
      canvas.setTextColor(0xDEFB);
      canvas.drawString("Microsoft", 92, 98);

      canvas.setFont(&fonts::DejaVu24);
      canvas.setTextColor(TFT_WHITE);
      canvas.drawString("Windows", 90, 112);

      canvas.setFont(&fonts::DejaVu18);
      canvas.setTextColor(0xFBA0);
      canvas.drawString("XP", 206, 108);

      canvas.setFont(&fonts::DejaVu12);
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(0x7BEF);
      canvas.drawString("ESP32 Audio Edition", 160, 150);

      canvas.drawRoundRect(barX, barY, barW, barH, 4, 0xCE79);
      canvas.fillRoundRect(barX + 1, barY + 1, barW - 2, barH - 2, 3, TFT_BLACK);

      int cycle = innerW + 46;
      int pos = (int)((elapsed * 115UL / 1000UL) % cycle) - 42;
      canvas.setClipRect(innerX, innerY, innerW, innerH);
      for (int b = 0; b < 3; b++) {
        int bx = innerX + pos + b * 12;
        canvas.fillRoundRect(bx, innerY, 9, innerH, 2, 0x2B9F);
        canvas.fillRect(bx + 1, innerY + 1, 7, 2, 0x7DFD);
        canvas.fillRect(bx + 1, innerY + innerH - 2, 7, 1, 0x11B3);
      }
      canvas.clearClipRect();

      canvas.setFont(&fonts::DejaVu12);
      canvas.setTextDatum(BL_DATUM);
      canvas.setTextColor(0x528A);
      canvas.drawString("Copyright (C) 2001-2026", 8, 232);
      canvas.setTextDatum(BR_DATUM);
      canvas.drawString("ESP32-S3", 312, 232);

      canvas.pushSprite(0, 0);
    }
    delay(2);
  }

  return soundStarted;
}
