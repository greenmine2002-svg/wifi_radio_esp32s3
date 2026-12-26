// screensavers.h
// Набор из 6 визуальных скинов-скринсейверов для ESP32-S3 (320x240, LovyanGFX).
// Названия треков во всех скинах отображаются без плашек.

#pragma once
#include <Arduino.h>
#include <math.h>

enum ScreensaverSkin : uint8_t {
  SKIN_REEL_DECK = 0,     // Катушечный магнитофон (Reel-to-Reel)
  SKIN_SPECTRUM = 1,      // Широкоформатный неоновый спектр (26 полос)
  SKIN_TURNTABLE = 2,     // Виниловый проигрыватель
  SKIN_DUAL_VU = 3,       // Двойные VFD стрелочные индикаторы + эквалайзер
  SKIN_OUTRUN = 4,        // Ретро-вейв горизонт 80-х
  SKIN_OUTRUN_DRIVE = 5,  // Outrun: за пределами города
  SKIN_OUTRUN_SMOKE = 6,  // Outrun: сигарета и развевающиеся волосы
  SKIN_OUTRUN_NATURAL = 7,// Outrun: полноэкранный пиксельный спрайт
  SKIN_RAINY_BALCONY = 8, // Ночной дождливый балкон
  SKIN_BOOMBOX_ROOM = 9,  // Ретро-бумбокс в комнате
  SKIN_PIXEL_CAMPFIRE = 10,// Костёр у озера
  SKIN_COUNT = 11
};

// ============================================================================
// Хелпер: красивая строка названия трека с круговой прокруткой справа налево
// (исчезновение слева и появление справа), если текст не влезает по ширине.
// Рисует тёмную тень + основной цвет. Шрифт — сглаженный (setRussianFont).
// ============================================================================
static void drawScreensaverMarquee(
    const char* raw, int fontSize, int centerX, int centerY,
    int maxWidth, uint16_t color, uint16_t shadowColor = 0x0000)
{
  const String clean = sanitizeForTft(raw ? raw : "");
  if (clean.length() == 0) return;

  setRussianFont(fontSize);
  const int textW = canvas.textWidth(clean);

  if (textW <= maxWidth) {
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(shadowColor);
    canvas.drawString(clean, centerX + 1, centerY + 1);
    canvas.setTextColor(color);
    canvas.drawString(clean, centerX, centerY);
    canvas.setTextDatum(top_left);
    return;
  }

  static int loopOffset = 0;
  static unsigned long loopLastMs = 0;
  static String loopLastText;
  const unsigned long nowMs = millis();
  if (clean != loopLastText || loopLastMs == 0 || (nowMs - loopLastMs) > 1500UL) {
    loopLastText = clean;
    loopOffset = 0;
    loopLastMs = nowMs;
  }
  const unsigned long dtMs = nowMs - loopLastMs;
  if (dtMs > 0) {
    const int step = (int)(dtMs * 0.045f);
    if (step > 0) {
      loopOffset += step;
      loopLastMs = nowMs;
    }
  }
  const int cycle = maxWidth + textW + 24;
  if (cycle > 0 && loopOffset >= cycle) loopOffset %= cycle;

  const int clipLeft = centerX - maxWidth / 2;
  const int x = clipLeft + maxWidth - loopOffset;

  canvas.setClipRect(clipLeft, centerY - fontSize, maxWidth, fontSize * 2 + 4);
  canvas.setTextDatum(middle_left);
  canvas.setTextColor(shadowColor);
  canvas.drawString(clean, x + 1, centerY + 1);
  canvas.setTextColor(color);
  canvas.drawString(clean, x, centerY);
  canvas.clearClipRect();
  canvas.setTextDatum(top_left);
}

// Как drawScreensaverMarquee, но с 8-направленной чёрной обводкой для
// читаемости поверх неоновых фонов (Outrun и т.п.). Круговая прокрутка справа налево.
static void drawScreensaverMarqueeOutlined(
    const char* raw, int fontSize, int centerX, int centerY,
    int maxWidth, uint16_t color, int outlineRadius = 2)
{
  const String clean = sanitizeForTft(raw ? raw : "");
  if (clean.length() == 0) return;

  setRussianFont(fontSize);
  const int textW = canvas.textWidth(clean);

  if (textW <= maxWidth) {
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(0x0000);
    for (int dy = -outlineRadius; dy <= outlineRadius; ++dy) {
      for (int dx = -outlineRadius; dx <= outlineRadius; ++dx) {
        if (dx == 0 && dy == 0) continue;
        canvas.drawString(clean, centerX + dx, centerY + dy);
      }
    }
    canvas.setTextColor(color);
    canvas.drawString(clean, centerX, centerY);
    canvas.setTextDatum(top_left);
    return;
  }

  static int loopOffset = 0;
  static unsigned long loopLastMs = 0;
  static String loopLastText;
  const unsigned long nowMs = millis();
  if (clean != loopLastText || loopLastMs == 0 || (nowMs - loopLastMs) > 1500UL) {
    loopLastText = clean;
    loopOffset = 0;
    loopLastMs = nowMs;
  }
  const unsigned long dtMs = nowMs - loopLastMs;
  if (dtMs > 0) {
    const int step = (int)(dtMs * 0.045f);
    if (step > 0) {
      loopOffset += step;
      loopLastMs = nowMs;
    }
  }
  const int cycle = maxWidth + textW + 24;
  if (cycle > 0 && loopOffset >= cycle) loopOffset %= cycle;

  const int clipLeft = centerX - maxWidth / 2;
  const int x = clipLeft + maxWidth - loopOffset;

  canvas.setClipRect(clipLeft, centerY - fontSize - outlineRadius, maxWidth, fontSize * 2 + outlineRadius * 2 + 4);
  canvas.setTextDatum(middle_left);
  canvas.setTextColor(0x0000);
  for (int dy = -outlineRadius; dy <= outlineRadius; ++dy) {
    for (int dx = -outlineRadius; dx <= outlineRadius; ++dx) {
      if (dx == 0 && dy == 0) continue;
      canvas.drawString(clean, x + dx, centerY + dy);
    }
  }
  canvas.setTextColor(color);
  canvas.drawString(clean, x, centerY);
  canvas.clearClipRect();
  canvas.setTextDatum(top_left);
}


constexpr int kVinylCoverLabelSize = 101;
static LGFX_Sprite vinylCoverLabelSprite(&canvas);

static bool updateVinylCoverLabel(const char* trackTitle) {
  static bool cacheValid = false;
  static bool cachedHasRealCover = false;
  static String cachedTitle;
  static String cachedUrl;

  LGFX_Sprite* srcSpr = activeCoverSpritePtr();
  if (!srcSpr || srcSpr->width() <= 0 || srcSpr->height() <= 0) {
    cacheValid = false;
    return false;
  }

  const String title = trackTitle ? String(trackTitle) : String();
  if (cacheValid && cachedHasRealCover == hasCoverArt && title == cachedTitle && currentCoverUrl == cachedUrl) return true;

  if (vinylCoverLabelSprite.width() == 0) {
    vinylCoverLabelSprite.setPsram(true);
    vinylCoverLabelSprite.setColorDepth(16);
    if (!vinylCoverLabelSprite.createSprite(kVinylCoverLabelSize, kVinylCoverLabelSize)) {
      return false;
    }
  }

  constexpr int radius = (kVinylCoverLabelSize / 2) - 1;
  const int center = kVinylCoverLabelSize / 2;
  const int sourceWidth = srcSpr->width();
  const int sourceHeight = srcSpr->height();
  vinylCoverLabelSprite.fillSprite(0x0001);
  for (int y = 0; y < kVinylCoverLabelSize; ++y) {
    for (int x = 0; x < kVinylCoverLabelSize; ++x) {
      const int dx = x - center;
      const int dy = y - center;
      if (dx * dx + dy * dy > radius * radius) continue;

      const int sourceX = x * sourceWidth / kVinylCoverLabelSize;
      const int sourceY = y * sourceHeight / kVinylCoverLabelSize;
      const uint16_t color = srcSpr->readPixel(sourceX, sourceY);
      if (color != 0x0842) vinylCoverLabelSprite.drawPixel(x, y, color);
    }
  }

  cachedHasRealCover = hasCoverArt;
  cachedTitle = title;
  cachedUrl = currentCoverUrl;
  cacheValid = true;
  return true;
}

// ============================================================================
// 1. REEL DECK (Катушечный магнитофон с двумя бобинами, VU-метрами и треком)
// ============================================================================
static void drawScreensaverReelDeck(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float reelAngle = 0.0f;
  static float lastPhase = 0.0f;
  static float smoothL = 0.0f;
  static float smoothR = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float targetL = constrain(levelL, 0.0f, 1.0f);
  const float targetR = constrain(levelR, 0.0f, 1.0f);

  smoothL += (targetL - smoothL) * ((targetL > smoothL) ? 0.55f : 0.18f);
  smoothR += (targetR - smoothR) * ((targetR > smoothR) ? 0.55f : 0.18f);

  const float energy = (smoothL + smoothR) * 0.5f;
  reelAngle += dt * (0.95f + energy * 1.65f);

  const float reelBalance = 0.5f + 0.45f * sinf(phase * 0.05f);
  const int leftTapeR  = 17 + (int)((1.0f - reelBalance) * 19.0f);
  const int rightTapeR = 17 + (int)(reelBalance * 19.0f);

  constexpr int W = 320;
  constexpr int H = 240;

  // 1. Тёмный фон и единая внешняя неоновая рамка (без нижней плашки)
  canvas.fillScreen(canvas.color565(12, 18, 28));
  canvas.drawRoundRect(5, 5, W - 10, H - 10, 8, canvas.color565(0, 175, 210));

  // 2. Внешний корпус деки и боковые янтарные подсветки
  canvas.fillRoundRect(14, 11, 292, 178, 8, 0x18E4);
  canvas.drawRoundRect(14, 11, 292, 178, 8, 0x5B6E);
  canvas.drawRoundRect(17, 14, 286, 172, 6, 0x2966);

  canvas.fillRect(16, 54, 2, 46, 0xFD20);
  canvas.fillRect(302, 54, 2, 46, 0xFD20);
  canvas.drawFastHLine(85, 15, 150, 0x07FF);

  const int screwX[4] = {23, 297, 23, 297};
  const int screwY[4] = {20, 20, 178, 178};
  for (int i = 0; i < 4; ++i) {
    canvas.fillCircle(screwX[i], screwY[i], 3, 0x528A);
    canvas.drawCircle(screwX[i], screwY[i], 3, 0x9CF3);
    canvas.drawLine(screwX[i] - 1, screwY[i] - 1, screwX[i] + 1, screwY[i] + 1, 0x1082);
  }

  // 3. Ниша для бобин и центральный мини-спектроанализатор
  canvas.fillRoundRect(28, 28, 264, 108, 6, 0x1083);
  canvas.drawRoundRect(28, 28, 264, 108, 6, 0x39E8);

  const int barHeights[5] = {
    4 + (int)(smoothL * 14.0f),
    7 + (int)(energy * 22.0f),
    10 + (int)(energy * 28.0f),
    7 + (int)(energy * 22.0f),
    4 + (int)(smoothR * 14.0f)
  };
  for (int i = 0; i < 5; ++i) {
    const int bx = 152 + i * 4;
    const int bh = barHeights[i];
    canvas.drawFastVLine(bx, 78 - bh / 2, bh, (i == 2) ? 0x07FF : 0x3D7F);
  }

  // 4. Две крупные открытые бобины
  const float speedRatio = (float)leftTapeR / (float)rightTapeR;
  drawOpenReel(94, 78, 44, 13, leftTapeR, reelAngle);
  drawOpenReel(226, 78, 44, 13, rightTapeR, reelAngle * speedRatio);

  // 5. Натяжные ролики, тракт магнитной ленты и блок головки
  const int rollerLX = 40, rollerLY = 125;
  const int rollerRX = 280, rollerRY = 125;

  canvas.drawLine(94 - leftTapeR + 2, 84, rollerLX - 2, rollerLY, 0x8C51);
  canvas.drawLine(226 + rightTapeR - 2, 84, rollerRX + 2, rollerRY, 0x8C51);
  canvas.drawLine(rollerLX, rollerLY + 4, 134, 139, 0x8C51);
  canvas.drawLine(134, 139, 186, 139, 0xBDF7);
  canvas.drawLine(186, 139, rollerRX, rollerRY + 4, 0x8C51);

  const int tapeOffset = (int)fmodf(reelAngle * 14.0f, 16.0f);
  for (int x = 136 + tapeOffset; x < 184; x += 16) {
    canvas.drawPixel(x, 139, 0x07FF);
  }

  canvas.fillCircle(rollerLX, rollerLY, 4, 0x7BEF);
  canvas.drawCircle(rollerLX, rollerLY, 4, 0xDEFB);
  canvas.fillCircle(rollerRX, rollerRY, 4, 0x7BEF);
  canvas.drawCircle(rollerRX, rollerRY, 4, 0xDEFB);

  // 6. Нижняя приборная панель, блок головок и два аналоговых VU-метра
  canvas.fillRoundRect(78, 141, 164, 40, 4, 0x2125);
  canvas.drawRoundRect(78, 141, 164, 40, 4, 0x5B6E);
  canvas.fillRoundRect(136, 155, 48, 22, 3, 0x18E4);
  canvas.drawRoundRect(136, 155, 48, 22, 3, 0x059F);
  canvas.drawFastHLine(144, 166, 8, 0x07FF);
  canvas.drawFastHLine(168, 166, 8, 0x07FF);

  drawAnalogVuMeter(30, 143, 44, 27, smoothL);
  drawAnalogVuMeter(246, 143, 44, 27, smoothR);

  const uint16_t ledCols[4] = {0x07FF, 0x07E0, 0xFD20, 0xF800};
  for (int i = 0; i < 4; ++i) {
    const float thresh = (float)(i + 1) * 0.22f;
    canvas.fillCircle(36 + i * 10, 175, 1, (smoothL >= thresh) ? ledCols[i] : 0x2945);
    canvas.fillCircle(252 + i * 10, 175, 1, (smoothR >= thresh) ? ledCols[i] : 0x2945);
  }

  // 7. Строка названия трека внизу без плашки (красивая + прокрутка)
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "No Track Info";
  drawScreensaverMarquee(text, 16, W / 2, 212, W - 28, 0xFFFF, 0x0000);
}

