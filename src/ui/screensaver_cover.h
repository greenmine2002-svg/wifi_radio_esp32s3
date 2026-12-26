// ============================================================================
// 7. ПОЛНОЭКРАННАЯ ОБЛОЖКА + БОКОВЫЕ ИНДИКАТОРЫ + ОДНОСТРОЧНЫЙ ТРЕК ПОВЕРХ
// ============================================================================
static LGFX_Sprite screensaverCoverSprite(&canvas);
static bool hasValidCoverArt = false;
static bool screensaverCoverDirty = true;
constexpr int kCoverSize = 232; // Максимальный квадрат для 320x240 (y = 4..236)

static inline void invalidateScreensaverCover() {
  screensaverCoverDirty = true;
}

// Вызывать ОДИН РАЗ при получении новой обложки (из iTunes или локального файла).
static bool updateScreensaverCoverFromJpg(const uint8_t* jpgData, size_t jpgLen) {
  screensaverCoverDirty = true;
  if (!jpgData || jpgLen == 0) {
    hasValidCoverArt = false;
    return false;
  }
  if (screensaverCoverSprite.width() == 0) {
    screensaverCoverSprite.setPsram(true);
    screensaverCoverSprite.setColorDepth(16);
    if (!screensaverCoverSprite.createSprite(kCoverSize, kCoverSize)) {
      hasValidCoverArt = false;
      return false;
    }
  }

  uint16_t srcWidth = 0, srcHeight = 0;
  float scale = 1.0f;
  if (parseJpgDimensions(jpgData, jpgLen, srcWidth, srcHeight) && srcWidth > 0 && srcHeight > 0) {
    scale = min((float)kCoverSize / srcWidth, (float)kCoverSize / srcHeight);
  }
  screensaverCoverSprite.fillSprite(0x0842);
  if (scale > 1.0f && srcWidth > 0 && srcHeight > 0 && srcWidth <= 512 && srcHeight <= 512) {
    // LovyanGFX drawJpg не умеет увеличивать (scale > 1.0f), из-за чего мелкие обложки
    // аудиокниг (например, 150x210 с knigavuhe.org) не декодировались в 232x232.
    // Декодируем 1:1 во временный PSRAM-спрайт и плавно масштабируем в kCoverSize.
    LGFX_Sprite tmp(&canvas);
    tmp.setPsram(true);
    tmp.setColorDepth(16);
    if (tmp.createSprite(srcWidth, srcHeight)) {
      tmp.fillSprite(0x0842);
      if (tmp.drawJpg(jpgData, jpgLen, 0, 0, srcWidth, srcHeight, 0, 0, 1.0f)) {
        tmp.pushRotateZoom(&screensaverCoverSprite,
                           kCoverSize * 0.5f, kCoverSize * 0.5f,
                           0.0f, scale, scale);
        hasValidCoverArt = true;
      } else {
        hasValidCoverArt = false;
      }
      tmp.deleteSprite();
      return hasValidCoverArt;
    }
    scale = 1.0f;
  }
  int offsetX = 0, offsetY = 0;
  if (srcWidth > 0 && srcHeight > 0) {
    offsetX = (kCoverSize - (int)roundf(srcWidth * scale)) / 2;
    offsetY = (kCoverSize - (int)roundf(srcHeight * scale)) / 2;
  }
  hasValidCoverArt = screensaverCoverSprite.drawJpg(
    jpgData, jpgLen, offsetX, offsetY, kCoverSize, kCoverSize, 0, 0, scale);
  return hasValidCoverArt;
}

// Прямое затемнение прямоугольника в буфере canvas (RGB565 big-endian) до ~25% яркости — в ~100 раз быстрее readPixel/drawPixel
static inline void dimCanvasRectFast(int x0, int y0, int w, int h) {
  uint16_t* buf = static_cast<uint16_t*>(canvas.getBuffer());
  if (!buf) return;
  const int cw = canvas.width();
  const int ch = canvas.height();
  const int x1 = min(cw, x0 + w);
  const int y1 = min(ch, y0 + h);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  for (int y = y0; y < y1; ++y) {
    uint16_t* row = buf + y * cw;
    for (int x = x0; x < x1; ++x) {
      uint16_t c = __builtin_bswap16(row[x]);
      c = (uint16_t)((c >> 2) & 0x39E7U);
      row[x] = __builtin_bswap16(c);
    }
  }
}

