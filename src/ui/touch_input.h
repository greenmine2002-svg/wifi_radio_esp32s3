#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>

// =========================================================================
// Поддержка тачскрина: резистивный XPT2046 (SPI) + ёмкостные FT6336/CST816/GT911 (I2C)
// - Без внешних библиотек, нулевая нагрузка когда touchType == 0
// - Приведение координат к логическим 320x240 с учётом tftRotate180 и 480x320
// - 4-точечная калибровка XPT2046 с сохранением в NVS ("touchcal")
// =========================================================================

enum TouchType : uint8_t {
  TOUCH_TYPE_NONE    = 0,
  TOUCH_TYPE_XPT2046 = 1, // Резистивный SPI (общий SCLK/MOSI с TFT + T_CS, T_MISO, T_IRQ)
  TOUCH_TYPE_FT6336  = 2, // Ёмкостный I2C (0x38)
  TOUCH_TYPE_CST816  = 3, // Ёмкостный I2C (0x15)
  TOUCH_TYPE_GT911   = 4, // Ёмкостный I2C (0x5D / 0x14)
  TOUCH_TYPE_CST328  = 5, // Ёмкостный I2C (0x1A, Waveshare 2.8" v1)
  TOUCH_TYPE_CST3530 = 6  // Ёмкостный I2C (0x58, Waveshare 2.8" v2)
};

enum TouchEventType : uint8_t {
  TOUCH_EV_NONE = 0,
  TOUCH_EV_TAP,
  TOUCH_EV_DOUBLE_TAP,
  TOUCH_EV_LONG_PRESS,
  TOUCH_EV_SWIPE_LEFT,
  TOUCH_EV_SWIPE_RIGHT,
  TOUCH_EV_SWIPE_UP,
  TOUCH_EV_SWIPE_DOWN
};

struct TouchEvent {
  TouchEventType type = TOUCH_EV_NONE;
  int16_t x = 0;
  int16_t y = 0;
};

struct TouchCalData {
  int16_t minX = 300;
  int16_t maxX = 3850;
  int16_t minY = 300;
  int16_t maxY = 3850;
  bool    swapXY = false;
  bool    valid  = false;
};

class TouchInput {
public:
  uint8_t type = TOUCH_TYPE_NONE;
  TouchCalData cal;

  using RawReadFn = bool (*)(int16_t&, int16_t&);

  void begin(uint8_t tType, int8_t cs, int8_t sclk, int8_t mosi, int8_t miso,
             int8_t irq, int8_t sda, int8_t scl, int8_t rst, bool large480, RawReadFn xptRawFn = nullptr) {
    type = tType;
    cs_ = cs; sclk_ = sclk; mosi_ = mosi; miso_ = miso;
    irq_ = irq; sda_ = sda; scl_ = scl; rst_ = rst;
    large480_ = large480;
    xptRawFn_ = xptRawFn;
    inited_ = false;
    if (type == TOUCH_TYPE_NONE) return;

    if (rst_ >= 0) {
      pinMode(rst_, OUTPUT);
      digitalWrite(rst_, LOW);
      delay(10);
      digitalWrite(rst_, HIGH);
      delay(50);
    }
    if (irq_ >= 0) pinMode(irq_, INPUT_PULLUP);

    if (type == TOUCH_TYPE_XPT2046) {
      if (!xptRawFn_ || cs_ < 0 || miso_ < 0) { type = TOUCH_TYPE_NONE; return; }
      loadCal();
      inited_ = true;
    } else {
      if (sda_ < 0 || scl_ < 0) { type = TOUCH_TYPE_NONE; return; }
      Wire.begin(sda_, scl_, 400000);
      if (type == TOUCH_TYPE_GT911) {
        Wire.beginTransmission(0x5D);
        gtAddr_ = (Wire.endTransmission() == 0) ? 0x5D : 0x14;
      } else if (type == TOUCH_TYPE_CST328) {
        // Переводим CST328 (0x1A) в обычный режим отчётов (0xD109)
        Wire.beginTransmission(0x1A);
        Wire.write(0xD1); Wire.write(0x09);
        Wire.endTransmission();
        delay(10);
      } else if (type == TOUCH_TYPE_CST3530) {
        cst3530Inited_ = false;
        cst3530EnsureInit_();
      }
      inited_ = true;
    }
  }