// ============================================================================
// 2. ШИРОКОФОРМАТНЫЙ НЕОНОВЫЙ СПЕКТР (Neon Spectrum Grid, 26 полос)
// ============================================================================
static void drawScreensaverSpectrum(float phase, float levelL, float levelR) {
  constexpr int kBars = 26;
  constexpr int kMaxSegs = 22;
  constexpr int kStartX = 5;
  constexpr int kBarStep = 12;
  constexpr int kBarW = 9;
  constexpr int kBaseY = 162;
  constexpr int kSegH = 4;
  constexpr int kSegStep = 6;

  static const uint16_t kSegColors[kMaxSegs] = {
    0x07FF, 0x07DF, 0x073F, 0x165F, 0x2D7F, 0x449F, 0x5B9F, 0x72BF,
    0x89DF, 0xA11F, 0xB85F, 0xC83F, 0xD83D, 0xE85A, 0xF096, 0xF112,
    0xF98E, 0xFA2A, 0xFAC6, 0xFB63, 0xFC00, 0xFD20
  };
  static const uint16_t kReflColors[4] = {0x0350, 0x024B, 0x0187, 0x00E4};

  static float barVal[kBars] = {0.0f};
  static float peakVal[kBars] = {0.0f};
  static uint8_t peakHold[kBars] = {0};
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  const float mono = (inL + inR) * 0.5f;

  // 1. Фон и координатная сетка.
  canvas.fillScreen(0x0842);
  for (int gx = 16; gx < 320; gx += 20) {
    canvas.drawFastVLine(gx, 4, 182, 0x10A4);
  }
  for (int gy = 16; gy <= kBaseY; gy += 18) {
    canvas.drawFastHLine(4, gy, 312, 0x10A4);
  }

  // 2. Столбцы спектра, отражение и пиковые точки.
  for (int i = 0; i < kBars; ++i) {
    const float normX = (float)i / (float)(kBars - 1);
    const float chanLevel = inL * (1.0f - normX) + inR * normX;

    const float wave1 = 0.55f + 0.45f * sinf(phase * (3.2f + normX * 2.5f) + i * 0.62f);
    const float wave2 = 0.60f + 0.40f * cosf(phase * (5.1f - normX * 1.8f) - i * 1.15f);
    const float bandContour = 1.05f - 0.25f * normX + 0.15f * sinf(normX * 3.14159f);

    float target = chanLevel * bandContour * (0.45f + 0.55f * wave1 * wave2);
    if (i < 5) {
      target += mono * mono * (0.25f - i * 0.04f);
    }
    target = constrain(target, 0.0f, 1.0f);

    if (target >= barVal[i]) {
      barVal[i] += (target - barVal[i]) * 0.65f;
    } else {
      barVal[i] -= dt * 1.45f;
      if (barVal[i] < target) barVal[i] = target;
    }
    if (barVal[i] < 0.0f) barVal[i] = 0.0f;

    if (barVal[i] >= peakVal[i]) {
      peakVal[i] = barVal[i];
      peakHold[i] = 14;
    } else if (peakHold[i] > 0) {
      --peakHold[i];
    } else {
      peakVal[i] -= dt * 0.75f;
      if (peakVal[i] < barVal[i]) peakVal[i] = barVal[i];
    }

    const int x = kStartX + i * kBarStep;
    const int activeSegs = (int)(barVal[i] * (float)kMaxSegs + 0.5f);

    for (int s = 0; s < activeSegs; ++s) {
      const int sy = kBaseY - (s + 1) * kSegStep;
      canvas.fillRoundRect(x, sy, kBarW, kSegH, 1, kSegColors[s]);
    }

    const int reflSegs = min(activeSegs, 4);
    for (int r = 0; r < reflSegs; ++r) {
      const int ry = kBaseY + 4 + r * kSegStep;
      canvas.fillRoundRect(x, ry, kBarW, kSegH, 1, kReflColors[r]);
    }

    const int peakSeg = (int)(peakVal[i] * (float)kMaxSegs + 0.5f);
    if (peakSeg > 0) {
      const int py = kBaseY - peakSeg * kSegStep - 4;
      const int px = x + kBarW / 2;
      canvas.fillCircle(px, py, 2, 0xFD20);
      canvas.drawPixel(px, py, 0xFFE0);
    }
  }

  // 3. Базовая линия.
  canvas.drawFastHLine(4, kBaseY + 1, 312, 0x059F);
  const int glowW = 80 + (int)(mono * 200.0f);
  canvas.drawFastHLine(160 - glowW / 2, kBaseY + 1, glowW, 0x07FF);

}

// ============================================================================
// 4. VINYL PLAYER (Пластинка со стробоскопом, обложка в центре, тонарм)
// ============================================================================
static void drawScreensaverVinyl(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  constexpr int W = 320;
  constexpr int H = 240;

  // Пластинка по центру экрана
  constexpr int VX = 160;
  constexpr int VY = 120;
  constexpr int VR = 101;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  const float bass = (inL + inR) * 0.5f;

  // Угол вращения (33.3 об/мин визуально комфортно ~ 45 град/сек)
  const float angleDeg = fmodf(phase * 48.0f, 360.0f);
  const float angleRad = angleDeg * 0.01745329f;

  // 1. Фон и внешняя неоновая рамка экрана
  canvas.fillScreen(canvas.color565(12, 16, 24));
  canvas.drawRoundRect(4, 4, W - 8, H - 8, 8, canvas.color565(0, 175, 210));

  // 2. Опорный диск проигрывателя (Platter) + вращающиеся метки стробоскопа
  canvas.fillCircle(VX, VY, VR + 4, canvas.color565(28, 34, 44));
  canvas.drawCircle(VX, VY, VR + 4, canvas.color565(70, 85, 105));

  constexpr int kStrobeDots = 36;
  for (int i = 0; i < kStrobeDots; ++i) {
    const float a = angleRad + (float)i * (6.283185f / kStrobeDots);
    const int sx = VX + (int)(cosf(a) * (VR + 2));
    const int sy = VY + (int)(sinf(a) * (VR + 2));
    canvas.drawPixel(sx, sy, (i % 2 == 0) ? 0x07FF : 0xAD75);
  }

  // 3. Основное тело виниловой пластинки и звуковые дорожки
  canvas.fillCircle(VX, VY, VR, canvas.color565(14, 15, 20));
  for (int r = 34; r < VR - 2; r += 4) {
    const uint16_t grooveCol = (r % 8 == 0) ? canvas.color565(32, 35, 44) : canvas.color565(22, 24, 30);
    canvas.drawCircle(VX, VY, r, grooveCol);
  }

  // Вращающиеся световые блики на виниле (2 противоположных сектора)
  for (int s = 0; s < 2; ++s) {
    const float baseA = angleRad + s * 3.14159f;
    for (int step = -14; step <= 14; step += 2) {
      const float a = baseA + step * 0.022f;
      const int x0 = VX + (int)(cosf(a) * 32.0f);
      const int y0 = VY + (int)(sinf(a) * 32.0f);
      const int x1 = VX + (int)(cosf(a) * (VR - 3));
      const int y1 = VY + (int)(sinf(a) * (VR - 3));
      const uint16_t sheenCol = (abs(step) < 5) ? canvas.color565(72, 82, 102) : canvas.color565(38, 44, 56);
      canvas.drawLine(x0, y0, x1, y1, sheenCol);
    }
  }

  // 4. Центральная обложка
  if (updateVinylCoverLabel(trackTitle)) {
    // Вращаем круглую обложку вокруг центра диска (прозрачный цвет 0x0001)
    vinylCoverLabelSprite.pushRotateZoom(&canvas, VX, VY, angleDeg, 1.0f, 1.0f, 0x0001);
    canvas.drawCircle(VX, VY, 50, 0x07FF);
  } else {
    // Процедурное ретро-яблоко, пока обложка грузится или не найдена
    canvas.fillCircle(VX, VY, 50, canvas.color565(0, 175, 215));
    canvas.fillCircle(VX, VY, 35, canvas.color565(245, 195, 35));
    canvas.drawCircle(VX, VY, 50, 0xFFFF);

    // Вращающаяся метка на яблоке для визуализации скорости
    const int mx = VX + (int)(cosf(angleRad) * 42.0f);
    const int my = VY + (int)(sinf(angleRad) * 42.0f);
    canvas.fillCircle(mx, my, 2, 0x0000);
  }

  // Центральный шпиндель (ось проигрывателя, всегда неподвижна)
  canvas.fillCircle(VX, VY, 5, canvas.color565(170, 180, 195));
  canvas.fillCircle(VX, VY, 3, 0x0000);

  // 5. Тонарм (S-образная трубка + шелл с иглой поверх края пластинки)
  const int pivotX = 294;
  const int pivotY = 20;
  // База тонарма
  canvas.fillCircle(pivotX, pivotY, 12, canvas.color565(45, 54, 68));
  canvas.drawCircle(pivotX, pivotY, 12, 0x07FF);
  canvas.fillCircle(pivotX, pivotY, 6, canvas.color565(140, 155, 175));

  // Лёгкое покачивание иглы от баса
  const int sway = (bass > 0.6f) ? 1 : 0;
  const int elbowX = 273;
  const int elbowY = 56;
  const int headX  = 234 + sway;
  const int headY  = 88;

  // Трубка тонарма (основная + блик)
  canvas.drawLine(pivotX, pivotY + 6, elbowX, elbowY, canvas.color565(175, 190, 210));
  canvas.drawLine(pivotX + 1, pivotY + 6, elbowX + 1, elbowY, canvas.color565(100, 115, 135));
  canvas.drawLine(elbowX, elbowY, headX, headY, canvas.color565(175, 190, 210));
  canvas.drawLine(elbowX + 1, elbowY, headX + 1, headY, canvas.color565(100, 115, 135));

  // Картридж / шелл на конце тонарма
  canvas.fillRoundRect(headX - 5, headY - 2, 9, 14, 2, canvas.color565(65, 185, 210));
  canvas.drawRoundRect(headX - 5, headY - 2, 9, 14, 2, 0xFFFF);

  String fullStr = (trackTitle && trackTitle[0]) ? String(trackTitle) : String("No Track Info");
  // Компактный 12-полосный мини-спектр под обложкой
  constexpr int kBars = 12;
  constexpr int barW = 7;
  constexpr int barGap = 3;
  constexpr int specBaseY = 216;
  constexpr int specStartX = (W - kBars * (barW + barGap) + barGap) / 2;

  for (int b = 0; b < kBars; ++b) {
    const float lvl = (b < 6) ? inL : inR;
    const float wave = 0.30f + 0.70f * fabsf(sinf(phase * (4.2f + b * 0.4f) + b * 0.65f));
    const int segs = 1 + (int)(lvl * wave * 10.0f);
    const int bx = specStartX + b * (barW + barGap);

    for (int s = 0; s < 10; ++s) {
      const int by = specBaseY - s * 5;
      if (s < segs) {
        uint16_t col = 0x07FF; // Cyan снизу
        if (s >= 8) col = 0xF81F;      // Magenta пики
        else if (s >= 5) col = 0xFFE0; // Yellow середина
        canvas.fillRect(bx, by, barW, 3, col);
      } else {
        canvas.fillRect(bx, by, barW, 3, canvas.color565(24, 30, 42));
      }
    }
  }

  // 7. Нижняя строка полного названия трека (красивая + прокрутка)
  drawScreensaverMarquee(fullStr.c_str(), 16, W / 2, 227, W - 32, 0xFFFF, 0x0000);
}