// Отрисовка названия трека поверх обложки: обрезка по границам обложки
// (не выходит за обложку). Если текст шире обложки — прокрутка по кругу:
// справа налево до полного ухода, затем снова появляется справа.
// Возвращает true, если область текста была перерисована (нужно обновить на TFT).
static bool drawCoverTrackOverlay(const char* trackTitle, bool forceRedraw = true) {
  constexpr int textY = 218;
  constexpr int coverX = (320 - kCoverSize) / 2;   // 44
  constexpr int coverW = kCoverSize;               // 232
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "No Track Info";
  const String clean = sanitizeForTft(text);
  if (clean.length() == 0) return false;

  setRussianFont(16);
  const int textW = canvas.textWidth(clean);
  const int maxW = coverW - 16;                     // 8px отступы внутри обложки

  static String lastRenderedText;
  const bool needsScroll = (textW > maxW);
  if (!forceRedraw && !needsScroll && clean == lastRenderedText) {
    return false; // Короткий статичный текст не изменился — не тратим CPU и SPI!
  }
  lastRenderedText = clean;

  // Клиппинг строго по обложке — текст не выходит за её границы.
  const int clipTop = textY - 12;
  const int clipH = 26;
  const int barTop = max(4, textY - 11);
  const int barBot = min(235, textY + 11);

  // При частичной перерисовке восстанавливаем только нижнюю полосу обложки (26 строк вместо 232!)
  if (!forceRedraw) {
    canvas.setClipRect(coverX, clipTop, coverW, clipH);
    if (hasValidCoverArt && screensaverCoverSprite.width() > 0) {
      screensaverCoverSprite.pushSprite(coverX, 4);
    } else if (brandLogoBigSprite.width() > 0) {
      brandLogoBigSprite.pushSprite(&canvas, coverX, 4);
    } else {
      canvas.fillRect(coverX, clipTop, coverW, clipH, 0x0842);
    }
    canvas.clearClipRect();
  }

  // Быстрое прямое затемнение подложки в PSRAM-буфере (вместо 5336 вызовов readPixel/drawPixel)
  dimCanvasRectFast(coverX, barTop, coverW, barBot - barTop + 1);

  canvas.setClipRect(coverX, clipTop, coverW, clipH);
  canvas.setTextDatum(lgfx::middle_left);

  auto drawOutlinedCoverText = [&](const String& s, int x) {
    canvas.setTextColor(0x0000);
    canvas.drawString(s, x - 1, textY);
    canvas.drawString(s, x + 1, textY);
    canvas.drawString(s, x, textY - 1);
    canvas.drawString(s, x, textY + 1);
    canvas.setTextColor(0xFFFF);
    canvas.drawString(s, x, textY);
  };

  if (!needsScroll) {
    // Короткий текст — статично по центру обложки.
    int x = coverX + (coverW - textW) / 2;
    drawOutlinedCoverText(clean, x);
  } else {
    // Длинный текст — циклическая прокрутка справа налево, потом заново справа.
    static int loopOffset = 0;
    static unsigned long loopLastMs = 0;
    static String loopLastText;

    unsigned long nowMs = millis();
    if (loopLastText != clean) {
      // Текст сменился — начинаем с появления справа.
      loopLastText = clean;
      loopOffset = 0;
      loopLastMs = nowMs;
    }
    if (loopLastMs == 0) loopLastMs = nowMs;
    unsigned long dtMs = nowMs - loopLastMs;
    if (dtMs > 200UL) dtMs = 200UL;               // защита от больших пауз
    loopLastMs = nowMs;

    // Скорость ~45 px/с (1 px за ~22 мс)
    constexpr float kSpeedPxPerMs = 0.045f;
    loopOffset += (int)(dtMs * kSpeedPxPerMs);
    // Полный цикл: текст полностью прошёл слева + зазор до нового появления справа.
    const int gapPx = 32;
    const int cycle = coverW + textW + gapPx;
    if (loopOffset >= cycle) loopOffset -= cycle;

    // x — левый край строки: стартует за правым краем обложки (coverX+coverW),
    // уходит влево на (coverW + textW + gapPx).
    int x = coverX + coverW - loopOffset;
    drawOutlinedCoverText(clean, x);
  }

  canvas.clearClipRect();
  canvas.setTextDatum(lgfx::top_left);
  return true;
}

