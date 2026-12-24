// ============================================================================
// 7. ПОЛНОЭКРАННАЯ ОБЛОЖКА + БОКОВЫЕ ИНДИКАТОРЫ + ОДНОСТРОЧНЫЙ ТРЕК ПОВЕРХ
// ============================================================================
static LGFX_Sprite screensaverCoverSprite(&canvas);
static bool hasValidCoverArt = false;
constexpr int kCoverSize = 232; // Максимальный квадрат для 320x240 (y = 4..236)

// Вызывать ОДИН РАЗ при получении новой обложки (из iTunes или локального файла).
static bool updateScreensaverCoverFromJpg(const uint8_t* jpgData, size_t jpgLen) {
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
  int offsetX = 0, offsetY = 0;
  if (parseJpgDimensions(jpgData, jpgLen, srcWidth, srcHeight) && srcWidth > 0 && srcHeight > 0) {
    scale = min((float)kCoverSize / srcWidth, (float)kCoverSize / srcHeight);
    offsetX = (kCoverSize - (int)roundf(srcWidth * scale)) / 2;
    offsetY = (kCoverSize - (int)roundf(srcHeight * scale)) / 2;
  }
  screensaverCoverSprite.fillSprite(0x0842);
  hasValidCoverArt = screensaverCoverSprite.drawJpg(
    jpgData, jpgLen, offsetX, offsetY, kCoverSize, kCoverSize, 0, 0, scale);
  return hasValidCoverArt;
}

// Отрисовка названия трека поверх обложки: обрезка по границам обложки
// (не выходит за обложку). Если текст шире обложки — прокрутка по кругу:
// справа налево до полного ухода, затем снова появляется справа.
static void drawCoverTrackOverlay(const char* trackTitle) {
  constexpr int textY = 218;
  constexpr int coverX = (320 - kCoverSize) / 2;   // 44
  constexpr int coverW = kCoverSize;               // 232
  const char* text = (trackTitle && trackTitle[0]) ? trackTitle : "No Track Info";
  const String clean = sanitizeForTft(text);
  if (clean.length() == 0) return;

  setRussianFont(16);
  const int textW = canvas.textWidth(clean);
  const int maxW = coverW - 16;                     // 8px отступы внутри обложки

  // Клиппинг строго по обложке — текст не выходит за её границы.
  const int clipTop = textY - 12;
  const int clipH = 26;
  canvas.setClipRect(coverX, clipTop, coverW, clipH);
  canvas.setTextDatum(lgfx::middle_left);

  if (textW <= maxW) {
    // Короткий текст — статично по центру обложки.
    int x = coverX + (coverW - textW) / 2;
    canvas.setTextColor(0x0000);
    canvas.drawString(clean, x + 1, textY + 1);
    canvas.setTextColor(0xFFFF);
    canvas.drawString(clean, x, textY);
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

    canvas.setTextColor(0x0000);
    canvas.drawString(clean, x + 1, textY + 1);
    canvas.setTextColor(0xFFFF);
    canvas.drawString(clean, x, textY);
  }

  canvas.clearClipRect();
  canvas.setTextDatum(lgfx::top_left);
}

static void drawScreensaverCoverArt(float phase, float levelL, float levelR, const char* trackTitle) {
  static float peakL = 0.0f, peakR = 0.0f;
  static uint8_t holdL = 0, holdR = 0;
  static float lastPhase = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float inL = constrain(levelL, 0.0f, 1.0f);
  const float inR = constrain(levelR, 0.0f, 1.0f);
  const float mono = (inL + inR) * 0.5f;

  if (inL <= 0.001f) {
    peakL = 0.0f;
    holdL = 0;
  }
  if (inR <= 0.001f) {
    peakR = 0.0f;
    holdR = 0;
  }

  // Физика удержания пиков
  if (inL >= peakL) { peakL = inL; holdL = 14; }
  else if (holdL > 0) { --holdL; }
  else { peakL = max(inL, peakL - dt * 0.85f); }

  if (inR >= peakR) { peakR = inR; holdR = 14; }
  else if (holdR > 0) { --holdR; }
  else { peakR = max(inR, peakR - dt * 0.85f); }

  // 1. Тёмный фон экрана
  canvas.fillScreen(0x0000);

  // 2. Центральная обложка на всю высоту экрана (x = 44..276, y = 4..236)
  constexpr int coverX = (320 - kCoverSize) / 2; // 44
  constexpr int coverY = (240 - kCoverSize) / 2; // 4

  if (hasValidCoverArt && screensaverCoverSprite.width() > 0) {
    screensaverCoverSprite.pushSprite(coverX, coverY);
  } else {
    // Заглушка-винил, если обложка ещё не скачана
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

  // Неоновая рамка вокруг обложки с лёгкой пульсацией от уровня сигнала
  const uint16_t borderCol = (mono > 0.45f) ? 0x07FF : 0x059F;
  canvas.drawRoundRect(coverX - 2, coverY - 2, kCoverSize + 4, kCoverSize + 4, 6, 0x1125);
  canvas.drawRoundRect(coverX - 1, coverY - 1, kCoverSize + 2, kCoverSize + 2, 5, borderCol);

  // 3. Боковые вертикальные индикаторы уровня сигнала (во всю высоту экрана)
  auto drawSideBar = [&](int boxX, float level, float peak) {
    constexpr int boxY = 4;
    constexpr int boxW = 36;
    constexpr int boxH = 232;
    // Зазор от рамки 1px, зазор между сегментами 4px; сегменты прямоугольные.
    constexpr int kSegs = 15;
    constexpr int segW = 28;
    constexpr int segH = 11;
    constexpr int segGap = 4;
    constexpr int segTopY = boxY + 1; // зазор от верхней рамки 1px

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
      // Сегменты снизу вверх: y = segTopY + (kSegs-1-s)*(segH+segGap)
      const int sy = segTopY + (kSegs - 1 - s) * (segH + segGap);
      // Классическая расцветка VU-индикатора: зелёный -> жёлтый -> красный
      uint16_t onCol = 0x1683;   // зелёный (0..60%, сегменты 0..8)
      uint16_t offCol = 0x0842;
      if (s >= 12) { onCol = 0xD800; }       // красный (80..100%, пики, 12..14)
      else if (s >= 9) { onCol = 0xDE00; }   // жёлтый (60..80%, 9..11)

      const bool isLit = (s < activeSegs) || (s == peakSeg - 1 && peakSeg > 0);
      // Прямоугольные сегменты (без радиуса скругления).
      canvas.fillRect(segX, sy, segW, segH, isLit ? onCol : offCol);
    }

  };

  drawSideBar(4, inL, peakL);
  drawSideBar(280, inR, peakR);

  // 4. Плашка с названием трека поверх нижней части обложки
  drawCoverTrackOverlay(trackTitle);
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