  void loadCal() {
    Preferences p;
    if (!p.begin("touchcal", true)) return;
    cal.valid  = p.getBool("ok", false);
    cal.minX   = p.getShort("minX", 300);
    cal.maxX   = p.getShort("maxX", 3850);
    cal.minY   = p.getShort("minY", 300);
    cal.maxY   = p.getShort("maxY", 3850);
    cal.swapXY = p.getBool("swap", false);
    p.end();
  }

  void saveCal() {
    Preferences p;
    if (!p.begin("touchcal", false)) return;
    p.putBool("ok", true);
    p.putShort("minX", cal.minX);
    p.putShort("maxX", cal.maxX);
    p.putShort("minY", cal.minY);
    p.putShort("maxY", cal.maxY);
    p.putBool("swap", cal.swapXY);
    p.end();
    cal.valid = true;
  }

  bool readRaw(int16_t& rx, int16_t& ry) {
    if (!inited_ || type == TOUCH_TYPE_NONE) return false;
    if (type == TOUCH_TYPE_XPT2046) return readXpt2046Raw_(rx, ry);
    if (type == TOUCH_TYPE_FT6336)  return readFt6336_(rx, ry);
    if (type == TOUCH_TYPE_CST816)  return readCst816_(rx, ry);
    if (type == TOUCH_TYPE_GT911)   return readGt911_(rx, ry);
    if (type == TOUCH_TYPE_CST328)  return readCst328_(rx, ry);
    if (type == TOUCH_TYPE_CST3530) return readCst3530_(rx, ry);
    return false;
  }

  // Чтение нормализованных координат (320x240) с учётом поворота на 180°
  bool readPoint(int16_t& lx, int16_t& ly, bool rotate180) {
    int16_t rx = 0, ry = 0;
    if (!readRaw(rx, ry)) return false;

    if (type == TOUCH_TYPE_XPT2046) {
      if (cal.swapXY) { int16_t t = rx; rx = ry; ry = t; }
      int32_t dx = cal.maxX - cal.minX;
      int32_t dy = cal.maxY - cal.minY;
      if (abs(dx) < 100) dx = 3550;
      if (abs(dy) < 100) dy = 3550;
      lx = (int16_t)constrain((int32_t)(rx - cal.minX) * 320L / dx, 0L, 319L);
      ly = (int16_t)constrain((int32_t)(ry - cal.minY) * 240L / dy, 0L, 239L);
    } else {
      // Ёмкостные панели обычно отдают координаты в портретной ориентации (240x320 или 320x480)
      int16_t pw = large480_ ? 320 : 240;
      int16_t ph = large480_ ? 480 : 320;
      // Поворот в ландшафт (rotation 1): x = ry, y = pw - rx
      int32_t mx = constrain((int32_t)ry * 320L / ph, 0L, 319L);
      int32_t my = constrain((int32_t)(pw - rx) * 240L / pw, 0L, 239L);
      lx = (int16_t)mx;
      ly = (int16_t)my;
    }

    if (rotate180) {
      lx = 319 - lx;
      ly = 239 - ly;
    }
    return true;
  }

