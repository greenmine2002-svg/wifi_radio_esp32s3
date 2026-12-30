#pragma once

#include <stddef.h>
#include <stdint.h>

namespace TvTime {
// Display clock in milliseconds. Carry the fractional period across frames
// so that seven ticks take exactly a second, even across millis() wrap.
struct FramePacer {
  static constexpr uint32_t fps = 7;
  uint32_t next = 0, fraction = 0;
  bool started = false;

  constexpr uint32_t waitMs(uint32_t now) const {
    return started && int32_t(next - now) > 0 ? next - now : 0;
  }

  constexpr void presented(uint32_t now) {
    const uint32_t late = now - next;
    // Keep small scheduler delays from accumulating. Never replay a backlog.
    if (!started || late >= 1000 / fps) next = now;
    else if (late > 12) next = now - 12;
    started = true;
    fraction += 1000;
    next += fraction / fps;
    fraction %= fps;
  }
};

// MPEG-TS uses a 90 kHz clock. Only differences within the buffered stream
// matter, so the low 32 bits work across both 32- and 33-bit PTS rollover.
constexpr int32_t deltaMs(uint32_t a, uint32_t b) {
  return static_cast<int32_t>(a - b) / 90;
}

// Keep this threshold signed. A frame just behind audio must never wait.
constexpr int32_t renderLeadLimit(int32_t advance) {
  return 335 + int32_t(2000 / FramePacer::fps) + advance;
}

// At 25 fps the encoder may shorten an anchor interval at a cut. Test
// the local PTS distance, not a fixed phase from the start of the GOP.
// Require a single reference B slice and no parameter sets.
constexpr bool midpointB(const uint8_t* data, size_t size, uint32_t key,
                         uint32_t anchor, uint32_t pts) {
  const uint32_t ticks = anchor - key;
  const uint32_t back = anchor - pts;
  if (ticks > 86400 || ticks % 3600 || ticks <= back ||
      (back != 7200 && back != 3600)) return false;
  uint32_t prefix = 0xffffffff;
  bool found = false;
  for (size_t i = 0; i < size; ++i) {
    if ((prefix & 0xffffff) == 1) {
      const uint8_t type = data[i] & 31;
      if (type == 7 || type == 8) return false;
      if (type >= 1 && type <= 5) {
        if (found || type != 1 || !(data[i] & 0x60) || i + 1 >= size) return false;
        // Exp-Golomb first_mb_in_slice == 0, slice_type == 1 or 6.
        const uint8_t bits = data[i + 1];
        if ((bits & 0xf0) != 0xa0 && (bits & 0xfc) != 0x9c) return false;
        found = true;
      }
    }
    prefix = (prefix << 8) | data[i];
  }
  return found;
}

// Target zero skew at the middle of a displayed frame. Limit corrections
// so that one slow HLS request cannot shift the next segment by seconds.
constexpr int32_t adjustAdvance(int32_t advance, int32_t meanLag, uint32_t ms, uint32_t frames) {
  if (frames < 12 || ms > 7500) return advance;
  const int32_t halfFrame = int32_t(ms / (2 * frames));
  const int32_t error = meanLag + (halfFrame > 110 ? 110 : halfFrame);
  if (error >= -15 && error <= 15) return advance;
  const int32_t step = error / 2;
  const int32_t result = advance + (step < -55 ? -55 : (step > 55 ? 55 : step));
  return result < -220 ? -220 : (result > 120 ? 120 : result);
}

constexpr bool readPts(const uint8_t* pes, size_t len, uint32_t& pts) {
  if (len < 14 || pes[0] || pes[1] || pes[2] != 1 || !(pes[7] & 0x80) || pes[8] < 5) return false;
  const uint8_t* p = pes + 9;
  if ((p[0] >> 4) != (pes[7] >> 6) || !(p[0] & p[2] & p[4] & 1)) return false;
  pts = (uint32_t(p[0] & 0x0e) << 29) | (uint32_t(p[1]) << 22) |
        (uint32_t(p[2] >> 1) << 15) | (uint32_t(p[3]) << 7) | (p[4] >> 1);
  return true;
}

// The first slice can follow a long SEI. Preserve the Annex B prefix even
// when the start code spans two TS packets.
class SliceScanner {
  uint32_t prefix = 0xffffffff;
  bool scanning = false;
public:
  constexpr void begin() { prefix = 0xffffffff; scanning = true; }
  constexpr bool foundIdr(const uint8_t* data, size_t size) {
    if (!scanning) return false;
    for (size_t i = 0; i < size; ++i) {
      if ((prefix & 0xffffff) == 1) {
        unsigned type = data[i] & 31;
        if (type >= 1 && type <= 5) {
          scanning = false;
          return type == 5;
        }
      }
      prefix = (prefix << 8) | data[i];
    }
    return false;
  }
};

// Map audioI2S byte offsets back to the original audio PES timestamps.
// Access is serialized by the same mutex as the audio ring.
class AudioIndex {
  struct Mark { uint32_t pos, pts; };
  static constexpr unsigned count = 128;
  Mark marks[count]{};
  unsigned head = 0, used = 0;
  constexpr const Mark& previous(unsigned i) const { return marks[(head - 1 - i) % count]; }

public:
  constexpr void reset() { head = used = 0; }

  constexpr void add(uint32_t pos, uint32_t pts) {
    if (used) {
      int32_t dt = deltaMs(pts, previous(0).pts);
      if (dt >= 0 && dt < 160) return;
    }
    marks[head] = {pos, pts};
    head = (head + 1) % count;
    if (used < count) ++used;
  }

  constexpr bool lookup(uint32_t pos, uint32_t& pts) const {
    for (unsigned i = 0; i < used; ++i) {
      const Mark& a = previous(i);
      int32_t offset = static_cast<int32_t>(pos - a.pos);
      if (offset < 0) continue;
      pts = a.pts;
      if (i) {
        const Mark& b = previous(i - 1);
        const int32_t ticks = static_cast<int32_t>(b.pts - a.pts);
        if (b.pos != a.pos && ticks > 0 && ticks < 90000)
          pts += uint64_t(offset) * ticks / (b.pos - a.pos);
      }
      return true;
    }
    return false;
  }
};
}
