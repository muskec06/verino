// vr::Partition on the native backend: flash rules (a write clears bits, erase by sector), limits, a missing partition.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_partition.h>

namespace native = vr::native;
#define OK(e) TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(e))
#define INVALID(e) TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(e))

void setUp() { native::reset(); native::log_quiet(true); native::partition("log", 3 * 4096); }
void tearDown() {}

static void test_bytes_survive_a_new_object() {
  const uint32_t v = 0x12345678;
  {
    vr::Partition p{"log"};
    TEST_ASSERT_EQUAL(3 * 4096, p.size());
    TEST_ASSERT_EQUAL(4096, p.sector());
    OK(p.write(4094, &v, sizeof v));   // across two sectors
  }
  vr::Partition p{"log"};
  uint32_t r = 0;
  OK(p.read(4094, &r, sizeof r));
  TEST_ASSERT_EQUAL_HEX32(v, r);
  OK(p.read(8, &r, sizeof r));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, r);
}
static void test_a_write_only_clears_bits_until_the_sector_is_erased() {
  vr::Partition p{"log"};
  const uint8_t a = 0xF0, b = 0x3C;
  uint8_t r = 0;
  OK(p.write(4096, &a, 1));
  OK(p.write(0, &a, 1));
  OK(p.write(4096, &b, 1));
  OK(p.read(4096, &r, 1));
  TEST_ASSERT_EQUAL_HEX8(a & b, r);
  OK(p.erase(4096, 4096));
  OK(p.read(4096, &r, 1));
  TEST_ASSERT_EQUAL_HEX8(0xFF, r);
  OK(p.read(0, &r, 1));
  TEST_ASSERT_EQUAL_HEX8(a, r);   // the sector beside it stays
  OK(p.erase_all());
  OK(p.read(0, &r, 1));
  TEST_ASSERT_EQUAL_HEX8(0xFF, r);
}
static void test_limits() {
  vr::Partition p{"log"};
  uint8_t b[8] = {};
  OK(p.write(p.size() - 8, b, 8));
  OK(p.write(p.size(), b, 0));
  INVALID(p.write(p.size() - 7, b, 8));
  INVALID(p.read(p.size() + 1, b, 0));
  INVALID(p.read(size_t(-4), b, 8));   // offset + n turns over
  INVALID(p.write(0, nullptr, 4));
  INVALID(p.erase(100, 4096));
  INVALID(p.erase(0, 100));
  INVALID(p.erase(4096, 3 * 4096));
}
static void test_no_such_partition() {
  vr::Partition p{"nothing"}, q{nullptr};
  uint8_t b = 0;
  INVALID(p.begin());
  INVALID(p.read(0, &b, 1));
  INVALID(q.begin());
  TEST_ASSERT_EQUAL(0, p.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bytes_survive_a_new_object);
  RUN_TEST(test_a_write_only_clears_bits_until_the_sector_is_erased);
  RUN_TEST(test_limits);
  RUN_TEST(test_no_such_partition);
  return UNITY_END();
}