static void drawScreensaverCoverArt(float phase, float levelL, float levelR, const char* trackTitle, bool pushIncremental = false) {
  static float peakL = 0.0f, peakR = 0.0f;
  static uint8_t holdL = 0, holdR = 0;
  static float lastPhase = 0.0f;
  static bool lastCoverValid = false;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  const float mono = (inL + inR) * 0.5f;

  if (inL <= 0.001f) { peakL = 0.0f; holdL = 0; }
  if (inR <= 0.001f) { peakR = 0.0f; holdR = 0; }

  // Физика удержания пиков
  if (inL >= peakL) { peakL = inL; holdL = 10; }
  else if (holdL > 0) { --holdL; }
  else { peakL = max(inL, peakL - dt * 0.85f); }

  if (inR >= peakR) { peakR = inR; holdR = 10; }
  else if (holdR > 0) { --holdR; }
  else { peakR = max(inR, peakR - dt * 0.85f); }

  constexpr int coverX = (320 - kCoverSize) / 2; // 44
  constexpr int coverY = (240 - kCoverSize) / 2; // 4

  const bool curCoverValid = (hasValidCoverArt && screensaverCoverSprite.width() > 0) ||
                             (hasCoverArt && coverSprite.width() > 0 && coverSprite.height() > 0);
  if (curCoverValid != lastCoverValid) {
    lastCoverValid = curCoverValid;
    screensaverCoverDirty = true;
  }

  const bool fullRedraw = !pushIncremental || screensaverCoverDirty;
  if (fullRedraw) {
    // 1. Тёмный фон экрана
    canvas.fillScreen(0x0000);

    // 2. Центральная обложка на всю высоту экрана (x = 44..276, y = 4..236)
    if (hasValidCoverArt && screensaverCoverSprite.width() > 0) {
      screensaverCoverSprite.pushSprite(coverX, coverY);
    } else if (hasCoverArt && coverSprite.width() > 0 && coverSprite.height() > 0) {
      canvas.fillRect(coverX, coverY, kCoverSize, kCoverSize, 0x0842);
      const float sx = (float)kCoverSize / (float)coverSprite.width();
      const float sy = (float)kCoverSize / (float)coverSprite.height();
      coverSprite.pushRotateZoom(&canvas,
                                 coverX + kCoverSize * 0.5f, coverY + kCoverSize * 0.5f,
                                 0.0f, sx, sy);
    } else if (brandLogoBigSprite.width() > 0) {
      // Фирменный логотип «Радио Wiнегрет» вместо заглушки
      brandLogoBigSprite.pushSprite(&canvas, coverX, coverY);
    } else {
      // Заглушка-винил, если логотип не поместился в PSRAM
      canvas.fillRect(coverX, coverY, kCoverSize, kCoverSize, 0x0842);
      const int cx = 160;
      const int cy = 120;
      canvas.fillCircle(cx, cy, 86, 0x0821);
      canvas.drawCircle(cx, cy, 86, 0x059F);
      canvas.drawCircle(cx, cy, 62, 0xB81F);
      canvas.fillCircle(cx, cy, 26, 0x1947);
      canvas.drawCircle(cx, cy, 26, 0xFD20);
      canvas.fillCircle(cx, cy, 5, 0x07FF);
    }

    // Неоновая рамка вокруг обложки
    const uint16_t borderCol = (mono > 0.45f) ? 0x07FF : 0x059F;
    canvas.drawRoundRect(coverX - 2, coverY - 2, kCoverSize + 4, kCoverSize + 4, 6, 0x1125);
    canvas.drawRoundRect(coverX - 1, coverY - 1, kCoverSize + 2, kCoverSize + 2, 5, borderCol);
  }

  // 3. Боковые вертикальные индикаторы уровня сигнала (во всю высоту экрана)
  auto drawSideBar = [&](int boxX, float level, float peak) {
    constexpr int boxY = 4;
    constexpr int boxW = 36;
    constexpr int boxH = 232;
    constexpr int kSegs = 15;
    constexpr int segW = 28;
    constexpr int segH = 11;
    constexpr int segGap = 4;
    constexpr int segTopY = boxY + 1;

    canvas.fillRoundRect(boxX, boxY, boxW, boxH, 5, 0x0821);
    canvas.drawRoundRect(boxX, boxY, boxW, boxH, 5, 0x2967);

    constexpr float vuGate = 0.08f;
    const float effectiveLevel = (level <= vuGate) ? 0.0f
      : constrain((level - vuGate) / (1.0f - vuGate), 0.0f, 1.0f);
    const float effectivePeak = (peak <= vuGate) ? 0.0f
      : constrain((peak - vuGate) / (1.0f - vuGate), 0.0f, 1.0f);
    const int activeSegs = (effectiveLevel <= 0.001f) ? 0
      : constrain((int)ceilf(effectiveLevel * kSegs), 1, kSegs);
    const int peakSeg = (effectivePeak <= 0.001f) ? 0
      : constrain((int)ceilf(effectivePeak * kSegs), 1, kSegs);
    const int segX = boxX + (boxW - segW) / 2;

    for (int s = 0; s < kSegs; ++s) {
      const int sy = segTopY + (kSegs - 1 - s) * (segH + segGap);
      uint16_t onCol = 0x0C42;
      uint16_t offCol = 0x0841;
      if (s >= 12) { onCol = 0x9081; }
      else if (s >= 9) { onCol = 0x8BE0; }

      const bool isLit = (s < activeSegs) || (s == peakSeg - 1 && peakSeg > 0);
      canvas.fillRect(segX, sy, segW, segH, isLit ? onCol : offCol);
    }
  };

  drawSideBar(4, inL, peakL);
  drawSideBar(280, inR, peakR);

  // 4. Плашка с названием трека поверх нижней части обложки
  const bool textRedrawn = drawCoverTrackOverlay(trackTitle, fullRedraw);

  if (pushIncremental) {
    if (fullRedraw) {
      screensaverCoverDirty = false;
      canvas.pushSprite(0, 0);
    } else {
      // Отправляем по SPI ТОЛЬКО левый VU, правый VU и (если обновилась) полосу текста!
      tft.setClipRect(4, 4, 36, 232);
      canvas.pushSprite(0, 0);
      tft.setClipRect(280, 4, 36, 232);
      canvas.pushSprite(0, 0);
      if (textRedrawn) {
        tft.setClipRect(coverX, 206, kCoverSize, 26);
        canvas.pushSprite(0, 0);
      }
      tft.clearClipRect();
    }
  } else {
    screensaverCoverDirty = false;
  }
}