  // Детектор жестов (вызывается в loop(), опрос раз в 30 мс)
  TouchEvent poll(bool rotate180) {
    TouchEvent ev;
    if (!inited_ || type == TOUCH_TYPE_NONE) return ev;

    const unsigned long now = millis();
    // Отложенный одиночный тап (если за 230 мс не пришёл второй тап)
    if (pendingTap_ && !down_ && (now - lastTapMs_ >= 230UL)) {
      pendingTap_ = false;
      ev.type = TOUCH_EV_TAP;
      ev.x = lastTapX_;
      ev.y = lastTapY_;
      return ev;
    }

    if (now - lastPollMs_ < 30UL) return ev;
    lastPollMs_ = now;

    int16_t x = 0, y = 0;
    bool pressed = readPoint(x, y, rotate180);

    if (pressed) {
      if (!down_) {
        down_ = true;
        longFired_ = false;
        startX_ = lastX_ = x;
        startY_ = lastY_ = y;
        downMs_ = now;
      } else {
        lastX_ = x;
        lastY_ = y;
        if (!longFired_ && (now - downMs_ >= 700UL) &&
            abs(lastX_ - startX_) < 22 && abs(lastY_ - startY_) < 22) {
          longFired_ = true;
          pendingTap_ = false;
          ev.type = TOUCH_EV_LONG_PRESS;
          ev.x = startX_;
          ev.y = startY_;
          return ev;
        }
      }
    } else if (down_) {
      down_ = false;
      if (longFired_) return ev;
      int16_t dx = lastX_ - startX_;
      int16_t dy = lastY_ - startY_;
      if (abs(dx) >= 45 || abs(dy) >= 45) {
        pendingTap_ = false;
        if (abs(dx) >= abs(dy)) {
          ev.type = (dx < 0) ? TOUCH_EV_SWIPE_LEFT : TOUCH_EV_SWIPE_RIGHT;
        } else {
          ev.type = (dy < 0) ? TOUCH_EV_SWIPE_UP : TOUCH_EV_SWIPE_DOWN;
        }
        ev.x = startX_;
        ev.y = startY_;
        return ev;
      }
      // Короткий тап (проверяем на двойной)
      if (pendingTap_ && (now - lastTapMs_ < 230UL) &&
          abs(startX_ - lastTapX_) < 35 && abs(startY_ - lastTapY_) < 35) {
        pendingTap_ = false;
        ev.type = TOUCH_EV_DOUBLE_TAP;
        ev.x = startX_;
        ev.y = startY_;
        return ev;
      }
      pendingTap_ = true;
      lastTapMs_ = now;
      lastTapX_ = startX_;
      lastTapY_ = startY_;
    }
    return ev;
  }

  // 4-точечная интерактивная калибровка XPT2046 прямо на TFT
  template<typename TCanvas>
  bool runCalibration4Pt(TCanvas& canvas) {
    if (!inited_ || type != TOUCH_TYPE_XPT2046) return false;
    const int16_t pts[4][2] = { {24, 24}, {296, 24}, {296, 216}, {24, 216} };
    int16_t rawX[4] = {0}, rawY[4] = {0};

    for (int i = 0; i < 4; ++i) {
      canvas.fillScreen(0x0000);
      canvas.setTextColor(0xFFFF, 0x0000);
      canvas.setTextDatum(MC_DATUM);
      canvas.drawString("Touch calibration (" + String(i + 1) + "/4)", 160, 110);
      canvas.drawString("Tap the crosshair", 160, 130);
      int16_t px = pts[i][0], py = pts[i][1];
      canvas.drawLine(px - 10, py, px + 10, py, 0xF800);
      canvas.drawLine(px, py - 10, px, py + 10, 0xF800);
      canvas.drawCircle(px, py, 6, 0xFFE0);
      canvas.pushSprite(0, 0);

      // Ждём отпускания предыдущего касания
      unsigned long dl = millis() + 12000UL;
      int16_t tx = 0, ty = 0;
      while (readRaw(tx, ty) && millis() < dl) delay(20);
      delay(80);
      // Ждём нового нажатия
      bool got = false;
      while (millis() < dl) {
        if (readRaw(tx, ty)) {
          delay(40);
          if (readRaw(tx, ty)) { rawX[i] = tx; rawY[i] = ty; got = true; break; }
        }
        delay(20);
      }
      if (!got) return false;
    }

    int16_t dxHoriz = abs(rawX[1] - rawX[0]);
    int16_t dyHoriz = abs(rawY[1] - rawY[0]);
    cal.swapXY = (dyHoriz > dxHoriz);
    if (cal.swapXY) {
      for (int i = 0; i < 4; ++i) { int16_t t = rawX[i]; rawX[i] = rawY[i]; rawY[i] = t; }
    }
    int16_t leftX  = (rawX[0] + rawX[3]) / 2;
    int16_t rightX = (rawX[1] + rawX[2]) / 2;
    int16_t topY   = (rawY[0] + rawY[1]) / 2;
    int16_t botY   = (rawY[2] + rawY[3]) / 2;
    // Экстраполируем с отступов 24 px к краям 0..320 и 0..240
    int32_t spanX = rightX - leftX;
    int32_t spanY = botY - topY;
    cal.minX = (int16_t)(leftX  - (spanX * 24L) / 272L);
    cal.maxX = (int16_t)(rightX + (spanX * 24L) / 272L);
    cal.minY = (int16_t)(topY   - (spanY * 24L) / 192L);
    cal.maxY = (int16_t)(botY   + (spanY * 24L) / 192L);
    saveCal();
    return true;
  }

private:
  bool inited_ = false;
  bool large480_ = false;
  int8_t cs_ = -1, sclk_ = -1, mosi_ = -1, miso_ = -1, irq_ = -1;
  int8_t sda_ = -1, scl_ = -1, rst_ = -1;
  uint8_t gtAddr_ = 0x5D;
  bool cst3530Inited_ = false;
  RawReadFn xptRawFn_ = nullptr;

