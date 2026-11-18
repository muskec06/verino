#include "bme280.h"

static uint16_t u16(const uint8_t* b) { return uint16_t(b[0] | b[1] << 8); }
static int16_t s16(const uint8_t* b) { return int16_t(u16(b)); }

bool Bme280::begin() {
  uint8_t id = 0, c[26], h[7];
  if (dev_.read_reg(0xD0, &id, 1) != vr::Err::Ok || id != 0x60) return false;
  if (dev_.read_reg(0x88, c, 26) != vr::Err::Ok || dev_.read_reg(0xE1, h, 7) != vr::Err::Ok) return false;
  t1_ = u16(c); t2_ = s16(c + 2); t3_ = s16(c + 4);
  p1_ = u16(c + 6); p2_ = s16(c + 8); p3_ = s16(c + 10); p4_ = s16(c + 12); p5_ = s16(c + 14);
  p6_ = s16(c + 16); p7_ = s16(c + 18); p8_ = s16(c + 20); p9_ = s16(c + 22); h1_ = c[25];
  h2_ = s16(h); h3_ = h[2]; h4_ = int16_t(h[3] << 4 | (h[4] & 0x0F)); h5_ = int16_t(h[5] << 4 | h[4] >> 4); h6_ = int8_t(h[6]);
  dev_.write_reg(0xF2, 0x01);  // humidity x1
  dev_.write_reg(0xF5, 0xA0);  // standby 1000 ms
  return dev_.write_reg(0xF4, 0x27) == vr::Err::Ok;  // temp x1, press x1, normal mode
}

std::optional<Bme280::Measurement> Bme280::read() {
  uint8_t d[8];
  if (dev_.read_reg(0xF7, d, 8) != vr::Err::Ok) return std::nullopt;
  int32_t ap = int32_t(d[0]) << 12 | d[1] << 4 | d[2] >> 4;
  int32_t at = int32_t(d[3]) << 12 | d[4] << 4 | d[5] >> 4;
  int32_t ah = int32_t(d[6]) << 8 | d[7];

  float v1 = (at / 16384.0f - t1_ / 1024.0f) * t2_;
  float v2 = (at / 131072.0f - t1_ / 8192.0f) * (at / 131072.0f - t1_ / 8192.0f) * t3_;
  float fine = v1 + v2;
  Measurement m{fine / 5120.0f, 0, 0};

  v1 = fine / 2.0f - 64000.0f;
  v2 = v1 * v1 * p6_ / 32768.0f + v1 * p5_ * 2.0f;
  v2 = v2 / 4.0f + p4_ * 65536.0f;
  v1 = (p3_ * v1 * v1 / 524288.0f + p2_ * v1) / 524288.0f;
  v1 = (1.0f + v1 / 32768.0f) * p1_;
  if (v1 != 0) {
    float p = 1048576.0f - ap;
    p = (p - v2 / 4096.0f) * 6250.0f / v1;
    m.pressure_pa = p + (p9_ * p * p / 2147483648.0f + p * p8_ / 32768.0f + p7_) / 16.0f;
  }

  float h = fine - 76800.0f;
  h = (ah - (h4_ * 64.0f + h5_ / 16384.0f * h)) *
      (h2_ / 65536.0f * (1.0f + h6_ / 67108864.0f * h * (1.0f + h3_ / 67108864.0f * h)));
  h = h * (1.0f - h1_ * h / 524288.0f);
  m.humidity_pct = h < 0 ? 0 : h > 100 ? 100 : h;
  return m;
}

bool Bme280::trigger() { return dev_.write_reg(0xF4, 0x25) == vr::Err::Ok; }  // temp x1, press x1, forced
bool Bme280::ready() {
  uint8_t st = 0xFF;
  return dev_.read_reg(0xF3, &st, 1) == vr::Err::Ok && !(st & 0x08);
}