typedef bool (*CoverSampleFn)(float u, float v, uint16_t* outColor565);

static uint16_t fallbackFullCoverPixel(float u, float v, float phase, float bass) {
  float cx = u - 0.5f;
  float cy = v - 0.5f;
  float r = sqrtf(cx * cx + cy * cy);
  float ang = atan2f(cy, cx);
  float ring = 0.5f + 0.5f * cosf(r * (24.0f + bass * 8.0f) - phase * 2.2f);
  float wave = 0.5f + 0.5f * sinf(ang * 5.0f + phase * 1.6f);

  uint8_t red = (uint8_t)constrain(24.0f + u * 130.0f + ring * 45.0f + bass * 20.0f, 0.0f, 255.0f);
  uint8_t green = (uint8_t)constrain(18.0f + v * 75.0f + wave * 65.0f, 0.0f, 255.0f);
  uint8_t blue = (uint8_t)constrain(58.0f + (1.0f - u) * 140.0f + ring * 40.0f, 0.0f, 255.0f);
  float vig = constrain(1.0f - r * 0.8f, 0.35f, 1.0f);
  return canvas.color565((uint8_t)(red * vig), (uint8_t)(green * vig), (uint8_t)(blue * vig));
}

static bool sampleFullCover(float u, float v, uint16_t* outColor565) {
  if (!outColor565 || !hasValidCoverArt ||
      screensaverCoverSprite.width() <= 0 || screensaverCoverSprite.height() <= 0) {
    return false;
  }
  int x = (int)(constrain(u, 0.0f, 0.9999f) * screensaverCoverSprite.width());
  int y = (int)(constrain(v, 0.0f, 0.9999f) * screensaverCoverSprite.height());
  *outColor565 = screensaverCoverSprite.readPixel(x, y);
  return true;
}