  bool down_ = false;
  bool longFired_ = false;
  bool pendingTap_ = false;
  int16_t startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0;
  int16_t lastTapX_ = 0, lastTapY_ = 0;
  unsigned long downMs_ = 0, lastPollMs_ = 0, lastTapMs_ = 0;

  bool readXpt2046Raw_(int16_t& rx, int16_t& ry) {
    if (irq_ >= 0 && digitalRead(irq_) == HIGH) return false;
    return xptRawFn_ ? xptRawFn_(rx, ry) : false;
  }

  bool readFt6336_(int16_t& rx, int16_t& ry) {
    Wire.beginTransmission(0x38);
    Wire.write(0x02);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)0x38, (uint8_t)5) != 5) return false;
    uint8_t cnt = Wire.read() & 0x0F;
    uint8_t xh = Wire.read(), xl = Wire.read();
    uint8_t yh = Wire.read(), yl = Wire.read();
    if (cnt == 0 || cnt > 2) return false;
    rx = ((xh & 0x0F) << 8) | xl;
    ry = ((yh & 0x0F) << 8) | yl;
    return true;
  }

  bool readCst816_(int16_t& rx, int16_t& ry) {
    Wire.beginTransmission(0x15);
    Wire.write(0x02);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)0x15, (uint8_t)5) != 5) return false;
    uint8_t cnt = Wire.read();
    uint8_t xh = Wire.read(), xl = Wire.read();
    uint8_t yh = Wire.read(), yl = Wire.read();
    if (cnt == 0) return false;
    rx = ((xh & 0x0F) << 8) | xl;
    ry = ((yh & 0x0F) << 8) | yl;
    return true;
  }

  bool readGt911_(int16_t& rx, int16_t& ry) {
    Wire.beginTransmission(gtAddr_);
    Wire.write(0x81); Wire.write(0x4E);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(gtAddr_, (uint8_t)1) != 1) return false;
    uint8_t st = Wire.read();
    uint8_t cnt = st & 0x0F;
    if (!(st & 0x80)) return false;
    bool ok = false;
    if (cnt > 0 && cnt <= 5) {
      Wire.beginTransmission(gtAddr_);
      Wire.write(0x81); Wire.write(0x50);
      if (Wire.endTransmission(false) == 0 && Wire.requestFrom(gtAddr_, (uint8_t)4) == 4) {
        uint8_t xl = Wire.read(), xh = Wire.read();
        uint8_t yl = Wire.read(), yh = Wire.read();
        rx = (xh << 8) | xl;
        ry = (yh << 8) | yl;
        ok = true;
      }
    }
    Wire.beginTransmission(gtAddr_);
    Wire.write(0x81); Wire.write(0x4E); Wire.write(0x00);
    Wire.endTransmission();
    return ok;
  }

  bool readCst328_(int16_t& rx, int16_t& ry) {
    // CST328 (0x1A): 16-битные регистры 0xD005 (счётчик) и 0xD000..0xD006 (точка 0)
    Wire.beginTransmission(0x1A);
    Wire.write(0xD0); Wire.write(0x05);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)0x1A, (uint8_t)1) != 1) return false;
    uint8_t cnt = Wire.read() & 0x0F;
    bool ok = false;
    if (cnt > 0 && cnt <= 5) {
      Wire.beginTransmission(0x1A);
      Wire.write(0xD0); Wire.write(0x00);
      if (Wire.endTransmission(false) == 0 && Wire.requestFrom((uint8_t)0x1A, (uint8_t)7) == 7) {
        uint8_t b[7];
        for (int i = 0; i < 7; ++i) b[i] = Wire.read();
        if ((b[0] & 0x0F) == 0x06) {
          rx = (int16_t)(((uint16_t)b[1] << 4) | ((b[3] >> 4) & 0x0F));
          ry = (int16_t)(((uint16_t)b[2] << 4) | (b[3] & 0x0F));
          ok = true;
        }
      }
    }
    // Подтверждение чтения (сброс буфера касания)
    Wire.beginTransmission(0x1A);
    Wire.write(0xD0); Wire.write(0x00); Wire.write(0xAB);
    Wire.endTransmission();
    return ok;
  }

  bool cst3530Write32_(uint32_t reg) {
    Wire.beginTransmission(0x58);
    Wire.write((uint8_t)(reg >> 24));
    Wire.write((uint8_t)(reg >> 16));
    Wire.write((uint8_t)(reg >> 8));
    Wire.write((uint8_t)(reg));
    return (Wire.endTransmission() == 0);
  }

  bool cst3530EnsureInit_() {
    if (cst3530Inited_) return true;
    bool ok = cst3530Write32_(0xD0000400UL);
    delay(20);
    ok = cst3530Write32_(0xD0000400UL) && ok;
    delay(20);
    ok = cst3530Write32_(0xD0000000UL) && ok;
    ok = cst3530Write32_(0xD0000C00UL) && ok;
    ok = cst3530Write32_(0xD0000100UL) && ok;
    cst3530Inited_ = ok;
    return ok;
  }

  bool readCst3530_(int16_t& rx, int16_t& ry) {
    // CST3530 (0x58): 32-битные команды (совместимо с Waveshare 2.8" v2)
    if (!cst3530EnsureInit_()) return false;
    Wire.beginTransmission(0x58);
    Wire.write(0xD0); Wire.write(0x07); Wire.write(0x00); Wire.write(0x00);
    if (Wire.endTransmission(false) != 0) return false;
    uint8_t d[9] = {0};
    if (Wire.requestFrom((uint8_t)0x58, (uint8_t)9) != 9) return false;
    for (int i = 0; i < 9; ++i) d[i] = Wire.read();

    uint8_t fingerNum = d[3] & 0x0F;
    uint8_t keyNum = (d[3] >> 4) & 0x0F;
    bool ok = false;
    if (fingerNum > 0 && (d[8] >> 4) != 0) {
      if (keyNum == 0) {
        rx = (int16_t)(d[4] | ((uint16_t)(d[7] & 0x0F) << 8));
        ry = (int16_t)(d[5] | ((uint16_t)(d[7] & 0xF0) << 4));
        ok = true;
      } else {
        // Если перед точками касания идут сенсорные клавиши, дочитываем блок
        uint8_t extra = (uint8_t)min((int)(keyNum * 5), 25);
        uint8_t ex[25] = {0};
        if (Wire.requestFrom((uint8_t)0x58, extra) == extra) {
          for (uint8_t i = 0; i < extra; ++i) ex[i] = Wire.read();
          uint8_t off = (uint8_t)((keyNum - 1) * 5);
          rx = (int16_t)(ex[off + 0] | ((uint16_t)(ex[off + 3] & 0x0F) << 8));
          ry = (int16_t)(ex[off + 1] | ((uint16_t)(ex[off + 3] & 0xF0) << 4));
          ok = true;
        }
      }
    }
    cst3530Write32_(0xD00002ABUL);
    return ok;
  }
};