// ============================================================================
// 5. ДВОЙНЫЕ VFD СТРЕЛОЧНЫЕ ИНДИКАТОРЫ (Dual VU + широкий верхний VU-бар без рамки)
// ============================================================================
static void drawScreensaverDualVU(float phase, float levelL, float levelR, const char* trackTitle = "") {
  static float needleL = 0.0f;
  static float needleR = 0.0f;
  static float peakBarL = 0.0f;
  static float peakBarR = 0.0f;
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);

  // Баллистика стрелок VU-метра
  if (inL >= needleL) needleL += (inL - needleL) * 0.55f;
  else needleL = max(inL, needleL - dt * 1.6f);

  if (inR >= needleR) needleR += (inR - needleR) * 0.55f;
  else needleR = max(inR, needleR - dt * 1.6f);

  // Пиковые сегменты для верхнего двустороннего индикатора
  if (needleL >= peakBarL) peakBarL = needleL;
  else peakBarL = max(needleL, peakBarL - dt * 0.65f);

  if (needleR >= peakBarR) peakBarR = needleR;
  else peakBarR = max(needleR, peakBarR - dt * 0.65f);

  // 1. Тёмно-синий фон с тонкой сеткой и общей рамкой до низа экрана (y = 3..237)
  canvas.fillScreen(0x0024);
  for (int gx = 16; gx < 320; gx += 16) {
    canvas.drawFastVLine(gx, 4, 232, 0x0087);
  }
  for (int gy = 16; gy < 236; gy += 16) {
    canvas.drawFastHLine(4, gy, 312, 0x0087);
  }
  canvas.drawRect(3, 3, 314, 234, 0x0313);

  // 1.1 Верхний широкий двусторонний VU-индикатор без обрамления и букв L/R
  // Занимает x = 10..310 (по 29 сегментов 3x10 px с шагом 5 px от центра x = 160)
  canvas.drawFastVLine(160, 6, 10, 0xDEFB); // Центральная риска

  constexpr int kTopSegs = 29;
  const int activeTopL = (int)(needleL * kTopSegs + 0.5f);
  const int activeTopR = (int)(needleR * kTopSegs + 0.5f);
  // Пик левого плеча инвертирован (заполнение слева направо)
  const int peakIdxL   = kTopSegs - 1 - ((int)(peakBarL * kTopSegs + 0.5f) - 1);
  const int peakIdxR   = (int)(peakBarR * kTopSegs + 0.5f) - 1;

  // Стандартная аудио-расцветка для каждого канала (0..28 по ходу заполнения):
  // зелёный (0..60%) -> жёлтый (60..80%) -> красный (80..100%, пики)
  auto vuSegColor = [&](int idxInBar) -> uint16_t {
    const float t = (float)idxInBar / (float)(kTopSegs - 1);
    if (t < 0.60f) return 0x1EE4;   // зелёный
    if (t < 0.80f) return 0xFFE0;   // жёлтый
    return 0xF800;                  // красный
  };

  for (int i = 0; i < kTopSegs; ++i) {
    // Левое плечо (заполнение слева направо: крайний левый = 0, у центра = 28)
    const int lx = 154 - i * 5;
    const int barIdxL = kTopSegs - 1 - i;      // 0..28 по ходу заполнения
    uint16_t onColL  = vuSegColor(barIdxL);
    uint16_t offColL = 0x08E5;
    const bool litL  = (i >= (kTopSegs - 1 - (activeTopL - 1))) ||
                       (i == peakIdxL && peakIdxL >= 0);
    canvas.fillRect(lx, 6, 3, 10, litL ? onColL : offColL);

    // Правое плечо (заполнение от центра вправо: у центра = 0, крайний правый = 28)
    const int rx = 164 + i * 5;
    uint16_t onColR  = vuSegColor(i);
    uint16_t offColR = 0x08E5;
    const bool litR  = (i < activeTopR) || (i == peakIdxR && peakIdxR >= 0);
    canvas.fillRect(rx, 6, 3, 10, litR ? onColR : offColR);
  }

  // Палитра лампы накаливания от силы сигнала: тёплый кремово-белый -> янтарный -> красный
  auto getLampColors = [](float v, uint16_t& cOuter, uint16_t& cMid, uint16_t& cCore, uint16_t& cGlow) {
    const float t = constrain(v, 0.0f, 1.0f);
    uint8_t r = 0, g = 0, b = 0;
    if (t < 0.45f) {
      const float k = t / 0.45f;
      r = 255;
      g = (uint8_t)(244 - k * 34);
      b = (uint8_t)(210 - k * 145);
    } else if (t < 0.78f) {
      const float k = (t - 0.45f) / 0.33f;
      r = 255;
      g = (uint8_t)(210 - k * 115);
      b = (uint8_t)(65 - k * 55);
    } else {
      const float k = (t - 0.78f) / 0.22f;
      r = 255;
      g = (uint8_t)(95 - k * 75);
      b = (uint8_t)(10 - k * 10);
    }
    cOuter = canvas.color565((uint8_t)(r * 0.65f), (uint8_t)(g * 0.65f), (uint8_t)(b * 0.65f));
    cMid   = canvas.color565(r, g, b);
    cCore  = canvas.color565(255, min(255, g + 65), min(255, b + 55));
    cGlow  = canvas.color565(r / 4, g / 4, b / 4);
  };

  auto fillTopSemiCircle = [&](int cx, int cy, int r, uint16_t col) {
    for (int dy = 0; dy <= r; ++dy) {
      const int dx = (int)sqrtf((float)(r * r - dy * dy));
      canvas.drawFastHLine(cx - dx, cy - dy, dx * 2 + 1, col);
    }
  };

  auto drawVUMeter = [&](int boxX, int boxY, int boxW, int boxH, float val, char ch) {
    canvas.fillRoundRect(boxX, boxY, boxW, boxH, 6, 0x0023);
    canvas.drawRoundRect(boxX, boxY, boxW, boxH, 6, 0x04D9);

    const int pivotX = boxX + boxW / 2;
    const int pivotY = boxY + boxH - 2;
    const int rScale = 66;
    const int rHub   = 15;

    uint16_t lampOuter = 0, lampMid = 0, lampCore = 0, lampGlow = 0;
    getLampColors(val, lampOuter, lampMid, lampCore, lampGlow);
    fillTopSemiCircle(pivotX, pivotY, rHub + 7, lampGlow);

    // Шкала от -45° до +45°
    for (int deg = -45; deg <= 45; deg += 5) {
      const float rad = (deg - 90) * 0.0174533f;
      const uint16_t col = (deg >= 25) ? 0xFB20 : ((deg >= 10) ? 0xFFE0 : 0x07FF);
      const int tickIn = (deg % 15 == 0) ? 6 : 3;
      const int tickOut = (deg % 15 == 0) ? 7 : 4;
      const int x1 = pivotX + (int)(cosf(rad) * (rScale - tickIn));
      const int y1 = pivotY + (int)(sinf(rad) * (rScale - tickIn));
      const int x2 = pivotX + (int)(cosf(rad) * (rScale + tickOut));
      const int y2 = pivotY + (int)(sinf(rad) * (rScale + tickOut));
      canvas.drawLine(x1, y1, x2, y2, col);
    }

    for (int deg = -45; deg < 45; deg += 3) {
      const float r1 = (deg - 90) * 0.0174533f;
      const float r2 = (deg + 3 - 90) * 0.0174533f;
      const uint16_t col = (deg >= 25) ? 0xFB20 : ((deg >= 10) ? 0xFFE0 : 0x07FF);
      canvas.drawLine(pivotX + (int)(cosf(r1) * rScale), pivotY + (int)(sinf(r1) * rScale),
                      pivotX + (int)(cosf(r2) * rScale), pivotY + (int)(sinf(r2) * rScale), col);
    }

    // Буква канала L / R
    setRussianFont(20);
    canvas.setTextColor(0xFFE0);
    canvas.setTextDatum(middle_center);
    char str[2] = {ch, '\0'};
    canvas.drawString(str, pivotX, pivotY - 39);
    canvas.setTextDatum(top_left);

    // Стрелка индикатора от внешнего контура полукруглой лампы
    const float needleDeg = -43.0f + val * 86.0f;
    const float nRad = (needleDeg - 90.0f) * 0.0174533f;
    const int xStart = pivotX + (int)(cosf(nRad) * rHub);
    const int yStart = pivotY + (int)(sinf(nRad) * rHub);
    const int xEnd = pivotX + (int)(cosf(nRad) * (rScale + 6));
    const int yEnd = pivotY + (int)(sinf(nRad) * (rScale + 6));
    const uint16_t needleCol = (val > 0.78f) ? 0xFB20 : 0xFFE0;
    canvas.drawLine(xStart, yStart, xEnd, yEnd, needleCol);
    canvas.drawLine(xStart + 1, yStart, xEnd + 1, yEnd, needleCol);

    // Полукруглая лампа
    fillTopSemiCircle(pivotX, pivotY, rHub - 1, lampOuter);
    fillTopSemiCircle(pivotX, pivotY, rHub - 4, lampMid);
    fillTopSemiCircle(pivotX, pivotY, rHub - 8, lampCore);

    for (int a = -180; a < 0; a += 5) {
      const float r1 = a * 0.0174533f;
      const float r2 = (a + 5) * 0.0174533f;
      canvas.drawLine(pivotX + (int)(cosf(r1) * rHub), pivotY + (int)(sinf(r1) * rHub),
                      pivotX + (int)(cosf(r2) * rHub), pivotY + (int)(sinf(r2) * rHub), 0xFFE0);
    }
    canvas.drawFastHLine(pivotX - rHub, pivotY, rHub * 2 + 1, 0x04D9);
  };

  // 2. Два верхних окна VU-метров (y = 20..109)
  drawVUMeter(10, 20, 146, 89, needleL, 'L');
  drawVUMeter(164, 20, 146, 89, needleR, 'R');

  // 3. Три нижних блока эквалайзера (y = 114..204, высота 90 px)
  constexpr int specY = 114;
  constexpr int specH = 90;
  constexpr int specBaseY = specY + specH - 9;

  canvas.fillRoundRect(10, specY, 96, specH, 5, 0x0023);
  canvas.drawRoundRect(10, specY, 96, specH, 5, 0x04D9);

  canvas.fillRoundRect(112, specY, 96, specH, 5, 0x0023);
  canvas.drawRoundRect(112, specY, 96, specH, 5, 0x04D9);

  canvas.fillRoundRect(214, specY, 96, specH, 5, 0x0023);
  canvas.drawRoundRect(214, specY, 96, specH, 5, 0x04D9);

  for (int b = 0; b < 7; ++b) {
    const float modL = 0.45f + 0.55f * sinf(phase * (3.6f + b * 0.65f) + b);
    const float modR = 0.45f + 0.55f * cosf(phase * (3.6f + b * 0.65f) - b);
    const int segsL = (int)(inL * modL * 14.0f);
    const int segsR = (int)(inR * modR * 14.0f);
    for (int s = 0; s < segsL; ++s) {
      const uint16_t c = (b >= 5) ? 0xFFE0 : 0x07FF;
      canvas.fillRect(17 + b * 12, specBaseY - s * 5, 9, 3, c);
    }
    for (int s = 0; s < segsR; ++s) {
      const uint16_t c = (b >= 5) ? 0xFD20 : 0x07FF;
      canvas.fillRect(221 + b * 12, specBaseY - s * 5, 9, 3, c);
    }
  }

  if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
    // Обложка текущего трека/альбома (или фирменный логотип) в среднем окне нижнего ряда (84x84 внутри 96x90)
    constexpr int covSize = 84;
    const float sx = (float)covSize / (float)covSpr->width();
    const float sy = (float)covSize / (float)covSpr->height();
    covSpr->pushRotateZoom(&canvas, 160.0f, (float)specY + specH * 0.5f, 0.0f, sx, sy);
    canvas.drawRoundRect(112, specY, 96, specH, 5, 0x04D9);
  } else {
    for (int c = 0; c < 16; ++c) {
      const float lvl = (c < 8) ? inL : inR;
      const float w = 0.35f + 0.65f * fabsf(sinf(phase * 4.2f + c * 0.55f));
      const int h = 5 + (int)(lvl * w * 64.0f);
      const uint16_t col = (h > 44) ? 0xFFE0 : 0x07FF;
      canvas.fillRect(120 + c * 5, specBaseY + 2 - h, 3, h, col);
    }
  }

  // 4. Название трека внизу экрана: обрезка по рамке (не выходит за рамку),
  //    длинный текст бежит по кругу СПРАВА НАЛЕВО (появляется справа, уезжает
  //    влево, затем снова появляется справа) — как в «Обложка + VU».
  {
    constexpr int textY = 220;
    constexpr int frameLeft = 4;                 // внутри рамки drawRect(3,3,314,234)
    constexpr int frameW = 312;                  // x = 4..315
    constexpr int maxW = frameW - 16;
    const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "No Track Info";
    const String clean = sanitizeForTft(text);
    if (clean.length() > 0) {
      setRussianFont(20);
      const int textW = canvas.textWidth(clean);
      canvas.setClipRect(frameLeft, textY - 14, frameW, 28);
      canvas.setTextDatum(lgfx::middle_left);
      if (textW <= maxW) {
        // Короткий текст — статично по центру.
        int x = frameLeft + (frameW - textW) / 2;
        canvas.setTextColor(0x0000);
        canvas.drawString(clean, x + 1, textY + 1);
        canvas.setTextColor(0xDEFB);
        canvas.drawString(clean, x, textY);
      } else {
        // Длинный текст — циклическая прокрутка СПРАВА НАЛЕВО (как в «Обложка + VU»).
        static int loopOffset = 0;
        static unsigned long loopLastMs = 0;
        static String loopLastText;
        unsigned long nowMs = millis();
        if (loopLastText != clean) {
          loopLastText = clean;
          loopOffset = 0;
          loopLastMs = nowMs;
        }
        if (loopLastMs == 0) loopLastMs = nowMs;
        unsigned long dtMs = nowMs - loopLastMs;
        if (dtMs > 200UL) dtMs = 200UL;
        loopLastMs = nowMs;
        constexpr float kSpeedPxPerMs = 0.045f;  // ~45 px/с
        loopOffset += (int)(dtMs * kSpeedPxPerMs);
        const int gapPx = 32;
        const int cycle = frameW + textW + gapPx;
        if (loopOffset >= cycle) loopOffset -= cycle;
        // x — левый край строки: старт за правым краем (x = frameLeft + frameW),
        // затем уезжает влево до полного ухода за левый край.
        int x = frameLeft + frameW - loopOffset;
        canvas.setTextColor(0x0000);
        canvas.drawString(clean, x + 1, textY + 1);
        canvas.setTextColor(0xDEFB);
        canvas.drawString(clean, x, textY);
      }
      canvas.clearClipRect();
      canvas.setTextDatum(lgfx::top_left);
    }
  }
}