static void drawScreensaverFullCoverDimVU(
    float phase, float levelL, float levelR, const char* trackTitle = "") {
  static float smoothL = 0.0f, smoothR = 0.0f;
  static float peakL = 0.0f, peakR = 0.0f;
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float targetL = constrain(levelL, 0.0f, 1.0f);
  const float targetR = constrain(levelR, 0.0f, 1.0f);
  smoothL += (targetL - smoothL) * ((targetL > smoothL) ? 0.55f : 0.22f);
  smoothR += (targetR - smoothR) * ((targetR > smoothR) ? 0.55f : 0.22f);

  if (smoothL >= peakL) peakL = smoothL;
  else peakL = max(smoothL, peakL - dt * 0.42f);
  if (smoothR >= peakR) peakR = smoothR;
  else peakR = max(smoothR, peakR - dt * 0.42f);
  if (targetL <= 0.001f) { smoothL = peakL = 0.0f; }
  if (targetR <= 0.001f) { smoothR = peakR = 0.0f; }

  constexpr int W = 320, H = 240;
  constexpr int framePx = 4, vuW = 12, vuGap = 1;
  constexpr int leftVuX = framePx + vuGap;
  constexpr int rightVuX = W - framePx - vuGap - vuW;
  constexpr int coverX = leftVuX + vuW + vuGap;
  constexpr int coverW = rightVuX - vuGap - coverX;
  constexpr int coverY = framePx;
  constexpr int coverH = H - framePx * 2;

  const float bass = max(smoothL, smoothR);
  const float zoom = 1.0f + bass * 0.035f;
  for (int y = 0; y < coverH; ++y) {
    float vNorm = ((float)y + 0.5f) / (float)coverH;
    float vZoom = 0.5f + (vNorm - 0.5f) / zoom;
    for (int x = 0; x < coverW; ++x) {
      float uNorm = ((float)x + 0.5f) / (float)coverW;
      float uZoom = 0.5f + (uNorm - 0.5f) / zoom;
      uint16_t col = 0;
      if (uZoom < 0.0f || uZoom > 1.0f || vZoom < 0.0f || vZoom > 1.0f ||
          !sampleFullCover(uZoom, vZoom, &col)) {
        col = fallbackFullCoverPixel(uNorm, vNorm, phase, bass);
      }
      canvas.drawPixel(coverX + x, coverY + y, col);
    }
  }

  // Индикаторы: зазор от рамки 1px, зазор между сегментами 1px; сегменты прямоугольные.
  // Рабочая высота = H - 2*framePx - 2 (по 1px от рамки сверху и снизу) = 230.
  // segments*(segH+1)-1 = 230 → 21 * 11 = 231 (точное заполнение).
  constexpr int segments = 21;
  constexpr int segH = 10, segGap = 1;
  constexpr int totalVuH = segments * segH + (segments - 1) * segGap; // 230
  constexpr int vuTopY = framePx + 1;

  auto drawDimVu = [&](int x, float level, float peak) {
    canvas.fillRect(x - 1, vuTopY - 1, vuW + 2, totalVuH + 2, 0x0000);
    int activeSegs = constrain((int)(level * segments + 0.5f), 0, segments);
    int peakSeg = constrain((int)(peak * segments), 0, segments - 1);
    for (int i = 0; i < segments; ++i) {
      int y = vuTopY + totalVuH - (i + 1) * segH - i * segGap;
      float ratio = (float)i / (float)(segments - 1);
      uint16_t activeCol = ratio < 0.65f
        ? canvas.color565(24, 115, 58)
        : (ratio < 0.85f ? canvas.color565(125, 100, 24) : canvas.color565(128, 30, 26));
      uint16_t dimCol = canvas.color565(14, 16, 20);
      canvas.fillRect(x, y, vuW, segH, i < activeSegs ? activeCol : dimCol);
      if (i == peakSeg && peak > 0.04f) {
        canvas.fillRect(x, y, vuW, 2, canvas.color565(145, 145, 150));
      }
    }
  };

  drawDimVu(leftVuX, smoothL, peakL);
  drawDimVu(rightVuX, smoothR, peakR);

  canvas.fillRect(0, 0, W, framePx, 0x0000);
  canvas.fillRect(0, H - framePx, W, framePx, 0x0000);
  canvas.fillRect(0, 0, framePx, H, 0x0000);
  canvas.fillRect(W - framePx, 0, framePx, H, 0x0000);

  if (trackTitle && trackTitle[0]) {
    drawScreensaverMarquee(trackTitle, 20, coverX + coverW / 2, H - framePx - 12,
                           coverW - 12, canvas.color565(235, 238, 242), 0x0000);
  }
}

static void drawScreensaverFullCoverSideVU(
    float phase, float levelL, float levelR, const char* trackTitle = "") {
  static float smoothL = 0.0f, smoothR = 0.0f;
  static float peakL = 0.0f, peakR = 0.0f;
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float targetL = constrain(levelL, 0.0f, 1.0f);
  const float targetR = constrain(levelR, 0.0f, 1.0f);
  smoothL += (targetL - smoothL) * ((targetL > smoothL) ? 0.55f : 0.22f);
  smoothR += (targetR - smoothR) * ((targetR > smoothR) ? 0.55f : 0.22f);
  if (smoothL >= peakL) peakL = smoothL;
  else peakL = max(smoothL, peakL - dt * 0.42f);
  if (smoothR >= peakR) peakR = smoothR;
  else peakR = max(smoothR, peakR - dt * 0.42f);
  if (targetL <= 0.001f) { smoothL = peakL = 0.0f; }
  if (targetR <= 0.001f) { smoothR = peakR = 0.0f; }

  constexpr int coverX = 40;
  constexpr int coverSize = 240;
  constexpr int segments = 30;
  constexpr int segH = 6;
  constexpr int segGap = 1;
  constexpr int vuW = 32;
  constexpr int vuGap = 4;
  constexpr int totalVuH = segments * segH + (segments - 1) * segGap;
  constexpr int vuY = (240 - totalVuH) / 2;

  canvas.fillScreen(0x0000);

  if (hasValidCoverArt && screensaverCoverSprite.width() > 0) {
    for (int y = 0; y < coverSize; ++y) {
      int srcY = y * screensaverCoverSprite.height() / coverSize;
      for (int x = 0; x < coverSize; ++x) {
        int srcX = x * screensaverCoverSprite.width() / coverSize;
        canvas.drawPixel(coverX + x, y, screensaverCoverSprite.readPixel(srcX, srcY));
      }
    }
  } else {
    for (int y = 0; y < coverSize; ++y) {
      float v = (float)y / (float)(coverSize - 1);
      for (int x = 0; x < coverSize; ++x) {
        float u = (float)x / (float)(coverSize - 1);
        canvas.drawPixel(coverX + x, y, fallbackFullCoverPixel(u, v, phase, max(smoothL, smoothR)));
      }
    }
  }

  auto drawSideVu = [&](int x, float level, float peak) {
    canvas.fillRoundRect(x - vuGap, vuY - 4, vuW + vuGap * 2, totalVuH + 8, 3, 0x0821);
    canvas.drawRoundRect(x - vuGap, vuY - 4, vuW + vuGap * 2, totalVuH + 8, 3, 0x1947);
    int activeSegs = constrain((int)(level * segments + 0.5f), 0, segments);
    int peakSeg = constrain((int)(peak * segments), 0, segments - 1);
    for (int i = 0; i < segments; ++i) {
      int y = vuY + totalVuH - (i + 1) * segH - i * segGap;
      float ratio = (float)i / (float)(segments - 1);
      uint16_t activeCol = ratio < 0.65f
        ? canvas.color565(24, 115, 58)
        : (ratio < 0.85f ? canvas.color565(125, 100, 24) : canvas.color565(128, 30, 26));
      uint16_t dimCol = canvas.color565(14, 16, 20);
      canvas.fillRect(x, y, vuW, segH, i < activeSegs ? activeCol : dimCol);
      if (i == peakSeg && peak > 0.04f) {
        canvas.fillRect(x, y, vuW, 2, canvas.color565(145, 145, 150));
      }
    }
  };

  drawSideVu(4, smoothL, peakL);
  drawSideVu(284, smoothR, peakR);

  if (trackTitle && trackTitle[0]) {
    drawScreensaverMarquee(trackTitle, 16, 160, 224, coverSize - 16,
                           canvas.color565(235, 238, 242), 0x0000);
  }
}