// ============================================================================
// 6. OUTRUN SYNTHWAVE (Солнце, спектр на горизонте, параллакс зданий и пальм, авто)
// ============================================================================
static void drawScreensaverOutrun(float phase, float levelL, float levelR, const char* trackTitle = "") {
  static float roadPos = 0.0f;
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  const float bass = (inL + inR) * 0.5f;

  // Накапливаем пройденное расстояние: скорость чуть возрастает на басовых ударах
  roadPos += dt * (1.15f + bass * 0.65f);

  constexpr int W = 320;
  constexpr int H = 240;
  constexpr int CX = 160;
  constexpr int HORIZON_Y = 118;
  auto roadCurveOffset = [&](float depth) {
    const float t = constrain(depth, 0.0f, 1.0f);
    return (int)(sinf(roadPos * 0.28f + t * 1.7f) * t * 18.0f);
  };

  // 1. Ночное фиолетово-индиго небо с градиентом к горизонту
  for (int y = 0; y < HORIZON_Y; ++y) {
    const float t = (float)y / (float)HORIZON_Y;
    const uint8_t r = (uint8_t)(8 + t * 34);
    const uint8_t g = (uint8_t)(4 + t * 8);
    const uint8_t b = (uint8_t)(24 + t * 44);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // Звёзды (детерминированные координаты с лёгким мерцанием)
  for (int i = 0; i < 24; ++i) {
    const int sx = (i * 73 + 19) % W;
    const int sy = (i * 29 + 7) % (HORIZON_Y - 26);
    const bool twinkle = ((int)(phase * 3.0f + i) % 5) == 0;
    canvas.drawPixel(sx, sy, twinkle ? 0x07FF : 0xAD75);
  }

  // 2. Полосатое ретро-солнце с пульсацией от баса
  const int sunX = CX;
  const int sunY = 74;
  const int sunR = 44 + (int)(bass * 3.5f);

  for (int dy = -sunR; dy <= sunR; ++dy) {
    const int y = sunY + dy;
    if (y < 0 || y >= HORIZON_Y) continue;

    // Горизонтальные прорези в нижней половине солнца
    if (dy > 4) {
      const int stripePeriod = 7;
      const int stripeGap = 1 + (dy / 14);
      if ((dy % stripePeriod) < stripeGap) continue;
    }

    const int dx = (int)sqrtf((float)(sunR * sunR - dy * dy));
    const float normY = (float)(dy + sunR) / (float)(2 * sunR); // 0.0 верх -> 1.0 низ
    const uint8_t r = 255;
    const uint8_t g = (uint8_t)constrain(235.0f - normY * 215.0f, 15.0f, 235.0f);
    const uint8_t b = (uint8_t)constrain(30.0f + max(0.0f, normY - 0.35f) * 185.0f, 20.0f, 165.0f);
    canvas.drawFastHLine(sunX - dx, y, dx * 2 + 1, canvas.color565(r, g, b));
  }

  // 3. Силуэты гор на горизонте
  auto fillMountain = [&](int x0, int y0, int x1, int y1, int x2, int y2, uint16_t fillCol, uint16_t edgeCol) {
    canvas.fillTriangle(x0, y0, x1, y1, x2, y2, fillCol);
    canvas.drawLine(x0, y0, x1, y1, edgeCol);
    canvas.drawLine(x1, y1, x2, y2, edgeCol);
  };
  const uint16_t mFill = canvas.color565(18, 8, 36);
  const uint16_t mEdge = canvas.color565(130, 30, 140);
  fillMountain(-10, HORIZON_Y, 35, 86, 85, HORIZON_Y, mFill, mEdge);
  fillMountain(55, HORIZON_Y, 102, 96, 145, HORIZON_Y, mFill, mEdge);
  fillMountain(175, HORIZON_Y, 218, 95, 265, HORIZON_Y, mFill, mEdge);
  fillMountain(235, HORIZON_Y, 285, 84, 330, HORIZON_Y, mFill, mEdge);

  // 4. Сегментный аудио-спектр вдоль линии горизонта (слева L, справа R)
  for (int b = 0; b < 11; ++b) {
    const float waveL = 0.35f + 0.65f * fabsf(sinf(phase * (3.8f + b * 0.45f) + b * 0.7f));
    const float waveR = 0.35f + 0.65f * fabsf(cosf(phase * (3.8f + b * 0.45f) - b * 0.7f));
    const int segsL = 1 + (int)(inL * waveL * 11.0f);
    const int segsR = 1 + (int)(inR * waveR * 11.0f);

    const int xL = 12 + b * 9;
    const int xR = W - 19 - b * 9;

    for (int s = 0; s < segsL; ++s) {
      const uint16_t col = (s >= 8) ? 0xF81F : ((s >= 5) ? 0x841F : 0x07FF);
      canvas.fillRect(xL, HORIZON_Y - 4 - s * 4, 7, 2, col);
    }
    for (int s = 0; s < segsR; ++s) {
      const uint16_t col = (s >= 8) ? 0xF81F : ((s >= 5) ? 0x841F : 0x07FF);
      canvas.fillRect(xR, HORIZON_Y - 4 - s * 4, 7, 2, col);
    }
  }

  // 5. Перспективная дорожная сетка (y = HORIZON_Y .. H)
  canvas.fillRect(0, HORIZON_Y, W, H - HORIZON_Y, canvas.color565(12, 4, 24));
  const uint16_t gridPink = canvas.color565(235, 35, 175);
  const uint16_t gridDim  = canvas.color565(135, 20, 110);

  // Горизонтальные бегущие линии перспективы
  const float gridScroll = fmodf(roadPos * 2.2f, 1.0f);
  constexpr int kHorizLines = 13;
  for (int i = 0; i < kHorizLines; ++i) {
    const float u = ((float)i + gridScroll) / (float)kHorizLines;
    const float persp = u * u; // Квадратичное сгущение к горизонту
    const int y = HORIZON_Y + (int)(persp * (H - HORIZON_Y));
    canvas.drawFastHLine(0, y, W, (u > 0.35f) ? gridPink : gridDim);
  }
  canvas.drawFastHLine(0, HORIZON_Y, W, 0x07FF); // Яркая линия горизонта

  // Веерные лучи с несколькими промежуточными точками создают плавный изгиб дороги
  for (int ray = -7; ray <= 7; ++ray) {
    const bool isRoadEdge = (ray == -2 || ray == 2);
    int prevX = CX + ray * 12;
    int prevY = HORIZON_Y;
    for (int step = 1; step <= 10; ++step) {
      const float depth = (float)step / 10.0f;
      const int y = HORIZON_Y + (int)(depth * (H - HORIZON_Y));
      const int halfW = 12 + (int)(depth * 46.0f);
      const int x = CX + roadCurveOffset(depth) + ray * halfW;
      canvas.drawLine(prevX, prevY, x, y, isRoadEdge ? 0x07FF : gridPink);
      prevX = x;
      prevY = y;
    }
  }

  // 6. Проносящиеся мимо неоновые пальмы вдоль обочин
  auto drawSidePalm = [&](int side, float z, int variant) {
    if (z <= 0.05f || z > 1.25f) return;
    const float p = z * z;
    const int baseY = HORIZON_Y + (int)(p * (H - HORIZON_Y + 12));
    const int roadHalfW = 24 + (int)(p * 94);
    const int shoulderOffset = 6 + (variant % 3) * 16;
    const int baseX = CX + roadCurveOffset(p) +
        side * (roadHalfW + (int)(p * shoulderOffset));
    const int trunkH = max(8, (int)(p * 86));
    const int topX = baseX + side * (int)(trunkH * 0.14f);
    const int topY = baseY - trunkH;

    if (baseX < -35 || baseX > W + 35) return;

    // Ствол пальмы с неоновой подсветкой со стороны дороги
    const int trunkW = max(1, (int)(p * 4.5f));
    for (int w = 0; w < trunkW; ++w) {
      const int off = (side < 0) ? w : -w;
      const uint16_t col = (w == 0) ? 0xF81F : canvas.color565(24, 10, 42);
      canvas.drawLine(baseX + off, baseY, topX + off, topY, col);
    }

    // Крона (6 веерных листьев)
    const int frondLen = max(4, (int)(p * 34));
    const int droop = max(2, (int)(p * 13));
    const int dirs[6][2] = {
      {-10, -4}, {-8, 2}, {-4, 6},
      { 10, -4}, { 8, 2}, { 4, 6}
    };
    for (int f = 0; f < 6; ++f) {
      const int fx = topX + (dirs[f][0] * frondLen) / 10;
      const int fy = topY + (dirs[f][1] * droop) / 6;
      const int mx = (topX + fx) / 2;
      const int my = min(topY, fy) - max(1, frondLen / 6);
      canvas.drawLine(topX, topY, mx, my, 0x07FF);
      canvas.drawLine(mx, my, fx, fy, 0xF81F);
    }
  };

  constexpr int kNumPalms = 8;
  for (int i = 0; i < kNumPalms; ++i) {
    // Рисуем от дальних к ближним (от малых z к большим), чтобы ближние перекрывали дальние
    const float z = fmodf(roadPos * 0.375f + (float)i / kNumPalms, 1.0f);
    drawSidePalm(-1, z, i);
    drawSidePalm(+1, fmodf(z + 0.12f, 1.0f), i + 2);
  }

  // 8. Спорткар в центре дороги (вид сзади + басовая подсветка днища)
  const int bounce = (bass > 0.65f) ? -1 : 0;
  const int carSway = (int)(sinf(phase * 0.75f) * 7.0f);
  const int carY = 194 + bounce;
  const float carDepth = (float)(carY - HORIZON_Y) / (float)(H - HORIZON_Y);
  const int carX = CX + roadCurveOffset(carDepth) + carSway;

  // Неоновое свечение под днищем
  const int glowW = 54 + (int)(bass * 18);
  canvas.fillRoundRect(carX - glowW / 2, carY + 7, glowW, 6, 3, canvas.color565(0, 140 + (int)(bass * 115), 255));
  canvas.drawFastHLine(carX - 24, carY + 9, 48, 0x07FF);

  // Колёса
  canvas.fillRect(carX - 31, carY + 1, 9, 10, 0x0841);
  canvas.fillRect(carX + 22, carY + 1, 9, 10, 0x0841);

  // Нижняя часть кузова и крылья
  canvas.fillRoundRect(carX - 32, carY - 7, 64, 13, 3, canvas.color565(28, 34, 56));
  canvas.drawRoundRect(carX - 32, carY - 7, 64, 13, 3, 0x07FF);

  // Крыша и заднее стекло с жалюзи (Testarossa / DeLorean стиль)
  canvas.fillTriangle(carX - 27, carY - 7, carX - 18, carY - 19, carX + 18, carY - 19, canvas.color565(38, 46, 74));
  canvas.fillTriangle(carX - 27, carY - 7, carX + 18, carY - 19, carX + 27, carY - 7, canvas.color565(38, 46, 74));
  canvas.drawLine(carX - 27, carY - 7, carX - 18, carY - 19, 0x07FF);
  canvas.drawLine(carX - 18, carY - 19, carX + 18, carY - 19, 0x07FF);
  canvas.drawLine(carX + 18, carY - 19, carX + 27, carY - 7, 0x07FF);

  // Жалюзи заднего стекла
  for (int l = 0; l < 4; ++l) {
    const int ly = carY - 17 + l * 3;
    const int lw = 30 + l * 4;
    canvas.drawFastHLine(carX - lw / 2, ly, lw, 0x0024);
  }

  // Задняя решётка и красные светодиодные фонари
  canvas.fillRect(carX - 28, carY - 4, 56, 6, 0x0841);
  const uint16_t tailCol = (bass > 0.55f) ? 0xF800 : 0xB800;
  canvas.fillRect(carX - 27, carY - 3, 16, 2, tailCol);
  canvas.fillRect(carX - 27, carY,     16, 2, tailCol);
  canvas.fillRect(carX + 11, carY - 3, 16, 2, tailCol);
  canvas.fillRect(carX + 11, carY,     16, 2, tailCol);

  // Выхлопные трубы
  canvas.drawCircle(carX - 18, carY + 5, 2, 0xAD75);
  canvas.drawCircle(carX + 18, carY + 5, 2, 0xAD75);

  // 9. Название трека в нижней части экрана без рамки-плашки (красивая + прокрутка)
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "No Track Info";
  drawScreensaverMarquee(text, 16, CX, 225, 300, 0xFFFF, 0x0000);
}

// ============================================================================
// ЕДИНЫЙ ДИСПЕТЧЕР ОТРИСОВКИ СКРИНСЕЙВЕРА
// ============================================================================
static void drawScreensaverOutrunDriveBase(float phase, float levelL, float levelR, const char* trackTitle);
static void drawScreensaverOutrunDriveSmoke(float phase, float levelL, float levelR, const char* trackTitle);
static void drawScreensaverOutrunDriveNatural(float phase, float levelL, float levelR, const char* trackTitle);
static void drawScreensaverRainyBalcony(float phase, float levelL, float levelR, const char* trackTitle);
static void drawScreensaverBoomboxRoom(float phase, float levelL, float levelR, const char* trackTitle);
static void drawScreensaverPixelCampfire(float phase, float levelL, float levelR, const char* trackTitle);

static inline void drawMusicScreensaverSkin(
    uint8_t skinIndex,
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle,
    const char* stationName) {
  bool drawSharedCaption = false;
  switch (skinIndex % SKIN_COUNT) {
    case SKIN_REEL_DECK:
      drawScreensaverReelDeck(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_SPECTRUM:
      drawScreensaverSpectrum(phase, levelL, levelR);
      drawSharedCaption = true;
      break;
    case SKIN_TURNTABLE:
      drawScreensaverVinyl(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_DUAL_VU:
      drawScreensaverDualVU(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_OUTRUN:
      drawScreensaverOutrun(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_OUTRUN_DRIVE:
      drawScreensaverOutrunDriveBase(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_OUTRUN_SMOKE:
      drawScreensaverOutrunDriveSmoke(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_OUTRUN_NATURAL:
      drawScreensaverOutrunDriveNatural(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_RAINY_BALCONY:
      drawScreensaverRainyBalcony(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_BOOMBOX_ROOM:
      drawScreensaverBoomboxRoom(phase, levelL, levelR, trackTitle);
      break;
    case SKIN_PIXEL_CAMPFIRE:
      drawScreensaverPixelCampfire(phase, levelL, levelR, trackTitle);
      break;
  }
  if (drawSharedCaption) drawScreensaverCaption();
}

// --- Дополнительные заставки из редактора Gemini ---
// ============================================================================
// 12. OUTRUN DRIVE (Ночная поездка на закат в стиле пиксель-арт + реактивность)
// ============================================================================
static void drawScreensaverOutrunDriveBase(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float roadScroll = 0.0f;
  static float lastPhase = 0.0f;
  static float smoothBass = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float energy = constrain((levelL + levelR) * 0.5f, 0.0f, 1.0f);
  smoothBass += (levelL - smoothBass) * 0.25f;

  // Скорость движения дороги ускоряется на басах
  roadScroll += dt * (2.2f + energy * 4.5f);
  if (roadScroll > 1000.0f) roadScroll -= 1000.0f;

  constexpr int W = 320;
  constexpr int H = 240;
  constexpr int horizonY = 104;
  constexpr int roadBottomY = 152;
  constexpr int vanishX = 212; // Точка схода дороги правее центра (как в кадре)

  // 1. Багрово-фиолетовое закатное небо
  for (int y = 0; y < horizonY; ++y) {
    float t = (float)y / (float)horizonY;
    uint8_t r = (uint8_t)(42 + t * 185);
    uint8_t g = (uint8_t)(12 + t * 26);
    uint8_t b = (uint8_t)(38 - t * 24);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // 2. Большое солнце на горизонте (пульсирует от басов)
  const int sunR = 32 + (int)(smoothBass * 5.0f);
  const int sunY = horizonY - 6;
  canvas.fillCircle(vanishX, sunY, sunR, canvas.color565(255, 110, 25));
  canvas.fillCircle(vanishX, sunY + 3, sunR - 5, canvas.color565(255, 65, 20));
  // Горизонтальные полосы-срезы в нижней части солнца
  for (int sy = sunY + 4; sy < horizonY; sy += 4) {
    canvas.drawFastHLine(vanishX - sunR, sy, sunR * 2, canvas.color565(190, 28, 24));
  }

  // 3. Пиксельный силуэт города на горизонте + мерцающие окна
  static const uint8_t bldH[] = {24, 34, 20, 42, 28, 18, 36, 26, 14, 10, 12, 16, 24, 32, 22, 38, 28, 19};
  const int bldCount = sizeof(bldH) / sizeof(bldH[0]);
  const int bldW = W / bldCount + 1;
  uint16_t cityCol = canvas.color565(26, 12, 26);
  uint16_t winCol  = canvas.color565(255, 145, 50);

  for (int i = 0; i < bldCount; ++i) {
    int bx = i * bldW;
    int bh = bldH[i];
    // Оставляем просвет по центру у солнца
    if (abs((bx + bldW / 2) - vanishX) < 34) bh = bh / 3;
    int by = horizonY - bh;
    canvas.fillRect(bx, by, bldW - 1, bh, cityCol);

    // Окна зданий
    for (int wy = by + 4; wy < horizonY - 3; wy += 5) {
      for (int wx = bx + 3; wx < bx + bldW - 3; wx += 4) {
        if (((i * 7 + wy * 3 + wx) % 5) == 0) {
          canvas.drawPixel(wx, wy, winCol);
        }
      }
    }
  }

  // 4. Земля и перспективное шоссе
  canvas.fillRect(0, horizonY, W, roadBottomY - horizonY, canvas.color565(165, 24, 22));

  // Трапеция дороги
  canvas.fillTriangle(vanishX - 8, horizonY, vanishX + 8, horizonY, 90, roadBottomY, canvas.color565(32, 16, 28));
  canvas.fillTriangle(vanishX + 8, horizonY, 90, roadBottomY, 320, roadBottomY, canvas.color565(32, 16, 28));

  // Бегущая пунктирная разметка и придорожные столбы
  for (int i = 0; i < 8; ++i) {
    float z = fmodf((float)i / 8.0f + roadScroll * 0.18f, 1.0f);
    float persp = z * z; // Нелинейная перспектива
    int y = horizonY + (int)(persp * (roadBottomY - horizonY));
    int dashH = 1 + (int)(persp * 5.0f);

    // Центральная разметка дороги
    int cx = vanishX + (int)((218 - vanishX) * persp);
    canvas.fillRect(cx - 1, y, 2 + (int)(persp * 3), dashH, canvas.color565(255, 120, 45));

    // Левые и правые придорожные столбы с огоньками
    int lx = vanishX - 10 - (int)(135.0f * persp);
    int rx = vanishX + 10 + (int)(105.0f * persp);
    int postH = 2 + (int)(persp * 14.0f);
    canvas.drawFastVLine(lx, y - postH, postH, canvas.color565(45, 14, 22));
    canvas.drawFastVLine(rx, y - postH, postH, canvas.color565(45, 14, 22));
    canvas.fillRect(lx, y - postH, 2, 2, canvas.color565(255, 175, 70));
    canvas.fillRect(rx, y - postH, 2, 2, canvas.color565(255, 175, 70));
  }

  // Лёгкая тряска салона от скорости и басов
  const int shakeY = (int)(sinf(phase * 28.0f) * (1.0f + smoothBass * 2.0f));

  // 5. Трещины на лобовом стекле (сверху и справа)
  uint16_t crackCol = canvas.color565(255, 140, 110);
  canvas.drawLine(72, 14 + shakeY, 118, 28 + shakeY, crackCol);
  canvas.drawLine(118, 28 + shakeY, 155, 22 + shakeY, crackCol);
  canvas.drawLine(118, 28 + shakeY, 134, 42 + shakeY, crackCol);
  canvas.drawLine(265, 32 + shakeY, 298, 18 + shakeY, crackCol);
  canvas.drawLine(265, 32 + shakeY, 318, 46 + shakeY, crackCol);
  canvas.drawLine(285, 24 + shakeY, 276, 48 + shakeY, crackCol);

  // 6. Салон автомобиля: стойка, зеркало, торпедо и бейсбольная бита
  uint16_t dashDark  = canvas.color565(26, 22, 30);
  uint16_t dashMid   = canvas.color565(58, 52, 66);
  uint16_t dashLight = canvas.color565(96, 88, 106);

  // Верхняя рамка стекла и зеркало заднего вида
  canvas.fillRect(0, 0, W, 12 + shakeY, dashDark);
  canvas.fillRoundRect(142, 14 + shakeY, 44, 11, 2, dashMid);
  canvas.drawRect(144, 16 + shakeY, 40, 7, canvas.color565(130, 45, 55));

  // Торпедо и центральная консоль
  const int dashY = 142 + shakeY;
  canvas.fillRect(0, dashY, W, H - dashY, dashDark);
  canvas.fillRect(68, dashY - 6, 128, 14, dashMid); // Козырёк приборов
  canvas.drawFastHLine(0, dashY, W, dashLight);

  // Бейсбольная бита на торпедо справа
  canvas.fillRoundRect(198, dashY - 6, 118, 7, 3, canvas.color565(205, 132, 68));
  canvas.fillRect(198, dashY - 5, 26, 5, canvas.color565(190, 42, 48)); // Красная обмотка рукояти

  // Приборы (спидометр/тахометр + мини-эквалайзер на магнитоле)
  canvas.fillCircle(104, dashY + 18, 13, canvas.color565(15, 18, 22));
  canvas.drawCircle(104, dashY + 18, 13, dashLight);
  float needleAngle = -2.4f + energy * 2.8f;
  canvas.drawLine(104, dashY + 18,
                  104 + (int)(cosf(needleAngle) * 10),
                  dashY + 18 + (int)(sinf(needleAngle) * 10),
                  canvas.color565(255, 70, 40));

  canvas.fillCircle(138, dashY + 18, 13, canvas.color565(15, 18, 22));
  canvas.drawCircle(138, dashY + 18, 13, dashLight);
  canvas.drawLine(138, dashY + 18,
                  138 + (int)(cosf(-2.1f + smoothBass * 2.5f) * 10),
                  dashY + 18 + (int)(sinf(-2.1f + smoothBass * 2.5f) * 10),
                  canvas.color565(255, 175, 50));

  // Центральная магнитола с живыми полосками уровня
  canvas.fillRect(184, dashY + 12, 44, 34, canvas.color565(18, 18, 24));
  canvas.drawRect(184, dashY + 12, 44, 34, dashMid);
  for (int b = 0; b < 8; ++b) {
    int bh = 2 + (int)(constrain(energy * (0.5f + 0.5f * sinf(phase * 9.0f + b)), 0.1f, 1.0f) * 12);
    canvas.fillRect(188 + b * 4, dashY + 28 - bh, 3, bh, canvas.color565(255, 95, 35));
  }

  // 7. Силуэт водителя слева: голова с бинтом, куртка, руль и рука на КПП
  const int drvX = 36;
  const int drvY = 86 + shakeY;

  // Руль
  canvas.drawCircle(116, dashY + 24, 32, canvas.color565(20, 18, 24));
  canvas.drawCircle(116, dashY + 24, 31, canvas.color565(48, 44, 54));

  // Куртка (коричнево-жёлтая университетская) и плечо
  canvas.fillRoundRect(drvX - 32, drvY + 34, 72, 115, 14, canvas.color565(92, 46, 36));
  canvas.fillRoundRect(drvX + 10, drvY + 42, 46, 70, 10, canvas.color565(214, 152, 54)); // Жёлтый рукав

  // Голова и белая повязка-бинт
  canvas.fillCircle(drvX, drvY + 12, 22, canvas.color565(212, 152, 122));
  canvas.fillRect(drvX - 22, drvY - 2, 44, 11, canvas.color565(235, 228, 228)); // Бинт
  canvas.fillCircle(drvX + 12, drvY + 3, 3, canvas.color565(195, 45, 55));     // Пятно на бинте
  canvas.fillRoundRect(drvX - 21, drvY - 11, 36, 11, 4, canvas.color565(155, 92, 52)); // Волосы

  // Руки в белых перчатках на руле и на рычаге КПП
  canvas.fillCircle(104, dashY - 4, 8, canvas.color565(235, 232, 235)); // Рука на руле
  canvas.drawLine(204, H, 200, dashY + 46, canvas.color565(35, 32, 40)); // Рычаг КПП
  canvas.fillCircle(200, dashY + 44, 8, canvas.color565(235, 232, 235)); // Рука на КПП

  // 8. Название трека внизу экрана с контрастной обводкой (красивая + прокрутка)
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "Midnight Drive";
  drawScreensaverMarqueeOutlined(text, 16, W / 2, H - 14, W - 24,
                                 canvas.color565(255, 225, 190), 2);
}
// ============================================================================
// 12. OUTRUN DRIVE WITH SMOKE & HAIR (Пиксель-арт с сигаретой и ветром)
// ============================================================================
static void drawScreensaverOutrunDriveSmoke(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float roadScroll = 0.0f;
  static float lastPhase = 0.0f;
  static float smoothBass = 0.0f;
  static float smokeSeed = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float bass = constrain(levelL, 0.0f, 1.0f);
  smoothBass += (bass - smoothBass) * 0.24f;

  // Бег дороги ускоряется от музыки
  roadScroll += dt * (2.4f + smoothBass * 4.8f);
  if (roadScroll > 1000.0f) roadScroll -= 1000.0f;
  smokeSeed += dt * 11.5f;

  constexpr int W = 320;
  constexpr int H = 240;
  constexpr int horizonY = 100;
  constexpr int roadBottomY = 146;
  constexpr int vanishX = 196;

  // Вибрация салона на кочках (тряска от басов)
  const int shakeY = (smoothBass > 0.65f) ? (int)(sinf(phase * 38.0f) * 1.5f) : 0;
  const int shakeX = (smoothBass > 0.75f) ? (int)(cosf(phase * 42.0f) * 1.0f) : 0;

  // 1. Багровый градиент неба
  for (int y = 0; y < horizonY; ++y) {
    float t = (float)y / (float)horizonY;
    uint8_t r = (uint8_t)(44 + t * 180);
    uint8_t g = (uint8_t)(10 + t * 30);
    uint8_t b = (uint8_t)(40 - t * 24);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // 2. Огромное пульсирующее солнце
  const int sunR = 33 + (int)(smoothBass * 4.0f);
  const int sunY = horizonY - 4;
  canvas.fillCircle(vanishX, sunY, sunR, canvas.color565(255, 120, 25));
  canvas.fillCircle(vanishX, sunY + 2, sunR - 4, canvas.color565(255, 70, 20));
  for (int sy = sunY + 5; sy < horizonY; sy += 4) {
    canvas.drawFastHLine(vanishX - sunR, sy, sunR * 2, canvas.color565(185, 26, 22));
  }

  // 3. Силуэт города с мерцающими окнами
  static const uint8_t bldH[] = {20, 32, 16, 40, 26, 18, 34, 24, 12, 10, 14, 18, 26, 34, 22, 38, 26, 17};
  const int bldCount = sizeof(bldH) / sizeof(bldH[0]);
  const int bldW = W / bldCount + 1;
  const uint16_t cityCol = canvas.color565(26, 12, 26);
  const uint16_t winCol  = canvas.color565(255, 145, 50);

  for (int i = 0; i < bldCount; ++i) {
    int bx = i * bldW;
    int bh = bldH[i];
    if (abs((bx + bldW / 2) - vanishX) < 32) bh /= 3;
    int by = horizonY - bh;
    canvas.fillRect(bx, by, bldW - 1, bh, cityCol);

    for (int wy = by + 3; wy < horizonY - 2; wy += 5) {
      for (int wx = bx + 3; wx < bx + bldW - 3; wx += 4) {
        if (((i * 8 + wy * 3 + wx) % 6) == 0) {
          canvas.drawPixel(wx, wy, winCol);
        }
      }
    }
  }

  // 4. Земля и перспективное шоссе
  canvas.fillRect(0, horizonY, W, roadBottomY - horizonY, canvas.color565(155, 22, 24));
  canvas.fillTriangle(vanishX - 8, horizonY, vanishX + 8, horizonY, 60, roadBottomY, canvas.color565(32, 16, 26));
  canvas.fillTriangle(vanishX + 8, horizonY, 60, roadBottomY, 290, roadBottomY, canvas.color565(32, 16, 26));

  for (int i = 0; i < 7; ++i) {
    float z = fmodf((float)i / 7.0f + roadScroll * 0.17f, 1.0f);
    float p = z * z;
    int y = horizonY + (int)(p * (roadBottomY - horizonY));
    int h = 1 + (int)(p * 4.0f);

    int rx = vanishX + (int)((175 - vanishX) * p);
    canvas.fillRect(rx - 1, y, 2 + (int)(p * 2), h, canvas.color565(255, 125, 40));

    int lx = vanishX - 12 - (int)(115.0f * p);
    int rx_post = vanishX + 12 + (int)(90.0f * p);
    int postH = 2 + (int)(p * 11.0f);
    canvas.drawFastVLine(lx, y - postH, postH, canvas.color565(42, 12, 22));
    canvas.drawFastVLine(rx_post, y - postH, postH, canvas.color565(42, 12, 22));
    canvas.fillRect(lx, y - postH, 2, 2, canvas.color565(255, 175, 70));
    canvas.fillRect(rx_post, y - postH, 2, 2, canvas.color565(255, 175, 70));
  }

  // 5. Трещины на лобовом стекле
  uint16_t crackCol = canvas.color565(250, 135, 105);
  canvas.drawLine(68, 14 + shakeY, 115, 26 + shakeY, crackCol);
  canvas.drawLine(115, 26 + shakeY, 150, 20 + shakeY, crackCol);
  canvas.drawLine(115, 26 + shakeY, 132, 40 + shakeY, crackCol);
  canvas.drawLine(255, 30 + shakeY, 290, 16 + shakeY, crackCol);
  canvas.drawLine(255, 30 + shakeY, 310, 44 + shakeY, crackCol);

  // 6. Салон авто и торпедо
  uint16_t dashDark  = canvas.color565(24, 20, 28);
  uint16_t dashMid   = canvas.color565(55, 48, 62);
  uint16_t dashLight = canvas.color565(92, 84, 102);

  canvas.fillRect(0, 0, W, 12 + shakeY, dashDark);
  canvas.fillRoundRect(134, 14 + shakeY, 42, 11, 2, dashMid);
  canvas.drawRect(136, 16 + shakeY, 38, 7, canvas.color565(120, 42, 50));

  const int dashY = 138 + shakeY;
  canvas.fillRect(0, dashY, W, H - dashY, dashDark);
  canvas.fillRect(66, dashY - 6, 114, 14, dashMid);
  canvas.drawFastHLine(0, dashY, W, dashLight);

  // Бита на торпедо справа
  canvas.fillRoundRect(188, dashY - 5, 124, 6, 2, canvas.color565(200, 128, 65));
  canvas.fillRect(188, dashY - 4, 24, 4, canvas.color565(185, 40, 45)); // Обмотка

  // Приборы и эквалайзер
  const int gX1 = 100 + shakeX, gX2 = 132 + shakeX;
  canvas.fillCircle(gX1, dashY + 16, 12, canvas.color565(14, 16, 20));
  canvas.drawCircle(gX1, dashY + 16, 12, dashLight);
  float spdAngle = -2.3f + smoothBass * 2.5f;
  canvas.drawLine(gX1, dashY + 16, gX1 + (int)(cosf(spdAngle) * 9), dashY + 16 + (int)(sinf(spdAngle) * 9), canvas.color565(255, 65, 35));

  canvas.fillCircle(gX2, dashY + 16, 12, canvas.color565(14, 16, 20));
  canvas.drawCircle(gX2, dashY + 16, 12, dashLight);
  float rpmAngle = -2.0f + smoothBass * 2.3f;
  canvas.drawLine(gX2, dashY + 16, gX2 + (int)(cosf(rpmAngle) * 9), dashY + 16 + (int)(sinf(rpmAngle) * 9), canvas.color565(255, 165, 45));

  // Магнитола
  canvas.fillRect(174, dashY + 10, 42, 32, canvas.color565(16, 16, 22));
  canvas.drawRect(174, dashY + 10, 42, 32, dashMid);
  for (int b = 0; b < 7; ++b) {
    int bh = 2 + (int)(constrain(smoothBass * (0.6f + 0.4f * sinf(phase * 12.0f + b * 1.5f)), 0.1f, 1.0f) * 11);
    canvas.fillRect(178 + b * 5, dashY + 26 - bh, 4, bh, canvas.color565(255, 90, 30));
  }

  // 7. Водитель и руль
  const int drvX = 34 + shakeX;
  const int drvY = 82 + shakeY;

  // Руль и спицы
  canvas.drawCircle(114, dashY + 22, 30, canvas.color565(20, 18, 24));
  canvas.drawCircle(114, dashY + 22, 29, canvas.color565(46, 42, 52));

  // Куртка
  canvas.fillRoundRect(drvX - 32, drvY + 34, 70, 115, 14, canvas.color565(90, 44, 34));
  canvas.fillRoundRect(drvX + 8, drvY + 40, 44, 70, 10, canvas.color565(210, 150, 52)); // Рукав

  // Голова и бинт
  canvas.fillCircle(drvX, drvY + 12, 20, canvas.color565(210, 150, 120));
  canvas.fillRect(drvX - 20, drvY - 2, 40, 10, canvas.color565(230, 225, 225)); // Бинт
  canvas.fillCircle(drvX + 11, drvY + 3, 3, canvas.color565(190, 42, 50));     // Пятно
  canvas.fillRoundRect(drvX - 19, drvY - 11, 35, 10, 4, canvas.color565(150, 90, 50)); // Шапка волос

  // --- КОЛЫШУЩИЕСЯ НА ВЕТРУ ВОЛОСЫ ---
  // Локоны, развевающиеся сзади и на шее (синусоида ветра)
  const uint16_t hairCol = canvas.color565(120, 70, 38);
  for (int i = 0; i < 5; ++i) {
    float wave = sinf(phase * 16.0f + (float)i * 1.2f);
    int offsetBack = (int)(3.0f + wave * 2.5f);
    int hY = drvY - 4 + i * 4;
    canvas.drawLine(drvX - 18, hY, drvX - 21 - offsetBack, hY + 1, hairCol);
    canvas.drawLine(drvX - 17, hY + 1, drvX - 19 - offsetBack, hY + 2, hairCol);
  }

  // --- ДЫМЯЩАЯСЯ СИГАРЕТА ---
  const int cigX = drvX + 18;
  const int cigY = drvY + 14;
  canvas.drawLine(cigX, cigY, cigX + 6, cigY - 1, canvas.color565(235, 230, 220)); // Сигарета
  canvas.drawPixel(cigX + 6, cigY - 1, canvas.color565(255, 95, 25));              // Тлеющий уголёк

  // Восходящий анимированный дым (3-сегментный завиток)
  const uint16_t smokeCol = canvas.color565(180, 195, 215);
  for (int s = 1; s <= 3; ++s) {
    float smokePhase = smokeSeed * 0.18f - (float)s * 0.65f;
    int sx = cigX + 6 + s * 7 + (int)(sinf(smokePhase) * 4.0f);
    int sy = cigY - 2 - s * 8 + (int)(cosf(smokePhase * 0.5f) * 2.0f);
    if (sy > 12) {
      canvas.fillCircle(sx, sy, 1 + s / 2, smokeCol);
      canvas.drawPixel(sx + 1, sy - 1, canvas.color565(150, 170, 195));
    }
  }

  // Руки в белых перчатках
  canvas.fillCircle(102, dashY - 4, 7, canvas.color565(230, 228, 230)); // На руле
  canvas.drawLine(196, H, 192, dashY + 44, canvas.color565(35, 32, 40)); // Рычаг КПП
  canvas.fillCircle(192, dashY + 42, 7, canvas.color565(230, 228, 230)); // Рука на КПП

  // 8. Название трека (красивая + прокрутка)
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "Midnight Drive";
  drawScreensaverMarqueeOutlined(text, 16, W / 2, H - 14, W - 24,
                                 canvas.color565(255, 225, 190), 2);
}
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <pgmspace.h>

// Массив палитры/спрайта салона (для экономии Flash-памяти закодирован в RLE или 16-бит)
// Мы храним маску/интерьер салона (низ и боковые стойки), где лобовое стекло - прозрачный цвет (0x0001).
// Размер маски: 320 x 140 пикселей (нижняя часть экрана + стойки), во Flash ~ 45 KB.

#define TRANSPARENT_COLOR 0x0001

// Упрощенный пиксельный спрайт салона, водителя и биты (16-bit RGB565)
// Для полноценного рендеринга вырезаем окно лобового стекла (y = 12..142).
static const uint16_t interiorSpriteData[320 * 142] PROGMEM = {
  // Данные спрайта салона (водитель, куртка, повязка, руль, панель, бита)
  // [Здесь находится массив 16-битных пикселей RGB565 салона с прозрачным стеклом]
};

// ============================================================================
// 12. OUTRUN DRIVE (Настоящий пиксель-арт с живым движением дороги и спектром)
// ============================================================================
static void drawScreensaverOutrunDriveNatural(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float roadScroll = 0.0f;
  static float lastPhase = 0.0f;
  static float smoothBass = 0.0f;
  static float smoothTreble = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float bass = constrain(levelL, 0.0f, 1.0f);
  const float treble = constrain(levelR, 0.0f, 1.0f);
  const float energy = (bass + treble) * 0.5f;

  smoothBass += (bass - smoothBass) * 0.25f;
  smoothTreble += (treble - smoothTreble) * 0.20f;

  // Скорость движения дороги зависит от ритма
  roadScroll += dt * (2.8f + smoothBass * 5.2f);
  if (roadScroll > 1000.0f) roadScroll -= 1000.0f;

  constexpr int W = 320;
  constexpr int H = 240;
  constexpr int horizonY = 98;
  constexpr int dashTopY = 142; // Где начинается торпедо
  constexpr int vanishX = 186;  // Точка схода по центру лобового стекла

  // Вибрация салона на кочках (под бас)
  const int shakeY = (smoothBass > 0.65f) ? (int)(sinf(phase * 45.0f) * 1.5f) : 0;
  const int shakeX = (smoothBass > 0.75f) ? (int)(cosf(phase * 55.0f) * 1.0f) : 0;

  // === 1. ЗАДНИЙ ПЛАН (Небо, закат, солнце) ===
  // Пиксельный багровый градиент заката
  for (int y = 0; y < horizonY; ++y) {
    float t = (float)y / (float)horizonY;
    uint8_t r = (uint8_t)(45 + t * 175);
    uint8_t g = (uint8_t)(10 + t * 35);
    uint8_t b = (uint8_t)(42 - t * 22);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // Огромное пиксельное солнце на горизонте (пульсирует от баса)
  const int sunR = 34 + (int)(smoothBass * 4.5f);
  const int sunY = horizonY - 4;
  canvas.fillCircle(vanishX, sunY, sunR, canvas.color565(255, 125, 30));
  canvas.fillCircle(vanishX, sunY + 2, sunR - 4, canvas.color565(255, 75, 20));
  for (int sy = sunY + 6; sy < horizonY; sy += 4) {
    canvas.drawFastHLine(vanishX - sunR, sy, sunR * 2, canvas.color565(180, 25, 25));
  }

  // Пиксельный силуэт города с мерцающими окнами
  static const uint8_t bldHeights[] = {18, 28, 14, 38, 24, 16, 32, 22, 10, 8, 12, 18, 26, 34, 20, 36, 24, 16};
  constexpr int bldCount = sizeof(bldHeights) / sizeof(bldHeights[0]);
  const int bldW = W / bldCount + 1;
  const uint16_t cityCol = canvas.color565(28, 12, 28);
  const uint16_t winCol  = canvas.color565(255, 145, 50);

  for (int i = 0; i < bldCount; ++i) {
    int bx = i * bldW;
    int bh = bldHeights[i];
    if (abs((bx + bldW / 2) - vanishX) < 32) bh /= 3; // Просвет под солнце
    int by = horizonY - bh;
    canvas.fillRect(bx, by, bldW - 1, bh, cityCol);

    // Точечные огни окон
    for (int wy = by + 3; wy < horizonY - 2; wy += 5) {
      for (int wx = bx + 3; wx < bx + bldW - 3; wx += 4) {
        if (((i * 9 + wy * 3 + wx) % 6) == 0) {
          canvas.drawPixel(wx, wy, winCol);
        }
      }
    }
  }

  // === 2. ШОССЕ В ЛОБОВОМ СТЕКЛЕ ===
  canvas.fillRect(0, horizonY, W, dashTopY - horizonY, canvas.color565(150, 20, 24)); // Пустыня/обочина

  // Асфальт (трапеция дороги)
  canvas.fillTriangle(vanishX - 8, horizonY, vanishX + 8, horizonY, 50, dashTopY, canvas.color565(32, 16, 26));
  canvas.fillTriangle(vanishX + 8, horizonY, 50, dashTopY, 280, dashTopY, canvas.color565(32, 16, 26));

  // Перспективная разметка и столбы
  for (int i = 0; i < 7; ++i) {
    float z = fmodf((float)i / 7.0f + roadScroll * 0.16f, 1.0f);
    float p = z * z; // Перспективное сжатие
    int y = horizonY + (int)(p * (dashTopY - horizonY));
    int h = 1 + (int)(p * 4.0f);

    // Разделительная полоса
    int rx = vanishX + (int)((165 - vanishX) * p);
    canvas.fillRect(rx - 1, y, 2 + (int)(p * 2), h, canvas.color565(255, 130, 40));

    // Столбы с катафотами
    int lx = vanishX - 12 - (int)(120.0f * p);
    int rx_post = vanishX + 12 + (int)(95.0f * p);
    int postH = 2 + (int)(p * 11.0f);
    canvas.drawFastVLine(lx, y - postH, postH, canvas.color565(42, 12, 22));
    canvas.drawFastVLine(rx_post, y - postH, postH, canvas.color565(42, 12, 22));
    canvas.fillRect(lx, y - postH, 2, 2, canvas.color565(255, 175, 70));
    canvas.fillRect(rx_post, y - postH, 2, 2, canvas.color565(255, 175, 70));
  }

  // === 3. НАЛОЖЕНИЕ САЛОНА И ВОДИТЕЛЯ ===
  // Спрайт из PROGMEM с прозрачным стеклом
  for (int y = 0; y < 142; ++y) {
    int screenY = dashTopY - 44 + y + shakeY;
    if (screenY >= H) break;
    for (int x = 0; x < W; ++x) {
      int screenX = x + shakeX;
      if (screenX < 0 || screenX >= W) continue;

      uint16_t pix = pgm_read_word(&interiorSpriteData[y * W + x]);
      if (pix != TRANSPARENT_COLOR) {
        canvas.drawPixel(screenX, screenY, pix);
      }
    }
  }

  // === 4. ИНТЕРАКТИВНЫЕ ПРИБОРЫ И ЭКВАЛАЙЗЕР ===
  // Приборная панель (спидометр и тахометр)
  const int gaugeY = dashTopY + 24 + shakeY;
  const int gaugeX1 = 104 + shakeX;
  const int gaugeX2 = 138 + shakeX;

  // Стрелка спидометра (отклоняется от уровня баса/энергии)
  float spdAngle = -2.3f + energy * 2.6f;
  canvas.drawLine(gaugeX1, gaugeY,
                  gaugeX1 + (int)(cosf(spdAngle) * 9),
                  gaugeY + (int)(sinf(spdAngle) * 9),
                  canvas.color565(255, 60, 30));

  // Стрелка тахометра
  float rpmAngle = -2.1f + smoothBass * 2.4f;
  canvas.drawLine(gaugeX2, gaugeY,
                  gaugeX2 + (int)(cosf(rpmAngle) * 9),
                  gaugeY + (int)(sinf(rpmAngle) * 9),
                  canvas.color565(255, 160, 40));

  // Прыгающий эквалайзер на магнитоле
  const int eqX = 186 + shakeX;
  const int eqY = dashTopY + 18 + shakeY;
  canvas.fillRect(eqX, eqY, 42, 30, canvas.color565(16, 16, 22));
  canvas.drawRect(eqX, eqY, 42, 30, canvas.color565(55, 48, 62));

  for (int b = 0; b < 7; ++b) {
    float bVal = (b < 3) ? smoothBass : ((b < 5) ? energy : smoothTreble);
    int bh = 2 + (int)(constrain(bVal * (0.6f + 0.4f * sinf(phase * 12.0f + b * 1.5f)), 0.1f, 1.0f) * 12);
    canvas.fillRect(eqX + 3 + b * 5, eqY + 24 - bh, 4, bh, canvas.color565(255, 95, 30));
  }

  // === 5. ТЕКСТ ТРЕКА С ОБВОДКОЙ (красивая + прокрутка) ===
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "Midnight Drive";
  drawScreensaverMarqueeOutlined(text, 16, W / 2, H - 14, W - 24,
                                 canvas.color565(255, 225, 190), 2);
}
// ============================================================================
// Вспомогательная функция: вывод названия трека с 8-направленной чёрной обводкой
// ============================================================================
static void drawScreensaverTrackLabel(const char* trackTitle, const char* fallback, int yPos, uint16_t textColor) {
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : fallback;
  drawScreensaverMarqueeOutlined(text, 16, 160, yPos, 296, textColor, 2);
}

// ============================================================================
// 13. CYBERPUNK RAINY BALCONY (Ночной балкон под дождём + неоновый город)
// ============================================================================
static void drawScreensaverRainyBalcony(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float barVal[32]  = {0};
  static float peakVal[32] = {0};
  static float rainSeed    = 0.0f;
  static float lastPhase   = 0.0f;
  static float smoothBass  = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  smoothBass += (inL - smoothBass) * 0.25f;

  // Скорость дождя слегка ускоряется на динамичных фрагментах
  rainSeed += dt * (14.0f + smoothBass * 10.0f);
  if (rainSeed > 1000.0f) rainSeed -= 1000.0f;

  constexpr int W = 320;
  constexpr int H = 240;

  // 1. Ночное грозовое небо над мегаполисом
  for (int y = 0; y < 165; ++y) {
    float t = (float)y / 165.0f;
    uint8_t r = (uint8_t)(12 + t * 20);
    uint8_t g = (uint8_t)(18 + t * 26);
    uint8_t b = (uint8_t)(32 + t * 38);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // 2. Дальний и средний планы небоскрёбов с неоновыми вывесками
  struct Building { int x, y, w, h; uint16_t neon; int neonY; };
  static const Building city[] = {
    { 46, 52, 34, 120, 0x07FF,  76 },
    { 84, 34, 42, 138, 0xF81F,  54 },
    {132, 68, 30, 104, 0xFD20,  86 },
    {166, 46, 38, 126, 0x07FF,  68 },
    {210, 26, 44, 146, 0xF81F,  44 },
    {258, 58, 36, 114, 0x07FF,  82 },
    {296, 42, 24, 130, 0xFD20,  64 }
  };

  for (int i = 0; i < 7; ++i) {
    const auto& b = city[i];
    uint16_t wallCol = (i % 2 == 0) ? canvas.color565(22, 30, 48) : canvas.color565(16, 22, 38);
    canvas.fillRect(b.x, b.y, b.w, b.h, wallCol);

    // Светящиеся окна
    uint16_t winLit = canvas.color565(220, 185, 110);
    uint16_t winDim = canvas.color565(55, 85, 115);
    for (int wy = b.y + 8; wy < 155; wy += 7) {
      for (int wx = b.x + 5; wx < b.x + b.w - 6; wx += 6) {
        int hash = (i * 13 + wy * 5 + wx * 3) % 11;
        if (hash < 3) canvas.fillRect(wx, wy, 3, 4, winLit);
        else if (hash < 6) canvas.fillRect(wx, wy, 3, 4, winDim);
      }
    }

    // Неоновая вертикальная вывеска (мерцает под высокие частоты)
    float flicker = 0.75f + 0.25f * sinf(phase * 14.0f + i * 2.1f + inR * 4.0f);
    if (flicker > 0.62f) {
      canvas.fillRect(b.x + 3, b.neonY, 5, 24, b.neon);
      canvas.drawFastVLine(b.x + 5, b.neonY + 2, 20, 0xFFFF);
    }
  }

  // 3. Косые струи дождя на фоне города
  uint16_t rainCol = canvas.color565(125, 165, 205);
  for (int i = 0; i < 42; ++i) {
    int rx = (i * 37 + (int)(rainSeed * 3.2f)) % (W + 40) - 20;
    int ry = (i * 53 + (int)(rainSeed * 9.5f)) % 175;
    canvas.drawLine(rx, ry, rx - 4, ry + 11, rainCol);
  }

  // 4. Передний план: козырёк, левая стена с дверью и перила балкона
  uint16_t concreteDark = canvas.color565(24, 28, 38);
  uint16_t concreteMid  = canvas.color565(38, 44, 58);

  // Козырёк сверху и левая стена с тёплым светом из комнаты
  canvas.fillRect(0, 0, W, 16, concreteDark);
  canvas.fillRect(0, 16, 44, H - 16, concreteMid);
  canvas.fillRect(4, 28, 28, 155, canvas.color565(65, 48, 36)); // Проём двери
  canvas.fillRect(7, 32, 22, 72, canvas.color565(145, 95, 55)); // Тёплое окно двери

  // Горизонтальные перила балкона (переходят в перспективу справа)
  const int railY = 148;
  canvas.fillRect(44, railY, 176, 6, concreteDark);
  canvas.drawFastHLine(44, railY, 176, canvas.color565(90, 115, 145)); // Мокрый блик сверху
  for (int x = 52; x <= 216; x += 14) {
    canvas.fillRect(x, railY + 6, 3, 46, concreteDark);
  }
  // Уходящая вправо секция перил
  for (int k = 0; k < 6; ++k) {
    canvas.drawLine(220, railY + k, 320, railY + 26 + k, concreteDark);
  }
  canvas.drawLine(220, railY, 320, railY + 26, canvas.color565(90, 115, 145));
  for (int i = 1; i <= 6; ++i) {
    int px = 220 + i * 16;
    int py = railY + (i * 26) / 6;
    canvas.fillRect(px, py + 5, 3, 48, concreteDark);
  }

  // Маленькие брызги капель на перилах
  for (int s = 0; s < 5; ++s) {
    int sx = 55 + ((s * 61 + (int)(rainSeed * 7.0f)) % 240);
    int sy = (sx < 220) ? railY - 2 : railY + ((sx - 220) * 26) / 100 - 2;
    if (((int)(rainSeed + s) % 3) == 0) {
      canvas.drawPixel(sx - 2, sy - 1, 0xFFFF);
      canvas.drawPixel(sx + 2, sy - 2, rainCol);
    }
  }

  // 5. На перилах: горшок с растением, дымящаяся кружка и сигарета в пепельнице
  // Горшок слева
  canvas.fillRect(62, railY - 11, 14, 11, canvas.color565(135, 68, 48));
  canvas.fillCircle(66, railY - 15, 4, canvas.color565(45, 115, 68));
  canvas.fillCircle(72, railY - 16, 4, canvas.color565(58, 135, 78));

  // Кружка кофе
  const int mugX = 112;
  canvas.fillRect(mugX, railY - 12, 12, 12, canvas.color565(225, 220, 210));
  canvas.drawRect(mugX + 12, railY - 10, 3, 7, canvas.color565(195, 190, 180));
  // Пар над кружкой
  for (int p = 0; p < 3; ++p) {
    int py = railY - 16 - p * 5 - ((int)(phase * 12.0f) % 4);
    int px = mugX + 4 + (int)(sinf(phase * 6.0f + p * 1.4f) * 2.5f);
    canvas.drawPixel(px, py, canvas.color565(190, 210, 225));
  }

  // Пепельница и сигарета с тонкой струйкой дыма
  const int ashX = 142;
  canvas.fillRect(ashX, railY - 4, 16, 4, canvas.color565(130, 140, 155));
  canvas.drawLine(ashX + 10, railY - 4, ashX + 18, railY - 9, canvas.color565(235, 235, 230));
  canvas.drawPixel(ashX + 18, railY - 9, canvas.color565(255, 85, 25)); // Огонёк
  for (int p = 0; p < 4; ++p) {
    int sy = railY - 12 - p * 5;
    int sx = ashX + 18 + (int)(sinf(phase * 7.5f + p * 1.3f) * 3.0f);
    canvas.drawPixel(sx, sy, canvas.color565(175, 195, 215));
  }

  // 6. Неоновый 32-полосный эквалайзер внизу (от бирюзового к малиновому)
  constexpr int COLS = 32;
  constexpr int ROWS = 10;
  constexpr int cellW = 7;
  constexpr int cellH = 3;
  constexpr int gapX  = 2;
  constexpr int gapY  = 1;
  constexpr int startX = (W - (COLS * cellW + (COLS - 1) * gapX)) / 2;
  constexpr int baseY  = 210;

  for (int c = 0; c < COLS; ++c) {
    float norm = (float)c / (float)(COLS - 1);
    float lvl = (c < COLS / 2) ? inL : inR;
    float wave = 0.5f + 0.3f * sinf(phase * 5.2f + c * 0.45f) + 0.2f * cosf(phase * 8.4f - c * 0.7f);
    float target = constrain(lvl * (1.0f - 0.3f * norm) * (0.35f + wave * 0.95f), 0.05f, 1.0f);

    if (target > barVal[c]) barVal[c] += (target - barVal[c]) * 0.65f;
    else {
      barVal[c] -= dt * 1.4f;
      if (barVal[c] < target) barVal[c] = target;
    }
    if (barVal[c] >= peakVal[c]) peakVal[c] = barVal[c];
    else {
      peakVal[c] -= dt * 0.45f;
      if (peakVal[c] < barVal[c]) peakVal[c] = barVal[c];
    }

    int active = constrain((int)(barVal[c] * ROWS + 0.5f), 1, ROWS);
    int peak   = constrain((int)(peakVal[c] * ROWS), 0, ROWS - 1);
    int x = startX + c * (cellW + gapX);

    for (int r = 0; r < ROWS; ++r) {
      int y = baseY - r * (cellH + gapY);
      if (r < active) {
        float hr = (float)r / (float)(ROWS - 1);
        uint16_t col = canvas.color565(
          (uint8_t)(40 + hr * 215),
          (uint8_t)(245 - hr * 185),
          (uint8_t)(255)
        );
        canvas.fillRect(x, y, cellW, cellH, col);
      } else if (r == peak && peak > 1) {
        canvas.fillRect(x, y, cellW, 2, 0xF81F);
      }
    }
  }

  // 7. Название трека внизу
  drawScreensaverTrackLabel(trackTitle, "Midnight Rain", H - 14, 0xFFFF);
}

// ============================================================================
// 14. BOOMBOX ROOM (Ретро-бумбокс 80-х у окна с жалюзи + вращающиеся кассеты)
// ============================================================================
static void drawScreensaverBoomboxRoom(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float reelAngle  = 0.0f;
  static float lastPhase  = 0.0f;
  static float smoothBass = 0.0f;
  static float smoothMid  = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  smoothBass += (inL - smoothBass) * 0.30f;
  smoothMid  += (((inL + inR) * 0.5f) - smoothMid) * 0.25f;

  // Вращение бобин в кассетной деке
  reelAngle += dt * 3.8f;
  if (reelAngle > 6.28318f) reelAngle -= 6.28318f;

  constexpr int W = 320;
  constexpr int H = 240;

  // 1. Тёмная стена комнаты и деревянный стол снизу
  canvas.fillScreen(canvas.color565(34, 28, 44));
  canvas.fillRect(0, 186, W, H - 186, canvas.color565(88, 52, 34));
  canvas.drawFastHLine(0, 186, W, canvas.color565(130, 82, 54));

  // 2. Окно с закатным городом и горизонтальными жалюзи
  constexpr int winX = 56, winY = 6, winW = 208, winH = 142;
  canvas.fillRect(winX - 6, winY - 4, winW + 12, winH + 10, canvas.color565(56, 40, 48)); // Рама

  // Закатное небо в окне
  for (int y = 0; y < winH; ++y) {
    float t = (float)y / (float)winH;
    uint8_t r = (uint8_t)(65 + t * 185);
    uint8_t g = (uint8_t)(42 + t * 75);
    uint8_t b = (uint8_t)(115 - t * 40);
    canvas.drawFastHLine(winX, winY + y, winW, canvas.color565(r, g, b));
  }

  // Силуэты небоскрёбов за окном
  static const int bldX[] = {68, 96, 128, 174, 206, 234};
  static const int bldH[] = {76, 58, 44, 64, 82, 52};
  for (int i = 0; i < 6; ++i) {
    int bx = bldX[i];
    int bh = bldH[i];
    int by = winY + winH - bh;
    canvas.fillRect(bx, by, 22, bh, canvas.color565(38, 26, 52));
    for (int wy = by + 6; wy < winY + winH - 12; wy += 6) {
      for (int wx = bx + 4; wx < bx + 18; wx += 5) {
        if (((i + wy + wx) % 3) == 0) {
          canvas.drawPixel(wx, wy, canvas.color565(255, 200, 110));
        }
      }
    }
  }

  // Верхние жалюзи в окне
  for (int by = winY + 4; by < winY + 46; by += 5) {
    canvas.fillRect(winX, by, winW, 3, canvas.color565(74, 58, 76));
    canvas.drawFastHLine(winX, by, winW, canvas.color565(115, 95, 118));
  }

  // Боковые полочные колонки слева и справа
  for (int side = 0; side < 2; ++side) {
    int sx = (side == 0) ? 4 : 284;
    canvas.fillRect(sx, 102, 32, 86, canvas.color565(64, 42, 34));
    canvas.drawRect(sx, 102, 32, 86, canvas.color565(105, 70, 54));
    canvas.fillCircle(sx + 16, 124, 7, canvas.color565(24, 24, 28));
    canvas.fillCircle(sx + 16, 158, 11 + (int)(smoothBass * 2.0f), canvas.color565(24, 24, 28));
    canvas.drawCircle(sx + 16, 158, 11 + (int)(smoothBass * 2.0f), canvas.color565(140, 145, 155));
  }

  // 3. Корпус классического серебристого бумбокса по центру
  constexpr int bx = 64, by = 110, bw = 192, bh = 82;
  uint16_t bodyLight = canvas.color565(198, 204, 214);
  uint16_t bodyMid   = canvas.color565(152, 160, 172);
  uint16_t bodyDark  = canvas.color565(68, 74, 86);

  // Ручка для переноски
  canvas.fillRect(bx + 12, by - 16, 6, 16, bodyDark);
  canvas.fillRect(bx + bw - 18, by - 16, 6, 16, bodyDark);
  canvas.fillRect(bx + 12, by - 18, bw - 24, 5, bodyLight);

  // Основной корпус
  canvas.fillRoundRect(bx, by, bw, bh, 4, bodyLight);
  canvas.drawRoundRect(bx, by, bw, bh, 4, bodyDark);
  canvas.fillRect(bx + 4, by + 26, bw - 8, bh - 32, bodyMid);

  // Верхняя панель: цифровой экран трека + шкала радио FM/AM
  canvas.fillRect(bx + 26, by + 6, 76, 14, canvas.color565(24, 48, 56));
  canvas.drawRect(bx + 26, by + 6, 76, 14, bodyDark);

  // Бегущая строка названия трека на дисплее магнитолы (красивая + прокрутка)
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "Midnight FM";
  canvas.setClipRect(bx + 28, by + 7, 72, 12);
  drawScreensaverMarquee(text, 12, bx + 64, by + 13, 70,
                         canvas.color565(120, 245, 225), 0x0000);
  canvas.clearClipRect();

  // Шкала тюнера справа от дисплея
  canvas.fillRect(bx + 106, by + 6, 60, 14, canvas.color565(28, 32, 40));
  canvas.drawFastHLine(bx + 110, by + 13, 52, canvas.color565(160, 170, 180));
  int tunerNeedle = bx + 115 + (int)((0.5f + 0.4f * sinf(phase * 0.4f)) * 42.0f);
  canvas.drawFastVLine(tunerNeedle, by + 7, 12, canvas.color565(255, 70, 45));

  // 4. Левый и правый динамики бумбокса (пульсируют на басах)
  int wooferPulse = (int)(smoothBass * 3.0f);
  for (int d = 0; d < 2; ++d) {
    int cx = (d == 0) ? (bx + 28) : (bx + bw - 28);
    int cy = by + 54;
    canvas.fillCircle(cx, cy, 21, canvas.color565(32, 36, 44));
    canvas.drawCircle(cx, cy, 21, canvas.color565(225, 230, 240));
    canvas.drawCircle(cx, cy, 16 + wooferPulse, canvas.color565(95, 105, 120));
    canvas.fillCircle(cx, cy, 7 + wooferPulse / 2, canvas.color565(64, 70, 82));
    canvas.drawPixel(cx - 2, cy - 2, 0xFFFF); // Блик на колпачке
  }

  // 5. Центральный LED-эквалайзер над кассетой (зелёно-жёлто-красный)
  const int eqX = bx + 66;
  const int eqY = by + 29;
  canvas.fillRect(eqX, eqY, 60, 15, canvas.color565(18, 22, 26));
  for (int b = 0; b < 12; ++b) {
    float wave = 0.5f + 0.5f * sinf(phase * 9.5f + b * 0.8f);
    int bars = 1 + (int)(constrain(smoothMid * (0.45f + wave * 0.85f), 0.05f, 1.0f) * 6.0f);
    for (int seg = 0; seg < bars; ++seg) {
      uint16_t ledCol = (seg < 4) ? canvas.color565(60, 235, 95)
                      : (seg < 5) ? canvas.color565(255, 210, 40)
                                  : canvas.color565(255, 65, 45);
      canvas.fillRect(eqX + 2 + b * 5, eqY + 12 - seg * 2, 3, 1, ledCol);
    }
  }

  // 6. Двухкассетная дека с вращающимися бобинами
  for (int deck = 0; deck < 2; ++deck) {
    int dx = bx + 56 + deck * 41;
    int dy = by + 47;
    canvas.fillRect(dx, dy, 39, 24, canvas.color565(48, 52, 62));
    canvas.drawRect(dx, dy, 39, 24, bodyLight);
    // Окошко кассеты
    canvas.fillRect(dx + 4, dy + 4, 31, 14, canvas.color565(24, 22, 26));

    // Левая и правая бобины с вращающимися зубцами
    for (int r = 0; r < 2; ++r) {
      int rx = dx + 11 + r * 17;
      int ry = dy + 11;
      canvas.drawCircle(rx, ry, 5, canvas.color565(215, 215, 220));
      float ang = reelAngle + (deck * 1.1f) + (r * 0.7f);
      for (int tooth = 0; tooth < 3; ++tooth) {
        float a = ang + tooth * 2.094f;
        canvas.drawLine(rx, ry, rx + (int)(cosf(a) * 4.0f), ry + (int)(sinf(a) * 4.0f), 0xFFFF);
      }
    }
  }

  // Две кассеты, лежащие на столе справа
  for (int c = 0; c < 2; ++c) {
    int cx = 194 + c * 52;
    int cy = 198 + c * 4;
    canvas.fillRect(cx, cy, 42, 18, canvas.color565(42, 46, 56));
    canvas.drawRect(cx, cy, 42, 18, canvas.color565(120, 128, 142));
    canvas.fillRect(cx + 4, cy + 3, 34, 5, (c == 0) ? canvas.color565(225, 115, 45) : canvas.color565(55, 185, 215));
    canvas.fillCircle(cx + 13, cy + 11, 3, 0xFFFF);
    canvas.fillCircle(cx + 29, cy + 11, 3, 0xFFFF);
  }
}

// ============================================================================
// 15. PIXEL CAMPFIRE (Ночной костёр у озера с искрами, палаткой и пикапом)
// ============================================================================
static void drawScreensaverPixelCampfire(
    float phase,
    float levelL,
    float levelR,
    const char* trackTitle = "") {

  static float barVal[28]  = {0};
  static float lastPhase   = 0.0f;
  static float smoothBass  = 0.0f;
  static float fireTime    = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  smoothBass += (inL - smoothBass) * 0.28f;
  fireTime += dt * (7.5f + smoothBass * 6.0f);

  constexpr int W = 320;
  constexpr int H = 240;
  constexpr int lakeTopY = 152;

  // 1. Глубокое звёздное ночное небо
  for (int y = 0; y < 115; ++y) {
    float t = (float)y / 115.0f;
    uint8_t r = (uint8_t)(10 + t * 14);
    uint8_t g = (uint8_t)(16 + t * 24);
    uint8_t b = (uint8_t)(34 + t * 38);
    canvas.drawFastHLine(0, y, W, canvas.color565(r, g, b));
  }

  // Мерцающие звёзды и полумесяц
  for (int s = 0; s < 28; ++s) {
    int sx = (s * 47 + 19) % W;
    int sy = (s * 29 + 11) % 88;
    float twinkle = sinf(phase * 4.5f + s * 1.7f);
    if (twinkle > -0.3f) {
      canvas.drawPixel(sx, sy, (twinkle > 0.5f) ? 0xFFFF : canvas.color565(150, 175, 210));
    }
  }
  canvas.fillCircle(244, 34, 11, canvas.color565(245, 235, 195));
  canvas.fillCircle(239, 31, 10, canvas.color565(14, 22, 44));

  // 2. Дальний берег и тёмные силуэты елей
  canvas.fillRect(0, 96, W, 22, canvas.color565(18, 30, 42));
  static const int treeX[] = {12, 34, 58, 86, 114, 198, 226, 256, 284, 308};
  static const int treeH[] = {68, 54, 74, 48, 40, 44, 62, 76, 56, 70};
  uint16_t pineDark = canvas.color565(14, 26, 30);
  uint16_t pineMid  = canvas.color565(22, 42, 44);

  for (int i = 0; i < 10; ++i) {
    int tx = treeX[i];
    int th = treeH[i];
    int base = 118;
    for (int tier = 0; tier < 4; ++tier) {
      int tyTop = base - th + tier * (th / 5);
      int tyBot = tyTop + (th / 2);
      int halfW = 6 + tier * 4;
      canvas.fillTriangle(tx, tyTop, tx - halfW, tyBot, tx + halfW, tyBot, (i % 2 == 0) ? pineDark : pineMid);
    }
  }

  // 3. Поляна с костром, палаткой и ретро-пикапом
  canvas.fillRect(0, 114, W, lakeTopY - 114, canvas.color565(24, 38, 34));

  // Тёплое световое пятно на земле от костра
  int glowR = 36 + (int)(smoothBass * 8.0f);
  canvas.fillEllipse(160, 138, glowR, 11, canvas.color565(78, 46, 26));

  // Палатка слева (подсвечена тёплым светом со стороны костра)
  canvas.fillTriangle(68, 106, 40, 136, 92, 136, canvas.color565(145, 108, 62));
  canvas.fillTriangle(68, 106, 92, 136, 108, 132, canvas.color565(185, 138, 74));
  canvas.fillTriangle(68, 116, 60, 136, 76, 136, canvas.color565(32, 24, 22)); // Вход

  // Ретро-пикап справа с тёплыми фарами
  const int px = 216, py = 112;
  canvas.fillRect(px + 18, py, 34, 12, canvas.color565(155, 112, 68));      // Кабина
  canvas.fillRect(px + 22, py + 2, 16, 7, canvas.color565(45, 65, 85));      // Лобовое стекло
  canvas.fillRect(px, py + 11, 74, 13, canvas.color565(175, 125, 72));         // Кузов и капот
  canvas.fillRect(px + 2, py + 14, 14, 6, canvas.color565(210, 215, 220));      // Решётка радиатора
  canvas.fillRect(px + 1, py + 15, 4, 4, canvas.color565(255, 235, 150));      // Фара
  canvas.fillCircle(px + 18, py + 25, 6, canvas.color565(20, 22, 26));         // Переднее колесо
  canvas.fillCircle(px + 58, py + 25, 6, canvas.color565(20, 22, 26));         // Заднее колесо

  // 4. Костёр по центру: брёвна, многослойное пламя и летящие вверх искры
  const int fx = 160, fy = 136;
  canvas.drawLine(fx - 14, fy + 3, fx + 12, fy - 2, canvas.color565(82, 44, 26));
  canvas.drawLine(fx - 12, fy - 2, fx + 14, fy + 3, canvas.color565(64, 34, 20));

  int flameH = 22 + (int)(smoothBass * 12.0f + sinf(fireTime * 2.2f) * 3.0f);
  int sway   = (int)(sinf(fireTime * 1.7f) * 3.0f);
  canvas.fillTriangle(fx - 11, fy, fx + 11, fy, fx + sway, fy - flameH, canvas.color565(245, 85, 25));
  canvas.fillTriangle(fx - 7, fy, fx + 7, fy, fx - sway / 2, fy - (flameH * 3) / 4, canvas.color565(255, 175, 40));
  canvas.fillTriangle(fx - 4, fy, fx + 4, fy, fx, fy - flameH / 2, canvas.color565(255, 245, 185));

  // Летящие вверх искры
  for (int sp = 0; sp < 10; ++sp) {
    float life = fmodf(fireTime * 0.22f + sp * 0.13f, 1.0f);
    int sy = fy - 12 - (int)(life * 68.0f);
    int sx = fx + (int)(sinf(fireTime * 1.5f + sp * 2.3f) * (6.0f + life * 10.0f));
    uint16_t spCol = (life < 0.5f) ? canvas.color565(255, 215, 75) : canvas.color565(245, 95, 35);
    canvas.drawPixel(sx, sy, spCol);
  }

  // 5. Озеро внизу с колышущимся отражением огня и луны
  canvas.fillRect(0, lakeTopY, W, H - lakeTopY, canvas.color565(14, 26, 44));
  for (int ry = 0; ry < 44; ry += 3) {
    int y = lakeTopY + 4 + ry;
    int waveX = (int)(sinf(phase * 5.0f + ry * 0.4f) * 4.0f);
    int refW = max(3, 18 - ry / 3);
    uint16_t refCol = (ry < 18) ? canvas.color565(245, 135, 45) : canvas.color565(165, 65, 30);
    canvas.drawFastHLine(fx - refW / 2 + waveX, y, refW, refCol);

    // Отражение луны справа
    if (ry < 26) {
      canvas.drawFastHLine(240 + waveX, y, 8 - ry / 5, canvas.color565(135, 145, 165));
    }
  }

  // 6. Янтарный 28-полосный эквалайзер у нижнего края
  constexpr int COLS = 28;
  constexpr int ROWS = 8;
  constexpr int cellW = 7;
  constexpr int cellH = 2;
  constexpr int gapX  = 2;
  constexpr int gapY  = 1;
  constexpr int startX = (W - (COLS * cellW + (COLS - 1) * gapX)) / 2;
  constexpr int baseY  = 212;

  for (int c = 0; c < COLS; ++c) {
    float distCenter = fabsf((float)c - (COLS - 1) * 0.5f) / ((COLS - 1) * 0.5f);
    float lvl = (c < COLS / 2) ? inL : inR;
    float wave = 0.5f + 0.5f * sinf(phase * 6.0f + c * 0.55f);
    float target = constrain(lvl * (1.1f - 0.55f * distCenter) * (0.4f + wave * 0.85f), 0.05f, 1.0f);

    if (target > barVal[c]) barVal[c] += (target - barVal[c]) * 0.65f;
    else {
      barVal[c] -= dt * 1.35f;
      if (barVal[c] < target) barVal[c] = target;
    }

    int active = constrain((int)(barVal[c] * ROWS + 0.5f), 1, ROWS);
    int x = startX + c * (cellW + gapX);
    for (int r = 0; r < active; ++r) {
      int y = baseY - r * (cellH + gapY);
      uint16_t col = (r > 5) ? canvas.color565(255, 225, 110) : canvas.color565(255, 145, 42);
      canvas.fillRect(x, y, cellW, cellH, col);
    }
  }

  // 7. Название трека внизу
  drawScreensaverTrackLabel(trackTitle, "Campfire Night", H - 14, 0xFFFF);
}