// ============================================================================
// 8. ПЛАВАЮЩИЕ ЧАСЫ + ПОГОДА + ОБЛОЖКА (ЗАХОДЯТ ЗА БЕГУЩУЮ СТРОКУ ТРЕКА)
// ============================================================================
static void drawScreensaverFloatClockCover(const char* trackTitle) {
  static bool inited = false;
  static unsigned long lastMs = 0;
  // Плавающая обложка (128x128)
  static float covX = 140.0f, covY = 58.0f;
  static float covVx = 21.0f, covVy = 15.5f;
  // Плавающие часы + погода (~116x60)
  static float clkX = 20.0f, clkY = 18.0f;
  static float clkVx = -16.5f, clkVy = 13.0f;

  const unsigned long now = millis();
  if (!inited || lastMs == 0) {
    inited = true;
    lastMs = now;
  }
  float dt = (float)(now - lastMs) * 0.001f;
  if (dt < 0.0f || dt > 0.15f) dt = 0.045f;
  lastMs = now;

  constexpr int kFloatCovSize = 144;
  constexpr int kFloatCovRad  = 10;
  constexpr int kClkBoxW = 116;
  constexpr int kClkBoxH = 60;

  // Обновляем координаты и отскоки от всех 4 стенок (0..320 x 0..240)
  covX += covVx * dt;
  covY += covVy * dt;
  if (covX < 2.0f) { covX = 2.0f; covVx = fabsf(covVx); }
  else if (covX > (float)(320 - kFloatCovSize - 2)) { covX = (float)(320 - kFloatCovSize - 2); covVx = -fabsf(covVx); }
  if (covY < 2.0f) { covY = 2.0f; covVy = fabsf(covVy); }
  else if (covY > (float)(240 - kFloatCovSize - 2)) { covY = (float)(240 - kFloatCovSize - 2); covVy = -fabsf(covVy); }

  clkX += clkVx * dt;
  clkY += clkVy * dt;
  if (clkX < 4.0f) { clkX = 4.0f; clkVx = fabsf(clkVx); }
  else if (clkX > (float)(320 - kClkBoxW - 4)) { clkX = (float)(320 - kClkBoxW - 4); clkVx = -fabsf(clkVx); }
  if (clkY < 4.0f) { clkY = 4.0f; clkVy = fabsf(clkVy); }
  else if (clkY > (float)(240 - kClkBoxH - 4)) { clkY = (float)(240 - kClkBoxH - 4); clkVy = -fabsf(clkVy); }

  // 1. Чистый чёрный фон
  canvas.fillScreen(0x0000);

  // 2. Слой 1: плавающая обложка 144x144 со скруглёнными углами (заходит за часы и трек)
  const int icx = (int)roundf(covX);
  const int icy = (int)roundf(covY);
  if (hasValidCoverArt && screensaverCoverSprite.width() > 0) {
    const float sc = (float)kFloatCovSize / (float)screensaverCoverSprite.width();
    screensaverCoverSprite.pushRotateZoom(&canvas,
                                          (float)icx + kFloatCovSize * 0.5f,
                                          (float)icy + kFloatCovSize * 0.5f,
                                          0.0f, sc, sc);
  } else if (hasCoverArt && coverSprite.width() > 0 && coverSprite.height() > 0) {
    const float sx = (float)kFloatCovSize / (float)coverSprite.width();
    const float sy = (float)kFloatCovSize / (float)coverSprite.height();
    coverSprite.pushRotateZoom(&canvas,
                               (float)icx + kFloatCovSize * 0.5f,
                               (float)icy + kFloatCovSize * 0.5f,
                               0.0f, sx, sy);
  } else if (brandLogoBigSprite.width() > 0) {
    const float sc = (float)kFloatCovSize / (float)brandLogoBigSprite.width();
    brandLogoBigSprite.pushRotateZoom(&canvas,
                                      (float)icx + kFloatCovSize * 0.5f,
                                      (float)icy + kFloatCovSize * 0.5f,
                                      0.0f, sc, sc);
  } else {
    // Минималистичная заглушка-винил
    canvas.fillRoundRect(icx, icy, kFloatCovSize, kFloatCovSize, kFloatCovRad, 0x0842);
    const int cx = icx + kFloatCovSize / 2;
    const int cy = icy + kFloatCovSize / 2;
    canvas.fillCircle(cx, cy, 54, 0x0821);
    canvas.drawCircle(cx, cy, 54, 0x059F);
    canvas.drawCircle(cx, cy, 38, 0xB81F);
    canvas.fillCircle(cx, cy, 16, 0x1947);
    canvas.drawCircle(cx, cy, 16, 0xFD20);
    canvas.fillCircle(cx, cy, 3, 0x07FF);
  }
  // Маскируем 4 внешних уголка чёрным фоном (r = 10 px) + тонкая аккуратная рамка
  const float rSq = (float)(kFloatCovRad * kFloatCovRad);
  for (int dy = 0; dy < kFloatCovRad; ++dy) {
    const float fy = (float)kFloatCovRad - 0.5f - (float)dy;
    for (int dx = 0; dx < kFloatCovRad; ++dx) {
      const float fx = (float)kFloatCovRad - 0.5f - (float)dx;
      if (fx * fx + fy * fy > rSq) {
        canvas.drawPixel(icx + dx, icy + dy, 0x0000);
        canvas.drawPixel(icx + kFloatCovSize - 1 - dx, icy + dy, 0x0000);
        canvas.drawPixel(icx + dx, icy + kFloatCovSize - 1 - dy, 0x0000);
        canvas.drawPixel(icx + kFloatCovSize - 1 - dx, icy + kFloatCovSize - 1 - dy, 0x0000);
      }
    }
  }
  canvas.drawRoundRect(icx, icy, kFloatCovSize, kFloatCovSize, kFloatCovRad, 0x2967);

  // 3. Слой 2: плавающие часы + погода (поверх обложки, но за названием трека)
  const int ix = (int)roundf(clkX);
  const int iy = (int)roundf(clkY);
  char hmBuf[8] = "--:--";
  struct tm ti;
  if (getLocalTime(&ti, 2)) {
    snprintf(hmBuf, sizeof(hmBuf), "%02d:%02d", ti.tm_hour, ti.tm_min);
  }
  canvas.setFont(&fonts::DejaVu40);
  canvas.setTextDatum(lgfx::top_center);
  const int clkCenterX = ix + kClkBoxW / 2;
  // Чёткая тень для читаемости при пересечении с яркой обложкой
  canvas.setTextColor(0x0000);
  canvas.drawString(hmBuf, clkCenterX + 1, iy + 1);
  canvas.drawString(hmBuf, clkCenterX - 1, iy);
  canvas.drawString(hmBuf, clkCenterX + 1, iy);
  canvas.drawString(hmBuf, clkCenterX, iy + 1);
  canvas.setTextColor(0xFFFF);
  canvas.drawString(hmBuf, clkCenterX, iy);

  if (weatherValid) {
    char tBuf[12];
    int tVal = (int)roundf(weatherTempC);
    snprintf(tBuf, sizeof(tBuf), "%s%d°C", (tVal > 0) ? "+" : "", tVal);
    setRussianFont(20);
    const int tw = canvas.textWidth(tBuf);
    const int totalW = 22 + tw;
    const int startX = clkCenterX - totalW / 2;
    const int wy = iy + 39;
    drawWeatherIcon(startX, wy + 1, weatherCode);
    canvas.setTextDatum(lgfx::top_left);
    canvas.setTextColor(0x0000);
    canvas.drawString(tBuf, startX + 23, wy + 1);
    canvas.drawString(tBuf, startX + 21, wy);
    canvas.setTextColor(0x7E7F);
    canvas.drawString(tBuf, startX + 22, wy);
  }

  // 4. Слой 3 (всегда ПОВЕРХ часов и обложки): круговая бегущая строка названия трека
  const char* rawTxt = (trackTitle && trackTitle[0]) ? trackTitle : "Wi-Fi Radio";
  const String clean = sanitizeForTft(rawTxt);
  if (clean.length() > 0) {
    constexpr int textY = 222;
    setRussianFont(20);
    const String loopStr = clean + "   •   ";
    const int textW = canvas.textWidth(clean);
    const int loopW = canvas.textWidth(loopStr);
    canvas.setTextDatum(lgfx::middle_left);

    auto drawOutlined = [&](const String& s, int x) {
      canvas.setTextColor(0x0000);
      canvas.drawString(s, x - 1, textY);
      canvas.drawString(s, x + 1, textY);
      canvas.drawString(s, x, textY - 1);
      canvas.drawString(s, x, textY + 1);
      canvas.setTextColor(0xDF3F);
      canvas.drawString(s, x, textY);
    };

    if (textW <= 304) {
      drawOutlined(clean, (320 - textW) / 2);
    } else {
      static float fOff = 0.0f;
      static unsigned long fLastMs = 0;
      static String fLastTxt;
      if (fLastTxt != clean) { fLastTxt = clean; fOff = 0.0f; fLastMs = now; }
      if (fLastMs == 0) fLastMs = now;
      unsigned long dtm = now - fLastMs;
      if (dtm > 200UL) dtm = 200UL;
      fLastMs = now;
      fOff += (float)dtm * 0.0224f; // плавная скорость ~22.4 px/с (-20% от 28 px/с)
      if (loopW > 0 && fOff >= (float)loopW) fOff = fmodf(fOff, (float)loopW);

      int x = -(int)roundf(fOff);
      while (x < 320 && loopW > 0) {
        drawOutlined(loopStr, x);
        x += loopW;
      }
    }
  }
  canvas.setTextDatum(lgfx::top_left);
}
